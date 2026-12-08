// opentrack "UDP over network" input: the same 48-byte packet UdpSender writes (six little-endian doubles x, y, z in
// cm, yaw, pitch, roll in degrees). opentrack's own UDP output sends it, and so do phone apps such as SmoothTrack, so
// any of them can be the head tracker.
#pragma once

#include "vision/pose.hpp"

#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

namespace tir {

constexpr size_t kOpentrackPacketSize = 6 * sizeof(double);

// Decodes one packet. False for another size, or for values that are not finite or not plausible (angles beyond
// ±360°, positions beyond ±10 m), so a stray packet from something else on the port cannot throw the view around.
bool parseOpentrackPacket(const void* data, size_t size, HeadPose& pose);

class UdpReceiver {
public:
    UdpReceiver() = default;
    ~UdpReceiver();
    UdpReceiver(const UdpReceiver&) = delete;
    UdpReceiver& operator=(const UdpReceiver&) = delete;

    // anyInterface false: only apps on this Mac can send (127.0.0.1). true: every network, for a phone on the Wi-Fi.
    bool open(int port, bool anyInterface, std::string& error);
    void close();
    bool isOpen() const { return fd_ >= 0; }
    int port() const { return port_; }

    // Waits up to `timeout` for data, then reads everything queued. Returns how many valid packets arrived and puts
    // the newest in `latest`; packets of the wrong size or with implausible values are counted in rejected().
    int receive(HeadPose& latest, std::chrono::milliseconds timeout);
    const std::string& lastSender() const { return sender_; }  // address of the newest valid packet
    unsigned rejected() const { return rejected_; }

private:
    int fd_ = -1;
    int port_ = 0;
    std::string sender_;
    unsigned rejected_ = 0;
};

// IPv4 addresses of this machine's active network connections (no loopback or self-assigned 169.254.x.x), for
// "type this address into the phone app".
std::vector<std::string> localAddresses();

// True when `host` is this machine: a loopback name or address, or one of localAddresses().
bool isThisMachine(const std::string& host);

// The received pose relative to a centre the user picks. The first packet becomes the centre, and recenter() makes
// the next one the centre. Yaw and roll are wrapped to ±180° after the subtraction.
class NetworkTracker {
public:
    void recenter() { pending_ = true; }
    HeadPose update(const HeadPose& raw);

private:
    bool pending_ = true;
    HeadPose centre_;
};

}  // namespace tir
