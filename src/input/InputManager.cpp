#include "input/InputManager.hpp"

#include "core/Config.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace nd {

namespace {

std::string to_lower_copy(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

std::string trim_lower(std::string_view sv) {
    size_t start = 0;
    while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start]))) {
        ++start;
    }
    size_t end = sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1]))) {
        --end;
    }
    return to_lower_copy(sv.substr(start, end - start));
}

bool contains_ci(const std::string& haystack, std::string_view needle) {
    return haystack.find(needle) != std::string::npos;
}

float norm_axis(Sint16 v) noexcept {
    if (v >= 0) {
        return static_cast<float>(v) / 32767.0f;
    }
    return std::max(-1.0f, static_cast<float>(v) / 32768.0f);
}

}  // namespace

std::string normalize_prompt_family(std::string_view family) {
    const std::string f = trim_lower(family);
    if (f == "playstation" || f == "ps" || f == "ps4" || f == "ps5" ||
        f == "sony" || f == "dualshock" || f == "dualsense") {
        return "playstation";
    }
    if (f == "keyboard" || f == "kbm" || f == "mk" || f == "mouse" || f == "pc") {
        return "keyboard";
    }
    return "xbox";
}

std::string detect_controller_family(std::string_view name, std::string_view guid) {
    const std::string n = trim_lower(name);
    std::string g;
    g.reserve(guid.size());
    for (char c : guid) {
        if (c != '-') {
            g.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
    }

    // Explicit Xbox / Microsoft identifiers (VID 0x045E / little-endian 5e04)
    if (contains_ci(n, "xbox") || contains_ci(n, "xinput") ||
        contains_ci(n, "360") || contains_ci(n, "microsoft")) {
        return "xbox";
    }
    if (contains_ci(g, "5e04") || contains_ci(g, "045e")) {
        return "xbox";
    }

    // Explicit Sony / PlayStation identifiers & VID (0x054C / little-endian 4c05)
    if (contains_ci(n, "playstation") || contains_ci(n, "dualshock") ||
        contains_ci(n, "dualsense") || contains_ci(n, "ps5") ||
        contains_ci(n, "ps4") || contains_ci(n, "ps3") ||
        contains_ci(n, "sony") || contains_ci(n, "sixaxis")) {
        return "playstation";
    }
    if (contains_ci(g, "4c05") || contains_ci(g, "054c")) {
        return "playstation";
    }

    // Bluetooth DS4 / DualSense often reports as plain "Wireless Controller"
    if (n == "wireless controller" ||
        (contains_ci(n, "wireless controller") && !contains_ci(n, "xbox"))) {
        return "playstation";
    }

    return "xbox";
}

Vec2 apply_radial_deadzone(float raw_x, float raw_y, float deadzone) {
    const Vec2 v{raw_x, raw_y};
    const float mag = v.length();
    if (mag <= deadzone || deadzone >= 0.999f) {
        return {0.0f, 0.0f};
    }
    const float scaled = clamp((mag - deadzone) / (1.0f - deadzone), 0.0f, 1.0f);
    return (v / mag) * scaled;
}

InputManager::~InputManager() {
    shutdown();
}

void InputManager::init() {
    if (initialized_) {
        return;
    }
    initialized_ = true;
    if (SDL_WasInit(SDL_INIT_GAMECONTROLLER) == 0) {
        SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK);
    }
    const int num = SDL_NumJoysticks();
    for (int i = 0; i < num; ++i) {
        if (SDL_IsGameController(i)) {
            open_controller(i);
        }
    }
}

void InputManager::shutdown() {
    for (auto& s : slots_) {
        if (s.controller) {
            SDL_GameControllerClose(s.controller);
            s.controller = nullptr;
        }
        s.joystick = nullptr;
        s.instance_id = -1;
        s.name.clear();
        s.guid.clear();
        s.family = "xbox";
    }
    initialized_ = false;
}

void InputManager::open_controller(int device_index) {
    if (!SDL_IsGameController(device_index)) {
        return;
    }
    SDL_GameController* gc = SDL_GameControllerOpen(device_index);
    if (!gc) {
        return;
    }
    SDL_Joystick* joy = SDL_GameControllerGetJoystick(gc);
    const SDL_JoystickID inst_id = SDL_JoystickInstanceID(joy);
    if (find_slot_by_instance(inst_id) >= 0) {
        SDL_GameControllerClose(gc);
        return;
    }

    for (auto& s : slots_) {
        if (!s.controller) {
            s.controller = gc;
            s.joystick = joy;
            s.instance_id = inst_id;
            const char* cname = SDL_GameControllerName(gc);
            s.name = cname ? cname : "";
            char guid_buf[64]{};
            SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(joy), guid_buf, sizeof(guid_buf));
            s.guid = guid_buf;
            s.family = detect_controller_family(s.name, s.guid);
            s.prev_dash_held = false;
            s.prev_emp_held = false;
            s.dash_pressed = false;
            s.emp_pressed = false;
            return;
        }
    }
    SDL_GameControllerClose(gc);
}

void InputManager::close_controller_by_instance(SDL_JoystickID instance_id) {
    const int idx = find_slot_by_instance(instance_id);
    if (idx < 0) {
        return;
    }
    auto& s = slots_[static_cast<size_t>(idx)];
    if (s.controller) {
        SDL_GameControllerClose(s.controller);
    }
    s = ControllerSlot{};
    if (controller_count() == 0) {
        active_mode_ = InputMode::KeyboardMouse;
    }
}

int InputManager::find_slot_by_instance(SDL_JoystickID instance_id) const {
    for (int i = 0; i < kMaxControllers; ++i) {
        if (slots_[static_cast<size_t>(i)].controller &&
            slots_[static_cast<size_t>(i)].instance_id == instance_id) {
            return i;
        }
    }
    return -1;
}

void InputManager::begin_frame() {
    kbm_dash_pressed_ = false;
    kbm_emp_pressed_ = false;
    for (auto& s : slots_) {
        s.dash_pressed = false;
        s.emp_pressed = false;
    }
}

void InputManager::process_event(
    const SDL_Event& ev,
    float window_w,
    float window_h,
    const Rect& viewport
) {
    switch (ev.type) {
        case SDL_CONTROLLERDEVICEADDED:
            open_controller(ev.cdevice.which);
            break;
        case SDL_CONTROLLERDEVICEREMOVED:
            close_controller_by_instance(ev.cdevice.which);
            break;
        case SDL_KEYDOWN:
        case SDL_MOUSEBUTTONDOWN:
            active_mode_ = InputMode::KeyboardMouse;
            break;
        case SDL_MOUSEMOTION: {
            active_mode_ = InputMode::KeyboardMouse;
            const float vw = (viewport.w > 1.0f) ? viewport.w : std::max(1.0f, window_w);
            const float vh = (viewport.h > 1.0f) ? viewport.h : std::max(1.0f, window_h);
            const float lx = (static_cast<float>(ev.motion.x) - viewport.x) * (static_cast<float>(kScreenW) / vw);
            const float ly = (static_cast<float>(ev.motion.y) - viewport.y) * (static_cast<float>(kScreenH) / vh);
            mouse_logical_pos_.x = clamp(lx, 8.0f, static_cast<float>(kScreenW) - 8.0f);
            mouse_logical_pos_.y = clamp(ly, 8.0f, static_cast<float>(kScreenH) - 8.0f);
            break;
        }
        case SDL_CONTROLLERBUTTONDOWN:
            active_mode_ = InputMode::Gamepad;
            break;
        case SDL_CONTROLLERAXISMOTION: {
            const float val = std::abs(norm_axis(ev.caxis.value));
            if (val > std::max(move_deadzone, aim_deadzone) + 0.08f) {
                active_mode_ = InputMode::Gamepad;
            }
            break;
        }
        default:
            break;
    }
}

void InputManager::update() {
    // 1. Poll keyboard + mouse
    int num_keys = 0;
    const Uint8* keys = SDL_GetKeyboardState(&num_keys);
    auto key_down = [&](SDL_Scancode sc) -> bool {
        return keys != nullptr && static_cast<int>(sc) < num_keys && keys[sc] != 0;
    };

    Vec2 mv{0.0f, 0.0f};
    if (key_down(SDL_SCANCODE_A) || key_down(SDL_SCANCODE_LEFT)) mv.x -= 1.0f;
    if (key_down(SDL_SCANCODE_D) || key_down(SDL_SCANCODE_RIGHT)) mv.x += 1.0f;
    if (key_down(SDL_SCANCODE_W) || key_down(SDL_SCANCODE_UP)) mv.y -= 1.0f;
    if (key_down(SDL_SCANCODE_S) || key_down(SDL_SCANCODE_DOWN)) mv.y += 1.0f;
    if (mv.length_sq() > 1.0f) {
        mv = mv.normalized();
    }
    kbm_move_vec_ = mv;

    const Uint32 mb = SDL_GetMouseState(nullptr, nullptr);
    const bool lmb = (mb & SDL_BUTTON(SDL_BUTTON_LEFT)) != 0;
    const bool rmb = (mb & SDL_BUTTON(SDL_BUTTON_RIGHT)) != 0;

    kbm_fire_held_ = lmb || key_down(SDL_SCANCODE_SPACE);

    const bool shift_now = key_down(SDL_SCANCODE_LSHIFT) || key_down(SDL_SCANCODE_RSHIFT);
    if (shift_now && !prev_kbm_dash_) {
        kbm_dash_pressed_ = true;
    }
    prev_kbm_dash_ = shift_now;

    const bool emp_now = key_down(SDL_SCANCODE_E) || rmb;
    if (emp_now && !prev_kbm_emp_) {
        kbm_emp_pressed_ = true;
    }
    prev_kbm_emp_ = emp_now;

    // 2. Poll connected controllers
    for (auto& s : slots_) {
        if (!s.controller) {
            continue;
        }
        const float lx = norm_axis(SDL_GameControllerGetAxis(s.controller, SDL_CONTROLLER_AXIS_LEFTX));
        const float ly = norm_axis(SDL_GameControllerGetAxis(s.controller, SDL_CONTROLLER_AXIS_LEFTY));
        s.move_vec = apply_radial_deadzone(lx, ly, move_deadzone);

        if (s.move_vec.length_sq() < 1e-4f) {
            Vec2 dpad{0.0f, 0.0f};
            if (SDL_GameControllerGetButton(s.controller, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) dpad.x -= 1.0f;
            if (SDL_GameControllerGetButton(s.controller, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) dpad.x += 1.0f;
            if (SDL_GameControllerGetButton(s.controller, SDL_CONTROLLER_BUTTON_DPAD_UP)) dpad.y -= 1.0f;
            if (SDL_GameControllerGetButton(s.controller, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) dpad.y += 1.0f;
            if (dpad.length_sq() > 1.0f) {
                dpad = dpad.normalized();
            }
            s.move_vec = dpad;
        }

        const float rx = norm_axis(SDL_GameControllerGetAxis(s.controller, SDL_CONTROLLER_AXIS_RIGHTX));
        const float ry = norm_axis(SDL_GameControllerGetAxis(s.controller, SDL_CONTROLLER_AXIS_RIGHTY));
        s.aim_dir = apply_radial_deadzone(rx, ry, aim_deadzone);

        const float rt = norm_axis(SDL_GameControllerGetAxis(s.controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT));
        const float lt = norm_axis(SDL_GameControllerGetAxis(s.controller, SDL_CONTROLLER_AXIS_TRIGGERLEFT));

        const bool rb = SDL_GameControllerGetButton(s.controller, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) != 0;
        const bool lb = SDL_GameControllerGetButton(s.controller, SDL_CONTROLLER_BUTTON_LEFTSHOULDER) != 0;
        const bool btn_a = SDL_GameControllerGetButton(s.controller, SDL_CONTROLLER_BUTTON_A) != 0;
        const bool btn_b = SDL_GameControllerGetButton(s.controller, SDL_CONTROLLER_BUTTON_B) != 0;
        const bool btn_x = SDL_GameControllerGetButton(s.controller, SDL_CONTROLLER_BUTTON_X) != 0;
        const bool btn_y = SDL_GameControllerGetButton(s.controller, SDL_CONTROLLER_BUTTON_Y) != 0;

        s.fire_held = (rt > trigger_threshold) || rb;

        const bool dash_now = (lt > trigger_threshold) || lb || btn_a;
        if (dash_now && !s.prev_dash_held) {
            s.dash_pressed = true;
        }
        s.prev_dash_held = dash_now;

        const bool emp_now_pad = btn_b || btn_x || btn_y;
        if (emp_now_pad && !s.prev_emp_held) {
            s.emp_pressed = true;
        }
        s.prev_emp_held = emp_now_pad;
    }
}

PlayerInput InputManager::get_player_input(int player_index, bool auto_fire, bool aim_assist) const {
    PlayerInput out;
    out.auto_fire = auto_fire;
    out.aim_assist = aim_assist;

    if (player_index == 0) {
        if (active_mode_ == InputMode::Gamepad && has_controller(0)) {
            const auto& s = slots_[0];
            out.is_gamepad = true;
            out.move_vec = s.move_vec;
            out.aim_dir = s.aim_dir;
            out.has_aim_dir = s.aim_dir.length_sq() > 1e-4f;
            out.fire_held = s.fire_held || auto_fire;
            out.dash_pressed = s.dash_pressed;
            out.emp_pressed = s.emp_pressed;
        } else {
            out.is_gamepad = false;
            out.move_vec = kbm_move_vec_;
            out.aim_pos = mouse_logical_pos_;
            out.has_aim_pos = true;
            out.fire_held = kbm_fire_held_ || auto_fire;
            out.dash_pressed = kbm_dash_pressed_;
            out.emp_pressed = kbm_emp_pressed_;
        }
        return out;
    }

    // Secondary local player (e.g. slot 1 controller)
    if (player_index > 0 && player_index < kMaxControllers && has_controller(player_index)) {
        const auto& s = slots_[static_cast<size_t>(player_index)];
        out.is_gamepad = true;
        out.move_vec = s.move_vec;
        out.aim_dir = s.aim_dir;
        out.has_aim_dir = s.aim_dir.length_sq() > 1e-4f;
        out.fire_held = s.fire_held || auto_fire;
        out.dash_pressed = s.dash_pressed;
        out.emp_pressed = s.emp_pressed;
    }
    return out;
}

int InputManager::controller_count() const noexcept {
    int count = 0;
    for (const auto& s : slots_) {
        if (s.controller) {
            ++count;
        }
    }
    return count;
}

bool InputManager::has_controller(int slot) const noexcept {
    return slot >= 0 && slot < kMaxControllers && slots_[static_cast<size_t>(slot)].controller != nullptr;
}

std::string InputManager::controller_name(int slot) const {
    if (!has_controller(slot)) return "";
    return slots_[static_cast<size_t>(slot)].name;
}

std::string InputManager::controller_guid(int slot) const {
    if (!has_controller(slot)) return "";
    return slots_[static_cast<size_t>(slot)].guid;
}

std::string InputManager::controller_family(int slot) const {
    if (!has_controller(slot)) return "xbox";
    return slots_[static_cast<size_t>(slot)].family;
}

std::string InputManager::resolved_gamepad_family(std::string_view prompt_style_pref, int slot) const {
    if (prompt_style_pref == "xbox" || prompt_style_pref == "playstation") {
        return std::string(prompt_style_pref);
    }
    return controller_family(slot);
}

std::string InputManager::resolved_prompt_family(std::string_view prompt_style_pref, int slot) const {
    if (prompt_style_pref == "xbox" || prompt_style_pref == "playstation") {
        return std::string(prompt_style_pref);
    }
    if (active_mode_ == InputMode::KeyboardMouse) {
        return "keyboard";
    }
    return controller_family(slot);
}

}  // namespace nd
