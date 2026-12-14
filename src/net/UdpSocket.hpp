#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace nd::net {

struct UdpEndpoint {
    std::string ip;
    uint16_t port = 0;

    bool operator==(const UdpEndpoint& other) const noexcept {
        return port == other.port && ip == other.ip;
    }
    bool operator!=(const UdpEndpoint& other) const noexcept {
        return !(*this == other);
    }
};

/// Cross-platform non-blocking IPv4 UDP socket (WinSock2 on Windows, POSIX elsewhere).
class UdpSocket {
public:
    UdpSocket() = default;
    ~UdpSocket();

    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;
    UdpSocket(UdpSocket&& other) noexcept;
    UdpSocket& operator=(UdpSocket&& other) noexcept;

    bool open(bool reuse_addr = true, bool broadcast = false);
    bool bind(uint16_t port = 0);
    void close();

    bool is_open() const noexcept { return handle_ != kInvalidHandle; }
    uint16_t bound_port() const noexcept { return bound_port_; }

    bool send_to(const void* data, size_t len, const std::string& ip, uint16_t port) const;

    /// Returns bytes received (> 0), 0 if no packet available (EWOULDBLOCK), or -1 on error.
    int recv_from(void* buf, size_t max_len, UdpEndpoint& out_sender) const;

private:
#ifdef _WIN32
    using SocketHandle = uintptr_t;
    static constexpr SocketHandle kInvalidHandle = ~uintptr_t(0);
#else
    using SocketHandle = int;
    static constexpr SocketHandle kInvalidHandle = -1;
#endif

    SocketHandle handle_ = kInvalidHandle;
    uint16_t bound_port_ = 0;
};

} // namespace nd::net
