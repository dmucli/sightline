#include "udp_receiver.hpp"

#include <cerrno>
#include <cmath>
#include <cstring>

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace tir {

bool parseOpentrackPacket(const void* data, size_t size, HeadPose& pose)
{
    if (size != kOpentrackPacketSize)
        return false;
    double v[6];
    std::memcpy(v, data, sizeof v);  // little-endian on every Mac, as on the senders
    for (int i = 0; i < 6; i++) {
        double limit = i < 3 ? 1000.0 : 360.0;
        if (!std::isfinite(v[i]) || std::fabs(v[i]) > limit)
            return false;
    }
    pose.x = v[0];
    pose.y = v[1];
    pose.z = v[2];
    pose.yaw = v[3];
    pose.pitch = v[4];
    pose.roll = v[5];
    return true;
}

UdpReceiver::~UdpReceiver()
{
    close();
}

bool UdpReceiver::open(int port, bool anyInterface, std::string& error)
{
    close();
    if (port <= 0 || port > 65535) {
        error = "port " + std::to_string(port) + " is not a valid port";
        return false;
    }
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        error = std::string("cannot create UDP socket: ") + std::strerror(errno);
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(uint16_t(port));
    addr.sin_addr.s_addr = htonl(anyInterface ? INADDR_ANY : INADDR_LOOPBACK);
    if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0) {
        int e = errno;
        ::close(fd);
        error = "cannot listen on port " + std::to_string(port) + ": " + std::strerror(e);
        if (e == EADDRINUSE)
            error += " (another program, perhaps opentrack, is using it)";
        return false;
    }
    fd_ = fd;
    port_ = port;
    return true;
}

void UdpReceiver::close()
{
    if (fd_ >= 0)
        ::close(fd_);
    fd_ = -1;
}

int UdpReceiver::receive(HeadPose& latest, std::chrono::milliseconds timeout)
{
    if (fd_ < 0)
        return 0;
    pollfd p{fd_, POLLIN, 0};
    if (poll(&p, 1, int(timeout.count())) <= 0)
        return 0;
    int count = 0;
    unsigned char buf[512];
    for (;;) {
        sockaddr_in from{};
        socklen_t fromLen = sizeof from;
        ssize_t n = recvfrom(fd_, buf, sizeof buf, MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (n < 0)
            break;
        HeadPose pose;
        if (!parseOpentrackPacket(buf, size_t(n), pose)) {
            rejected_++;
            continue;
        }
        latest = pose;
        count++;
        char text[INET_ADDRSTRLEN] = "";
        if (from.sin_family == AF_INET && inet_ntop(AF_INET, &from.sin_addr, text, sizeof text))
            sender_ = text;
    }
    return count;
}

std::vector<std::string> localAddresses()
{
    std::vector<std::string> out;
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0)
        return out;
    for (ifaddrs* i = list; i; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP) ||
            (i->ifa_flags & IFF_LOOPBACK))
            continue;
        const in_addr& a = reinterpret_cast<const sockaddr_in*>(i->ifa_addr)->sin_addr;
        if ((ntohl(a.s_addr) >> 16) == 0xA9FE)  // 169.254.x.x: no real network behind it
            continue;
        char text[INET_ADDRSTRLEN];
        if (inet_ntop(AF_INET, &a, text, sizeof text)) {
            std::string s = text;
            bool seen = false;
            for (const auto& o : out)
                seen = seen || o == s;
            if (!seen)
                out.push_back(s);
        }
    }
    freeifaddrs(list);
    return out;
}

bool isThisMachine(const std::string& host)
{
    if (host == "localhost" || host == "::1" || host == "0.0.0.0" || host.rfind("127.", 0) == 0)
        return true;
    for (const auto& a : localAddresses())
        if (a == host)
            return true;
    return false;
}

namespace {

double wrap180(double degrees)
{
    double d = std::fmod(degrees + 180.0, 360.0);
    if (d < 0)
        d += 360.0;
    return d - 180.0;
}

}  // namespace

HeadPose NetworkTracker::update(const HeadPose& raw)
{
    if (pending_) {
        centre_ = raw;
        pending_ = false;
    }
    HeadPose p;
    p.yaw = wrap180(raw.yaw - centre_.yaw);
    p.pitch = raw.pitch - centre_.pitch;
    p.roll = wrap180(raw.roll - centre_.roll);
    p.x = raw.x - centre_.x;
    p.y = raw.y - centre_.y;
    p.z = raw.z - centre_.z;
    return p;
}

}  // namespace tir
