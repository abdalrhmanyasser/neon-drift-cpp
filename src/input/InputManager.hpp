#pragma once

#include "core/Math.hpp"

#include <SDL.h>

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace nd {

enum class InputMode {
    KeyboardMouse,
    Gamepad,
};

struct PlayerInput {
    Vec2 move_vec{0.0f, 0.0f};
    Vec2 aim_dir{0.0f, 0.0f};
    Vec2 aim_pos{600.0f, 400.0f};
    bool has_aim_dir = false;
    bool has_aim_pos = false;
    bool fire_held = false;
    bool dash_pressed = false;
    bool emp_pressed = false;
    bool is_gamepad = false;
    bool auto_fire = false;
    bool aim_assist = true;
};

// Pure helpers (usable in headless unit tests without SDL video/controller init)
std::string normalize_prompt_family(std::string_view family);
std::string detect_controller_family(std::string_view name, std::string_view guid);
Vec2 apply_radial_deadzone(float raw_x, float raw_y, float deadzone);

class InputManager {
public:
    static constexpr int kMaxControllers = 4;

    InputManager() = default;
    ~InputManager();

    InputManager(const InputManager&) = delete;
    InputManager& operator=(const InputManager&) = delete;

    void init();
    void shutdown();

    void begin_frame();
    void process_event(
        const SDL_Event& ev,
        float window_w = 1200.0f,
        float window_h = 800.0f,
        const Rect& viewport = {0.0f, 0.0f, 1200.0f, 800.0f}
    );
    void update();

    PlayerInput get_player_input(
        int player_index = 0,
        bool auto_fire = false,
        bool aim_assist = true
    ) const;

    InputMode active_mode() const noexcept { return active_mode_; }
    bool is_gamepad_active() const noexcept { return active_mode_ == InputMode::Gamepad; }

    int controller_count() const noexcept;
    bool has_controller(int slot = 0) const noexcept;
    std::string controller_name(int slot = 0) const;
    std::string controller_guid(int slot = 0) const;
    std::string controller_family(int slot = 0) const;  // "xbox" or "playstation"

    // Returns "keyboard", "xbox", or "playstation"
    std::string resolved_prompt_family(std::string_view prompt_style_pref = "auto", int slot = 0) const;
    // Returns "xbox" or "playstation" (for controller-specific screens)
    std::string resolved_gamepad_family(std::string_view prompt_style_pref = "auto", int slot = 0) const;

    float move_deadzone = 0.18f;
    float aim_deadzone = 0.22f;
    float trigger_threshold = 0.25f;

private:
    struct ControllerSlot {
        SDL_GameController* controller = nullptr;
        SDL_Joystick* joystick = nullptr;
        SDL_JoystickID instance_id = -1;
        std::string name;
        std::string guid;
        std::string family = "xbox";

        Vec2 move_vec{0.0f, 0.0f};
        Vec2 aim_dir{0.0f, 0.0f};
        bool fire_held = false;
        bool prev_dash_held = false;
        bool prev_emp_held = false;
        bool dash_pressed = false;
        bool emp_pressed = false;
    };

    void open_controller(int device_index);
    void close_controller_by_instance(SDL_JoystickID instance_id);
    int find_slot_by_instance(SDL_JoystickID instance_id) const;

    std::array<ControllerSlot, kMaxControllers> slots_{};
    InputMode active_mode_ = InputMode::KeyboardMouse;

    Vec2 mouse_logical_pos_{600.0f, 400.0f};
    bool prev_kbm_dash_ = false;
    bool prev_kbm_emp_ = false;
    bool kbm_dash_pressed_ = false;
    bool kbm_emp_pressed_ = false;
    bool kbm_fire_held_ = false;
    Vec2 kbm_move_vec_{0.0f, 0.0f};
    bool initialized_ = false;
};

}  // namespace nd
