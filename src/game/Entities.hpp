#pragma once

#include "core/Config.hpp"
#include "core/Math.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace nd {

inline constexpr int kMaxPlayerBullets = 220;
inline constexpr int kMaxEnemyBullets = 260;
inline constexpr int kMaxEnemies = 72;
inline constexpr int kMaxMissiles = 42;
inline constexpr int kMaxXpShards = 120;
inline constexpr int kMaxPowerups = 16;
inline constexpr int kMaxMines = 22;
inline constexpr int kMaxVortices = 6;

inline constexpr Color3 kGoodXpEmerald{70, 255, 165};
inline constexpr Color3 kGoodXpGold{255, 225, 75};
inline constexpr Color3 kGoodXpPrism{180, 255, 255};
inline constexpr Color3 kBadBulletOuter{255, 72, 42};
inline constexpr Color3 kBadBulletCore{255, 246, 235};
inline constexpr Color3 kEnemyInterior{12, 10, 24};
inline constexpr Color3 kP2RingColor{255, 130, 210};

enum class PowerupKind : std::uint8_t {
    Speed = 0,
    Rapid,
    Triple,
    Shield,
    Bomb,
    Overdrive,
    Count
};

inline const char* powerup_tag(PowerupKind k) noexcept {
    switch (k) {
        case PowerupKind::Speed: return "+SPD";
        case PowerupKind::Rapid: return "RAPID";
        case PowerupKind::Triple: return "3-WAY";
        case PowerupKind::Shield: return "SHD+";
        case PowerupKind::Bomb: return "EMP+";
        case PowerupKind::Overdrive: return "OVRDRV";
        default: return "PWR";
    }
}

inline float powerup_duration(PowerupKind k) noexcept {
    switch (k) {
        case PowerupKind::Speed: return 8.0f;
        case PowerupKind::Rapid: return 8.0f;
        case PowerupKind::Triple: return 8.0f;
        case PowerupKind::Overdrive: return 7.0f;
        default: return 0.0f;
    }
}

inline Color3 powerup_color(PowerupKind k) noexcept {
    switch (k) {
        case PowerupKind::Speed: return kGoodXpEmerald;
        case PowerupKind::Rapid: return kGoodXpGold;
        case PowerupKind::Triple: return {110, 255, 220};
        case PowerupKind::Shield: return {95, 235, 255};
        case PowerupKind::Bomb: return {255, 210, 80};
        case PowerupKind::Overdrive: return kGoodXpGold;
        default: return kGoodXpEmerald;
    }
}

enum class EnemyKind : std::uint8_t {
    Drone = 0,
    Viper,
    Sniper,
    Splitter,
    Weaver,
    Tank
};

enum class EnemyAiState : std::uint8_t {
    Chase = 0,
    Telegraph,
    Lunge
};

enum class BossKind : std::uint8_t {
    HexaOverlord = 0,
    CyberHydra,
    VoidSingularity
};

enum class BossDashState : std::uint8_t {
    Idle = 0,
    Telegraph,
    Dash
};

struct BossDef {
    BossKind kind;
    const char* name;
    float max_hp;
    float radius;
    const char* color_key;
    int score;
};

inline constexpr std::array<BossDef, 3> kBossDefs{{
    {BossKind::HexaOverlord, "HEXA-OVERLORD", 140.0f, 44.0f, "secondary", 1500},
    {BossKind::CyberHydra, "CYBER HYDRA", 185.0f, 42.0f, "accent", 2200},
    {BossKind::VoidSingularity, "VOID SINGULARITY", 240.0f, 46.0f, "primary", 3200},
}};

inline constexpr std::array<const char*, 7> kWaveSubtitles{{
    "SECTOR BREACH",
    "VIPER SWARM",
    "SNIPER LOCK",
    "SPLITTER SURGE",
    "GRAVITY FIELD",
    "HYPER GRID",
    "OMEGA DRIFT",
}};

struct PlayerState {
    int id = 0;
    std::string ship_id = "interceptor";
    ShipConfig ship_cfg{};
    Vec2 pos{600.0f, 400.0f};
    Vec2 vel{0.0f, 0.0f};
    float angle = 0.0f;
    Vec2 aim_pos{740.0f, 400.0f};
    bool aim_locking = false;
    bool is_gamepad = false;
    bool auto_fire = false;
    bool aim_assist = true;

    float radius = 13.0f;
    std::vector<Vec2> shape;
    Color3 color{0, 255, 214};

    int lives = 3;
    int max_lives = 3;
    int shield = 2;
    int shield_max = 2;
    float shield_regen_timer = 0.0f;
    float shield_regen_delay = 6.5f;
    float shield_regen_progress = 1.0f;

    float invuln_t = 1.2f;
    float fire_cool = 0.0f;
    float missile_cool = 0.8f;
    float seeker_bounce_cd = 0.0f;
    float thruster_t = 0.0f;

    int dash_charges = 2;
    int dash_max_charges = 2;
    float dash_cd_duration = 1.1f;
    float dash_cd_timer = 0.0f;
    float dash_cd_progress = 1.0f;
    float dash_t = 0.0f;
    Vec2 dash_dir{1.0f, 0.0f};
    float dash_afterimage_t = 0.0f;
    int dash_serial = 0;
    float dash_lock_t = 0.0f;

    int emp_charges = 2;
    int emp_max_charges = 2;
    float emp_lock_t = 0.0f;

    bool alive = true;
    float respawn_t = 0.0f;
    int score = 0;
    int kills = 0;
    int ko_score = 0;

    float orbital_angle = 0.0f;
    std::vector<Vec2> orbital_positions;
    float lance_cool = 0.6f;

    std::array<float, static_cast<std::size_t>(PowerupKind::Count)> powerup_timers{};
    std::array<float, static_cast<std::size_t>(PowerupKind::Count)> powerup_max_timers{};
};

struct BossState {
    BossKind kind = BossKind::HexaOverlord;
    std::string name = "HEXA-OVERLORD";
    float hp = 140.0f;
    float max_hp = 140.0f;
    int phase = 1;
    int max_phases = 3;
    Vec2 pos{600.0f, -80.0f};
    Vec2 vel{0.0f, 0.0f};
    float radius = 44.0f;
    float angle = 0.0f;
    Color3 color{255, 42, 133};
    float hit_flash = 0.0f;
    int score_value = 1500;
    float t = 0.0f;
    float attack_t = 0.0f;
    float secondary_t = 0.0f;
    BossDashState dash_state = BossDashState::Idle;
    float dash_timer = 0.0f;
    Vec2 dash_target{0.0f, 0.0f};
    float laser_angle = 0.0f;
    bool laser_active = false;
    float laser_telegraph = 0.0f;
    float gravity_pull = 0.0f;
    float pod_angle = 0.0f;
    float invuln_entry = 1.2f;
    bool dead = false;
};

struct Enemy {
    EnemyKind kind = EnemyKind::Drone;
    Vec2 pos{};
    Vec2 vel{};
    float hp = 1.2f;
    float max_hp = 1.2f;
    float radius = 11.5f;
    float angle = 0.0f;
    Color3 color{255, 255, 255};
    int score_value = 18;
    int xp_count = 1;
    float hit_flash = 0.0f;
    float stun_t = 0.0f;
    float spawn_t = 0.40f;
    EnemyAiState state = EnemyAiState::Chase;
    float state_t = 0.0f;
    Vec2 aim_dir{1.0f, 0.0f};
    float graze_cd = 0.0f;
    int dash_hit_id = -1;
    float orbital_cd = 0.0f;
    float vortex_cd = 0.0f;
    bool is_mini = false;
    bool dead = false;
    std::uint32_t uid = 0;
};

struct Bullet {
    static constexpr std::size_t kMaxTrackedHits = 8;

    Vec2 pos{};
    Vec2 vel{};
    float damage = 1.0f;
    int pierce_left = 0;
    int bounces_left = 0;
    Color3 color{0, 255, 214};
    float radius = 3.8f;
    float life = 2.6f;
    bool is_rail = false;
    bool is_storm = false;
    bool bounced_once = false;
    int owner_id = 0;
    std::uint32_t uid = 0;
    std::array<std::uint32_t, kMaxTrackedHits> hit_ids{};
    std::uint8_t hit_count = 0;

    bool has_hit(std::uint32_t id) const noexcept {
        for (std::uint8_t i = 0; i < hit_count; ++i) {
            if (hit_ids[i] == id) {
                return true;
            }
        }
        return false;
    }

    void mark_hit(std::uint32_t id) noexcept {
        if (hit_count < kMaxTrackedHits) {
            hit_ids[hit_count++] = id;
        }
    }

    void clear_hits() noexcept { hit_count = 0; }
};

struct Missile {
    Vec2 pos{};
    Vec2 vel{};
    float damage = 1.35f;
    Color3 color{0, 255, 214};
    float speed = 440.0f;
    float life = 3.2f;
    float trail_t = 0.0f;
    bool can_split = false;
    int owner_id = 0;
    std::uint32_t target_uid = 0;
    std::size_t target_idx_hint = 0;
    bool target_is_boss = false;
    int target_player_id = -1;
    float retarget_t = 0.0f;
};

struct EnemyBullet {
    Vec2 pos{};
    Vec2 vel{};
    Color3 color{255, 72, 42};
    float radius = 5.2f;
    float life = 5.5f;
    bool grazed = false;
};

struct Mine {
    Vec2 pos{};
    Color3 color{255, 72, 42};
    float radius = 12.0f;
    float arm_t = 0.55f;
    float life = 12.0f;
    float pulse_t = 0.0f;
    float hp = 2.0f;
    bool dead = false;
};

struct XPShard {
    Vec2 pos{};
    Vec2 vel{};
    int value = 10;
    Color3 color{70, 255, 165};
    int tier = 1;
    float life = 20.0f;
    float bob = 0.0f;
    bool magnetized = false;
};

struct PowerupOrb {
    Vec2 pos{};
    PowerupKind kind = PowerupKind::Speed;
    Color3 color{70, 255, 165};
    float life = 14.0f;
    float bob = 0.0f;
};

struct WarpVortex {
    Vec2 pos{};
    Color3 color{200, 120, 255};
    float radius = 145.0f;
    float life = 1.85f;
    float max_life = 1.85f;
    float damage_per_sec = 11.5f;
    float pulse_t = 0.0f;
    int owner_id = 0;
};

}  // namespace nd
