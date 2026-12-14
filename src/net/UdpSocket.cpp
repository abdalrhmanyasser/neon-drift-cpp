#include "net/UdpSocket.hpp"

#ifdef _WIN32
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  include <atomic>
#else
#  include <arpa/inet.h>
#  include <cerrno>
#  include <fcntl.h>
#  include <netinet/in.h>
#  include <sys/socket.h>
#  include <unistd.h>
#endif

#include <cstring>

namespace nd::net {

namespace {

#ifdef _WIN32
class WsaLifetime {
public:
    static void add_ref() {
        if (ref_count_.fetch_add(1, std::memory_order_relaxed) == 0) {
            WSADATA wsa{};
            WSAStartup(MAKEWORD(2, 2), &wsa);
        }
    }
    static void release() {
        if (ref_count_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            WSACleanup();
        }
    }
private:
    static inline std::atomic<int> ref_count_{0};
};
#endif

} // namespace

UdpSocket::~UdpSocket() {
    close();
}

UdpSocket::UdpSocket(UdpSocket&& other) noexcept
    : handle_(other.handle_), bound_port_(other.bound_port_) {
    other.handle_ = kInvalidHandle;
    other.bound_port_ = 0;
}

UdpSocket& UdpSocket::operator=(UdpSocket&& other) noexcept {
    if (this != &other) {
        close();
        handle_ = other.handle_;
        bound_port_ = other.bound_port_;
        other.handle_ = kInvalidHandle;
        other.bound_port_ = 0;
    }
    return *this;
}

bool UdpSocket::open(bool reuse_addr, bool broadcast) {
    close();
#ifdef _WIN32
    WsaLifetime::add_ref();
    SOCKET s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) {
        WsaLifetime::release();
        return false;
    }
    if (reuse_addr) {
        BOOL opt = TRUE;
        ::setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));
    }
    if (broadcast) {
        BOOL opt = TRUE;
        ::setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&opt), sizeof(opt));
    }
    u_long nonblock = 1;
    if (::ioctlsocket(s, FIONBIO, &nonblock) != 0) {
        ::closesocket(s);
        WsaLifetime::release();
        return false;
    }
    handle_ = static_cast<SocketHandle>(s);
#else
    int s = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) {
        return false;
    }
    if (reuse_addr) {
        int opt = 1;
        ::setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
#  ifdef SO_REUSEPORT
        ::setsockopt(s, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt));
#  endif
    }
    if (broadcast) {
        int opt = 1;
        ::setsockopt(s, SOL_SOCKET, SO_BROADCAST, &opt, sizeof(opt));
    }
    int flags = ::fcntl(s, F_GETFL, 0);
    if (flags < 0 || ::fcntl(s, F_SETFL, flags | O_NONBLOCK) < 0) {
        ::close(s);
        return false;
    }
    handle_ = s;
#endif
    bound_port_ = 0;
    return true;
}

bool UdpSocket::bind(uint16_t port) {
    if (!is_open()) {
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

#ifdef _WIN32
    SOCKET s = static_cast<SOCKET>(handle_);
    if (::bind(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        return false;
    }
    sockaddr_in bound{};
    int len = sizeof(bound);
    if (::getsockname(s, reinterpret_cast<sockaddr*>(&bound), &len) == 0) {
        bound_port_ = ntohs(bound.sin_port);
    }
#else
    if (::bind(handle_, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) < 0) {
        return false;
    }
    sockaddr_in bound{};
    socklen_t len = sizeof(bound);
    if (::getsockname(handle_, reinterpret_cast<sockaddr*>(&bound), &len) == 0) {
        bound_port_ = ntohs(bound.sin_port);
    }
#endif
    return true;
}

void UdpSocket::close() {
    if (!is_open()) {
        return;
    }
#ifdef _WIN32
    ::closesocket(static_cast<SOCKET>(handle_));
    handle_ = kInvalidHandle;
    bound_port_ = 0;
    WsaLifetime::release();
#else
    ::close(handle_);
    handle_ = kInvalidHandle;
    bound_port_ = 0;
#endif
}

bool UdpSocket::send_to(const void* data, size_t len, const std::string& ip, uint16_t port) const {
    if (!is_open() || data == nullptr || len == 0) {
        return false;
    }
    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_port = htons(port);
    if (::inet_pton(AF_INET, ip.c_str(), &dst.sin_addr) != 1) {
        return false;
    }
#ifdef _WIN32
    int sent = ::sendto(
        static_cast<SOCKET>(handle_),
        static_cast<const char*>(data),
        static_cast<int>(len),
        0,
        reinterpret_cast<const sockaddr*>(&dst),
        sizeof(dst));
    return sent == static_cast<int>(len);
#else
    ssize_t sent = ::sendto(
        handle_,
        data,
        len,
        0,
        reinterpret_cast<const sockaddr*>(&dst),
        sizeof(dst));
    return sent == static_cast<ssize_t>(len);
#endif
}

int UdpSocket::recv_from(void* buf, size_t max_len, UdpEndpoint& out_sender) const {
    if (!is_open() || buf == nullptr || max_len == 0) {
        return -1;
    }
    sockaddr_in src{};
#ifdef _WIN32
    int srclen = sizeof(src);
    int n = ::recvfrom(
        static_cast<SOCKET>(handle_),
        static_cast<char*>(buf),
        static_cast<int>(max_len),
        0,
        reinterpret_cast<sockaddr*>(&src),
        &srclen);
    if (n == SOCKET_ERROR) {
        int err = ::WSAGetLastError();
        if (err == WSAEWOULDBLOCK || err == WSAECONNRESET) {
            return 0;
        }
        return -1;
    }
#else
    socklen_t srclen = sizeof(src);
    ssize_t n = ::recvfrom(
        handle_,
        buf,
        max_len,
        0,
        reinterpret_cast<sockaddr*>(&src),
        &srclen);
    if (n < 0) {
        if (errno == EWOULDBLOCK || errno == EAGAIN) {
            return 0;
        }
        return -1;
    }
#endif
    char ip_buf[INET_ADDRSTRLEN]{};
    ::inet_ntop(AF_INET, &src.sin_addr, ip_buf, sizeof(ip_buf));
    out_sender.ip = ip_buf;
    out_sender.port = ntohs(src.sin_port);
    return static_cast<int>(n);
}

} // namespace nd::net
