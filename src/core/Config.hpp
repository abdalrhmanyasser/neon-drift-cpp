#pragma once

#include "core/Math.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nd {

inline constexpr int kScreenW = 1200;
inline constexpr int kScreenH = 800;
inline constexpr int kTargetFps = 60;
inline constexpr int W = kScreenW;
inline constexpr int H = kScreenH;
inline constexpr const char* kTitle = "NEON DRIFT";

struct Theme {
    std::string id;
    std::string name;
    Color3 void_col;
    Color3 grid;
    Color3 grid_bright;
    Color3 primary;
    Color3 secondary;
    Color3 accent;
    Color3 danger;
    Color3 white;
    Color3 dim;

    const Color3& color_by_key(std::string_view key) const noexcept;
};

struct ShipConfig {
    std::string id;
    std::string name;
    std::string tagline;
    std::string color_key;
    float speed = 310.0f;
    float fire_rate = 7.0f;
    int lives = 3;
    int shield_max = 2;
    int dash_charges = 2;
    float dash_cd = 1.10f;
    int emp_charges = 2;
    float bullet_speed = 650.0f;
    float damage = 1.0f;
    float spread = 0.06f;
    int pellets = 1;
    int pierce = 0;
    float radius = 13.0f;
    std::vector<Vec2> shape;
};

struct UpgradeConfig {
    std::string id;
    std::string name;
    std::string desc;
    Color3 color;
    int max_stacks = 4;
    std::string category;
};

struct SynergyConfig {
    std::string id;
    std::string name;
    std::string parent_a;
    std::string parent_b;
    std::string desc;
    Color3 color;
};

struct MetaUpgradeConfig {
    std::string id;
    std::string name;
    std::string desc;
    int max_rank = 5;
    int base_cost = 20;
    int cost_step = 15;
    Color3 color;
};

struct AchievementConfig {
    std::string id;
    std::string name;
    std::string desc;
    int reward_shards = 10;
    Color3 color;
};

struct ModeConfig {
    std::string id;
    std::string name;
    std::string desc;
    std::string color_key;
    int boss_interval = 5;
    bool is_multiplayer = false;
};

struct QualityPreset {
    std::string id;
    std::string name;
    int grid_spacing = 50;
    bool warp_grid = true;
    float particle_scale = 1.0f;
    bool glow_enabled = true;
    bool nebula_enabled = true;
    bool vignette = true;
    bool scanlines = true;
    bool afterimages = true;
};

const std::vector<Theme>& themes();
const std::vector<std::string>& theme_order();
const Theme& get_theme(std::string_view theme_id);

const std::vector<ShipConfig>& ships();
const std::vector<std::string>& ship_order();
const ShipConfig& get_ship(std::string_view ship_id);

const std::vector<UpgradeConfig>& upgrades();
const UpgradeConfig* find_upgrade(std::string_view upgrade_id);

const std::vector<SynergyConfig>& synergies();
const SynergyConfig* find_synergy(std::string_view synergy_id);

const std::vector<MetaUpgradeConfig>& meta_upgrades();
const MetaUpgradeConfig* find_meta_upgrade(std::string_view upgrade_id);
std::optional<int> get_meta_upgrade_cost(std::string_view upgrade_id, int current_rank);

const std::vector<AchievementConfig>& achievements();
const AchievementConfig* find_achievement(std::string_view ach_id);

const std::vector<ModeConfig>& modes();
const std::vector<std::string>& mode_order();
const std::vector<std::string>& multi_mode_order();
const std::vector<std::string>& all_mode_order();
const ModeConfig& get_mode(std::string_view mode_id);

const std::vector<QualityPreset>& quality_presets();
const std::vector<std::string>& quality_order();
const QualityPreset& get_quality_preset(std::string_view quality_id);

const std::vector<int>& fps_caps();
const std::vector<std::string>& prompt_styles();

// Path resolution helpers (exe-relative with %LOCALAPPDATA%\NeonDrift fallback)
std::filesystem::path get_exe_dir();
std::filesystem::path get_assets_dir();
std::filesystem::path get_asset_path(std::string_view relative_path);
std::filesystem::path get_save_dir();
std::filesystem::path get_save_path(std::string_view filename = ".neon_drift_save.json");
std::filesystem::path get_fallback_appdata_save_path(std::string_view filename = ".neon_drift_save.json");

}  // namespace nd
