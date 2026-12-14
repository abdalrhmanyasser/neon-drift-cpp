#include "core/Config.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <cstdlib>
#include <fstream>

namespace nd {

const Color3& Theme::color_by_key(std::string_view key) const noexcept {
    if (key == "void") return void_col;
    if (key == "grid") return grid;
    if (key == "grid_bright") return grid_bright;
    if (key == "primary") return primary;
    if (key == "secondary") return secondary;
    if (key == "accent") return accent;
    if (key == "danger") return danger;
    if (key == "white") return white;
    if (key == "dim") return dim;
    return primary;
}

const std::vector<Theme>& themes() {
    static const std::vector<Theme> kThemes = {
        {
            "cyber", "CYBER",
            {7, 9, 22}, {22, 30, 62}, {0, 185, 180},
            {0, 255, 214}, {255, 42, 133}, {255, 217, 61},
            {255, 60, 85}, {245, 248, 255}, {110, 128, 178},
        },
        {
            "solar", "SOLAR",
            {16, 7, 12}, {48, 22, 30}, {225, 115, 42},
            {255, 168, 38}, {255, 46, 76}, {255, 232, 102},
            {255, 40, 60}, {255, 246, 238}, {170, 118, 122},
        },
        {
            "synth", "SYNTH",
            {12, 6, 26}, {38, 20, 68}, {175, 78, 235},
            {186, 85, 255}, {255, 62, 165}, {64, 240, 255},
            {255, 65, 110}, {248, 242, 255}, {138, 114, 184},
        },
        {
            "matrix", "MATRIX",
            {5, 15, 12}, {16, 46, 36}, {42, 198, 118},
            {32, 255, 150}, {175, 255, 55}, {55, 235, 225},
            {255, 75, 85}, {240, 255, 248}, {98, 158, 134},
        },
    };
    return kThemes;
}

const std::vector<std::string>& theme_order() {
    static const std::vector<std::string> kOrder = {"cyber", "solar", "synth", "matrix"};
    return kOrder;
}

const Theme& get_theme(std::string_view theme_id) {
    for (const auto& t : themes()) {
        if (t.id == theme_id) {
            return t;
        }
    }
    return themes().front();
}

const std::vector<ShipConfig>& ships() {
    static const std::vector<ShipConfig> kShips = {
        {
            "interceptor", "INTERCEPTOR", "Balanced twin-thruster vanguard", "primary",
            310.0f, 7.0f, 3, 2, 2, 1.10f, 2, 650.0f, 1.0f, 0.06f, 1, 0, 13.0f,
            {{17.0f, 0.0f}, {-11.0f, 10.0f}, {-5.0f, 0.0f}, {-11.0f, -10.0f}},
        },
        {
            "phantom", "PHANTOM", "Hyper-agile twin-bolt stealth wing", "accent",
            375.0f, 9.2f, 2, 2, 3, 0.80f, 2, 700.0f, 0.85f, 0.14f, 2, 0, 12.0f,
            {{18.0f, 0.0f}, {1.0f, 6.0f}, {-13.0f, 12.0f}, {-7.0f, 0.0f}, {-13.0f, -12.0f}, {1.0f, -6.0f}},
        },
        {
            "titan", "TITAN", "Armored rail-lance dreadnought", "secondary",
            250.0f, 4.4f, 4, 3, 1, 1.35f, 3, 790.0f, 2.2f, 0.03f, 1, 1, 15.0f,
            {
                {17.0f, 0.0f}, {6.0f, 11.0f}, {-11.0f, 12.0f}, {-14.0f, 5.0f},
                {-8.0f, 0.0f}, {-14.0f, -5.0f}, {-11.0f, -12.0f}, {6.0f, -11.0f},
            },
        },
    };
    return kShips;
}

const std::vector<std::string>& ship_order() {
    static const std::vector<std::string> kOrder = {"interceptor", "phantom", "titan"};
    return kOrder;
}

const ShipConfig& get_ship(std::string_view ship_id) {
    for (const auto& s : ships()) {
        if (s.id == ship_id) {
            return s;
        }
    }
    return ships().front();
}

const std::vector<UpgradeConfig>& upgrades() {
    static const std::vector<UpgradeConfig> kUpgrades = {
        {"spread", "SPLIT BARREL", "+1 projectile per shot with wider fan volley", {0, 255, 214}, 4, "offense"},
        {"rapid", "OVERCLOCK CORE", "+16% fire rate and +10% projectile velocity", {255, 217, 61}, 5, "offense"},
        {"pierce", "RAIL ACCELERATOR", "+1 enemy pierce and +25% projectile damage", {120, 230, 255}, 4, "offense"},
        {"homing", "SEEKER PODS", "Periodically fires homing plasma micro-missiles", {255, 110, 200}, 4, "tech"},
        {"lightning", "TESLA ARCS", "Hits discharge chain lightning to nearby enemies", {140, 195, 255}, 4, "tech"},
        {"orbitals", "PLASMA BLADES", "+1 plasma blade that slices foes, blocks shots & fires lances", {90, 255, 175}, 4, "defense"},
        {"ricochet", "PHASE BOUNCE", "Ricochet off walls (+1 bounce), +10% speed & +25% bounce dmg", {255, 165, 70}, 3, "offense"},
        {"shield", "AEGIS CAPACITOR", "+1 shield, +8% dmg/rate while shielded & regen shockwave", {85, 220, 255}, 4, "defense"},
        {"hyper_dash", "WARP RAM", "Heavy dash ram + end burst & -18% dash cooldown", {255, 70, 145}, 3, "mobility"},
        {"magnet", "FLUX MAGNET", "+70% pull radius, +10% speed, +12% XP & +8% fire rate", {195, 130, 255}, 4, "mobility"},
    };
    return kUpgrades;
}

const UpgradeConfig* find_upgrade(std::string_view upgrade_id) {
    for (const auto& u : upgrades()) {
        if (u.id == upgrade_id) {
            return &u;
        }
    }
    return nullptr;
}

const std::vector<SynergyConfig>& synergies() {
    static const std::vector<SynergyConfig> kSynergies = {
        {"bullet_storm", "BULLET STORM", "spread", "rapid", "Twin-stream hyper-volley with high-velocity plasma bursts", {0, 255, 225}},
        {"arc_railgun", "ARC RAILGUN", "pierce", "lightning", "Piercing high-voltage rail beams that shock nearby targets", {125, 235, 255}},
        {"aegis_barrier", "AEGIS BARRIER", "orbitals", "shield", "Expanding plasma saw-shield & projectile-vaporizing aura", {90, 255, 195}},
        {"seeker_swarm", "SEEKER SWARM", "homing", "ricochet", "Splitting homing micro-missiles spawned on bounce & kill", {255, 130, 210}},
        {"warp_singularity", "WARP SINGULARITY", "hyper_dash", "magnet", "Dash leaves an imploding vortex pulling & damaging foes", {210, 120, 255}},
    };
    return kSynergies;
}

const SynergyConfig* find_synergy(std::string_view synergy_id) {
    for (const auto& s : synergies()) {
        if (s.id == synergy_id) {
            return &s;
        }
    }
    return nullptr;
}

const std::vector<MetaUpgradeConfig>& meta_upgrades() {
    static const std::vector<MetaUpgradeConfig> kMeta = {
        {"hull_plating", "HULL PLATING", "+12% shield regen/rank; +1 max life at rank 3", 5, 20, 15, {85, 225, 255}},
        {"reactor_core", "REACTOR CORE", "+8% weapon damage & +8% fire rate per rank", 5, 25, 15, {255, 217, 61}},
        {"thruster_boost", "THRUSTER BOOST", "+6% move speed & -6% dash cooldown per rank", 5, 20, 15, {0, 255, 214}},
        {"salvage_magnet", "SALVAGE MAGNET", "+20% pickup pull radius & +15% XP/shards per rank", 5, 20, 15, {195, 130, 255}},
        {"emp_capacitor", "EMP CAPACITOR", "+20% EMP radius & dmg/rank; +1 EMP at rank 2", 5, 25, 20, {255, 70, 145}},
    };
    return kMeta;
}

const MetaUpgradeConfig* find_meta_upgrade(std::string_view upgrade_id) {
    for (const auto& m : meta_upgrades()) {
        if (m.id == upgrade_id) {
            return &m;
        }
    }
    return nullptr;
}

std::optional<int> get_meta_upgrade_cost(std::string_view upgrade_id, int current_rank) {
    const auto* meta = find_meta_upgrade(upgrade_id);
    if (!meta) {
        return std::nullopt;
    }
    const int rank = std::max(0, current_rank);
    if (rank >= meta->max_rank) {
        return std::nullopt;
    }
    return meta->base_cost + rank * meta->cost_step;
}

const std::vector<AchievementConfig>& achievements() {
    static const std::vector<AchievementConfig> kAch = {
        {"first_blood", "FIRST BLOOD", "Destroy your first hostile drone", 10, {0, 255, 214}},
        {"boss_slayer", "APEX SLAYER", "Defeat any apex boss encounter", 30, {255, 70, 145}},
        {"combo_12", "OVERDRIVE x12", "Reach a 12x combo multiplier in combat", 20, {255, 217, 61}},
        {"graze_25", "RAZOR'S EDGE", "Score 25 grazes in a single run", 20, {125, 235, 255}},
        {"evolved", "SYNERGY AWAKENED", "Unlock any Synergy Evolution during a run", 25, {210, 120, 255}},
        {"wave_10", "SECTOR TEN", "Reach Wave 10 in Arcade or Endless", 30, {90, 255, 175}},
        {"boss_rush_win", "RUSH CONQUEROR", "Defeat all 3 bosses in Boss Rush mode", 50, {255, 165, 70}},
        {"armory_max", "APEX ARMORY", "Upgrade any Armory system to max rank", 40, {255, 232, 102}},
    };
    return kAch;
}

const AchievementConfig* find_achievement(std::string_view ach_id) {
    for (const auto& a : achievements()) {
        if (a.id == ach_id) {
            return &a;
        }
    }
    return nullptr;
}

const std::vector<ModeConfig>& modes() {
    static const std::vector<ModeConfig> kModes = {
        {"arcade", "ARCADE", "Escalating waves with apex boss every 5 waves", "primary", 5, false},
        {"boss_rush", "BOSS RUSH", "Face all 3 apex bosses back-to-back to win", "secondary", 1, false},
        {"endless", "ENDLESS", "Uncapped overdrive escalation for leaderboard runs", "accent", 5, false},
        {"coop", "CO-OP ARENA", "2-player shared arena survival with teammate revive", "primary", 5, true},
        {"versus", "VERSUS PVP", "Head-to-head cyber duel — first to 5 KOs wins", "danger", 0, true},
        {"gauntlet", "SECTOR GAUNTLET", "4-sector tactical puzzle & energy barrier breach", "accent", 1, true},
    };
    return kModes;
}

const std::vector<std::string>& mode_order() {
    static const std::vector<std::string> kOrder = {"arcade", "boss_rush", "endless"};
    return kOrder;
}

const std::vector<std::string>& multi_mode_order() {
    static const std::vector<std::string> kOrder = {"coop", "versus", "gauntlet"};
    return kOrder;
}

const std::vector<std::string>& all_mode_order() {
    static const std::vector<std::string> kOrder = {"arcade", "boss_rush", "endless", "coop", "versus", "gauntlet"};
    return kOrder;
}

const ModeConfig& get_mode(std::string_view mode_id) {
    for (const auto& m : modes()) {
        if (m.id == mode_id) {
            return m;
        }
    }
    return modes().front();
}

const std::vector<QualityPreset>& quality_presets() {
    static const std::vector<QualityPreset> kPresets = {
        {"low", "LOW", 60, false, 0.35f, false, false, false, false, false},
        {"medium", "MEDIUM", 60, true, 0.65f, true, false, true, false, true},
        {"high", "HIGH", 50, true, 1.00f, true, true, true, true, true},
        {"ultra", "ULTRA", 40, true, 1.35f, true, true, true, true, true},
    };
    return kPresets;
}

const std::vector<std::string>& quality_order() {
    static const std::vector<std::string> kOrder = {"low", "medium", "high", "ultra"};
    return kOrder;
}

const QualityPreset& get_quality_preset(std::string_view quality_id) {
    for (const auto& q : quality_presets()) {
        if (q.id == quality_id) {
            return q;
        }
    }
    return quality_presets()[2];  // "high"
}

const std::vector<int>& fps_caps() {
    static const std::vector<int> kCaps = {60, 120, 144, 165, 240, 0};
    return kCaps;
}

const std::vector<std::string>& prompt_styles() {
    static const std::vector<std::string> kStyles = {"auto", "xbox", "playstation"};
    return kStyles;
}

std::filesystem::path get_exe_dir() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH]{};
    DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        return std::filesystem::path(buf).parent_path();
    }
#endif
    std::error_code ec;
    return std::filesystem::current_path(ec);
}

std::filesystem::path get_assets_dir() {
    std::error_code ec;
    const auto exe_assets = get_exe_dir() / "assets";
    if (std::filesystem::exists(exe_assets, ec)) {
        return exe_assets;
    }
    const auto cwd = std::filesystem::current_path(ec);
    const auto cwd_assets = cwd / "assets";
    if (std::filesystem::exists(cwd_assets, ec)) {
        return cwd_assets;
    }
    const auto cpp_assets = cwd / "cpp" / "assets";
    if (std::filesystem::exists(cpp_assets, ec)) {
        return cpp_assets;
    }
    return exe_assets;
}

std::filesystem::path get_asset_path(std::string_view relative_path) {
    return get_assets_dir() / std::filesystem::path(relative_path);
}

std::filesystem::path get_fallback_appdata_save_path(std::string_view filename) {
    std::filesystem::path base;
#ifdef _WIN32
    if (const char* local = std::getenv("LOCALAPPDATA"); local && *local) {
        base = std::filesystem::path(local);
    } else if (const char* home = std::getenv("USERPROFILE"); home && *home) {
        base = std::filesystem::path(home);
    }
#else
    if (const char* home = std::getenv("HOME"); home && *home) {
        base = std::filesystem::path(home) / ".local" / "share";
    }
#endif
    if (base.empty()) {
        std::error_code ec;
        base = std::filesystem::current_path(ec);
    }
    return base / "NeonDrift" / std::filesystem::path(filename);
}

std::filesystem::path get_save_dir() {
    const auto exe_dir = get_exe_dir();
    const auto probe = exe_dir / ".nd_write_probe";
    {
        std::ofstream ofs(probe, std::ios::out | std::ios::trunc);
        if (ofs.is_open()) {
            ofs << "ok";
            ofs.close();
            std::error_code ec;
            std::filesystem::remove(probe, ec);
            return exe_dir;
        }
    }
    return get_fallback_appdata_save_path("").parent_path();
}

std::filesystem::path get_save_path(std::string_view filename) {
    return get_save_dir() / std::filesystem::path(filename);
}

}  // namespace nd
