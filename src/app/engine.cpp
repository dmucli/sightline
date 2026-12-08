#include "engine.hpp"

#include "app/resources.hpp"
#include "common/tir_bridge.h"
#include "motion/headphone_motion.hpp"
#include "net/udp_receiver.hpp"
#include "output/filter.hpp"
#include "output/np_bridge.hpp"
#include "output/udp_sender.hpp"
#include "protocol/frame.hpp"
#include "usb/usb_link.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sys/stat.h>
#include <thread>

namespace tir {

namespace {

// AirPods drift log: one CSV row every 10 s while AirPods are streaming, for working out how the yaw drifts.
class DriftLog {
public:
    void write(double t, const HeadphoneDriftStats& d, double outYaw, double stillPct)
    {
        if (!open())
            return;
        char time[32];
        std::time_t now = std::time(nullptr);
        std::strftime(time, sizeof time, "%Y-%m-%dT%H:%M:%S", std::localtime(&now));
        char line[256];
        std::snprintf(line, sizeof line, "%s,%.1f,%.2f,%.2f,%.3f,%.2f,%.2f,%.0f,%.0f,%d,%d\n", time, t, d.rawYaw,
                      outYaw, d.biasDegPerSecond * 60, d.biasOffset, d.pullOffset, stillPct, d.learnedSeconds, d.jumps,
                      d.rejectedChunks);
        out_ << line;
        out_.flush();
    }
    // A manual recentre: how far the view was from the centre is the drift the user saw.
    void recentred(double t, const HeadphoneDriftStats& d, double outYaw)
    {
        if (!open())
            return;
        char line[160];
        std::snprintf(line, sizeof line, "# recentre at %.1f s: view yaw %.2f, raw yaw %.2f\n", t, outYaw, d.rawYaw);
        out_ << line;
        out_.flush();
    }
    static std::string path()
    {
        const char* home = std::getenv("HOME");
        return std::string(home ? home : "/tmp") + "/Library/Logs/Sightline/airpods-drift.csv";
    }

private:
    bool open()
    {
        if (out_.is_open())
            return true;
        if (failed_)
            return false;
        static const char* header =
            "time,seconds,raw_yaw,view_yaw,bias_deg_per_min,bias_removed,pull_removed,still_pct,learned_s,jumps,"
            "rejected_chunks";
        std::string p = path(), dir = p.substr(0, p.rfind('/'));
        mkdir(dir.c_str(), 0755);
        {
            // A log from an older version has other columns: keep it beside the new one.
            std::ifstream old(p);
            std::string first;
            if (old && std::getline(old, first) && first != header)
                std::rename(p.c_str(), (dir + "/airpods-drift.old.csv").c_str());
        }
        struct stat st {};
        bool fresh = stat(p.c_str(), &st) != 0 || st.st_size == 0;
        out_.open(p, std::ios::app);
        if (!out_) {
            failed_ = true;
            return false;
        }
        if (fresh)
            out_ << header << "\n";
        out_ << "# session start\n";
        return true;
    }
    std::ofstream out_;
    bool failed_ = false;
};

std::string signedDegrees(double v, int decimals = 1)
{
    char b[32];
    std::snprintf(b, sizeof b, "%+.*f", decimals, v);
    return b;
}

HeadPose withSigns(HeadPose p, const std::array<int, 6>& s)
{
    p.yaw *= s[0];
    p.pitch *= s[1];
    p.roll *= s[2];
    p.x *= s[3];
    p.y *= s[4];
    p.z *= s[5];
    return p;
}

}  // namespace

Engine::Engine(EngineOptions options)
    : options_(std::move(options)),
      profile_(loadProfile(options_.settings.profile)),
      smoothing_(options_.settings.smoothing),
      axisSign_(options_.settings.axisSign),
      airpodsSign_(options_.settings.airpodsAxisSign),
      airpodsDrift_(options_.settings.airpodsDrift),
      airpodsNeck_(options_.settings.airpodsNeckModel),
      airpodsLearnBias_(options_.settings.airpodsLearnBias),
      airpodsDriftLog_(options_.settings.airpodsDriftLog),
      networkSign_(options_.settings.networkAxisSign)
{
    HeadSource source = options_.settings.source;
    status_.source = source == HeadSource::Auto ? HeadSource::TrackIR : source;
}

Engine::~Engine() = default;

Profile Engine::loadProfile(const std::string& path, std::string* error)
{
    if (path.empty())
        return Profile::linear();
    try {
        return Profile::load(path);
    } catch (const std::exception& e) {
        if (error)
            *error = e.what();
        return Profile::linear();
    }
}

void Engine::setProfile(const Profile& profile)
{
    std::lock_guard<std::mutex> lock(mutex_);
    profile_ = profile;
    outputChanged_ = true;
}

void Engine::setSmoothing(double alpha)
{
    std::lock_guard<std::mutex> lock(mutex_);
    smoothing_ = std::clamp(alpha, 0.0, 0.95);
    outputChanged_ = true;
}

void Engine::setAxisSigns(const std::array<int, 6>& signs)
{
    std::lock_guard<std::mutex> lock(mutex_);
    axisSign_ = signs;
    outputChanged_ = true;
}

void Engine::setAirPodsTuning(const std::array<int, 3>& signs, double driftDegPerSecond, bool neckModel,
                              bool learnBias, bool driftLog)
{
    std::lock_guard<std::mutex> lock(mutex_);
    airpodsSign_ = signs;
    airpodsDrift_ = driftDegPerSecond;
    airpodsNeck_ = neckModel;
    airpodsLearnBias_ = learnBias;
    airpodsDriftLog_ = driftLog;
    outputChanged_ = true;
}

void Engine::setNetworkSigns(const std::array<int, 6>& signs)
{
    std::lock_guard<std::mutex> lock(mutex_);
    networkSign_ = signs;
    outputChanged_ = true;
}

EngineStatus Engine::status() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    EngineStatus s = status_;
    s.paused = paused_;
    return s;
}

void Engine::setState(EngineStatus::State state, const std::string& message)
{
    std::lock_guard<std::mutex> lock(mutex_);
    status_.state = state;
    status_.message = message;
    if (state != EngineStatus::State::Streaming) {
        status_.framesPerSecond = status_.posesPerSecond = 0;
        status_.blobs.clear();
        status_.clipVisible = false;
    }
}

int Engine::run()
{
    std::string error;
    NpBridge bridge;
    if (options_.bridge) {
        if (!bridge.open(error)) {
            log("NPClient bridge disabled: " + error);
        } else {
            log(std::string("bridge: ") + TIR_BRIDGE_UNIX_PATH);
            if (!options_.settings.gameKeys.empty() && !bridge.loadGameKeys(options_.settings.gameKeys, error))
                log("game keys: " + error);
            bridge.setEvents({[this] { recenter_ = true; },
                              [this](uint32_t id) { log("game registered profile id " + std::to_string(id)); },
                              [this](bool on) { log(on ? "game started data transmission" : "game stopped data transmission"); }});
        }
    }
    const Settings& s = options_.settings;
    const bool automatic = s.source == HeadSource::Auto;
    // opentrack output sent to this Mac on the input port would come straight back in as input.
    const bool outputLoops = s.udp && s.udpPort == s.networkPort && isThisMachine(s.udpHost);
    UdpReceiver receiver;
    if (s.source == HeadSource::Network || (automatic && !outputLoops)) {
        if (receiver.open(s.networkPort, s.networkAnyInterface, error))
            log("opentrack input: listening on " +
                (s.networkAnyInterface ? "port " + std::to_string(s.networkPort) + " (this Mac and other devices)"
                                       : "127.0.0.1:" + std::to_string(s.networkPort) + " (this Mac only)"));
        else
            log("opentrack input: " + error);
    } else if (automatic) {
        log("opentrack input is off in Automatic: the opentrack output sends to the same port on this Mac");
    }
    UdpSender udp;
    if (s.udp) {
        if (s.source == HeadSource::Network && outputLoops)
            log("opentrack output is off: it would send to Sightline's own opentrack input (port " +
                std::to_string(s.networkPort) + ")");
        else if (udp.open(s.udpHost, s.udpPort, error))
            log("opentrack UDP: " + s.udpHost + ":" + std::to_string(s.udpPort));
        else
            log("UDP disabled: " + error);
    }

    int result = 0;
    auto lastAttempt = Clock::now() - std::chrono::seconds(10);
    while (!stop_) {
        if (Clock::now() - lastAttempt >= std::chrono::seconds(1)) {
            lastAttempt = Clock::now();
            HeadSource use = s.source;
            // Automatic: the camera if plugged in, else AirPods (which hand over to opentrack data when they send
            // nothing), or straight to opentrack data when a loop handed over or this Mac cannot use AirPods.
            if (automatic) {
                if (cameraConnected())
                    use = HeadSource::TrackIR;
                else if (receiver.isOpen() && (autoNext_ == HeadSource::Network || !HeadphoneMotion::supported()))
                    use = HeadSource::Network;
                else
                    use = HeadSource::AirPods;
                autoNext_ = HeadSource::Auto;
            }
            result = use == HeadSource::AirPods   ? runAirPods(bridge, udp, receiver)
                   : use == HeadSource::Network ? runNetwork(bridge, udp, receiver)
                                                : runCamera(bridge, udp);
            if (!options_.waitForCamera || stop_)
                break;
        }
        // Waiting for a camera: keep the bridge alive so games see a running (idle) TrackIR.
        bridge.pollCommands();
        bridge.heartbeat();
        bridge.publishNative(HeadPose{}, 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    setState(EngineStatus::State::Stopped, "stopped");
    return stop_ ? 0 : result;
}

bool Engine::cameraConnected() const
{
    for (const auto& d : UsbLink::enumerate()) {
        const CameraModel* m = findCameraModel(d.productId);
        if (m && m->supported && (!options_.productId || options_.productId == d.productId))
            return true;
    }
    return false;
}

int Engine::runCamera(NpBridge& bridge, UdpSender& udp)
{
    const Settings& s = options_.settings;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.source = HeadSource::TrackIR;
    }
    auto devices = UsbLink::enumerate();
    const UsbDeviceInfo* chosen = nullptr;
    for (const auto& d : devices) {
        const CameraModel* m = findCameraModel(d.productId);
        if (m && m->supported && (!options_.productId || options_.productId == d.productId)) {
            chosen = &d;
            break;
        }
    }
    if (!chosen) {
        setState(EngineStatus::State::NoCamera, "no supported TrackIR camera found");
        return 1;
    }
    const CameraModel& model = *findCameraModel(chosen->productId);
    setState(EngineStatus::State::Connecting, model.name);

    std::string error;
    auto link = UsbLink::open(*chosen, error);
    if (!link) {
        setState(EngineStatus::State::Failed, std::string("cannot open ") + model.name + ": " + error);
        log(status().message);
        return 1;
    }
    log(std::string(model.name) + " (" + model.libraryClass + ") serial " + chosen->serial + ", " +
        link->describeEndpoints());

    std::vector<std::string> messages;
    DriverResources resources = loadDriverResources(model, messages);
    for (const auto& m : messages)
        log(m);

    uint32_t serial = uint32_t(std::strtoul(chosen->serial.c_str(), nullptr, 10));
    LensModel lens = lensFor(model, serial);
    lens.focalPx *= s.focalScale;
    PoseTracker tracker(lens, MarkerModel::triangle(s.clipLeg, s.clipBase, s.clipType));
    Recentering centre(s.pivot);

    Profile profile;
    PoseFilter filter;
    std::array<int, 6> signs{};
    auto reloadOutput = [&] {
        std::lock_guard<std::mutex> lock(mutex_);
        profile = profile_;
        filter.setSmoothing(smoothing_);
        signs = axisSign_;
        outputChanged_ = false;
    };
    reloadOutput();
    log("profile: " + profile.name);

    auto driver = makeCameraDriver(model, *link, resources);
    driver->log = [this](const std::string& m) { log("camera: " + m); };
    driver->applySettings(s.camera);
    driver->connect();
    driver->start();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.sensorWidth = model.width;
        status_.sensorHeight = model.height;
    }

    int dumped = 0;
    unsigned frames = 0, poses = 0;
    HeadPose out, frozen;
    bool wasPaused = false;
    uint32_t lastFlags = 0;
    auto lastStats = Clock::now(), lastBeat = Clock::now(), lastPose = Clock::now(), lastFiltered = Clock::now();
    Frame frame;
    std::vector<uint8_t> packet;
    int result = 0;
    while (!stop_) {
        if (link->waitPacket(packet, std::chrono::milliseconds(10))) {
            if (onPacket && dumped < options_.dumpPackets) {
                onPacket(packet.data(), packet.size());
                dumped++;
            }
            if (classifyPacket(packet.data(), packet.size()) == PacketKind::Frame) {
                if (decodeFrame(packet.data(), packet.size(), model.width, model.height, frame)) {
                    frames++;
                    auto blobs = extractBlobs(frame.segments);
                    std::sort(blobs.begin(), blobs.end(), [](const Blob& a, const Blob& b) { return a.weight > b.weight; });
                    if (blobs.size() > 16)
                        blobs.resize(16);
                    auto pose = tracker.update(blobs);
                    bool paused = paused_;
                    if (outputChanged_)
                        reloadOutput();
                    HeadPose measured;
                    if (pose) {
                        poses++;
                        lastPose = Clock::now();
                        if (!centre.centred() || recenter_.exchange(false)) {
                            centre.recenter(*pose);
                            tracker.setReference(*pose);
                        }
                        measured = centre.relative(*pose);
                        auto now = Clock::now();
                        double dt = std::chrono::duration<double>(now - lastFiltered).count();
                        lastFiltered = now;
                        out = profile.apply(filter.step(withSigns(measured, signs), dt));
                    }
                    if (paused && !wasPaused)
                        frozen = out;
                    wasPaused = paused;
                    const HeadPose& published = paused ? frozen : out;
                    if (pose || paused) {
                        bridge.publish(published, true);
                        udp.send(published);
                    }
                    uint32_t flags = (pose ? TIR_POSE_TRACKING : 0) | (paused ? TIR_POSE_PAUSED | TIR_POSE_TRACKING : 0);
                    // Brief dropouts (a marker blinking out) keep the last pose rather than snapping the view back.
                    if (!pose && !paused && Clock::now() - lastPose < std::chrono::milliseconds(500))
                        flags = lastFlags;
                    bridge.publishNative(published, flags);
                    lastFlags = flags;

                    std::lock_guard<std::mutex> lock(mutex_);
                    status_.blobs = std::move(blobs);
                    status_.clipVisible = bool(pose);
                    if (pose) {
                        status_.measured = measured;
                        status_.distanceCm = pose->translation.norm() / 10.0;
                        status_.poseCounter++;
                    }
                    status_.output = published;
                }
            } else {
                driver->handleReply(packet.data(), packet.size());
            }
        }
        auto now = Clock::now();
        driver->tick(now);
        bridge.pollCommands();
        if (now - lastBeat > std::chrono::milliseconds(100)) {
            bridge.heartbeat();
            lastBeat = now;
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            status_.cameraState = driver->describeState();
            if (driver->streaming() && status_.state != EngineStatus::State::Streaming) {
                status_.state = EngineStatus::State::Streaming;
                status_.message = model.name;
            }
        }
        if (link->disconnected()) {
            log("camera disconnected");
            setState(EngineStatus::State::NoCamera, "camera disconnected");
            result = 1;
            break;
        }
        if (driver->failed()) {
            log("camera initialisation failed");
            setState(EngineStatus::State::Failed, "camera initialisation failed");
            result = 1;
            break;
        }
        if (now - lastStats >= std::chrono::seconds(1)) {
            EngineStatus snapshot;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                status_.framesPerSecond = frames;
                status_.posesPerSecond = poses;
                snapshot = status_;
            }
            snapshot.paused = paused_;
            if (onSecond)
                onSecond(snapshot);
            frames = poses = 0;
            lastStats = now;
        }
    }
    if (!link->disconnected())
        driver->shutdown();
    bridge.publishNative(HeadPose{}, 0);
    return result;
}

// AirPods: CoreMotion delivers the headphones' attitude at about 25 Hz. The loop ticks at about 100 Hz and feeds the
// latest sample to the adaptive filter each tick, so the view glides between samples instead of moving in 25 Hz steps.
// The outputs are the same as for the camera, so the X-Plane plugin, Wine games and opentrack need no changes.
int Engine::runAirPods(NpBridge& bridge, UdpSender& udp, UdpReceiver& receiver)
{
    using State = EngineStatus::State;
    State shownState = State::Starting;
    std::string shownMessage;
    auto show = [&](State state, const std::string& message) {
        if (state == shownState && message == shownMessage)
            return;
        if (state == State::Failed || shownState == State::Failed || state == State::Streaming)
            log("AirPods: " + message);
        shownState = state;
        shownMessage = message;
        setState(state, message);
    };

    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.source = HeadSource::AirPods;
    }
    // Automatic: hand over to the camera as soon as one is plugged in (checked every 2 s).
    const bool automatic = options_.settings.source == HeadSource::Auto;
    auto lastCameraCheck = Clock::now();
    auto cameraArrived = [&] {
        if (!automatic || Clock::now() - lastCameraCheck < std::chrono::seconds(2))
            return false;
        lastCameraCheck = Clock::now();
        if (!cameraConnected())
            return false;
        log("TrackIR camera plugged in: switching from AirPods to the camera");
        return true;
    };

    auto idle = [&] {
        bridge.pollCommands();
        bridge.heartbeat();
        bridge.publishNative(HeadPose{}, 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    };
    if (!HeadphoneMotion::supported()) {
        show(State::Failed, "AirPods head tracking needs macOS 14 or later");
        while (options_.waitForCamera && !stop_) {
            if (cameraArrived())
                return 0;
            idle();
        }
        return 1;
    }

    HeadphoneMotion motion;
    motion.start();
    log("AirPods: waiting for headphones with head tracking");

    HeadphoneTracker tracker;
    Profile profile;
    PoseFilter filter;
    std::array<int, 6> signs{};
    bool driftLogOn = false;
    DriftLog driftLog;
    bool neck = false;
    auto reloadOutput = [&] {
        std::lock_guard<std::mutex> lock(mutex_);
        profile = profile_;
        filter.setSmoothing(smoothing_);
        signs = {airpodsSign_[0], airpodsSign_[1], airpodsSign_[2], 1, 1, 1};
        tracker.setDriftRate(airpodsDrift_);
        tracker.setLearnBias(airpodsLearnBias_);
        driftLogOn = airpodsDriftLog_;
        neck = airpodsNeck_;
        outputChanged_ = false;
    };
    reloadOutput();
    log("profile: " + profile.name);

    const auto tick = std::chrono::milliseconds(10);
    auto now = Clock::now();
    auto lastSample = now - std::chrono::hours(1), lastFiltered = now, lastStats = now, lastBeat = now,
         lastRestart = now, lastPermissionCheck = now - std::chrono::hours(1);
    std::vector<HeadphoneSample> samples;
    HeadPose measured, out, frozen;
    bool haveSample = false, wasPaused = false, connected = false, available = true;
    auto permission = HeadphoneMotion::Permission::NotDetermined;
    unsigned count = 0;
    int result = 0;
    const auto start = now;
    auto lastDriftRow = now, lastDriftLine = now;
    double stillAtRow = 0, totalAtRow = 0, stillAtLine = 0, totalAtLine = 0;
    int jumpsLogged = 0;
    unsigned retries = 0;
    auto since = [&](Clock::time_point t) { return std::chrono::duration<double>(t - start).count(); };
    // Automatic: opentrack data takes over when the AirPods have sent nothing for 2 s.
    auto lastPacket = now - std::chrono::hours(1);
    HeadPose packet;
    while (!stop_) {
        motion.wait(samples, tick);
        now = Clock::now();
        if (automatic && receiver.receive(packet, std::chrono::milliseconds(0)) > 0)
            lastPacket = now;
        HeadphoneMotion::Status ms = motion.status();
        available = ms.available;
        connected = ms.connected;
        if (ms.connects) {
            log("AirPods connected");
            tracker.recenter();  // a new connection starts a new reference frame
        }
        if (ms.disconnects)
            log("AirPods disconnected");
        if (now - lastPermissionCheck >= std::chrono::seconds(1)) {
            permission = HeadphoneMotion::permission();
            lastPermissionCheck = now;
        }
        if (outputChanged_)
            reloadOutput();
        if (recenter_.exchange(false)) {
            if (haveSample && now - lastSample < std::chrono::milliseconds(500)) {
                const HeadphoneDriftStats& d = tracker.stats();
                log("AirPods: recentred, the view was " + signedDegrees(measured.yaw) + "° off in yaw (bias " +
                    signedDegrees(d.biasDegPerSecond * 60, 2) + "°/min)");
                if (driftLogOn)
                    driftLog.recentred(since(now), d, measured.yaw);
            }
            tracker.recenter();
        }

        for (const auto& sample : samples) {
            double t = std::chrono::duration<double>(sample.time.time_since_epoch()).count();
            // After the Invert boxes, so the neck model, the Live View and the curve editor use the corrected angles.
            measured = withSigns(tracker.update(sample.attitude, t), signs);
            if (neck)
                measured = withNeckModel(measured);
            haveSample = true;
            lastSample = now;
            count++;
        }
        bool live = haveSample && now - lastSample < std::chrono::milliseconds(500);

        if (live) {
            const HeadphoneDriftStats& d = tracker.stats();
            if (d.jumps > jumpsLogged) {
                log("AirPods: the attitude jumped (CoreMotion reset its reference); recentre if the view is off");
                jumpsLogged = d.jumps;
            }
            auto pct = [&](double still, double total) {
                return d.totalSeconds > total ? 100 * (d.stillSeconds - still) / (d.totalSeconds - total) : 0.0;
            };
            if (now - lastDriftRow >= std::chrono::seconds(10)) {
                if (driftLogOn)
                    driftLog.write(since(now), d, measured.yaw, pct(stillAtRow, totalAtRow));
                stillAtRow = d.stillSeconds;
                totalAtRow = d.totalSeconds;
                lastDriftRow = now;
            }
            if (now - lastDriftLine >= std::chrono::seconds(60)) {
                char line[200];
                std::snprintf(line, sizeof line,
                              "AirPods drift: bias %+.2f°/min (learned from %.0f s still), removed %+.1f° bias "
                              "%+.1f° pull, still %.0f%% of the last minute",
                              d.biasDegPerSecond * 60, d.learnedSeconds, d.biasOffset, d.pullOffset,
                              pct(stillAtLine, totalAtLine));
                log(line);
                stillAtLine = d.stillSeconds;
                totalAtLine = d.totalSeconds;
                lastDriftLine = now;
            }
        }

        // dt must stay above 0 (the filter treats 0 as a restart), so it steps at most once per tick.
        double dt = std::chrono::duration<double>(now - lastFiltered).count();
        bool stepped = dt >= 0.008;
        if (stepped) {
            lastFiltered = now;
            if (live)
                out = profile.apply(filter.step(measured, dt));
        }
        bool paused = paused_;
        if (paused && !wasPaused)
            frozen = out;
        wasPaused = paused;
        const HeadPose& published = paused ? frozen : out;
        if (stepped) {
            if (live || paused) {
                bridge.publish(published, true);
                udp.send(published);
            }
            uint32_t flags = (live ? TIR_POSE_TRACKING : 0) | (paused ? TIR_POSE_PAUSED | TIR_POSE_TRACKING : 0);
            bridge.publishNative(published, flags);
        }
        bridge.pollCommands();
        if (now - lastBeat > std::chrono::milliseconds(100)) {
            bridge.heartbeat();
            lastBeat = now;
        }

        // No motion: the headphones are off, asleep, on another device, or CoreMotion missed them (it often does not
        // report headphones that were already connected). Keep trying every 3 s, with a new manager every fourth
        // try, and at once when the sound output changes.
        if (live) {
            retries = 0;
        } else if (ms.outputChanges || now - lastRestart >= std::chrono::seconds(3)) {
            if (ms.outputChanges || ++retries % 4 == 0)
                motion.reset();
            else
                motion.restart();
            lastRestart = now;
        }

        if (!available)
            show(State::Failed, "this Mac cannot read headphone motion");
        else if (permission == HeadphoneMotion::Permission::Denied)
            show(State::Failed, "Motion & Fitness access is off (System Settings > Privacy & Security > Motion & "
                                "Fitness)");
        else if (live)
            show(State::Streaming, "AirPods");
        else if (connected)
            show(State::Connecting, "AirPods connected, waiting for motion (play some audio through them)");
        else
            show(State::NoCamera, "AirPods not connected, or not the Mac's audio output");
        if (!options_.waitForCamera && shownState == State::Failed) {
            result = 1;
            break;
        }
        if (cameraArrived())
            break;
        if (automatic && now - lastPacket < std::chrono::milliseconds(500) &&
            now - std::max(lastSample, start) >= std::chrono::seconds(2)) {
            log("opentrack data is arriving and the AirPods send nothing: switching to the opentrack input");
            autoNext_ = HeadSource::Network;
            break;
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            status_.clipVisible = live;
            status_.distanceCm = 0;
            if (!samples.empty()) {
                status_.measured = measured;
                status_.poseCounter++;
            }
            status_.output = published;
        }
        if (now - lastStats >= std::chrono::seconds(1)) {
            EngineStatus snapshot;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                status_.framesPerSecond = status_.posesPerSecond = shownState == State::Streaming ? count : 0;
                snapshot = status_;
            }
            snapshot.paused = paused_;
            if (onSecond)
                onSecond(snapshot);
            count = 0;
            lastStats = now;
        }
    }
    motion.stop();
    bridge.publishNative(HeadPose{}, 0);
    return result;
}

// opentrack / phone input: packets arrive at the sender's rate (phone apps send about 30 to 60 a second, opentrack up
// to 250). As with the AirPods, the loop ticks at about 100 Hz and steps the filter with the newest pose each tick.
int Engine::runNetwork(NpBridge& bridge, UdpSender& udp, UdpReceiver& receiver)
{
    using State = EngineStatus::State;
    const Settings& s = options_.settings;
    State shownState = State::Starting;
    std::string shownMessage, loggedSender;
    auto show = [&](State state, const std::string& message) {
        if (state == shownState && message == shownMessage)
            return;
        if (state == State::Failed)
            log("opentrack input: " + message);
        shownState = state;
        shownMessage = message;
        setState(state, message);
    };

    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.source = HeadSource::Network;
        status_.distanceCm = 0;
    }
    const bool automatic = s.source == HeadSource::Auto;
    auto lastCameraCheck = Clock::now();
    auto cameraArrived = [&] {
        if (!automatic || Clock::now() - lastCameraCheck < std::chrono::seconds(2))
            return false;
        lastCameraCheck = Clock::now();
        if (!cameraConnected())
            return false;
        log("TrackIR camera plugged in: switching from the opentrack input to the camera");
        return true;
    };
    // Automatic: AirPods come before opentrack data, so watch for them and hand over once they have sent motion for
    // a second (a short burst while they connect does not count).
    std::unique_ptr<HeadphoneMotion> airpods;
    if (automatic && HeadphoneMotion::supported()) {
        airpods = std::make_unique<HeadphoneMotion>();
        airpods->start();
    }
    std::vector<HeadphoneSample> airpodsSamples;
    unsigned airpodsRetries = 0;

    NetworkTracker tracker;
    Profile profile;
    PoseFilter filter;
    std::array<int, 6> signs{};
    auto reloadOutput = [&] {
        std::lock_guard<std::mutex> lock(mutex_);
        profile = profile_;
        filter.setSmoothing(smoothing_);
        signs = networkSign_;
        outputChanged_ = false;
    };
    reloadOutput();
    log("profile: " + profile.name);

    const auto tick = std::chrono::milliseconds(10);
    const std::string where = (s.networkAnyInterface ? "port " : "127.0.0.1:") + std::to_string(s.networkPort);
    auto now = Clock::now();
    auto lastPacket = now - std::chrono::hours(1), lastFiltered = now, lastStats = now, lastBeat = now,
         lastOpen = now, lastAirpods = now - std::chrono::hours(1), airpodsSince = now, lastAirpodsRestart = now;
    HeadPose raw, measured, out, frozen;
    bool havePacket = false, wasPaused = false;
    std::string openError;
    unsigned count = 0;
    int result = 0;
    while (!stop_) {
        // Only when the tracker was chosen by hand: the port may be free again (opentrack quit), so keep trying.
        if (!receiver.isOpen() && (openError.empty() || now - lastOpen >= std::chrono::seconds(2))) {
            lastOpen = now;
            if (receiver.open(s.networkPort, s.networkAnyInterface, openError))
                log("opentrack input: listening on " + where);
            else if (openError.empty())
                openError = "cannot listen on " + where;
        }
        int n = receiver.receive(raw, tick);
        if (!receiver.isOpen())
            std::this_thread::sleep_for(tick);
        now = Clock::now();
        if (outputChanged_)
            reloadOutput();
        if (recenter_.exchange(false))
            tracker.recenter();  // the next packet becomes the centre
        if (n > 0) {
            // After the Invert boxes, so the Live View and the curve editor show the corrected directions.
            measured = withSigns(tracker.update(raw), signs);
            havePacket = true;
            lastPacket = now;
            count += unsigned(n);
            if (receiver.lastSender() != loggedSender) {
                loggedSender = receiver.lastSender();
                log("opentrack input: receiving from " + loggedSender);
            }
        }
        bool live = havePacket && now - lastPacket < std::chrono::milliseconds(500);

        // dt must stay above 0 (the filter treats 0 as a restart), so it steps at most once per tick.
        double dt = std::chrono::duration<double>(now - lastFiltered).count();
        bool stepped = dt >= 0.008;
        if (stepped) {
            lastFiltered = now;
            if (live)
                out = profile.apply(filter.step(measured, dt));
        }
        bool paused = paused_;
        if (paused && !wasPaused)
            frozen = out;
        wasPaused = paused;
        const HeadPose& published = paused ? frozen : out;
        if (stepped) {
            if (live || paused) {
                bridge.publish(published, true);
                udp.send(published);
            }
            uint32_t flags = (live ? TIR_POSE_TRACKING : 0) | (paused ? TIR_POSE_PAUSED | TIR_POSE_TRACKING : 0);
            bridge.publishNative(published, flags);
        }
        bridge.pollCommands();
        if (now - lastBeat > std::chrono::milliseconds(100)) {
            bridge.heartbeat();
            lastBeat = now;
        }

        if (!receiver.isOpen())
            show(State::Failed, openError);
        else if (live)
            show(State::Streaming, "opentrack from " + receiver.lastSender());
        else if (havePacket)
            show(State::Connecting, "opentrack data stopped; waiting on " + where);
        else
            show(State::NoCamera, "Waiting for opentrack data on " + where);
        if (!options_.waitForCamera && shownState == State::Failed) {
            result = 1;
            break;
        }
        if (cameraArrived())
            break;
        if (airpods) {
            airpods->wait(airpodsSamples, std::chrono::milliseconds(0));
            HeadphoneMotion::Status ms = airpods->status();
            if (!airpodsSamples.empty()) {
                if (now - lastAirpods > std::chrono::milliseconds(500))
                    airpodsSince = now;
                lastAirpods = now;
                if (now - airpodsSince >= std::chrono::seconds(1)) {
                    log("AirPods are sending motion: switching from the opentrack input to AirPods");
                    autoNext_ = HeadSource::AirPods;
                    break;
                }
            } else if (now - lastAirpods > std::chrono::milliseconds(500) &&
                       (ms.outputChanges || now - lastAirpodsRestart >= std::chrono::seconds(3))) {
                // The same retries as the AirPods loop: CoreMotion often misses headphones that are already on.
                if (ms.outputChanges || ++airpodsRetries % 4 == 0)
                    airpods->reset();
                else
                    airpods->restart();
                lastAirpodsRestart = now;
            }
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            status_.clipVisible = live;
            if (n > 0) {
                status_.measured = measured;
                status_.poseCounter++;
            }
            status_.output = published;
        }
        if (now - lastStats >= std::chrono::seconds(1)) {
            EngineStatus snapshot;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                status_.framesPerSecond = status_.posesPerSecond = live ? count : 0;
                snapshot = status_;
            }
            snapshot.paused = paused_;
            if (onSecond)
                onSecond(snapshot);
            count = 0;
            lastStats = now;
        }
    }
    bridge.publishNative(HeadPose{}, 0);
    return result;
}

}  // namespace tir
