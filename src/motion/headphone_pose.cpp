#include "headphone_pose.hpp"

#include <algorithm>
#include <cmath>

namespace tir {

namespace {

constexpr double kDeg = 180.0 / M_PI;

}  // namespace

Quat Quat::normalized() const
{
    double n = std::sqrt(w * w + x * x + y * y + z * z);
    return n > 0 ? Quat{w / n, x / n, y / n, z / n} : Quat{};
}

Quat Quat::axisAngle(double ax, double ay, double az, double degrees)
{
    double n = std::sqrt(ax * ax + ay * ay + az * az);
    if (n <= 0)
        return {};
    double h = degrees / kDeg / 2, s = std::sin(h) / n;
    return {std::cos(h), ax * s, ay * s, az * s};
}

HeadphoneEuler headphoneEuler(const Quat& q)
{
    const double w = q.w, x = q.x, y = q.y, z = q.z;
    HeadphoneEuler e;
    e.pitch = std::asin(std::clamp(2 * (y * z + w * x), -1.0, 1.0)) * kDeg;
    e.yaw = std::atan2(2 * (w * z - x * y), 1 - 2 * (x * x + z * z)) * kDeg;
    e.roll = std::atan2(2 * (w * y - x * z), 1 - 2 * (x * x + y * y)) * kDeg;
    return e;
}

// HeadPose axes: x right, y up, z towards the screen; yaw + left, pitch + up, roll + left. The rotation is yaw about
// the vertical, then pitch about the head's left-right axis, then roll about its forward axis.
HeadPose withNeckModel(HeadPose pose, double forwardCm, double upCm)
{
    const double psi = pose.yaw / kDeg, theta = pose.pitch / kDeg, phi = pose.roll / kDeg;
    // Head forward and up after pitch and roll, before yaw.
    const double fx = 0, fy = std::sin(theta), fz = std::cos(theta);
    const double ux = -std::sin(phi), uy = std::cos(theta) * std::cos(phi), uz = -std::sin(theta) * std::cos(phi);
    double px = forwardCm * fx + upCm * ux, py = forwardCm * fy + upCm * uy, pz = forwardCm * fz + upCm * uz;
    // Yaw left takes forward (0, 0, 1) to (-sin, 0, cos).
    double x = px * std::cos(psi) - pz * std::sin(psi), z = px * std::sin(psi) + pz * std::cos(psi);
    pose.x += x;
    pose.y += py - upCm;
    pose.z += z - forwardCm;
    return pose;
}

double stepYawDrift(double drift, double yaw, double rate, double dt)
{
    double maxStep = rate * dt;
    return drift + std::clamp(yaw - drift, -maxStep, maxStep);
}

void HeadphoneTracker::setDriftRate(double degPerSecond)
{
    driftRate_ = std::clamp(degPerSecond, 0.0, 10.0);
    if (driftRate_ == 0)
        drift_ = 0;
}

void HeadphoneTracker::setLearnBias(bool on)
{
    learnBias_ = on;
    if (!on)
        biasOffset_ = 0;
}

HeadPose HeadphoneTracker::update(const Quat& attitude, double seconds)
{
    Quat q = attitude.normalized();
    double dt = haveTime_ ? std::clamp(seconds - lastTime_, 0.0, 0.2) : 0.0;
    lastTime_ = seconds;
    haveTime_ = true;

    if (recenterPending_) {
        reference_ = q;
        heading_ = Quat::axisAngle(0, 0, 1, headphoneEuler(q).yaw);
        drift_ = biasOffset_ = previousRawYaw_ = chunkTime_ = chunkYaw_ = 0;
        havePrevious_ = false;  // after a reconnect, the last sample is from before it: not a jump
        recenterPending_ = false;
    }
    // Orientation relative to the centre, as the head moved it: the head's turn since the centre (q * reference^-1,
    // in CoreMotion's frame, whose z is vertical) seen from the centre's heading. Turns are about the vertical, not
    // about the headphones' own z axis: AirPods sit tilted in the ears, and a level turn about their tilted axis
    // would also read as pitch and roll.
    HeadphoneEuler e = headphoneEuler((heading_.conjugate() * q * reference_.conjugate() * heading_).normalized());
    double rawYaw = e.yaw;

    // Angular speed between samples (q and -q are the same attitude), smoothed over about half a second.
    if (havePrevious_ && dt > 0) {
        double dot = std::fabs(previous_.w * q.w + previous_.x * q.x + previous_.y * q.y + previous_.z * q.z);
        double angle = 2 * std::acos(std::min(1.0, dot)) * kDeg;
        if (angle > kJumpDegrees) {
            stats_.jumps++;
            stillTime_ = 0;
            speed_ = kStillSpeed * 10;
        } else {
            double a = std::min(1.0, dt / 0.5);
            speed_ += (angle / dt - speed_) * a;
        }
        bool still = speed_ < kStillSpeed;
        stillTime_ = still ? stillTime_ + dt : 0;
        stats_.totalSeconds += dt;

        if (stillTime_ >= kStillDelay) {
            stats_.stillSeconds += dt;
            chunkTime_ += dt;
            chunkYaw_ += std::remainder(rawYaw - previousRawYaw_, 360.0);
            if (chunkTime_ >= kBiasChunk) {
                double slope = chunkYaw_ / chunkTime_;
                if (std::fabs(slope) > kMaxBias) {
                    stats_.rejectedChunks++;
                } else if (learnBias_) {
                    double weight = chunkTime_ / std::min(kBiasTau, stats_.learnedSeconds + chunkTime_);
                    bias_ += (slope - bias_) * weight;
                    stats_.learnedSeconds += chunkTime_;
                }
                chunkTime_ = chunkYaw_ = 0;
            }
        } else {
            chunkTime_ = chunkYaw_ = 0;  // a chunk only counts if the head stayed still all through it
        }
    }
    previous_ = q;
    havePrevious_ = true;
    previousRawYaw_ = rawYaw;

    if (learnBias_)
        biasOffset_ += bias_ * dt;
    double yaw = std::remainder(rawYaw - biasOffset_, 360.0);

    bool still = stillTime_ >= kStillDelay;
    if (driftRate_ > 0 && still && std::fabs(yaw - drift_) < kPullZone)
        drift_ = stepYawDrift(drift_, yaw, driftRate_, dt);
    yaw -= drift_;

    stats_.biasDegPerSecond = bias_;
    stats_.biasOffset = biasOffset_;
    stats_.pullOffset = drift_;
    stats_.rawYaw = rawYaw;
    stats_.still = still;

    // In the body frame, yaw + is a left turn and pitch + is nose up, as HeadPose wants (checked on AirPods 3;
    // AirTracker negates pitch for opentrack's convention, not because the sensor reads it backwards). Roll + is
    // right ear down, and HeadPose wants roll + left, so roll is negated.
    HeadPose h;
    h.yaw = yaw;
    h.pitch = e.pitch;
    h.roll = -e.roll;
    return h;
}

}  // namespace tir
