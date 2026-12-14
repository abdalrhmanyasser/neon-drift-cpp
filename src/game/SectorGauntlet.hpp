#pragma once

#include "core/Config.hpp"
#include "core/Math.hpp"
#include "game/Entities.hpp"
#include "gfx/VFXSystem.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace nd {

class CombatWorld;
class SynthEngine;

enum class GateKind : std::uint8_t {
    Divider = 0,
    PortalSeal
};

struct EnergyGate {
    std::string id;
    Vec2 p1{};
    Vec2 p2{};
    GateKind kind = GateKind::Divider;
    bool open = false;
    float open_anim = 0.0f;
};

struct SyncPylon {
    int id = 0;
    Vec2 pos{};
    float radius = 48.0f;
    float charge = 0.0f;
    bool locked = false;
    int active_players = 0;
    float grace_t = 0.0f;
};

struct BulletHitRing {
    static constexpr std::size_t kCap = 32;
    std::array<std::uint32_t, kCap> ids{};
    std::uint8_t head = 0;
    std::uint8_t count = 0;

    bool contains(std::uint32_t uid) const noexcept {
        for (std::uint8_t i = 0; i < count; ++i) {
            if (ids[i] == uid) return true;
        }
        return false;
    }

    void insert(std::uint32_t uid) noexcept {
        ids[head] = uid;
        head = static_cast<std::uint8_t>((head + 1) % kCap);
        if (count < kCap) ++count;
    }

    void clear() noexcept {
        head = 0;
        count = 0;
    }
};

struct HarmonicCrystal {
    int seq_num = 1;
    Vec2 pos{};
    std::string link_gate_id;
    float radius = 22.0f;
    bool activated = false;
    float hit_flash = 0.0f;
    float wrong_flash = 0.0f;
    float hit_cd = 0.0f;
    BulletHitRing seen_bullets{};
};

enum class ConduitState : std::uint8_t {
    Idle = 0,
    Carried,
    Dropped,
    Delivered
};

struct PowerConduit {
    Vec2 pos{};
    Vec2 receptor_pos{};
    ConduitState state = ConduitState::Idle;
    int carrier_id = -1;
    float radius = 16.0f;
    float receptor_radius = 30.0f;
    float bob = 0.0f;
};

struct ShieldNode {
    int id = 0;
    Vec2 pos{};
    float hp = 12.0f;
    float max_hp = 12.0f;
    float radius = 22.0f;
    bool alive = true;
    float hit_flash = 0.0f;
    float hit_cd = 0.0f;
    BulletHitRing seen_bullets{};
};

struct GauntletTurret {
    int id = 0;
    Vec2 pos{};
    float hp = 4.5f;
    float max_hp = 4.5f;
    float radius = 16.0f;
    bool alive = true;
    float angle = kPi;
    float fire_cd = 1.8f;
    float charge_t = 0.0f;
    float hit_flash = 0.0f;
    float hit_cd = 0.0f;
    BulletHitRing seen_bullets{};
};

class SectorGauntlet {
public:
    static constexpr int kSectorCount = 4;
    static constexpr Vec2 kPortalPos{1075.0f, 400.0f};
    static constexpr float kPortalRadius = 34.0f;

    explicit SectorGauntlet(
        const Theme& theme = get_theme("cyber"),
        gfx::VFXSystem* vfx = nullptr,
        SynthEngine* audio = nullptr,
        std::string_view quality = "high"
    );

    void set_theme(const Theme& theme) { theme_ = theme; }
    void set_quality(std::string_view quality_id);
    void set_text_drawer(gfx::TextDrawFn fn) { text_drawer_ = std::move(fn); }
    void reset();

    void update(float dt, CombatWorld& world);
    void draw(gfx::RendererGL& renderer, float sx = 0.0f, float sy = 0.0f) const;

    // Accessors
    int sector_index() const noexcept { return sector_index_; }
    std::string_view sector_name() const noexcept;
    bool completed() const noexcept { return completed_; }
    bool portal_active() const noexcept { return portal_active_; }
    bool puzzle_solved() const noexcept { return puzzle_solved_; }
    bool boss_shielded() const noexcept { return boss_shielded_; }
    bool dual_sync_active() const noexcept { return dual_sync_active_; }
    int next_crystal_seq() const noexcept { return next_crystal_seq_; }
    float puzzle_progress() const noexcept;
    std::string objective_text() const;

    const std::vector<EnergyGate>& gates() const noexcept { return gates_; }
    const std::vector<SyncPylon>& pylons() const noexcept { return pylons_; }
    const std::vector<HarmonicCrystal>& crystals() const noexcept { return crystals_; }
    const std::optional<PowerConduit>& conduit() const noexcept { return conduit_; }
    const std::vector<ShieldNode>& shield_nodes() const noexcept { return shield_nodes_; }
    const std::vector<GauntletTurret>& turrets() const noexcept { return turrets_; }

    // Binary P2P snapshot
    void write_snapshot(std::vector<std::uint8_t>& out) const;
    bool read_snapshot(std::span<const std::uint8_t> data, std::size_t& offset);

private:
    void setup_sector(int sector_idx);
    void ensure_sector_spawned(CombatWorld& world);
    void advance_sector(CombatWorld& world);

    void update_sector_conduit(float dt, CombatWorld& world);
    void update_sector_pylons(float dt, CombatWorld& world);
    void update_sector_harmonic(float dt, CombatWorld& world);
    void update_sector_apex(float dt, CombatWorld& world);
    void update_turrets(float dt, CombatWorld& world);
    void resolve_gate_collisions(CombatWorld& world);

    void on_crystal_hit(HarmonicCrystal& c, CombatWorld& world);
    void damage_shield_node(ShieldNode& node, float amount, CombatWorld& world);
    void damage_turret(GauntletTurret& turret, float amount, CombatWorld& world);
    void open_gates_by_kind(GateKind kind, CombatWorld& world);
    void award_rewards(CombatWorld& world, int xp, int shards, int score, Vec2 pos, std::string_view label);

    void draw_label(gfx::RendererGL& renderer, std::string_view text, Vec2 pos, Color3 col, int size = 13, float alpha = 255.0f) const;

    Theme theme_;
    gfx::VFXSystem* vfx_ = nullptr;
    SynthEngine* audio_ = nullptr;
    gfx::TextDrawFn text_drawer_{};
    bool glow_enabled_ = true;

    int sector_index_ = 1;
    bool completed_ = false;
    bool puzzle_solved_ = false;
    bool portal_active_ = false;
    bool sector_spawned_ = false;
    bool boss_spawned_ = false;
    bool boss_shielded_ = false;
    std::optional<Vec2> last_boss_pos_{};
    int next_crystal_seq_ = 1;
    bool dual_sync_active_ = false;
    bool sector_enemies_clear_ = false;

    float elapsed_ = 0.0f;
    float gate_spark_cd_ = 0.0f;
    float shield_hint_cd_ = 0.0f;
    bool portal_hint_spawned_ = false;
    float hint_flash_t_ = 0.0f;
    std::optional<Vec2> last_carrier_pos_{};

    std::vector<EnergyGate> gates_;
    std::vector<SyncPylon> pylons_;
    std::vector<HarmonicCrystal> crystals_;
    std::optional<PowerConduit> conduit_;
    std::vector<ShieldNode> shield_nodes_;
    std::vector<GauntletTurret> turrets_;
};

}  // namespace nd
