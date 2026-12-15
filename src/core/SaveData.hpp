#pragma once

#include <nlohmann/json.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace nd {

struct SaveData {
    std::unordered_map<std::string, int> high_scores;
    std::unordered_map<std::string, int> best_waves;
    int career_kills = 0;
    int career_runs = 0;
    std::vector<std::string> unlocked_ships;
    std::string selected_ship = "interceptor";
    std::string selected_theme = "cyber";
    std::string selected_mode = "arcade";
    float sfx_vol = 0.75f;
    float music_vol = 0.50f;
    bool scanlines = true;
    bool screen_shake = true;
    int shards = 0;
    std::unordered_map<std::string, int> meta_upgrades;
    std::vector<std::string> achievements;
    bool auto_fire = false;
    bool aim_assist = true;
    bool screen_flash = true;
    std::string quality = "high";
    int fps_cap = 0;
    bool vsync = false;
    bool gpu_render = true;
    bool show_fps = true;
    bool telemetry_log = true;
    std::string prompt_style = "auto";

    SaveData();

    void validate();

    int get_high_score(std::string_view mode = "") const;
    int get_best_wave(std::string_view mode = "") const;
    int get_meta_rank(std::string_view upgrade_id) const;
    std::optional<int> get_meta_cost(std::string_view upgrade_id) const;

    bool has_achievement(std::string_view ach_id) const;
    bool unlock_achievement(std::string_view ach_id);
    bool buy_meta_upgrade(std::string_view upgrade_id, bool auto_save = true);
    bool record_run(
        std::string_view mode,
        int score,
        int wave,
        int kills,
        int shards_earned = 0,
        const std::vector<std::string>& new_achievements = {},
        bool auto_save = true
    );

    nlohmann::json to_json() const;
    void from_json(const nlohmann::json& j);

    bool save(const std::filesystem::path& path = {}) const;
    static SaveData load(
        const std::filesystem::path& path = {},
        const std::filesystem::path& legacy_path = {}
    );
};

}  // namespace nd
