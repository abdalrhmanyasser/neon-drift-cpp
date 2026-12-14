#pragma once

#include "net/LanDiscovery.hpp"
#include "net/UdpSocket.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace nd::net {

struct ClientInput {
    float mv_x = 0.0f;
    float mv_y = 0.0f;
    float aim_x = 600.0f;
    float aim_y = 400.0f;
    bool fire_held = false;
    bool dash_pressed = false;
    bool emp_pressed = false;
    std::string ship_id = "phantom";
};

/// Non-blocking binary UDP P2P Host receiving client inputs and sending state snapshots.
class P2PHost {
public:
    explicit P2PHost(
        uint16_t port = kDefaultGamePort,
        std::string mode = "coop",
        std::string host_ship = "interceptor",
        float snapshot_hz = 35.0f);
    ~P2PHost();

    uint16_t port() const noexcept { return port_; }
    bool is_bound() const noexcept { return bound_; }
    bool is_connected() const noexcept { return connected_; }
    float rtt_ms() const noexcept { return rtt_ms_; }
    const std::string& mode() const noexcept { return mode_; }
    const std::string& host_ship() const noexcept { return host_ship_; }
    const std::string& client_ship() const noexcept { return client_ship_; }
    const std::string& client_name() const noexcept { return client_name_; }

    void send_start(const std::string& mode = "", const std::string& host_ship = "");

    /// Poll incoming UDP packets; returns true and fills out_input if connected.
    bool poll(float dt, ClientInput& out_input);

    /// Send binary snapshot payload at configured snapshot_hz (or immediately if force=true).
    bool send_snapshot(const void* data, size_t len, float dt = 0.0f, bool force = false);
    bool send_snapshot(const std::vector<uint8_t>& data, float dt = 0.0f, bool force = false);

    void disconnect();
    void close();

private:
    void send_packet(const std::vector<uint8_t>& pkt);

    std::string mode_;
    std::string host_ship_;
    float snapshot_interval_;
    float snap_accum_;

    UdpSocket sock_;
    uint16_t port_ = 0;
    bool bound_ = false;

    UdpEndpoint peer_addr_;
    bool connected_ = false;
    std::string client_ship_ = "phantom";
    std::string client_name_ = "PLAYER 2";
    float rtt_ms_ = 0.0f;
    std::chrono::steady_clock::time_point last_rx_time_{};

    uint32_t last_dash_seq_ = 0;
    uint32_t last_emp_seq_ = 0;
    bool pending_dash_ = false;
    bool pending_emp_ = false;
    ClientInput latest_input_{};

    uint32_t snap_seq_ = 0;
    float ping_accum_ = 0.0f;
};

/// Non-blocking binary UDP P2P Client sending inputs and receiving host state snapshots.
class P2PClient {
public:
    explicit P2PClient(
        std::string host_ip = "127.0.0.1",
        uint16_t port = kDefaultGamePort,
        std::string ship_id = "phantom",
        std::string player_name = "PLAYER 2");
    ~P2PClient();

    bool is_connected() const noexcept { return connected_; }
    bool is_started() const noexcept { return started_; }
    float rtt_ms() const noexcept { return rtt_ms_; }
    const std::string& mode() const noexcept { return mode_; }
    const std::string& host_ship() const noexcept { return host_ship_; }
    uint8_t player_id() const noexcept { return player_id_; }
    const std::vector<uint8_t>& latest_snapshot() const noexcept { return latest_snapshot_; }

    void send_join();
    void send_input(
        float mv_x,
        float mv_y,
        float aim_x,
        float aim_y,
        bool fire,
        bool dash = false,
        bool emp = false,
        const std::string& ship_id = "");

    /// Poll incoming host packets; returns true if a newer snapshot was received this call.
    bool poll(float dt, std::vector<uint8_t>& out_new_snapshot);

    void disconnect();
    void close();

private:
    void send_packet(const std::vector<uint8_t>& pkt);

    UdpEndpoint host_addr_;
    std::string ship_id_;
    std::string player_name_;
    UdpSocket sock_;

    bool connected_ = false;
    bool started_ = false;
    std::string mode_ = "coop";
    std::string host_ship_ = "interceptor";
    uint8_t player_id_ = 1;
    float rtt_ms_ = 0.0f;

    uint32_t last_snap_seq_ = 0;
    std::vector<uint8_t> latest_snapshot_;

    uint32_t dash_seq_ = 0;
    uint32_t emp_seq_ = 0;
    float join_accum_ = 0.5f;
    float ping_accum_ = 0.0f;
};

} // namespace nd::net
