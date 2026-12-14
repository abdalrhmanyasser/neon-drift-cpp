#include "net/P2PNet.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace nd::net {

namespace {

constexpr std::array<uint8_t, 4> kP2PMagic = {'N', 'D', '5', 'P'};

enum class MsgType : uint8_t {
    Join = 1,
    Welcome = 2,
    Start = 3,
    Input = 4,
    Snap = 5,
    Ping = 6,
    Pong = 7,
    Leave = 8,
};

uint64_t now_us() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

void write_u32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

void write_u64(std::vector<uint8_t>& out, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        out.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFF));
    }
}

void write_f32(std::vector<uint8_t>& out, float f) {
    uint32_t u = 0;
    std::memcpy(&u, &f, sizeof(u));
    write_u32(out, u);
}

void write_str(std::vector<uint8_t>& out, const std::string& s, size_t max_len) {
    uint8_t n = static_cast<uint8_t>(std::min(s.size(), max_len));
    out.push_back(n);
    out.insert(out.end(), s.begin(), s.begin() + n);
}

bool read_u32(const uint8_t* data, size_t len, size_t& off, uint32_t& out) {
    if (off + 4 > len) return false;
    out = static_cast<uint32_t>(data[off]) |
          (static_cast<uint32_t>(data[off + 1]) << 8) |
          (static_cast<uint32_t>(data[off + 2]) << 16) |
          (static_cast<uint32_t>(data[off + 3]) << 24);
    off += 4;
    return true;
}

bool read_u64(const uint8_t* data, size_t len, size_t& off, uint64_t& out) {
    if (off + 8 > len) return false;
    out = 0;
    for (int i = 0; i < 8; ++i) {
        out |= static_cast<uint64_t>(data[off + i]) << (i * 8);
    }
    off += 8;
    return true;
}

bool read_f32(const uint8_t* data, size_t len, size_t& off, float& out) {
    uint32_t u = 0;
    if (!read_u32(data, len, off, u)) return false;
    std::memcpy(&out, &u, sizeof(out));
    return true;
}

bool read_str(const uint8_t* data, size_t len, size_t& off, std::string& out) {
    if (off + 1 > len) return false;
    uint8_t n = data[off++];
    if (off + n > len) return false;
    out.assign(reinterpret_cast<const char*>(data + off), n);
    off += n;
    return true;
}

std::vector<uint8_t> make_header(MsgType t, size_t reserve_bytes = 32) {
    std::vector<uint8_t> pkt;
    pkt.reserve(reserve_bytes);
    pkt.insert(pkt.end(), kP2PMagic.begin(), kP2PMagic.end());
    pkt.push_back(static_cast<uint8_t>(t));
    return pkt;
}

bool parse_header(const uint8_t* data, size_t len, MsgType& out_type, size_t& out_off) {
    if (len < kP2PMagic.size() + 1) return false;
    if (std::memcmp(data, kP2PMagic.data(), kP2PMagic.size()) != 0) return false;
    out_type = static_cast<MsgType>(data[kP2PMagic.size()]);
    out_off = kP2PMagic.size() + 1;
    return true;
}

} // namespace

// ---------------------------------------------------------------------------
// P2PHost
// ---------------------------------------------------------------------------

P2PHost::P2PHost(
    uint16_t port,
    std::string mode,
    std::string host_ship,
    float snapshot_hz)
    : mode_(mode.empty() ? "coop" : std::move(mode))
    , host_ship_(host_ship.empty() ? "interceptor" : std::move(host_ship))
    , snapshot_interval_(1.0f / std::max(10.0f, snapshot_hz))
    , snap_accum_(snapshot_interval_) {
    if (sock_.open(true, false)) {
        bound_ = sock_.bind(port);
        port_ = sock_.bound_port();
    }
}

P2PHost::~P2PHost() {
    close();
}

void P2PHost::send_packet(const std::vector<uint8_t>& pkt) {
    if (!sock_.is_open() || peer_addr_.port == 0 || peer_addr_.ip.empty()) {
        return;
    }
    sock_.send_to(pkt.data(), pkt.size(), peer_addr_.ip, peer_addr_.port);
}

void P2PHost::send_start(const std::string& mode, const std::string& host_ship) {
    if (!mode.empty()) mode_ = mode;
    if (!host_ship.empty()) host_ship_ = host_ship;
    auto pkt = make_header(MsgType::Start, 40);
    write_str(pkt, mode_, 16);
    write_str(pkt, host_ship_, 16);
    send_packet(pkt);
}

bool P2PHost::poll(float dt, ClientInput& out_input) {
    const auto now = std::chrono::steady_clock::now();

    if (sock_.is_open() && bound_) {
        std::array<uint8_t, 8192> buf{};
        UdpEndpoint sender;
        for (int iter = 0; iter < 64; ++iter) {
            int n = sock_.recv_from(buf.data(), buf.size(), sender);
            if (n <= 0) {
                break;
            }
            const size_t len = static_cast<size_t>(n);
            MsgType mtype{};
            size_t off = 0;
            if (!parse_header(buf.data(), len, mtype, off)) {
                continue;
            }

            if (mtype == MsgType::Join) {
                std::string ship, name;
                uint64_t ts = 0;
                if (!read_str(buf.data(), len, off, ship)) continue;
                if (!read_str(buf.data(), len, off, name)) continue;
                if (!read_u64(buf.data(), len, off, ts)) continue;

                peer_addr_ = sender;
                connected_ = true;
                last_rx_time_ = now;
                client_ship_ = ship.empty() ? "phantom" : ship;
                client_name_ = name.empty() ? "PLAYER 2" : name;
                latest_input_.ship_id = client_ship_;
                last_dash_seq_ = 0;
                last_emp_seq_ = 0;

                auto welcome = make_header(MsgType::Welcome, 48);
                write_str(welcome, mode_, 16);
                write_str(welcome, host_ship_, 16);
                welcome.push_back(1); // player_id
                write_u64(welcome, ts);
                send_packet(welcome);
            } else if (connected_ && sender == peer_addr_) {
                if (mtype == MsgType::Input) {
                    float mv_x = 0.0f, mv_y = 0.0f, aim_x = 600.0f, aim_y = 400.0f;
                    uint32_t dseq = 0, eseq = 0;
                    std::string ship;
                    if (!read_f32(buf.data(), len, off, mv_x)) continue;
                    if (!read_f32(buf.data(), len, off, mv_y)) continue;
                    if (!read_f32(buf.data(), len, off, aim_x)) continue;
                    if (!read_f32(buf.data(), len, off, aim_y)) continue;
                    if (off + 1 > len) continue;
                    bool fire = buf[off++] != 0;
                    if (!read_u32(buf.data(), len, off, dseq)) continue;
                    if (!read_u32(buf.data(), len, off, eseq)) continue;
                    if (!read_str(buf.data(), len, off, ship)) continue;

                    last_rx_time_ = now;
                    latest_input_.mv_x = mv_x;
                    latest_input_.mv_y = mv_y;
                    latest_input_.aim_x = aim_x;
                    latest_input_.aim_y = aim_y;
                    latest_input_.fire_held = fire;
                    if (!ship.empty()) {
                        client_ship_ = ship;
                        latest_input_.ship_id = client_ship_;
                    }
                    if (dseq > last_dash_seq_) {
                        last_dash_seq_ = dseq;
                        pending_dash_ = true;
                    }
                    if (eseq > last_emp_seq_) {
                        last_emp_seq_ = eseq;
                        pending_emp_ = true;
                    }
                } else if (mtype == MsgType::Ping) {
                    uint64_t ts = 0;
                    if (read_u64(buf.data(), len, off, ts)) {
                        last_rx_time_ = now;
                        auto pong = make_header(MsgType::Pong, 16);
                        write_u64(pong, ts);
                        send_packet(pong);
                    }
                } else if (mtype == MsgType::Pong) {
                    uint64_t ts = 0;
                    if (read_u64(buf.data(), len, off, ts)) {
                        last_rx_time_ = now;
                        const uint64_t cur = now_us();
                        if (ts > 0 && cur >= ts) {
                            rtt_ms_ = static_cast<float>(cur - ts) / 1000.0f;
                        }
                    }
                } else if (mtype == MsgType::Leave) {
                    connected_ = false;
                    peer_addr_ = {};
                }
            }
        }
    }

    if (connected_) {
        ping_accum_ += std::max(0.0f, dt);
        if (ping_accum_ >= 0.5f) {
            ping_accum_ = 0.0f;
            auto ping = make_header(MsgType::Ping, 16);
            write_u64(ping, now_us());
            send_packet(ping);
        }
        const float silent_sec = std::chrono::duration<float>(now - last_rx_time_).count();
        if (silent_sec > 5.0f) {
            connected_ = false;
            peer_addr_ = {};
        }
    }

    if (!connected_) {
        return false;
    }

    out_input = latest_input_;
    out_input.dash_pressed = pending_dash_;
    out_input.emp_pressed = pending_emp_;
    pending_dash_ = false;
    pending_emp_ = false;
    return true;
}

bool P2PHost::send_snapshot(const void* data, size_t len, float dt, bool force) {
    if (!connected_ || peer_addr_.port == 0 || data == nullptr || len == 0) {
        return false;
    }
    snap_accum_ += std::max(0.0f, dt);
    if (!force && snap_accum_ < snapshot_interval_) {
        return false;
    }
    snap_accum_ = 0.0f;

    ++snap_seq_;
    auto pkt = make_header(MsgType::Snap, 13 + len);
    write_u32(pkt, snap_seq_);
    write_u32(pkt, static_cast<uint32_t>(len));
    const auto* bytes = static_cast<const uint8_t*>(data);
    pkt.insert(pkt.end(), bytes, bytes + len);
    send_packet(pkt);
    return true;
}

bool P2PHost::send_snapshot(const std::vector<uint8_t>& data, float dt, bool force) {
    return send_snapshot(data.data(), data.size(), dt, force);
}

void P2PHost::disconnect() {
    if (connected_ && peer_addr_.port != 0) {
        send_packet(make_header(MsgType::Leave, 8));
    }
    connected_ = false;
    peer_addr_ = {};
}

void P2PHost::close() {
    disconnect();
    sock_.close();
    bound_ = false;
}

// ---------------------------------------------------------------------------
// P2PClient
// ---------------------------------------------------------------------------

P2PClient::P2PClient(
    std::string host_ip,
    uint16_t port,
    std::string ship_id,
    std::string player_name)
    : host_addr_{host_ip.empty() ? "127.0.0.1" : std::move(host_ip), port}
    , ship_id_(ship_id.empty() ? "phantom" : std::move(ship_id))
    , player_name_(player_name.empty() ? "PLAYER 2" : std::move(player_name)) {
    sock_.open(false, false);
    send_join();
}

P2PClient::~P2PClient() {
    close();
}

void P2PClient::send_packet(const std::vector<uint8_t>& pkt) {
    if (!sock_.is_open()) {
        return;
    }
    sock_.send_to(pkt.data(), pkt.size(), host_addr_.ip, host_addr_.port);
}

void P2PClient::send_join() {
    auto pkt = make_header(MsgType::Join, 64);
    write_str(pkt, ship_id_, 16);
    write_str(pkt, player_name_, 32);
    write_u64(pkt, now_us());
    send_packet(pkt);
}

void P2PClient::send_input(
    float mv_x,
    float mv_y,
    float aim_x,
    float aim_y,
    bool fire,
    bool dash,
    bool emp,
    const std::string& ship_id) {
    if (!ship_id.empty()) {
        ship_id_ = ship_id;
    }
    if (dash) ++dash_seq_;
    if (emp) ++emp_seq_;

    auto pkt = make_header(MsgType::Input, 48);
    write_f32(pkt, mv_x);
    write_f32(pkt, mv_y);
    write_f32(pkt, aim_x);
    write_f32(pkt, aim_y);
    pkt.push_back(fire ? 1 : 0);
    write_u32(pkt, dash_seq_);
    write_u32(pkt, emp_seq_);
    write_str(pkt, ship_id_, 16);
    send_packet(pkt);
}

bool P2PClient::poll(float dt, std::vector<uint8_t>& out_new_snapshot) {
    bool got_new_snap = false;

    if (sock_.is_open()) {
        std::array<uint8_t, 65535> buf{};
        UdpEndpoint sender;
        for (int iter = 0; iter < 64; ++iter) {
            int n = sock_.recv_from(buf.data(), buf.size(), sender);
            if (n <= 0) {
                break;
            }
            const size_t len = static_cast<size_t>(n);
            MsgType mtype{};
            size_t off = 0;
            if (!parse_header(buf.data(), len, mtype, off)) {
                continue;
            }

            if (mtype == MsgType::Welcome) {
                std::string mode, hship;
                uint8_t pid = 1;
                uint64_t ts = 0;
                if (!read_str(buf.data(), len, off, mode)) continue;
                if (!read_str(buf.data(), len, off, hship)) continue;
                if (off + 1 > len) continue;
                pid = buf[off++];
                read_u64(buf.data(), len, off, ts);
                connected_ = true;
                if (!mode.empty()) mode_ = mode;
                if (!hship.empty()) host_ship_ = hship;
                player_id_ = pid;
            } else if (mtype == MsgType::Start) {
                std::string mode, hship;
                if (!read_str(buf.data(), len, off, mode)) continue;
                if (!read_str(buf.data(), len, off, hship)) continue;
                connected_ = true;
                started_ = true;
                if (!mode.empty()) mode_ = mode;
                if (!hship.empty()) host_ship_ = hship;
            } else if (mtype == MsgType::Snap) {
                uint32_t seq = 0, payload_len = 0;
                if (!read_u32(buf.data(), len, off, seq)) continue;
                if (!read_u32(buf.data(), len, off, payload_len)) continue;
                if (off + payload_len > len) continue;
                if (seq > last_snap_seq_) {
                    last_snap_seq_ = seq;
                    latest_snapshot_.assign(buf.data() + off, buf.data() + off + payload_len);
                    out_new_snapshot = latest_snapshot_;
                    got_new_snap = true;
                }
            } else if (mtype == MsgType::Ping) {
                uint64_t ts = 0;
                if (read_u64(buf.data(), len, off, ts)) {
                    auto pong = make_header(MsgType::Pong, 16);
                    write_u64(pong, ts);
                    send_packet(pong);
                }
            } else if (mtype == MsgType::Pong) {
                uint64_t ts = 0;
                if (read_u64(buf.data(), len, off, ts)) {
                    const uint64_t cur = now_us();
                    if (ts > 0 && cur >= ts) {
                        rtt_ms_ = static_cast<float>(cur - ts) / 1000.0f;
                    }
                }
            } else if (mtype == MsgType::Leave) {
                connected_ = false;
            }
        }
    }

    if (!connected_) {
        join_accum_ += std::max(0.0f, dt);
        if (join_accum_ >= 0.35f) {
            join_accum_ = 0.0f;
            send_join();
        }
    } else {
        ping_accum_ += std::max(0.0f, dt);
        if (ping_accum_ >= 0.5f) {
            ping_accum_ = 0.0f;
            auto ping = make_header(MsgType::Ping, 16);
            write_u64(ping, now_us());
            send_packet(ping);
        }
    }

    return got_new_snap;
}

void P2PClient::disconnect() {
    if (sock_.is_open() && connected_) {
        send_packet(make_header(MsgType::Leave, 8));
    }
    connected_ = false;
}

void P2PClient::close() {
    disconnect();
    sock_.close();
}

} // namespace nd::net
