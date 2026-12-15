#pragma once

#include "core/Config.hpp"
#include "core/Math.hpp"
#include "core/SaveData.hpp"
#include "game/Entities.hpp"
#include "game/SectorGauntlet.hpp"
#include "game/SpatialGrid.hpp"
#include "gfx/VFXSystem.hpp"
#include "input/InputManager.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nd {

class SynthEngine;

struct ComputedStats {
    float speed = 0.0f;
    float fire_rate = 0.0f;
    float damage = 0.0f;
    int pellets = 1;
    int pierce = 0;
    int ricochet = 0;
    float dash_cd = 1.1f;
    int magnet_radius = 125;
    int emp_radius = 440;
    float shield_regen_delay = 6.5f;
    int overclock_stacks = 0;
    std::vector<std::string> synergies;
};

class CombatWorld {
public:
    enum UpgradeSlot : std::size_t {
        UpgSpread = 0,
        UpgRapid,
        UpgPierce,
        UpgRicochet,
        UpgHoming,
        UpgOrbitals,
        UpgLightning,
        UpgShield,
        UpgHyperDash,
        UpgMagnet,
        UpgCount
    };

    enum SynergySlot : std::size_t {
        SynBulletStorm = 0,
        SynArcRailgun,
        SynSeekerSwarm,
        SynAegisBarrier,
        SynWarpSingularity,
        SynCount
    };

    CombatWorld(
        std::string_view mode = "arcade",
        std::string_view ship_id = "interceptor",
        std::string_view theme_id = "cyber",
        gfx::VFXSystem* vfx = nullptr,
        SynthEngine* audio = nullptr,
        const SaveData* save_data = nullptr,
        std::string_view quality = "",
        const std::vector<std::string>& player_ships = {},
        int num_players = 0,
        std::uint64_t seed = 42
    );

    void set_seed(std::uint64_t seed);
    void set_theme(std::string_view theme_id);
    void set_theme(const Theme& theme);
    void set_quality(std::string_view quality_id);
    void set_vfx(gfx::VFXSystem* vfx) { vfx_ = vfx; }
    void set_audio(SynthEngine* audio) { audio_ = audio; }
    void set_text_drawer(gfx::TextDrawFn fn);

    PlayerState& add_player(std::string_view ship_id = "phantom");

    void update(float dt, const PlayerInput& input = {});
    void update_multi(float dt, std::span<const PlayerInput> player_inputs);
    void draw(gfx::RendererGL& renderer, float sx = 0.0f, float sy = 0.0f) const;

    bool trigger_dash(std::optional<Vec2> move_dir = std::nullopt, int player_id = 0);
    bool trigger_emp(int player_id = 0);

    void add_xp(int amount);
    bool apply_upgrade(std::string_view upgrade_id);
    void skip_upgrade_draft();

    int upgrade_level(std::string_view upgrade_id) const noexcept;
    bool has_synergy(std::string_view synergy_id) const noexcept;
    int synergy_count() const noexcept;
    std::unordered_map<std::string, int> upgrades_map() const;
    std::vector<std::string> synergies_list() const;
    ComputedStats get_computed_stats() const;
    std::pair<float, float> consume_feedback() noexcept;

    // Helpers used by SectorGauntlet & Stress Benchmarks
    void spawn_enemy(EnemyKind kind, std::optional<Vec2> pos = std::nullopt, bool is_mini = false);
    void spawn_boss(int boss_idx, int wave_num);
    void spawn_enemy_bullet(Vec2 pos, Vec2 vel, Color3 color, float radius = 5.2f);
    void spawn_missile(int idx, int total, int stacks, std::optional<Vec2> origin = std::nullopt,
                       std::optional<bool> can_split = std::nullopt, PlayerState* player = nullptr);
    void award_shards(int amount);
    void set_banner(std::string_view text, float duration = 2.4f);
    void damage_enemy(Enemy& e, float amount, std::string_view source = "bullet",
                      std::optional<Vec2> hit_vel = std::nullopt, bool give_score = true, int owner_id = 0);
    void damage_boss(float amount, int owner_id = 0);
    void sfx(std::string_view name, float volume = 1.0f, bool jitter = true);

    // Compact binary P2P snapshot (60Hz host -> client)
    std::vector<std::uint8_t> export_snapshot() const;
    bool apply_snapshot(std::span<const std::uint8_t> data);

    // Public Simulation State
    std::string mode_id = "arcade";
    ModeConfig mode_cfg{};
    std::string ship_id = "interceptor";
    ShipConfig ship_cfg{};
    Theme theme{};
    QualityPreset quality_cfg{};
    std::string quality_id = "high";

    std::vector<PlayerState> players;

    int level = 1;
    int xp = 0;
    int xp_next = 150;
    int overclock_stacks = 0;
    bool pending_upgrade = false;
    std::vector<UpgradeConfig> upgrade_choices;

    int score = 0;
    int kills = 0;
    float elapsed = 0.0f;
    double total_damage_dealt = 0.0;
    int combo = 1;
    int max_combo = 1;
    int combo_streak = 0;
    float combo_max_time = 4.0f;
    float combo_timer = 0.0f;
    int graze_count = 0;
    int shards_earned = 0;
    std::vector<std::string> unlocked_achievements;

    std::vector<Bullet> bullets;
    std::vector<Missile> missiles;
    std::vector<EnemyBullet> enemy_bullets;
    std::vector<Enemy> enemies;
    std::vector<Mine> mines;
    std::vector<XPShard> xp_shards;
    std::vector<PowerupOrb> powerups;
    std::vector<WarpVortex> vortices;
    std::optional<BossState> boss;

    int wave = 1;
    std::vector<EnemyKind> wave_queue;
    float wave_spawn_t = 0.0f;
    float wave_clear_t = 0.0f;
    int bosses_defeated = 0;
    std::string banner_text;
    float banner_timer = 0.0f;
    float banner_duration = 2.4f;

    int versus_target_ko = 5;
    float versus_time_limit = 90.0f;
    float versus_timer = 90.0f;
    std::optional<int> winner_id;

    bool dying = false;
    float dying_t = 0.0f;
    float time_scale = 1.0f;
    bool game_over = false;
    bool victory = false;

    float damage_vignette = 0.0f;
    float pending_shake = 0.0f;
    float pending_hitstop = 0.0f;

    std::unique_ptr<SectorGauntlet> gauntlet;

    // Fast O(1) upgrade/synergy state (also usable by stress benchmarks)
    std::array<int, UpgCount> upgrade_stacks_{};
    std::array<bool, SynCount> synergy_flags_{};

    static std::optional<UpgradeSlot> upgrade_slot(std::string_view id) noexcept;
    static std::optional<SynergySlot> synergy_slot(std::string_view id) noexcept;

private:
    PlayerState make_player(int pid, std::string_view sid, int total_players);
    int read_meta(std::string_view meta_id) const;

    float calc_shield_regen_delay() const noexcept;
    float calc_dash_cd(const PlayerState* p = nullptr) const noexcept;
    float calc_magnet_radius() const noexcept;
    float calc_emp_radius() const noexcept;
    float calc_emp_damage() const noexcept;

    void unlock_ach(std::string_view ach_id);
    void trigger_level_up();

    bool is_boss_wave(int wave_num) const noexcept;
    void start_wave(int wave_num);
    Vec2 random_edge_pos(float margin = 28.0f);

    void update_global_timers(float dt);
    void update_player_state(PlayerState& p, float dt, const PlayerInput& inp);
    void update_orbitals(float dt);
    void update_vortices(float dt);
    void build_enemy_grid();
    void update_bullets(float dt);
    void update_missiles(float dt);
    void update_enemies(float dt);
    void update_boss(float dt);
    void update_enemy_bullets(float dt);
    void update_mines(float dt);
    void update_pickups(float dt);
    void update_versus(float dt);
    void update_waves(float dt);
    void sweep_dead_entities();

    void update_hexa_overlord(BossState& b, float dt, Vec2 dir_p, const PlayerState& target_p);
    void update_cyber_hydra(BossState& b, float dt, Vec2 dir_p, const PlayerState& target_p);
    void update_void_singularity(BossState& b, float dt, Vec2 dir_p);
    void check_boss_laser_hit(const BossState& b);

    void fire_weapons(PlayerState& p, float fire_angle);
    void trigger_shield_pulse(PlayerState& p);
    void trigger_dash_end_burst(PlayerState& p);
    void trigger_chain_lightning(Vec2 origin, float base_dmg, const Enemy* exclude, int owner_id);
    void consolidate_xp_shards();
    void damage_player(PlayerState& p, std::optional<int> attacker_id = std::nullopt);
    void respawn_player(PlayerState& p);
    void bump_combo(int amount);
    void register_graze(Vec2 pos, PlayerState& p);
    void apply_powerup(const PowerupOrb& pu, PlayerState& p);

    PlayerState& nearest_living_player(Vec2 pos);
    const PlayerState& nearest_living_player(Vec2 pos) const;
    Enemy* nearest_enemy_within(Vec2 pos, float max_range);
    std::pair<float, bool> find_aim_assist_angle(const PlayerState& p, float base_angle) const;
    void acquire_missile_target(Missile& m);

    // Rendering helpers
    void draw_poly(gfx::RendererGL& r, Color3 col, std::span<const Vec2> pts, float width = 2.0f,
                   bool glow = true, bool fill_interior = false) const;
    void draw_circle(gfx::RendererGL& r, Color3 col, Vec2 pos, float radius, float width = 2.0f,
                     bool glow = true) const;
    void draw_dashed_circle(gfx::RendererGL& r, Color3 col, Vec2 center, float radius,
                            int segments = 16, float rot = 0.0f) const;
    void draw_enemy(gfx::RendererGL& r, const Enemy& e, Vec2 off) const;
    void draw_boss(gfx::RendererGL& r, const BossState& b, Vec2 off) const;
    void draw_player(gfx::RendererGL& r, const PlayerState& pl, Vec2 off) const;
    void draw_aim_reticle(gfx::RendererGL& r, Vec2 pos, Color3 col, const PlayerState& p) const;

    float rand_float(float lo = 0.0f, float hi = 1.0f);
    int rand_int(int lo, int hi);

    gfx::VFXSystem* vfx_ = nullptr;
    SynthEngine* audio_ = nullptr;
    const SaveData* save_data_ = nullptr;
    gfx::TextDrawFn text_drawer_{};
    bool glow_enabled_ = true;
    bool screen_flash_ = true;

    std::array<int, 5> meta_ranks_{};
    SpatialGrid enemy_grid_{};
    std::mt19937_64 rng_{42};

    int frame_lightning_count_ = 0;
    int frame_spark_count_ = 0;
    std::uint32_t next_enemy_uid_ = 1;
    std::uint32_t next_bullet_uid_ = 1;
    int kill_shard_counter_ = 0;
    float graze_text_cd_ = 0.0f;
    float versus_drop_t_ = 4.5f;
};

}  // namespace nd
