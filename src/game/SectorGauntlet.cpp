#include "game/SectorGauntlet.hpp"

#include "audio/SynthEngine.hpp"
#include "game/CombatWorld.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace nd {

namespace {

struct SectorDef {
    int index;
    const char* name;
    int reward_xp;
    int reward_shards;
    std::vector<std::pair<EnemyKind, Vec2>> enemies;
    std::vector<std::pair<EnemyKind, Vec2>> coop_extra;
};

const std::array<SectorDef, 4>& sector_defs() {
    static const std::array<SectorDef, 4> defs{{
        {
            1,
            "Perimeter Breach",
            55,
            4,
            {
                {EnemyKind::Drone, {440.0f, 195.0f}},
                {EnemyKind::Drone, {440.0f, 605.0f}},
                {EnemyKind::Viper, {615.0f, 270.0f}},
                {EnemyKind::Sniper, {885.0f, 170.0f}},
                {EnemyKind::Sniper, {885.0f, 630.0f}},
                {EnemyKind::Tank, {685.0f, 400.0f}},
            },
            {
                {EnemyKind::Drone, {560.0f, 145.0f}},
                {EnemyKind::Viper, {720.0f, 650.0f}},
            },
        },
        {
            2,
            "Twin Sync Pylons",
            70,
            5,
            {
                {EnemyKind::Drone, {310.0f, 150.0f}},
                {EnemyKind::Drone, {310.0f, 650.0f}},
                {EnemyKind::Viper, {560.0f, 220.0f}},
                {EnemyKind::Viper, {560.0f, 580.0f}},
                {EnemyKind::Tank, {735.0f, 400.0f}},
                {EnemyKind::Weaver, {845.0f, 250.0f}},
                {EnemyKind::Sniper, {865.0f, 560.0f}},
            },
            {
                {EnemyKind::Drone, {480.0f, 400.0f}},
                {EnemyKind::Viper, {820.0f, 175.0f}},
            },
        },
        {
            3,
            "Harmonic Relay Lock",
            85,
            6,
            {
                {EnemyKind::Viper, {285.0f, 165.0f}},
                {EnemyKind::Viper, {285.0f, 635.0f}},
                {EnemyKind::Sniper, {560.0f, 155.0f}},
                {EnemyKind::Sniper, {560.0f, 645.0f}},
                {EnemyKind::Splitter, {670.0f, 255.0f}},
                {EnemyKind::Weaver, {670.0f, 545.0f}},
                {EnemyKind::Tank, {855.0f, 400.0f}},
            },
            {
                {EnemyKind::Viper, {420.0f, 400.0f}},
                {EnemyKind::Sniper, {855.0f, 195.0f}},
            },
        },
        {
            4,
            "Apex Core",
            120,
            15,
            {
                {EnemyKind::Drone, {350.0f, 285.0f}},
                {EnemyKind::Drone, {350.0f, 515.0f}},
                {EnemyKind::Viper, {615.0f, 595.0f}},
            },
            {
                {EnemyKind::Sniper, {870.0f, 185.0f}},
                {EnemyKind::Drone, {615.0f, 205.0f}},
            },
        },
    }};
    return defs;
}

std::pair<Vec2, float> closest_point_on_seg(Vec2 p, Vec2 a, Vec2 b) noexcept {
    const Vec2 ab = b - a;
    const float ab_len2 = ab.length_sq();
    if (ab_len2 <= 1e-8f) {
        return {a, dist(p, a)};
    }
    const float t = clamp((p - a).dot(ab) / ab_len2, 0.0f, 1.0f);
    const Vec2 proj = a + ab * t;
    return {proj, dist(p, proj)};
}

template <typename T>
void write_pod(std::vector<std::uint8_t>& out, const T& val) {
    const auto* ptr = reinterpret_cast<const std::uint8_t*>(&val);
    out.insert(out.end(), ptr, ptr + sizeof(T));
}

template <typename T>
bool read_pod(std::span<const std::uint8_t> data, std::size_t& off, T& out) {
    if (off + sizeof(T) > data.size()) {
        return false;
    }
    std::memcpy(&out, data.data() + off, sizeof(T));
    off += sizeof(T);
    return true;
}

}  // namespace

SectorGauntlet::SectorGauntlet(
    const Theme& theme,
    gfx::VFXSystem* vfx,
    SynthEngine* audio,
    std::string_view quality
)
    : theme_(theme), vfx_(vfx), audio_(audio) {
    set_quality(quality);
    reset();
}

void SectorGauntlet::set_quality(std::string_view quality_id) {
    const auto& q = get_quality_preset(quality_id);
    glow_enabled_ = q.glow_enabled;
}

std::string_view SectorGauntlet::sector_name() const noexcept {
    const int idx = clamp(sector_index_, 1, kSectorCount) - 1;
    return sector_defs()[static_cast<std::size_t>(idx)].name;
}

float SectorGauntlet::puzzle_progress() const noexcept {
    if (completed_) return 1.0f;
    if (sector_index_ == 1) {
        if (!conduit_.has_value()) return 0.0f;
        if (conduit_->state == ConduitState::Delivered) return 1.0f;
        if (conduit_->state == ConduitState::Carried) {
            const float d = dist(conduit_->pos, conduit_->receptor_pos);
            const float escort = clamp(1.0f - d / 760.0f, 0.0f, 0.75f);
            return 0.2f + escort * 0.75f;
        }
        if (conduit_->state == ConduitState::Dropped) {
            const float d = dist(conduit_->pos, conduit_->receptor_pos);
            return clamp(1.0f - d / 800.0f, 0.1f, 0.75f);
        }
        return 0.0f;
    }
    if (sector_index_ == 2) {
        if (pylons_.empty()) return 0.0f;
        float total = 0.0f;
        for (const auto& py : pylons_) {
            total += py.locked ? 1.0f : clamp(py.charge, 0.0f, 1.0f);
        }
        return clamp(total / static_cast<float>(pylons_.size()), 0.0f, 1.0f);
    }
    if (sector_index_ == 3) {
        if (crystals_.empty()) return 0.0f;
        int done = 0;
        for (const auto& c : crystals_) {
            if (c.activated) ++done;
        }
        return clamp(static_cast<float>(done) / static_cast<float>(crystals_.size()), 0.0f, 1.0f);
    }
    if (sector_index_ == 4) {
        if (shield_nodes_.empty()) return puzzle_solved_ ? 1.0f : 0.0f;
        int destroyed = 0;
        for (const auto& n : shield_nodes_) {
            if (!n.alive) ++destroyed;
        }
        const float node_frac = static_cast<float>(destroyed) / static_cast<float>(shield_nodes_.size());
        if (!puzzle_solved_) return clamp(node_frac * 0.75f, 0.0f, 0.75f);
        if (portal_active_) return 1.0f;
        return 0.85f;
    }
    return 0.0f;
}

std::string SectorGauntlet::objective_text() const {
    if (completed_) {
        return "SECTOR GAUNTLET COMPLETE // VICTORY!";
    }
    if (portal_active_) {
        if (sector_index_ >= kSectorCount) {
            return "APEX CORE CLEARED // ENTER EXTRACTION PORTAL";
        }
        return "GATE OPEN // ENTER EXIT PORTAL -> SECTOR " + std::to_string(sector_index_ + 1);
    }
    if (sector_index_ == 1) {
        if (conduit_.has_value() && conduit_->state != ConduitState::Delivered) {
            if (conduit_->state == ConduitState::Carried) {
                return "ESCORT ENERGY CORE TO GATE RECEPTOR";
            }
            return "COLLECT ENERGY CORE -> SOCKET IN GATE RECEPTOR";
        }
        return "BREACH GATE UNLOCKED // CLEAR REMAINING HOSTILES";
    }
    if (sector_index_ == 2) {
        if (!puzzle_solved_) {
            int locked = 0;
            for (const auto& py : pylons_) {
                if (py.locked) ++locked;
            }
            if (dual_sync_active_) {
                return "DUAL SYNC OVERDRIVE! (" + std::to_string(locked) + "/2 PYLONS LOCKED)";
            }
            return "CHARGE TWIN SYNC PYLONS (" + std::to_string(locked) + "/2 LOCKED)";
        }
        return "PYLONS SYNCED // ELIMINATE REMAINING DRONES";
    }
    if (sector_index_ == 3) {
        if (!puzzle_solved_) {
            return "SHOOT CRYSTAL RELAYS IN ORDER: NEXT [" + std::to_string(next_crystal_seq_) + "] (1->2->3)";
        }
        return "HARMONIC SHIELDS DOWN // CLEAR HOSTILES";
    }
    if (sector_index_ == 4) {
        int alive_nodes = 0;
        for (const auto& n : shield_nodes_) {
            if (n.alive) ++alive_nodes;
        }
        if (alive_nodes > 0) {
            return "DESTROY SHIELD NODES (" + std::to_string(3 - alive_nodes) + "/3) TO EXPOSE APEX BOSS";
        }
        if (!portal_active_) {
            return "BOSS SHIELD BROKEN // DESTROY THE APEX BOSS!";
        }
        return "ENTER EXTRACTION PORTAL -> VICTORY!";
    }
    return "";
}

void SectorGauntlet::reset() {
    completed_ = false;
    elapsed_ = 0.0f;
    gate_spark_cd_ = 0.0f;
    shield_hint_cd_ = 0.0f;
    setup_sector(1);
}

void SectorGauntlet::setup_sector(int sector_idx) {
    sector_index_ = clamp(sector_idx, 1, kSectorCount);
    puzzle_solved_ = false;
    portal_active_ = false;
    sector_spawned_ = false;
    boss_spawned_ = false;
    boss_shielded_ = false;
    last_boss_pos_.reset();
    next_crystal_seq_ = 1;
    dual_sync_active_ = false;
    sector_enemies_clear_ = false;
    portal_hint_spawned_ = false;
    hint_flash_t_ = 0.0f;
    last_carrier_pos_.reset();

    gates_.clear();
    pylons_.clear();
    crystals_.clear();
    conduit_.reset();
    shield_nodes_.clear();
    turrets_.clear();

    const std::string pfx = "s" + std::to_string(sector_index_);
    gates_.push_back({pfx + "_portal_front", {965.0f, 290.0f}, {965.0f, 510.0f}, GateKind::PortalSeal, false, 0.0f});
    gates_.push_back({pfx + "_portal_top", {965.0f, 290.0f}, {1165.0f, 290.0f}, GateKind::PortalSeal, false, 0.0f});
    gates_.push_back({pfx + "_portal_bot", {965.0f, 510.0f}, {1165.0f, 510.0f}, GateKind::PortalSeal, false, 0.0f});

    if (sector_index_ == 1) {
        gates_.push_back({"s1_div_top", {500.0f, 105.0f}, {500.0f, 295.0f}, GateKind::Divider, false, 0.0f});
        gates_.push_back({"s1_div_bot", {500.0f, 505.0f}, {500.0f, 695.0f}, GateKind::Divider, false, 0.0f});
        PowerConduit c;
        c.pos = {265.0f, 400.0f};
        c.receptor_pos = {835.0f, 400.0f};
        conduit_ = c;
        turrets_.push_back({1, {775.0f, 215.0f}, 4.5f, 4.5f, 16.0f, true, kPi, 1.7f, 0.0f, 0.0f, 0.0f, {}});
        turrets_.push_back({2, {775.0f, 585.0f}, 4.5f, 4.5f, 16.0f, true, kPi, 2.3f, 0.0f, 0.0f, 0.0f, {}});
    } else if (sector_index_ == 2) {
        gates_.push_back({"s2_mid_wall", {660.0f, 265.0f}, {660.0f, 535.0f}, GateKind::Divider, false, 0.0f});
        pylons_.push_back({0, {410.0f, 225.0f}, 48.0f, 0.0f, false, 0, 0.0f});
        pylons_.push_back({1, {410.0f, 575.0f}, 48.0f, 0.0f, false, 0, 0.0f});
    } else if (sector_index_ == 3) {
        gates_.push_back({"s3_wall_1", {470.0f, 110.0f}, {470.0f, 295.0f}, GateKind::Divider, false, 0.0f});
        gates_.push_back({"s3_wall_2", {470.0f, 505.0f}, {470.0f, 690.0f}, GateKind::Divider, false, 0.0f});
        gates_.push_back({"s3_wall_3", {780.0f, 240.0f}, {780.0f, 560.0f}, GateKind::Divider, false, 0.0f});
        crystals_.push_back({1, {335.0f, 200.0f}, "s3_wall_1", 22.0f, false, 0.0f, 0.0f, 0.0f, {}});
        crystals_.push_back({2, {335.0f, 600.0f}, "s3_wall_2", 22.0f, false, 0.0f, 0.0f, 0.0f, {}});
        crystals_.push_back({3, {645.0f, 400.0f}, "s3_wall_3", 22.0f, false, 0.0f, 0.0f, 0.0f, {}});
    } else if (sector_index_ == 4) {
        shield_nodes_.push_back({1, {415.0f, 180.0f}, 12.0f, 12.0f, 22.0f, true, 0.0f, 0.0f, {}});
        shield_nodes_.push_back({2, {415.0f, 620.0f}, 12.0f, 12.0f, 22.0f, true, 0.0f, 0.0f, {}});
        shield_nodes_.push_back({3, {845.0f, 400.0f}, 12.0f, 12.0f, 22.0f, true, 0.0f, 0.0f, {}});
        boss_shielded_ = true;
    }
}

void SectorGauntlet::ensure_sector_spawned(CombatWorld& world) {
    if (sector_spawned_) return;
    sector_spawned_ = true;

    const auto& sdef = sector_defs()[static_cast<std::size_t>(sector_index_ - 1)];
    const bool is_coop = world.players.size() >= 2;

    if (sector_index_ == 4 && is_coop) {
        for (auto& n : shield_nodes_) {
            n.max_hp = 18.0f;
            n.hp = 18.0f;
        }
    }

    world.wave_queue.clear();
    world.wave = sector_index_;

    for (const auto& [kind, pos] : sdef.enemies) {
        world.spawn_enemy(kind, pos, false);
    }
    if (is_coop) {
        for (const auto& [kind, pos] : sdef.coop_extra) {
            world.spawn_enemy(kind, pos, false);
        }
    }

    if (sector_index_ == 4) {
        world.spawn_boss(0, 4);
        boss_spawned_ = true;
        if (world.boss.has_value()) {
            world.boss->name = "APEX CORE OVERLORD";
            world.boss->invuln_entry = std::max(world.boss->invuln_entry, 1.0f);
            last_boss_pos_ = world.boss->pos;
        }
    }

    std::string bname = sdef.name;
    for (char& ch : bname) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    world.set_banner("SECTOR " + std::to_string(sector_index_) + "/4 // " + bname, 2.6f);
    world.sfx(sector_index_ == 4 ? "boss_warn" : "wave", 0.88f, false);
}

void SectorGauntlet::award_rewards(
    CombatWorld& world, int xp, int shards, int score, Vec2 pos, std::string_view label
) {
    if (score > 0) world.score += score;
    if (shards > 0) world.award_shards(shards);
    if (xp > 0) world.add_xp(xp);
    if (!label.empty() && vfx_) {
        vfx_->floating_text({pos.x, pos.y - 26.0f}, label, theme_.accent, 18, 1.05f);
    }
}

void SectorGauntlet::advance_sector(CombatWorld& world) {
    const auto& sdef = sector_defs()[static_cast<std::size_t>(sector_index_ - 1)];
    award_rewards(
        world,
        sdef.reward_xp,
        sdef.reward_shards,
        400 * sector_index_,
        kPortalPos,
        "SECTOR " + std::to_string(sector_index_) + " CLEAR! +" + std::to_string(sdef.reward_shards) + " SHARDS"
    );

    if (sector_index_ >= kSectorCount) {
        completed_ = true;
        world.sfx("boss_kill", 1.0f, false);
        world.sfx("evolve", 0.95f, false);
        if (vfx_) {
            vfx_->ring(kPortalPos, theme_.accent, 260.0f, 0.7f, 5);
            vfx_->burst(kPortalPos, theme_.primary, 36, {90.0f, 340.0f}, {3.0f, 6.0f}, true);
        }
        world.victory = true;
        world.game_over = true;
        world.set_banner("SECTOR GAUNTLET COMPLETE!", 4.0f);
        return;
    }

    if (!world.xp_shards.empty()) {
        int bonus_xp = 0;
        for (const auto& s : world.xp_shards) bonus_xp += s.value;
        world.xp_shards.clear();
        if (bonus_xp > 0) award_rewards(world, bonus_xp, 0, 0, kPortalPos, "");
    }
    world.enemy_bullets.clear();
    world.mines.clear();
    world.bullets.clear();
    world.missiles.clear();

    setup_sector(sector_index_ + 1);

    const std::size_t count = std::max<std::size_t>(1, world.players.size());
    for (std::size_t i = 0; i < world.players.size(); ++i) {
        auto& p = world.players[i];
        const float y_off = (count == 1) ? 0.0f : ((static_cast<float>(i) - 0.5f * static_cast<float>(count - 1)) * 90.0f);
        p.pos.x = 125.0f;
        p.pos.y = clamp(400.0f + y_off, 110.0f, static_cast<float>(kScreenH) - 110.0f);
        p.vel = {0.0f, 0.0f};
        p.invuln_t = std::max(p.invuln_t, 0.9f);
    }

    if (vfx_) {
        vfx_->ring({125.0f, 400.0f}, theme_.primary, 180.0f, 0.45f, 4);
        vfx_->grid_impulse({125.0f, 400.0f}, 36.0f, 220.0f);
    }
    ensure_sector_spawned(world);
}

void SectorGauntlet::update(float dt, CombatWorld& world) {
    dt = clamp(dt, 0.0f, 0.05f);
    if (completed_) return;

    theme_ = world.theme;
    elapsed_ += dt;
    if (gate_spark_cd_ > 0.0f) gate_spark_cd_ = std::max(0.0f, gate_spark_cd_ - dt);
    if (shield_hint_cd_ > 0.0f) shield_hint_cd_ = std::max(0.0f, shield_hint_cd_ - dt);
    if (hint_flash_t_ > 0.0f) hint_flash_t_ = std::max(0.0f, hint_flash_t_ - dt);

    ensure_sector_spawned(world);

    for (auto& g : gates_) {
        if (g.open && g.open_anim < 1.0f) {
            g.open_anim = std::min(1.0f, g.open_anim + dt * 3.4f);
        }
    }

    world.wave = sector_index_;

    if (sector_index_ == 1) {
        update_sector_conduit(dt, world);
    } else if (sector_index_ == 2) {
        update_sector_pylons(dt, world);
    } else if (sector_index_ == 3) {
        update_sector_harmonic(dt, world);
    } else if (sector_index_ == 4) {
        update_sector_apex(dt, world);
    }

    update_turrets(dt, world);
    resolve_gate_collisions(world);

    bool turrets_alive = false;
    for (const auto& t : turrets_) {
        if (t.alive) {
            turrets_alive = true;
            break;
        }
    }
    const bool boss_alive = boss_spawned_ && world.boss.has_value();
    sector_enemies_clear_ = world.enemies.empty() && !turrets_alive && !boss_alive;

    if (puzzle_solved_ && sector_enemies_clear_ && !portal_active_) {
        portal_active_ = true;
        open_gates_by_kind(GateKind::PortalSeal, world);
        world.sfx("gate_open", 0.95f, false);
        if (vfx_) {
            vfx_->ring(kPortalPos, theme_.primary, 160.0f, 0.5f, 4);
            vfx_->grid_impulse(kPortalPos, 38.0f, 220.0f);
            if (!portal_hint_spawned_) {
                portal_hint_spawned_ = true;
                const char* msg = (sector_index_ >= kSectorCount) ? "EXTRACTION OPEN!" : "PORTAL UNLOCKED!";
                vfx_->floating_text({kPortalPos.x - 45.0f, kPortalPos.y - 52.0f}, msg, theme_.primary, 20, 1.2f);
            }
        }
    }

    if (portal_active_) {
        for (const auto& p : world.players) {
            if (!p.alive) continue;
            if (dist(p.pos, kPortalPos) <= kPortalRadius + p.radius * 0.55f) {
                advance_sector(world);
                break;
            }
        }
    }
}

void SectorGauntlet::update_sector_conduit(float dt, CombatWorld& world) {
    if (!conduit_.has_value()) return;
    auto& c = *conduit_;
    c.bob += dt * 4.2f;
    if (c.state == ConduitState::Delivered) {
        puzzle_solved_ = true;
        return;
    }

    if (c.state == ConduitState::Carried) {
        const PlayerState* carrier = nullptr;
        for (const auto& p : world.players) {
            if (p.alive && p.id == c.carrier_id) {
                carrier = &p;
                break;
            }
        }
        if (!carrier) {
            c.state = ConduitState::Dropped;
            c.carrier_id = -1;
            if (last_carrier_pos_.has_value()) c.pos = *last_carrier_pos_;
            if (vfx_) {
                vfx_->floating_text({c.pos.x, c.pos.y - 24.0f}, "CORE DROPPED!", theme_.accent, 16, 0.9f);
            }
        } else {
            last_carrier_pos_ = carrier->pos;
            const Vec2 orbit_off{std::cos(c.bob * 0.8f) * 20.0f, std::sin(c.bob * 0.8f) * 20.0f};
            const Vec2 target = carrier->pos + orbit_off;
            c.pos += (target - c.pos) * std::min(1.0f, 14.0f * dt);

            if (dist(carrier->pos, c.receptor_pos) <= c.receptor_radius + carrier->radius + 10.0f) {
                c.state = ConduitState::Delivered;
                c.carrier_id = -1;
                c.pos = c.receptor_pos;
                puzzle_solved_ = true;
                open_gates_by_kind(GateKind::Divider, world);
                world.sfx("puzzle_solve", 0.95f, false);
                world.sfx("gate_open", 0.9f, false);
                if (vfx_) {
                    vfx_->ring(c.receptor_pos, theme_.primary, 165.0f, 0.45f, 4);
                    vfx_->burst(c.receptor_pos, theme_.accent, 22, {70.0f, 220.0f}, {2.0f, 5.0f});
                    vfx_->grid_impulse(c.receptor_pos, 40.0f, 220.0f);
                }
                award_rewards(world, 45, 3, 300, c.receptor_pos, "CONDUIT LINKED! +45 XP");
                return;
            }
        }
    }

    if (c.state == ConduitState::Idle || c.state == ConduitState::Dropped) {
        for (const auto& p : world.players) {
            if (!p.alive) continue;
            if (dist(p.pos, c.pos) <= c.radius + p.radius + 10.0f) {
                c.state = ConduitState::Carried;
                c.carrier_id = p.id;
                last_carrier_pos_ = p.pos;
                world.sfx("powerup", 0.85f, false);
                if (vfx_) {
                    vfx_->ring(c.pos, theme_.accent, 65.0f, 0.28f, 2);
                    vfx_->floating_text({c.pos.x, c.pos.y - 24.0f}, "CORE ACQUIRED -> RECEPTOR", theme_.accent, 16, 1.0f);
                }
                break;
            }
        }
    }
}

void SectorGauntlet::update_sector_pylons(float dt, CombatWorld& world) {
    if (puzzle_solved_ || pylons_.empty()) {
        dual_sync_active_ = false;
        return;
    }

    for (auto& py : pylons_) {
        int count = 0;
        for (const auto& p : world.players) {
            if (p.alive && dist(p.pos, py.pos) <= py.radius + p.radius * 0.4f) {
                ++count;
            }
        }
        py.active_players = count;
    }

    bool both_occupied = pylons_.size() >= 2;
    for (const auto& py : pylons_) {
        if (py.active_players <= 0) {
            both_occupied = false;
            break;
        }
    }
    dual_sync_active_ = both_occupied;
    const float charge_rate = both_occupied ? 0.45f : 0.28f;

    bool all_locked = true;
    for (auto& py : pylons_) {
        if (py.locked) continue;
        if (py.active_players > 0) {
            py.charge = std::min(1.0f, py.charge + charge_rate * dt);
            py.grace_t = 3.0f;
            if (py.charge >= 1.0f) {
                py.charge = 1.0f;
                py.locked = true;
                world.sfx("puzzle_solve", 0.9f, false);
                if (vfx_) {
                    vfx_->ring(py.pos, theme_.primary, 110.0f, 0.38f, 3);
                    vfx_->floating_text({py.pos.x, py.pos.y - py.radius - 14.0f},
                                        "PYLON " + std::to_string(py.id + 1) + " SYNCED!",
                                        theme_.primary, 16, 0.95f);
                }
            }
        } else {
            if (py.grace_t > 0.0f) {
                py.grace_t = std::max(0.0f, py.grace_t - dt);
            } else if (py.charge > 0.0f) {
                py.charge = std::max(0.0f, py.charge - 0.04f * dt);
            }
        }
        if (!py.locked) all_locked = false;
    }

    if (all_locked) {
        puzzle_solved_ = true;
        dual_sync_active_ = false;
        open_gates_by_kind(GateKind::Divider, world);
        world.sfx("gate_open", 0.95f, false);
        if (vfx_) vfx_->grid_impulse({660.0f, 400.0f}, 42.0f, 240.0f);
        award_rewards(world, 60, 4, 400, {410.0f, 400.0f}, "TWIN PYLONS SYNCED! +60 XP");
    }
}

void SectorGauntlet::update_sector_harmonic(float dt, CombatWorld& world) {
    for (auto& c : crystals_) {
        if (c.hit_flash > 0.0f) c.hit_flash = std::max(0.0f, c.hit_flash - dt);
        if (c.wrong_flash > 0.0f) c.wrong_flash = std::max(0.0f, c.wrong_flash - dt);
        if (c.hit_cd > 0.0f) c.hit_cd = std::max(0.0f, c.hit_cd - dt);
    }
    if (puzzle_solved_) return;

    // Bullets hitting crystals
    for (std::size_t i = 0; i < world.bullets.size();) {
        auto& b = world.bullets[i];
        bool consumed = false;
        for (auto& c : crystals_) {
            if (c.activated || c.seen_bullets.contains(b.uid)) continue;
            const float rr = c.radius + b.radius;
            if (dist_sq(b.pos, c.pos) <= rr * rr) {
                c.seen_bullets.insert(b.uid);
                on_crystal_hit(c, world);
                if (b.pierce_left > 0) {
                    --b.pierce_left;
                } else {
                    consumed = true;
                }
                break;
            }
        }
        if (consumed) {
            world.bullets[i] = std::move(world.bullets.back());
            world.bullets.pop_back();
        } else {
            ++i;
        }
    }

    // Missiles hitting next crystal
    for (std::size_t i = 0; i < world.missiles.size();) {
        const auto& m = world.missiles[i];
        bool consumed = false;
        for (auto& c : crystals_) {
            if (c.activated || c.seq_num != next_crystal_seq_) continue;
            const float rr = c.radius + 9.0f;
            if (dist_sq(m.pos, c.pos) <= rr * rr) {
                on_crystal_hit(c, world);
                consumed = true;
                break;
            }
        }
        if (consumed) {
            world.missiles[i] = std::move(world.missiles.back());
            world.missiles.pop_back();
        } else {
            ++i;
        }
    }

    // Orbitals & dash-ramming next crystal
    for (const auto& p : world.players) {
        if (!p.alive) continue;
        for (const auto& op : p.orbital_positions) {
            for (auto& c : crystals_) {
                if (c.activated || c.hit_cd > 0.0f || c.seq_num != next_crystal_seq_) continue;
                const float rr = c.radius + 14.0f;
                if (dist_sq(op, c.pos) <= rr * rr) {
                    on_crystal_hit(c, world);
                }
            }
        }
        if (p.dash_t > 0.0f) {
            for (auto& c : crystals_) {
                if (c.activated || c.hit_cd > 0.0f || c.seq_num != next_crystal_seq_) continue;
                const float rr = c.radius + p.radius + 8.0f;
                if (dist_sq(p.pos, c.pos) <= rr * rr) {
                    on_crystal_hit(c, world);
                }
            }
        }
    }
}

void SectorGauntlet::on_crystal_hit(HarmonicCrystal& c, CombatWorld& world) {
    if (c.activated) return;
    if (c.seq_num == next_crystal_seq_) {
        c.hit_cd = 0.22f;
        c.activated = true;
        c.hit_flash = 0.25f;
        ++next_crystal_seq_;
        world.sfx("puzzle_solve", 0.9f, false);
        if (vfx_) {
            vfx_->ring(c.pos, theme_.primary, 95.0f, 0.35f, 3);
            vfx_->burst(c.pos, theme_.primary, 14, {60.0f, 200.0f}, {2.0f, 4.0f});
        }
        for (auto& g : gates_) {
            if (g.id == c.link_gate_id && !g.open) {
                g.open = true;
                const Vec2 mid = (g.p1 + g.p2) * 0.5f;
                if (vfx_) vfx_->lightning(c.pos, mid, theme_.primary, 0.28f);
                world.sfx("gate_open", 0.8f, false);
            }
        }
        bool all_done = true;
        for (const auto& cr : crystals_) {
            if (!cr.activated) {
                all_done = false;
                break;
            }
        }
        if (all_done) {
            puzzle_solved_ = true;
            award_rewards(world, 75, 5, 500, c.pos, "HARMONIC SEQUENCE COMPLETE! +75 XP");
        } else if (vfx_) {
            vfx_->floating_text({c.pos.x, c.pos.y - 26.0f},
                                "RELAY [" + std::to_string(c.seq_num) + "] LOCKED!",
                                theme_.primary, 16, 0.85f);
        }
    } else {
        if (c.hit_cd > 0.0f) return;
        c.hit_cd = 0.22f;
        c.wrong_flash = 0.45f;
        hint_flash_t_ = 0.65f;
        world.sfx("hit", 0.5f, true);
        if (vfx_) {
            vfx_->spark(c.pos, {0.0f, -80.0f}, theme_.danger, 6);
            vfx_->floating_text({c.pos.x, c.pos.y - 26.0f},
                                "SHOOT [" + std::to_string(next_crystal_seq_) + "] FIRST!",
                                theme_.danger, 15, 0.75f);
        }
    }
}

void SectorGauntlet::update_sector_apex(float dt, CombatWorld& world) {
    for (auto& n : shield_nodes_) {
        if (n.hit_flash > 0.0f) n.hit_flash = std::max(0.0f, n.hit_flash - dt);
        if (n.hit_cd > 0.0f) n.hit_cd = std::max(0.0f, n.hit_cd - dt);
    }
    if (world.boss.has_value()) {
        last_boss_pos_ = world.boss->pos;
    }

    // Bullets hitting shield nodes
    for (std::size_t i = 0; i < world.bullets.size();) {
        auto& b = world.bullets[i];
        bool consumed = false;
        for (auto& n : shield_nodes_) {
            if (!n.alive || n.seen_bullets.contains(b.uid)) continue;
            const float rr = n.radius + b.radius;
            if (dist_sq(b.pos, n.pos) <= rr * rr) {
                n.seen_bullets.insert(b.uid);
                damage_shield_node(n, b.damage, world);
                if (b.pierce_left > 0) {
                    --b.pierce_left;
                } else {
                    consumed = true;
                }
                break;
            }
        }
        if (!consumed && world.boss.has_value() && boss_shielded_ && shield_hint_cd_ <= 0.0f) {
            const float rr = world.boss->radius + b.radius + 12.0f;
            if (dist_sq(b.pos, world.boss->pos) <= rr * rr) {
                shield_hint_cd_ = 1.1f;
                if (vfx_) {
                    vfx_->floating_text({world.boss->pos.x, world.boss->pos.y - 52.0f},
                                        "SHIELDED! DESTROY NODES", theme_.danger, 16, 0.9f);
                }
            }
        }
        if (consumed) {
            world.bullets[i] = std::move(world.bullets.back());
            world.bullets.pop_back();
        } else {
            ++i;
        }
    }

    // Missiles hitting shield nodes
    for (std::size_t i = 0; i < world.missiles.size();) {
        const auto& m = world.missiles[i];
        bool consumed = false;
        for (auto& n : shield_nodes_) {
            if (!n.alive) continue;
            const float rr = n.radius + 9.0f;
            if (dist_sq(m.pos, n.pos) <= rr * rr) {
                damage_shield_node(n, m.damage, world);
                consumed = true;
                break;
            }
        }
        if (consumed) {
            world.missiles[i] = std::move(world.missiles.back());
            world.missiles.pop_back();
        } else {
            ++i;
        }
    }

    // Orbitals & dashes hitting shield nodes
    for (const auto& p : world.players) {
        if (!p.alive) continue;
        for (const auto& op : p.orbital_positions) {
            for (auto& n : shield_nodes_) {
                if (!n.alive || n.hit_cd > 0.0f) continue;
                const float rr = n.radius + 14.0f;
                if (dist_sq(op, n.pos) <= rr * rr) {
                    n.hit_cd = 0.2f;
                    damage_shield_node(n, 2.2f, world);
                }
            }
        }
        if (p.dash_t > 0.0f) {
            for (auto& n : shield_nodes_) {
                if (!n.alive || n.hit_cd > 0.0f) continue;
                const float rr = n.radius + p.radius + 8.0f;
                if (dist_sq(p.pos, n.pos) <= rr * rr) {
                    n.hit_cd = 0.22f;
                    damage_shield_node(n, 3.5f, world);
                }
            }
        }
    }

    int alive_nodes = 0;
    for (const auto& n : shield_nodes_) {
        if (n.alive) ++alive_nodes;
    }
    if (alive_nodes > 0) {
        boss_shielded_ = true;
        if (world.boss.has_value()) {
            world.boss->invuln_entry = std::max(world.boss->invuln_entry, 0.18f);
        }
    } else {
        if (boss_shielded_) {
            boss_shielded_ = false;
            puzzle_solved_ = true;
            Vec2 fx_pos{static_cast<float>(kScreenW) * 0.5f, static_cast<float>(kScreenH) * 0.4f};
            if (world.boss.has_value()) {
                world.boss->invuln_entry = 0.0f;
                fx_pos = world.boss->pos;
                if (vfx_) {
                    vfx_->ring(fx_pos, theme_.accent, 190.0f, 0.5f, 4);
                    vfx_->grid_impulse(fx_pos, 50.0f, 260.0f);
                }
            }
            world.sfx("gate_open", 1.0f, false);
            world.sfx("puzzle_solve", 0.95f, false);
            award_rewards(world, 90, 5, 600, fx_pos, "BOSS SHIELD BROKEN! ATTACK!");
        } else if (!puzzle_solved_) {
            puzzle_solved_ = true;
        }
    }
}

void SectorGauntlet::damage_shield_node(ShieldNode& node, float amount, CombatWorld& world) {
    if (!node.alive) return;
    node.hp -= std::max(0.1f, amount);
    node.hit_flash = 0.12f;
    if (node.hp > 0.0f) {
        world.sfx("hit", 0.4f, true);
        if (vfx_) vfx_->spark(node.pos, {0.0f, -60.0f}, theme_.accent, 4);
        return;
    }
    node.hp = 0.0f;
    node.alive = false;
    world.sfx("explode_big", 0.85f, false);
    if (vfx_) {
        vfx_->burst(node.pos, theme_.accent, 22, {80.0f, 260.0f}, {2.0f, 5.0f}, true);
        vfx_->ring(node.pos, theme_.primary, 115.0f, 0.4f, 3);
        vfx_->grid_impulse(node.pos, 32.0f, 190.0f);
    }
    award_rewards(world, 30, 3, 250, node.pos, "SHIELD NODE DESTROYED!");
}

void SectorGauntlet::update_turrets(float dt, CombatWorld& world) {
    if (turrets_.empty()) return;

    bool any_alive_player = false;
    for (const auto& p : world.players) {
        if (p.alive) {
            any_alive_player = true;
            break;
        }
    }

    for (auto& t : turrets_) {
        if (!t.alive) continue;
        if (t.hit_flash > 0.0f) t.hit_flash = std::max(0.0f, t.hit_flash - dt);
        if (t.hit_cd > 0.0f) t.hit_cd = std::max(0.0f, t.hit_cd - dt);

        if (any_alive_player) {
            const PlayerState* best = nullptr;
            float best_d2 = 1e30f;
            for (const auto& p : world.players) {
                if (!p.alive) continue;
                const float d2 = dist_sq(p.pos, t.pos);
                if (d2 < best_d2) {
                    best_d2 = d2;
                    best = &p;
                }
            }
            if (best) {
                const Vec2 to_p = best->pos - t.pos;
                if (to_p.length_sq() > 1e-4f) {
                    t.angle = std::atan2(to_p.y, to_p.x);
                }
            }
        }

        if (t.charge_t > 0.0f) {
            t.charge_t -= dt;
            if (t.charge_t <= 0.0f) {
                t.charge_t = 0.0f;
                t.fire_cd = 2.2f;
                if (any_alive_player) {
                    const Vec2 dir_v = Vec2::from_angle(t.angle);
                    world.spawn_enemy_bullet(t.pos + dir_v * (t.radius + 5.0f), dir_v * 330.0f, theme_.danger, 5.8f);
                }
            }
        } else {
            t.fire_cd -= dt;
            if (t.fire_cd <= 0.0f && any_alive_player) {
                t.charge_t = 0.72f;
                world.sfx("sniper_charge", 0.35f, true);
            }
        }
    }

    // Bullets hitting turrets
    for (std::size_t i = 0; i < world.bullets.size();) {
        auto& b = world.bullets[i];
        bool consumed = false;
        for (auto& t : turrets_) {
            if (!t.alive || t.seen_bullets.contains(b.uid)) continue;
            const float rr = t.radius + b.radius;
            if (dist_sq(b.pos, t.pos) <= rr * rr) {
                t.seen_bullets.insert(b.uid);
                damage_turret(t, b.damage, world);
                if (b.pierce_left > 0) {
                    --b.pierce_left;
                } else {
                    consumed = true;
                }
                break;
            }
        }
        if (consumed) {
            world.bullets[i] = std::move(world.bullets.back());
            world.bullets.pop_back();
        } else {
            ++i;
        }
    }

    // Missiles hitting turrets
    for (std::size_t i = 0; i < world.missiles.size();) {
        const auto& m = world.missiles[i];
        bool consumed = false;
        for (auto& t : turrets_) {
            if (!t.alive) continue;
            const float rr = t.radius + 9.0f;
            if (dist_sq(m.pos, t.pos) <= rr * rr) {
                damage_turret(t, m.damage, world);
                consumed = true;
                break;
            }
        }
        if (consumed) {
            world.missiles[i] = std::move(world.missiles.back());
            world.missiles.pop_back();
        } else {
            ++i;
        }
    }

    // Orbitals & dashes hitting turrets
    for (const auto& p : world.players) {
        if (!p.alive) continue;
        for (const auto& op : p.orbital_positions) {
            for (auto& t : turrets_) {
                if (!t.alive || t.hit_cd > 0.0f) continue;
                const float rr = t.radius + 14.0f;
                if (dist_sq(op, t.pos) <= rr * rr) {
                    t.hit_cd = 0.22f;
                    damage_turret(t, 2.0f, world);
                }
            }
        }
        if (p.dash_t > 0.0f) {
            for (auto& t : turrets_) {
                if (!t.alive || t.hit_cd > 0.0f) continue;
                const float rr = t.radius + p.radius + 8.0f;
                if (dist_sq(p.pos, t.pos) <= rr * rr) {
                    t.hit_cd = 0.22f;
                    damage_turret(t, 3.0f, world);
                }
            }
        }
    }
}

void SectorGauntlet::damage_turret(GauntletTurret& turret, float amount, CombatWorld& world) {
    if (!turret.alive) return;
    turret.hp -= std::max(0.1f, amount);
    turret.hit_flash = 0.10f;
    if (turret.hp > 0.0f) {
        world.sfx("hit", 0.35f, true);
        if (vfx_) vfx_->spark(turret.pos, {0.0f, -60.0f}, theme_.danger, 3);
        return;
    }
    turret.hp = 0.0f;
    turret.alive = false;
    world.sfx("explode_small", 0.75f, true);
    if (vfx_) {
        vfx_->burst(turret.pos, theme_.danger, 16, {70.0f, 220.0f}, {2.0f, 4.0f}, true);
        vfx_->ring(turret.pos, theme_.danger, 72.0f, 0.3f, 2);
    }
    award_rewards(world, 25, 1, 120, turret.pos, "TURRET DOWN");
}

void SectorGauntlet::open_gates_by_kind(GateKind kind, CombatWorld& world) {
    (void)world;
    for (auto& g : gates_) {
        if (g.kind == kind && !g.open) {
            g.open = true;
            if (vfx_) {
                vfx_->ring((g.p1 + g.p2) * 0.5f, theme_.primary, 85.0f, 0.35f, 3);
            }
        }
    }
}

void SectorGauntlet::resolve_gate_collisions(CombatWorld& world) {
    bool any_closed = false;
    bool portal_sealed = false;
    for (const auto& g : gates_) {
        if (!g.open) {
            any_closed = true;
            if (g.kind == GateKind::PortalSeal) portal_sealed = true;
        }
    }
    if (!any_closed) return;

    // 1. Push players out of closed laser barriers
    for (auto& p : world.players) {
        if (!p.alive) continue;
        const float min_d = p.radius + 7.0f;
        for (const auto& g : gates_) {
            if (g.open) continue;
            auto [proj, d] = closest_point_on_seg(p.pos, g.p1, g.p2);
            if (d < min_d) {
                Vec2 normal;
                if (d > 1e-4f) {
                    normal = (p.pos - proj) / d;
                } else {
                    const Vec2 seg = g.p2 - g.p1;
                    normal = Vec2{-seg.y, seg.x}.normalized();
                    if (normal.length_sq() <= 1e-6f) normal = {-1.0f, 0.0f};
                }
                p.pos = proj + normal * min_d;
                const float into = p.vel.dot(normal);
                if (into < 0.0f) {
                    p.vel -= normal * into;
                }
                if (gate_spark_cd_ <= 0.0f) {
                    gate_spark_cd_ = 0.25f;
                    if (vfx_) vfx_->spark(proj, normal * 120.0f, theme_.danger, 4);
                }
            }
        }
    }

    // 2. Keep enemies out of sealed portal vault
    if (portal_sealed) {
        for (auto& e : world.enemies) {
            if (e.pos.x > 945.0f && e.pos.y >= 275.0f && e.pos.y <= 525.0f) {
                e.pos.x = 940.0f;
            }
        }
    }

    // 3. Closed barriers block or ricochet player bullets
    for (std::size_t i = 0; i < world.bullets.size();) {
        auto& b = world.bullets[i];
        bool blocked = false;
        for (const auto& g : gates_) {
            if (g.open) continue;
            auto [proj, d] = closest_point_on_seg(b.pos, g.p1, g.p2);
            if (d <= b.radius + 5.5f) {
                if (b.bounces_left > 0) {
                    --b.bounces_left;
                    Vec2 normal = b.pos - proj;
                    if (normal.length_sq() > 1e-6f) {
                        normal = normal.normalized();
                    } else {
                        const Vec2 seg = g.p2 - g.p1;
                        normal = Vec2{-seg.y, seg.x}.normalized();
                    }
                    const float vdot = b.vel.dot(normal);
                    if (vdot < 0.0f) {
                        b.vel -= normal * (2.0f * vdot);
                    }
                    b.pos = proj + normal * (b.radius + 7.0f);
                    world.sfx("ricochet", 0.35f, true);
                } else {
                    blocked = true;
                    if (vfx_) vfx_->spark(proj, {-100.0f, 0.0f}, theme_.danger, 2);
                }
                break;
            }
        }
        if (blocked) {
            world.bullets[i] = std::move(world.bullets.back());
            world.bullets.pop_back();
        } else {
            ++i;
        }
    }
}

void SectorGauntlet::draw_label(
    gfx::RendererGL& renderer, std::string_view text, Vec2 pos, Color3 col, int size, float alpha
) const {
    if (text_drawer_) {
        text_drawer_(renderer, pos, text, col, size, alpha);
    }
}

void SectorGauntlet::draw(gfx::RendererGL& renderer, float sx, float sy) const {
    const Vec2 off{sx, sy};
    const Color3 primary = theme_.primary;
    const Color3 secondary = theme_.secondary;
    const Color3 accent = theme_.accent;
    const Color3 danger = theme_.danger;
    const Color3 white = theme_.white;
    const Color3 dim = theme_.dim;

    // 0. Entry pad
    const Vec2 entry_p = Vec2{125.0f, 400.0f} + off;
    renderer.draw_circle(entry_p, 28.0f, dim, 1.0f, 110.0f);
    draw_label(renderer, "S" + std::to_string(sector_index_), entry_p, dim, 12, 160.0f);

    // 1. Exit portal
    const Vec2 portal_p = kPortalPos + off;
    if (portal_active_) {
        const Color3 p_col = (sector_index_ >= kSectorCount) ? accent : primary;
        if (vfx_) {
            vfx_->draw_gauntlet_fx(renderer, "portal", portal_p, std::nullopt, p_col, kPortalRadius, 1.0f, elapsed_);
        } else {
            renderer.draw_circle(portal_p, kPortalRadius, p_col, 3.0f);
            renderer.draw_circle(portal_p, kPortalRadius * 0.65f, white, 2.0f);
        }
        const std::string tag = (sector_index_ >= kSectorCount)
            ? "EXTRACT!"
            : ("EXIT -> S" + std::to_string(sector_index_ + 1));
        draw_label(renderer, tag, {portal_p.x, portal_p.y - kPortalRadius - 14.0f}, p_col, 13, 255.0f);
    } else {
        renderer.draw_circle(portal_p, kPortalRadius, dim, 1.0f, 130.0f);
        renderer.draw_circle(portal_p, kPortalRadius * 0.6f, danger, 1.0f, 110.0f);
        draw_label(renderer, "SEALED", {portal_p.x, portal_p.y - kPortalRadius - 14.0f}, dim, 12, 180.0f);
    }

    // 2. Sector 1: Conduit + Receptor + Turrets
    if (sector_index_ == 1 && conduit_.has_value()) {
        const auto& c = *conduit_;
        const Vec2 rec_p = c.receptor_pos + off;
        const Vec2 core_p = c.pos + off;
        const float pulse = 0.78f + 0.22f * std::sin(elapsed_ * 6.0f);

        const Color3 rec_col = (c.state == ConduitState::Delivered) ? primary : accent;
        if (glow_enabled_) renderer.blit_glow(rec_p, rec_col, c.receptor_radius * 1.85f, 120.0f);
        renderer.draw_circle(rec_p, c.receptor_radius, rec_col, 2.0f);
        std::array<Vec2, 6> rec_pts{};
        for (int k = 0; k < 6; ++k) {
            const float a = elapsed_ * 1.4f + static_cast<float>(k) * kTwoPi / 6.0f;
            rec_pts[static_cast<std::size_t>(k)] = {
                rec_p.x + std::cos(a) * c.receptor_radius * 0.68f,
                rec_p.y + std::sin(a) * c.receptor_radius * 0.68f
            };
        }
        renderer.draw_poly(rec_pts, rec_col, 2.0f);
        draw_label(renderer, (c.state == ConduitState::Delivered) ? "LINKED" : "RECEPTOR",
                   {rec_p.x, rec_p.y - c.receptor_radius - 13.0f}, rec_col, 12, 255.0f);

        if (c.state == ConduitState::Carried) {
            renderer.draw_line(core_p, rec_p, accent, 1.0f, 135.0f);
        }

        const float orb_r = c.radius * (0.9f + 0.14f * pulse);
        if (glow_enabled_) renderer.blit_glow(core_p, primary, orb_r * 2.0f, 140.0f);
        renderer.draw_circle(core_p, orb_r + 5.0f, accent, 1.0f, 150.0f);
        renderer.fill_circle(core_p, orb_r, primary);
        renderer.fill_circle(core_p, orb_r * 0.45f, white);
        if (c.state == ConduitState::Idle || c.state == ConduitState::Dropped) {
            draw_label(renderer, "ENERGY CORE", {core_p.x, core_p.y - orb_r - 14.0f}, accent, 12, 255.0f);
        }
    }

    for (const auto& t : turrets_) {
        if (!t.alive) continue;
        const Vec2 tp = t.pos + off;
        const Color3 t_col = (t.hit_flash > 0.0f) ? white : danger;
        if (t.charge_t > 0.0f) {
            const Vec2 dv = Vec2::from_angle(t.angle);
            renderer.draw_line(tp + dv * t.radius, tp + dv * 520.0f, danger, 1.0f, 185.0f);
        }
        std::array<Vec2, 8> oct{};
        for (int k = 0; k < 8; ++k) {
            const float a = static_cast<float>(k) * kTwoPi / 8.0f;
            oct[static_cast<std::size_t>(k)] = {tp.x + std::cos(a) * t.radius, tp.y + std::sin(a) * t.radius};
        }
        renderer.fill_poly(oct, Color3{18, 12, 28}, 230.0f);
        if (glow_enabled_) renderer.blit_glow(tp, t_col, t.radius * 1.6f, 95.0f);
        renderer.draw_poly(oct, t_col, 2.0f);
        const Vec2 barrel_tip = tp + Vec2::from_angle(t.angle) * (t.radius + 9.0f);
        renderer.draw_line(tp, barrel_tip, (t.charge_t > 0.0f) ? accent : t_col, 3.0f);
        const float hp_frac = clamp(t.hp / std::max(0.1f, t.max_hp), 0.0f, 1.0f);
        if (hp_frac < 0.99f) {
            const float bw = 26.0f;
            const float bx = tp.x - bw * 0.5f;
            const float by = tp.y + t.radius + 7.0f;
            renderer.draw_line({bx, by}, {bx + bw, by}, Color3{45, 20, 30}, 3.0f);
            renderer.draw_line({bx, by}, {bx + bw * hp_frac, by}, danger, 3.0f);
        }
    }

    // 3. Sector 2: Pylons
    if (sector_index_ == 2 && !pylons_.empty()) {
        if (pylons_.size() >= 2 && (dual_sync_active_ || puzzle_solved_)) {
            const Vec2 p0 = pylons_[0].pos + off;
            const Vec2 p1 = pylons_[1].pos + off;
            const Color3 arc_col = puzzle_solved_ ? primary : accent;
            if (vfx_) {
                vfx_->draw_gauntlet_fx(renderer, "pylon_beam", p0, p1, arc_col, 36.0f, 1.0f, elapsed_);
            } else {
                renderer.draw_line(p0, p1, arc_col, 3.0f);
            }
        }
        for (const auto& py : pylons_) {
            const Vec2 pp = py.pos + off;
            const Color3 py_col = py.locked ? primary : (py.active_players > 0 ? accent : secondary);
            const float prog = py.locked ? 1.0f : py.charge;
            if (vfx_) {
                vfx_->draw_gauntlet_fx(renderer, "pylon", pp, std::nullopt, py_col, py.radius, prog, elapsed_);
            } else {
                renderer.draw_circle(pp, py.radius, py_col, 2.0f);
                if (prog > 0.02f) renderer.draw_circle(pp, py.radius * prog * 0.85f, white, 2.0f);
            }
            if (py.active_players > 0 && !puzzle_solved_) {
                renderer.draw_line(pp, Vec2{660.0f, 400.0f} + off, py_col, 2.0f, 165.0f);
            }
            const std::string lbl = py.locked ? "SYNCED" : ("PYLON " + std::to_string(py.id + 1) + ": " + std::to_string(static_cast<int>(prog * 100.0f)) + "%");
            draw_label(renderer, lbl, {pp.x, pp.y - py.radius - 14.0f}, py_col, 12, 255.0f);
        }
    }

    // 4. Sector 3: Crystals
    if (sector_index_ == 3 && !crystals_.empty()) {
        for (const auto& c : crystals_) {
            const Vec2 cp = c.pos + off;
            const bool is_next = !c.activated && (c.seq_num == next_crystal_seq_);
            const Color3 c_col = (c.wrong_flash > 0.0f) ? danger
                               : (c.activated ? primary : (is_next ? accent : dim));
            if (is_next) {
                const float pr = c.radius + 9.0f + 4.0f * std::sin(elapsed_ * 7.0f);
                if (glow_enabled_) renderer.blit_glow(cp, accent, pr * 1.5f, 100.0f);
                renderer.draw_circle(cp, pr, accent, 2.0f, 210.0f);
            }
            const float rot = elapsed_ * (is_next ? 1.8f : 0.7f);
            std::array<Vec2, 4> c_pts{};
            for (int k = 0; k < 4; ++k) {
                const float a = rot + static_cast<float>(k) * kTwoPi / 4.0f;
                c_pts[static_cast<std::size_t>(k)] = {cp.x + std::cos(a) * c.radius, cp.y + std::sin(a) * c.radius};
            }
            renderer.fill_poly(c_pts, c.activated ? Color3{20, 45, 50} : Color3{16, 12, 28}, 230.0f);
            if (glow_enabled_ && (c.activated || is_next)) {
                renderer.blit_glow(cp, c_col, c.radius * 1.6f, 95.0f);
            }
            renderer.draw_poly(c_pts, c_col, is_next ? 3.0f : 2.0f);
            draw_label(renderer, std::to_string(c.seq_num), cp, (c.activated || is_next) ? white : c_col, 15, 255.0f);

            if (c.activated) {
                for (const auto& g : gates_) {
                    if (g.id == c.link_gate_id) {
                        renderer.draw_line(cp, (g.p1 + g.p2) * 0.5f + off, primary, 1.0f, 125.0f);
                        break;
                    }
                }
            }
        }
    }

    // 5. Sector 4: Shield Nodes + Boss Shield Dome
    if (sector_index_ == 4) {
        std::optional<Vec2> boss_p;
        if (last_boss_pos_.has_value()) boss_p = *last_boss_pos_ + off;
        if (boss_shielded_ && boss_p.has_value()) {
            const float sr = 60.0f + 4.0f * std::sin(elapsed_ * 6.0f);
            if (glow_enabled_) renderer.blit_glow(*boss_p, accent, sr * 1.4f, 100.0f);
            renderer.draw_circle(*boss_p, sr, accent, 2.0f, 210.0f);
            renderer.draw_circle(*boss_p, sr + 6.0f, primary, 1.0f, 130.0f);
        }
        for (const auto& n : shield_nodes_) {
            if (!n.alive) continue;
            const Vec2 np = n.pos + off;
            const Color3 n_col = (n.hit_flash > 0.0f) ? white : accent;
            if (boss_p.has_value()) {
                if (vfx_) {
                    vfx_->draw_gauntlet_fx(renderer, "beam", np, *boss_p, accent, 36.0f, 1.0f, elapsed_);
                } else {
                    renderer.draw_line(np, *boss_p, accent, 2.0f, 170.0f);
                }
            }
            std::array<Vec2, 6> hex{};
            for (int k = 0; k < 6; ++k) {
                const float a = elapsed_ * 1.6f + static_cast<float>(k) * kTwoPi / 6.0f;
                hex[static_cast<std::size_t>(k)] = {np.x + std::cos(a) * n.radius, np.y + std::sin(a) * n.radius};
            }
            renderer.fill_poly(hex, Color3{18, 16, 36}, 230.0f);
            if (glow_enabled_) renderer.blit_glow(np, n_col, n.radius * 1.6f, 95.0f);
            renderer.draw_poly(hex, n_col, 2.0f);
            renderer.fill_circle(np, 7.0f, primary);
            const float hp_frac = clamp(n.hp / std::max(0.1f, n.max_hp), 0.0f, 1.0f);
            const float bw = 34.0f;
            const float bx = np.x - bw * 0.5f;
            const float by = np.y + n.radius + 9.0f;
            renderer.draw_line({bx, by}, {bx + bw, by}, Color3{45, 25, 45}, 3.0f);
            renderer.draw_line({bx, by}, {bx + bw * hp_frac, by}, accent, 3.0f);
            draw_label(renderer, "SHIELD NODE", {np.x, np.y - n.radius - 13.0f}, accent, 11, 255.0f);
        }
    }

    // 6. Gates
    for (const auto& g : gates_) {
        const Vec2 gp1 = g.p1 + off;
        const Vec2 gp2 = g.p2 + off;
        if (!g.open) {
            const Color3 g_col = (g.kind == GateKind::PortalSeal) ? danger : secondary;
            if (vfx_) {
                vfx_->draw_gauntlet_fx(renderer, "gate", gp1, gp2, g_col, 36.0f, 1.0f, elapsed_);
            } else {
                renderer.draw_line(gp1, gp2, g_col, 4.0f);
                renderer.draw_line(gp1, gp2, white, 1.0f);
            }
        } else if (g.open_anim < 1.0f) {
            const float alpha = std::max(0.0f, 220.0f * (1.0f - g.open_anim));
            renderer.draw_line(gp1, gp2, primary, 2.0f, alpha);
        } else {
            renderer.fill_circle(gp1, 4.0f, dim, 140.0f);
            renderer.fill_circle(gp2, 4.0f, dim, 140.0f);
        }
    }

    // 7. Objective hint strip
    const Color3 hint_col = (hint_flash_t_ > 0.0f) ? danger : (portal_active_ ? primary : accent);
    std::string sname(sector_name());
    for (char& ch : sname) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    draw_label(renderer,
               "SECTOR " + std::to_string(sector_index_) + "/4: " + sname + "  //  " + objective_text(),
               {static_cast<float>(kScreenW) * 0.5f + sx, static_cast<float>(kScreenH) - 78.0f + sy},
               hint_col, 13, 215.0f);
}

void SectorGauntlet::write_snapshot(std::vector<std::uint8_t>& out) const {
    const auto sidx = static_cast<std::uint8_t>(sector_index_);
    write_pod(out, sidx);
    const std::uint8_t flags = static_cast<std::uint8_t>(
        (completed_ ? 1 : 0) |
        (puzzle_solved_ ? 2 : 0) |
        (portal_active_ ? 4 : 0) |
        (dual_sync_active_ ? 8 : 0) |
        (boss_shielded_ ? 16 : 0) |
        (last_boss_pos_.has_value() ? 32 : 0)
    );
    write_pod(out, flags);
    write_pod(out, static_cast<std::uint8_t>(next_crystal_seq_));
    if (last_boss_pos_.has_value()) {
        write_pod(out, last_boss_pos_->x);
        write_pod(out, last_boss_pos_->y);
    }

    write_pod(out, static_cast<std::uint8_t>(gates_.size()));
    for (const auto& g : gates_) {
        write_pod(out, static_cast<std::uint8_t>(g.open ? 1 : 0));
        write_pod(out, g.open_anim);
    }

    write_pod(out, static_cast<std::uint8_t>(pylons_.size()));
    for (const auto& py : pylons_) {
        write_pod(out, py.charge);
        write_pod(out, static_cast<std::uint8_t>(py.locked ? 1 : 0));
        write_pod(out, static_cast<std::uint8_t>(py.active_players));
    }

    write_pod(out, static_cast<std::uint8_t>(crystals_.size()));
    for (const auto& c : crystals_) {
        write_pod(out, static_cast<std::uint8_t>(c.activated ? 1 : 0));
        write_pod(out, c.wrong_flash);
        write_pod(out, c.hit_flash);
    }

    const std::uint8_t has_cond = conduit_.has_value() ? 1 : 0;
    write_pod(out, has_cond);
    if (has_cond) {
        write_pod(out, conduit_->pos.x);
        write_pod(out, conduit_->pos.y);
        write_pod(out, static_cast<std::uint8_t>(conduit_->state));
        write_pod(out, static_cast<std::int8_t>(conduit_->carrier_id));
    }

    write_pod(out, static_cast<std::uint8_t>(shield_nodes_.size()));
    for (const auto& n : shield_nodes_) {
        write_pod(out, n.hp);
        write_pod(out, n.max_hp);
        write_pod(out, static_cast<std::uint8_t>(n.alive ? 1 : 0));
        write_pod(out, n.hit_flash);
    }

    write_pod(out, static_cast<std::uint8_t>(turrets_.size()));
    for (const auto& t : turrets_) {
        write_pod(out, t.hp);
        write_pod(out, t.max_hp);
        write_pod(out, static_cast<std::uint8_t>(t.alive ? 1 : 0));
        write_pod(out, t.angle);
        write_pod(out, t.charge_t);
        write_pod(out, t.hit_flash);
    }
}

bool SectorGauntlet::read_snapshot(std::span<const std::uint8_t> data, std::size_t& offset) {
    std::uint8_t sidx = 1, flags = 0, next_seq = 1;
    if (!read_pod(data, offset, sidx) || !read_pod(data, offset, flags) || !read_pod(data, offset, next_seq)) {
        return false;
    }
    if (static_cast<int>(sidx) != sector_index_) {
        setup_sector(sidx);
        sector_spawned_ = true;
    }
    completed_ = (flags & 1) != 0;
    puzzle_solved_ = (flags & 2) != 0;
    portal_active_ = (flags & 4) != 0;
    dual_sync_active_ = (flags & 8) != 0;
    boss_shielded_ = (flags & 16) != 0;
    next_crystal_seq_ = next_seq;
    if (flags & 32) {
        Vec2 bp{};
        if (!read_pod(data, offset, bp.x) || !read_pod(data, offset, bp.y)) return false;
        last_boss_pos_ = bp;
    } else {
        last_boss_pos_.reset();
    }

    std::uint8_t gcount = 0;
    if (!read_pod(data, offset, gcount)) return false;
    for (std::uint8_t i = 0; i < gcount; ++i) {
        std::uint8_t op = 0;
        float oa = 0.0f;
        if (!read_pod(data, offset, op) || !read_pod(data, offset, oa)) return false;
        if (i < gates_.size()) {
            gates_[i].open = (op != 0);
            gates_[i].open_anim = oa;
        }
    }

    std::uint8_t pcount = 0;
    if (!read_pod(data, offset, pcount)) return false;
    for (std::uint8_t i = 0; i < pcount; ++i) {
        float ch = 0.0f;
        std::uint8_t lk = 0, ap = 0;
        if (!read_pod(data, offset, ch) || !read_pod(data, offset, lk) || !read_pod(data, offset, ap)) return false;
        if (i < pylons_.size()) {
            pylons_[i].charge = ch;
            pylons_[i].locked = (lk != 0);
            pylons_[i].active_players = ap;
        }
    }

    std::uint8_t ccount = 0;
    if (!read_pod(data, offset, ccount)) return false;
    for (std::uint8_t i = 0; i < ccount; ++i) {
        std::uint8_t act = 0;
        float wf = 0.0f, hf = 0.0f;
        if (!read_pod(data, offset, act) || !read_pod(data, offset, wf) || !read_pod(data, offset, hf)) return false;
        if (i < crystals_.size()) {
            crystals_[i].activated = (act != 0);
            crystals_[i].wrong_flash = wf;
            crystals_[i].hit_flash = hf;
        }
    }

    std::uint8_t has_cond = 0;
    if (!read_pod(data, offset, has_cond)) return false;
    if (has_cond) {
        float cx = 0.0f, cy = 0.0f;
        std::uint8_t cst = 0;
        std::int8_t cid = -1;
        if (!read_pod(data, offset, cx) || !read_pod(data, offset, cy) ||
            !read_pod(data, offset, cst) || !read_pod(data, offset, cid)) {
            return false;
        }
        if (conduit_.has_value()) {
            conduit_->pos = {cx, cy};
            conduit_->state = static_cast<ConduitState>(cst);
            conduit_->carrier_id = cid;
        }
    }

    std::uint8_t ncount = 0;
    if (!read_pod(data, offset, ncount)) return false;
    for (std::uint8_t i = 0; i < ncount; ++i) {
        float hp = 0.0f, mhp = 0.0f, hf = 0.0f;
        std::uint8_t al = 1;
        if (!read_pod(data, offset, hp) || !read_pod(data, offset, mhp) ||
            !read_pod(data, offset, al) || !read_pod(data, offset, hf)) {
            return false;
        }
        if (i < shield_nodes_.size()) {
            shield_nodes_[i].hp = hp;
            shield_nodes_[i].max_hp = mhp;
            shield_nodes_[i].alive = (al != 0);
            shield_nodes_[i].hit_flash = hf;
        }
    }

    std::uint8_t tcount = 0;
    if (!read_pod(data, offset, tcount)) return false;
    for (std::uint8_t i = 0; i < tcount; ++i) {
        float hp = 0.0f, mhp = 0.0f, ang = 0.0f, ct = 0.0f, hf = 0.0f;
        std::uint8_t al = 1;
        if (!read_pod(data, offset, hp) || !read_pod(data, offset, mhp) ||
            !read_pod(data, offset, al) || !read_pod(data, offset, ang) ||
            !read_pod(data, offset, ct) || !read_pod(data, offset, hf)) {
            return false;
        }
        if (i < turrets_.size()) {
            turrets_[i].hp = hp;
            turrets_[i].max_hp = mhp;
            turrets_[i].alive = (al != 0);
            turrets_[i].angle = ang;
            turrets_[i].charge_t = ct;
            turrets_[i].hit_flash = hf;
        }
    }

    return true;
}

}  // namespace nd
