// Head pose from AirPods (or other headphones with spatial-audio head tracking): CoreMotion attitude quaternion ->
// recentred yaw/pitch/roll in the HeadPose convention, with optional yaw drift correction.
//
// AirPods have no magnetometer, so CoreMotion can hold pitch and roll level against gravity but not yaw: a small gyro
// bias adds up into a slow yaw drift. Two corrections, both optional:
//  - bias learning: while the head is still, any yaw rate left is drift. The yaw slope over each 5 s of stillness is
//    averaged into a bias (deg/s) that is subtracted all the time, moving or not, so held looks to the side stay
//    where they are. Slopes steeper than kMaxBias are the head settling, not drift, and are thrown away: on real
//    AirPods the drift measured about -0.4 deg/min (most still periods within +-1 deg/min), while settling showed up
//    as 3 to 9 deg/min and, without the rejection, swung the learned bias by +-3 deg/min.
//  - centre pull: while the head is still and near the centre, the view is pulled to the centre at a capped rate,
//    for whatever the bias does not catch.
//
// The quaternion maths and the drift correction are ported from AirTracker (https://github.com/crippler95/airtracker,
// MIT licence, Copyright (c) 2026 AirTracker contributors): QuaternionMath.opentrackEuler and
// OrientationPipeline.stepDrift.
#pragma once

#include "vision/pose.hpp"

namespace tir {

struct Quat {
    double w = 1, x = 0, y = 0, z = 0;

    Quat operator*(const Quat& o) const
    {
        return {w * o.w - x * o.x - y * o.y - z * o.z, w * o.x + x * o.w + y * o.z - z * o.y,
                w * o.y - x * o.z + y * o.w + z * o.x, w * o.z + x * o.y - y * o.x + z * o.w};
    }
    Quat conjugate() const { return {w, -x, -y, -z}; }
    Quat normalized() const;
    // Rotation of `degrees` about the axis (ax, ay, az).
    static Quat axisAngle(double ax, double ay, double az, double degrees);
};

// Yaw/pitch/roll (degrees) of a rotation in the headphones' body frame (x right, y forward, z up), decomposed in
// intrinsic Z-X'-Y'' order (R = Rz(yaw) Rx(pitch) Ry(roll)): yaw + = turn left, pitch + = nose up about the
// x axis, roll + = right ear down.
struct HeadphoneEuler {
    double yaw = 0, pitch = 0, roll = 0;
};
HeadphoneEuler headphoneEuler(const Quat& q);

// Neck model: the head turns about the neck, not about the eyes, so the eyes move a little whenever the head turns.
// Adds that movement to x/y/z (centimetres) for a rotation-only tracker: turning left moves the eyes left and back,
// looking down moves them down and forward. Eyes sit `forwardCm` in front of and `upCm` above the pivot.
HeadPose withNeckModel(HeadPose pose, double forwardCm = 8, double upCm = 10);

// One drift step: moves the accumulator towards `yaw` by at most rate * dt. Subtracting the result from the raw yaw
// pulls the output back to the centre at no more than `rate` degrees per second.
double stepYawDrift(double drift, double yaw, double rate, double dt);

// What the drift correction is doing, for the drift log and the Live View.
struct HeadphoneDriftStats {
    double biasDegPerSecond = 0;  // learned yaw gyro drift (+ = the raw yaw creeps left)
    double learnedSeconds = 0;    // still time the bias was learned from, since the tracker started
    int rejectedChunks = 0;       // still chunks thrown away because the yaw moved too fast to be drift
    double biasOffset = 0;        // degrees removed by the bias since the last recentre
    double pullOffset = 0;        // degrees removed by the centre pull since the last recentre
    double rawYaw = 0;            // uncorrected yaw since the last recentre
    double stillSeconds = 0;      // total still time and total time, since the tracker started
    double totalSeconds = 0;
    int jumps = 0;                // samples where the attitude jumped (CoreMotion reset its reference)
    bool still = false;           // the head is still right now
};

class HeadphoneTracker {
public:
    // Head counts as still below this angular speed (smoothed, degrees per second), after kStillDelay seconds.
    static constexpr double kStillSpeed = 3.0;
    static constexpr double kStillDelay = 1.0;
    // The bias is learned from chunks of kBiasChunk seconds of stillness: a running mean at first, then an average
    // over about kBiasTau seconds of still time. Chunks whose slope is above kMaxBias (3 deg/min) are rejected.
    static constexpr double kBiasChunk = 5.0;
    static constexpr double kBiasTau = 240.0;
    static constexpr double kMaxBias = 0.05;
    // The centre pull only works within this many degrees of the centre.
    static constexpr double kPullZone = 15.0;
    // A change between two samples bigger than this is a jump, not a head movement.
    static constexpr double kJumpDegrees = 25.0;

    // The next sample becomes the centre (also true on construction). The learned bias is kept.
    void recenter() { recenterPending_ = true; }
    // Centre pull in degrees per second; 0 disables it. It only works while the head is still and within
    // kPullZone of the centre, so held looks to the side are left alone.
    void setDriftRate(double degPerSecond);
    // Learns the yaw gyro drift while the head is still and removes it all the time.
    void setLearnBias(bool on);

    // `attitude`: CMDeviceMotion.attitude.quaternion. `seconds`: monotonic sample time.
    // Returns the pose relative to the centre in HeadPose axes (yaw + left, pitch + up, roll + left; x/y/z stay 0,
    // headphones only measure rotation).
    HeadPose update(const Quat& attitude, double seconds);

    const HeadphoneDriftStats& stats() const { return stats_; }

private:
    bool recenterPending_ = true;
    Quat reference_, heading_, previous_;  // heading_: the yaw part of reference_, about the vertical
    bool havePrevious_ = false;
    double driftRate_ = 0, drift_ = 0, lastTime_ = 0;
    bool haveTime_ = false;
    bool learnBias_ = false;
    double bias_ = 0, biasOffset_ = 0, previousRawYaw_ = 0, speed_ = 0, stillTime_ = 0;
    double chunkTime_ = 0, chunkYaw_ = 0;  // the current still chunk: its length and its (unwrapped) yaw change
    HeadphoneDriftStats stats_;
};

}  // namespace tir
