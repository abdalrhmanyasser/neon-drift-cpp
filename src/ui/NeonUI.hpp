#pragma once

#include "core/Config.hpp"
#include "core/Math.hpp"
#include "core/SaveData.hpp"
#include "net/LanDiscovery.hpp"
#include "ui/FontAtlas.hpp"

#include <SDL.h>

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nd {
class SynthEngine;
class PromptAtlas;
}

namespace nd::gfx {
class RendererGL;
}

namespace nd::ui {

enum class UIActionKind : uint8_t {
    None = 0,
    // Menu
    ModeChanged,
    ShipChanged,
    ThemeChanged,
    Launch,
    OpenLobby,
    OpenArmory,
    OpenCodex,
    OpenSettings,
    // Lobby
    LobbyBack,
    LobbyStartLocal2P,
    LobbyStartAiAlly,
    LobbyHostToggle,
    LobbyJoinRoom,
    LobbyJoinDirect,
    LobbyStartP2P,
    // Upgrade
    PickUpgrade0,
    PickUpgrade1,
    PickUpgrade2,
    // Pause / Settings / Overlays
    Resume,
    OpenBuildTree,
    CloseOverlay,
    Restart,
    QuitToMenu,
    // Armory
    BuyMetaUpgrade,
    // GameOver
    Retry,
    // Input / Global
    SaveDirty,
};

struct UIAction {
    UIActionKind kind = UIActionKind::None;
    std::string arg;
    int index = -1;
};

struct LobbyState {
    std::string mode = "coop";
    std::string p1_ship = "interceptor";
    std::string p2_ship = "phantom";
    std::string room_name = "NEON SECTOR 1";
    std::string direct_ip = "127.0.0.1";
    std::string active_input; // "", "room_name", "direct_ip"
    bool hosting = false;
    bool client_connected = false;
    std::string status = "Choose mode & Local 2P, AI Wingman, or LAN P2P";
    int selected_room_idx = 0;
};

struct HudView {
    int score = 0;
    int wave = 1;
    int level = 1;
    float xp = 0.0f;
    float xp_next = 100.0f;
    int combo = 1;
    float combo_timer = 0.0f;
    float combo_max_time = 4.0f;
    int graze_count = 0;
    int shards_earned = 0;
    int kills = 0;

    std::string mode_id = "arcade";
    std::string ship_id = "interceptor";
    int lives = 3;
    int max_lives = 3;
    int shield = 2;
    int shield_max = 2;
    float shield_regen_progress = 0.0f;
    int dash_charges = 2;
    int dash_max_charges = 2;
    float dash_cd_progress = 1.0f;
    int emp_charges = 2;
    int emp_max_charges = 2;

    bool has_boss = false;
    std::string boss_name;
    float boss_hp = 0.0f;
    float boss_max_hp = 1.0f;
    int boss_phase = 1;
    int boss_max_phases = 3;
    Color3 boss_color{255, 80, 180};

    std::string banner_text;
    float banner_timer = 0.0f;
    float banner_duration = 2.4f;

    std::vector<std::pair<std::string, int>> upgrades;
    std::vector<std::string> synergies;
    std::vector<std::pair<std::string, float>> powerup_timers;
    std::vector<std::string> upgrade_choices;

    struct PlayerStrip {
        std::string ship_id = "phantom";
        int lives = 3;
        int max_lives = 3;
        int shield = 2;
        int shield_max = 2;
        bool alive = true;
        float respawn_t = 0.0f;
        int score = 0;
        int ko_score = 0;
        Color3 color{255, 45, 165};
    };
    std::optional<PlayerStrip> p2;

    bool is_versus = false;
    int p1_ko = 0;
    int p2_ko = 0;
    int versus_target_ko = 5;
    float versus_timer = 90.0f;

    bool has_gauntlet = false;
    int gauntlet_sector = 1;
    std::string gauntlet_name;
    std::string gauntlet_objective;
    float gauntlet_progress = 0.0f;
    bool gauntlet_portal_active = false;

    bool dying = false;
    float dying_t = 0.0f;
    bool victory = false;

    // Live ship telemetry (from CombatWorld::get_computed_stats)
    float stat_speed = 310.0f;
    float stat_fire_rate = 10.0f;
    float stat_damage = 1.0f;
    int stat_pellets = 1;
    int stat_pierce = 0;
    int stat_ricochet = 0;
    float stat_dash_cd = 1.1f;
    int stat_magnet_radius = 125;
    int stat_emp_radius = 440;
    float stat_shield_regen = 6.5f;
};

/// Arcade neon UI renderer and input handler for NEON DRIFT (1200x800 logical).
class NeonUI {
public:
    NeonUI() = default;
    ~NeonUI() = default;

    void init(gfx::RendererGL* renderer, PromptAtlas* prompts = nullptr, SynthEngine* audio = nullptr);
    void shutdown(gfx::RendererGL* renderer);

    void set_audio(SynthEngine* audio) { audio_ = audio; }
    void set_prompts(PromptAtlas* prompts) { prompts_ = prompts; }
    void set_gamepad_info(bool connected, std::string_view name = "", std::string_view family = "xbox");

    void reset_run_anim();
    void update(float dt);

    LobbyState& lobby_state() { return lobby_; }
    const LobbyState& lobby_state() const { return lobby_; }

    const FontAtlas& font() const { return font_; }

    // ---------- Rendering ----------
    void draw_menu(gfx::RendererGL& r, const SaveData& save, const Theme& theme, Vec2 mouse_pos);
    void draw_lobby(gfx::RendererGL& r, const SaveData& save, const Theme& theme,
                    const std::vector<net::DiscoveredRoom>& rooms, Vec2 mouse_pos);
    void draw_hud(gfx::RendererGL& r, const HudView& world, const SaveData* save, const Theme& theme,
                  bool auto_fire, float fps, float gpu_ms, std::string_view backend_name);
    void draw_upgrade_modal(gfx::RendererGL& r, const HudView& world, const Theme& theme, Vec2 mouse_pos);
    void draw_build_tree(gfx::RendererGL& r, const HudView& world, const Theme& theme, Vec2 mouse_pos);
    void draw_armory(gfx::RendererGL& r, const SaveData& save, const Theme& theme, Vec2 mouse_pos);
    void draw_codex(gfx::RendererGL& r, const Theme& theme, Vec2 mouse_pos);
    void draw_pause(gfx::RendererGL& r, const SaveData& save, const Theme& theme, Vec2 mouse_pos);
    void draw_settings(gfx::RendererGL& r, const SaveData& save, const Theme& theme, Vec2 mouse_pos);
    void draw_gameover(gfx::RendererGL& r, const HudView& world, const SaveData& save, const Theme& theme,
                       bool is_new_high, const std::vector<std::string>& newly_unlocked, Vec2 mouse_pos);
    void draw_telemetry_overlay(gfx::RendererGL& r, std::string_view summary, const Theme& theme) const;

    // ---------- Event Handling ----------
    UIAction handle_menu_event(const SDL_Event& ev, SaveData& save, Vec2 logical_mouse);
    UIAction handle_lobby_event(const SDL_Event& ev, const std::vector<net::DiscoveredRoom>& rooms, Vec2 logical_mouse);
    UIAction handle_upgrade_event(const SDL_Event& ev, const HudView& world, Vec2 logical_mouse);
    UIAction handle_build_tree_event(const SDL_Event& ev, Vec2 logical_mouse);
    UIAction handle_armory_event(const SDL_Event& ev, SaveData& save, Vec2 logical_mouse);
    UIAction handle_codex_event(const SDL_Event& ev, Vec2 logical_mouse);
    UIAction handle_pause_event(const SDL_Event& ev, Vec2 logical_mouse);
    UIAction handle_settings_event(const SDL_Event& ev, SaveData& save, Vec2 logical_mouse);
    UIAction handle_gameover_event(const SDL_Event& ev, Vec2 logical_mouse);

private:
    struct HitItem {
        std::string id;
        Rect rect;
    };

    void play_sfx(std::string_view name, float volume = 1.0f);
    std::string prompt_family(const SaveData* save) const;
    bool show_pad_prompts(const SaveData* save) const;

    std::string update_hover(const std::vector<HitItem>& items, Vec2 mouse_pos, const std::string& scope);
    void draw_panel(gfx::RendererGL& r, Rect rect, Color3 fill, Color3 border,
                    float alpha = 210.0f, float border_w = 1.5f, bool glow = false) const;
    void draw_button(gfx::RendererGL& r, Rect rect, std::string_view label, Color3 col, const Theme& theme,
                     bool hovered, bool active = false, bool focused = false, float font_size = 18.0f,
                     std::string_view prompt_token = "", std::string_view prompt_fam = "keyboard",
                     float prompt_size = 20.0f) const;
    void draw_stat_bar(gfx::RendererGL& r, float x, float y, float w, float h,
                       std::string_view label, float ratio, Color3 col, const Theme& theme) const;
    void draw_prompt_icon(gfx::RendererGL& r, std::string_view family, std::string_view token,
                          Vec2 center, float target_h, float alpha = 255.0f) const;
    void draw_inline_prompts(gfx::RendererGL& r,
                             const std::vector<std::pair<std::string, std::string>>& items,
                             Vec2 center, std::string_view family, float icon_h, float font_sz,
                             Color3 color) const;

    static std::vector<Vec2> rotate_poly(const std::vector<Vec2>& pts, Vec2 center, float angle, float scale);
    static Color3 lerp_c(Color3 a, Color3 b, float t);
    static Color3 scale_c(Color3 c, float f);

    FontAtlas font_;
    PromptAtlas* prompts_ = nullptr;
    SynthEngine* audio_ = nullptr;

    bool gamepad_connected_ = false;
    std::string gamepad_name_;
    std::string gamepad_family_ = "xbox";

    std::unordered_map<std::string, std::string> hovered_by_scope_;
    std::unordered_map<std::string, int> focus_idx_;
    std::string dragging_slider_;

    LobbyState lobby_{};

    float t_ = 0.0f;
    float last_dt_ = 1.0f / 60.0f;
    float disp_score_ = 0.0f;
    float disp_boss_hp_ = 1.0f;
    std::string last_boss_name_;
    float combo_pulse_ = 0.0f;
    int last_combo_ = 1;
};

} // namespace nd::ui
