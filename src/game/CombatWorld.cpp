#include "game/CombatWorld.hpp"

#include "audio/SynthEngine.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>

namespace nd {

namespace {

constexpr std::uint32_t kSnapshotMagic = 0x4E445331u;  // "NDS1"

Vec2 safe_norm(Vec2 v, Vec2 fallback = {1.0f, 0.0f}) noexcept {
    const float lsq = v.length_sq();
    if (lsq > 1e-8f) {
        const float inv = 1.0f / std::sqrt(lsq);
        return {v.x * inv, v.y * inv};
    }
    return fallback;
}

void rotate_pts(Vec2 origin, std::span<const Vec2> local_pts, float angle_rad,
                std::vector<Vec2>& out, float scale = 1.0f) {
    out.resize(local_pts.size());
    const float c = std::cos(angle_rad);
    const float s = std::sin(angle_rad);
    for (std::size_t i = 0; i < local_pts.size(); ++i) {
        const float dx = local_pts[i].x * scale;
        const float dy = local_pts[i].y * scale;
        out[i] = {origin.x + (dx * c - dy * s), origin.y + (dx * s + dy * c)};
    }
}

template <typename T>
void write_pod(std::vector<std::uint8_t>& out, const T& val) {
    const auto* ptr = reinterpret_cast<const std::uint8_t*>(&val);
    out.insert(out.end(), ptr, ptr + sizeof(T));
}

void write_str(std::vector<std::uint8_t>& out, std::string_view s) {
    const auto len = static_cast<std::uint8_t>(std::min<std::size_t>(s.size(), 255));
    write_pod(out, len);
    out.insert(out.end(), s.data(), s.data() + len);
}

template <typename T>
bool read_pod(std::span<const std::uint8_t> data, std::size_t& off, T& out) {
    if (off + sizeof(T) > data.size()) return false;
    std::memcpy(&out, data.data() + off, sizeof(T));
    off += sizeof(T);
    return true;
}

bool read_str(std::span<const std::uint8_t> data, std::size_t& off, std::string& out) {
    std::uint8_t len = 0;
    if (!read_pod(data, off, len)) return false;
    if (off + len > data.size()) return false;
    out.assign(reinterpret_cast<const char*>(data.data() + off), len);
    off += len;
    return true;
}

}  // namespace

std::optional<CombatWorld::UpgradeSlot> CombatWorld::upgrade_slot(std::string_view id) noexcept {
    if (id == "spread") return UpgSpread;
    if (id == "rapid") return UpgRapid;
    if (id == "pierce") return UpgPierce;
    if (id == "ricochet") return UpgRicochet;
    if (id == "homing") return UpgHoming;
    if (id == "orbitals") return UpgOrbitals;
    if (id == "lightning") return UpgLightning;
    if (id == "shield") return UpgShield;
    if (id == "hyper_dash") return UpgHyperDash;
    if (id == "magnet") return UpgMagnet;
    return std::nullopt;
}

std::optional<CombatWorld::SynergySlot> CombatWorld::synergy_slot(std::string_view id) noexcept {
    if (id == "bullet_storm") return SynBulletStorm;
    if (id == "arc_railgun") return SynArcRailgun;
    if (id == "seeker_swarm") return SynSeekerSwarm;
    if (id == "aegis_barrier") return SynAegisBarrier;
    if (id == "warp_singularity") return SynWarpSingularity;
    return std::nullopt;
}

CombatWorld::CombatWorld(
    std::string_view mode,
    std::string_view ship_id_in,
    std::string_view theme_id,
    gfx::VFXSystem* vfx,
    SynthEngine* audio,
    const SaveData* save_data,
    std::string_view quality,
    const std::vector<std::string>& player_ships,
    int num_players,
    std::uint64_t seed
)
    : vfx_(vfx), audio_(audio), save_data_(save_data), rng_(seed) {
    mode_cfg = get_mode(mode);
    mode_id = mode_cfg.id;
    ship_cfg = get_ship(ship_id_in);
    ship_id = ship_cfg.id;
    theme = get_theme(theme_id.empty() ? "cyber" : theme_id);

    std::string q_id(quality);
    if (q_id.empty()) {
        q_id = save_data_ ? save_data_->quality : "high";
    }
    quality_cfg = get_quality_preset(q_id);
    quality_id = quality_cfg.id;
    glow_enabled_ = quality_cfg.glow_enabled;
    screen_flash_ = save_data_ ? save_data_->screen_flash : true;

    meta_ranks_[0] = read_meta("hull_plating");
    meta_ranks_[1] = read_meta("reactor_core");
    meta_ranks_[2] = read_meta("thruster_boost");
    meta_ranks_[3] = read_meta("salvage_magnet");
    meta_ranks_[4] = read_meta("emp_capacitor");

    bullets.reserve(kMaxPlayerBullets);
    missiles.reserve(kMaxMissiles);
    enemy_bullets.reserve(kMaxEnemyBullets);
    enemies.reserve(kMaxEnemies);
    mines.reserve(kMaxMines);
    xp_shards.reserve(kMaxXpShards);
    powerups.reserve(kMaxPowerups);
    vortices.reserve(kMaxVortices);

    std::vector<std::string> ship_list;
    if (!player_ships.empty()) {
        const std::size_t n = std::min<std::size_t>(2, player_ships.size());
        for (std::size_t i = 0; i < n; ++i) ship_list.push_back(player_ships[i]);
    } else if (num_players == 2 || mode_id == "coop" || mode_id == "versus") {
        const std::string alt = (ship_id != "phantom") ? "phantom" : "interceptor";
        ship_list.push_back(ship_id);
        ship_list.push_back(alt);
    } else {
        ship_list.push_back(ship_id);
    }

    for (std::size_t i = 0; i < ship_list.size(); ++i) {
        players.push_back(make_player(static_cast<int>(i), ship_list[i], static_cast<int>(ship_list.size())));
    }

    if (mode_id == "gauntlet") {
        gauntlet = std::make_unique<SectorGauntlet>(theme, vfx_, audio_, quality_id);
        std::string sname(gauntlet->sector_name());
        for (char& ch : sname) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        set_banner("SECTOR 1 // " + sname, 2.6f);
    } else if (mode_id == "versus") {
        set_banner("VERSUS PVP // FIRST TO 5 KO", 2.5f);
    } else {
        start_wave(1);
    }
}

void CombatWorld::set_seed(std::uint64_t seed) {
    rng_.seed(seed);
}

void CombatWorld::set_text_drawer(gfx::TextDrawFn fn) {
    text_drawer_ = std::move(fn);
    if (gauntlet) gauntlet->set_text_drawer(text_drawer_);
}

float CombatWorld::rand_float(float lo, float hi) {
    std::uniform_real_distribution<float> dist(lo, hi);
    return dist(rng_);
}

int CombatWorld::rand_int(int lo, int hi) {
    std::uniform_int_distribution<int> dist(lo, hi);
    return dist(rng_);
}

int CombatWorld::read_meta(std::string_view meta_id) const {
    if (!save_data_) return 0;
    return std::max(0, save_data_->get_meta_rank(meta_id));
}

PlayerState CombatWorld::make_player(int pid, std::string_view sid, int total_players) {
    const ShipConfig& scfg = get_ship(sid);
    Vec2 pos{static_cast<float>(kScreenW) * 0.5f, static_cast<float>(kScreenH) * 0.5f};
    float ang = 0.0f;
    if (mode_id == "versus") {
        pos = {pid == 0 ? 220.0f : static_cast<float>(kScreenW) - 220.0f, static_cast<float>(kScreenH) * 0.5f};
        ang = (pid == 0) ? 0.0f : kPi;
    } else if (mode_id == "gauntlet") {
        const float y_off = (total_players == 1) ? 0.0f : ((static_cast<float>(pid) - 0.5f) * 90.0f);
        pos = {125.0f, static_cast<float>(kScreenH) * 0.5f + y_off};
    } else if (total_players > 1) {
        const float x_off = (pid == 0) ? -70.0f : 70.0f;
        pos = {static_cast<float>(kScreenW) * 0.5f + x_off, static_cast<float>(kScreenH) * 0.5f};
    }

    const Color3 col = (pid == 0) ? theme.color_by_key(scfg.color_key) : kP2RingColor;
    const int bonus_life = (meta_ranks_[0] >= 3) ? 1 : 0;
    const int lives = scfg.lives + bonus_life;
    const int emp_max = scfg.emp_charges + (meta_ranks_[4] >= 2 ? 1 : 0);
    const float dash_cd = scfg.dash_cd * std::pow(0.94f, static_cast<float>(meta_ranks_[2]));

    PlayerState p;
    p.id = pid;
    p.ship_id = scfg.id;
    p.ship_cfg = scfg;
    p.pos = pos;
    p.angle = ang;
    p.aim_pos = pos + Vec2::from_angle(ang, 140.0f);
    p.auto_fire = save_data_ ? save_data_->auto_fire : false;
    p.aim_assist = save_data_ ? save_data_->aim_assist : true;
    p.radius = scfg.radius;
    p.shape = scfg.shape;
    p.color = col;
    p.lives = lives;
    p.max_lives = lives;
    p.shield = scfg.shield_max;
    p.shield_max = scfg.shield_max;
    p.shield_regen_delay = calc_shield_regen_delay();
    p.dash_charges = scfg.dash_charges;
    p.dash_max_charges = scfg.dash_charges;
    p.dash_cd_duration = dash_cd;
    p.emp_charges = emp_max;
    p.emp_max_charges = emp_max;
    p.orbital_positions.reserve(8);
    return p;
}

PlayerState& CombatWorld::add_player(std::string_view sid) {
    if (players.size() >= 2) return players[1];
    players.push_back(make_player(1, sid, 2));
    return players[1];
}

void CombatWorld::set_theme(std::string_view theme_id) {
    set_theme(get_theme(theme_id));
}

void CombatWorld::set_theme(const Theme& t) {
    theme = t;
    if (!players.empty()) {
        players[0].color = theme.color_by_key(players[0].ship_cfg.color_key);
    }
    if (players.size() > 1) {
        players[1].color = kP2RingColor;
    }
    if (boss.has_value()) {
        const auto& bdef = kBossDefs[static_cast<std::size_t>(bosses_defeated % 3)];
        boss->color = theme.color_by_key(bdef.color_key);
    }
    if (gauntlet) gauntlet->set_theme(theme);
}

void CombatWorld::set_quality(std::string_view q_id) {
    quality_cfg = get_quality_preset(q_id);
    quality_id = quality_cfg.id;
    glow_enabled_ = quality_cfg.glow_enabled;
    if (gauntlet) gauntlet->set_quality(quality_id);
}

std::pair<float, float> CombatWorld::consume_feedback() noexcept {
    const auto out = std::make_pair(pending_shake, pending_hitstop);
    pending_shake = 0.0f;
    pending_hitstop = 0.0f;
    return out;
}

void CombatWorld::sfx(std::string_view name, float volume, bool jitter) {
    if (audio_) {
        audio_->play(name, volume, jitter);
    }
}

float CombatWorld::calc_shield_regen_delay() const noexcept {
    float base = 6.5f * std::pow(0.88f, static_cast<float>(meta_ranks_[0]));
    if (synergy_flags_[SynAegisBarrier]) base *= 0.72f;
    return base * std::pow(0.82f, static_cast<float>(upgrade_stacks_[UpgShield]));
}

float CombatWorld::calc_dash_cd(const PlayerState* p) const noexcept {
    const ShipConfig& scfg = p ? p->ship_cfg : ship_cfg;
    return scfg.dash_cd * std::pow(0.94f, static_cast<float>(meta_ranks_[2]))
                        * std::pow(0.82f, static_cast<float>(upgrade_stacks_[UpgHyperDash]));
}

float CombatWorld::calc_magnet_radius() const noexcept {
    return 125.0f * (1.0f + 0.20f * static_cast<float>(meta_ranks_[3]))
                  * (1.0f + 0.70f * static_cast<float>(upgrade_stacks_[UpgMagnet]));
}

float CombatWorld::calc_emp_radius() const noexcept {
    return 440.0f * (1.0f + 0.20f * static_cast<float>(meta_ranks_[4]));
}

float CombatWorld::calc_emp_damage() const noexcept {
    return 9.0f * (1.0f + 0.20f * static_cast<float>(meta_ranks_[4]));
}

int CombatWorld::upgrade_level(std::string_view id) const noexcept {
    if (auto s = upgrade_slot(id)) return upgrade_stacks_[*s];
    return 0;
}

bool CombatWorld::has_synergy(std::string_view id) const noexcept {
    if (auto s = synergy_slot(id)) return synergy_flags_[*s];
    return false;
}

int CombatWorld::synergy_count() const noexcept {
    int c = 0;
    for (bool f : synergy_flags_) {
        if (f) ++c;
    }
    return c;
}

std::unordered_map<std::string, int> CombatWorld::upgrades_map() const {
    std::unordered_map<std::string, int> out;
    const auto& upgs = upgrades();
    for (std::size_t i = 0; i < upgs.size() && i < UpgCount; ++i) {
        if (upgrade_stacks_[i] > 0) {
            out[upgs[i].id] = upgrade_stacks_[i];
        }
    }
    return out;
}

std::vector<std::string> CombatWorld::synergies_list() const {
    std::vector<std::string> out;
    const auto& syns = synergies();
    for (std::size_t i = 0; i < syns.size() && i < SynCount; ++i) {
        if (synergy_flags_[i]) out.push_back(syns[i].id);
    }
    return out;
}

ComputedStats CombatWorld::get_computed_stats() const {
    const PlayerState& p = players[0];
    const int rc = meta_ranks_[1];
    const int tb = meta_ranks_[2];
    const float spd = p.ship_cfg.speed * (1.0f + 0.06f * static_cast<float>(tb))
                                       * (1.0f + 0.10f * static_cast<float>(upgrade_stacks_[UpgMagnet]));
    const float shd_bonus = (p.shield > 0) ? (1.0f + 0.08f * static_cast<float>(upgrade_stacks_[UpgShield])) : 1.0f;
    float rate = p.ship_cfg.fire_rate
        * (1.0f + 0.08f * static_cast<float>(rc))
        * std::pow(1.16f, static_cast<float>(upgrade_stacks_[UpgRapid]))
        * (1.0f + 0.08f * static_cast<float>(upgrade_stacks_[UpgMagnet]))
        * shd_bonus
        * (1.0f + 0.02f * static_cast<float>(overclock_stacks));
    if (synergy_flags_[SynBulletStorm]) rate *= 1.15f;

    const float spread_norm = 1.0f / (1.0f + 0.10f * static_cast<float>(upgrade_stacks_[UpgSpread]));
    float dmg = p.ship_cfg.damage
        * (1.0f + 0.08f * static_cast<float>(rc))
        * (1.0f + 0.25f * static_cast<float>(upgrade_stacks_[UpgPierce]))
        * spread_norm
        * shd_bonus
        * (1.0f + 0.05f * static_cast<float>(overclock_stacks));
    if (synergy_flags_[SynArcRailgun]) dmg *= 1.35f;

    ComputedStats st;
    st.speed = spd;
    st.fire_rate = rate;
    st.damage = dmg;
    st.pellets = p.ship_cfg.pellets + upgrade_stacks_[UpgSpread] + (synergy_flags_[SynBulletStorm] ? 2 : 0);
    st.pierce = p.ship_cfg.pierce + upgrade_stacks_[UpgPierce] + (synergy_flags_[SynArcRailgun] ? 2 : 0);
    st.ricochet = upgrade_stacks_[UpgRicochet];
    st.dash_cd = calc_dash_cd(&p);
    st.magnet_radius = static_cast<int>(calc_magnet_radius());
    st.emp_radius = static_cast<int>(calc_emp_radius());
    st.shield_regen_delay = calc_shield_regen_delay();
    st.overclock_stacks = overclock_stacks;
    st.synergies = synergies_list();
    return st;
}

void CombatWorld::unlock_ach(std::string_view ach_id) {
    for (const auto& a : unlocked_achievements) {
        if (a == ach_id) return;
    }
    if (save_data_ && save_data_->has_achievement(ach_id)) return;
    const AchievementConfig* meta = find_achievement(ach_id);
    if (!meta) return;
    unlocked_achievements.emplace_back(ach_id);
    if (vfx_ && !players.empty()) {
        vfx_->floating_text(
            {players[0].pos.x, std::max(40.0f, players[0].pos.y - 44.0f)},
            "ACHIEVEMENT: " + meta->name + " (+" + std::to_string(meta->reward_shards) + ")",
            meta->color, 18, 1.4f
        );
    }
}

void CombatWorld::award_shards(int amount) {
    if (amount <= 0) return;
    const int scaled = std::max(1, static_cast<int>(std::lround(static_cast<float>(amount) * (1.0f + 0.15f * static_cast<float>(meta_ranks_[3])))));
    shards_earned += scaled;
    sfx("shard", 0.50f, true);
}

void CombatWorld::add_xp(int amount) {
    if (amount <= 0) return;
    xp += amount;
    while (xp >= xp_next && !pending_upgrade) {
        trigger_level_up();
    }
}

void CombatWorld::trigger_level_up() {
    xp -= xp_next;
    ++level;
    xp_next = 105 + level * 46 + static_cast<int>(std::pow(static_cast<double>(level), 1.50) * 15.0);
    xp = std::min(xp, xp_next - 1);

    std::vector<UpgradeConfig> available;
    const auto& all_upgs = upgrades();
    available.reserve(all_upgs.size());
    for (const auto& u : all_upgs) {
        if (upgrade_level(u.id) < u.max_stacks) {
            available.push_back(u);
        }
    }

    sfx("levelup", 0.85f, false);
    if (vfx_ && !players.empty()) {
        vfx_->ring(players[0].pos, theme.accent, 110.0f, 0.40f, 3);
    }

    if (!available.empty()) {
        std::shuffle(available.begin(), available.end(), rng_);
        const std::size_t k = std::min<std::size_t>(3, available.size());
        upgrade_choices.assign(available.begin(), available.begin() + static_cast<std::ptrdiff_t>(k));
        pending_upgrade = true;
    } else {
        ++overclock_stacks;
        for (auto& p : players) {
            if (p.alive) p.shield = std::min(p.shield_max + 1, p.shield + 1);
        }
        score += 150 * combo;
        award_shards(2);
        if (vfx_ && !players.empty()) {
            vfx_->floating_text(
                {players[0].pos.x, players[0].pos.y - 24.0f},
                "OVERCLOCK x" + std::to_string(overclock_stacks) + "! +5% DMG",
                theme.accent, 19, 0.95f
            );
        }
    }
}

void CombatWorld::skip_upgrade_draft() {
    pending_upgrade = false;
    upgrade_choices.clear();
}

bool CombatWorld::apply_upgrade(std::string_view upgrade_id) {
    const UpgradeConfig* spec = find_upgrade(upgrade_id);
    const auto slot = upgrade_slot(upgrade_id);
    if (!spec || !slot) return false;
    if (upgrade_stacks_[*slot] >= spec->max_stacks) return false;

    ++upgrade_stacks_[*slot];
    pending_upgrade = false;
    upgrade_choices.clear();

    if (*slot == UpgShield) {
        const float delay = calc_shield_regen_delay();
        for (auto& p : players) {
            ++p.shield_max;
            p.shield = p.shield_max;
            p.shield_regen_delay = delay;
            p.shield_regen_timer = 0.0f;
        }
    } else if (*slot == UpgHyperDash) {
        for (auto& p : players) {
            p.dash_cd_duration = calc_dash_cd(&p);
            p.dash_cd_timer = std::min(p.dash_cd_timer, p.dash_cd_duration);
        }
    }

    sfx("ui_upgrade", 0.9f, false);
    if (vfx_ && !players.empty()) {
        vfx_->ring(players[0].pos, spec->color, 95.0f, 0.35f, 3);
        vfx_->floating_text({players[0].pos.x, players[0].pos.y - 28.0f}, spec->name, spec->color, 20, 1.0f);
    }

    const auto& syns = synergies();
    for (std::size_t i = 0; i < syns.size() && i < SynCount; ++i) {
        if (synergy_flags_[i]) continue;
        if (upgrade_level(syns[i].parent_a) >= 2 && upgrade_level(syns[i].parent_b) >= 2) {
            synergy_flags_[i] = true;
            const float delay = calc_shield_regen_delay();
            for (auto& p : players) p.shield_regen_delay = delay;
            sfx("evolve", 1.0f, false);
            pending_shake = std::max(pending_shake, 9.0f);
            if (vfx_ && !players.empty()) {
                vfx_->ring(players[0].pos, syns[i].color, 170.0f, 0.55f, 4);
                vfx_->floating_text(
                    {players[0].pos.x, std::max(45.0f, players[0].pos.y - 48.0f)},
                    "EVOLVED: " + syns[i].name + "!", syns[i].color, 24, 1.5f
                );
            }
            unlock_ach("evolved");
        }
    }
    return true;
}

void CombatWorld::set_banner(std::string_view text, float duration) {
    banner_text = std::string(text);
    banner_timer = duration;
    banner_duration = duration;
}

bool CombatWorld::is_boss_wave(int wave_num) const noexcept {
    if (mode_id == "boss_rush") return true;
    if (mode_id == "versus" || mode_id == "gauntlet") return false;
    const int interval = std::max(1, mode_cfg.boss_interval);
    return wave_num > 0 && (wave_num % interval == 0);
}

void CombatWorld::start_wave(int wave_num) {
    wave = wave_num;
    wave_queue.clear();
    wave_spawn_t = 0.25f;

    if (wave >= 10 && (mode_id == "arcade" || mode_id == "endless")) {
        unlock_ach("wave_10");
    }

    if (is_boss_wave(wave_num)) {
        const int boss_idx = ((mode_id == "boss_rush") ? (wave_num - 1) : bosses_defeated) % 3;
        spawn_boss(boss_idx, wave_num);
        if (boss.has_value()) {
            set_banner("WARNING // " + boss->name, 2.8f);
        }
        sfx("boss_warn", 0.95f, false);
        return;
    }

    int count = 5 + wave_num * 2 + (wave_num / 2) * 2;
    if (players.size() > 1) count = static_cast<int>(static_cast<float>(count) * 1.35f);
    if (mode_id == "endless" && wave_num > 10) count += (wave_num - 10) * 2;
    count = std::min(count, 54);

    std::vector<EnemyKind> pool{EnemyKind::Drone};
    if (wave_num >= 2) { pool.push_back(EnemyKind::Viper); pool.push_back(EnemyKind::Drone); }
    if (wave_num >= 3) { pool.push_back(EnemyKind::Tank); pool.push_back(EnemyKind::Sniper); }
    if (wave_num >= 4) { pool.push_back(EnemyKind::Splitter); pool.push_back(EnemyKind::Viper); }
    if (wave_num >= 6) { pool.push_back(EnemyKind::Weaver); pool.push_back(EnemyKind::Sniper); pool.push_back(EnemyKind::Tank); }

    for (int i = 0; i < count; ++i) {
        if (i == 0 && wave_num >= 3) {
            wave_queue.push_back(EnemyKind::Tank);
        } else {
            wave_queue.push_back(pool[static_cast<std::size_t>(rand_int(0, static_cast<int>(pool.size()) - 1))]);
        }
    }

    const char* sub = kWaveSubtitles[static_cast<std::size_t>((wave_num - 1) % 7)];
    set_banner("WAVE " + std::to_string(wave_num) + " // " + sub, 2.3f);
    sfx("wave", 0.85f, false);
}

void CombatWorld::spawn_boss(int boss_idx, int wave_num) {
    const auto& bdef = kBossDefs[static_cast<std::size_t>(boss_idx % 3)];
    const int cycle = bosses_defeated / 3;
    float hp_scale = 1.0f + static_cast<float>(cycle) * 0.45f + static_cast<float>(std::max(0, wave_num - 5)) * 0.04f;
    if (mode_id == "boss_rush") hp_scale = 1.0f + static_cast<float>(boss_idx) * 0.12f;
    if (players.size() > 1) hp_scale *= 1.35f;
    const float max_hp = bdef.max_hp * hp_scale;

    BossState b;
    b.kind = bdef.kind;
    b.name = bdef.name;
    b.hp = max_hp;
    b.max_hp = max_hp;
    b.phase = 1;
    b.max_phases = 3;
    b.pos = {static_cast<float>(kScreenW) * 0.5f, -80.0f};
    b.radius = bdef.radius;
    b.color = theme.color_by_key(bdef.color_key);
    b.score_value = bdef.score;
    boss = std::move(b);
}

Vec2 CombatWorld::random_edge_pos(float margin) {
    const int edge = rand_int(0, 3);
    if (edge == 0) return {-margin, rand_float(48.0f, static_cast<float>(kScreenH) - 48.0f)};
    if (edge == 1) return {static_cast<float>(kScreenW) + margin, rand_float(48.0f, static_cast<float>(kScreenH) - 48.0f)};
    if (edge == 2) return {rand_float(48.0f, static_cast<float>(kScreenW) - 48.0f), -margin};
    return {rand_float(48.0f, static_cast<float>(kScreenW) - 48.0f), static_cast<float>(kScreenH) + margin};
}

void CombatWorld::spawn_enemy(EnemyKind kind, std::optional<Vec2> pos, bool is_mini) {
    if (static_cast<int>(enemies.size()) >= kMaxEnemies) return;
    const Vec2 p = pos.has_value() ? *pos : random_edge_pos();
    const float w_scale = 1.0f + static_cast<float>(wave - 1) * 0.12f + static_cast<float>(std::max(0, wave - 10)) * 0.04f;

    float hp = 1.2f;
    float radius = 11.5f;
    Color3 col = theme.secondary;
    int score_v = 18;
    int xp_n = 1;

    switch (kind) {
        case EnemyKind::Tank:
            hp = 4.2f * w_scale; radius = 18.0f; col = theme.accent; score_v = 45; xp_n = 3; break;
        case EnemyKind::Viper:
            hp = 1.8f * w_scale; radius = 12.0f; col = theme.danger; score_v = 30; xp_n = 2; break;
        case EnemyKind::Sniper:
            hp = 2.0f * w_scale; radius = 13.0f; col = theme.secondary; score_v = 35; xp_n = 2; break;
        case EnemyKind::Splitter:
            hp = 3.0f * w_scale; radius = 16.0f; col = theme.primary; score_v = 40; xp_n = 2; break;
        case EnemyKind::Weaver:
            hp = 2.6f * w_scale; radius = 15.0f; col = theme.grid_bright; score_v = 40; xp_n = 2; break;
        case EnemyKind::Drone:
        default:
            hp = (is_mini ? 0.9f : 1.2f) * w_scale;
            radius = is_mini ? 8.0f : 11.5f;
            col = is_mini ? theme.accent : theme.secondary;
            score_v = is_mini ? 12 : 18;
            xp_n = 1;
            break;
    }

    Enemy e;
    e.kind = is_mini ? EnemyKind::Drone : kind;
    e.pos = p;
    e.hp = hp;
    e.max_hp = hp;
    e.radius = radius;
    e.angle = rand_float(0.0f, kTwoPi);
    e.color = col;
    e.score_value = score_v;
    e.xp_count = xp_n;
    e.spawn_t = is_mini ? 0.15f : 0.40f;
    e.is_mini = is_mini;
    e.state_t = rand_float(0.35f, 1.05f);
    e.uid = next_enemy_uid_++;
    enemies.push_back(e);
}

bool CombatWorld::trigger_dash(std::optional<Vec2> move_dir, int player_id) {
    if (dying || game_over || pending_upgrade) return false;
    if (player_id < 0 || player_id >= static_cast<int>(players.size())) return false;
    PlayerState& p = players[static_cast<std::size_t>(player_id)];
    if (!p.alive || p.dash_charges <= 0 || p.dash_t > 0.0f || p.dash_lock_t > 0.0f) return false;

    Vec2 d = move_dir.has_value() ? *move_dir : p.vel;
    if (d.length_sq() < 1e-4f) d = Vec2::from_angle(p.angle);
    p.dash_dir = safe_norm(d);
    p.dash_t = 0.18f;
    --p.dash_charges;
    if (p.dash_cd_timer <= 0.0f) p.dash_cd_timer = p.dash_cd_duration;
    p.dash_afterimage_t = 0.0f;
    ++p.dash_serial;
    p.dash_lock_t = 0.16f;
    p.invuln_t = std::max(p.invuln_t, 0.26f);

    sfx("dash", 0.85f, true);
    if (vfx_) {
        vfx_->burst(p.pos, p.color, 10, {80.0f, 220.0f}, {2.0f, 4.0f});
        vfx_->ring(p.pos, p.color, 60.0f, 0.22f, 2);
        vfx_->grid_impulse(p.pos, 22.0f, 140.0f);
    }

    if (synergy_flags_[SynWarpSingularity] && static_cast<int>(vortices.size()) < kMaxVortices) {
        const auto* syn = find_synergy("warp_singularity");
        WarpVortex v;
        v.pos = p.pos;
        v.color = syn ? syn->color : Color3{200, 120, 255};
        v.owner_id = p.id;
        vortices.push_back(v);
    }
    return true;
}

bool CombatWorld::trigger_emp(int player_id) {
    if (dying || game_over || pending_upgrade) return false;
    if (player_id < 0 || player_id >= static_cast<int>(players.size())) return false;
    PlayerState& p = players[static_cast<std::size_t>(player_id)];
    if (!p.alive || p.emp_charges <= 0 || p.emp_lock_t > 0.0f) return false;

    --p.emp_charges;
    p.emp_lock_t = 0.25f;
    p.invuln_t = std::max(p.invuln_t, 0.55f);

    const float emp_radius = calc_emp_radius();
    const float emp_r2 = emp_radius * emp_radius;
    const float emp_dmg = calc_emp_damage();
    const Vec2 origin = p.pos;

    for (std::size_t i = 0; i < enemy_bullets.size();) {
        if (dist_sq(enemy_bullets[i].pos, origin) <= emp_r2) {
            if (vfx_ && frame_spark_count_ < 12) {
                ++frame_spark_count_;
                vfx_->spark(enemy_bullets[i].pos, -enemy_bullets[i].vel * 0.2f, theme.accent, 2);
            }
            enemy_bullets[i] = enemy_bullets.back();
            enemy_bullets.pop_back();
        } else {
            ++i;
        }
    }

    for (auto& m : mines) {
        if (!m.dead && dist_sq(m.pos, origin) <= emp_r2) {
            m.dead = true;
            if (vfx_) vfx_->burst(m.pos, m.color, 7, {60.0f, 170.0f}, {2.0f, 4.0f});
        }
    }

    for (auto& e : enemies) {
        if (e.dead) continue;
        const Vec2 dv = e.pos - origin;
        if (dv.length_sq() <= emp_r2) {
            e.vel += safe_norm(dv) * 260.0f;
            e.stun_t = std::max(e.stun_t, 1.8f);
            damage_enemy(e, emp_dmg, "emp", std::nullopt, true, p.id);
        }
    }

    if (boss.has_value() && !boss->dead) {
        const float rt = emp_radius + boss->radius;
        if (dist_sq(boss->pos, origin) <= rt * rt) {
            damage_boss(emp_dmg * 1.55f, p.id);
        }
    }

    if (mode_id == "versus") {
        for (auto& op : players) {
            if (op.id != p.id && op.alive && op.invuln_t <= 0.0f && op.dash_t <= 0.0f) {
                const Vec2 dv = op.pos - origin;
                if (dv.length_sq() <= emp_r2 * 0.55f) {
                    op.vel += safe_norm(dv) * 320.0f;
                    damage_player(op, p.id);
                }
            }
        }
    }

    sfx("emp_bomb", 1.0f, false);
    pending_shake = std::max(pending_shake, 14.0f);
    pending_hitstop = std::max(pending_hitstop, 0.05f);
    if (vfx_) {
        vfx_->ring(origin, theme.accent, emp_radius, 0.45f, 4);
        vfx_->ring(origin, theme.primary, emp_radius * 0.65f, 0.34f, 3);
        vfx_->grid_impulse(origin, 52.0f, 320.0f);
        if (screen_flash_) vfx_->trigger_flash(theme.accent, 90.0f);
        vfx_->floating_text({origin.x, origin.y - 32.0f}, "EMP NOVA!", theme.accent, 24, 0.9f);
    }
    return true;
}

void CombatWorld::update(float dt, const PlayerInput& input) {
    const std::array<PlayerInput, 1> arr{input};
    update_multi(dt, arr);
}

void CombatWorld::update_multi(float dt, std::span<const PlayerInput> player_inputs) {
    const float raw_dt = clamp(dt, 0.0f, 0.05f);
    if (game_over || pending_upgrade) return;

    frame_lightning_count_ = 0;
    frame_spark_count_ = 0;

    if (dying) {
        dying_t -= raw_dt;
        const float sim_dt = raw_dt * time_scale;
        elapsed += sim_dt;
        if (banner_timer > 0.0f) banner_timer = std::max(0.0f, banner_timer - raw_dt);
        if (damage_vignette > 0.0f) damage_vignette = std::max(0.0f, damage_vignette - raw_dt * 0.5f);
        update_enemies(sim_dt);
        update_boss(sim_dt);
        update_enemy_bullets(sim_dt);
        sweep_dead_entities();
        if (dying_t <= 0.0f) {
            dying = false;
            time_scale = 1.0f;
            game_over = true;
            victory = false;
        }
        return;
    }

    const float sim_dt = raw_dt;
    elapsed += sim_dt;
    if (banner_timer > 0.0f) banner_timer = std::max(0.0f, banner_timer - sim_dt);
    if (graze_text_cd_ > 0.0f) graze_text_cd_ = std::max(0.0f, graze_text_cd_ - sim_dt);
    if (damage_vignette > 0.0f) damage_vignette = std::max(0.0f, damage_vignette - sim_dt * 1.4f);

    update_global_timers(sim_dt);

    const PlayerInput empty_inp{};
    for (std::size_t i = 0; i < players.size(); ++i) {
        const PlayerInput& inp = (i < player_inputs.size()) ? player_inputs[i] : empty_inp;
        update_player_state(players[i], sim_dt, inp);
    }

    if (gauntlet) {
        gauntlet->update(sim_dt, *this);
    }

    update_orbitals(sim_dt);
    update_vortices(sim_dt);
    build_enemy_grid();
    update_bullets(sim_dt);
    update_missiles(sim_dt);
    update_enemies(sim_dt);
    update_boss(sim_dt);
    update_enemy_bullets(sim_dt);
    update_mines(sim_dt);
    update_pickups(sim_dt);
    sweep_dead_entities();

    if (mode_id == "versus") {
        update_versus(sim_dt);
    } else if (mode_id != "gauntlet") {
        update_waves(sim_dt);
    }
}

void CombatWorld::sweep_dead_entities() {
    for (std::size_t i = 0; i < enemies.size();) {
        if (enemies[i].dead) {
            enemies[i] = enemies.back();
            enemies.pop_back();
        } else {
            ++i;
        }
    }
    for (std::size_t i = 0; i < mines.size();) {
        if (mines[i].dead) {
            mines[i] = mines.back();
            mines.pop_back();
        } else {
            ++i;
        }
    }
}

void CombatWorld::update_global_timers(float dt) {
    if (combo_timer > 0.0f) {
        combo_timer = std::max(0.0f, combo_timer - dt);
        if (combo_timer <= 0.0f) {
            combo = 1;
            combo_streak = 0;
        }
    }
}

PlayerState& CombatWorld::nearest_living_player(Vec2 pos) {
    PlayerState* best = &players[0];
    float best_d2 = 1e30f;
    for (auto& p : players) {
        if (!p.alive) continue;
        const float d2 = dist_sq(p.pos, pos);
        if (d2 < best_d2) {
            best_d2 = d2;
            best = &p;
        }
    }
    return *best;
}

const PlayerState& CombatWorld::nearest_living_player(Vec2 pos) const {
    const PlayerState* best = &players[0];
    float best_d2 = 1e30f;
    for (const auto& p : players) {
        if (!p.alive) continue;
        const float d2 = dist_sq(p.pos, pos);
        if (d2 < best_d2) {
            best_d2 = d2;
            best = &p;
        }
    }
    return *best;
}

Enemy* CombatWorld::nearest_enemy_within(Vec2 pos, float max_range) {
    Enemy* best = nullptr;
    float best_d2 = max_range * max_range;
    for (auto& e : enemies) {
        if (e.dead || e.spawn_t > 0.0f) continue;
        const float d2 = dist_sq(e.pos, pos);
        if (d2 < best_d2) {
            best_d2 = d2;
            best = &e;
        }
    }
    return best;
}

std::pair<float, bool> CombatWorld::find_aim_assist_angle(const PlayerState& p, float base_angle) const {
    if (!p.aim_assist) return {base_angle, false};
    constexpr float cone = 0.135f;
    float best_ang = base_angle;
    float best_score = 1e30f;
    bool found = false;

    for (const auto& e : enemies) {
        if (e.dead || e.spawn_t > 0.0f) continue;
        const float d2 = dist_sq(e.pos, p.pos);
        if (d2 < 144.0f || d2 > 462400.0f) continue;
        const float ang = std::atan2(e.pos.y - p.pos.y, e.pos.x - p.pos.x);
        const float diff = wrap_angle(ang - base_angle);
        if (std::abs(diff) <= cone) {
            const float sc = std::abs(diff) * 400.0f + std::sqrt(d2) * 0.25f;
            if (sc < best_score) {
                best_score = sc;
                best_ang = base_angle + diff * 0.65f;
                found = true;
            }
        }
    }

    if (boss.has_value() && !boss->dead && boss->invuln_entry <= 0.0f) {
        const float d2 = dist_sq(boss->pos, p.pos);
        if (d2 >= 144.0f && d2 <= 462400.0f) {
            const float ang = std::atan2(boss->pos.y - p.pos.y, boss->pos.x - p.pos.x);
            const float diff = wrap_angle(ang - base_angle);
            if (std::abs(diff) <= cone) {
                const float sc = std::abs(diff) * 400.0f + std::sqrt(d2) * 0.25f;
                if (sc < best_score) {
                    best_score = sc;
                    best_ang = base_angle + diff * 0.65f;
                    found = true;
                }
            }
        }
    }

    if (mode_id == "versus") {
        for (const auto& op : players) {
            if (op.id == p.id || !op.alive) continue;
            const float d2 = dist_sq(op.pos, p.pos);
            if (d2 >= 144.0f && d2 <= 462400.0f) {
                const float ang = std::atan2(op.pos.y - p.pos.y, op.pos.x - p.pos.x);
                const float diff = wrap_angle(ang - base_angle);
                if (std::abs(diff) <= cone) {
                    const float sc = std::abs(diff) * 400.0f + std::sqrt(d2) * 0.25f;
                    if (sc < best_score) {
                        best_score = sc;
                        best_ang = base_angle + diff * 0.65f;
                        found = true;
                    }
                }
            }
        }
    }

    return {best_ang, found};
}

void CombatWorld::update_player_state(PlayerState& p, float dt, const PlayerInput& inp) {
    if (!p.alive) {
        if (p.respawn_t > 0.0f) {
            p.respawn_t -= dt;
            if (p.respawn_t <= 0.0f) respawn_player(p);
        }
        return;
    }

    if (p.dash_lock_t > 0.0f) p.dash_lock_t = std::max(0.0f, p.dash_lock_t - dt);
    if (p.emp_lock_t > 0.0f) p.emp_lock_t = std::max(0.0f, p.emp_lock_t - dt);
    if (p.invuln_t > 0.0f) p.invuln_t = std::max(0.0f, p.invuln_t - dt);
    if (p.seeker_bounce_cd > 0.0f) p.seeker_bounce_cd = std::max(0.0f, p.seeker_bounce_cd - dt);

    for (float& pt : p.powerup_timers) {
        if (pt > 0.0f) pt = std::max(0.0f, pt - dt);
    }

    if (p.shield < p.shield_max) {
        p.shield_regen_timer += dt;
        p.shield_regen_progress = std::min(1.0f, p.shield_regen_timer / std::max(0.5f, p.shield_regen_delay));
        if (p.shield_regen_timer >= p.shield_regen_delay) {
            ++p.shield;
            p.shield_regen_timer = 0.0f;
            p.shield_regen_progress = 0.0f;
            sfx("powerup", 0.65f, true);
            if (vfx_) vfx_->ring(p.pos, theme.primary, 48.0f, 0.25f, 2);
            if (upgrade_stacks_[UpgShield] > 0) trigger_shield_pulse(p);
        }
    } else {
        p.shield_regen_timer = 0.0f;
        p.shield_regen_progress = 1.0f;
    }

    if (p.dash_charges < p.dash_max_charges) {
        p.dash_cd_timer -= dt;
        p.dash_cd_progress = 1.0f - clamp(p.dash_cd_timer / std::max(0.1f, p.dash_cd_duration), 0.0f, 1.0f);
        if (p.dash_cd_timer <= 0.0f) {
            ++p.dash_charges;
            if (p.dash_charges < p.dash_max_charges) {
                p.dash_cd_timer = p.dash_cd_duration;
            } else {
                p.dash_cd_timer = 0.0f;
                p.dash_cd_progress = 1.0f;
            }
        }
    } else {
        p.dash_cd_timer = 0.0f;
        p.dash_cd_progress = 1.0f;
    }

    p.is_gamepad = inp.is_gamepad;
    p.auto_fire = inp.auto_fire;
    p.aim_assist = inp.aim_assist;

    if (p.is_gamepad && inp.has_aim_dir) {
        if (inp.aim_dir.length_sq() > 0.04f) {
            p.angle = std::atan2(inp.aim_dir.y, inp.aim_dir.x);
            p.aim_pos = p.pos + safe_norm(inp.aim_dir) * 165.0f;
        } else {
            p.aim_pos = p.pos + Vec2::from_angle(p.angle, 165.0f);
        }
    } else if (inp.has_aim_pos) {
        p.aim_pos = inp.aim_pos;
        const Vec2 aim = p.aim_pos - p.pos;
        if (aim.length_sq() > 1e-4f) p.angle = std::atan2(aim.y, aim.x);
    } else if (inp.has_aim_dir && inp.aim_dir.length_sq() > 0.04f) {
        p.angle = std::atan2(inp.aim_dir.y, inp.aim_dir.x);
        p.aim_pos = p.pos + safe_norm(inp.aim_dir) * 165.0f;
    }

    p.aim_pos.x = clamp(p.aim_pos.x, 8.0f, static_cast<float>(kScreenW) - 8.0f);
    p.aim_pos.y = clamp(p.aim_pos.y, 8.0f, static_cast<float>(kScreenH) - 8.0f);

    if (inp.dash_pressed) trigger_dash(inp.move_vec, p.id);
    if (inp.emp_pressed) trigger_emp(p.id);

    float spd_mul = (1.0f + 0.06f * static_cast<float>(meta_ranks_[2]))
                  * (1.0f + 0.10f * static_cast<float>(upgrade_stacks_[UpgMagnet]));
    if (p.powerup_timers[static_cast<std::size_t>(PowerupKind::Speed)] > 0.0f) spd_mul *= 1.45f;
    if (p.powerup_timers[static_cast<std::size_t>(PowerupKind::Overdrive)] > 0.0f) spd_mul *= 1.35f;

    if (p.dash_t > 0.0f) {
        p.dash_t = std::max(0.0f, p.dash_t - dt);
        p.vel = p.dash_dir * 920.0f;
        if (vfx_ && quality_cfg.afterimages) {
            p.dash_afterimage_t -= dt;
            if (p.dash_afterimage_t <= 0.0f) {
                p.dash_afterimage_t = 0.035f;
                std::vector<Vec2> pts;
                rotate_pts(p.pos, p.shape, p.angle, pts);
                vfx_->afterimage(pts, p.color, 0.20f);
            }
        }
        if (p.dash_t <= 0.0f && upgrade_stacks_[UpgHyperDash] > 0) {
            trigger_dash_end_burst(p);
        }
    } else {
        const float mv_mag = std::min(1.0f, inp.move_vec.length());
        const Vec2 target_vel = (mv_mag > 0.0f)
            ? safe_norm(inp.move_vec) * (p.ship_cfg.speed * spd_mul * mv_mag)
            : Vec2{0.0f, 0.0f};
        const float rate = (mv_mag > 0.0f) ? 14.0f : 10.5f;
        p.vel = lerp(p.vel, target_vel, exp_smooth(rate, dt));
    }

    if (boss.has_value() && std::abs(boss->gravity_pull) > 1e-2f) {
        const Vec2 to_boss = boss->pos - p.pos;
        if (to_boss.length_sq() > 16.0f) {
            p.pos += safe_norm(to_boss) * (boss->gravity_pull * dt);
        }
    }

    p.pos += p.vel * dt;
    const float pad = p.radius + 4.0f;
    p.pos.x = clamp(p.pos.x, pad, static_cast<float>(kScreenW) - pad);
    p.pos.y = clamp(p.pos.y, pad, static_cast<float>(kScreenH) - pad);

    if (vfx_ && p.vel.length_sq() > 900.0f) {
        p.thruster_t -= dt;
        if (p.thruster_t <= 0.0f) {
            p.thruster_t = 0.045f;
            const Vec2 back = -Vec2::from_angle(p.angle);
            vfx_->spark(p.pos + back * 12.0f, back * 120.0f, p.color, 1);
        }
    }

    auto [assisted_angle, locking] = find_aim_assist_angle(p, p.angle);
    p.aim_locking = locking;

    p.fire_cool = std::max(0.0f, p.fire_cool - dt);
    if ((p.auto_fire || inp.fire_held) && p.fire_cool <= 0.0f) {
        fire_weapons(p, assisted_angle);
    }

    const int homing_stacks = upgrade_stacks_[UpgHoming];
    if (homing_stacks > 0 && (!enemies.empty() || boss.has_value() || mode_id == "versus")) {
        p.missile_cool -= dt;
        if (p.missile_cool <= 0.0f) {
            p.missile_cool = std::max(0.42f, 1.40f - 0.20f * static_cast<float>(homing_stacks));
            const int count = 1 + (homing_stacks / 3);
            for (int k = 0; k < count; ++k) {
                spawn_missile(k, count, homing_stacks, std::nullopt, std::nullopt, &p);
            }
        }
    }

    if (mode_id == "versus" && p.dash_t > 0.0f && upgrade_stacks_[UpgHyperDash] > 0) {
        for (auto& op : players) {
            if (op.id != p.id && op.alive && op.invuln_t <= 0.0f && op.dash_t <= 0.0f) {
                const float rr = p.radius + op.radius + 18.0f;
                if (dist_sq(op.pos, p.pos) <= rr * rr) {
                    damage_player(op, p.id);
                }
            }
        }
    }
}

void CombatWorld::trigger_shield_pulse(PlayerState& p) {
    const int stacks = upgrade_stacks_[UpgShield];
    if (stacks <= 0) return;
    constexpr float r = 160.0f;
    constexpr float r2 = r * r;
    const float dmg = 4.0f + 1.5f * static_cast<float>(stacks);
    for (auto& e : enemies) {
        if (e.dead || e.spawn_t > 0.0f) continue;
        const Vec2 dv = e.pos - p.pos;
        if (dv.length_sq() <= r2) {
            e.vel += safe_norm(dv) * 180.0f;
            damage_enemy(e, dmg, "shield_pulse", std::nullopt, true, p.id);
        }
    }
    if (vfx_) vfx_->ring(p.pos, Color3{95, 225, 255}, r, 0.30f, 3);
}

void CombatWorld::trigger_dash_end_burst(PlayerState& p) {
    const int stacks = upgrade_stacks_[UpgHyperDash];
    const float r = 95.0f + 12.0f * static_cast<float>(stacks);
    const float r2 = r * r;
    const float dmg = 2.2f * static_cast<float>(stacks);
    for (auto& e : enemies) {
        if (e.dead || e.spawn_t > 0.0f) continue;
        if (dist_sq(e.pos, p.pos) <= r2) {
            damage_enemy(e, dmg, "hyper_dash", std::nullopt, true, p.id);
        }
    }
    if (vfx_) {
        const auto* u = find_upgrade("hyper_dash");
        vfx_->ring(p.pos, u ? u->color : theme.accent, r, 0.22f, 2);
    }
}

void CombatWorld::fire_weapons(PlayerState& p, float fire_angle) {
    const int rc = meta_ranks_[1];
    const int rapid_s = upgrade_stacks_[UpgRapid];
    const int spread_s = upgrade_stacks_[UpgSpread];
    const int pierce_s = upgrade_stacks_[UpgPierce];
    const int rico_s = upgrade_stacks_[UpgRicochet];
    const float shd_bonus = (p.shield > 0) ? (1.0f + 0.08f * static_cast<float>(upgrade_stacks_[UpgShield])) : 1.0f;
    const float mag_rate = 1.0f + 0.08f * static_cast<float>(upgrade_stacks_[UpgMagnet]);
    const bool bullet_storm = synergy_flags_[SynBulletStorm];
    const bool arc_rail = synergy_flags_[SynArcRailgun];

    float rate = p.ship_cfg.fire_rate
        * (1.0f + 0.08f * static_cast<float>(rc))
        * std::pow(1.16f, static_cast<float>(rapid_s))
        * mag_rate
        * shd_bonus
        * (1.0f + 0.02f * static_cast<float>(overclock_stacks))
        * (bullet_storm ? 1.15f : 1.0f);
    if (p.powerup_timers[static_cast<std::size_t>(PowerupKind::Rapid)] > 0.0f) rate *= 1.60f;
    if (p.powerup_timers[static_cast<std::size_t>(PowerupKind::Overdrive)] > 0.0f) rate *= 1.50f;
    p.fire_cool = 1.0f / std::max(1.0f, rate);

    int pellets = p.ship_cfg.pellets + spread_s + (bullet_storm ? 2 : 0);
    if (p.powerup_timers[static_cast<std::size_t>(PowerupKind::Triple)] > 0.0f) pellets += 2;

    float base_spread = p.ship_cfg.spread + static_cast<float>(spread_s) * 0.055f;
    if (pellets > 1) base_spread = std::max(base_spread, 0.14f + 0.025f * static_cast<float>(std::min(5, pellets)));

    const float b_speed = p.ship_cfg.bullet_speed
        * std::pow(1.10f, static_cast<float>(rapid_s))
        * (1.0f + 0.10f * static_cast<float>(rico_s))
        * (bullet_storm ? 1.18f : 1.0f);
    const float spread_norm = 1.0f / (1.0f + 0.10f * static_cast<float>(spread_s));
    float dmg = p.ship_cfg.damage
        * (1.0f + 0.08f * static_cast<float>(rc))
        * (1.0f + 0.25f * static_cast<float>(pierce_s))
        * spread_norm
        * shd_bonus
        * (1.0f + 0.05f * static_cast<float>(overclock_stacks))
        * (arc_rail ? 1.35f : 1.0f);
    if (p.powerup_timers[static_cast<std::size_t>(PowerupKind::Overdrive)] > 0.0f) dmg *= 1.40f;

    const int pierce = p.ship_cfg.pierce + pierce_s + (arc_rail ? 2 : 0);
    const bool is_rail = pierce > 0 || arc_rail;
    Color3 b_color = p.color;
    if (arc_rail) {
        const auto* syn = find_synergy("arc_railgun");
        b_color = syn ? syn->color : theme.accent;
    } else if (bullet_storm) {
        const auto* syn = find_synergy("bullet_storm");
        b_color = syn ? syn->color : theme.primary;
    } else if (is_rail) {
        b_color = theme.accent;
    }

    const Vec2 fwd = Vec2::from_angle(fire_angle);
    for (int i = 0; i < pellets; ++i) {
        if (static_cast<int>(bullets.size()) >= kMaxPlayerBullets) break;
        const float offset = (pellets > 1)
            ? (static_cast<float>(i) - static_cast<float>(pellets - 1) * 0.5f) * (base_spread / static_cast<float>(pellets - 1))
            : 0.0f;
        const float ang = fire_angle + offset + rand_float(-0.014f, 0.014f);
        Bullet b;
        b.pos = p.pos + fwd * (p.radius + 4.0f);
        b.vel = Vec2::from_angle(ang, b_speed);
        b.damage = dmg;
        b.pierce_left = pierce;
        b.bounces_left = rico_s;
        b.color = b_color;
        b.radius = is_rail ? 4.8f : 3.8f;
        b.is_rail = is_rail;
        b.is_storm = bullet_storm;
        b.owner_id = p.id;
        b.uid = next_bullet_uid_++;
        bullets.push_back(b);
    }

    if (is_rail) sfx("railgun", 0.50f, true);
    else if (p.ship_id == "titan") sfx("shoot_heavy", 0.55f, true);
    else sfx("shoot", 0.40f, true);
}

void CombatWorld::spawn_missile(
    int idx, int total, int stacks, std::optional<Vec2> origin, std::optional<bool> can_split, PlayerState* player
) {
    if (static_cast<int>(missiles.size()) >= kMaxMissiles) return;
    PlayerState& p = player ? *player : players[0];
    constexpr float spread = 0.65f;
    const float ang = p.angle + (static_cast<float>(idx) - static_cast<float>(total - 1) * 0.5f) * spread + rand_float(-0.22f, 0.22f);
    const float speed = 425.0f + 30.0f * static_cast<float>(stacks);
    const bool is_swarm = synergy_flags_[SynSeekerSwarm];
    const auto* syn = find_synergy("seeker_swarm");
    const auto* upg = find_upgrade("homing");

    Missile m;
    m.pos = origin.has_value() ? *origin : p.pos;
    m.vel = Vec2::from_angle(ang, speed);
    m.damage = 1.35f * (1.0f + 0.20f * static_cast<float>(std::max(1, stacks)));
    m.color = is_swarm ? (syn ? syn->color : theme.accent) : (upg ? upg->color : theme.primary);
    m.speed = speed;
    m.can_split = can_split.has_value() ? *can_split : is_swarm;
    m.owner_id = p.id;
    missiles.push_back(m);
    sfx("missile", 0.46f, true);
}

void CombatWorld::update_orbitals(float dt) {
    const int base_count = upgrade_stacks_[UpgOrbitals];
    if (base_count <= 0) {
        for (auto& p : players) p.orbital_positions.clear();
        return;
    }

    const bool aegis = synergy_flags_[SynAegisBarrier];
    const int count = base_count + (aegis ? 2 : 0);
    const float blade_r = aegis ? 15.0f : 12.0f;
    const float blade_dmg = (aegis ? 2.4f : 2.0f) * (1.0f + 0.25f * static_cast<float>(base_count));
    const auto* syn = find_synergy("aegis_barrier");
    const auto* upg = find_upgrade("orbitals");
    const Color3 orb_color = aegis ? (syn ? syn->color : theme.accent) : (upg ? upg->color : theme.primary);

    for (auto& p : players) {
        if (!p.alive) {
            p.orbital_positions.clear();
            continue;
        }
        p.orbital_angle = std::fmod(p.orbital_angle + (aegis ? 4.3f : 3.6f) * dt, kTwoPi);
        const float orbit_r = (aegis ? 88.0f : 68.0f) + p.radius;
        p.orbital_positions.resize(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i) {
            const float a = p.orbital_angle + kTwoPi * static_cast<float>(i) / static_cast<float>(count);
            p.orbital_positions[static_cast<std::size_t>(i)] = {p.pos.x + std::cos(a) * orbit_r, p.pos.y + std::sin(a) * orbit_r};
        }

        const float outer_r2 = (orbit_r + 12.0f) * (orbit_r + 12.0f);
        const float inner_r2 = std::max(0.0f, orbit_r - 18.0f) * std::max(0.0f, orbit_r - 18.0f);
        for (std::size_t i = 0; i < enemy_bullets.size();) {
            const auto& eb = enemy_bullets[i];
            bool blocked = false;
            if (aegis) {
                const float d2 = dist_sq(eb.pos, p.pos);
                if (d2 >= inner_r2 && d2 <= outer_r2) blocked = true;
            }
            if (!blocked) {
                const float rr = blade_r + eb.radius + 3.0f;
                const float rr2 = rr * rr;
                for (const auto& op : p.orbital_positions) {
                    if (dist_sq(eb.pos, op) <= rr2) {
                        blocked = true;
                        break;
                    }
                }
            }
            if (blocked) {
                if (vfx_ && frame_spark_count_ < 10) {
                    ++frame_spark_count_;
                    vfx_->spark(eb.pos, -eb.vel * 0.2f, orb_color, 2);
                }
                enemy_bullets[i] = enemy_bullets.back();
                enemy_bullets.pop_back();
            } else {
                ++i;
            }
        }

        for (auto& e : enemies) {
            if (e.dead || e.spawn_t > 0.0f || e.orbital_cd > 0.0f) continue;
            const float rr = blade_r + e.radius;
            const float rr2 = rr * rr;
            for (const auto& op : p.orbital_positions) {
                if (dist_sq(e.pos, op) <= rr2) {
                    e.orbital_cd = 0.18f;
                    damage_enemy(e, blade_dmg, "orbital", std::nullopt, true, p.id);
                    break;
                }
            }
        }

        if (boss.has_value() && !boss->dead && boss->invuln_entry <= 0.0f) {
            const float rr = blade_r + boss->radius;
            const float rr2 = rr * rr;
            for (const auto& op : p.orbital_positions) {
                if (dist_sq(boss->pos, op) <= rr2) {
                    damage_boss(blade_dmg * dt * 8.0f, p.id);
                    break;
                }
            }
        }

        p.lance_cool -= dt;
        if (p.lance_cool <= 0.0f) {
            p.lance_cool = std::max(0.45f, 0.95f - 0.12f * static_cast<float>(base_count));
            Enemy* target = nearest_enemy_within(p.pos, 310.0f);
            if (target) {
                if (vfx_) vfx_->lightning(p.pos, target->pos, orb_color, 0.12f);
                damage_enemy(*target, 1.6f * (1.0f + 0.25f * static_cast<float>(base_count)), "orbital", std::nullopt, true, p.id);
            } else if (boss.has_value() && !boss->dead && boss->invuln_entry <= 0.0f) {
                if (dist_sq(boss->pos, p.pos) <= 330.0f * 330.0f) {
                    if (vfx_) vfx_->lightning(p.pos, boss->pos, orb_color, 0.12f);
                    damage_boss(1.6f * (1.0f + 0.25f * static_cast<float>(base_count)), p.id);
                }
            }
        }
    }
}

void CombatWorld::update_vortices(float dt) {
    for (std::size_t i = 0; i < vortices.size();) {
        auto& v = vortices[i];
        v.life -= dt;
        v.pulse_t += dt;
        if (v.life <= 0.0f) {
            vortices[i] = vortices.back();
            vortices.pop_back();
            continue;
        }
        const float r2 = v.radius * v.radius;
        for (auto& e : enemies) {
            if (e.dead || e.spawn_t > 0.0f) continue;
            const Vec2 dv = v.pos - e.pos;
            if (dv.length_sq() <= r2) {
                e.vel += safe_norm(dv) * (440.0f * dt);
                e.vortex_cd -= dt;
                if (e.vortex_cd <= 0.0f) {
                    e.vortex_cd = 0.22f;
                    damage_enemy(e, v.damage_per_sec * 0.22f, "vortex", std::nullopt, true, v.owner_id);
                }
            }
        }
        if (boss.has_value() && !boss->dead && boss->invuln_entry <= 0.0f) {
            const float rr = v.radius + boss->radius;
            if (dist_sq(boss->pos, v.pos) <= rr * rr) {
                damage_boss(v.damage_per_sec * dt, v.owner_id);
            }
        }
        ++i;
    }
}

void CombatWorld::build_enemy_grid() {
    enemy_grid_.clear();
    for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(enemies.size()); ++i) {
        const auto& e = enemies[i];
        if (e.dead || e.spawn_t > 0.0f) continue;
        enemy_grid_.insert(i, e.pos.x, e.pos.y, e.radius, e.uid);
    }
}

void CombatWorld::update_bullets(float dt) {
    const bool seeker_swarm = synergy_flags_[SynSeekerSwarm];
    const bool has_lightning = upgrade_stacks_[UpgLightning] > 0;

    for (std::size_t i = 0; i < bullets.size();) {
        auto& b = bullets[i];
        b.life -= dt;
        if (b.life <= 0.0f) {
            bullets[i] = bullets.back();
            bullets.pop_back();
            continue;
        }
        b.pos += b.vel * dt;

        bool bounced = false;
        bool offscreen = false;
        if (b.pos.x < 4.0f) {
            if (b.bounces_left > 0) { b.pos.x = 4.0f; b.vel.x = std::abs(b.vel.x); bounced = true; }
            else offscreen = true;
        } else if (b.pos.x > static_cast<float>(kScreenW) - 4.0f) {
            if (b.bounces_left > 0) { b.pos.x = static_cast<float>(kScreenW) - 4.0f; b.vel.x = -std::abs(b.vel.x); bounced = true; }
            else offscreen = true;
        }
        if (!offscreen) {
            if (b.pos.y < 4.0f) {
                if (b.bounces_left > 0) { b.pos.y = 4.0f; b.vel.y = std::abs(b.vel.y); bounced = true; }
                else offscreen = true;
            } else if (b.pos.y > static_cast<float>(kScreenH) - 4.0f) {
                if (b.bounces_left > 0) { b.pos.y = static_cast<float>(kScreenH) - 4.0f; b.vel.y = -std::abs(b.vel.y); bounced = true; }
                else offscreen = true;
            }
        }
        if (offscreen) {
            bullets[i] = bullets.back();
            bullets.pop_back();
            continue;
        }

        if (bounced) {
            --b.bounces_left;
            b.life -= 0.25f;
            if (b.life <= 0.0f) {
                bullets[i] = bullets.back();
                bullets.pop_back();
                continue;
            }
            if (!b.bounced_once) {
                b.bounced_once = true;
                b.damage *= 1.15f;
            } else {
                b.damage *= 0.88f;
            }
            b.clear_hits();
            if (Enemy* tgt = nearest_enemy_within(b.pos, 200.0f)) {
                const float spd = b.vel.length();
                if (spd > 1e-3f) {
                    const float cur_ang = angle_of(b.vel);
                    const float des_ang = angle_of(tgt->pos - b.pos);
                    constexpr float kMaxNudge = 8.0f * (kPi / 180.0f);
                    const float delta = clamp(wrap_angle(des_ang - cur_ang), -kMaxNudge, kMaxNudge);
                    b.vel = Vec2::from_angle(cur_ang + delta, spd);
                }
            }
            sfx("ricochet", 0.40f, true);
            if (vfx_ && frame_spark_count_ < 10) {
                ++frame_spark_count_;
                vfx_->spark(b.pos, -b.vel * 0.25f, b.color, 2);
            }
            if (seeker_swarm && static_cast<int>(missiles.size()) < kMaxMissiles) {
                PlayerState* owner = (b.owner_id >= 0 && b.owner_id < static_cast<int>(players.size()))
                    ? &players[static_cast<std::size_t>(b.owner_id)] : &players[0];
                if (owner->seeker_bounce_cd <= 0.0f) {
                    owner->seeker_bounce_cd = 0.22f;
                    spawn_missile(0, 1, std::max(1, upgrade_stacks_[UpgHoming]), b.pos, false, owner);
                }
            }
        }

        bool consumed = false;
        const float brad = b.radius;

        for (auto& m : mines) {
            if (m.dead) continue;
            const float rr = m.radius + brad;
            if (dist_sq(m.pos, b.pos) <= rr * rr) {
                m.hp -= b.damage;
                if (m.hp <= 0.0f) {
                    m.dead = true;
                    if (vfx_) vfx_->burst(m.pos, m.color, 8, {50.0f, 160.0f}, {2.0f, 4.0f});
                }
                if (b.pierce_left > 0) --b.pierce_left;
                else consumed = true;
                break;
            }
        }
        if (consumed) {
            bullets[i] = bullets.back();
            bullets.pop_back();
            continue;
        }

        if (mode_id == "versus") {
            for (auto& op : players) {
                if (op.id == b.owner_id || !op.alive || op.invuln_t > 0.0f || op.dash_t > 0.0f) continue;
                const float rr = op.radius + brad + 2.0f;
                if (dist_sq(op.pos, b.pos) <= rr * rr) {
                    damage_player(op, b.owner_id);
                    consumed = true;
                    break;
                }
            }
            if (consumed) {
                bullets[i] = bullets.back();
                bullets.pop_back();
                continue;
            }
        }

        if (boss.has_value() && !boss->dead && boss->invuln_entry <= 0.0f) {
            constexpr std::uint32_t kBossHitId = 0xFFFFFFFFu;
            const float rr = boss->radius + brad;
            if (dist_sq(boss->pos, b.pos) <= rr * rr && !b.has_hit(kBossHitId)) {
                b.mark_hit(kBossHitId);
                damage_boss(b.damage, b.owner_id);
                if (vfx_ && frame_spark_count_ < 10) {
                    ++frame_spark_count_;
                    vfx_->spark(b.pos, -b.vel * 0.15f, theme.white, 2);
                }
                if (has_lightning && frame_lightning_count_ < 5) {
                    trigger_chain_lightning(b.pos, b.damage * 0.6f, nullptr, b.owner_id);
                }
                if (b.pierce_left > 0) {
                    --b.pierce_left;
                } else {
                    bullets[i] = bullets.back();
                    bullets.pop_back();
                    continue;
                }
            }
        }

        const auto& cell = enemy_grid_.query_point(b.pos.x, b.pos.y);
        for (const auto& item : cell) {
            Enemy& e = enemies[item.index];
            if (e.dead || b.has_hit(item.uid)) continue;
            const float rr = item.radius + brad + 1.5f;
            const float dx = item.x - b.pos.x;
            const float dy = item.y - b.pos.y;
            if (dx * dx + dy * dy <= rr * rr) {
                b.mark_hit(item.uid);
                damage_enemy(e, b.damage, "bullet", b.vel, true, b.owner_id);
                if (has_lightning && frame_lightning_count_ < 3) {
                    trigger_chain_lightning(e.pos, b.damage * 0.65f, &e, b.owner_id);
                }
                if (b.pierce_left > 0) {
                    --b.pierce_left;
                } else {
                    consumed = true;
                    break;
                }
            }
        }

        if (consumed) {
            bullets[i] = bullets.back();
            bullets.pop_back();
        } else {
            ++i;
        }
    }
}

void CombatWorld::trigger_chain_lightning(Vec2 origin, float base_dmg, const Enemy* exclude, int owner_id) {
    if (frame_lightning_count_ >= 3) return;
    const int stacks = upgrade_stacks_[UpgLightning];
    if (stacks <= 0) return;
    const bool arc_rail = synergy_flags_[SynArcRailgun];
    const float chance = arc_rail ? 1.0f : std::min(1.0f, 0.50f + 0.16f * static_cast<float>(stacks));
    if (rand_float(0.0f, 1.0f) > chance) return;

    ++frame_lightning_count_;
    const float jump_range = (arc_rail ? 245.0f : 185.0f) + 25.0f * static_cast<float>(stacks);
    const float jr2 = jump_range * jump_range;
    const int max_jumps = (arc_rail ? 2 : 1) + stacks;
    const float dmg = base_dmg * (arc_rail ? 1.25f : 1.0f) * (1.0f + 0.2f * static_cast<float>(stacks));
    const auto* syn = find_synergy("arc_railgun");
    const auto* upg = find_upgrade("lightning");
    const Color3 l_color = arc_rail ? (syn ? syn->color : theme.accent) : (upg ? upg->color : theme.primary);

    std::array<std::pair<float, std::size_t>, 12> best{};
    std::size_t best_count = 0;
    for (std::size_t i = 0; i < enemies.size(); ++i) {
        const auto& e = enemies[i];
        if (e.dead || &e == exclude || e.spawn_t > 0.0f) continue;
        const float d2 = dist_sq(e.pos, origin);
        if (d2 <= jr2) {
            if (best_count < best.size()) {
                best[best_count++] = {d2, i};
            }
        }
    }
    std::sort(best.begin(), best.begin() + static_cast<std::ptrdiff_t>(best_count),
              [](const auto& a, const auto& b) { return a.first < b.first; });

    Vec2 prev_pos = origin;
    bool jumped = false;
    const std::size_t n_jumps = std::min<std::size_t>(best_count, static_cast<std::size_t>(max_jumps));
    for (std::size_t k = 0; k < n_jumps; ++k) {
        Enemy& target = enemies[best[k].second];
        if (vfx_) vfx_->lightning(prev_pos, target.pos, l_color, 0.14f);
        prev_pos = target.pos;
        damage_enemy(target, dmg, "lightning", std::nullopt, true, owner_id);
        jumped = true;
    }

    if (!jumped && boss.has_value() && !boss->dead && exclude != nullptr) {
        const float rr = jump_range + boss->radius;
        if (dist_sq(boss->pos, origin) <= rr * rr) {
            if (vfx_) vfx_->lightning(origin, boss->pos, l_color, 0.14f);
            damage_boss(dmg, owner_id);
            jumped = true;
        }
    }
    if (jumped) sfx("lightning", 0.40f, true);
}

void CombatWorld::acquire_missile_target(Missile& m) {
    m.target_uid = 0;
    m.target_is_boss = false;
    m.target_player_id = -1;
    float best_d2 = 1e30f;

    if (mode_id == "versus") {
        for (const auto& op : players) {
            if (op.id != m.owner_id && op.alive) {
                const float d2 = dist_sq(op.pos, m.pos);
                if (d2 < best_d2) {
                    best_d2 = d2;
                    m.target_player_id = op.id;
                }
            }
        }
        return;
    }

    for (std::size_t i = 0; i < enemies.size(); ++i) {
        const auto& e = enemies[i];
        if (e.dead || e.spawn_t > 0.0f) continue;
        const float d2 = dist_sq(e.pos, m.pos);
        if (d2 < best_d2) {
            best_d2 = d2;
            m.target_uid = e.uid;
            m.target_idx_hint = i;
        }
    }
    if (boss.has_value() && !boss->dead && boss->invuln_entry <= 0.0f) {
        if (dist_sq(boss->pos, m.pos) < best_d2) {
            m.target_uid = 0;
            m.target_is_boss = true;
        }
    }
}

void CombatWorld::update_missiles(float dt) {
    for (std::size_t i = 0; i < missiles.size();) {
        auto& m = missiles[i];
        m.life -= dt;
        if (m.life <= 0.0f) {
            missiles[i] = missiles.back();
            missiles.pop_back();
            continue;
        }

        m.retarget_t -= dt;
        std::optional<Vec2> tgt_pos;
        if (m.target_player_id >= 0 && m.target_player_id < static_cast<int>(players.size())) {
            const auto& op = players[static_cast<std::size_t>(m.target_player_id)];
            if (op.alive) tgt_pos = op.pos;
        } else if (m.target_is_boss) {
            if (boss.has_value() && !boss->dead) tgt_pos = boss->pos;
        } else if (m.target_uid != 0) {
            if (m.target_idx_hint < enemies.size() && enemies[m.target_idx_hint].uid == m.target_uid && !enemies[m.target_idx_hint].dead) {
                tgt_pos = enemies[m.target_idx_hint].pos;
            } else {
                for (std::size_t j = 0; j < enemies.size(); ++j) {
                    if (enemies[j].uid == m.target_uid && !enemies[j].dead) {
                        m.target_idx_hint = j;
                        tgt_pos = enemies[j].pos;
                        break;
                    }
                }
            }
        }

        if (!tgt_pos.has_value() || m.retarget_t <= 0.0f) {
            acquire_missile_target(m);
            m.retarget_t = 0.10f;
            if (m.target_player_id >= 0 && m.target_player_id < static_cast<int>(players.size())) {
                tgt_pos = players[static_cast<std::size_t>(m.target_player_id)].pos;
            } else if (m.target_is_boss && boss.has_value() && !boss->dead) {
                tgt_pos = boss->pos;
            } else if (m.target_uid != 0 && m.target_idx_hint < enemies.size()) {
                tgt_pos = enemies[m.target_idx_hint].pos;
            }
        }

        if (tgt_pos.has_value()) {
            const Vec2 desired = safe_norm(*tgt_pos - m.pos) * m.speed;
            m.vel = safe_norm(lerp(m.vel, desired, std::min(1.0f, 6.8f * dt))) * m.speed;
        }

        m.pos += m.vel * dt;
        if (m.pos.x < -60.0f || m.pos.x > static_cast<float>(kScreenW) + 60.0f ||
            m.pos.y < -60.0f || m.pos.y > static_cast<float>(kScreenH) + 60.0f) {
            missiles[i] = missiles.back();
            missiles.pop_back();
            continue;
        }

        m.trail_t -= dt;
        if (m.trail_t <= 0.0f) {
            m.trail_t = 0.055f;
            if (vfx_ && frame_spark_count_ < 12) {
                ++frame_spark_count_;
                vfx_->spark(m.pos, -m.vel * 0.15f, m.color, 1);
            }
        }

        bool hit = false;
        if (mode_id == "versus") {
            for (auto& op : players) {
                if (op.id != m.owner_id && op.alive && op.invuln_t <= 0.0f && op.dash_t <= 0.0f) {
                    const float rr = op.radius + 7.0f;
                    if (dist_sq(op.pos, m.pos) <= rr * rr) {
                        damage_player(op, m.owner_id);
                        if (vfx_) vfx_->burst(m.pos, m.color, 7, {60.0f, 180.0f}, {2.0f, 4.0f});
                        hit = true;
                        break;
                    }
                }
            }
        }

        if (!hit && boss.has_value() && !boss->dead && boss->invuln_entry <= 0.0f) {
            const float rr = boss->radius + 7.0f;
            if (dist_sq(boss->pos, m.pos) <= rr * rr) {
                damage_boss(m.damage, m.owner_id);
                if (vfx_) vfx_->burst(m.pos, m.color, 8, {60.0f, 180.0f}, {2.0f, 4.0f});
                hit = true;
            }
        }

        if (!hit) {
            const auto& cell = enemy_grid_.query_point(m.pos.x, m.pos.y);
            for (const auto& item : cell) {
                Enemy& e = enemies[item.index];
                if (e.dead) continue;
                const float rr = item.radius + 7.0f;
                const float dx = item.x - m.pos.x;
                const float dy = item.y - m.pos.y;
                if (dx * dx + dy * dy <= rr * rr) {
                    damage_enemy(e, m.damage, "missile", m.vel, true, m.owner_id);
                    if (vfx_) vfx_->burst(m.pos, m.color, 7, {60.0f, 175.0f}, {2.0f, 4.0f});
                    hit = true;
                    break;
                }
            }
        }

        if (hit) {
            missiles[i] = missiles.back();
            missiles.pop_back();
        } else {
            ++i;
        }
    }
}

void CombatWorld::update_enemies(float dt) {
    const int hyper_stacks = upgrade_stacks_[UpgHyperDash];

    for (std::size_t idx = 0; idx < enemies.size(); ++idx) {
        Enemy& e = enemies[idx];
        if (e.dead) continue;
        if (e.spawn_t > 0.0f) {
            e.spawn_t = std::max(0.0f, e.spawn_t - dt);
            continue;
        }
        if (e.hit_flash > 0.0f) e.hit_flash = std::max(0.0f, e.hit_flash - dt);
        if (e.graze_cd > 0.0f) e.graze_cd = std::max(0.0f, e.graze_cd - dt);
        if (e.orbital_cd > 0.0f) e.orbital_cd = std::max(0.0f, e.orbital_cd - dt);

        if (e.stun_t > 0.0f) {
            e.stun_t = std::max(0.0f, e.stun_t - dt);
            e.vel *= std::max(0.0f, 1.0f - 4.0f * dt);
            e.pos += e.vel * dt;
            continue;
        }

        const PlayerState& target_p = nearest_living_player(e.pos);
        const Vec2 to_p = target_p.pos - e.pos;
        const float d = to_p.length();
        const Vec2 dir_p = safe_norm(to_p);

        switch (e.kind) {
            case EnemyKind::Tank: {
                const Vec2 desired = dir_p * std::min(135.0f, 82.0f + static_cast<float>(wave) * 3.0f);
                e.vel = lerp(e.vel, desired, std::min(1.0f, 2.8f * dt));
                e.angle += dt * 1.4f;
                break;
            }
            case EnemyKind::Viper: {
                if (e.state == EnemyAiState::Chase) {
                    e.vel = lerp(e.vel, dir_p * 175.0f, std::min(1.0f, 4.5f * dt));
                    e.angle = std::atan2(dir_p.y, dir_p.x);
                    if (d < 260.0f && e.pos.x > 40.0f && e.pos.x < static_cast<float>(kScreenW) - 40.0f &&
                        e.pos.y > 40.0f && e.pos.y < static_cast<float>(kScreenH) - 40.0f) {
                        e.state = EnemyAiState::Telegraph;
                        e.state_t = 0.55f;
                        e.aim_dir = dir_p;
                    }
                } else if (e.state == EnemyAiState::Telegraph) {
                    e.vel *= std::max(0.0f, 1.0f - 9.0f * dt);
                    e.aim_dir = safe_norm(lerp(e.aim_dir, dir_p, std::min(1.0f, 4.0f * dt)));
                    e.angle = std::atan2(e.aim_dir.y, e.aim_dir.x);
                    e.state_t -= dt;
                    if (e.state_t <= 0.0f) {
                        e.state = EnemyAiState::Lunge;
                        e.state_t = 0.42f;
                        e.vel = e.aim_dir * 540.0f;
                    }
                } else {
                    e.state_t -= dt;
                    if (e.state_t <= 0.0f) e.state = EnemyAiState::Chase;
                }
                break;
            }
            case EnemyKind::Sniper: {
                e.angle = std::atan2(dir_p.y, dir_p.x);
                Vec2 desired;
                if (d < 270.0f) desired = -dir_p * 130.0f;
                else if (d > 430.0f) desired = dir_p * 135.0f;
                else desired = dir_p.perp() * 85.0f;
                e.vel = lerp(e.vel, desired, std::min(1.0f, 3.8f * dt));

                if (e.state == EnemyAiState::Chase) {
                    e.state_t -= dt;
                    if (e.state_t <= 0.0f && e.pos.x > 30.0f && e.pos.x < static_cast<float>(kScreenW) - 30.0f &&
                        e.pos.y > 30.0f && e.pos.y < static_cast<float>(kScreenH) - 30.0f) {
                        e.state = EnemyAiState::Telegraph;
                        e.state_t = 0.95f;
                        e.aim_dir = dir_p;
                        sfx("sniper_charge", 0.55f, true);
                    }
                } else if (e.state == EnemyAiState::Telegraph) {
                    e.vel *= std::max(0.0f, 1.0f - 4.0f * dt);
                    e.aim_dir = safe_norm(lerp(e.aim_dir, dir_p, std::min(1.0f, 3.0f * dt)));
                    e.state_t -= dt;
                    if (e.state_t <= 0.0f) {
                        spawn_enemy_bullet(e.pos + e.aim_dir * (e.radius + 4.0f), e.aim_dir * 515.0f, kBadBulletOuter, 5.2f);
                        e.state = EnemyAiState::Chase;
                        e.state_t = rand_float(1.8f, 2.5f);
                    }
                }
                break;
            }
            case EnemyKind::Weaver: {
                const Vec2 center_pull = safe_norm(Vec2{static_cast<float>(kScreenW) * 0.5f, static_cast<float>(kScreenH) * 0.5f} - e.pos);
                const Vec2 desired = dir_p.perp() * 110.0f + center_pull * 55.0f;
                e.vel = lerp(e.vel, desired, std::min(1.0f, 2.6f * dt));
                e.angle -= dt * 2.2f;
                e.state_t -= dt;
                if (e.state_t <= 0.0f) {
                    e.state_t = rand_float(2.6f, 3.6f);
                    if (static_cast<int>(mines.size()) < kMaxMines &&
                        e.pos.x > 50.0f && e.pos.x < static_cast<float>(kScreenW) - 50.0f &&
                        e.pos.y > 50.0f && e.pos.y < static_cast<float>(kScreenH) - 50.0f) {
                        Mine m;
                        m.pos = e.pos;
                        m.color = kBadBulletOuter;
                        mines.push_back(m);
                    }
                }
                break;
            }
            case EnemyKind::Splitter: {
                const Vec2 desired = dir_p * std::min(175.0f, 110.0f + static_cast<float>(wave) * 3.5f);
                e.vel = lerp(e.vel, desired, std::min(1.0f, 3.4f * dt));
                e.angle += dt * 2.0f;
                break;
            }
            case EnemyKind::Drone:
            default: {
                const float spd = (e.is_mini ? 210.0f : 135.0f) + std::min(80.0f, static_cast<float>(wave) * 4.5f);
                e.vel = lerp(e.vel, dir_p * spd, std::min(1.0f, 4.0f * dt));
                e.angle += dt * (e.is_mini ? 3.6f : 2.0f);
                break;
            }
        }

        e.pos += e.vel * dt;
        if (e.kind == EnemyKind::Sniper || e.kind == EnemyKind::Weaver) {
            e.pos.x = clamp(e.pos.x, 24.0f, static_cast<float>(kScreenW) - 24.0f);
            e.pos.y = clamp(e.pos.y, 24.0f, static_cast<float>(kScreenH) - 24.0f);
        }

        for (auto& p : players) {
            if (!p.alive || e.dead) continue;
            const float d2 = dist_sq(e.pos, p.pos);
            if (p.dash_t > 0.0f && hyper_stacks > 0 && e.dash_hit_id != p.dash_serial) {
                const float ram_r = e.radius + p.radius + 22.0f + 8.0f * static_cast<float>(hyper_stacks);
                if (d2 <= ram_r * ram_r) {
                    e.dash_hit_id = p.dash_serial;
                    e.vel += safe_norm(e.pos - p.pos) * 240.0f;
                    e.stun_t = std::max(e.stun_t, 0.5f);
                    damage_enemy(e, 5.5f * static_cast<float>(hyper_stacks), "hyper_dash", std::nullopt, true, p.id);
                    continue;
                }
            }
            const float hit_dist = e.radius + p.radius - 2.0f;
            if (d2 < hit_dist * hit_dist) {
                if (p.invuln_t <= 0.0f && p.dash_t <= 0.0f) {
                    damage_enemy(e, 999.0f, "ram_self", std::nullopt, false, p.id);
                    damage_player(p);
                }
            } else if (d2 < (hit_dist + 20.0f) * (hit_dist + 20.0f) && e.graze_cd <= 0.0f) {
                e.graze_cd = 0.75f;
                register_graze(e.pos, p);
            }
        }
    }
}

void CombatWorld::damage_enemy(
    Enemy& e, float amount, std::string_view source, std::optional<Vec2> hit_vel, bool give_score, int owner_id
) {
    if (e.dead) return;
    if (source != "ram_self") {
        total_damage_dealt += static_cast<double>(std::min(std::max(0.0f, e.hp), std::max(0.0f, amount)));
    }
    e.hp -= amount;
    e.hit_flash = 0.09f;
    if (hit_vel.has_value() && e.kind != EnemyKind::Tank) {
        e.vel += safe_norm(*hit_vel) * 38.0f;
    }
    if (e.hp > 0.0f) {
        sfx("hit", 0.34f, true);
        if (vfx_ && frame_spark_count_ < 10) {
            ++frame_spark_count_;
            vfx_->spark(e.pos, hit_vel.has_value() ? (*hit_vel * 0.1f) : Vec2{}, theme.white, 2);
        }
        return;
    }

    e.dead = true;
    const Vec2 death_pos = e.pos;
    const Color3 death_col = e.color;
    const EnemyKind kind = e.kind;
    const int score_val = e.score_value;
    const int xp_cnt = e.xp_count;

    if (vfx_) {
        vfx_->burst(death_pos, death_col, 11, {65.0f, 225.0f}, {2.0f, 4.0f}, true);
        vfx_->grid_impulse(death_pos, 14.0f, 95.0f);
    }

    if (give_score) {
        ++kills;
        if (owner_id >= 0 && owner_id < static_cast<int>(players.size())) {
            ++players[static_cast<std::size_t>(owner_id)].kills;
            players[static_cast<std::size_t>(owner_id)].score += score_val * combo;
        }
        if (kills == 1) unlock_ach("first_blood");
        bump_combo(1);
        score += score_val * combo;

        if (kind == EnemyKind::Tank || kind == EnemyKind::Splitter || kind == EnemyKind::Weaver || kind == EnemyKind::Sniper) {
            award_shards(1);
        } else {
            ++kill_shard_counter_;
            if (kill_shard_counter_ >= 4) {
                kill_shard_counter_ = 0;
                award_shards(1);
            }
        }

        if (synergy_flags_[SynSeekerSwarm] && source != "missile") {
            PlayerState* owner = (owner_id >= 0 && owner_id < static_cast<int>(players.size()))
                ? &players[static_cast<std::size_t>(owner_id)] : &players[0];
            spawn_missile(0, 2, std::max(1, upgrade_stacks_[UpgHoming]), death_pos, false, owner);
        }

        const float sal_bonus = 1.0f + 0.15f * static_cast<float>(meta_ranks_[3]);
        const float mag_bonus = 1.0f + 0.12f * static_cast<float>(upgrade_stacks_[UpgMagnet]);
        const int xp_val = std::max(10, static_cast<int>(std::lround(10.0f * sal_bonus * mag_bonus)));
        for (int k = 0; k < xp_cnt; ++k) {
            if (static_cast<int>(xp_shards.size()) < kMaxXpShards) {
                const float ang = rand_float(0.0f, kTwoPi);
                const float spd = rand_float(45.0f, 115.0f);
                XPShard s;
                s.pos = death_pos;
                s.vel = Vec2::from_angle(ang, spd);
                s.value = xp_val;
                s.color = kGoodXpEmerald;
                s.tier = 1;
                s.bob = rand_float(0.0f, kTwoPi);
                xp_shards.push_back(s);
            }
        }
        consolidate_xp_shards();

        const float drop_chance = (kind == EnemyKind::Tank || kind == EnemyKind::Splitter || kind == EnemyKind::Weaver) ? 0.22f : 0.11f;
        if (rand_float(0.0f, 1.0f) < drop_chance && static_cast<int>(powerups.size()) < kMaxPowerups) {
            const auto pk = static_cast<PowerupKind>(rand_int(0, static_cast<int>(PowerupKind::Count) - 1));
            PowerupOrb orb;
            orb.pos = death_pos;
            orb.kind = pk;
            orb.color = powerup_color(pk);
            orb.bob = rand_float(0.0f, kTwoPi);
            powerups.push_back(orb);
        }

        if (kind == EnemyKind::Tank) {
            sfx("explode_big", 0.60f, true);
            pending_shake = std::max(pending_shake, 4.5f);
            if (vfx_) vfx_->ring(death_pos, death_col, 52.0f, 0.28f, 2);
        } else {
            sfx("explode_small", 0.50f, true);
        }

        if (kind == EnemyKind::Splitter) {
            for (int k = 0; k < 3; ++k) {
                const float a = kTwoPi * static_cast<float>(k) / 3.0f + rand_float(-0.3f, 0.3f);
                spawn_enemy(EnemyKind::Drone, death_pos + Vec2::from_angle(a, 16.0f), true);
            }
        }
    }
}

void CombatWorld::consolidate_xp_shards() {
    if (xp_shards.size() <= 36) return;
    std::vector<XPShard> tier1;
    std::vector<XPShard> others;
    tier1.reserve(xp_shards.size());
    others.reserve(xp_shards.size());
    for (const auto& s : xp_shards) {
        if (s.tier == 1) tier1.push_back(s);
        else others.push_back(s);
    }
    constexpr std::size_t keep_count = 24;
    if (tier1.size() <= keep_count) return;
    const std::size_t merge_end = tier1.size() - keep_count;
    for (std::size_t i = 0; i < merge_end; i += 4) {
        const std::size_t end = std::min(merge_end, i + 4);
        const std::size_t cnt = end - i;
        if (cnt < 2) {
            others.push_back(tier1[i]);
            continue;
        }
        Vec2 sum_pos{};
        int sum_val = 0;
        for (std::size_t j = i; j < end; ++j) {
            sum_pos += tier1[j].pos;
            sum_val += tier1[j].value;
        }
        const int new_tier = (sum_val >= 55) ? 3 : 2;
        XPShard merged;
        merged.pos = sum_pos / static_cast<float>(cnt);
        merged.value = sum_val;
        merged.tier = new_tier;
        merged.color = (new_tier == 3) ? kGoodXpPrism : kGoodXpGold;
        merged.bob = rand_float(0.0f, kTwoPi);
        others.push_back(merged);
    }
    for (std::size_t i = merge_end; i < tier1.size(); ++i) {
        if (static_cast<int>(others.size()) >= kMaxXpShards) break;
        others.push_back(tier1[i]);
    }
    xp_shards = std::move(others);
}

void CombatWorld::update_boss(float dt) {
    if (!boss.has_value() || boss->dead) return;
    BossState& b = *boss;
    b.t += dt;
    if (b.hit_flash > 0.0f) b.hit_flash = std::max(0.0f, b.hit_flash - dt);
    if (b.invuln_entry > 0.0f) {
        b.invuln_entry = std::max(0.0f, b.invuln_entry - dt);
        b.pos = lerp(b.pos, {static_cast<float>(kScreenW) * 0.5f, 165.0f}, std::min(1.0f, 3.0f * dt));
        return;
    }

    const float hp_ratio = b.hp / std::max(1.0f, b.max_hp);
    const int new_phase = (hp_ratio > 0.62f) ? 1 : ((hp_ratio > 0.28f) ? 2 : 3);
    if (new_phase > b.phase) {
        b.phase = new_phase;
        if (vfx_) {
            vfx_->ring(b.pos, b.color, 180.0f, 0.45f, 4);
            vfx_->grid_impulse(b.pos, 45.0f, 240.0f);
            vfx_->floating_text({b.pos.x, b.pos.y - b.radius - 18.0f}, "PHASE " + std::to_string(b.phase) + "!", theme.accent, 22, 1.0f);
        }
        pending_shake = std::max(pending_shake, 7.5f);
        sfx("boss_warn", 0.85f, false);
    }

    b.angle += dt * (1.2f + 0.5f * static_cast<float>(b.phase));
    const PlayerState& target_p = nearest_living_player(b.pos);
    const Vec2 dir_p = safe_norm(target_p.pos - b.pos);

    if (b.kind == BossKind::HexaOverlord) {
        update_hexa_overlord(b, dt, dir_p, target_p);
    } else if (b.kind == BossKind::CyberHydra) {
        update_cyber_hydra(b, dt, dir_p, target_p);
    } else {
        update_void_singularity(b, dt, dir_p);
    }

    b.pos.x = clamp(b.pos.x, b.radius + 18.0f, static_cast<float>(kScreenW) - b.radius - 18.0f);
    b.pos.y = clamp(b.pos.y, b.radius + 18.0f, static_cast<float>(kScreenH) - b.radius - 18.0f);

    for (auto& p : players) {
        if (!p.alive) continue;
        const float d2 = dist_sq(b.pos, p.pos);
        if (p.dash_t > 0.0f && upgrade_stacks_[UpgHyperDash] > 0) {
            const float rr = b.radius + p.radius + 18.0f;
            if (d2 <= rr * rr) damage_boss(6.5f * static_cast<float>(upgrade_stacks_[UpgHyperDash]) * dt, p.id);
        } else if (p.invuln_t <= 0.0f && p.dash_t <= 0.0f) {
            const float rr = b.radius + p.radius - 3.0f;
            if (d2 <= rr * rr) damage_player(p);
        }
    }
}

void CombatWorld::update_hexa_overlord(BossState& b, float dt, Vec2 dir_p, const PlayerState& target_p) {
    (void)dir_p;
    if (b.dash_state == BossDashState::Idle) {
        const Vec2 hover{static_cast<float>(kScreenW) * 0.5f + std::cos(b.t * 0.8f) * 260.0f, 170.0f + std::sin(b.t * 1.2f) * 65.0f};
        b.pos = lerp(b.pos, hover, std::min(1.0f, 2.2f * dt));
        b.attack_t -= dt;
        if (b.attack_t <= 0.0f) {
            b.attack_t = std::max(0.35f, 0.75f - 0.14f * static_cast<float>(b.phase));
            const int arms = 5 + b.phase;
            for (int k = 0; k < arms; ++k) {
                const float ang = b.angle + kTwoPi * static_cast<float>(k) / static_cast<float>(arms);
                const Vec2 dv = Vec2::from_angle(ang);
                spawn_enemy_bullet(b.pos + dv * (b.radius + 6.0f), dv * (225.0f + 28.0f * static_cast<float>(b.phase)), kBadBulletOuter, 5.5f);
            }
        }
        if (b.phase >= 2) {
            b.secondary_t -= dt;
            if (b.secondary_t <= 0.0f) {
                b.secondary_t = 4.2f - 0.6f * static_cast<float>(b.phase);
                b.dash_state = BossDashState::Telegraph;
                b.dash_timer = 0.70f;
                b.dash_target = target_p.pos;
                sfx("sniper_charge", 0.7f, false);
            }
        }
    } else if (b.dash_state == BossDashState::Telegraph) {
        b.dash_timer -= dt;
        if (b.dash_timer <= 0.0f) {
            b.dash_state = BossDashState::Dash;
            b.dash_timer = 0.55f;
            b.vel = safe_norm(b.dash_target - b.pos) * 580.0f;
        }
    } else {
        b.pos += b.vel * dt;
        b.dash_timer -= dt;
        if (b.dash_timer <= 0.0f) {
            b.dash_state = BossDashState::Idle;
            b.vel = {};
            const int n = 10 + 3 * b.phase;
            for (int k = 0; k < n; ++k) {
                const float ang = kTwoPi * static_cast<float>(k) / static_cast<float>(n);
                spawn_enemy_bullet(b.pos, Vec2::from_angle(ang, 245.0f), kBadBulletOuter, 5.2f);
            }
        }
    }
}

void CombatWorld::update_cyber_hydra(BossState& b, float dt, Vec2 dir_p, const PlayerState& target_p) {
    (void)dir_p;
    b.pod_angle = std::fmod(b.pod_angle + dt * (1.8f + 0.5f * static_cast<float>(b.phase)), kTwoPi);
    const Vec2 target{static_cast<float>(kScreenW) * 0.5f + std::sin(b.t * 0.9f) * 320.0f, 165.0f + std::cos(b.t * 1.4f) * 75.0f};
    b.pos = lerp(b.pos, target, std::min(1.0f, 2.4f * dt));

    b.attack_t -= dt;
    if (b.attack_t <= 0.0f) {
        b.attack_t = std::max(0.48f, 0.98f - 0.16f * static_cast<float>(b.phase));
        const int spread_n = 1 + b.phase;
        for (float side : {0.0f, kPi}) {
            const Vec2 pod = b.pos + Vec2::from_angle(b.pod_angle + side, 78.0f);
            const float base_ang = std::atan2(target_p.pos.y - pod.y, target_p.pos.x - pod.x);
            for (int j = 0; j < spread_n; ++j) {
                const float ang = base_ang + (static_cast<float>(j) - static_cast<float>(spread_n - 1) * 0.5f) * 0.16f;
                spawn_enemy_bullet(pod, Vec2::from_angle(ang, 265.0f + 28.0f * static_cast<float>(b.phase)), kBadBulletOuter, 5.2f);
            }
        }
    }

    if (b.phase >= 2) {
        b.secondary_t -= dt;
        if (b.secondary_t <= 0.0f) {
            b.secondary_t = 5.2f - 0.8f * static_cast<float>(b.phase);
            if (enemies.size() < 8) {
                spawn_enemy(EnemyKind::Drone, Vec2{b.pos.x - 60.0f, b.pos.y + 20.0f}, false);
                spawn_enemy(EnemyKind::Drone, Vec2{b.pos.x + 60.0f, b.pos.y + 20.0f}, false);
            }
        }
    }
}

void CombatWorld::update_void_singularity(BossState& b, float dt, Vec2 dir_p) {
    (void)dir_p;
    const Vec2 center{static_cast<float>(kScreenW) * 0.5f + std::cos(b.t * 0.5f) * 140.0f,
                      static_cast<float>(kScreenH) * 0.42f + std::sin(b.t * 0.7f) * 80.0f};
    b.pos = lerp(b.pos, center, std::min(1.0f, 1.8f * dt));
    b.laser_angle = std::fmod(b.laser_angle + dt * (0.65f + 0.25f * static_cast<float>(b.phase)), kTwoPi);

    b.attack_t -= dt;
    if (b.attack_t <= 0.0f) {
        b.attack_t = std::max(0.58f, 1.08f - 0.15f * static_cast<float>(b.phase));
        const int n = 12 + 4 * b.phase;
        const int gap_k = static_cast<int>(b.t * 2.0f) % n;
        for (int k = 0; k < n; ++k) {
            if (k == gap_k || k == (gap_k + 1) % n) continue;
            const float ang = b.angle + kTwoPi * static_cast<float>(k) / static_cast<float>(n);
            const Vec2 dv = Vec2::from_angle(ang);
            spawn_enemy_bullet(b.pos + dv * (b.radius + 4.0f), dv * (215.0f + 24.0f * static_cast<float>(b.phase)), kBadBulletOuter, 5.0f);
        }
    }

    b.secondary_t -= dt;
    if (b.laser_active) {
        if (b.secondary_t <= 0.0f) {
            b.laser_active = false;
            b.gravity_pull = 0.0f;
            b.secondary_t = 2.6f - 0.35f * static_cast<float>(b.phase);
        } else {
            check_boss_laser_hit(b);
        }
    } else if (b.laser_telegraph > 0.0f) {
        b.laser_telegraph -= dt;
        if (b.laser_telegraph <= 0.0f) {
            b.laser_active = true;
            b.secondary_t = 1.8f;
            if (b.phase >= 2) b.gravity_pull = 115.0f;
            sfx("railgun", 0.7f, false);
        }
    } else if (b.secondary_t <= 0.0f) {
        b.laser_telegraph = 0.95f;
        sfx("sniper_charge", 0.7f, false);
    }
}

void CombatWorld::check_boss_laser_hit(const BossState& b) {
    const int beams = (b.phase == 1) ? 2 : ((b.phase == 2) ? 3 : 4);
    for (auto& p : players) {
        if (!p.alive || p.invuln_t > 0.0f || p.dash_t > 0.0f) continue;
        for (int i = 0; i < beams; ++i) {
            const float ang = b.laser_angle + kTwoPi * static_cast<float>(i) / static_cast<float>(beams);
            const Vec2 d = Vec2::from_angle(ang);
            const Vec2 rel = p.pos - b.pos;
            const float proj = rel.dot(d);
            if (proj > 0.0f && proj < 900.0f) {
                const float perp = std::abs(rel.x * (-d.y) + rel.y * d.x);
                if (perp <= p.radius + 6.0f) {
                    damage_player(p);
                    break;
                }
            }
        }
    }
}

void CombatWorld::damage_boss(float amount, int owner_id) {
    if (!boss.has_value() || boss->dead || boss->invuln_entry > 0.0f) return;
    total_damage_dealt += static_cast<double>(std::min(std::max(0.0f, boss->hp), std::max(0.0f, amount)));
    boss->hp -= amount;
    boss->hit_flash = 0.07f;
    if (boss->hp > 0.0f) {
        sfx("hit", 0.34f, true);
        return;
    }

    const Vec2 pos = boss->pos;
    const Color3 col = boss->color;
    const int score_val = boss->score_value;
    boss.reset();
    ++bosses_defeated;
    ++kills;
    if (owner_id >= 0 && owner_id < static_cast<int>(players.size())) {
        ++players[static_cast<std::size_t>(owner_id)].kills;
        players[static_cast<std::size_t>(owner_id)].score += score_val * combo;
    }
    bump_combo(4);
    score += score_val * combo;
    award_shards(10);
    unlock_ach("boss_slayer");

    enemy_bullets.clear();
    sfx("boss_kill", 1.0f, false);
    pending_shake = std::max(pending_shake, 18.0f);
    pending_hitstop = std::max(pending_hitstop, 0.09f);
    if (vfx_) {
        vfx_->burst(pos, col, 40, {90.0f, 370.0f}, {3.0f, 6.0f}, true);
        vfx_->ring(pos, col, 250.0f, 0.65f, 5);
        vfx_->ring(pos, theme.white, 150.0f, 0.45f, 3);
        vfx_->grid_impulse(pos, 70.0f, 380.0f);
        if (screen_flash_) vfx_->trigger_flash(col, 110.0f);
    }

    for (int k = 0; k < 10; ++k) {
        if (static_cast<int>(xp_shards.size()) < kMaxXpShards) {
            const float a = rand_float(0.0f, kTwoPi);
            const float s = rand_float(80.0f, 220.0f);
            XPShard xs;
            xs.pos = pos;
            xs.vel = Vec2::from_angle(a, s);
            xs.value = 25;
            xs.color = kGoodXpGold;
            xs.tier = 2;
            xp_shards.push_back(xs);
        }
    }
    if (static_cast<int>(powerups.size()) < kMaxPowerups) {
        constexpr std::array<PowerupKind, 3> boss_drops{PowerupKind::Shield, PowerupKind::Bomb, PowerupKind::Overdrive};
        const PowerupKind pk = boss_drops[static_cast<std::size_t>(rand_int(0, 2))];
        PowerupOrb orb;
        orb.pos = pos;
        orb.kind = pk;
        orb.color = powerup_color(pk);
        powerups.push_back(orb);
    }

    if (mode_id == "boss_rush" && bosses_defeated >= 3) {
        victory = true;
        game_over = true;
        unlock_ach("boss_rush_win");
        set_banner("BOSS RUSH CLEARED!", 4.0f);
    }
}

void CombatWorld::spawn_enemy_bullet(Vec2 pos, Vec2 vel, Color3 color, float radius) {
    if (static_cast<int>(enemy_bullets.size()) >= kMaxEnemyBullets) return;
    enemy_bullets.push_back({pos, vel, color, radius, 5.5f, false});
}

void CombatWorld::update_enemy_bullets(float dt) {
    for (std::size_t i = 0; i < enemy_bullets.size();) {
        auto& eb = enemy_bullets[i];
        eb.life -= dt;
        if (eb.life <= 0.0f) {
            enemy_bullets[i] = enemy_bullets.back();
            enemy_bullets.pop_back();
            continue;
        }
        eb.pos += eb.vel * dt;
        if (eb.pos.x < -50.0f || eb.pos.x > static_cast<float>(kScreenW) + 50.0f ||
            eb.pos.y < -50.0f || eb.pos.y > static_cast<float>(kScreenH) + 50.0f) {
            enemy_bullets[i] = enemy_bullets.back();
            enemy_bullets.pop_back();
            continue;
        }

        bool hit_player = false;
        bool cleared_by_damage = false;
        for (auto& p : players) {
            if (!p.alive) continue;
            const float d2 = dist_sq(eb.pos, p.pos);
            const float hit_r = eb.radius + p.radius - 2.0f;
            if (d2 <= hit_r * hit_r) {
                if (p.invuln_t <= 0.0f && p.dash_t <= 0.0f) {
                    const std::size_t prev_sz = enemy_bullets.size();
                    damage_player(p);
                    if (enemy_bullets.size() != prev_sz) {
                        cleared_by_damage = true;
                    } else {
                        hit_player = true;
                    }
                    break;
                }
            } else if (!eb.grazed) {
                const float gr = eb.radius + p.radius + 18.0f;
                if (d2 <= gr * gr) {
                    eb.grazed = true;
                    register_graze(eb.pos, p);
                }
            }
        }

        if (cleared_by_damage) {
            continue;
        }
        if (hit_player) {
            if (i < enemy_bullets.size()) {
                enemy_bullets[i] = enemy_bullets.back();
                enemy_bullets.pop_back();
            }
        } else {
            ++i;
        }
    }
}

void CombatWorld::update_mines(float dt) {
    for (auto& m : mines) {
        if (m.dead) continue;
        m.life -= dt;
        m.pulse_t += dt;
        if (m.arm_t > 0.0f) m.arm_t = std::max(0.0f, m.arm_t - dt);
        if (m.life <= 0.0f) {
            m.dead = true;
            if (vfx_) vfx_->ring(m.pos, m.color, 52.0f, 0.3f, 2);
            continue;
        }
        if (m.arm_t <= 0.0f) {
            for (const auto& p : players) {
                if (!p.alive) continue;
                const float trig_r = m.radius + p.radius + 22.0f;
                if (dist_sq(m.pos, p.pos) <= trig_r * trig_r) {
                    m.dead = true;
                    sfx("explode_small", 0.7f, true);
                    if (vfx_) {
                        vfx_->burst(m.pos, kBadBulletOuter, 14, {80.0f, 230.0f}, {2.0f, 4.0f});
                        vfx_->ring(m.pos, kBadBulletOuter, 68.0f, 0.3f, 3);
                    }
                    for (auto& vp : players) {
                        if (vp.alive && vp.invuln_t <= 0.0f && vp.dash_t <= 0.0f &&
                            dist_sq(m.pos, vp.pos) <= 56.0f * 56.0f) {
                            damage_player(vp);
                        }
                    }
                    break;
                }
            }
        }
    }
}

void CombatWorld::damage_player(PlayerState& p, std::optional<int> attacker_id) {
    if (!p.alive || p.invuln_t > 0.0f || p.dash_t > 0.0f || dying || game_over) return;
    p.shield_regen_timer = 0.0f;
    p.shield_regen_progress = 0.0f;

    if (p.shield > 0) {
        --p.shield;
        p.invuln_t = 1.15f;
        damage_vignette = std::max(damage_vignette, 0.55f);
        sfx("shield_break", 0.9f, false);
        pending_shake = std::max(pending_shake, 8.5f);
        if (vfx_) {
            vfx_->ring(p.pos, theme.primary, 95.0f, 0.32f, 3);
            vfx_->burst(p.pos, theme.primary, 14, {80.0f, 230.0f}, {2.0f, 4.0f});
            if (screen_flash_) vfx_->trigger_flash(theme.primary, 65.0f);
        }
        if (upgrade_stacks_[UpgShield] > 0) trigger_shield_pulse(p);
        return;
    }

    --p.lives;
    p.invuln_t = 2.0f;
    damage_vignette = std::max(damage_vignette, 0.95f);
    pending_shake = std::max(pending_shake, 14.0f);
    pending_hitstop = std::max(pending_hitstop, 0.06f);

    for (std::size_t i = 0; i < enemy_bullets.size();) {
        if (dist_sq(enemy_bullets[i].pos, p.pos) <= 150.0f * 150.0f) {
            enemy_bullets[i] = enemy_bullets.back();
            enemy_bullets.pop_back();
        } else {
            ++i;
        }
    }

    if (p.lives > 0) {
        sfx("explode_big", 0.95f, false);
        if (vfx_) {
            vfx_->burst(p.pos, theme.danger, 24, {90.0f, 300.0f}, {3.0f, 5.0f}, true);
            vfx_->ring(p.pos, theme.danger, 140.0f, 0.4f, 4);
            vfx_->grid_impulse(p.pos, 40.0f, 210.0f);
            if (screen_flash_) vfx_->trigger_flash(theme.danger, 100.0f);
        }
        return;
    }

    p.lives = 0;
    p.alive = false;

    if (mode_id == "versus") {
        p.respawn_t = 1.6f;
        sfx("pvp_ko", 1.0f, false);
        if (vfx_) {
            std::vector<Vec2> pts;
            rotate_pts(p.pos, p.shape, p.angle, pts);
            vfx_->trigger_death_explosion(p.pos, p.color, pts);
        }
        if (attacker_id.has_value() && *attacker_id >= 0 && *attacker_id < static_cast<int>(players.size()) && *attacker_id != p.id) {
            PlayerState& att = players[static_cast<std::size_t>(*attacker_id)];
            ++att.ko_score;
            att.score += 500;
            if (vfx_) vfx_->floating_text({p.pos.x, p.pos.y - 24.0f}, "KO! +1", att.color, 24, 1.1f);
            if (att.ko_score >= versus_target_ko) {
                winner_id = att.id;
                victory = (att.id == 0);
                game_over = true;
                set_banner("PLAYER " + std::to_string(att.id + 1) + " WINS!", 4.0f);
            }
        }
        return;
    }

    for (const auto& pl : players) {
        if (pl.alive) {
            p.respawn_t = 5.0f;
            sfx("explode_big", 0.95f, false);
            if (vfx_) {
                vfx_->burst(p.pos, p.color, 26, {90.0f, 300.0f}, {3.0f, 5.0f}, true);
                vfx_->ring(p.pos, p.color, 150.0f, 0.45f, 4);
                vfx_->floating_text({p.pos.x, p.pos.y - 24.0f}, "DOWN! REVIVE IN 5s", theme.danger, 18, 1.3f);
            }
            return;
        }
    }

    dying = true;
    dying_t = 1.35f;
    time_scale = 0.22f;
    pending_shake = std::max(pending_shake, 20.0f);
    sfx("player_death", 1.0f, false);
    if (vfx_) {
        std::vector<Vec2> pts;
        rotate_pts(p.pos, p.shape, p.angle, pts);
        vfx_->trigger_death_explosion(p.pos, p.color, pts);
    }
}

void CombatWorld::respawn_player(PlayerState& p) {
    if (mode_id == "versus") {
        const PlayerState* other = (players.size() > 1) ? &players[static_cast<std::size_t>(1 - p.id)] : nullptr;
        const float spawn_x = (other && other->pos.x > static_cast<float>(kScreenW) * 0.5f)
            ? 200.0f : static_cast<float>(kScreenW) - 200.0f;
        p.pos = {spawn_x, static_cast<float>(kScreenH) * 0.5f};
    } else {
        const PlayerState* partner = nullptr;
        for (const auto& pl : players) {
            if (pl.alive) { partner = &pl; break; }
        }
        if (partner) {
            p.pos = {clamp(partner->pos.x + 36.0f, 40.0f, static_cast<float>(kScreenW) - 40.0f), partner->pos.y};
        } else {
            p.pos = {static_cast<float>(kScreenW) * 0.5f, static_cast<float>(kScreenH) * 0.5f};
        }
    }
    p.vel = {};
    p.lives = (mode_id == "versus") ? p.max_lives : std::max(1, p.max_lives / 2);
    p.shield = p.shield_max;
    p.invuln_t = 2.0f;
    p.alive = true;
    p.respawn_t = 0.0f;
    if (vfx_) {
        vfx_->ring(p.pos, p.color, 100.0f, 0.35f, 3);
        vfx_->floating_text({p.pos.x, p.pos.y - 26.0f},
                            (mode_id == "versus") ? "BACK ONLINE!" : "PARTNER REVIVED!",
                            p.color, 18, 1.1f);
    }
}

void CombatWorld::update_versus(float dt) {
    versus_timer = std::max(0.0f, versus_timer - dt);
    versus_drop_t_ -= dt;
    if (versus_drop_t_ <= 0.0f) {
        versus_drop_t_ = 6.5f;
        if (powerups.size() < 4) {
            const auto pk = static_cast<PowerupKind>(rand_int(0, static_cast<int>(PowerupKind::Count) - 1));
            PowerupOrb orb;
            orb.pos = {static_cast<float>(kScreenW) * 0.5f + rand_float(-160.0f, 160.0f),
                       static_cast<float>(kScreenH) * 0.5f + rand_float(-160.0f, 160.0f)};
            orb.kind = pk;
            orb.color = powerup_color(pk);
            powerups.push_back(orb);
        }
    }
    if (versus_timer <= 0.0f && !game_over) {
        const auto& p0 = players[0];
        if (players.size() < 2) {
            winner_id = 0; victory = true;
            set_banner("TIME UP // PLAYER 1 WINS!", 4.0f);
        } else {
            const auto& p1 = players[1];
            const bool p0_wins = (p0.ko_score > p1.ko_score) ||
                                 (p0.ko_score == p1.ko_score && (p0.lives + p0.shield) >= (p1.lives + p1.shield));
            winner_id = p0_wins ? 0 : 1;
            victory = p0_wins;
            set_banner(p0_wins ? "TIME UP // PLAYER 1 WINS!" : "TIME UP // PLAYER 2 WINS!", 4.0f);
        }
        game_over = true;
    }
}

void CombatWorld::bump_combo(int amount) {
    combo_streak += amount;
    combo_timer = combo_max_time;
    combo = std::min(16, 1 + combo_streak / 2);
    if (combo > max_combo) max_combo = combo;
    if (combo >= 12) unlock_ach("combo_12");
}

void CombatWorld::register_graze(Vec2 pos, PlayerState& p) {
    ++graze_count;
    if (graze_count >= 25) unlock_ach("graze_25");
    bump_combo(1);
    const int pts = 25 * combo;
    score += pts;
    p.score += pts;
    add_xp(3);
    sfx("graze", 0.50f, true);
    if (vfx_) {
        if (frame_spark_count_ < 10) {
            ++frame_spark_count_;
            vfx_->spark(pos, (p.pos - pos) * 0.6f, theme.accent, 2);
        }
        if (graze_text_cd_ <= 0.0f) {
            graze_text_cd_ = 0.55f;
            vfx_->floating_text({p.pos.x, p.pos.y - 22.0f}, "GRAZE +" + std::to_string(pts), theme.accent, 16, 0.65f);
        }
    }
}

void CombatWorld::update_pickups(float dt) {
    const float magnet_r = calc_magnet_radius();
    const float mag_r2 = magnet_r * magnet_r;
    const bool wave_pull = enemies.empty() && !boss.has_value() && wave_queue.empty() && mode_id != "gauntlet";

    for (std::size_t i = 0; i < xp_shards.size();) {
        auto& x = xp_shards[i];
        x.life -= dt;
        x.bob += dt * 4.8f;
        if (x.life <= 0.0f) {
            xp_shards[i] = xp_shards.back();
            xp_shards.pop_back();
            continue;
        }
        PlayerState& p = nearest_living_player(x.pos);
        const Vec2 dv = p.pos - x.pos;
        const float d2 = dv.length_sq();
        const float col_r = p.radius + 14.0f;
        if (!pending_upgrade && d2 <= col_r * col_r) {
            score += 5 * combo;
            p.score += 5 * combo;
            sfx("xp", 0.32f, true);
            add_xp(x.value);
            xp_shards[i] = xp_shards.back();
            xp_shards.pop_back();
            continue;
        }
        if (d2 <= mag_r2 || wave_pull) {
            x.magnetized = true;
            const float pull_speed = wave_pull ? 580.0f : 440.0f;
            x.vel = lerp(x.vel, safe_norm(dv) * pull_speed, std::min(1.0f, 9.5f * dt));
        } else {
            x.magnetized = false;
            x.vel *= std::max(0.0f, 1.0f - 4.0f * dt);
        }
        x.pos += x.vel * dt;
        ++i;
    }

    const float pu_mag_r2 = (magnet_r * 0.65f) * (magnet_r * 0.65f);
    for (std::size_t i = 0; i < powerups.size();) {
        auto& pu = powerups[i];
        pu.life -= dt;
        pu.bob += dt * 3.8f;
        if (pu.life <= 0.0f) {
            powerups[i] = powerups.back();
            powerups.pop_back();
            continue;
        }
        PlayerState& p = nearest_living_player(pu.pos);
        const Vec2 dv = p.pos - pu.pos;
        const float d2 = dv.length_sq();
        if (d2 <= pu_mag_r2) {
            pu.pos += safe_norm(dv) * (250.0f * dt);
        }
        const float col_r = p.radius + 16.0f;
        if (!pending_upgrade && d2 <= col_r * col_r) {
            apply_powerup(pu, p);
            powerups[i] = powerups.back();
            powerups.pop_back();
            continue;
        }
        ++i;
    }
}

void CombatWorld::apply_powerup(const PowerupOrb& pu, PlayerState& p) {
    const float dur = powerup_duration(pu.kind);
    if (dur > 0.0f) {
        const auto idx = static_cast<std::size_t>(pu.kind);
        p.powerup_timers[idx] = dur;
        p.powerup_max_timers[idx] = dur;
    } else if (pu.kind == PowerupKind::Shield) {
        p.shield = std::min(p.shield_max + 1, p.shield + 1);
        p.invuln_t = std::max(p.invuln_t, 0.6f);
    } else if (pu.kind == PowerupKind::Bomb) {
        p.emp_charges = std::min(p.emp_max_charges + 1, p.emp_charges + 1);
    }
    sfx("powerup", 0.85f, false);
    if (vfx_) {
        vfx_->burst(pu.pos, pu.color, 12, {70.0f, 210.0f}, {2.0f, 4.0f});
        vfx_->ring(pu.pos, pu.color, 58.0f, 0.3f, 2);
        vfx_->floating_text({pu.pos.x, pu.pos.y - 16.0f}, std::string(powerup_tag(pu.kind)) + "!", pu.color, 19, 0.85f);
    }
}

void CombatWorld::update_waves(float dt) {
    if (!wave_queue.empty()) {
        wave_spawn_t -= dt;
        if (wave_spawn_t <= 0.0f) {
            const int batch = std::min<int>(static_cast<int>(wave_queue.size()), 4);
            for (int k = 0; k < batch; ++k) {
                if (static_cast<int>(enemies.size()) < kMaxEnemies && !wave_queue.empty()) {
                    const EnemyKind ek = wave_queue.front();
                    wave_queue.erase(wave_queue.begin());
                    spawn_enemy(ek);
                }
            }
            wave_spawn_t = std::max(0.28f, 0.95f - static_cast<float>(std::min(20, wave)) * 0.03f);
        }
        return;
    }

    if (enemies.empty() && !boss.has_value()) {
        wave_clear_t += dt;
        if (wave_clear_t >= 1.4f) {
            wave_clear_t = 0.0f;
            if (mode_id != "boss_rush") award_shards(3);
            start_wave(wave + 1);
        }
    }
}

// ---------- Binary P2P Snapshot Serialization ----------

std::vector<std::uint8_t> CombatWorld::export_snapshot() const {
    std::vector<std::uint8_t> out;
    out.reserve(2048);

    write_pod(out, kSnapshotMagic);
    write_str(out, mode_id);
    write_pod(out, wave);
    write_pod(out, score);
    write_pod(out, kills);
    write_pod(out, combo);
    write_pod(out, combo_timer);
    write_pod(out, level);
    write_pod(out, xp);
    write_pod(out, xp_next);
    write_pod(out, overclock_stacks);
    write_pod(out, elapsed);
    const std::uint8_t flags = static_cast<std::uint8_t>(
        (dying ? 1 : 0) | (game_over ? 2 : 0) | (victory ? 4 : 0) |
        (pending_upgrade ? 8 : 0) | (boss.has_value() ? 16 : 0) | (gauntlet ? 32 : 0)
    );
    write_pod(out, flags);
    write_pod(out, dying_t);
    write_pod(out, static_cast<std::int8_t>(winner_id.value_or(-1)));
    write_pod(out, versus_timer);
    write_str(out, banner_text);
    write_pod(out, banner_timer);

    for (int v : upgrade_stacks_) write_pod(out, static_cast<std::uint8_t>(v));
    std::uint8_t syn_mask = 0;
    for (std::size_t i = 0; i < SynCount; ++i) {
        if (synergy_flags_[i]) syn_mask |= static_cast<std::uint8_t>(1u << i);
    }
    write_pod(out, syn_mask);

    write_pod(out, static_cast<std::uint8_t>(players.size()));
    for (const auto& p : players) {
        write_pod(out, static_cast<std::uint8_t>(p.id));
        write_str(out, p.ship_id);
        write_pod(out, p.pos);
        write_pod(out, p.vel);
        write_pod(out, p.angle);
        write_pod(out, p.aim_pos);
        write_pod(out, static_cast<std::int16_t>(p.lives));
        write_pod(out, static_cast<std::int16_t>(p.max_lives));
        write_pod(out, static_cast<std::int16_t>(p.shield));
        write_pod(out, static_cast<std::int16_t>(p.shield_max));
        write_pod(out, static_cast<std::uint8_t>(p.dash_charges));
        write_pod(out, static_cast<std::uint8_t>(p.emp_charges));
        write_pod(out, static_cast<std::uint8_t>(p.alive ? 1 : 0));
        write_pod(out, p.respawn_t);
        write_pod(out, p.invuln_t);
        write_pod(out, p.dash_t);
        write_pod(out, p.score);
        write_pod(out, static_cast<std::int16_t>(p.ko_score));
        write_pod(out, p.color);
    }

    write_pod(out, static_cast<std::uint16_t>(enemies.size()));
    for (const auto& e : enemies) {
        write_pod(out, static_cast<std::uint8_t>(e.kind));
        write_pod(out, e.pos);
        write_pod(out, e.angle);
        write_pod(out, e.hp);
        write_pod(out, e.max_hp);
        write_pod(out, e.radius);
        write_pod(out, e.color);
        write_pod(out, static_cast<std::uint8_t>(e.state));
        write_pod(out, e.state_t);
        write_pod(out, e.aim_dir);
        write_pod(out, e.spawn_t);
        write_pod(out, e.hit_flash);
        write_pod(out, e.stun_t);
        write_pod(out, static_cast<std::uint8_t>(e.is_mini ? 1 : 0));
    }

    write_pod(out, static_cast<std::uint16_t>(bullets.size()));
    for (const auto& b : bullets) {
        write_pod(out, b.pos);
        write_pod(out, b.vel);
        write_pod(out, b.color);
        write_pod(out, static_cast<std::uint8_t>(b.is_rail ? 1 : 0));
    }

    write_pod(out, static_cast<std::uint16_t>(missiles.size()));
    for (const auto& m : missiles) {
        write_pod(out, m.pos);
        write_pod(out, m.vel);
        write_pod(out, m.color);
    }

    write_pod(out, static_cast<std::uint16_t>(enemy_bullets.size()));
    for (const auto& eb : enemy_bullets) {
        write_pod(out, eb.pos);
        write_pod(out, eb.radius);
        write_pod(out, eb.color);
    }

    write_pod(out, static_cast<std::uint16_t>(mines.size()));
    for (const auto& m : mines) {
        write_pod(out, m.pos);
        write_pod(out, m.radius);
        write_pod(out, m.arm_t);
        write_pod(out, m.pulse_t);
        write_pod(out, m.color);
    }

    write_pod(out, static_cast<std::uint16_t>(xp_shards.size()));
    for (const auto& x : xp_shards) {
        write_pod(out, x.pos);
        write_pod(out, static_cast<std::uint8_t>(x.tier));
        write_pod(out, x.bob);
        write_pod(out, x.color);
    }

    write_pod(out, static_cast<std::uint16_t>(powerups.size()));
    for (const auto& pu : powerups) {
        write_pod(out, pu.pos);
        write_pod(out, static_cast<std::uint8_t>(pu.kind));
        write_pod(out, pu.bob);
        write_pod(out, pu.color);
    }

    write_pod(out, static_cast<std::uint16_t>(vortices.size()));
    for (const auto& v : vortices) {
        write_pod(out, v.pos);
        write_pod(out, v.radius);
        write_pod(out, v.life);
        write_pod(out, v.max_life);
        write_pod(out, v.pulse_t);
        write_pod(out, v.color);
    }

    if (boss.has_value()) {
        const auto& b = *boss;
        write_pod(out, static_cast<std::uint8_t>(b.kind));
        write_str(out, b.name);
        write_pod(out, b.pos);
        write_pod(out, b.hp);
        write_pod(out, b.max_hp);
        write_pod(out, static_cast<std::uint8_t>(b.phase));
        write_pod(out, b.radius);
        write_pod(out, b.angle);
        write_pod(out, b.color);
        write_pod(out, b.hit_flash);
        write_pod(out, static_cast<std::uint8_t>(b.dash_state));
        write_pod(out, b.dash_timer);
        write_pod(out, b.dash_target);
        write_pod(out, b.pod_angle);
        write_pod(out, b.laser_angle);
        write_pod(out, static_cast<std::uint8_t>(b.laser_active ? 1 : 0));
        write_pod(out, b.laser_telegraph);
    }

    if (gauntlet) {
        gauntlet->write_snapshot(out);
    }

    return out;
}

bool CombatWorld::apply_snapshot(std::span<const std::uint8_t> data) {
    std::size_t off = 0;
    std::uint32_t magic = 0;
    if (!read_pod(data, off, magic) || magic != kSnapshotMagic) return false;

    std::string snap_mode;
    std::uint8_t flags = 0;
    std::int8_t win_id = -1;
    if (!read_str(data, off, snap_mode) ||
        !read_pod(data, off, wave) ||
        !read_pod(data, off, score) ||
        !read_pod(data, off, kills) ||
        !read_pod(data, off, combo) ||
        !read_pod(data, off, combo_timer) ||
        !read_pod(data, off, level) ||
        !read_pod(data, off, xp) ||
        !read_pod(data, off, xp_next) ||
        !read_pod(data, off, overclock_stacks) ||
        !read_pod(data, off, elapsed) ||
        !read_pod(data, off, flags) ||
        !read_pod(data, off, dying_t) ||
        !read_pod(data, off, win_id) ||
        !read_pod(data, off, versus_timer) ||
        !read_str(data, off, banner_text) ||
        !read_pod(data, off, banner_timer)) {
        return false;
    }

    mode_id = snap_mode;
    dying = (flags & 1) != 0;
    game_over = (flags & 2) != 0;
    victory = (flags & 4) != 0;
    pending_upgrade = (flags & 8) != 0;
    const bool has_boss = (flags & 16) != 0;
    const bool has_gauntlet = (flags & 32) != 0;
    winner_id = (win_id >= 0) ? std::optional<int>(win_id) : std::nullopt;

    for (int& v : upgrade_stacks_) {
        std::uint8_t uv = 0;
        if (!read_pod(data, off, uv)) return false;
        v = uv;
    }
    std::uint8_t syn_mask = 0;
    if (!read_pod(data, off, syn_mask)) return false;
    for (std::size_t i = 0; i < SynCount; ++i) {
        synergy_flags_[i] = (syn_mask & (1u << i)) != 0;
    }

    std::uint8_t pcount = 0;
    if (!read_pod(data, off, pcount)) return false;
    while (players.size() < pcount) add_player("phantom");
    for (std::uint8_t i = 0; i < pcount; ++i) {
        std::uint8_t pid = 0, dc = 0, ec = 0, al = 1;
        std::string sid;
        std::int16_t lv = 0, mlv = 0, sh = 0, msh = 0, ko = 0;
        PlayerState& p = players[i];
        if (!read_pod(data, off, pid) || !read_str(data, off, sid) ||
            !read_pod(data, off, p.pos) || !read_pod(data, off, p.vel) ||
            !read_pod(data, off, p.angle) || !read_pod(data, off, p.aim_pos) ||
            !read_pod(data, off, lv) || !read_pod(data, off, mlv) ||
            !read_pod(data, off, sh) || !read_pod(data, off, msh) ||
            !read_pod(data, off, dc) || !read_pod(data, off, ec) ||
            !read_pod(data, off, al) || !read_pod(data, off, p.respawn_t) ||
            !read_pod(data, off, p.invuln_t) || !read_pod(data, off, p.dash_t) ||
            !read_pod(data, off, p.score) || !read_pod(data, off, ko) ||
            !read_pod(data, off, p.color)) {
            return false;
        }
        if (sid != p.ship_id) {
            const auto& scfg = get_ship(sid);
            p.ship_id = scfg.id;
            p.ship_cfg = scfg;
            p.shape = scfg.shape;
            p.radius = scfg.radius;
        }
        p.id = pid;
        p.lives = lv; p.max_lives = mlv;
        p.shield = sh; p.shield_max = msh;
        p.dash_charges = dc; p.emp_charges = ec;
        p.alive = (al != 0);
        p.ko_score = ko;
    }

    std::uint16_t ecount = 0;
    if (!read_pod(data, off, ecount)) return false;
    enemies.resize(ecount);
    for (std::uint16_t i = 0; i < ecount; ++i) {
        std::uint8_t k = 0, st = 0, mini = 0;
        Enemy& e = enemies[i];
        e = Enemy{};
        if (!read_pod(data, off, k) || !read_pod(data, off, e.pos) ||
            !read_pod(data, off, e.angle) || !read_pod(data, off, e.hp) ||
            !read_pod(data, off, e.max_hp) || !read_pod(data, off, e.radius) ||
            !read_pod(data, off, e.color) || !read_pod(data, off, st) ||
            !read_pod(data, off, e.state_t) || !read_pod(data, off, e.aim_dir) ||
            !read_pod(data, off, e.spawn_t) || !read_pod(data, off, e.hit_flash) ||
            !read_pod(data, off, e.stun_t) || !read_pod(data, off, mini)) {
            return false;
        }
        e.kind = static_cast<EnemyKind>(k);
        e.state = static_cast<EnemyAiState>(st);
        e.is_mini = (mini != 0);
    }

    std::uint16_t bcount = 0;
    if (!read_pod(data, off, bcount)) return false;
    bullets.resize(bcount);
    for (std::uint16_t i = 0; i < bcount; ++i) {
        std::uint8_t rail = 0;
        Bullet& b = bullets[i];
        b = Bullet{};
        if (!read_pod(data, off, b.pos) || !read_pod(data, off, b.vel) ||
            !read_pod(data, off, b.color) || !read_pod(data, off, rail)) {
            return false;
        }
        b.is_rail = (rail != 0);
    }

    std::uint16_t mcount = 0;
    if (!read_pod(data, off, mcount)) return false;
    missiles.resize(mcount);
    for (std::uint16_t i = 0; i < mcount; ++i) {
        Missile& m = missiles[i];
        m = Missile{};
        if (!read_pod(data, off, m.pos) || !read_pod(data, off, m.vel) || !read_pod(data, off, m.color)) {
            return false;
        }
    }

    std::uint16_t ebcount = 0;
    if (!read_pod(data, off, ebcount)) return false;
    enemy_bullets.resize(ebcount);
    for (std::uint16_t i = 0; i < ebcount; ++i) {
        EnemyBullet& eb = enemy_bullets[i];
        eb = EnemyBullet{};
        if (!read_pod(data, off, eb.pos) || !read_pod(data, off, eb.radius) || !read_pod(data, off, eb.color)) {
            return false;
        }
    }

    std::uint16_t mine_cnt = 0;
    if (!read_pod(data, off, mine_cnt)) return false;
    mines.resize(mine_cnt);
    for (std::uint16_t i = 0; i < mine_cnt; ++i) {
        Mine& m = mines[i];
        m = Mine{};
        if (!read_pod(data, off, m.pos) || !read_pod(data, off, m.radius) ||
            !read_pod(data, off, m.arm_t) || !read_pod(data, off, m.pulse_t) ||
            !read_pod(data, off, m.color)) {
            return false;
        }
    }

    std::uint16_t xcount = 0;
    if (!read_pod(data, off, xcount)) return false;
    xp_shards.resize(xcount);
    for (std::uint16_t i = 0; i < xcount; ++i) {
        std::uint8_t t = 1;
        XPShard& x = xp_shards[i];
        x = XPShard{};
        if (!read_pod(data, off, x.pos) || !read_pod(data, off, t) ||
            !read_pod(data, off, x.bob) || !read_pod(data, off, x.color)) {
            return false;
        }
        x.tier = t;
    }

    std::uint16_t pucount = 0;
    if (!read_pod(data, off, pucount)) return false;
    powerups.resize(pucount);
    for (std::uint16_t i = 0; i < pucount; ++i) {
        std::uint8_t pk = 0;
        PowerupOrb& pu = powerups[i];
        pu = PowerupOrb{};
        if (!read_pod(data, off, pu.pos) || !read_pod(data, off, pk) ||
            !read_pod(data, off, pu.bob) || !read_pod(data, off, pu.color)) {
            return false;
        }
        pu.kind = static_cast<PowerupKind>(pk);
    }

    std::uint16_t vcount = 0;
    if (!read_pod(data, off, vcount)) return false;
    vortices.resize(vcount);
    for (std::uint16_t i = 0; i < vcount; ++i) {
        WarpVortex& v = vortices[i];
        v = WarpVortex{};
        if (!read_pod(data, off, v.pos) || !read_pod(data, off, v.radius) ||
            !read_pod(data, off, v.life) || !read_pod(data, off, v.max_life) ||
            !read_pod(data, off, v.pulse_t) || !read_pod(data, off, v.color)) {
            return false;
        }
    }

    if (has_boss) {
        BossState b;
        std::uint8_t bk = 0, ph = 1, ds = 0, lact = 0;
        if (!read_pod(data, off, bk) || !read_str(data, off, b.name) ||
            !read_pod(data, off, b.pos) || !read_pod(data, off, b.hp) ||
            !read_pod(data, off, b.max_hp) || !read_pod(data, off, ph) ||
            !read_pod(data, off, b.radius) || !read_pod(data, off, b.angle) ||
            !read_pod(data, off, b.color) || !read_pod(data, off, b.hit_flash) ||
            !read_pod(data, off, ds) || !read_pod(data, off, b.dash_timer) ||
            !read_pod(data, off, b.dash_target) || !read_pod(data, off, b.pod_angle) ||
            !read_pod(data, off, b.laser_angle) || !read_pod(data, off, lact) ||
            !read_pod(data, off, b.laser_telegraph)) {
            return false;
        }
        b.kind = static_cast<BossKind>(bk);
        b.phase = ph;
        b.dash_state = static_cast<BossDashState>(ds);
        b.laser_active = (lact != 0);
        b.invuln_entry = 0.0f;
        boss = std::move(b);
    } else {
        boss.reset();
    }

    if (has_gauntlet) {
        if (!gauntlet) {
            gauntlet = std::make_unique<SectorGauntlet>(theme, vfx_, audio_, quality_id);
        }
        if (!gauntlet->read_snapshot(data, off)) return false;
    }

    return true;
}

// ---------- Rendering ----------

void CombatWorld::draw_poly(
    gfx::RendererGL& r, Color3 col, std::span<const Vec2> pts, float width, bool glow, bool fill_interior
) const {
    if (fill_interior && pts.size() >= 3) {
        r.fill_poly(pts, kEnemyInterior, 255.0f);
    }
    if (glow && glow_enabled_ && !pts.empty()) {
        Vec2 sum{};
        for (const auto& pt : pts) sum += pt;
        const Vec2 c = sum / static_cast<float>(pts.size());
        float max_d = 0.0f;
        for (const auto& pt : pts) {
            max_d = std::max(max_d, std::abs(pt.x - c.x) + std::abs(pt.y - c.y));
        }
        r.blit_glow(c, col, std::max(6.0f, max_d * 0.72f * 1.35f), 85.0f);
    }
    r.draw_poly(pts, col, width);
}

void CombatWorld::draw_circle(
    gfx::RendererGL& r, Color3 col, Vec2 pos, float radius, float width, bool glow
) const {
    if (glow && glow_enabled_) {
        r.blit_glow(pos, col, std::max(5.0f, radius * 1.7f), 95.0f);
    }
    if (width <= 0.0f) {
        r.fill_circle(pos, std::max(1.0f, radius), col);
    } else {
        r.draw_circle(pos, std::max(1.0f, radius), col, width);
    }
}

void CombatWorld::draw_dashed_circle(
    gfx::RendererGL& r, Color3 col, Vec2 center, float radius, int segments, float rot
) const {
    for (int i = 0; i < segments; i += 2) {
        const float a0 = rot + kTwoPi * static_cast<float>(i) / static_cast<float>(segments);
        const float a1 = rot + kTwoPi * (static_cast<float>(i) + 0.65f) / static_cast<float>(segments);
        r.draw_line(center + Vec2::from_angle(a0, radius), center + Vec2::from_angle(a1, radius), col, 1.0f);
    }
}

void CombatWorld::draw(gfx::RendererGL& r, float sx, float sy) const {
    const Vec2 off{sx, sy};

    if (gauntlet) gauntlet->draw(r, sx, sy);

    for (const auto& v : vortices) {
        const Vec2 p = v.pos + off;
        const float frac = std::max(0.15f, v.life / v.max_life);
        draw_dashed_circle(r, v.color, p, v.radius * frac, 18, v.pulse_t * 3.0f);
        draw_circle(r, v.color, p, 14.0f + std::sin(v.pulse_t * 10.0f) * 4.0f, 2.0f, true);
    }

    for (const auto& x : xp_shards) {
        const Vec2 p = x.pos + off;
        if (x.magnetized) {
            const PlayerState& np = nearest_living_player(x.pos);
            r.draw_line(p, np.pos + off, Color3{32, 130, 95}, 1.0f);
        }
        const float base_r = (x.tier == 1) ? 5.5f : ((x.tier == 2) ? 8.5f : 10.5f);
        std::array<Vec2, 8> pts{};
        for (int k = 0; k < 8; ++k) {
            const float rad = (k % 2 == 0) ? base_r : base_r * 0.42f;
            const float a = x.bob + kTwoPi * static_cast<float>(k) / 8.0f;
            pts[static_cast<std::size_t>(k)] = p + Vec2::from_angle(a, rad);
        }
        draw_poly(r, x.color, pts, x.tier > 1 ? 2.0f : 1.0f, x.tier > 1, false);
        r.fill_circle(p, x.tier > 1 ? 2.0f : 1.0f, Color3{235, 255, 245});
    }

    for (const auto& pu : powerups) {
        const Vec2 p = pu.pos + off;
        const float rad = 11.5f + std::sin(pu.bob) * 1.6f;
        draw_circle(r, pu.color, p, rad + 3.0f, 1.0f, true);
        std::array<Vec2, 8> oct{};
        for (int k = 0; k < 8; ++k) {
            const float a = pu.bob * 0.6f + kTwoPi * static_cast<float>(k) / 8.0f;
            oct[static_cast<std::size_t>(k)] = p + Vec2::from_angle(a, rad);
        }
        draw_poly(r, pu.color, oct, 2.0f, false, true);
        static const std::array<Vec2, 4> kDiamond{{ {0.0f, -5.0f}, {5.0f, 0.0f}, {0.0f, 5.0f}, {-5.0f, 0.0f} }};
        std::vector<Vec2> inner;
        rotate_pts(p, kDiamond, -pu.bob, inner);
        draw_poly(r, Color3{245, 255, 250}, inner, 1.0f, false, false);
        if (text_drawer_) {
            text_drawer_(r, {p.x, p.y - rad - 10.0f}, powerup_tag(pu.kind), pu.color, 12, 255.0f);
        }
    }

    for (const auto& m : mines) {
        const Vec2 p = m.pos + off;
        const float pulse = 1.0f + 0.22f * std::sin(m.pulse_t * 8.0f);
        const Color3 col = (m.arm_t <= 0.0f) ? kBadBulletOuter : theme.dim;
        if (m.arm_t <= 0.0f) draw_dashed_circle(r, Color3{175, 45, 45}, p, 56.0f, 16, m.pulse_t);
        draw_circle(r, col, p, m.radius * pulse, 2.0f, m.arm_t <= 0.0f);
        const float rx = m.radius * 0.7f;
        r.draw_line({p.x - rx, p.y - rx}, {p.x + rx, p.y + rx}, kBadBulletCore, 2.0f);
        r.draw_line({p.x - rx, p.y + rx}, {p.x + rx, p.y - rx}, kBadBulletCore, 2.0f);
    }

    for (const auto& e : enemies) {
        if (e.spawn_t > 0.0f) {
            const float tn = e.spawn_t / 0.40f;
            draw_circle(r, e.color, e.pos + off, e.radius * (1.0f + 2.2f * tn), 1.0f, false);
            continue;
        }
        if (e.state == EnemyAiState::Telegraph && (e.kind == EnemyKind::Viper || e.kind == EnemyKind::Sniper)) {
            const Vec2 p1 = e.pos + off;
            const float dur = (e.kind == EnemyKind::Sniper) ? 0.95f : 0.55f;
            const float prog = clamp(1.0f - e.state_t / dur, 0.0f, 1.0f);
            const Vec2 tip = p1 + e.aim_dir * (e.radius + 4.0f);
            const float len = (e.kind == EnemyKind::Sniper) ? 740.0f : 260.0f;
            const Vec2 p2 = tip + e.aim_dir * len;
            const Color3 charge_col = lerp(Color3{255, 75, 40}, Color3{255, 250, 240}, std::pow(prog, 1.4f));
            const float outer_w = std::max(1.0f, 4.0f - prog * 2.0f);
            r.draw_line(tip, p2, Color3{190, 35, 55}, outer_w);
            if (prog > 0.45f) r.draw_line(tip, p2, charge_col, 1.0f);
            const float orb_r = 2.5f + 10.5f * prog;
            draw_circle(r, charge_col, tip, orb_r, 0.0f, true);
            r.fill_circle(tip, std::max(1.0f, orb_r * 0.45f), Color3{255, 255, 255});
        }
    }

    for (const auto& eb : enemy_bullets) {
        const Vec2 p = eb.pos + off;
        draw_circle(r, kBadBulletOuter, p, eb.radius, 0.0f, true);
        r.fill_circle(p, std::max(2.0f, eb.radius * 0.5f), kBadBulletCore);
    }

    for (const auto& e : enemies) {
        if (e.spawn_t <= 0.0f) draw_enemy(r, e, off);
    }

    if (boss.has_value()) draw_boss(r, *boss, off);

    for (const auto& b : bullets) {
        const Vec2 p = b.pos + off;
        const Vec2 tail = safe_norm(b.vel) * (b.is_rail ? 17.0f : 9.0f);
        r.draw_line(p - tail, p, b.color, b.is_rail ? 4.0f : 3.0f);
        r.fill_circle(p, 2.0f, theme.white);
    }

    static const std::array<Vec2, 4> kMissileShape{{ {8.0f, 0.0f}, {-5.0f, 4.0f}, {-2.0f, 0.0f}, {-5.0f, -4.0f} }};
    std::vector<Vec2> mpts;
    for (const auto& m : missiles) {
        rotate_pts(m.pos + off, kMissileShape, angle_of(m.vel), mpts);
        draw_poly(r, m.color, mpts, 2.0f, true, false);
    }

    const bool aegis = synergy_flags_[SynAegisBarrier];
    const auto* syn = find_synergy("aegis_barrier");
    const auto* upg = find_upgrade("orbitals");
    const Color3 orb_col = aegis ? (syn ? syn->color : theme.accent) : (upg ? upg->color : theme.primary);
    static const std::array<Vec2, 4> kBladeShape{{ {12.0f, 0.0f}, {0.0f, 5.0f}, {-12.0f, 0.0f}, {0.0f, -5.0f} }};
    std::vector<Vec2> bpts;
    for (const auto& p : players) {
        if (!p.alive) continue;
        if (aegis && !p.orbital_positions.empty()) {
            draw_dashed_circle(r, orb_col, p.pos + off, 88.0f + p.radius, 24, p.orbital_angle);
        }
        for (std::size_t i = 0; i < p.orbital_positions.size(); ++i) {
            rotate_pts(p.orbital_positions[i] + off, kBladeShape, p.orbital_angle * 2.0f + static_cast<float>(i), bpts);
            draw_poly(r, orb_col, bpts, 2.0f, true, true);
        }
        draw_player(r, p, off);
    }

    if (!dying) {
        for (const auto& p : players) {
            if (!p.alive) continue;
            const Color3 ret_col = p.aim_locking ? theme.accent : p.color;
            draw_aim_reticle(r, p.aim_pos + off, ret_col, p);
        }
    }

    if (vfx_) {
        std::vector<gfx::OffscreenThreat> threats;
        if (boss.has_value() && (boss->pos.x < 0.0f || boss->pos.x > static_cast<float>(kScreenW) ||
                                 boss->pos.y < 0.0f || boss->pos.y > static_cast<float>(kScreenH))) {
            threats.push_back({boss->pos, boss->color, "boss"});
        }
        for (const auto& e : enemies) {
            if ((e.kind == EnemyKind::Sniper || e.kind == EnemyKind::Tank || e.kind == EnemyKind::Weaver) &&
                (e.pos.x < 0.0f || e.pos.x > static_cast<float>(kScreenW) ||
                 e.pos.y < 0.0f || e.pos.y > static_cast<float>(kScreenH))) {
                threats.push_back({e.pos, e.color, (e.kind == EnemyKind::Sniper) ? "sniper" : "elite"});
            }
        }
        if (!threats.empty()) vfx_->draw_offscreen_indicators(r, threats, theme);

        if (quality_cfg.vignette && !players.empty()) {
            const auto& p0 = players[0];
            const float low_hull = (p0.alive && p0.lives <= 1 && p0.shield <= 0 && !game_over) ? 0.25f : 0.0f;
            const float vig = std::max(damage_vignette, low_hull * (0.6f + 0.4f * std::sin(elapsed * 7.0f)));
            if (vig > 0.01f) vfx_->draw_damage_vignette(r, vig, theme.danger);
        }
    }
}

void CombatWorld::draw_aim_reticle(gfx::RendererGL& r, Vec2 pos, Color3 col, const PlayerState& p) const {
    if (vfx_) {
        vfx_->draw_reticle(r, pos, col, (p.id == 0) ? 14.0f : 11.0f, p.aim_locking, p.auto_fire, p.is_gamepad);
        return;
    }
    r.draw_circle(pos, 11.0f, col, 1.0f);
    r.draw_line({pos.x - 15.0f, pos.y}, {pos.x - 6.0f, pos.y}, col, 1.0f);
    r.draw_line({pos.x + 6.0f, pos.y}, {pos.x + 15.0f, pos.y}, col, 1.0f);
    r.draw_line({pos.x, pos.y - 15.0f}, {pos.x, pos.y - 6.0f}, col, 1.0f);
    r.draw_line({pos.x, pos.y + 6.0f}, {pos.x, pos.y + 15.0f}, col, 1.0f);
}

void CombatWorld::draw_enemy(gfx::RendererGL& r, const Enemy& e, Vec2 off) const {
    const Vec2 p = e.pos + off;
    const Color3 col = (e.hit_flash > 0.0f) ? theme.white : ((e.stun_t > 0.0f) ? theme.dim : e.color);
    const float rad = e.radius;
    std::vector<Vec2> pts;

    if (e.kind == EnemyKind::Tank) {
        const std::array<Vec2, 4> base{{ {0.0f, -rad}, {rad, 0.0f}, {0.0f, rad}, {-rad, 0.0f} }};
        rotate_pts(p, base, e.angle, pts);
        draw_poly(r, col, pts, 3.0f, true, true);
        const std::array<Vec2, 4> in_base{{ {0.0f, -rad * 0.5f}, {rad * 0.5f, 0.0f}, {0.0f, rad * 0.5f}, {-rad * 0.5f, 0.0f} }};
        rotate_pts(p, in_base, -e.angle, pts);
        draw_poly(r, theme.white, pts, 1.0f, false, false);
    } else if (e.kind == EnemyKind::Viper) {
        const std::array<Vec2, 4> base{{ {rad * 1.3f, 0.0f}, {-rad * 0.9f, rad * 0.8f}, {-rad * 0.35f, 0.0f}, {-rad * 0.9f, -rad * 0.8f} }};
        rotate_pts(p, base, e.angle, pts);
        draw_poly(r, col, pts, 2.0f, true, true);
    } else if (e.kind == EnemyKind::Sniper) {
        const std::array<Vec2, 3> base{{ {rad * 1.25f, 0.0f}, {-rad * 0.85f, rad * 0.9f}, {-rad * 0.85f, -rad * 0.9f} }};
        rotate_pts(p, base, e.angle, pts);
        draw_poly(r, col, pts, 2.0f, true, true);
        draw_circle(r, col, p, 4.0f, 1.0f, false);
    } else if (e.kind == EnemyKind::Splitter) {
        pts.resize(8);
        for (int k = 0; k < 8; ++k) {
            pts[static_cast<std::size_t>(k)] = p + Vec2::from_angle(e.angle + kTwoPi * static_cast<float>(k) / 8.0f, rad);
        }
        draw_poly(r, col, pts, 2.0f, true, true);
        const std::array<Vec2, 2> d1{{ {-rad * 0.45f, -rad * 0.45f}, {rad * 0.45f, rad * 0.45f} }};
        const std::array<Vec2, 2> d2{{ {-rad * 0.45f, rad * 0.45f}, {rad * 0.45f, -rad * 0.45f} }};
        rotate_pts(p, d1, e.angle, pts);
        r.draw_line(pts[0], pts[1], col, 2.0f);
        rotate_pts(p, d2, e.angle, pts);
        r.draw_line(pts[0], pts[1], col, 2.0f);
    } else if (e.kind == EnemyKind::Weaver) {
        pts.resize(10);
        for (int k = 0; k < 10; ++k) {
            const float rr = (k % 2 == 0) ? rad : rad * 0.48f;
            pts[static_cast<std::size_t>(k)] = p + Vec2::from_angle(e.angle + kTwoPi * static_cast<float>(k) / 10.0f, rr);
        }
        draw_poly(r, col, pts, 2.0f, true, true);
    } else {
        pts.resize(6);
        for (int k = 0; k < 6; ++k) {
            pts[static_cast<std::size_t>(k)] = p + Vec2::from_angle(e.angle + kTwoPi * static_cast<float>(k) / 6.0f, rad);
        }
        draw_poly(r, col, pts, 2.0f, !e.is_mini, true);
    }

    if (e.max_hp > 1.5f && e.hp < e.max_hp) {
        const float bw = std::max(18.0f, rad * 1.8f);
        const float bx = p.x - bw * 0.5f;
        const float by = p.y + rad + 5.0f;
        const float frac = clamp(e.hp / e.max_hp, 0.0f, 1.0f);
        const float fw = std::max(1.0f, bw * frac);
        r.fill_rect({bx, by, bw, 3.0f}, Color3{22, 20, 38});
        r.fill_rect({bx, by, fw, 3.0f}, col);
    }
}

void CombatWorld::draw_boss(gfx::RendererGL& r, const BossState& b, Vec2 off) const {
    const Vec2 p = b.pos + off;
    const Color3 col = (b.hit_flash > 0.0f) ? theme.white : b.color;
    const float rad = b.radius;

    if (b.kind == BossKind::HexaOverlord) {
        if (b.dash_state == BossDashState::Telegraph) {
            r.draw_line(p, b.dash_target + off, kBadBulletOuter, 3.0f);
            const float prog = clamp(1.0f - b.dash_timer / 0.70f, 0.0f, 1.0f);
            draw_circle(r, lerp(kBadBulletOuter, kBadBulletCore, prog), p, 8.0f + 12.0f * prog, 0.0f, true);
        }
        std::array<Vec2, 6> hex{};
        for (int k = 0; k < 6; ++k) {
            hex[static_cast<std::size_t>(k)] = p + Vec2::from_angle(b.angle + kTwoPi * static_cast<float>(k) / 6.0f, rad);
        }
        draw_poly(r, col, hex, 3.0f, true, true);
        for (int k = 0; k < 3; ++k) {
            const float a = -b.angle * 1.5f + kTwoPi * static_cast<float>(k) / 3.0f;
            r.draw_line(p + Vec2::from_angle(a - 0.35f, rad + 12.0f),
                        p + Vec2::from_angle(a + 0.35f, rad + 12.0f), theme.accent, 4.0f);
        }
        draw_circle(r, theme.white, p, rad * 0.35f, 2.0f, true);
    } else if (b.kind == BossKind::CyberHydra) {
        const std::array<Vec2, 4> base{{ {0.0f, -rad}, {rad * 0.85f, 0.0f}, {0.0f, rad}, {-rad * 0.85f, 0.0f} }};
        std::vector<Vec2> cpts;
        rotate_pts(p, base, b.angle * 0.4f, cpts);
        draw_poly(r, col, cpts, 3.0f, true, true);
        const PlayerState& ptgt = nearest_living_player(b.pos);
        const std::array<Vec2, 3> pod_base{{ {16.0f, 0.0f}, {-10.0f, 12.0f}, {-10.0f, -12.0f} }};
        for (float side : {0.0f, kPi}) {
            const Vec2 pod = p + Vec2::from_angle(b.pod_angle + side, 78.0f);
            r.draw_line(p, pod, theme.primary, 2.0f);
            const float pa = std::atan2(ptgt.pos.y - pod.y + off.y, ptgt.pos.x - pod.x + off.x);
            rotate_pts(pod, pod_base, pa, cpts);
            draw_poly(r, theme.secondary, cpts, 2.0f, true, true);
        }
    } else {
        const int beams = (b.phase == 1) ? 2 : ((b.phase == 2) ? 3 : 4);
        if (b.laser_telegraph > 0.0f || b.laser_active) {
            for (int i = 0; i < beams; ++i) {
                const float ang = b.laser_angle + kTwoPi * static_cast<float>(i) / static_cast<float>(beams);
                const Vec2 end = p + Vec2::from_angle(ang, 900.0f);
                if (b.laser_active) {
                    r.draw_line(p, end, kBadBulletOuter, 10.0f);
                    r.draw_line(p, end, kBadBulletCore, 3.0f);
                } else {
                    r.draw_line(p, end, theme.accent, 2.0f);
                }
            }
            if (b.laser_telegraph > 0.0f) {
                const float prog = clamp(1.0f - b.laser_telegraph / 0.95f, 0.0f, 1.0f);
                draw_circle(r, lerp(kBadBulletOuter, kBadBulletCore, prog), p, 8.0f + 14.0f * prog, 0.0f, true);
            }
        }
        r.fill_circle(p, rad, kEnemyInterior);
        draw_circle(r, col, p, rad, 3.0f, true);
        draw_circle(r, theme.secondary, p, rad * 0.65f, 2.0f, true);
        std::array<Vec2, 12> spikes{};
        for (int k = 0; k < 12; ++k) {
            const float rr = (k % 2 == 0) ? (rad + 14.0f) : (rad * 0.85f);
            spikes[static_cast<std::size_t>(k)] = p + Vec2::from_angle(b.angle + kTwoPi * static_cast<float>(k) / 12.0f, rr);
        }
        draw_poly(r, col, spikes, 2.0f, false, false);
    }
}

void CombatWorld::draw_player(gfx::RendererGL& r, const PlayerState& pl, Vec2 off) const {
    const Vec2 p = pl.pos + off;
    const Vec2 fwd = Vec2::from_angle(pl.angle);
    const Vec2 sight_start = p + fwd * (pl.radius + 8.0f);
    const Vec2 sight_end = p + fwd * clamp(dist(pl.pos, pl.aim_pos) * 0.45f, 26.0f, 95.0f);
    r.draw_line(sight_start, sight_end, theme.dim, 1.0f);

    if (pl.id > 0 && vfx_) {
        vfx_->draw_p2_ring(r, p, pl.radius + 9.0f, kP2RingColor, "P2", elapsed);
    }

    const bool blink = pl.invuln_t > 0.0f && pl.dash_t <= 0.0f && (static_cast<int>(elapsed * 16.0f) % 2 == 0);
    if (!blink) {
        std::vector<Vec2> pts;
        rotate_pts(p, pl.shape, pl.angle, pts);
        const Color3 col = (pl.powerup_timers[static_cast<std::size_t>(PowerupKind::Overdrive)] > 0.0f)
            ? theme.accent : pl.color;
        draw_poly(r, col, pts, 2.0f, true, true);
        r.fill_circle(p, 3.0f, theme.white);
    }

    if (pl.shield > 0) {
        const Color3 shd_col = (pl.shield <= pl.shield_max) ? Color3{95, 225, 255} : theme.accent;
        draw_circle(r, shd_col, p, pl.radius + 7.0f, 1.0f, false);
    }
}

}  // namespace nd
