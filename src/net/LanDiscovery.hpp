#pragma once

#include "net/UdpSocket.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace nd::net {

inline constexpr uint16_t kDefaultDiscPort = 37020;
inline constexpr uint16_t kDefaultGamePort = 37021;

struct DiscoveredRoom {
    std::string room_id;
    std::string name;
    std::string ip;
    uint16_t port = kDefaultGamePort;
    std::string mode = "coop";
    std::string host_ship = "interceptor";
    uint8_t players = 1;
    uint8_t max_players = 2;
    float age_sec = 0.0f;
};

/// Broadcasts a hosted multiplayer room beacon on LAN (255.255.255.255 + 127.0.0.1).
class RoomBroadcaster {
public:
    RoomBroadcaster(
        std::string room_name,
        std::string mode = "coop",
        std::string host_ship = "interceptor",
        uint16_t game_port = kDefaultGamePort,
        uint16_t disc_port = kDefaultDiscPort,
        uint8_t max_players = 2,
        float interval_sec = 0.5f);

    ~RoomBroadcaster();

    void set_state(
        const std::string& room_name,
        const std::string& mode,
        const std::string& host_ship,
        uint8_t players);

    void broadcast_now();
    void update(float dt);
    void close();

    const std::string& room_id() const noexcept { return room_id_; }
    uint16_t game_port() const noexcept { return game_port_; }
    uint16_t disc_port() const noexcept { return disc_port_; }

private:
    std::string room_id_;
    std::string room_name_;
    std::string mode_;
    std::string host_ship_;
    uint16_t game_port_;
    uint16_t disc_port_;
    uint8_t max_players_;
    uint8_t players_ = 1;
    float interval_sec_;
    float accum_ = 0.0f;
    UdpSocket sock_;
};

/// Non-blocking UDP listener collecting active LAN/loopback rooms with timeout pruning.
class RoomScanner {
public:
    explicit RoomScanner(uint16_t disc_port = kDefaultDiscPort, float timeout_sec = 2.5f);
    ~RoomScanner();

    bool is_bound() const noexcept { return bound_; }
    uint16_t disc_port() const noexcept { return disc_port_; }

    /// Read pending beacons, prune stale entries, and return sorted room list.
    std::vector<DiscoveredRoom> poll();
    void close();

private:
    struct RoomEntry {
        DiscoveredRoom info;
        std::chrono::steady_clock::time_point last_seen;
    };

    uint16_t disc_port_;
    float timeout_sec_;
    bool bound_ = false;
    UdpSocket sock_;
    std::unordered_map<std::string, RoomEntry> rooms_;
};

} // namespace nd::net
