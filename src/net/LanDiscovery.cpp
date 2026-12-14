#include "net/LanDiscovery.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <random>

namespace nd::net {

namespace {

constexpr std::array<uint8_t, 4> kBeaconMagic = {'N', 'D', '5', 'B'};
constexpr uint8_t kBeaconVersion = 1;

void write_u16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

bool read_u16(const uint8_t* data, size_t len, size_t& off, uint16_t& out) {
    if (off + 2 > len) return false;
    out = static_cast<uint16_t>(data[off]) | (static_cast<uint16_t>(data[off + 1]) << 8);
    off += 2;
    return true;
}

void write_str(std::vector<uint8_t>& out, const std::string& s, size_t max_len) {
    uint8_t n = static_cast<uint8_t>(std::min(s.size(), max_len));
    out.push_back(n);
    out.insert(out.end(), s.begin(), s.begin() + n);
}

bool read_str(const uint8_t* data, size_t len, size_t& off, std::string& out) {
    if (off + 1 > len) return false;
    uint8_t n = data[off++];
    if (off + n > len) return false;
    out.assign(reinterpret_cast<const char*>(data + off), n);
    off += n;
    return true;
}

std::string make_room_id() {
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<uint32_t> dist(0, 0xFFFFFFFFu);
    char buf[9]{};
    std::snprintf(buf, sizeof(buf), "%08x", dist(gen));
    return std::string(buf);
}

} // namespace

RoomBroadcaster::RoomBroadcaster(
    std::string room_name,
    std::string mode,
    std::string host_ship,
    uint16_t game_port,
    uint16_t disc_port,
    uint8_t max_players,
    float interval_sec)
    : room_id_(make_room_id())
    , room_name_(room_name.empty() ? "NEON ROOM" : room_name.substr(0, 28))
    , mode_(mode.empty() ? "coop" : std::move(mode))
    , host_ship_(host_ship.empty() ? "interceptor" : std::move(host_ship))
    , game_port_(game_port)
    , disc_port_(disc_port)
    , max_players_(std::max<uint8_t>(2, max_players))
    , interval_sec_(std::max(0.1f, interval_sec))
    , accum_(std::max(0.1f, interval_sec)) {
    sock_.open(true, true);
}

RoomBroadcaster::~RoomBroadcaster() {
    close();
}

void RoomBroadcaster::set_state(
    const std::string& room_name,
    const std::string& mode,
    const std::string& host_ship,
    uint8_t players) {
    if (!room_name.empty()) {
        room_name_ = room_name.substr(0, 28);
    }
    if (!mode.empty()) {
        mode_ = mode;
    }
    if (!host_ship.empty()) {
        host_ship_ = host_ship;
    }
    players_ = std::clamp<uint8_t>(players, 1, max_players_);
}

void RoomBroadcaster::broadcast_now() {
    if (!sock_.is_open()) {
        return;
    }
    std::vector<uint8_t> pkt;
    pkt.reserve(96);
    pkt.insert(pkt.end(), kBeaconMagic.begin(), kBeaconMagic.end());
    pkt.push_back(kBeaconVersion);
    write_u16(pkt, game_port_);
    pkt.push_back(players_);
    pkt.push_back(max_players_);
    write_str(pkt, room_id_, 16);
    write_str(pkt, room_name_, 28);
    write_str(pkt, mode_, 16);
    write_str(pkt, host_ship_, 16);

    sock_.send_to(pkt.data(), pkt.size(), "255.255.255.255", disc_port_);
    sock_.send_to(pkt.data(), pkt.size(), "127.0.0.1", disc_port_);
}

void RoomBroadcaster::update(float dt) {
    accum_ += std::max(0.0f, dt);
    if (accum_ >= interval_sec_) {
        accum_ = 0.0f;
        broadcast_now();
    }
}

void RoomBroadcaster::close() {
    sock_.close();
}

RoomScanner::RoomScanner(uint16_t disc_port, float timeout_sec)
    : disc_port_(disc_port)
    , timeout_sec_(std::max(0.5f, timeout_sec)) {
    if (sock_.open(true, false)) {
        bound_ = sock_.bind(disc_port_);
    }
}

RoomScanner::~RoomScanner() {
    close();
}

std::vector<DiscoveredRoom> RoomScanner::poll() {
    const auto now = std::chrono::steady_clock::now();

    if (sock_.is_open() && bound_) {
        std::array<uint8_t, 512> buf{};
        UdpEndpoint sender;
        for (int iter = 0; iter < 64; ++iter) {
            int n = sock_.recv_from(buf.data(), buf.size(), sender);
            if (n <= 0) {
                break;
            }
            const size_t len = static_cast<size_t>(n);
            if (len < 10 || std::memcmp(buf.data(), kBeaconMagic.data(), kBeaconMagic.size()) != 0) {
                continue;
            }
            size_t off = kBeaconMagic.size();
            uint8_t ver = buf[off++];
            if (ver != kBeaconVersion) {
                continue;
            }
            uint16_t gport = 0;
            if (!read_u16(buf.data(), len, off, gport)) {
                continue;
            }
            if (off + 2 > len) {
                continue;
            }
            uint8_t players = buf[off++];
            uint8_t max_players = buf[off++];
            std::string rid, rname, mode, ship;
            if (!read_str(buf.data(), len, off, rid) || rid.empty()) continue;
            if (!read_str(buf.data(), len, off, rname)) continue;
            if (!read_str(buf.data(), len, off, mode)) continue;
            if (!read_str(buf.data(), len, off, ship)) continue;

            DiscoveredRoom room;
            room.room_id = rid;
            room.name = rname.empty() ? "NEON ROOM" : rname;
            room.ip = sender.ip;
            room.port = gport;
            room.mode = mode.empty() ? "coop" : mode;
            room.host_ship = ship.empty() ? "interceptor" : ship;
            room.players = players;
            room.max_players = std::max<uint8_t>(2, max_players);
            room.age_sec = 0.0f;
            rooms_[rid] = RoomEntry{std::move(room), now};
        }
    }

    std::vector<DiscoveredRoom> active;
    for (auto it = rooms_.begin(); it != rooms_.end();) {
        const float age = std::chrono::duration<float>(now - it->second.last_seen).count();
        if (age > timeout_sec_) {
            it = rooms_.erase(it);
        } else {
            it->second.info.age_sec = std::max(0.0f, age);
            active.push_back(it->second.info);
            ++it;
        }
    }

    std::sort(active.begin(), active.end(), [](const DiscoveredRoom& a, const DiscoveredRoom& b) {
        if (a.name != b.name) return a.name < b.name;
        return a.room_id < b.room_id;
    });
    return active;
}

void RoomScanner::close() {
    sock_.close();
    bound_ = false;
}

} // namespace nd::net
