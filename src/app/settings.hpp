// User settings shared by the CLI, the menu-bar app and `sightline check`:
// ~/Library/Application Support/Sightline/settings.ini, one `key = value` per line.
#pragma once

#include "protocol/camera.hpp"
#include "vision/pose.hpp"

#include <array>
#include <string>

namespace tir {

// Which head tracker drives the outputs. Network: opentrack "UDP over network" data from opentrack or a phone app.
// Auto: the TrackIR camera while one is plugged in, else AirPods while they send motion, else opentrack data.
enum class HeadSource { TrackIR = 0, AirPods = 1, Auto = 2, Network = 3 };

struct Settings {
    HeadSource source = HeadSource::TrackIR;
    std::string profile;                  // TrackIR profile XML; empty = 1:1 curves
    double smoothing = 0.3;               // 0..0.95
    ClipType clipType = ClipType::TrackClip;
    double clipLeg = 116.052, clipBase = 69.621;  // mm
    Vec3 pivot{};                         // head pivot relative to the clip centre, mm
    CameraSettings camera;                // threshold, exposure, IR intensity
    bool udp = false;                     // opentrack "UDP over network" output
    std::string udpHost = "127.0.0.1";
    int udpPort = 4242;
    std::string gameKeys;                 // CSV for TrackIR Enhanced titles
    // Hardware corrections written by `sightline check`, applied before the profile.
    std::array<int, 6> axisSign{{1, 1, 1, 1, 1, 1}};  // yaw, pitch, roll, x, y, z
    double focalScale = 1.0;              // multiplies the lens focal length
    std::string hotkeyRecenter = "F12";   // menu-bar app; "none" disables
    std::string hotkeyPause = "F9";
    std::string hotkeySource = "none";    // switches to the next tracker
    // AirPods: direction fixes for yaw, pitch, roll, and the yaw drift correction in degrees per second (0 = off).
    std::array<int, 3> airpodsAxisSign{{1, 1, 1}};
    double airpodsDrift = 0;
    bool airpodsNeckModel = false;        // add the small eye movement of a head turning about the neck
    // AirPods: learn the yaw gyro drift while the head is still, and write the drift log
    // (~/Library/Logs/Sightline/airpods-drift.csv).
    bool airpodsLearnBias = true;
    bool airpodsDriftLog = false;
    // opentrack / phone input: the UDP port to listen on, whether other devices (a phone) may send, and direction
    // fixes for yaw, pitch, roll, x, y, z.
    int networkPort = 4242;
    bool networkAnyInterface = false;
    std::array<int, 6> networkAxisSign{{1, 1, 1, 1, 1, 1}};

    static std::string defaultPath();     // resourceDirectory() + "/settings.ini"
    // Missing file or keys keep the defaults; unknown keys are ignored.
    static Settings load(const std::string& path = defaultPath());
    bool save(const std::string& path = defaultPath()) const;
};

// User profiles live here (TrackIR's own are copied in by `extract-fpga`).
std::string profileDirectory();

}  // namespace tir
