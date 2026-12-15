#include "core/SaveData.hpp"

#include "core/Config.hpp"
#include "core/Math.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace nd {

namespace {

bool is_valid_mode(std::string_view id) {
    for (const auto& m : all_mode_order()) {
        if (m == id) return true;
    }
    return false;
}

bool is_valid_ship(std::string_view id) {
    for (const auto& s : ship_order()) {
        if (s == id) return true;
    }
    return false;
}

bool is_valid_theme(std::string_view id) {
    for (const auto& t : theme_order()) {
        if (t == id) return true;
    }
    return false;
}

bool is_valid_quality(std::string_view id) {
    for (const auto& q : quality_order()) {
        if (q == id) return true;
    }
    return false;
}

bool is_valid_prompt_style(std::string_view id) {
    for (const auto& p : prompt_styles()) {
        if (p == id) return true;
    }
    return false;
}

bool is_valid_fps_cap(int cap) {
    for (int c : fps_caps()) {
        if (c == cap) return true;
    }
    return false;
}

}  // namespace

SaveData::SaveData() {
    for (const auto& m : all_mode_order()) {
        high_scores[m] = 0;
        best_waves[m] = 0;
    }
    unlocked_ships = ship_order();
    for (const auto& meta : nd::meta_upgrades()) {
        meta_upgrades[meta.id] = 0;
    }
}

void SaveData::validate() {
    for (const auto& m : all_mode_order()) {
        auto it_hi = high_scores.find(m);
        high_scores[m] = (it_hi != high_scores.end()) ? std::max(0, it_hi->second) : 0;

        auto it_w = best_waves.find(m);
        best_waves[m] = (it_w != best_waves.end()) ? std::max(0, it_w->second) : 0;
    }

    career_kills = std::max(0, career_kills);
    career_runs = std::max(0, career_runs);

    std::vector<std::string> valid_ships;
    for (const auto& s : unlocked_ships) {
        if (is_valid_ship(s) &&
            std::find(valid_ships.begin(), valid_ships.end(), s) == valid_ships.end()) {
            valid_ships.push_back(s);
        }
    }
    unlocked_ships = valid_ships.empty() ? ship_order() : std::move(valid_ships);

    if (!is_valid_ship(selected_ship)) {
        selected_ship = "interceptor";
    }
    if (!is_valid_theme(selected_theme)) {
        selected_theme = "cyber";
    }
    if (!is_valid_mode(selected_mode)) {
        selected_mode = "arcade";
    }

    sfx_vol = clamp(sfx_vol, 0.0f, 1.0f);
    music_vol = clamp(music_vol, 0.0f, 1.0f);
    shards = std::max(0, shards);

    std::unordered_map<std::string, int> clean_meta;
    for (const auto& m : nd::meta_upgrades()) {
        int val = 0;
        if (auto it = meta_upgrades.find(m.id); it != meta_upgrades.end()) {
            val = it->second;
        }
        clean_meta[m.id] = clamp(val, 0, m.max_rank);
    }
    meta_upgrades = std::move(clean_meta);

    std::vector<std::string> seen_ach;
    for (const auto& aid : achievements) {
        if (find_achievement(aid) != nullptr &&
            std::find(seen_ach.begin(), seen_ach.end(), aid) == seen_ach.end()) {
            seen_ach.push_back(aid);
        }
    }
    achievements = std::move(seen_ach);

    if (!is_valid_quality(quality)) {
        quality = "high";
    }
    if (!is_valid_fps_cap(fps_cap)) {
        fps_cap = 0;
    }
    if (!is_valid_prompt_style(prompt_style)) {
        prompt_style = "auto";
    }
}

int SaveData::get_high_score(std::string_view mode) const {
    const std::string key = mode.empty() ? selected_mode : std::string(mode);
    auto it = high_scores.find(key);
    return (it != high_scores.end()) ? it->second : 0;
}

int SaveData::get_best_wave(std::string_view mode) const {
    const std::string key = mode.empty() ? selected_mode : std::string(mode);
    auto it = best_waves.find(key);
    return (it != best_waves.end()) ? it->second : 0;
}

int SaveData::get_meta_rank(std::string_view upgrade_id) const {
    auto it = meta_upgrades.find(std::string(upgrade_id));
    return (it != meta_upgrades.end()) ? it->second : 0;
}

std::optional<int> SaveData::get_meta_cost(std::string_view upgrade_id) const {
    return get_meta_upgrade_cost(upgrade_id, get_meta_rank(upgrade_id));
}

bool SaveData::has_achievement(std::string_view ach_id) const {
    return std::find(achievements.begin(), achievements.end(), ach_id) != achievements.end();
}

bool SaveData::unlock_achievement(std::string_view ach_id) {
    const auto* meta = find_achievement(ach_id);
    if (!meta || has_achievement(ach_id)) {
        return false;
    }
    achievements.emplace_back(ach_id);
    shards += meta->reward_shards;
    return true;
}

bool SaveData::buy_meta_upgrade(std::string_view upgrade_id, bool auto_save) {
    const auto* meta = find_meta_upgrade(upgrade_id);
    if (!meta) {
        return false;
    }
    const int rank = get_meta_rank(upgrade_id);
    const auto cost = get_meta_upgrade_cost(upgrade_id, rank);
    if (!cost.has_value() || shards < *cost) {
        return false;
    }
    shards -= *cost;
    const int new_rank = rank + 1;
    meta_upgrades[std::string(upgrade_id)] = new_rank;
    if (new_rank >= meta->max_rank) {
        unlock_achievement("armory_max");
    }
    if (auto_save) {
        save();
    }
    return true;
}

bool SaveData::record_run(
    std::string_view mode,
    int score,
    int wave,
    int kills,
    int shards_earned,
    const std::vector<std::string>& new_achievements,
    bool auto_save
) {
    const std::string mode_key = is_valid_mode(mode) ? std::string(mode) : std::string("arcade");
    score = std::max(0, score);
    wave = std::max(0, wave);
    kills = std::max(0, kills);
    shards_earned = std::max(0, shards_earned);

    const bool is_new_hi = score > high_scores[mode_key];
    if (is_new_hi) {
        high_scores[mode_key] = score;
    }
    if (wave > best_waves[mode_key]) {
        best_waves[mode_key] = wave;
    }
    career_kills += kills;
    career_runs += 1;
    shards += shards_earned;
    for (const auto& aid : new_achievements) {
        unlock_achievement(aid);
    }
    if (auto_save) {
        save();
    }
    return is_new_hi;
}

nlohmann::json SaveData::to_json() const {
    return nlohmann::json{
        {"high_scores", high_scores},
        {"best_waves", best_waves},
        {"career_kills", career_kills},
        {"career_runs", career_runs},
        {"unlocked_ships", unlocked_ships},
        {"selected_ship", selected_ship},
        {"selected_theme", selected_theme},
        {"selected_mode", selected_mode},
        {"sfx_vol", sfx_vol},
        {"music_vol", music_vol},
        {"scanlines", scanlines},
        {"screen_shake", screen_shake},
        {"shards", shards},
        {"meta_upgrades", meta_upgrades},
        {"achievements", achievements},
        {"auto_fire", auto_fire},
        {"aim_assist", aim_assist},
        {"screen_flash", screen_flash},
        {"quality", quality},
        {"fps_cap", fps_cap},
        {"vsync", vsync},
        {"gpu_render", gpu_render},
        {"show_fps", show_fps},
        {"telemetry_log", telemetry_log},
        {"prompt_style", prompt_style},
    };
}

void SaveData::from_json(const nlohmann::json& j) {
    if (!j.is_object()) {
        return;
    }
    auto read_int = [&](const char* key, int& dst) {
        if (auto it = j.find(key); it != j.end() && it->is_number_integer()) {
            dst = it->get<int>();
        }
    };
    auto read_float = [&](const char* key, float& dst) {
        if (auto it = j.find(key); it != j.end() && it->is_number()) {
            dst = it->get<float>();
        }
    };
    auto read_bool = [&](const char* key, bool& dst) {
        if (auto it = j.find(key); it != j.end() && it->is_boolean()) {
            dst = it->get<bool>();
        }
    };
    auto read_str = [&](const char* key, std::string& dst) {
        if (auto it = j.find(key); it != j.end() && it->is_string()) {
            dst = it->get<std::string>();
        }
    };
    auto read_str_vec = [&](const char* key, std::vector<std::string>& dst) {
        if (auto it = j.find(key); it != j.end() && it->is_array()) {
            dst.clear();
            for (const auto& elem : *it) {
                if (elem.is_string()) {
                    dst.push_back(elem.get<std::string>());
                }
            }
        }
    };
    auto read_int_map = [&](const char* key, std::unordered_map<std::string, int>& dst) {
        if (auto it = j.find(key); it != j.end() && it->is_object()) {
            for (auto mit = it->begin(); mit != it->end(); ++mit) {
                if (mit.value().is_number_integer()) {
                    dst[mit.key()] = mit.value().get<int>();
                }
            }
        }
    };

    read_int_map("high_scores", high_scores);
    read_int_map("best_waves", best_waves);
    read_int("career_kills", career_kills);
    read_int("career_runs", career_runs);
    read_str_vec("unlocked_ships", unlocked_ships);
    read_str("selected_ship", selected_ship);
    read_str("selected_theme", selected_theme);
    read_str("selected_mode", selected_mode);
    read_float("sfx_vol", sfx_vol);
    read_float("music_vol", music_vol);
    read_bool("scanlines", scanlines);
    read_bool("screen_shake", screen_shake);
    read_int("shards", shards);
    read_int_map("meta_upgrades", meta_upgrades);
    read_str_vec("achievements", achievements);
    read_bool("auto_fire", auto_fire);
    read_bool("aim_assist", aim_assist);
    read_bool("screen_flash", screen_flash);
    read_str("quality", quality);
    read_int("fps_cap", fps_cap);
    read_bool("vsync", vsync);
    read_bool("gpu_render", gpu_render);
    read_bool("show_fps", show_fps);
    read_bool("telemetry_log", telemetry_log);
    read_str("prompt_style", prompt_style);
}

bool SaveData::save(const std::filesystem::path& path) const {
    SaveData copy = *this;
    copy.validate();
    const std::string dump = copy.to_json().dump(2);

    std::vector<std::filesystem::path> candidates;
    if (path.empty()) {
        candidates.push_back(get_save_path(".neon_drift_save.json"));
        candidates.push_back(get_fallback_appdata_save_path(".neon_drift_save.json"));
    } else {
        candidates.push_back(path);
    }

    for (const auto& target : candidates) {
        std::error_code ec;
        if (target.has_parent_path()) {
            std::filesystem::create_directories(target.parent_path(), ec);
        }
        std::ofstream ofs(target, std::ios::out | std::ios::trunc);
        if (ofs.is_open()) {
            ofs << dump;
            ofs.flush();
            if (ofs.good()) {
                return true;
            }
        }
    }
    return false;
}

SaveData SaveData::load(
    const std::filesystem::path& path,
    const std::filesystem::path& legacy_path
) {
    SaveData data;
    bool loaded_json = false;

    std::vector<std::filesystem::path> candidates;
    if (path.empty()) {
        candidates.push_back(get_save_path(".neon_drift_save.json"));
        candidates.push_back(get_fallback_appdata_save_path(".neon_drift_save.json"));
    } else {
        candidates.push_back(path);
    }

    for (const auto& candidate : candidates) {
        std::error_code ec;
        if (!std::filesystem::exists(candidate, ec)) {
            continue;
        }
        try {
            std::ifstream ifs(candidate);
            if (ifs.is_open()) {
                nlohmann::json raw;
                ifs >> raw;
                if (raw.is_object()) {
                    data.from_json(raw);
                    loaded_json = true;
                    break;
                }
            }
        } catch (...) {
            // Ignore malformed JSON and try next candidate or legacy file.
        }
    }

    if (!loaded_json) {
        std::vector<std::filesystem::path> legacy_candidates;
        if (!legacy_path.empty()) {
            legacy_candidates.push_back(legacy_path);
        } else {
            legacy_candidates.push_back(get_save_path(".neon_drift_hi"));
            legacy_candidates.push_back(std::filesystem::path(".neon_drift_hi"));
        }
        for (const auto& lc : legacy_candidates) {
            std::error_code ec;
            if (!std::filesystem::exists(lc, ec)) {
                continue;
            }
            std::ifstream ifs(lc);
            if (ifs.is_open()) {
                int legacy_hi = 0;
                if (ifs >> legacy_hi) {
                    data.high_scores["arcade"] = std::max(data.high_scores["arcade"], std::max(0, legacy_hi));
                    break;
                }
            }
        }
    }

    data.validate();
    return data;
}

}  // namespace nd
