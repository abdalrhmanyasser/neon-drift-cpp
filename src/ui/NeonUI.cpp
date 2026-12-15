#include "ui/NeonUI.hpp"

#include "audio/SynthEngine.hpp"
#include "gfx/RendererGL.hpp"
#include "input/InputManager.hpp"
#include "input/PromptAtlas.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace nd::ui {

namespace {

constexpr Color3 kGoodEmerald{70, 255, 165};
constexpr Color3 kGoodGold{255, 225, 75};
constexpr Color3 kDarkBg{10, 12, 26};

std::string fmt_int(int v) {
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%d", v);
    std::string s(buf);
    int n = static_cast<int>(s.size());
    int start = (v < 0) ? 1 : 0;
    for (int i = n - 3; i > start; i -= 3) {
        s.insert(static_cast<size_t>(i), ",");
    }
    return s;
}

std::string upper_copy(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return out;
}

struct MenuLayout {
    std::vector<std::pair<std::string, Rect>> modes;
    std::vector<std::pair<std::string, Rect>> ships;
    std::vector<std::pair<std::string, Rect>> themes;
    Rect launch{210.0f, 646.0f, 196.0f, 52.0f};
    Rect lobby{420.0f, 646.0f, 168.0f, 52.0f};
    Rect armory{602.0f, 646.0f, 134.0f, 52.0f};
    Rect codex{750.0f, 646.0f, 124.0f, 52.0f};
    Rect settings{888.0f, 646.0f, 138.0f, 52.0f};
};

MenuLayout build_menu_layout() {
    MenuLayout L;
    const auto& m_order = mode_order();
    const float mw = 172.0f, mgap = 16.0f;
    const float m_total = m_order.size() * mw + (m_order.size() > 1 ? (m_order.size() - 1) * mgap : 0.0f);
    float mx = (static_cast<float>(W) - m_total) * 0.5f;
    for (const auto& mid : m_order) {
        L.modes.push_back({mid, Rect{mx, 180.0f, mw, 42.0f}});
        mx += mw + mgap;
    }

    const auto& s_order = ship_order();
    const float sw = 326.0f, sgap = 26.0f;
    const float s_total = s_order.size() * sw + (s_order.size() > 1 ? (s_order.size() - 1) * sgap : 0.0f);
    float sx = (static_cast<float>(W) - s_total) * 0.5f;
    for (const auto& sid : s_order) {
        L.ships.push_back({sid, Rect{sx, 274.0f, sw, 276.0f}});
        sx += sw + sgap;
    }

    const auto& t_order = theme_order();
    const float tw = 164.0f, tgap = 14.0f;
    const float t_total = t_order.size() * tw + (t_order.size() > 1 ? (t_order.size() - 1) * tgap : 0.0f);
    float tx = (static_cast<float>(W) - t_total) * 0.5f + 40.0f;
    for (const auto& tid : t_order) {
        L.themes.push_back({tid, Rect{tx, 574.0f, tw, 36.0f}});
        tx += tw + tgap;
    }
    return L;
}

} // namespace

void NeonUI::init(gfx::RendererGL* renderer, PromptAtlas* prompts, SynthEngine* audio) {
    prompts_ = prompts;
    audio_ = audio;
    font_.init(renderer, 36.0f);
    focus_idx_["menu"] = 0;
    focus_idx_["upgrade"] = 0;
    focus_idx_["pause"] = 0;
    focus_idx_["settings"] = 0;
    focus_idx_["armory"] = 0;
    focus_idx_["lobby"] = 0;
    focus_idx_["gameover"] = 0;
}

void NeonUI::shutdown(gfx::RendererGL* renderer) {
    font_.shutdown(renderer);
}

void NeonUI::set_gamepad_info(bool connected, std::string_view name, std::string_view family) {
    gamepad_connected_ = connected;
    gamepad_name_ = std::string(name);
    gamepad_family_ = normalize_prompt_family(family);
}

void NeonUI::reset_run_anim() {
    disp_score_ = 0.0f;
    disp_boss_hp_ = 1.0f;
    last_boss_name_.clear();
    combo_pulse_ = 0.0f;
    last_combo_ = 1;
}

void NeonUI::update(float dt) {
    dt = std::max(0.0f, dt);
    last_dt_ = dt;
    t_ += dt;
    if (combo_pulse_ > 0.0f) {
        combo_pulse_ = std::max(0.0f, combo_pulse_ - dt * 3.5f);
    }
}

void NeonUI::play_sfx(std::string_view name, float volume) {
    if (audio_ != nullptr) {
        audio_->play(name, volume);
    }
}

std::string NeonUI::prompt_family(const SaveData* save) const {
    if (save != nullptr && (save->prompt_style == "xbox" || save->prompt_style == "playstation")) {
        return save->prompt_style;
    }
    return gamepad_family_;
}

bool NeonUI::show_pad_prompts(const SaveData* save) const {
    if (gamepad_connected_) return true;
    if (save != nullptr && save->prompt_style != "auto") return true;
    return false;
}

Color3 NeonUI::lerp_c(Color3 a, Color3 b, float t) {
    return nd::lerp(a, b, nd::clamp(t, 0.0f, 1.0f));
}

Color3 NeonUI::scale_c(Color3 c, float f) {
    return Color3{
        static_cast<uint8_t>(nd::clamp(c.r * f, 0.0f, 255.0f)),
        static_cast<uint8_t>(nd::clamp(c.g * f, 0.0f, 255.0f)),
        static_cast<uint8_t>(nd::clamp(c.b * f, 0.0f, 255.0f))
    };
}

std::vector<Vec2> NeonUI::rotate_poly(const std::vector<Vec2>& pts, Vec2 center, float angle, float scale) {
    std::vector<Vec2> out;
    out.reserve(pts.size());
    const float ca = std::cos(angle);
    const float sa = std::sin(angle);
    for (const Vec2& p : pts) {
        out.push_back(Vec2{
            center.x + (p.x * ca - p.y * sa) * scale,
            center.y + (p.x * sa + p.y * ca) * scale
        });
    }
    return out;
}

std::string NeonUI::update_hover(const std::vector<HitItem>& items, Vec2 mouse_pos, const std::string& scope) {
    std::string hit;
    for (const auto& item : items) {
        if (item.rect.contains(mouse_pos)) {
            hit = item.id;
            break;
        }
    }
    auto& prev = hovered_by_scope_[scope];
    if (!hit.empty() && hit != prev) {
        play_sfx("ui_hover", 0.55f);
    }
    prev = hit;
    return hit;
}

void NeonUI::draw_panel(gfx::RendererGL& r, Rect rect, Color3 fill, Color3 border,
                        float alpha, float border_w, bool glow) const {
    r.fill_rect(rect, fill, alpha);
    if (glow) {
        r.draw_rect(Rect{rect.x - 1.5f, rect.y - 1.5f, rect.w + 3.0f, rect.h + 3.0f},
                    border, border_w + 1.0f, alpha * 0.35f, true, 1.25f);
    }
    r.draw_rect(rect, border, border_w, std::min(255.0f, alpha + 35.0f), false, glow ? 1.15f : 1.0f);
}

void NeonUI::draw_prompt_icon(gfx::RendererGL& r, std::string_view family, std::string_view token,
                              Vec2 center, float target_h, float alpha) const {
    if (prompts_ == nullptr) return;
    auto icon = prompts_->get_icon(family, token);
    if (!icon.has_value() || !icon->has_gl_texture()) return;
    const float w = static_cast<float>(icon->scaled_width(static_cast<int>(target_h)));
    const Rect dst{center.x - w * 0.5f, center.y - target_h * 0.5f, w, target_h};
    const Rect uv{icon->uv_min.x, icon->uv_min.y,
                  icon->uv_max.x - icon->uv_min.x, icon->uv_max.y - icon->uv_min.y};
    r.draw_textured_quad(icon->texture_id, dst, uv, Color3{255, 255, 255}, alpha);
}

void NeonUI::draw_inline_prompts(gfx::RendererGL& r,
                                 const std::vector<std::pair<std::string, std::string>>& items,
                                 Vec2 center, std::string_view family, float icon_h, float font_sz,
                                 Color3 color) const {
    float total_w = 0.0f;
    struct Entry {
        float icon_w = 0.0f;
        float txt_w = 0.0f;
        std::string token;
        std::string label;
    };
    std::vector<Entry> entries;
    entries.reserve(items.size());
    for (size_t i = 0; i < items.size(); ++i) {
        Entry e;
        e.token = items[i].first;
        e.label = items[i].second;
        if (prompts_ != nullptr) {
            if (auto ic = prompts_->get_icon(family, e.token)) {
                e.icon_w = static_cast<float>(ic->scaled_width(static_cast<int>(icon_h)));
            }
        }
        e.txt_w = font_.measure_text(e.label, font_sz).x;
        total_w += (e.icon_w > 0.0f ? e.icon_w + 6.0f : 0.0f) + e.txt_w;
        if (i + 1 < items.size()) total_w += 22.0f;
        entries.push_back(std::move(e));
    }

    float x = center.x - total_w * 0.5f;
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        if (e.icon_w > 0.0f) {
            draw_prompt_icon(r, family, e.token, Vec2{x + e.icon_w * 0.5f, center.y}, icon_h, 240.0f);
            x += e.icon_w + 6.0f;
        }
        font_.draw_text(r, e.label, font_sz, color, Vec2{x, center.y}, TextAnchor::MidLeft, 245.0f, true);
        x += e.txt_w + 22.0f;
    }
}

void NeonUI::draw_button(gfx::RendererGL& r, Rect rect, std::string_view label, Color3 col, const Theme& theme,
                         bool hovered, bool active, bool focused, float font_size,
                         std::string_view prompt_token, std::string_view prompt_fam,
                         float prompt_size) const {
    const Color3 fill = active ? lerp_c(theme.void_col, col, 0.25f)
                               : (hovered || focused ? lerp_c(theme.void_col, col, 0.14f) : kDarkBg);
    const Color3 border = (active || hovered || focused) ? col : theme.grid_bright;
    draw_panel(r, rect, fill, border, active ? 235.0f : 210.0f, (active || hovered || focused) ? 2.0f : 1.0f,
               active || hovered || focused);

    Vec2 text_pos = rect.center();
    if (!prompt_token.empty() && prompts_ != nullptr && prompts_->has_icon(prompt_fam, prompt_token)) {
        auto ic = prompts_->get_icon(prompt_fam, prompt_token);
        const float iw = static_cast<float>(ic->scaled_width(static_cast<int>(prompt_size)));
        draw_prompt_icon(r, prompt_fam, prompt_token, Vec2{rect.x + 18.0f + iw * 0.5f, rect.center().y}, prompt_size);
        text_pos.x += iw * 0.45f;
    }
    const Color3 txt_col = (active || hovered || focused) ? theme.white : col;
    font_.draw_text(r, label, font_size, txt_col, text_pos, TextAnchor::Center, 255.0f, true, active, col);
}

void NeonUI::draw_stat_bar(gfx::RendererGL& r, float x, float y, float w, float h,
                           std::string_view label, float ratio, Color3 col, const Theme& theme) const {
    font_.draw_text(r, label, 12.0f, theme.dim, Vec2{x, y + h * 0.5f}, TextAnchor::MidLeft);
    const float bx = x + 46.0f;
    const float bw = std::max(20.0f, w - 46.0f);
    r.fill_rect(Rect{bx, y, bw, h}, lerp_c(theme.void_col, theme.grid, 0.8f), 220.0f);
    const float fw = bw * nd::clamp(ratio, 0.0f, 1.0f);
    if (fw > 1.0f) {
        r.fill_rect(Rect{bx, y, fw, h}, col, 245.0f, false, 1.15f);
    }
    r.draw_rect(Rect{bx, y, bw, h}, theme.grid_bright, 1.0f, 180.0f);
}

// ===========================================================================
// 1. TITLE HANGAR
// ===========================================================================
void NeonUI::draw_menu(gfx::RendererGL& r, const SaveData& save, const Theme& theme, Vec2 mouse_pos) {
    const MenuLayout L = build_menu_layout();
    std::vector<HitItem> hits;
    hits.push_back({"launch", L.launch});
    hits.push_back({"lobby", L.lobby});
    hits.push_back({"armory", L.armory});
    hits.push_back({"codex", L.codex});
    hits.push_back({"settings", L.settings});
    for (const auto& [mid, rect] : L.modes) hits.push_back({"mode:" + mid, rect});
    for (const auto& [sid, rect] : L.ships) hits.push_back({"ship:" + sid, rect});
    for (const auto& [tid, rect] : L.themes) hits.push_back({"theme:" + tid, rect});
    const std::string hov = update_hover(hits, mouse_pos, "menu");

    const std::string fam = prompt_family(&save);
    const bool show_pad = show_pad_prompts(&save);
    if (show_pad) {
        const Rect pad_rect{24.0f, 22.0f, 236.0f, 32.0f};
        draw_panel(r, pad_rect, theme.void_col, kGoodEmerald, 205.0f, 1.0f, false);
        const std::string tag = gamepad_connected_
            ? ("PAD: " + upper_copy(fam))
            : ("PROMPTS: " + upper_copy(fam));
        draw_inline_prompts(r, {{"a", tag}}, pad_rect.center(), fam, 18.0f, 12.0f, kGoodEmerald);
    }

    const Rect shard_rect{static_cast<float>(W) - 220.0f, 22.0f, 196.0f, 32.0f};
    draw_panel(r, shard_rect, theme.void_col, theme.accent, 205.0f, 1.5f, true);
    font_.draw_text(r, "SHARDS  " + fmt_int(save.shards), 15.0f, theme.accent, shard_rect.center(),
                    TextAnchor::Center, 255.0f, true, true, theme.accent);

    const float pulse = 0.5f + 0.5f * std::sin(t_ * 2.6f);
    const Color3 title_col = lerp_c(theme.primary, theme.white, 0.25f + 0.25f * pulse);
    const Color3 glow_col = lerp_c(theme.primary, theme.secondary, 0.35f * pulse);
    font_.draw_text(r, kTitle, 64.0f, title_col, Vec2{W * 0.5f, 64.0f},
                    TextAnchor::Center, 255.0f, true, true, glow_col);
    font_.draw_text(r, "HYPER-ARCADE TWIN-STICK VECTOR ROGUELITE", 16.0f, theme.dim,
                    Vec2{W * 0.5f, 110.0f}, TextAnchor::Center);

    const auto& sel_mode_cfg = get_mode(save.selected_mode);
    const Rect badge_rect{W * 0.5f - 410.0f, 132.0f, 820.0f, 34.0f};
    draw_panel(r, badge_rect, theme.void_col, theme.grid_bright, 190.0f, 1.0f, false);
    const std::string summary = sel_mode_cfg.name + " HI: " + fmt_int(save.get_high_score(save.selected_mode))
        + "  |  BEST WAVE: " + std::to_string(save.get_best_wave(save.selected_mode))
        + "  |  KILLS: " + fmt_int(save.career_kills)
        + "  |  ACH: " + std::to_string(save.achievements.size()) + "/" + std::to_string(achievements().size());
    font_.draw_text(r, summary, 14.0f, theme.accent, badge_rect.center(), TextAnchor::Center);

    for (const auto& [mid, rect] : L.modes) {
        const auto& m_cfg = get_mode(mid);
        const Color3 m_col = theme.color_by_key(m_cfg.color_key);
        draw_button(r, rect, m_cfg.name, m_col, theme, hov == ("mode:" + mid), save.selected_mode == mid,
                    false, 17.0f);
    }
    font_.draw_text(r, sel_mode_cfg.desc, 15.0f, lerp_c(theme.white, theme.dim, 0.35f),
                    Vec2{W * 0.5f, 244.0f}, TextAnchor::Center);

    for (size_t idx = 0; idx < L.ships.size(); ++idx) {
        const auto& [sid, rect] = L.ships[idx];
        const auto& sc = get_ship(sid);
        const Color3 scol = theme.color_by_key(sc.color_key);
        const bool is_sel = (save.selected_ship == sid);
        const bool is_hov = (hov == ("ship:" + sid));

        const Color3 fill = lerp_c(theme.void_col, scol, is_sel ? 0.14f : (is_hov ? 0.09f : 0.04f));
        const Color3 border = is_sel ? scol : (is_hov ? lerp_c(scol, theme.white, 0.3f) : theme.grid_bright);
        draw_panel(r, rect, fill, border, 225.0f, (is_sel || is_hov) ? 2.0f : 1.0f, is_sel || is_hov);

        font_.draw_text(r, sc.name, 20.0f, is_sel ? theme.white : scol,
                        Vec2{rect.x + 18.0f, rect.y + 24.0f}, TextAnchor::MidLeft, 255.0f, true, is_sel, scol);
        if (is_sel) {
            const Rect tag{rect.right() - 94.0f, rect.y + 13.0f, 78.0f, 22.0f};
            draw_panel(r, tag, scol, scol, 55.0f, 1.0f, false);
            font_.draw_text(r, "ACTIVE", 12.0f, theme.white, tag.center(), TextAnchor::Center);
        }
        font_.draw_text(r, sc.tagline, 13.0f, theme.dim, Vec2{rect.center().x, rect.y + 49.0f}, TextAnchor::Center);

        const Vec2 prev_c{rect.center().x, rect.y + 112.0f};
        r.draw_circle(prev_c, 38.0f + (is_sel ? 2.0f : 0.0f), scale_c(scol, 0.45f), 1.0f);
        r.blit_glow(prev_c, scol, 46.0f, is_sel ? 115.0f : 65.0f);
        const float rot = t_ * (is_sel ? 1.25f : 0.65f) + static_cast<float>(idx) * 0.9f;
        const auto pts = rotate_poly(sc.shape, prev_c, rot, 1.95f);
        r.draw_poly(pts, scol, 2.0f, 255.0f, false, 1.3f);
        r.fill_circle(prev_c, 3.0f, theme.white, 255.0f);

        const float spd_r = std::min(1.0f, sc.speed / 400.0f);
        const float fire_r = std::min(1.0f, (sc.fire_rate * static_cast<float>(sc.pellets) * sc.damage) / 16.0f);
        const float hull_r = std::min(1.0f, static_cast<float>(sc.lives + sc.shield_max) / 7.5f);
        const float bx = rect.x + 20.0f, bw = rect.w - 40.0f;
        draw_stat_bar(r, bx, rect.y + 168.0f, bw, 12.0f, "SPD", spd_r, theme.primary, theme);
        draw_stat_bar(r, bx, rect.y + 192.0f, bw, 12.0f, "FIRE", fire_r, theme.accent, theme);
        draw_stat_bar(r, bx, rect.y + 216.0f, bw, 12.0f, "HULL", hull_r, theme.secondary, theme);

        const std::string spec = std::to_string(sc.lives) + " LIVES  |  " + std::to_string(sc.shield_max)
            + " SHD  |  " + std::to_string(sc.dash_charges) + " DASH  |  " + std::to_string(sc.emp_charges) + " EMP";
        font_.draw_text(r, spec, 12.0f, theme.dim, Vec2{rect.center().x, rect.y + 256.0f}, TextAnchor::Center);
    }

    font_.draw_text(r, "THEME", 15.0f, theme.dim, Vec2{L.themes[0].second.x - 46.0f, 592.0f}, TextAnchor::Center);
    for (const auto& [tid, rect] : L.themes) {
        const auto& tc = get_theme(tid);
        draw_button(r, rect, "   " + tc.name, tc.primary, theme, hov == ("theme:" + tid),
                    save.selected_theme == tid, false, 15.0f);
        r.fill_circle(Vec2{rect.x + 18.0f, rect.center().y}, 5.0f, tc.primary);
        r.fill_circle(Vec2{rect.x + 28.0f, rect.center().y}, 4.0f, tc.secondary);
    }

    draw_button(r, L.launch, "LAUNCH", theme.primary, theme, hov == "launch", true, false, 20.0f,
                show_pad ? "a" : "enter", show_pad ? fam : "keyboard", 22.0f);
    draw_button(r, L.lobby, "MULTI / CO-OP", theme.secondary, theme, hov == "lobby", false, false, 16.0f);
    draw_button(r, L.armory, "ARMORY", theme.accent, theme, hov == "armory", false, false, 16.0f);
    draw_button(r, L.codex, "CODEX", kGoodEmerald, theme, hov == "codex", false, false, 16.0f);
    draw_button(r, L.settings, "SETTINGS", theme.dim, theme, hov == "settings", false, false, 16.0f);

    const Rect footer{90.0f, 726.0f, static_cast<float>(W) - 180.0f, 38.0f};
    draw_panel(r, footer, theme.void_col, theme.grid, 185.0f, 1.0f, false);
    if (show_pad) {
        draw_inline_prompts(r, {
            {"dpad", "Navigate"}, {"a", "Select"}, {"lb", "Ship"}, {"ls", "Move"}, {"rs", "Aim"}, {"select", "Build"}
        }, footer.center(), fam, 20.0f, 13.0f, theme.dim);
    } else {
        draw_inline_prompts(r, {
            {"wasd", "Move"}, {"mouse", "Aim"}, {"lmb", "Fire"}, {"shift", "Dash"}, {"e", "EMP"}, {"tab", "Build"}
        }, footer.center(), "keyboard", 20.0f, 12.0f, theme.dim);
    }
}

UIAction NeonUI::handle_menu_event(const SDL_Event& ev, SaveData& save, Vec2 logical_mouse) {
    const MenuLayout L = build_menu_layout();
    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
        if (L.launch.contains(logical_mouse)) { play_sfx("ui_click"); return {UIActionKind::Launch}; }
        if (L.lobby.contains(logical_mouse)) { play_sfx("ui_click"); return {UIActionKind::OpenLobby}; }
        if (L.armory.contains(logical_mouse)) { play_sfx("ui_click"); return {UIActionKind::OpenArmory}; }
        if (L.codex.contains(logical_mouse)) { play_sfx("ui_click"); return {UIActionKind::OpenCodex}; }
        if (L.settings.contains(logical_mouse)) { play_sfx("ui_click"); return {UIActionKind::OpenSettings}; }
        for (const auto& [mid, rect] : L.modes) {
            if (rect.contains(logical_mouse)) {
                save.selected_mode = mid;
                play_sfx("ui_click");
                return {UIActionKind::ModeChanged, mid};
            }
        }
        for (const auto& [sid, rect] : L.ships) {
            if (rect.contains(logical_mouse)) {
                save.selected_ship = sid;
                play_sfx("ui_click");
                return {UIActionKind::ShipChanged, sid};
            }
        }
        for (const auto& [tid, rect] : L.themes) {
            if (rect.contains(logical_mouse)) {
                save.selected_theme = tid;
                play_sfx("ui_click");
                return {UIActionKind::ThemeChanged, tid};
            }
        }
    } else if (ev.type == SDL_KEYDOWN) {
        if (ev.key.keysym.sym == SDLK_RETURN || ev.key.keysym.sym == SDLK_SPACE) {
            play_sfx("ui_click");
            return {UIActionKind::Launch};
        }
        if (ev.key.keysym.sym == SDLK_ESCAPE) {
            return {UIActionKind::OpenSettings};
        }
    } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
        if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_A || ev.cbutton.button == SDL_CONTROLLER_BUTTON_START) {
            play_sfx("ui_click");
            return {UIActionKind::Launch};
        }
        if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_LEFTSHOULDER ||
            ev.cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) {
            const auto& s_ord = ship_order();
            auto it = std::find(s_ord.begin(), s_ord.end(), save.selected_ship);
            size_t idx = (it == s_ord.end()) ? 0 : static_cast<size_t>(it - s_ord.begin());
            idx = (ev.cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)
                ? (idx + 1) % s_ord.size()
                : (idx + s_ord.size() - 1) % s_ord.size();
            save.selected_ship = s_ord[idx];
            play_sfx("ui_click");
            return {UIActionKind::ShipChanged, save.selected_ship};
        }
    }
    return {};
}

// ===========================================================================
// 2. GAMEPLAY HUD
// ===========================================================================
void NeonUI::draw_hud(gfx::RendererGL& r, const HudView& world, const SaveData* save, const Theme& theme,
                      bool auto_fire, float fps, float gpu_ms, std::string_view backend_name) {
    const float smooth_k = nd::clamp(last_dt_ * 14.0f, 0.06f, 1.0f);
    const float target_sc = static_cast<float>(world.score);
    if (std::abs(target_sc - disp_score_) < 1.0f) disp_score_ = target_sc;
    else disp_score_ += (target_sc - disp_score_) * smooth_k;

    if (world.combo > last_combo_) combo_pulse_ = 1.0f;
    last_combo_ = world.combo;
    const float combo_ratio = (world.combo > 1 && world.combo_max_time > 0.01f)
        ? nd::clamp(world.combo_timer / world.combo_max_time, 0.0f, 1.0f) : 0.0f;
    const float combo_sz = 19.0f + combo_pulse_ * 4.0f;

    // Top-left: Score, Combo, Graze, Shards
    font_.draw_text(r, fmt_int(static_cast<int>(std::round(disp_score_))), 36.0f, theme.accent,
                    Vec2{24.0f, 18.0f}, TextAnchor::TopLeft, 255.0f, true, true, theme.accent);

    const Color3 combo_col = (world.combo >= 8) ? theme.secondary : ((world.combo >= 4) ? theme.primary : theme.white);
    const Rect cbadge{24.0f, 62.0f, 132.0f, 30.0f};
    draw_panel(r, cbadge, theme.void_col, (world.combo > 1) ? combo_col : theme.grid_bright,
               195.0f, (world.combo >= 4) ? 2.0f : 1.0f, world.combo >= 8);
    font_.draw_text(r, "x" + std::to_string(world.combo) + (world.combo >= 8 ? "!" : ""),
                    combo_sz, combo_col, Vec2{cbadge.x + 12.0f, cbadge.center().y}, TextAnchor::MidLeft);
    const Rect cgauge{cbadge.x + 64.0f, cbadge.center().y - 3.5f, 56.0f, 7.0f};
    r.fill_rect(cgauge, lerp_c(theme.void_col, theme.grid, 0.9f), 220.0f);
    if (combo_ratio > 0.0f) {
        r.fill_rect(Rect{cgauge.x, cgauge.y, std::max(3.0f, cgauge.w * combo_ratio), cgauge.h}, combo_col, 255.0f);
    }

    font_.draw_text(r, "GRAZE  " + std::to_string(world.graze_count), 14.0f,
                    world.graze_count > 0 ? theme.primary : theme.dim, Vec2{26.0f, 100.0f}, TextAnchor::TopLeft);
    const int total_shards = (save ? save->shards : 0) + world.shards_earned;
    const std::string shard_lbl = world.shards_earned > 0
        ? ("+" + std::to_string(world.shards_earned))
        : std::to_string(total_shards);
    font_.draw_text(r, "SHARDS " + shard_lbl, 14.0f,
                    world.shards_earned > 0 ? theme.accent : theme.dim, Vec2{130.0f, 100.0f}, TextAnchor::TopLeft);

    // P2 strip
    if (world.p2.has_value()) {
        const auto& p2 = *world.p2;
        const Rect p2r{24.0f, 122.0f, 224.0f, 54.0f};
        draw_panel(r, p2r, theme.void_col, p2.alive ? p2.color : theme.danger, 195.0f, 1.5f);
        font_.draw_text(r, "P2", 13.0f, p2.color, Vec2{p2r.x + 12.0f, p2r.y + 15.0f}, TextAnchor::MidLeft);
        char rbuf[32]{};
        if (world.is_versus) std::snprintf(rbuf, sizeof(rbuf), "KO %d", p2.ko_score);
        else if (!p2.alive) std::snprintf(rbuf, sizeof(rbuf), "REV %.1fs", p2.respawn_t);
        else std::snprintf(rbuf, sizeof(rbuf), "%s", fmt_int(p2.score).c_str());
        font_.draw_text(r, rbuf, 13.0f, p2.alive ? theme.white : theme.danger,
                        Vec2{p2r.right() - 12.0f, p2r.y + 15.0f}, TextAnchor::MidRight);

        const auto& p2cfg = get_ship(p2.ship_id);
        for (int li = 0; li < std::min(5, p2.max_lives); ++li) {
            const auto pts = rotate_poly(p2cfg.shape, Vec2{p2r.x + 22.0f + li * 20.0f, p2r.y + 38.0f}, -kHalfPi, 0.52f);
            r.draw_poly(pts, li < p2.lives ? p2.color : theme.grid, 1.2f);
        }
        const int smax = std::max(1, std::min(5, p2.shield_max));
        const float sw = std::clamp(86.0f / static_cast<float>(smax), 10.0f, 22.0f);
        for (int si = 0; si < smax; ++si) {
            const Rect sr{p2r.right() - 14.0f - (smax - si) * (sw + 3.0f), p2r.y + 33.0f, sw, 8.0f};
            r.fill_rect(sr, si < p2.shield ? p2.color : theme.grid, 230.0f);
        }
    }

    // Top-center: Mode / Wave / Versus / Gauntlet + Boss
    if (world.is_versus) {
        const Rect vr{W * 0.5f - 175.0f, 14.0f, 350.0f, 32.0f};
        draw_panel(r, vr, theme.void_col, theme.secondary, 205.0f, 1.5f);
        char vbuf[64]{};
        std::snprintf(vbuf, sizeof(vbuf), "P1 %d  vs  P2 %d   |  %ds (FT%d)",
                      world.p1_ko, world.p2_ko, static_cast<int>(std::max(0.0f, world.versus_timer)),
                      world.versus_target_ko);
        font_.draw_text(r, vbuf, 14.0f, theme.white, vr.center(), TextAnchor::Center);
    } else if (world.has_gauntlet) {
        const Rect gr{W * 0.5f - 230.0f, 14.0f, 460.0f, 46.0f};
        draw_panel(r, gr, theme.void_col, world.gauntlet_portal_active ? kGoodEmerald : theme.accent, 210.0f, 1.5f);
        font_.draw_text(r, "SECTOR " + std::to_string(world.gauntlet_sector) + ": " + world.gauntlet_name,
                        13.0f, theme.accent, Vec2{gr.center().x, gr.y + 13.0f}, TextAnchor::Center);
        font_.draw_text(r, world.gauntlet_objective, 12.0f,
                        world.gauntlet_portal_active ? kGoodEmerald : theme.white,
                        Vec2{gr.center().x, gr.y + 30.0f}, TextAnchor::Center);
        const Rect pb{gr.x + 16.0f, gr.bottom() - 6.0f, gr.w - 32.0f, 4.0f};
        r.fill_rect(pb, theme.grid, 200.0f);
        r.fill_rect(Rect{pb.x, pb.y, pb.w * nd::clamp(world.gauntlet_progress, 0.0f, 1.0f), pb.h},
                    world.gauntlet_portal_active ? kGoodEmerald : theme.primary, 255.0f);
    } else {
        const Rect wr{W * 0.5f - 110.0f, 14.0f, 220.0f, 30.0f};
        draw_panel(r, wr, theme.void_col, theme.grid_bright, 195.0f, 1.0f);
        font_.draw_text(r, upper_copy(world.mode_id) + "  |  WAVE " + std::to_string(world.wave),
                        14.0f, theme.white, wr.center(), TextAnchor::Center);
    }

    if (world.has_boss) {
        if (world.boss_name != last_boss_name_) {
            last_boss_name_ = world.boss_name;
            disp_boss_hp_ = 1.0f;
        }
        const float hp_r = nd::clamp(world.boss_hp / std::max(1.0f, world.boss_max_hp), 0.0f, 1.0f);
        disp_boss_hp_ += (hp_r - disp_boss_hp_) * nd::clamp(last_dt_ * 8.5f, 0.05f, 1.0f);
        const Rect br{W * 0.5f - 230.0f, 62.0f, 460.0f, 34.0f};
        draw_panel(r, br, theme.void_col, world.boss_color, 215.0f, 1.5f, true);
        font_.draw_text(r, world.boss_name + "  P" + std::to_string(world.boss_phase) + "/" + std::to_string(world.boss_max_phases),
                        13.0f, theme.white, Vec2{br.center().x, br.y + 11.0f}, TextAnchor::Center);
        const Rect bbar{br.x + 14.0f, br.y + 21.0f, br.w - 28.0f, 8.0f};
        r.fill_rect(bbar, theme.grid, 220.0f);
        r.fill_rect(Rect{bbar.x, bbar.y, bbar.w * disp_boss_hp_, bbar.h}, scale_c(world.boss_color, 0.5f), 200.0f);
        r.fill_rect(Rect{bbar.x, bbar.y, bbar.w * hp_r, bbar.h}, world.boss_color, 255.0f);
    }

    if (world.banner_timer > 0.0f && !world.banner_text.empty()) {
        const float dur = std::max(0.1f, world.banner_duration);
        const float prog = 1.0f - (world.banner_timer / dur);
        const float fade = std::min({1.0f, prog / 0.15f, world.banner_timer / 0.35f});
        if (fade > 0.05f) {
            font_.draw_text(r, world.banner_text, 28.0f, theme.white, Vec2{W * 0.5f, 132.0f},
                            TextAnchor::Center, fade * 255.0f, true, true, theme.primary);
        }
    }

    // Top-right: High score, FPS / GPU frametime, Auto-Fire
    const int base_hi = save ? save->get_high_score(world.mode_id) : 0;
    const int disp_hi = std::max(base_hi, world.score);
    font_.draw_text(r, "HI " + fmt_int(disp_hi), 15.0f,
                    (world.score > base_hi && world.score > 0) ? kGoodGold : theme.dim,
                    Vec2{static_cast<float>(W) - 24.0f, 20.0f}, TextAnchor::TopRight);

    if (save == nullptr || save->show_fps) {
        char fbuf[64]{};
        std::snprintf(fbuf, sizeof(fbuf), "%.*s  %.0f FPS  %.2f ms",
                      static_cast<int>(backend_name.size()), backend_name.data(), fps, gpu_ms);
        font_.draw_text(r, fbuf, 12.0f, kGoodEmerald,
                        Vec2{static_cast<float>(W) - 24.0f, 42.0f}, TextAnchor::TopRight);
    }
    if (auto_fire) {
        font_.draw_text(r, "AUTO-FIRE ON", 12.0f, theme.accent,
                        Vec2{static_cast<float>(W) - 24.0f, 60.0f}, TextAnchor::TopRight);
    }

    // Bottom-left: Lives, Shields, Dash, EMP
    const auto& scfg = get_ship(world.ship_id);
    for (int i = 0; i < std::min(6, world.max_lives); ++i) {
        const auto pts = rotate_poly(scfg.shape, Vec2{36.0f + i * 24.0f, static_cast<float>(H) - 72.0f}, -kHalfPi, 0.72f);
        r.draw_poly(pts, i < world.lives ? theme.primary : theme.grid, 1.5f);
    }
    const int smax = std::max(1, std::min(6, world.shield_max));
    for (int i = 0; i < smax; ++i) {
        const Rect sr{24.0f + i * 26.0f, static_cast<float>(H) - 48.0f, 22.0f, 10.0f};
        r.fill_rect(sr, i < world.shield ? theme.primary : theme.grid, 230.0f);
    }
    if (world.shield < world.shield_max && world.shield_regen_progress > 0.0f) {
        r.fill_rect(Rect{24.0f, static_cast<float>(H) - 34.0f, 120.0f * world.shield_regen_progress, 4.0f},
                    theme.primary, 200.0f);
    }
    font_.draw_text(r, "DASH " + std::to_string(world.dash_charges) + "/" + std::to_string(world.dash_max_charges)
                    + "   EMP " + std::to_string(world.emp_charges) + "/" + std::to_string(world.emp_max_charges),
                    13.0f, theme.white, Vec2{24.0f, static_cast<float>(H) - 18.0f}, TextAnchor::BottomLeft);

    // Bottom-center: Level & XP bar
    const Rect xpr{W * 0.5f - 180.0f, static_cast<float>(H) - 32.0f, 360.0f, 14.0f};
    draw_panel(r, xpr, theme.void_col, theme.grid_bright, 200.0f, 1.0f);
    const float xp_r = nd::clamp(world.xp / std::max(1.0f, world.xp_next), 0.0f, 1.0f);
    if (xp_r > 0.0f) {
        r.fill_rect(Rect{xpr.x + 2.0f, xpr.y + 2.0f, (xpr.w - 4.0f) * xp_r, xpr.h - 4.0f}, kGoodEmerald, 240.0f);
    }
    font_.draw_text(r, "LVL " + std::to_string(world.level), 13.0f, theme.white,
                    Vec2{xpr.center().x, xpr.y - 10.0f}, TextAnchor::Center);

    // Bottom-right: Active powerups
    float py = static_cast<float>(H) - 24.0f;
    for (const auto& [pname, psec] : world.powerup_timers) {
        if (psec <= 0.0f) continue;
        char pbuf[48]{};
        std::snprintf(pbuf, sizeof(pbuf), "%s %.1fs", upper_copy(pname).c_str(), psec);
        font_.draw_text(r, pbuf, 13.0f, theme.accent,
                        Vec2{static_cast<float>(W) - 24.0f, py}, TextAnchor::BottomRight);
        py -= 18.0f;
    }
}

// ===========================================================================
// 3. UPGRADE DRAFT MODAL
// ===========================================================================
void NeonUI::draw_upgrade_modal(gfx::RendererGL& r, const HudView& world, const Theme& theme, Vec2 mouse_pos) {
    r.fill_rect(Rect{0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H)}, Color3{4, 5, 14}, 185.0f);
    font_.draw_text(r, "LEVEL " + std::to_string(world.level) + "  -  CHOOSE UPGRADE", 30.0f, theme.accent,
                    Vec2{W * 0.5f, 128.0f}, TextAnchor::Center, 255.0f, true, true, theme.accent);

    const float cw = 290.0f, ch = 330.0f, gap = 28.0f;
    const size_t n = std::min<size_t>(3, world.upgrade_choices.size());
    const float total_w = n * cw + (n > 1 ? (n - 1) * gap : 0.0f);
    float x = (static_cast<float>(W) - total_w) * 0.5f;

    std::vector<HitItem> hits;
    for (size_t i = 0; i < n; ++i) {
        hits.push_back({std::to_string(i), Rect{x, 190.0f, cw, ch}});
        x += cw + gap;
    }
    const std::string hov = update_hover(hits, mouse_pos, "upgrade");

    x = (static_cast<float>(W) - total_w) * 0.5f;
    for (size_t i = 0; i < n; ++i) {
        const Rect card{x, 190.0f, cw, ch};
        const auto* ucfg = find_upgrade(world.upgrade_choices[i]);
        const Color3 col = ucfg ? ucfg->color : theme.primary;
        const bool is_hov = (hov == std::to_string(i));
        draw_panel(r, card, lerp_c(theme.void_col, col, is_hov ? 0.18f : 0.08f), col, 235.0f, is_hov ? 2.5f : 1.5f, is_hov);

        font_.draw_text(r, "[" + std::to_string(i + 1) + "]", 16.0f, theme.dim,
                        Vec2{card.center().x, card.y + 24.0f}, TextAnchor::Center);
        font_.draw_text(r, ucfg ? ucfg->name : world.upgrade_choices[i], 22.0f, theme.white,
                        Vec2{card.center().x, card.y + 62.0f}, TextAnchor::Center, 255.0f, true, true, col);

        int cur_stacks = 0;
        for (const auto& [uid, cnt] : world.upgrades) {
            if (uid == world.upgrade_choices[i]) cur_stacks = cnt;
        }
        const int max_s = ucfg ? ucfg->max_stacks : 4;
        const std::string rank_str = (cur_stacks >= max_s)
            ? ("OVERCLOCK +" + std::to_string(cur_stacks - max_s + 1))
            : ("RANK " + std::to_string(cur_stacks + 1) + "/" + std::to_string(max_s));
        font_.draw_text(r, rank_str, 14.0f, col, Vec2{card.center().x, card.y + 98.0f}, TextAnchor::Center);

        if (ucfg) {
            const auto lines = font_.wrap_text(ucfg->desc, 15.0f, cw - 36.0f);
            float ly = card.y + 150.0f;
            for (const auto& ln : lines) {
                font_.draw_text(r, ln, 15.0f, theme.white, Vec2{card.center().x, ly}, TextAnchor::Center);
                ly += 22.0f;
            }
        }
        x += cw + gap;
    }
}

UIAction NeonUI::handle_upgrade_event(const SDL_Event& ev, const HudView& world, Vec2 logical_mouse) {
    const size_t n = std::min<size_t>(3, world.upgrade_choices.size());
    const float cw = 290.0f, ch = 330.0f, gap = 28.0f;
    const float total_w = n * cw + (n > 1 ? (n - 1) * gap : 0.0f);
    float x = (static_cast<float>(W) - total_w) * 0.5f;

    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
        for (size_t i = 0; i < n; ++i) {
            if (Rect{x, 190.0f, cw, ch}.contains(logical_mouse)) {
                play_sfx("ui_upgrade");
                const UIActionKind k = (i == 0) ? UIActionKind::PickUpgrade0
                    : (i == 1 ? UIActionKind::PickUpgrade1 : UIActionKind::PickUpgrade2);
                return {k, world.upgrade_choices[i], static_cast<int>(i)};
            }
            x += cw + gap;
        }
    } else if (ev.type == SDL_KEYDOWN) {
        int pick = -1;
        if (ev.key.keysym.sym == SDLK_1) pick = 0;
        else if (ev.key.keysym.sym == SDLK_2) pick = 1;
        else if (ev.key.keysym.sym == SDLK_3) pick = 2;
        if (pick >= 0 && static_cast<size_t>(pick) < n) {
            play_sfx("ui_upgrade");
            const UIActionKind k = (pick == 0) ? UIActionKind::PickUpgrade0
                : (pick == 1 ? UIActionKind::PickUpgrade1 : UIActionKind::PickUpgrade2);
            return {k, world.upgrade_choices[static_cast<size_t>(pick)], pick};
        }
    }
    return {};
}

// ===========================================================================
// 4. BUILD & SYNERGY MATRIX
// ===========================================================================
void NeonUI::draw_build_tree(gfx::RendererGL& r, const HudView& world, const Theme& theme, Vec2 mouse_pos) {
    r.fill_rect(Rect{0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H)}, Color3{4, 5, 14}, 205.0f);
    const Rect panel{90.0f, 54.0f, static_cast<float>(W) - 180.0f, static_cast<float>(H) - 108.0f};
    draw_panel(r, panel, theme.void_col, theme.primary, 235.0f, 2.0f, true);
    font_.draw_text(r, "BUILD & SYNERGY MATRIX", 28.0f, theme.primary,
                    Vec2{panel.center().x, panel.y + 34.0f}, TextAnchor::Center, 255.0f, true, true, theme.primary);

    // Left: Upgrades
    font_.draw_text(r, "ACTIVE UPGRADES", 16.0f, theme.accent, Vec2{panel.x + 36.0f, panel.y + 76.0f}, TextAnchor::TopLeft);
    float uy = panel.y + 108.0f;
    for (const auto& u : upgrades()) {
        int stacks = 0;
        for (const auto& [uid, cnt] : world.upgrades) {
            if (uid == u.id) stacks = cnt;
        }
        const Rect ur{panel.x + 36.0f, uy, 430.0f, 44.0f};
        draw_panel(r, ur, kDarkBg, stacks > 0 ? u.color : theme.grid, 210.0f, stacks > 0 ? 1.5f : 1.0f);
        font_.draw_text(r, u.name, 15.0f, stacks > 0 ? theme.white : theme.dim,
                        Vec2{ur.x + 14.0f, ur.center().y}, TextAnchor::MidLeft);
        font_.draw_text(r, std::to_string(stacks) + "/" + std::to_string(u.max_stacks), 14.0f,
                        stacks > 0 ? u.color : theme.dim, Vec2{ur.right() - 14.0f, ur.center().y}, TextAnchor::MidRight);
        uy += 50.0f;
    }

    // Right: Synergies
    font_.draw_text(r, "SYNERGY EVOLUTIONS", 16.0f, theme.secondary, Vec2{panel.x + 510.0f, panel.y + 76.0f}, TextAnchor::TopLeft);
    float sy = panel.y + 108.0f;
    for (const auto& syn : synergies()) {
        const bool active = std::find(world.synergies.begin(), world.synergies.end(), syn.id) != world.synergies.end();
        const Rect sr{panel.x + 510.0f, sy, 470.0f, 88.0f};
        draw_panel(r, sr, active ? lerp_c(kDarkBg, syn.color, 0.16f) : kDarkBg,
                   active ? syn.color : theme.grid, 220.0f, active ? 2.0f : 1.0f, active);
        font_.draw_text(r, syn.name + (active ? "  [ACTIVE]" : ""), 16.0f,
                        active ? theme.white : syn.color, Vec2{sr.x + 14.0f, sr.y + 20.0f}, TextAnchor::MidLeft);
        font_.draw_text(r, upper_copy(syn.parent_a) + " + " + upper_copy(syn.parent_b), 12.0f,
                        theme.accent, Vec2{sr.x + 14.0f, sr.y + 42.0f}, TextAnchor::MidLeft);
        font_.draw_text(r, syn.desc, 12.0f, theme.dim, Vec2{sr.x + 14.0f, sr.y + 66.0f}, TextAnchor::MidLeft);
        sy += 98.0f;
    }

    const Rect close_btn{panel.center().x - 90.0f, panel.bottom() - 56.0f, 180.0f, 40.0f};
    draw_button(r, close_btn, "CLOSE (TAB)", theme.primary, theme, close_btn.contains(mouse_pos));
}

UIAction NeonUI::handle_build_tree_event(const SDL_Event& ev, Vec2 logical_mouse) {
    const Rect close_btn{W * 0.5f - 90.0f, static_cast<float>(H) - 110.0f, 180.0f, 40.0f};
    if ((ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT && close_btn.contains(logical_mouse)) ||
        (ev.type == SDL_KEYDOWN && (ev.key.keysym.sym == SDLK_TAB || ev.key.keysym.sym == SDLK_ESCAPE))) {
        play_sfx("ui_click");
        return {UIActionKind::CloseOverlay};
    }
    return {};
}

// ===========================================================================
// 5. NEON ARMORY & ACHIEVEMENTS
// ===========================================================================
void NeonUI::draw_armory(gfx::RendererGL& r, const SaveData& save, const Theme& theme, Vec2 mouse_pos) {
    r.fill_rect(Rect{0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H)}, Color3{4, 5, 14}, 205.0f);
    const Rect panel{70.0f, 46.0f, static_cast<float>(W) - 140.0f, static_cast<float>(H) - 92.0f};
    draw_panel(r, panel, theme.void_col, theme.accent, 235.0f, 2.0f, true);

    font_.draw_text(r, "NEON ARMORY & ACHIEVEMENTS", 28.0f, theme.accent,
                    Vec2{panel.center().x, panel.y + 34.0f}, TextAnchor::Center, 255.0f, true, true, theme.accent);
    font_.draw_text(r, "SHARDS: " + fmt_int(save.shards), 18.0f, kGoodGold,
                    Vec2{panel.right() - 32.0f, panel.y + 34.0f}, TextAnchor::MidRight);

    float my = panel.y + 84.0f;
    for (const auto& m : meta_upgrades()) {
        const Rect mr{panel.x + 30.0f, my, 490.0f, 92.0f};
        const int rank = save.get_meta_rank(m.id);
        const auto cost = save.get_meta_cost(m.id);
        draw_panel(r, mr, kDarkBg, m.color, 215.0f, 1.5f);
        font_.draw_text(r, m.name + "  [" + std::to_string(rank) + "/" + std::to_string(m.max_rank) + "]",
                        16.0f, theme.white, Vec2{mr.x + 14.0f, mr.y + 22.0f}, TextAnchor::MidLeft);
        font_.draw_text(r, m.desc, 13.0f, theme.dim, Vec2{mr.x + 14.0f, mr.y + 48.0f}, TextAnchor::MidLeft);

        const Rect buy_btn{mr.right() - 124.0f, mr.y + 24.0f, 110.0f, 42.0f};
        const std::string blbl = cost.has_value() ? ("BUY " + std::to_string(*cost)) : "MAXED";
        const bool can_buy = cost.has_value() && save.shards >= *cost;
        draw_button(r, buy_btn, blbl, can_buy ? kGoodEmerald : theme.dim, theme,
                    can_buy && buy_btn.contains(mouse_pos), false, false, 14.0f);
        my += 102.0f;
    }

    float ay = panel.y + 84.0f;
    for (const auto& ach : achievements()) {
        const bool unlocked = save.has_achievement(ach.id);
        const Rect ar{panel.x + 544.0f, ay, 486.0f, 64.0f};
        draw_panel(r, ar, unlocked ? lerp_c(kDarkBg, ach.color, 0.14f) : kDarkBg,
                   unlocked ? ach.color : theme.grid, 210.0f, unlocked ? 1.5f : 1.0f);
        font_.draw_text(r, ach.name + (unlocked ? "  [UNLOCKED]" : ""), 14.0f,
                        unlocked ? theme.white : theme.dim, Vec2{ar.x + 12.0f, ar.y + 20.0f}, TextAnchor::MidLeft);
        font_.draw_text(r, ach.desc + " (+" + std::to_string(ach.reward_shards) + " SHARDS)", 12.0f,
                        unlocked ? ach.color : theme.dim, Vec2{ar.x + 12.0f, ar.y + 44.0f}, TextAnchor::MidLeft);
        ay += 70.0f;
    }

    const Rect back{panel.center().x - 90.0f, panel.bottom() - 52.0f, 180.0f, 38.0f};
    draw_button(r, back, "BACK (ESC)", theme.primary, theme, back.contains(mouse_pos));
}

UIAction NeonUI::handle_armory_event(const SDL_Event& ev, SaveData& save, Vec2 logical_mouse) {
    const Rect panel{70.0f, 46.0f, static_cast<float>(W) - 140.0f, static_cast<float>(H) - 92.0f};
    const Rect back{panel.center().x - 90.0f, panel.bottom() - 52.0f, 180.0f, 38.0f};
    if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_ESCAPE) {
        play_sfx("ui_click");
        return {UIActionKind::CloseOverlay};
    }
    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
        if (back.contains(logical_mouse)) {
            play_sfx("ui_click");
            return {UIActionKind::CloseOverlay};
        }
        float my = panel.y + 84.0f;
        for (const auto& m : meta_upgrades()) {
            const Rect mr{panel.x + 30.0f, my, 490.0f, 92.0f};
            const Rect buy_btn{mr.right() - 124.0f, mr.y + 24.0f, 110.0f, 42.0f};
            if (buy_btn.contains(logical_mouse)) {
                if (save.buy_meta_upgrade(m.id)) {
                    play_sfx("armory_buy");
                    return {UIActionKind::BuyMetaUpgrade, m.id};
                }
            }
            my += 102.0f;
        }
    }
    return {};
}

// ===========================================================================
// 6. TACTICAL CODEX
// ===========================================================================
void NeonUI::draw_codex(gfx::RendererGL& r, const Theme& theme, Vec2 mouse_pos) {
    r.fill_rect(Rect{0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H)}, Color3{4, 5, 14}, 205.0f);
    const Rect panel{80.0f, 54.0f, static_cast<float>(W) - 160.0f, static_cast<float>(H) - 108.0f};
    draw_panel(r, panel, theme.void_col, kGoodEmerald, 235.0f, 2.0f, true);
    font_.draw_text(r, "TACTICAL CODEX", 28.0f, kGoodEmerald,
                    Vec2{panel.center().x, panel.y + 34.0f}, TextAnchor::Center, 255.0f, true, true, kGoodEmerald);

    const char* entries[] = {
        "DRONE: Fast swarm interceptor. Weak individually, deadly in packs.",
        "DASHER: Charges and lunges along a vector line with burst speed.",
        "SPLITTER: Fractures into 2 micro-drones on destruction.",
        "SNIPER: Telegraphs a converging neon laser + growing orb before firing.",
        "ORBITER / TURRET: Heavy area denial with radial bullet patterns.",
        "BOSSES: Hexa-Overlord (W5), Cyber Hydra (W10), Void Singularity (W15).",
        "GRAZE & COMBO: Skim near enemy bullets to build x16 multiplier + bonus XP.",
        "EMP NOVA: Clears nearby enemy bullets and stuns/damages hostile hulls."
    };
    float y = panel.y + 92.0f;
    for (const char* line : entries) {
        const Rect er{panel.x + 40.0f, y, panel.w - 80.0f, 52.0f};
        draw_panel(r, er, kDarkBg, theme.grid_bright, 200.0f, 1.0f);
        font_.draw_text(r, line, 15.0f, theme.white, Vec2{er.x + 18.0f, er.center().y}, TextAnchor::MidLeft);
        y += 62.0f;
    }

    const Rect back{panel.center().x - 90.0f, panel.bottom() - 52.0f, 180.0f, 38.0f};
    draw_button(r, back, "BACK (ESC)", kGoodEmerald, theme, back.contains(mouse_pos));
}

UIAction NeonUI::handle_codex_event(const SDL_Event& ev, Vec2 logical_mouse) {
    const Rect back{W * 0.5f - 90.0f, static_cast<float>(H) - 106.0f, 180.0f, 38.0f};
    if ((ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT && back.contains(logical_mouse)) ||
        (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_ESCAPE)) {
        play_sfx("ui_click");
        return {UIActionKind::CloseOverlay};
    }
    return {};
}

// ===========================================================================
// 7. PAUSE & SETTINGS
// ===========================================================================
void NeonUI::draw_pause(gfx::RendererGL& r, const SaveData& save, const Theme& theme, Vec2 mouse_pos) {
    (void)save;
    r.fill_rect(Rect{0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H)}, Color3{4, 5, 14}, 175.0f);
    const Rect panel{W * 0.5f - 200.0f, 170.0f, 400.0f, 430.0f};
    draw_panel(r, panel, theme.void_col, theme.primary, 235.0f, 2.0f, true);
    font_.draw_text(r, "PAUSED", 34.0f, theme.primary, Vec2{panel.center().x, panel.y + 44.0f},
                    TextAnchor::Center, 255.0f, true, true, theme.primary);

    const std::pair<const char*, Color3> btns[] = {
        {"RESUME", theme.primary},
        {"BUILD TREE", kGoodEmerald},
        {"SETTINGS", theme.accent},
        {"RESTART", theme.secondary},
        {"QUIT TO HANGAR", theme.danger},
    };
    float y = panel.y + 96.0f;
    for (const auto& [lbl, col] : btns) {
        const Rect br{panel.x + 48.0f, y, panel.w - 96.0f, 48.0f};
        draw_button(r, br, lbl, col, theme, br.contains(mouse_pos));
        y += 62.0f;
    }
}

UIAction NeonUI::handle_pause_event(const SDL_Event& ev, Vec2 logical_mouse) {
    if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_ESCAPE) {
        play_sfx("ui_click");
        return {UIActionKind::Resume};
    }
    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
        const float px = W * 0.5f - 200.0f;
        float y = 170.0f + 96.0f;
        const UIActionKind kinds[] = {
            UIActionKind::Resume, UIActionKind::OpenBuildTree, UIActionKind::OpenSettings,
            UIActionKind::Restart, UIActionKind::QuitToMenu
        };
        for (int i = 0; i < 5; ++i) {
            if (Rect{px + 48.0f, y, 304.0f, 48.0f}.contains(logical_mouse)) {
                play_sfx("ui_click");
                return {kinds[i]};
            }
            y += 62.0f;
        }
    }
    return {};
}

void NeonUI::draw_settings(gfx::RendererGL& r, const SaveData& save, const Theme& theme, Vec2 mouse_pos) {
    r.fill_rect(Rect{0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H)}, Color3{4, 5, 14}, 200.0f);
    const Rect panel{180.0f, 64.0f, static_cast<float>(W) - 360.0f, static_cast<float>(H) - 128.0f};
    draw_panel(r, panel, theme.void_col, theme.accent, 238.0f, 2.0f, true);
    font_.draw_text(r, "SETTINGS", 30.0f, theme.accent, Vec2{panel.center().x, panel.y + 36.0f},
                    TextAnchor::Center, 255.0f, true, true, theme.accent);

    // Sliders: SFX, MUSIC
    auto draw_slider = [&](float y, std::string_view lbl, float val) {
        font_.draw_text(r, lbl, 15.0f, theme.white, Vec2{panel.x + 48.0f, y + 12.0f}, TextAnchor::MidLeft);
        const Rect bar{panel.x + 250.0f, y + 4.0f, 440.0f, 16.0f};
        r.fill_rect(bar, theme.grid, 220.0f);
        r.fill_rect(Rect{bar.x, bar.y, bar.w * nd::clamp(val, 0.0f, 1.0f), bar.h}, theme.primary, 245.0f);
        r.draw_rect(bar, theme.grid_bright, 1.0f);
        char pbuf[16]{};
        std::snprintf(pbuf, sizeof(pbuf), "%d%%", static_cast<int>(std::round(val * 100.0f)));
        font_.draw_text(r, pbuf, 14.0f, theme.accent, Vec2{bar.right() + 20.0f, y + 12.0f}, TextAnchor::MidLeft);
    };
    draw_slider(panel.y + 84.0f, "SFX VOLUME", save.sfx_vol);
    draw_slider(panel.y + 132.0f, "MUSIC VOLUME", save.music_vol);

    // Cycle selectors: QUALITY, FPS CAP, PROMPT ICONS
    const Rect q_btn{panel.x + 250.0f, panel.y + 182.0f, 440.0f, 36.0f};
    font_.draw_text(r, "QUALITY PRESET", 15.0f, theme.white, Vec2{panel.x + 48.0f, q_btn.center().y}, TextAnchor::MidLeft);
    draw_button(r, q_btn, upper_copy(save.quality), theme.primary, theme, q_btn.contains(mouse_pos), false, false, 15.0f);

    const Rect fps_btn{panel.x + 250.0f, panel.y + 230.0f, 440.0f, 36.0f};
    font_.draw_text(r, "FPS CAP", 15.0f, theme.white, Vec2{panel.x + 48.0f, fps_btn.center().y}, TextAnchor::MidLeft);
    const std::string fps_lbl = (save.fps_cap == 0) ? "UNLIMITED" : (std::to_string(save.fps_cap) + " FPS");
    draw_button(r, fps_btn, fps_lbl, theme.accent, theme, fps_btn.contains(mouse_pos), false, false, 15.0f);

    const Rect pr_btn{panel.x + 250.0f, panel.y + 278.0f, 440.0f, 36.0f};
    font_.draw_text(r, "PROMPT ICONS", 15.0f, theme.white, Vec2{panel.x + 48.0f, pr_btn.center().y}, TextAnchor::MidLeft);
    draw_button(r, pr_btn, upper_copy(save.prompt_style), kGoodEmerald, theme, pr_btn.contains(mouse_pos), false, false, 15.0f);

    // Toggles
    const std::pair<const char*, bool> toggles[] = {
        {"SCANLINES", save.scanlines},
        {"SCREEN SHAKE", save.screen_shake},
        {"SCREEN FLASH", save.screen_flash},
        {"AUTO-FIRE", save.auto_fire},
        {"AIM ASSIST", save.aim_assist},
        {"VSYNC", save.vsync},
        {"SHOW FPS", save.show_fps},
    };
    float ty = panel.y + 336.0f;
    for (int i = 0; i < 7; ++i) {
        const float col_x = panel.x + 48.0f + (i % 2) * 380.0f;
        const float row_y = ty + static_cast<float>(i / 2) * 52.0f;
        const Rect tr{col_x, row_y, 350.0f, 40.0f};
        const std::string lbl = std::string(toggles[i].first) + ": " + (toggles[i].second ? "ON" : "OFF");
        draw_button(r, tr, lbl, toggles[i].second ? kGoodEmerald : theme.dim, theme,
                    tr.contains(mouse_pos), toggles[i].second, false, 14.0f);
    }

    const Rect back{panel.center().x - 90.0f, panel.bottom() - 56.0f, 180.0f, 40.0f};
    draw_button(r, back, "BACK (ESC)", theme.primary, theme, back.contains(mouse_pos));
}

UIAction NeonUI::handle_settings_event(const SDL_Event& ev, SaveData& save, Vec2 logical_mouse) {
    const Rect panel{180.0f, 64.0f, static_cast<float>(W) - 360.0f, static_cast<float>(H) - 128.0f};
    const Rect back{panel.center().x - 90.0f, panel.bottom() - 56.0f, 180.0f, 40.0f};

    if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_ESCAPE) {
        play_sfx("ui_click");
        return {UIActionKind::CloseOverlay};
    }
    if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
        dragging_slider_.clear();
    }

    const Rect sfx_bar{panel.x + 250.0f, panel.y + 88.0f, 440.0f, 20.0f};
    const Rect mus_bar{panel.x + 250.0f, panel.y + 136.0f, 440.0f, 20.0f};

    if ((ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) ||
        (ev.type == SDL_MOUSEMOTION && !dragging_slider_.empty())) {
        if (ev.type == SDL_MOUSEBUTTONDOWN) {
            if (sfx_bar.contains(logical_mouse)) dragging_slider_ = "sfx";
            else if (mus_bar.contains(logical_mouse)) dragging_slider_ = "music";
        }
        if (dragging_slider_ == "sfx") {
            save.sfx_vol = nd::clamp((logical_mouse.x - sfx_bar.x) / sfx_bar.w, 0.0f, 1.0f);
            return {UIActionKind::SaveDirty};
        }
        if (dragging_slider_ == "music") {
            save.music_vol = nd::clamp((logical_mouse.x - mus_bar.x) / mus_bar.w, 0.0f, 1.0f);
            return {UIActionKind::SaveDirty};
        }
    }

    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
        if (back.contains(logical_mouse)) {
            play_sfx("ui_click");
            return {UIActionKind::CloseOverlay};
        }
        const Rect q_btn{panel.x + 250.0f, panel.y + 182.0f, 440.0f, 36.0f};
        if (q_btn.contains(logical_mouse)) {
            const auto& qo = quality_order();
            auto it = std::find(qo.begin(), qo.end(), save.quality);
            size_t idx = (it == qo.end()) ? 0 : (static_cast<size_t>(it - qo.begin()) + 1) % qo.size();
            save.quality = qo[idx];
            play_sfx("ui_click");
            return {UIActionKind::SaveDirty};
        }
        const Rect fps_btn{panel.x + 250.0f, panel.y + 230.0f, 440.0f, 36.0f};
        if (fps_btn.contains(logical_mouse)) {
            const auto& fc = fps_caps();
            auto it = std::find(fc.begin(), fc.end(), save.fps_cap);
            size_t idx = (it == fc.end()) ? 0 : (static_cast<size_t>(it - fc.begin()) + 1) % fc.size();
            save.fps_cap = fc[idx];
            play_sfx("ui_click");
            return {UIActionKind::SaveDirty};
        }
        const Rect pr_btn{panel.x + 250.0f, panel.y + 278.0f, 440.0f, 36.0f};
        if (pr_btn.contains(logical_mouse)) {
            const auto& ps = prompt_styles();
            auto it = std::find(ps.begin(), ps.end(), save.prompt_style);
            size_t idx = (it == ps.end()) ? 0 : (static_cast<size_t>(it - ps.begin()) + 1) % ps.size();
            save.prompt_style = ps[idx];
            play_sfx("ui_click");
            return {UIActionKind::SaveDirty};
        }

        float ty = panel.y + 336.0f;
        bool* ptrs[] = {
            &save.scanlines, &save.screen_shake, &save.screen_flash,
            &save.auto_fire, &save.aim_assist, &save.vsync, &save.show_fps
        };
        for (int i = 0; i < 7; ++i) {
            const Rect tr{panel.x + 48.0f + (i % 2) * 380.0f, ty + static_cast<float>(i / 2) * 52.0f, 350.0f, 40.0f};
            if (tr.contains(logical_mouse)) {
                *ptrs[i] = !(*ptrs[i]);
                play_sfx("ui_click");
                return {UIActionKind::SaveDirty};
            }
        }
    }
    return {};
}

// ===========================================================================
// 8. MULTIPLAYER LOBBY
// ===========================================================================
void NeonUI::draw_lobby(gfx::RendererGL& r, const SaveData& save, const Theme& theme,
                        const std::vector<net::DiscoveredRoom>& rooms, Vec2 mouse_pos) {
    (void)save;
    const Rect panel{70.0f, 46.0f, static_cast<float>(W) - 140.0f, static_cast<float>(H) - 92.0f};
    draw_panel(r, panel, theme.void_col, theme.secondary, 230.0f, 2.0f, true);
    font_.draw_text(r, "MULTIPLAYER & CO-OP LOBBY", 28.0f, theme.secondary,
                    Vec2{panel.center().x, panel.y + 34.0f}, TextAnchor::Center, 255.0f, true, true, theme.secondary);

    // Mode pills
    float mx = panel.x + 40.0f;
    for (const auto& mid : multi_mode_order()) {
        const Rect mr{mx, panel.y + 74.0f, 160.0f, 36.0f};
        draw_button(r, mr, get_mode(mid).name, theme.secondary, theme,
                    mr.contains(mouse_pos), lobby_.mode == mid, false, 15.0f);
        mx += 174.0f;
    }

    // P1 & P2 ship selectors
    const Rect p1s{panel.x + 40.0f, panel.y + 130.0f, 240.0f, 38.0f};
    const Rect p2s{panel.x + 300.0f, panel.y + 130.0f, 240.0f, 38.0f};
    draw_button(r, p1s, "P1: " + upper_copy(lobby_.p1_ship), theme.primary, theme, p1s.contains(mouse_pos), false, false, 15.0f);
    draw_button(r, p2s, "P2: " + upper_copy(lobby_.p2_ship), theme.secondary, theme, p2s.contains(mouse_pos), false, false, 15.0f);

    // Launch Local / AI / Host / Join Direct
    const Rect b_local{panel.x + 40.0f, panel.y + 190.0f, 240.0f, 44.0f};
    const Rect b_ai{panel.x + 300.0f, panel.y + 190.0f, 240.0f, 44.0f};
    const Rect b_host{panel.x + 40.0f, panel.y + 250.0f, 240.0f, 44.0f};
    const Rect b_join{panel.x + 300.0f, panel.y + 250.0f, 240.0f, 44.0f};
    draw_button(r, b_local, "LOCAL 2P", theme.primary, theme, b_local.contains(mouse_pos));
    draw_button(r, b_ai, "AI WINGMAN", kGoodEmerald, theme, b_ai.contains(mouse_pos));
    draw_button(r, b_host, lobby_.hosting ? "STOP HOST" : "HOST LAN P2P", theme.accent, theme,
                b_host.contains(mouse_pos), lobby_.hosting);
    draw_button(r, b_join, "JOIN " + lobby_.direct_ip, theme.secondary, theme, b_join.contains(mouse_pos));

    if (lobby_.hosting && lobby_.client_connected) {
        const Rect b_start{panel.x + 40.0f, panel.y + 310.0f, 500.0f, 46.0f};
        draw_button(r, b_start, "START P2P MATCH", kGoodEmerald, theme, b_start.contains(mouse_pos), true);
    }

    // Right: LAN Room Browser
    const Rect rbox{panel.x + 570.0f, panel.y + 74.0f, 450.0f, 480.0f};
    draw_panel(r, rbox, kDarkBg, theme.grid_bright, 210.0f, 1.5f);
    font_.draw_text(r, "LAN ROOM BROWSER (UDP 37020)", 15.0f, theme.accent,
                    Vec2{rbox.center().x, rbox.y + 24.0f}, TextAnchor::Center);
    if (rooms.empty()) {
        font_.draw_text(r, "Scanning LAN for hosted rooms...", 14.0f, theme.dim, rbox.center(), TextAnchor::Center);
    } else {
        float ry = rbox.y + 52.0f;
        for (size_t i = 0; i < std::min<size_t>(6, rooms.size()); ++i) {
            const auto& rm = rooms[i];
            const Rect rr{rbox.x + 16.0f, ry, rbox.w - 32.0f, 58.0f};
            draw_button(r, rr, rm.name + " [" + upper_copy(rm.mode) + "] " + rm.ip,
                        theme.secondary, theme, rr.contains(mouse_pos), false, false, 14.0f);
            ry += 66.0f;
        }
    }

    font_.draw_text(r, lobby_.status, 14.0f, theme.white, Vec2{panel.x + 40.0f, panel.bottom() - 84.0f}, TextAnchor::MidLeft);
    const Rect back{panel.x + 40.0f, panel.bottom() - 54.0f, 180.0f, 40.0f};
    draw_button(r, back, "BACK (ESC)", theme.dim, theme, back.contains(mouse_pos));
}

UIAction NeonUI::handle_lobby_event(const SDL_Event& ev, const std::vector<net::DiscoveredRoom>& rooms, Vec2 logical_mouse) {
    const Rect panel{70.0f, 46.0f, static_cast<float>(W) - 140.0f, static_cast<float>(H) - 92.0f};
    if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_ESCAPE) {
        play_sfx("ui_click");
        return {UIActionKind::LobbyBack};
    }
    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
        const Rect back{panel.x + 40.0f, panel.bottom() - 54.0f, 180.0f, 40.0f};
        if (back.contains(logical_mouse)) { play_sfx("ui_click"); return {UIActionKind::LobbyBack}; }

        float mx = panel.x + 40.0f;
        for (const auto& mid : multi_mode_order()) {
            if (Rect{mx, panel.y + 74.0f, 160.0f, 36.0f}.contains(logical_mouse)) {
                lobby_.mode = mid;
                play_sfx("ui_click");
                return {};
            }
            mx += 174.0f;
        }
        const Rect p1s{panel.x + 40.0f, panel.y + 130.0f, 240.0f, 38.0f};
        const Rect p2s{panel.x + 300.0f, panel.y + 130.0f, 240.0f, 38.0f};
        if (p1s.contains(logical_mouse)) {
            const auto& so = ship_order();
            auto it = std::find(so.begin(), so.end(), lobby_.p1_ship);
            lobby_.p1_ship = so[(it == so.end() ? 0 : static_cast<size_t>(it - so.begin()) + 1) % so.size()];
            play_sfx("ui_click");
            return {};
        }
        if (p2s.contains(logical_mouse)) {
            const auto& so = ship_order();
            auto it = std::find(so.begin(), so.end(), lobby_.p2_ship);
            lobby_.p2_ship = so[(it == so.end() ? 0 : static_cast<size_t>(it - so.begin()) + 1) % so.size()];
            play_sfx("ui_click");
            return {};
        }
        if (Rect{panel.x + 40.0f, panel.y + 190.0f, 240.0f, 44.0f}.contains(logical_mouse)) {
            play_sfx("ui_click"); return {UIActionKind::LobbyStartLocal2P};
        }
        if (Rect{panel.x + 300.0f, panel.y + 190.0f, 240.0f, 44.0f}.contains(logical_mouse)) {
            play_sfx("ui_click"); return {UIActionKind::LobbyStartAiAlly};
        }
        if (Rect{panel.x + 40.0f, panel.y + 250.0f, 240.0f, 44.0f}.contains(logical_mouse)) {
            play_sfx("ui_click"); return {UIActionKind::LobbyHostToggle};
        }
        if (Rect{panel.x + 300.0f, panel.y + 250.0f, 240.0f, 44.0f}.contains(logical_mouse)) {
            play_sfx("ui_click"); return {UIActionKind::LobbyJoinDirect, lobby_.direct_ip};
        }
        if (lobby_.hosting && lobby_.client_connected &&
            Rect{panel.x + 40.0f, panel.y + 310.0f, 500.0f, 46.0f}.contains(logical_mouse)) {
            play_sfx("ui_click"); return {UIActionKind::LobbyStartP2P};
        }

        const Rect rbox{panel.x + 570.0f, panel.y + 74.0f, 450.0f, 480.0f};
        float ry = rbox.y + 52.0f;
        for (size_t i = 0; i < std::min<size_t>(6, rooms.size()); ++i) {
            if (Rect{rbox.x + 16.0f, ry, rbox.w - 32.0f, 58.0f}.contains(logical_mouse)) {
                play_sfx("ui_click");
                return {UIActionKind::LobbyJoinRoom, rooms[i].ip, static_cast<int>(rooms[i].port)};
            }
            ry += 66.0f;
        }
    }
    return {};
}

// ===========================================================================
// 9. GAME OVER
// ===========================================================================
void NeonUI::draw_gameover(gfx::RendererGL& r, const HudView& world, const SaveData& save, const Theme& theme,
                           bool is_new_high, const std::vector<std::string>& newly_unlocked, Vec2 mouse_pos) {
    (void)save;
    r.fill_rect(Rect{0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H)}, Color3{4, 5, 14}, 190.0f);
    const Rect panel{W * 0.5f - 280.0f, 120.0f, 560.0f, 540.0f};
    const Color3 hdr_col = world.victory ? kGoodEmerald : theme.danger;
    draw_panel(r, panel, theme.void_col, hdr_col, 235.0f, 2.0f, true);

    font_.draw_text(r, world.victory ? "SECTOR CLEARED!" : "SYSTEM OFFLINE", 36.0f, hdr_col,
                    Vec2{panel.center().x, panel.y + 48.0f}, TextAnchor::Center, 255.0f, true, true, hdr_col);
    if (is_new_high) {
        font_.draw_text(r, "NEW HIGH SCORE!", 18.0f, kGoodGold,
                        Vec2{panel.center().x, panel.y + 92.0f}, TextAnchor::Center, 255.0f, true, true, kGoodGold);
    }

    font_.draw_text(r, "SCORE: " + fmt_int(world.score), 28.0f, theme.accent,
                    Vec2{panel.center().x, panel.y + 150.0f}, TextAnchor::Center);
    font_.draw_text(r, "WAVE: " + std::to_string(world.wave) + "   |   KILLS: " + fmt_int(world.kills)
                    + "   |   SHARDS: +" + std::to_string(world.shards_earned),
                    16.0f, theme.white, Vec2{panel.center().x, panel.y + 196.0f}, TextAnchor::Center);

    if (!newly_unlocked.empty()) {
        font_.draw_text(r, "ACHIEVEMENTS UNLOCKED:", 14.0f, kGoodGold,
                        Vec2{panel.center().x, panel.y + 246.0f}, TextAnchor::Center);
        float ay = panel.y + 276.0f;
        for (size_t i = 0; i < std::min<size_t>(4, newly_unlocked.size()); ++i) {
            const auto* ac = find_achievement(newly_unlocked[i]);
            font_.draw_text(r, ac ? ac->name : newly_unlocked[i], 15.0f, kGoodEmerald,
                            Vec2{panel.center().x, ay}, TextAnchor::Center);
            ay += 24.0f;
        }
    }

    const Rect retry_btn{panel.x + 56.0f, panel.bottom() - 88.0f, 210.0f, 50.0f};
    const Rect menu_btn{panel.right() - 266.0f, panel.bottom() - 88.0f, 210.0f, 50.0f};
    draw_button(r, retry_btn, "RETRY (ENTER)", theme.primary, theme, retry_btn.contains(mouse_pos), true);
    draw_button(r, menu_btn, "HANGAR (ESC)", theme.dim, theme, menu_btn.contains(mouse_pos));
}

void NeonUI::draw_telemetry_overlay(gfx::RendererGL& r, std::string_view summary, const Theme& theme) const {
    if (summary.empty()) return;
    const Rect box{16.0f, 186.0f, 580.0f, 64.0f};
    draw_panel(r, box, Color3{6, 8, 18}, kGoodEmerald, 215.0f, 1.0f, false);
    font_.draw_text(r, "TELEMETRY [F3]", 11.0f, kGoodEmerald, Vec2{box.x + 10.0f, box.y + 8.0f},
                    TextAnchor::TopLeft, 240.0f, false, false);
    font_.draw_text(r, summary, 11.5f, theme.white, Vec2{box.x + 10.0f, box.y + 24.0f},
                    TextAnchor::TopLeft, 245.0f, false, false);
}

UIAction NeonUI::handle_gameover_event(const SDL_Event& ev, Vec2 logical_mouse) {
    const Rect panel{W * 0.5f - 280.0f, 120.0f, 560.0f, 540.0f};
    const Rect retry_btn{panel.x + 56.0f, panel.bottom() - 88.0f, 210.0f, 50.0f};
    const Rect menu_btn{panel.right() - 266.0f, panel.bottom() - 88.0f, 210.0f, 50.0f};

    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
        if (retry_btn.contains(logical_mouse)) { play_sfx("ui_click"); return {UIActionKind::Retry}; }
        if (menu_btn.contains(logical_mouse)) { play_sfx("ui_click"); return {UIActionKind::QuitToMenu}; }
    } else if (ev.type == SDL_KEYDOWN) {
        if (ev.key.keysym.sym == SDLK_RETURN || ev.key.keysym.sym == SDLK_r) {
            play_sfx("ui_click");
            return {UIActionKind::Retry};
        }
        if (ev.key.keysym.sym == SDLK_ESCAPE) {
            play_sfx("ui_click");
            return {UIActionKind::QuitToMenu};
        }
    } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
        if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_A) { play_sfx("ui_click"); return {UIActionKind::Retry}; }
        if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_B) { play_sfx("ui_click"); return {UIActionKind::QuitToMenu}; }
    }
    return {};
}

} // namespace nd::ui
