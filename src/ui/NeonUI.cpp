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

std::vector<Vec2> make_rounded_rect_pts(Rect rect, float radius, int segs = 6) {
    std::vector<Vec2> pts;
    const float r = std::clamp(radius, 0.0f, std::min(rect.w, rect.h) * 0.5f);
    if (r <= 0.5f) {
        pts.push_back({rect.x, rect.y});
        pts.push_back({rect.right(), rect.y});
        pts.push_back({rect.right(), rect.bottom()});
        pts.push_back({rect.x, rect.bottom()});
        return pts;
    }
    const float cx[4] = {rect.right() - r, rect.x + r, rect.x + r, rect.right() - r};
    const float cy[4] = {rect.bottom() - r, rect.bottom() - r, rect.y + r, rect.y + r};
    const float a0[4] = {0.0f, kPi * 0.5f, kPi, kPi * 1.5f};
    pts.reserve(static_cast<size_t>(4 * (segs + 1)));
    for (int c = 0; c < 4; ++c) {
        for (int i = 0; i <= segs; ++i) {
            const float a = a0[c] + (kPi * 0.5f) * (static_cast<float>(i) / static_cast<float>(segs));
            pts.push_back({cx[c] + std::cos(a) * r, cy[c] + std::sin(a) * r});
        }
    }
    return pts;
}

void fill_rounded_rect(gfx::RendererGL& r, Rect rect, float radius, Color3 col,
                       float alpha = 255.0f, bool additive = false, float hdr_scale = 1.0f) {
    if (rect.w <= 0.5f || rect.h <= 0.5f) return;
    const auto pts = make_rounded_rect_pts(rect, radius);
    r.fill_poly(pts, col, alpha, additive, hdr_scale);
}

void draw_rounded_rect(gfx::RendererGL& r, Rect rect, float radius, Color3 col,
                       float width = 1.5f, float alpha = 255.0f, bool additive = false, float hdr_scale = 1.0f) {
    if (rect.w <= 0.5f || rect.h <= 0.5f) return;
    const auto pts = make_rounded_rect_pts(rect, radius);
    r.draw_lines(pts, col, true, width, alpha, additive, hdr_scale);
}

void draw_rounded_panel(gfx::RendererGL& r, Rect rect, float radius, Color3 fill, Color3 border,
                        float alpha = 220.0f, float border_w = 1.5f, bool glow = false) {
    fill_rounded_rect(r, rect, radius, fill, alpha);
    if (glow) {
        draw_rounded_rect(r, Rect{rect.x - 1.5f, rect.y - 1.5f, rect.w + 3.0f, rect.h + 3.0f},
                          radius + 1.5f, border, border_w + 1.2f, alpha * 0.32f, true, 1.25f);
    }
    draw_rounded_rect(r, rect, radius, border, border_w, std::min(255.0f, alpha + 35.0f), false, glow ? 1.15f : 1.0f);
}

void draw_rank_pips(gfx::RendererGL& r, float cx, float cy, int rank, int max_rank, Color3 col,
                    const Theme& theme, float pip_w = 22.0f, float pip_h = 6.0f, float gap = 6.0f) {
    if (max_rank <= 0) return;
    const float total_w = max_rank * pip_w + (max_rank > 1 ? (max_rank - 1) * gap : 0.0f);
    float px = cx - total_w * 0.5f;
    for (int i = 0; i < max_rank; ++i) {
        const Rect pr{px, cy - pip_h * 0.5f, pip_w, pip_h};
        const bool filled = i < rank;
        fill_rounded_rect(r, pr, pip_h * 0.5f, filled ? col : nd::lerp(theme.void_col, theme.grid, 0.9f),
                          filled ? 245.0f : 210.0f, false, filled ? 1.15f : 1.0f);
        px += pip_w + gap;
    }
}

void draw_upgrade_emblem(gfx::RendererGL& r, std::string_view cat, Vec2 c, float rad, Color3 col, float t) {
    r.blit_glow(c, col, rad * 1.45f, 80.0f);
    r.fill_circle(c, rad, nd::lerp(kDarkBg, col, 0.14f), 220.0f);
    r.draw_circle(c, rad, col, 1.5f, 180.0f, false, 1.1f);
    if (cat == "offense") {
        // Sharp chevron / dart
        std::vector<Vec2> pts{
            {c.x + rad * 0.52f, c.y},
            {c.x - rad * 0.36f, c.y - rad * 0.42f},
            {c.x - rad * 0.18f, c.y},
            {c.x - rad * 0.36f, c.y + rad * 0.42f},
        };
        r.fill_poly(pts, col, 90.0f);
        r.draw_poly(pts, col, 2.0f, 245.0f, false, 1.2f);
    } else if (cat == "defense") {
        // Hexagon shield
        std::vector<Vec2> pts;
        for (int i = 0; i < 6; ++i) {
            float a = kPi * 0.5f + static_cast<float>(i) * (kPi / 3.0f);
            pts.push_back({c.x + std::cos(a) * rad * 0.50f, c.y + std::sin(a) * rad * 0.50f});
        }
        r.fill_poly(pts, col, 90.0f);
        r.draw_poly(pts, col, 2.0f, 245.0f, false, 1.2f);
    } else if (cat == "tech") {
        // Rotating diamond + core
        const float rot = t * 0.8f;
        std::vector<Vec2> pts;
        for (int i = 0; i < 4; ++i) {
            float a = rot + static_cast<float>(i) * (kPi * 0.5f);
            pts.push_back({c.x + std::cos(a) * rad * 0.52f, c.y + std::sin(a) * rad * 0.52f});
        }
        r.fill_poly(pts, col, 85.0f);
        r.draw_poly(pts, col, 2.0f, 245.0f, false, 1.2f);
        r.fill_circle(c, rad * 0.16f, Color3{255, 255, 255}, 220.0f);
    } else {
        // Mobility: dual wing arrows
        std::vector<Vec2> pts{
            {c.x + rad * 0.50f, c.y},
            {c.x - rad * 0.25f, c.y - rad * 0.42f},
            {c.x - rad * 0.05f, c.y},
            {c.x - rad * 0.25f, c.y + rad * 0.42f},
        };
        r.draw_poly(pts, col, 2.0f, 245.0f, false, 1.2f);
        r.draw_circle(c, rad * 0.68f, col, 1.0f, 120.0f);
    }
}

void draw_neon_title(gfx::RendererGL& r, const FontAtlas& font, std::string_view text, float px,
                     Color3 primary, Color3 secondary, Vec2 center) {
    font.draw_text(r, text, px, secondary, Vec2{center.x + 2.5f, center.y + 1.5f},
                   TextAnchor::Center, 130.0f, false, false);
    font.draw_text(r, text, px, primary, center, TextAnchor::Center, 255.0f, true, true, primary);
}

} // namespace

void NeonUI::init(gfx::RendererGL* renderer, PromptAtlas* prompts, SynthEngine* audio) {
    prompts_ = prompts;
    audio_ = audio;
    font_.init(renderer, 40.0f);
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
    const float rad = std::min(12.0f, std::min(rect.w, rect.h) * 0.25f);
    draw_rounded_panel(r, rect, rad, fill, border, alpha, border_w, glow);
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
    const float rad = (rect.h <= 44.0f) ? (rect.h * 0.5f) : 12.0f;
    draw_rounded_panel(r, rect, rad, fill, border, active ? 235.0f : 210.0f,
                       (active || hovered || focused) ? 2.0f : 1.1f, active || hovered || focused);

    Vec2 text_pos = rect.center();
    if (!prompt_token.empty() && prompts_ != nullptr && prompts_->has_icon(prompt_fam, prompt_token)) {
        auto ic = prompts_->get_icon(prompt_fam, prompt_token);
        const float iw = static_cast<float>(ic->scaled_width(static_cast<int>(prompt_size)));
        draw_prompt_icon(r, prompt_fam, prompt_token, Vec2{rect.x + 20.0f + iw * 0.5f, rect.center().y}, prompt_size);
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
    const float rad = h * 0.5f;
    fill_rounded_rect(r, Rect{bx, y, bw, h}, rad, lerp_c(theme.void_col, theme.grid, 0.8f), 220.0f);
    const float fw = bw * nd::clamp(ratio, 0.0f, 1.0f);
    if (fw > 4.0f) {
        fill_rounded_rect(r, Rect{bx, y, fw, h}, rad, col, 245.0f, false, 1.15f);
    }
    draw_rounded_rect(r, Rect{bx, y, bw, h}, rad, theme.grid_bright, 1.0f, 180.0f);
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
        draw_rounded_panel(r, pad_rect, 16.0f, theme.void_col, kGoodEmerald, 205.0f, 1.0f, false);
        const std::string tag = gamepad_connected_
            ? ("PAD: " + upper_copy(fam))
            : ("PROMPTS: " + upper_copy(fam));
        draw_inline_prompts(r, {{"a", tag}}, pad_rect.center(), fam, 18.0f, 12.0f, kGoodEmerald);
    }

    const Rect shard_rect{static_cast<float>(W) - 220.0f, 22.0f, 196.0f, 34.0f};
    draw_rounded_panel(r, shard_rect, 17.0f, theme.void_col, theme.accent, 210.0f, 1.5f, true);
    font_.draw_text(r, "SHARDS  " + fmt_int(save.shards), 15.0f, theme.accent, shard_rect.center(),
                    TextAnchor::Center, 255.0f, true, true, theme.accent);

    const float pulse = 0.5f + 0.5f * std::sin(t_ * 2.6f);
    const Color3 title_col = lerp_c(theme.primary, theme.white, 0.25f + 0.25f * pulse);
    draw_neon_title(r, font_, kTitle, 64.0f, title_col, theme.secondary, Vec2{W * 0.5f, 64.0f});
    font_.draw_text(r, "HYPER-ARCADE TWIN-STICK VECTOR ROGUELITE", 16.0f, theme.dim,
                    Vec2{W * 0.5f, 110.0f}, TextAnchor::Center);

    const auto& sel_mode_cfg = get_mode(save.selected_mode);
    const Rect badge_rect{W * 0.5f - 410.0f, 132.0f, 820.0f, 34.0f};
    draw_rounded_panel(r, badge_rect, 17.0f, theme.void_col, theme.grid_bright, 190.0f, 1.0f, false);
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
    r.fill_rect(Rect{0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H)}, Color3{4, 5, 14}, 228.0f);
    draw_neon_title(r, font_, "SYSTEM UPGRADE  //  LEVEL " + std::to_string(world.level),
                    32.0f, theme.primary, theme.secondary, Vec2{W * 0.5f, 94.0f});

    const std::string sub_fam = gamepad_connected_ ? gamepad_family_ : "keyboard";
    if (gamepad_connected_) {
        draw_inline_prompts(r, {{"dpad", "Navigate"}, {"a", "Install Card"}},
                            Vec2{W * 0.5f, 138.0f}, sub_fam, 20.0f, 14.0f, theme.dim);
    } else {
        draw_inline_prompts(r, {{"1", ""}, {"2", ""}, {"3", "Quick Pick  |"}, {"lmb", "Click Card"}},
                            Vec2{W * 0.5f, 138.0f}, "keyboard", 20.0f, 14.0f, theme.dim);
    }

    const float cw = 290.0f, ch = 368.0f, gap = 26.0f;
    const size_t n = std::min<size_t>(3, world.upgrade_choices.size());
    const float total_w = n * cw + (n > 1 ? (n - 1) * gap : 0.0f);
    float x = (static_cast<float>(W) - total_w) * 0.5f;

    std::vector<HitItem> hits;
    for (size_t i = 0; i < n; ++i) {
        hits.push_back({std::to_string(i), Rect{x, 186.0f, cw, ch}});
        x += cw + gap;
    }
    const std::string hov = update_hover(hits, mouse_pos, "upgrade");

    x = (static_cast<float>(W) - total_w) * 0.5f;
    const char* key_tokens[3] = {"1", "2", "3"};
    for (size_t i = 0; i < n; ++i) {
        const Rect card{x, 186.0f, cw, ch};
        const auto* ucfg = find_upgrade(world.upgrade_choices[i]);
        const Color3 col = ucfg ? ucfg->color : theme.primary;
        const bool is_hov = (hov == std::to_string(i));
        draw_rounded_panel(r, card, 14.0f, lerp_c(theme.void_col, col, is_hov ? 0.18f : 0.08f),
                           col, 238.0f, is_hov ? 2.5f : 1.5f, is_hov);

        // Top-left keycap icon & top-right category tag
        draw_prompt_icon(r, "keyboard", key_tokens[i], Vec2{card.x + 28.0f, card.y + 26.0f}, 22.0f);
        const std::string cat_lbl = ucfg ? upper_copy(ucfg->category) : "MODULE";
        font_.draw_text(r, cat_lbl, 12.0f, col, Vec2{card.right() - 18.0f, card.y + 26.0f}, TextAnchor::MidRight);

        // Category emblem
        draw_upgrade_emblem(r, ucfg ? ucfg->category : "offense", Vec2{card.center().x, card.y + 92.0f}, 30.0f, col, t_);

        // Name + status + rank pips
        font_.draw_text(r, ucfg ? ucfg->name : world.upgrade_choices[i], 20.0f, theme.white,
                        Vec2{card.center().x, card.y + 150.0f}, TextAnchor::Center, 255.0f, true, is_hov, col);

        int cur_stacks = 0;
        for (const auto& [uid, cnt] : world.upgrades) {
            if (uid == world.upgrade_choices[i]) cur_stacks = cnt;
        }
        const int max_s = ucfg ? ucfg->max_stacks : 4;
        const std::string rank_str = (cur_stacks == 0)
            ? ("NEW MODULE  |  MAX " + std::to_string(max_s))
            : ((cur_stacks >= max_s)
                ? ("OVERCLOCK +" + std::to_string(cur_stacks - max_s + 1))
                : ("RANK " + std::to_string(cur_stacks + 1) + " / " + std::to_string(max_s)));
        font_.draw_text(r, rank_str, 12.0f, kGoodGold, Vec2{card.center().x, card.y + 178.0f}, TextAnchor::Center);
        draw_rank_pips(r, card.center().x, card.y + 202.0f, std::min(cur_stacks + 1, max_s), max_s,
                       theme.white, theme, 24.0f, 6.0f, 7.0f);

        if (ucfg) {
            const auto lines = font_.wrap_text(ucfg->desc, 14.0f, cw - 36.0f);
            float ly = card.y + 244.0f;
            for (const auto& ln : lines) {
                font_.draw_text(r, ln, 14.0f, theme.white, Vec2{card.center().x, ly}, TextAnchor::Center);
                ly += 20.0f;
            }
        }

        // Bottom install prompt
        if (is_hov) {
            draw_inline_prompts(r, {{"lmb", "CLICK TO INSTALL"}},
                                Vec2{card.center().x, card.bottom() - 26.0f}, "keyboard", 18.0f, 13.0f, theme.white);
        } else {
            draw_inline_prompts(r, {{key_tokens[i], "INSTALL"}},
                                Vec2{card.center().x, card.bottom() - 26.0f}, "keyboard", 18.0f, 13.0f, col);
        }
        x += cw + gap;
    }
}

UIAction NeonUI::handle_upgrade_event(const SDL_Event& ev, const HudView& world, Vec2 logical_mouse) {
    const size_t n = std::min<size_t>(3, world.upgrade_choices.size());
    const float cw = 290.0f, ch = 368.0f, gap = 26.0f;
    const float total_w = n * cw + (n > 1 ? (n - 1) * gap : 0.0f);
    float x = (static_cast<float>(W) - total_w) * 0.5f;

    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
        for (size_t i = 0; i < n; ++i) {
            if (Rect{x, 186.0f, cw, ch}.contains(logical_mouse)) {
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
    r.fill_rect(Rect{0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H)}, Color3{4, 5, 14}, 210.0f);
    const Rect panel{36.0f, 24.0f, static_cast<float>(W) - 72.0f, static_cast<float>(H) - 48.0f};
    draw_rounded_panel(r, panel, 16.0f, theme.void_col, theme.primary, 240.0f, 2.0f, true);

    const std::string hdr = "BUILD & SYNERGY MATRIX  //  " + upper_copy(world.ship_id) + " | LVL " + std::to_string(world.level);
    font_.draw_text(r, hdr, 24.0f, theme.primary, Vec2{panel.x + 28.0f, panel.y + 34.0f},
                    TextAnchor::MidLeft, 255.0f, true, true, theme.primary);

    const Rect close_btn{panel.right() - 216.0f, panel.y + 16.0f, 192.0f, 36.0f};
    draw_button(r, close_btn, "RESUME [TAB/ESC]", theme.primary, theme, close_btn.contains(mouse_pos), false, false, 14.0f);
    r.draw_line(Vec2{panel.x + 24.0f, panel.y + 62.0f}, Vec2{panel.right() - 24.0f, panel.y + 62.0f}, theme.grid_bright, 1.0f, 180.0f);

    // Left Sidebar: LIVE TELEMETRY
    const Rect side{panel.x + 24.0f, panel.y + 78.0f, 276.0f, panel.h - 102.0f};
    draw_rounded_panel(r, side, 12.0f, kDarkBg, theme.grid_bright, 220.0f, 1.2f);
    font_.draw_text(r, "LIVE TELEMETRY", 15.0f, kGoodGold, Vec2{side.center().x, side.y + 22.0f}, TextAnchor::Center);

    const auto& scfg = get_ship(world.ship_id);
    const Color3 scol = theme.color_by_key(scfg.color_key);
    const auto spts = rotate_poly(scfg.shape, Vec2{side.center().x, side.y + 72.0f}, t_ * 0.45f, 1.4f);
    r.blit_glow(Vec2{side.center().x, side.y + 72.0f}, scol, 34.0f, 70.0f);
    r.fill_poly(spts, scol, 45.0f);
    r.draw_poly(spts, scol, 2.0f, 255.0f, false, 1.2f);

    char b_spd[24]{}, b_fr[24]{}, b_dmg[24]{}, b_dc[24]{}, b_sr[24]{};
    std::snprintf(b_spd, sizeof(b_spd), "%.1f px/s", world.stat_speed);
    std::snprintf(b_fr, sizeof(b_fr), "%.1f /s", world.stat_fire_rate);
    std::snprintf(b_dmg, sizeof(b_dmg), "%.2f", world.stat_damage);
    std::snprintf(b_dc, sizeof(b_dc), "%.2fs", world.stat_dash_cd);
    std::snprintf(b_sr, sizeof(b_sr), "%.2fs", world.stat_shield_regen);
    const std::pair<const char*, std::string> rows[] = {
        {"MOVE SPEED", b_spd},
        {"FIRE RATE", b_fr},
        {"DAMAGE", b_dmg},
        {"PROJECTILES", std::to_string(world.stat_pellets)},
        {"PIERCE", std::to_string(world.stat_pierce)},
        {"RICOCHET", std::to_string(world.stat_ricochet) + " bounce"},
        {"DASH CD", b_dc},
        {"MAGNET PULL", std::to_string(world.stat_magnet_radius) + " px"},
        {"EMP RADIUS", std::to_string(world.stat_emp_radius) + " px"},
        {"SHD REGEN", b_sr},
    };
    float ry = side.y + 118.0f;
    for (int i = 0; i < 10; ++i) {
        const Rect rr{side.x + 14.0f, ry, side.w - 28.0f, 34.0f};
        fill_rounded_rect(r, rr, 6.0f, lerp_c(theme.void_col, theme.grid, 0.75f), 210.0f);
        font_.draw_text(r, rows[i].first, 12.0f, theme.dim, Vec2{rr.x + 10.0f, rr.center().y}, TextAnchor::MidLeft);
        font_.draw_text(r, rows[i].second, 13.0f, theme.white, Vec2{rr.right() - 10.0f, rr.center().y}, TextAnchor::MidRight);
        ry += 44.0f;
    }
    font_.draw_text(r, "RUN SHARDS: +" + std::to_string(world.shards_earned), 14.0f, kGoodGold,
                    Vec2{side.center().x, side.bottom() - 26.0f}, TextAnchor::Center);

    // Right Top: 5x2 Combat Modules grid
    const float rx = side.right() + 24.0f;
    const float rw = panel.right() - 24.0f - rx;
    font_.draw_text(r, "COMBAT MODULES   (RANK 2+ UNLOCKS SYNERGIES)", 14.0f, theme.white,
                    Vec2{rx, panel.y + 84.0f}, TextAnchor::MidLeft);

    const float gap = 10.0f;
    const float cw = (rw - 4.0f * gap) / 5.0f;
    const float ch = 96.0f;
    const auto& upgs = upgrades();
    for (size_t i = 0; i < std::min<size_t>(10, upgs.size()); ++i) {
        const auto& u = upgs[i];
        int stacks = 0;
        for (const auto& [uid, cnt] : world.upgrades) {
            if (uid == u.id) stacks = cnt;
        }
        const int col_i = static_cast<int>(i % 5);
        const int row_i = static_cast<int>(i / 5);
        const Rect cr{rx + col_i * (cw + gap), panel.y + 104.0f + row_i * (ch + gap), cw, ch};
        draw_rounded_panel(r, cr, 10.0f, stacks > 0 ? lerp_c(kDarkBg, u.color, 0.12f) : kDarkBg,
                           stacks > 0 ? u.color : theme.grid, 220.0f, stacks > 0 ? 1.8f : 1.0f, stacks > 0);
        font_.draw_text(r, u.name, 12.0f, stacks > 0 ? theme.white : theme.dim,
                        Vec2{cr.center().x, cr.y + 18.0f}, TextAnchor::Center);
        font_.draw_text(r, upper_copy(u.category), 10.0f, stacks > 0 ? u.color : theme.dim,
                        Vec2{cr.center().x, cr.y + 34.0f}, TextAnchor::Center);
        font_.draw_text(r, "x" + std::to_string(stacks) + " / " + std::to_string(u.max_stacks), 15.0f,
                        stacks > 0 ? u.color : theme.dim, Vec2{cr.center().x, cr.y + 56.0f}, TextAnchor::Center);
        draw_rank_pips(r, cr.center().x, cr.bottom() - 16.0f, std::min(stacks, u.max_stacks), u.max_stacks,
                       u.color, theme, 16.0f, 5.0f, 4.0f);
    }

    // Right Bottom: 5 Synergy Evolutions
    const float syn_hdr_y = panel.y + 324.0f;
    font_.draw_text(r, "SYNERGY EVOLUTIONS   (REQUIRES BOTH PARENTS AT RANK 2+)", 14.0f, kGoodGold,
                    Vec2{rx, syn_hdr_y}, TextAnchor::MidLeft);

    auto get_stacks = [&](std::string_view uid) {
        for (const auto& [id, cnt] : world.upgrades) {
            if (id == uid) return cnt;
        }
        return 0;
    };
    float sy = syn_hdr_y + 18.0f;
    for (const auto& syn : synergies()) {
        const bool active = std::find(world.synergies.begin(), world.synergies.end(), syn.id) != world.synergies.end();
        const int sa = get_stacks(syn.parent_a);
        const int sb = get_stacks(syn.parent_b);
        const bool partial = !active && (sa > 0 || sb > 0);
        const Color3 b_col = active ? syn.color : (partial ? kGoodGold : theme.grid);
        const Rect sr{rx, sy, rw, 64.0f};
        draw_rounded_panel(r, sr, 10.0f, active ? lerp_c(kDarkBg, syn.color, 0.16f) : kDarkBg,
                           b_col, 225.0f, active ? 2.0f : 1.1f, active);

        // Parent badges
        const Rect ba{sr.x + 12.0f, sr.y + 15.0f, 108.0f, 34.0f};
        const Rect bb{ba.right() + 18.0f, sr.y + 15.0f, 108.0f, 34.0f};
        draw_rounded_panel(r, ba, 7.0f, kDarkBg, sa >= 2 ? syn.color : (sa > 0 ? kGoodGold : theme.grid), 210.0f, 1.2f);
        draw_rounded_panel(r, bb, 7.0f, kDarkBg, sb >= 2 ? syn.color : (sb > 0 ? kGoodGold : theme.grid), 210.0f, 1.2f);
        font_.draw_text(r, upper_copy(syn.parent_a) + " " + std::to_string(std::min(sa, 2)) + "/2", 11.0f,
                        sa > 0 ? theme.white : theme.dim, ba.center(), TextAnchor::Center);
        font_.draw_text(r, "+", 13.0f, theme.dim, Vec2{ba.right() + 9.0f, sr.center().y}, TextAnchor::Center);
        font_.draw_text(r, upper_copy(syn.parent_b) + " " + std::to_string(std::min(sb, 2)) + "/2", 11.0f,
                        sb > 0 ? theme.white : theme.dim, bb.center(), TextAnchor::Center);

        const float tx = bb.right() + 18.0f;
        font_.draw_text(r, syn.name, 15.0f, active ? theme.white : syn.color, Vec2{tx, sr.y + 20.0f}, TextAnchor::MidLeft);
        font_.draw_text(r, syn.desc, 12.0f, theme.dim, Vec2{tx, sr.y + 44.0f}, TextAnchor::MidLeft);

        const Rect pill{sr.right() - 120.0f, sr.y + 16.0f, 104.0f, 32.0f};
        const std::string p_lbl = active ? "EVOLVED!" : (partial ? "PARTIAL" : "LOCKED");
        draw_rounded_panel(r, pill, 16.0f, active ? lerp_c(kDarkBg, syn.color, 0.25f) : kDarkBg, b_col, 220.0f, 1.2f, active);
        font_.draw_text(r, p_lbl, 12.0f, active ? theme.white : b_col, pill.center(), TextAnchor::Center);
        sy += 72.0f;
    }
}

UIAction NeonUI::handle_build_tree_event(const SDL_Event& ev, Vec2 logical_mouse) {
    const Rect panel{36.0f, 24.0f, static_cast<float>(W) - 72.0f, static_cast<float>(H) - 48.0f};
    const Rect close_btn{panel.right() - 216.0f, panel.y + 16.0f, 192.0f, 36.0f};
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
    r.fill_rect(Rect{0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H)}, Color3{4, 5, 14}, 210.0f);
    const Rect panel{36.0f, 24.0f, static_cast<float>(W) - 72.0f, static_cast<float>(H) - 48.0f};
    draw_rounded_panel(r, panel, 16.0f, theme.void_col, kGoodGold, 240.0f, 2.0f, true);

    draw_neon_title(r, font_, "NEON ARMORY  //  META-SYSTEMS", 24.0f, kGoodGold, theme.secondary,
                    Vec2{panel.x + 258.0f, panel.y + 34.0f});

    const Rect shard_pill{panel.right() - 404.0f, panel.y + 16.0f, 196.0f, 36.0f};
    draw_rounded_panel(r, shard_pill, 18.0f, kDarkBg, kGoodGold, 220.0f, 1.4f);
    font_.draw_text(r, "SHARDS: " + fmt_int(save.shards), 15.0f, kGoodGold, shard_pill.center(), TextAnchor::Center);

    const Rect back{panel.right() - 190.0f, panel.y + 16.0f, 166.0f, 36.0f};
    draw_button(r, back, "BACK [ESC]", theme.primary, theme, back.contains(mouse_pos), false, false, 14.0f);
    r.draw_line(Vec2{panel.x + 24.0f, panel.y + 62.0f}, Vec2{panel.right() - 24.0f, panel.y + 62.0f}, theme.grid_bright, 1.0f, 180.0f);

    // Top row: 5 Vertical Meta-System cards
    const auto& metas = meta_upgrades();
    const float gap = 16.0f;
    const float mw = (panel.w - 48.0f - gap * 4.0f) / 5.0f;
    const float mh = 296.0f;
    float mx = panel.x + 24.0f;
    const float my = panel.y + 80.0f;

    std::vector<HitItem> hits;
    for (size_t i = 0; i < metas.size(); ++i) {
        const Rect card{mx + static_cast<float>(i) * (mw + gap), my, mw, mh};
        hits.push_back({"meta:" + metas[i].id, Rect{card.x + 16.0f, card.bottom() - 52.0f, card.w - 32.0f, 36.0f}});
    }
    hits.push_back({"back", back});
    const std::string hov = update_hover(hits, mouse_pos, "armory");

    for (size_t i = 0; i < metas.size(); ++i) {
        const auto& m = metas[i];
        const Rect card{mx + static_cast<float>(i) * (mw + gap), my, mw, mh};
        const int rank = save.get_meta_rank(m.id);
        const auto cost = save.get_meta_cost(m.id);
        const bool card_hov = card.contains(mouse_pos);
        draw_rounded_panel(r, card, 14.0f, card_hov ? lerp_c(kDarkBg, m.color, 0.14f) : kDarkBg,
                           m.color, 225.0f, card_hov ? 2.0f : 1.4f, card_hov || rank > 0);

        font_.draw_text(r, m.name, 15.0f, theme.white, Vec2{card.center().x, card.y + 28.0f},
                        TextAnchor::Center, 255.0f, true, card_hov, m.color);
        font_.draw_text(r, "RANK " + std::to_string(rank) + " / " + std::to_string(m.max_rank), 13.0f,
                        m.color, Vec2{card.center().x, card.y + 54.0f}, TextAnchor::Center);
        draw_rank_pips(r, card.center().x, card.y + 78.0f, rank, m.max_rank, m.color, theme, 24.0f, 6.0f, 6.0f);

        const auto dlines = font_.wrap_text(m.desc, 13.0f, card.w - 28.0f);
        float dy = card.y + 118.0f;
        for (const auto& ln : dlines) {
            font_.draw_text(r, ln, 13.0f, theme.dim, Vec2{card.center().x, dy}, TextAnchor::Center);
            dy += 20.0f;
        }

        const Rect buy_btn{card.x + 16.0f, card.bottom() - 52.0f, card.w - 32.0f, 36.0f};
        const std::string blbl = cost.has_value() ? ("UPGRADE  " + std::to_string(*cost)) : "MAXED";
        const bool can_buy = cost.has_value() && save.shards >= *cost;
        draw_button(r, buy_btn, blbl, can_buy ? m.color : theme.dim, theme,
                    hov == ("meta:" + m.id) && can_buy, can_buy && hov == ("meta:" + m.id), false, 13.0f);
    }

    // Bottom section: Career Achievements (2x4 grid)
    const float ach_hdr_y = my + mh + 24.0f;
    font_.draw_text(r, "CAREER ACHIEVEMENTS   (" + std::to_string(save.achievements.size()) + " / "
                    + std::to_string(achievements().size()) + " UNLOCKED)",
                    15.0f, theme.primary, Vec2{panel.x + 24.0f, ach_hdr_y}, TextAnchor::MidLeft);

    const auto& achs = achievements();
    const float agap = 14.0f;
    const float aw = (panel.w - 48.0f - agap * 3.0f) / 4.0f;
    const float ah = 126.0f;
    const float ay0 = ach_hdr_y + 20.0f;
    for (size_t i = 0; i < std::min<size_t>(8, achs.size()); ++i) {
        const auto& ach = achs[i];
        const bool unlocked = save.has_achievement(ach.id);
        const int col_i = static_cast<int>(i % 4);
        const int row_i = static_cast<int>(i / 4);
        const Rect ar{panel.x + 24.0f + col_i * (aw + agap), ay0 + row_i * (ah + agap), aw, ah};
        draw_rounded_panel(r, ar, 10.0f, unlocked ? lerp_c(kDarkBg, ach.color, 0.14f) : kDarkBg,
                           unlocked ? ach.color : theme.grid, 220.0f, unlocked ? 1.8f : 1.0f, unlocked);
        font_.draw_text(r, ach.name, 14.0f, unlocked ? theme.white : theme.dim,
                        Vec2{ar.x + 14.0f, ar.y + 22.0f}, TextAnchor::MidLeft);
        const std::string badge = unlocked ? "UNLOCKED" : ("+" + std::to_string(ach.reward_shards) + " SHD");
        font_.draw_text(r, badge, 11.0f, unlocked ? ach.color : kGoodGold,
                        Vec2{ar.right() - 14.0f, ar.y + 22.0f}, TextAnchor::MidRight);

        const auto alines = font_.wrap_text(ach.desc, 12.0f, ar.w - 28.0f);
        float aly = ar.y + 52.0f;
        for (const auto& ln : alines) {
            font_.draw_text(r, ln, 12.0f, theme.dim, Vec2{ar.x + 14.0f, aly}, TextAnchor::MidLeft);
            aly += 18.0f;
        }
    }
}

UIAction NeonUI::handle_armory_event(const SDL_Event& ev, SaveData& save, Vec2 logical_mouse) {
    const Rect panel{36.0f, 24.0f, static_cast<float>(W) - 72.0f, static_cast<float>(H) - 48.0f};
    const Rect back{panel.right() - 190.0f, panel.y + 16.0f, 166.0f, 36.0f};
    if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_ESCAPE) {
        play_sfx("ui_click");
        return {UIActionKind::CloseOverlay};
    }
    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
        if (back.contains(logical_mouse)) {
            play_sfx("ui_click");
            return {UIActionKind::CloseOverlay};
        }
        const auto& metas = meta_upgrades();
        const float gap = 16.0f;
        const float mw = (panel.w - 48.0f - gap * 4.0f) / 5.0f;
        const float mh = 296.0f;
        const float mx = panel.x + 24.0f;
        const float my = panel.y + 80.0f;
        for (size_t i = 0; i < metas.size(); ++i) {
            const Rect card{mx + static_cast<float>(i) * (mw + gap), my, mw, mh};
            const Rect buy_btn{card.x + 16.0f, card.bottom() - 52.0f, card.w - 32.0f, 36.0f};
            if (buy_btn.contains(logical_mouse)) {
                if (save.buy_meta_upgrade(metas[i].id)) {
                    play_sfx("armory_buy");
                    return {UIActionKind::BuyMetaUpgrade, metas[i].id};
                }
            }
        }
    }
    return {};
}

// ===========================================================================
// 6. TACTICAL CODEX
// ===========================================================================
void NeonUI::draw_codex(gfx::RendererGL& r, const Theme& theme, Vec2 mouse_pos) {
    r.fill_rect(Rect{0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H)}, Color3{4, 5, 14}, 210.0f);
    const Rect panel{36.0f, 24.0f, static_cast<float>(W) - 72.0f, static_cast<float>(H) - 48.0f};
    draw_rounded_panel(r, panel, 16.0f, theme.void_col, kGoodEmerald, 240.0f, 2.0f, true);

    draw_neon_title(r, font_, "TACTICAL CODEX  //  THREAT INTEL & CONTROLS", 24.0f, kGoodEmerald, theme.primary,
                    Vec2{panel.x + 332.0f, panel.y + 34.0f});
    const Rect back{panel.right() - 190.0f, panel.y + 16.0f, 166.0f, 36.0f};
    draw_button(r, back, "BACK [ESC]", kGoodEmerald, theme, back.contains(mouse_pos), false, false, 14.0f);
    r.draw_line(Vec2{panel.x + 24.0f, panel.y + 62.0f}, Vec2{panel.right() - 24.0f, panel.y + 62.0f}, theme.grid_bright, 1.0f, 180.0f);

    // Left: GOOD // COLLECTIBLES
    const Rect good_box{panel.x + 24.0f, panel.y + 78.0f, 344.0f, 460.0f};
    draw_rounded_panel(r, good_box, 12.0f, kDarkBg, kGoodEmerald, 220.0f, 1.4f);
    font_.draw_text(r, "GOOD  //  COLLECTIBLES", 14.0f, kGoodEmerald, Vec2{good_box.center().x, good_box.y + 22.0f}, TextAnchor::Center);

    struct CodexItem {
        const char* title;
        const char* desc;
        Color3 col;
    };
    const CodexItem good_items[4] = {
        {"XP STAR", "Emerald spinning star; pulled by magnet for upgrades.", kGoodEmerald},
        {"MEGA CRYSTAL", "Gold prism merging excess XP shards cleanly.", kGoodGold},
        {"POWERUP CAPSULE", "Pulsing badge with +SPD / RAPID / SHD+ / EMP+ tag.", Color3{70, 240, 255}},
        {"NEON SHARD", "Meta-currency from elites & bosses for the Armory.", kGoodGold},
    };
    float gy = good_box.y + 44.0f;
    for (int i = 0; i < 4; ++i) {
        const Rect cr{good_box.x + 14.0f, gy, good_box.w - 28.0f, 94.0f};
        draw_rounded_panel(r, cr, 10.0f, Color3{8, 12, 24}, theme.grid_bright, 210.0f, 1.0f);
        const Vec2 ic{cr.x + 32.0f, cr.center().y};
        const Color3 c = good_items[i].col;
        r.blit_glow(ic, c, 24.0f, 70.0f);
        if (i == 0) {
            std::vector<Vec2> pts;
            for (int k = 0; k < 8; ++k) {
                float a = t_ * 1.5f + k * (kPi * 0.25f);
                float rad = (k % 2 == 0) ? 12.0f : 5.0f;
                pts.push_back({ic.x + std::cos(a) * rad, ic.y + std::sin(a) * rad});
            }
            r.fill_poly(pts, c, 120.0f);
            r.draw_poly(pts, c, 1.8f, 255.0f);
        } else if (i == 1) {
            std::vector<Vec2> pts{{ic.x, ic.y - 12}, {ic.x + 12, ic.y}, {ic.x, ic.y + 12}, {ic.x - 12, ic.y}};
            r.fill_poly(pts, c, 110.0f);
            r.draw_poly(pts, c, 2.0f, 255.0f);
            r.fill_circle(ic, 3.0f, Color3{255, 255, 255}, 240.0f);
        } else if (i == 2) {
            r.fill_circle(ic, 12.0f, c, 80.0f);
            r.draw_circle(ic, 12.0f, c, 2.0f, 255.0f);
            font_.draw_text(r, "+SPD", 9.0f, theme.white, Vec2{ic.x, ic.y - 18.0f}, TextAnchor::Center);
        } else {
            std::vector<Vec2> pts{{ic.x, ic.y - 13}, {ic.x + 9, ic.y}, {ic.x, ic.y + 13}, {ic.x - 9, ic.y}};
            r.fill_poly(pts, c, 120.0f);
            r.draw_poly(pts, c, 2.0f, 255.0f);
        }
        font_.draw_text(r, good_items[i].title, 14.0f, theme.white, Vec2{cr.x + 62.0f, cr.y + 22.0f}, TextAnchor::MidLeft);
        const auto lines = font_.wrap_text(good_items[i].desc, 12.0f, cr.w - 76.0f);
        float ly = cr.y + 48.0f;
        for (const auto& ln : lines) {
            font_.draw_text(r, ln, 12.0f, theme.dim, Vec2{cr.x + 62.0f, ly}, TextAnchor::MidLeft);
            ly += 17.0f;
        }
        gy += 102.0f;
    }

    // Right: BAD // HOSTILES & HAZARDS (2x4 grid)
    const Rect bad_box{good_box.right() + 20.0f, panel.y + 78.0f, panel.right() - 24.0f - (good_box.right() + 20.0f), 460.0f};
    draw_rounded_panel(r, bad_box, 12.0f, kDarkBg, theme.danger, 220.0f, 1.4f);
    font_.draw_text(r, "BAD  //  HOSTILES & HAZARDS", 14.0f, theme.danger, Vec2{bad_box.center().x, bad_box.y + 22.0f}, TextAnchor::Center);

    const CodexItem bad_items[8] = {
        {"DRONE", "Relentless hex chaser; dark core silhouette.", Color3{255, 65, 165}},
        {"TANK", "Armored diamond with multi-HP bar.", Color3{255, 200, 60}},
        {"VIPER", "Pauses, charges nose glow, then lunges fast.", Color3{255, 75, 95}},
        {"SNIPER", "Grows charge orb + converging laser before firing.", Color3{255, 100, 210}},
        {"SPLITTER", "Octagon that bursts into fast mini-swarmers.", Color3{185, 85, 255}},
        {"WEAVER", "Minelayer that deploys proximity hazards.", Color3{255, 145, 55}},
        {"PROXIMITY MINE", "Red hazard X-core + dashed trigger perimeter.", Color3{255, 65, 80}},
        {"ENEMY SHOT", "Bright orange-red ring + white core; graze for bonus!", Color3{255, 110, 45}},
    };
    const float bgap = 12.0f;
    const float bw = (bad_box.w - 28.0f - bgap) * 0.5f;
    const float bh = 94.0f;
    for (int i = 0; i < 8; ++i) {
        const int col_i = i % 2;
        const int row_i = i / 2;
        const Rect cr{bad_box.x + 14.0f + col_i * (bw + bgap), bad_box.y + 44.0f + row_i * (bh + 8.0f), bw, bh};
        draw_rounded_panel(r, cr, 10.0f, Color3{8, 12, 24}, theme.grid_bright, 210.0f, 1.0f);
        const Vec2 ic{cr.x + 32.0f, cr.center().y};
        const Color3 c = bad_items[i].col;
        r.blit_glow(ic, c, 22.0f, 65.0f);
        if (i == 0 || i == 4 || i == 5) {
            const int sides = (i == 0) ? 6 : (i == 4 ? 8 : 5);
            std::vector<Vec2> pts;
            for (int k = 0; k < sides; ++k) {
                float a = static_cast<float>(k) * (2.0f * kPi / static_cast<float>(sides));
                pts.push_back({ic.x + std::cos(a) * 11.0f, ic.y + std::sin(a) * 11.0f});
            }
            r.fill_poly(pts, Color3{14, 8, 22}, 220.0f);
            r.draw_poly(pts, c, 2.0f, 255.0f);
        } else if (i == 1) {
            std::vector<Vec2> pts{{ic.x, ic.y - 12}, {ic.x + 12, ic.y}, {ic.x, ic.y + 12}, {ic.x - 12, ic.y}};
            r.fill_poly(pts, c, 70.0f);
            r.draw_poly(pts, c, 2.2f, 255.0f);
        } else if (i == 2 || i == 3) {
            std::vector<Vec2> pts{{ic.x + 12, ic.y}, {ic.x - 10, ic.y - 10}, {ic.x - 10, ic.y + 10}};
            r.fill_poly(pts, c, 70.0f);
            r.draw_poly(pts, c, 2.0f, 255.0f);
            if (i == 3) {
                r.draw_line(Vec2{ic.x + 12, ic.y}, Vec2{ic.x + 30, ic.y}, Color3{255, 60, 80}, 1.5f, 210.0f);
                r.fill_circle(Vec2{ic.x + 13, ic.y}, 4.5f, Color3{255, 220, 220}, 240.0f);
            }
        } else if (i == 6) {
            r.draw_circle(ic, 12.0f, c, 1.5f, 200.0f);
            r.draw_line(Vec2{ic.x - 6, ic.y - 6}, Vec2{ic.x + 6, ic.y + 6}, c, 2.0f, 240.0f);
            r.draw_line(Vec2{ic.x - 6, ic.y + 6}, Vec2{ic.x + 6, ic.y - 6}, c, 2.0f, 240.0f);
        } else {
            r.fill_circle(ic, 7.0f, c, 220.0f);
            r.fill_circle(ic, 3.5f, Color3{255, 255, 255}, 255.0f);
        }
        font_.draw_text(r, bad_items[i].title, 13.0f, theme.white, Vec2{cr.x + 60.0f, cr.y + 22.0f}, TextAnchor::MidLeft);
        const auto lines = font_.wrap_text(bad_items[i].desc, 11.5f, cr.w - 72.0f);
        float ly = cr.y + 46.0f;
        for (const auto& ln : lines) {
            font_.draw_text(r, ln, 11.5f, theme.dim, Vec2{cr.x + 60.0f, ly}, TextAnchor::MidLeft);
            ly += 16.0f;
        }
    }

    // Bottom Controls Panel
    const Rect ctrl_box{panel.x + 24.0f, good_box.bottom() + 18.0f, panel.w - 48.0f, panel.bottom() - 22.0f - (good_box.bottom() + 18.0f)};
    draw_rounded_panel(r, ctrl_box, 12.0f, kDarkBg, theme.primary, 220.0f, 1.4f);
    font_.draw_text(r, "MOUSE & KEYBOARD", 14.0f, theme.primary, Vec2{ctrl_box.x + 22.0f, ctrl_box.y + 24.0f}, TextAnchor::MidLeft);
    font_.draw_text(r, "WASD / Arrows: Move   |   Mouse: Aim   |   LMB / Space: Fire   |   [F]: Toggle Auto-Fire",
                    13.0f, theme.white, Vec2{ctrl_box.x + 22.0f, ctrl_box.y + 50.0f}, TextAnchor::MidLeft);
    font_.draw_text(r, "Shift: Dash   |   E / RMB: EMP Nova   |   TAB: Build & Synergy Tree   |   Esc / P: Pause   |   F11: Fullscreen",
                    13.0f, theme.dim, Vec2{ctrl_box.x + 22.0f, ctrl_box.y + 74.0f}, TextAnchor::MidLeft);
    font_.draw_text(r, "DUAL-STICK CONTROLLER", 14.0f, kGoodGold, Vec2{ctrl_box.x + 22.0f, ctrl_box.y + 108.0f}, TextAnchor::MidLeft);
    font_.draw_text(r, "Left Stick / D-Pad: Move   |   Right Stick: Aim & Auto-Fire   |   LT / LB / B: Dash   |   RT / RB / X / Y: EMP   |   Select: Build Tree",
                    13.0f, theme.white, Vec2{ctrl_box.x + 22.0f, ctrl_box.y + 134.0f}, TextAnchor::MidLeft);
}

UIAction NeonUI::handle_codex_event(const SDL_Event& ev, Vec2 logical_mouse) {
    const Rect panel{36.0f, 24.0f, static_cast<float>(W) - 72.0f, static_cast<float>(H) - 48.0f};
    const Rect back{panel.right() - 190.0f, panel.y + 16.0f, 166.0f, 36.0f};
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
    r.fill_rect(Rect{0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H)}, Color3{4, 5, 14}, 210.0f);
    const Rect panel{210.0f, 38.0f, 780.0f, 724.0f};
    draw_rounded_panel(r, panel, 16.0f, theme.void_col, theme.primary, 240.0f, 2.0f, true);
    draw_neon_title(r, font_, "SYSTEM SETTINGS", 28.0f, theme.primary, theme.secondary,
                    Vec2{panel.center().x, panel.y + 34.0f});
    r.draw_line(Vec2{panel.x + 36.0f, panel.y + 62.0f}, Vec2{panel.right() - 36.0f, panel.y + 62.0f}, theme.grid_bright, 1.0f, 180.0f);

    const std::string inp_mode = gamepad_connected_
        ? ("INPUT: CONTROLLER (" + upper_copy(gamepad_family_) + ")")
        : "INPUT: MOUSE & KEYBOARD   (PLUG PAD ANYTIME)";
    font_.draw_text(r, inp_mode, 12.0f, theme.dim, Vec2{panel.center().x, panel.y + 82.0f}, TextAnchor::Center);

    // Sliders with rounded track + circular thumb knob
    auto draw_slider = [&](float y, std::string_view lbl, float val, Color3 col) {
        font_.draw_text(r, lbl, 14.0f, theme.white, Vec2{panel.x + 48.0f, y + 10.0f}, TextAnchor::MidLeft);
        const Rect bar{panel.x + 250.0f, y + 5.0f, 380.0f, 10.0f};
        fill_rounded_rect(r, bar, 5.0f, lerp_c(theme.void_col, theme.grid, 0.9f), 225.0f);
        const float ratio = nd::clamp(val, 0.0f, 1.0f);
        if (ratio > 0.01f) {
            fill_rounded_rect(r, Rect{bar.x, bar.y, std::max(10.0f, bar.w * ratio), bar.h}, 5.0f, col, 245.0f, false, 1.15f);
        }
        draw_rounded_rect(r, bar, 5.0f, theme.grid_bright, 1.0f, 180.0f);
        const float kx = bar.x + bar.w * ratio;
        r.blit_glow(Vec2{kx, bar.center().y}, col, 16.0f, 85.0f);
        r.fill_circle(Vec2{kx, bar.center().y}, 8.0f, theme.white, 255.0f);
        r.draw_circle(Vec2{kx, bar.center().y}, 8.0f, col, 1.6f, 255.0f);
        char pbuf[16]{};
        std::snprintf(pbuf, sizeof(pbuf), "%d%%", static_cast<int>(std::round(ratio * 100.0f)));
        font_.draw_text(r, pbuf, 14.0f, col, Vec2{bar.right() + 20.0f, y + 10.0f}, TextAnchor::MidLeft);
    };
    draw_slider(panel.y + 114.0f, "SFX VOLUME", save.sfx_vol, theme.primary);
    draw_slider(panel.y + 160.0f, "MUSIC VOLUME", save.music_vol, kGoodGold);

    // 4-step Quality Preset slider track
    {
        const float qy = panel.y + 208.0f;
        font_.draw_text(r, "QUALITY PRESET", 14.0f, theme.white, Vec2{panel.x + 48.0f, qy + 10.0f}, TextAnchor::MidLeft);
        const Rect qbar{panel.x + 250.0f, qy + 5.0f, 380.0f, 10.0f};
        const auto& qo = quality_order();
        int qidx = 2;
        for (size_t i = 0; i < qo.size(); ++i) {
            if (qo[i] == save.quality) { qidx = static_cast<int>(i); break; }
        }
        const float qratio = static_cast<float>(qidx) / 3.0f;
        fill_rounded_rect(r, qbar, 5.0f, lerp_c(theme.void_col, theme.grid, 0.9f), 225.0f);
        if (qratio > 0.01f) {
            fill_rounded_rect(r, Rect{qbar.x, qbar.y, std::max(10.0f, qbar.w * qratio), qbar.h}, 5.0f, theme.primary, 245.0f, false, 1.15f);
        }
        draw_rounded_rect(r, qbar, 5.0f, theme.grid_bright, 1.0f, 180.0f);
        const char* qnames[4] = {"LOW", "MED", "HIGH", "ULTRA"};
        for (int i = 0; i < 4; ++i) {
            const float nx = qbar.x + qbar.w * (static_cast<float>(i) / 3.0f);
            r.fill_circle(Vec2{nx, qbar.center().y}, 4.5f, i <= qidx ? theme.primary : theme.grid_bright, 240.0f);
            font_.draw_text(r, qnames[i], 10.5f, i == qidx ? theme.primary : theme.dim,
                            Vec2{nx, qy + 28.0f}, TextAnchor::Center);
        }
        const float kx = qbar.x + qbar.w * qratio;
        r.blit_glow(Vec2{kx, qbar.center().y}, theme.primary, 16.0f, 85.0f);
        r.fill_circle(Vec2{kx, qbar.center().y}, 8.0f, theme.white, 255.0f);
        r.draw_circle(Vec2{kx, qbar.center().y}, 8.0f, theme.primary, 1.6f, 255.0f);
        font_.draw_text(r, upper_copy(save.quality), 14.0f, theme.primary, Vec2{qbar.right() + 20.0f, qy + 10.0f}, TextAnchor::MidLeft);
    }

    // 2-column pill toggles
    const float col1_lbl = panel.x + 48.0f;
    const float col1_btn = panel.x + 210.0f;
    const float col2_lbl = panel.x + 394.0f;
    const float col2_btn = panel.x + 566.0f;
    const float bw = 152.0f, bh = 32.0f;

    const std::string fps_lbl = (save.fps_cap == 0) ? "UNLIM" : (std::to_string(save.fps_cap) + " FPS");
    struct RowItem { const char* lbl; std::string val; Color3 col; bool active; };
    const RowItem left_items[5] = {
        {"FPS CAP", fps_lbl, kGoodGold, save.fps_cap > 0},
        {"VSYNC", save.vsync ? "ON" : "OFF", save.vsync ? kGoodEmerald : theme.dim, save.vsync},
        {"SHOW FPS", save.show_fps ? "ON" : "OFF", save.show_fps ? kGoodEmerald : theme.dim, save.show_fps},
        {"AIM ASSIST", save.aim_assist ? "ON" : "OFF", save.aim_assist ? kGoodGold : theme.dim, save.aim_assist},
        {"PROMPT ICONS", upper_copy(save.prompt_style), theme.primary, true},
    };
    const RowItem right_items[4] = {
        {"CRT SCANLINES", save.scanlines ? "ON" : "OFF", save.scanlines ? kGoodEmerald : theme.dim, save.scanlines},
        {"SCREEN SHAKE", save.screen_shake ? "ON" : "OFF", save.screen_shake ? kGoodEmerald : theme.dim, save.screen_shake},
        {"SCREEN FLASH", save.screen_flash ? "ON" : "OFF", save.screen_flash ? kGoodEmerald : theme.dim, save.screen_flash},
        {"AUTO-FIRE [F]", save.auto_fire ? "ON" : "OFF", save.auto_fire ? kGoodEmerald : theme.dim, save.auto_fire},
    };

    float ry0 = panel.y + 276.0f;
    for (int i = 0; i < 5; ++i) {
        const float y = ry0 + static_cast<float>(i) * 44.0f;
        font_.draw_text(r, left_items[i].lbl, 13.5f, theme.white, Vec2{col1_lbl, y + bh * 0.5f}, TextAnchor::MidLeft);
        const Rect br{col1_btn, y, bw, bh};
        draw_button(r, br, left_items[i].val, left_items[i].col, theme, br.contains(mouse_pos), left_items[i].active, false, 13.0f);
    }
    for (int i = 0; i < 4; ++i) {
        const float y = ry0 + static_cast<float>(i) * 44.0f;
        font_.draw_text(r, right_items[i].lbl, 13.5f, theme.white, Vec2{col2_lbl, y + bh * 0.5f}, TextAnchor::MidLeft);
        const Rect br{col2_btn, y, bw, bh};
        draw_button(r, br, right_items[i].val, right_items[i].col, theme, br.contains(mouse_pos), right_items[i].active, false, 13.0f);
    }

    // Color Theme pills
    font_.draw_text(r, "COLOR THEME", 12.0f, theme.dim, Vec2{panel.center().x, panel.y + 522.0f}, TextAnchor::Center);
    const auto& t_order = theme_order();
    const float tw = 148.0f, tgap = 14.0f;
    const float t_total = t_order.size() * tw + (t_order.size() - 1) * tgap;
    float tx = panel.center().x - t_total * 0.5f;
    for (const auto& tid : t_order) {
        const auto& tcfg = get_theme(tid);
        const Rect tr{tx, panel.y + 540.0f, tw, 36.0f};
        draw_button(r, tr, tcfg.name, tcfg.primary, theme, tr.contains(mouse_pos), save.selected_theme == tid, false, 13.5f);
        tx += tw + tgap;
    }

    const Rect back{panel.center().x - 105.0f, panel.bottom() - 102.0f, 210.0f, 44.0f};
    draw_button(r, back, "BACK  [ESC / B]", theme.primary, theme, back.contains(mouse_pos), false, false, 14.5f);
    font_.draw_text(r, "Click Sliders & Quality Track  |  [ESC] Save & Close", 12.0f, theme.dim,
                    Vec2{panel.center().x, panel.bottom() - 28.0f}, TextAnchor::Center);
}

UIAction NeonUI::handle_settings_event(const SDL_Event& ev, SaveData& save, Vec2 logical_mouse) {
    const Rect panel{210.0f, 38.0f, 780.0f, 724.0f};
    const Rect back{panel.center().x - 105.0f, panel.bottom() - 102.0f, 210.0f, 44.0f};

    if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_ESCAPE) {
        play_sfx("ui_click");
        return {UIActionKind::CloseOverlay};
    }
    if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
        dragging_slider_.clear();
    }

    const Rect sfx_bar{panel.x + 250.0f, panel.y + 114.0f, 380.0f, 24.0f};
    const Rect mus_bar{panel.x + 250.0f, panel.y + 160.0f, 380.0f, 24.0f};
    const Rect q_bar{panel.x + 250.0f, panel.y + 206.0f, 380.0f, 34.0f};

    if ((ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) ||
        (ev.type == SDL_MOUSEMOTION && !dragging_slider_.empty())) {
        if (ev.type == SDL_MOUSEBUTTONDOWN) {
            if (sfx_bar.contains(logical_mouse)) dragging_slider_ = "sfx";
            else if (mus_bar.contains(logical_mouse)) dragging_slider_ = "music";
            else if (q_bar.contains(logical_mouse)) dragging_slider_ = "quality";
        }
        if (dragging_slider_ == "sfx") {
            save.sfx_vol = nd::clamp((logical_mouse.x - sfx_bar.x) / sfx_bar.w, 0.0f, 1.0f);
            return {UIActionKind::SaveDirty};
        }
        if (dragging_slider_ == "music") {
            save.music_vol = nd::clamp((logical_mouse.x - mus_bar.x) / mus_bar.w, 0.0f, 1.0f);
            return {UIActionKind::SaveDirty};
        }
        if (dragging_slider_ == "quality") {
            const float ratio = nd::clamp((logical_mouse.x - q_bar.x) / q_bar.w, 0.0f, 1.0f);
            const size_t qidx = static_cast<size_t>(std::round(ratio * 3.0f));
            const auto& qo = quality_order();
            if (qidx < qo.size() && save.quality != qo[qidx]) {
                save.quality = qo[qidx];
                play_sfx("ui_click");
                return {UIActionKind::SaveDirty};
            }
            return {};
        }
    }

    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
        if (back.contains(logical_mouse)) {
            play_sfx("ui_click");
            return {UIActionKind::CloseOverlay};
        }
        const float col1_btn = panel.x + 210.0f;
        const float col2_btn = panel.x + 566.0f;
        const float bw = 152.0f, bh = 32.0f;
        const float ry0 = panel.y + 276.0f;

        if (Rect{col1_btn, ry0, bw, bh}.contains(logical_mouse)) {
            const auto& fc = fps_caps();
            auto it = std::find(fc.begin(), fc.end(), save.fps_cap);
            save.fps_cap = fc[(it == fc.end() ? 0 : static_cast<size_t>(it - fc.begin()) + 1) % fc.size()];
            play_sfx("ui_click");
            return {UIActionKind::SaveDirty};
        }
        if (Rect{col1_btn, ry0 + 44.0f, bw, bh}.contains(logical_mouse)) {
            save.vsync = !save.vsync;
            play_sfx("ui_click");
            return {UIActionKind::SaveDirty};
        }
        if (Rect{col1_btn, ry0 + 88.0f, bw, bh}.contains(logical_mouse)) {
            save.show_fps = !save.show_fps;
            play_sfx("ui_click");
            return {UIActionKind::SaveDirty};
        }
        if (Rect{col1_btn, ry0 + 132.0f, bw, bh}.contains(logical_mouse)) {
            save.aim_assist = !save.aim_assist;
            play_sfx("ui_click");
            return {UIActionKind::SaveDirty};
        }
        if (Rect{col1_btn, ry0 + 176.0f, bw, bh}.contains(logical_mouse)) {
            const auto& ps = prompt_styles();
            auto it = std::find(ps.begin(), ps.end(), save.prompt_style);
            save.prompt_style = ps[(it == ps.end() ? 0 : static_cast<size_t>(it - ps.begin()) + 1) % ps.size()];
            play_sfx("ui_click");
            return {UIActionKind::SaveDirty};
        }
        bool* r_ptrs[4] = {&save.scanlines, &save.screen_shake, &save.screen_flash, &save.auto_fire};
        for (int i = 0; i < 4; ++i) {
            if (Rect{col2_btn, ry0 + static_cast<float>(i) * 44.0f, bw, bh}.contains(logical_mouse)) {
                *r_ptrs[i] = !(*r_ptrs[i]);
                play_sfx("ui_click");
                return {UIActionKind::SaveDirty};
            }
        }

        const auto& t_order = theme_order();
        const float tw = 148.0f, tgap = 14.0f;
        const float t_total = t_order.size() * tw + (t_order.size() - 1) * tgap;
        float tx = panel.center().x - t_total * 0.5f;
        for (const auto& tid : t_order) {
            if (Rect{tx, panel.y + 540.0f, tw, 36.0f}.contains(logical_mouse)) {
                save.selected_theme = tid;
                play_sfx("ui_click");
                return {UIActionKind::SaveDirty};
            }
            tx += tw + tgap;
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
    const Rect panel{36.0f, 24.0f, static_cast<float>(W) - 72.0f, static_cast<float>(H) - 48.0f};
    draw_rounded_panel(r, panel, 16.0f, theme.void_col, theme.secondary, 240.0f, 2.0f, true);
    draw_neon_title(r, font_, "MULTIPLAYER LOBBY  //  CO-OP | VERSUS | GAUNTLET", 24.0f,
                    theme.secondary, theme.primary, Vec2{panel.x + 356.0f, panel.y + 34.0f});
    const Rect back{panel.right() - 190.0f, panel.y + 16.0f, 166.0f, 36.0f};
    draw_button(r, back, "BACK  [ESC]", kGoodEmerald, theme, back.contains(mouse_pos), false, false, 14.0f);
    r.draw_line(Vec2{panel.x + 24.0f, panel.y + 62.0f}, Vec2{panel.right() - 24.0f, panel.y + 62.0f}, theme.grid_bright, 1.0f, 180.0f);

    // Centered Mode pills
    const auto& mmodes = multi_mode_order();
    const float mw = 210.0f, mgap = 16.0f;
    const float mtotal = mmodes.size() * mw + (mmodes.size() - 1) * mgap;
    float mx = panel.center().x - mtotal * 0.5f;
    for (const auto& mid : mmodes) {
        const auto& mcfg = get_mode(mid);
        const Color3 mc = theme.color_by_key(mcfg.color_key);
        const Rect mr{mx, panel.y + 78.0f, mw, 38.0f};
        draw_button(r, mr, mcfg.name, mc, theme, mr.contains(mouse_pos), lobby_.mode == mid, false, 14.5f);
        mx += mw + mgap;
    }
    font_.draw_text(r, get_mode(lobby_.mode).desc, 13.0f, theme.dim, Vec2{panel.center().x, panel.y + 128.0f}, TextAnchor::Center);

    // Left container: Ship picks + Host + Local Launch
    const Rect lbox{panel.x + 24.0f, panel.y + 148.0f, 514.0f, 526.0f};
    draw_rounded_panel(r, lbox, 12.0f, kDarkBg, theme.primary, 220.0f, 1.3f);

    const auto& so = ship_order();
    const float sw = 152.0f, sgap = 12.0f;
    font_.draw_text(r, "PLAYER 1 SHIP", 13.0f, theme.primary, Vec2{lbox.x + 20.0f, lbox.y + 24.0f}, TextAnchor::MidLeft);
    for (size_t i = 0; i < so.size(); ++i) {
        const auto& sc = get_ship(so[i]);
        const Rect sr{lbox.x + 20.0f + static_cast<float>(i) * (sw + sgap), lbox.y + 42.0f, sw, 36.0f};
        draw_button(r, sr, sc.name, theme.color_by_key(sc.color_key), theme, sr.contains(mouse_pos), lobby_.p1_ship == so[i], false, 12.5f);
    }

    font_.draw_text(r, "PLAYER 2 / AI SHIP", 13.0f, theme.secondary, Vec2{lbox.x + 20.0f, lbox.y + 98.0f}, TextAnchor::MidLeft);
    for (size_t i = 0; i < so.size(); ++i) {
        const auto& sc = get_ship(so[i]);
        const Rect sr{lbox.x + 20.0f + static_cast<float>(i) * (sw + sgap), lbox.y + 116.0f, sw, 36.0f};
        draw_button(r, sr, sc.name, theme.color_by_key(sc.color_key), theme, sr.contains(mouse_pos), lobby_.p2_ship == so[i], false, 12.5f);
    }

    font_.draw_text(r, "LAN ROOM NAME", 13.0f, theme.dim, Vec2{lbox.x + 20.0f, lbox.y + 174.0f}, TextAnchor::MidLeft);
    const Rect rname_box{lbox.x + 20.0f, lbox.y + 190.0f, lbox.w - 40.0f, 38.0f};
    draw_rounded_panel(r, rname_box, 8.0f, Color3{8, 12, 24}, theme.primary, 220.0f, 1.2f);
    font_.draw_text(r, lobby_.room_name, 14.0f, theme.white, Vec2{rname_box.x + 14.0f, rname_box.center().y}, TextAnchor::MidLeft);

    const Rect b_host{lbox.x + 20.0f, lbox.y + 240.0f, lbox.w - 40.0f, 48.0f};
    draw_button(r, b_host, lobby_.hosting ? "STOP HOSTING" : "HOST LAN ROOM", kGoodGold, theme,
                b_host.contains(mouse_pos), lobby_.hosting, false, 15.0f);

    if (lobby_.hosting && lobby_.client_connected) {
        const Rect b_start{lbox.x + 20.0f, lbox.y + 300.0f, lbox.w - 40.0f, 46.0f};
        draw_button(r, b_start, "START P2P MATCH", kGoodEmerald, theme, b_start.contains(mouse_pos), true, false, 15.0f);
    }

    font_.draw_text(r, "INSTANT LOCAL LAUNCH", 13.0f, theme.dim, Vec2{lbox.center().x, lbox.bottom() - 88.0f}, TextAnchor::Center);
    const Rect b_local{lbox.x + 20.0f, lbox.bottom() - 68.0f, (lbox.w - 54.0f) * 0.5f, 48.0f};
    const Rect b_ai{b_local.right() + 14.0f, lbox.bottom() - 68.0f, (lbox.w - 54.0f) * 0.5f, 48.0f};
    draw_button(r, b_local, "LOCAL 2P", theme.primary, theme, b_local.contains(mouse_pos), false, false, 15.0f);
    draw_button(r, b_ai, "AI WINGMAN", kGoodEmerald, theme, b_ai.contains(mouse_pos), false, false, 15.0f);

    // Right container: Discovered LAN Rooms + Direct IP
    const Rect rbox{lbox.right() + 20.0f, panel.y + 148.0f, panel.right() - 24.0f - (lbox.right() + 20.0f), 526.0f};
    draw_rounded_panel(r, rbox, 12.0f, kDarkBg, theme.primary, 220.0f, 1.3f);
    font_.draw_text(r, "DISCOVERED LAN ROOMS  (" + std::to_string(rooms.size()) + ")", 14.0f, theme.primary,
                    Vec2{rbox.x + 20.0f, rbox.y + 24.0f}, TextAnchor::MidLeft);

    if (rooms.empty()) {
        font_.draw_text(r, "Scanning LAN (UDP 37020) for hosted rooms...", 14.0f, theme.dim, rbox.center(), TextAnchor::Center);
    } else {
        float ry = rbox.y + 48.0f;
        for (size_t i = 0; i < std::min<size_t>(5, rooms.size()); ++i) {
            const auto& rm = rooms[i];
            const Color3 rc = (i % 2 == 0) ? kGoodEmerald : theme.danger;
            const Rect rr{rbox.x + 18.0f, ry, rbox.w - 36.0f, 66.0f};
            draw_rounded_panel(r, rr, 10.0f, Color3{8, 12, 24}, rc, 220.0f, 1.3f);
            font_.draw_text(r, rm.name, 15.0f, theme.white, Vec2{rr.x + 16.0f, rr.y + 22.0f}, TextAnchor::MidLeft);
            font_.draw_text(r, upper_copy(rm.mode) + "  |  " + std::to_string(rm.players) + "/" + std::to_string(rm.max_players)
                            + "  |  " + rm.ip + ":" + std::to_string(rm.port),
                            12.0f, theme.dim, Vec2{rr.x + 16.0f, rr.y + 46.0f}, TextAnchor::MidLeft);
            const Rect jbtn{rr.right() - 108.0f, rr.y + 15.0f, 92.0f, 36.0f};
            draw_button(r, jbtn, "JOIN", rc, theme, jbtn.contains(mouse_pos), false, false, 13.5f);
            ry += 76.0f;
        }
    }

    font_.draw_text(r, "DIRECT IP JOIN", 13.0f, theme.dim, Vec2{rbox.x + 20.0f, rbox.bottom() - 88.0f}, TextAnchor::MidLeft);
    const Rect ip_box{rbox.x + 20.0f, rbox.bottom() - 68.0f, rbox.w - 208.0f, 48.0f};
    draw_rounded_panel(r, ip_box, 8.0f, Color3{8, 12, 24}, theme.primary, 220.0f, 1.2f);
    font_.draw_text(r, lobby_.direct_ip, 15.0f, theme.white, Vec2{ip_box.x + 16.0f, ip_box.center().y}, TextAnchor::MidLeft);
    const Rect b_join{ip_box.right() + 14.0f, rbox.bottom() - 68.0f, 154.0f, 48.0f};
    draw_button(r, b_join, "CONNECT IP", theme.primary, theme, b_join.contains(mouse_pos), false, false, 14.0f);

    font_.draw_text(r, lobby_.status, 13.0f, kGoodGold, Vec2{panel.center().x, panel.bottom() - 24.0f}, TextAnchor::Center);
}

UIAction NeonUI::handle_lobby_event(const SDL_Event& ev, const std::vector<net::DiscoveredRoom>& rooms, Vec2 logical_mouse) {
    const Rect panel{36.0f, 24.0f, static_cast<float>(W) - 72.0f, static_cast<float>(H) - 48.0f};
    if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_ESCAPE) {
        play_sfx("ui_click");
        return {UIActionKind::LobbyBack};
    }
    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
        const Rect back{panel.right() - 190.0f, panel.y + 16.0f, 166.0f, 36.0f};
        if (back.contains(logical_mouse)) { play_sfx("ui_click"); return {UIActionKind::LobbyBack}; }

        const auto& mmodes = multi_mode_order();
        const float mw = 210.0f, mgap = 16.0f;
        const float mtotal = mmodes.size() * mw + (mmodes.size() - 1) * mgap;
        float mx = panel.center().x - mtotal * 0.5f;
        for (const auto& mid : mmodes) {
            if (Rect{mx, panel.y + 78.0f, mw, 38.0f}.contains(logical_mouse)) {
                lobby_.mode = mid;
                play_sfx("ui_click");
                return {};
            }
            mx += mw + mgap;
        }

        const Rect lbox{panel.x + 24.0f, panel.y + 148.0f, 514.0f, 526.0f};
        const auto& so = ship_order();
        const float sw = 152.0f, sgap = 12.0f;
        for (size_t i = 0; i < so.size(); ++i) {
            if (Rect{lbox.x + 20.0f + static_cast<float>(i) * (sw + sgap), lbox.y + 42.0f, sw, 36.0f}.contains(logical_mouse)) {
                lobby_.p1_ship = so[i];
                play_sfx("ui_click");
                return {};
            }
            if (Rect{lbox.x + 20.0f + static_cast<float>(i) * (sw + sgap), lbox.y + 116.0f, sw, 36.0f}.contains(logical_mouse)) {
                lobby_.p2_ship = so[i];
                play_sfx("ui_click");
                return {};
            }
        }
        if (Rect{lbox.x + 20.0f, lbox.y + 240.0f, lbox.w - 40.0f, 48.0f}.contains(logical_mouse)) {
            play_sfx("ui_click"); return {UIActionKind::LobbyHostToggle};
        }
        if (lobby_.hosting && lobby_.client_connected &&
            Rect{lbox.x + 20.0f, lbox.y + 300.0f, lbox.w - 40.0f, 46.0f}.contains(logical_mouse)) {
            play_sfx("ui_click"); return {UIActionKind::LobbyStartP2P};
        }
        const Rect b_local{lbox.x + 20.0f, lbox.bottom() - 68.0f, (lbox.w - 54.0f) * 0.5f, 48.0f};
        const Rect b_ai{b_local.right() + 14.0f, lbox.bottom() - 68.0f, (lbox.w - 54.0f) * 0.5f, 48.0f};
        if (b_local.contains(logical_mouse)) { play_sfx("ui_click"); return {UIActionKind::LobbyStartLocal2P}; }
        if (b_ai.contains(logical_mouse)) { play_sfx("ui_click"); return {UIActionKind::LobbyStartAiAlly}; }

        const Rect rbox{lbox.right() + 20.0f, panel.y + 148.0f, panel.right() - 24.0f - (lbox.right() + 20.0f), 526.0f};
        float ry = rbox.y + 48.0f;
        for (size_t i = 0; i < std::min<size_t>(5, rooms.size()); ++i) {
            if (Rect{rbox.x + 18.0f, ry, rbox.w - 36.0f, 66.0f}.contains(logical_mouse)) {
                play_sfx("ui_click");
                return {UIActionKind::LobbyJoinRoom, rooms[i].ip, static_cast<int>(rooms[i].port)};
            }
            ry += 76.0f;
        }
        const Rect ip_box{rbox.x + 20.0f, rbox.bottom() - 68.0f, rbox.w - 208.0f, 48.0f};
        const Rect b_join{ip_box.right() + 14.0f, rbox.bottom() - 68.0f, 154.0f, 48.0f};
        if (b_join.contains(logical_mouse)) { play_sfx("ui_click"); return {UIActionKind::LobbyJoinDirect, lobby_.direct_ip}; }
    }
    return {};
}

// ===========================================================================
// 9. GAME OVER
// ===========================================================================
void NeonUI::draw_gameover(gfx::RendererGL& r, const HudView& world, const SaveData& save, const Theme& theme,
                           bool is_new_high, const std::vector<std::string>& newly_unlocked, Vec2 mouse_pos) {
    (void)save;
    r.fill_rect(Rect{0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H)}, Color3{4, 5, 14}, 200.0f);
    const Rect panel{W * 0.5f - 300.0f, 110.0f, 600.0f, 560.0f};
    const Color3 hdr_col = world.victory ? kGoodEmerald : theme.danger;
    draw_rounded_panel(r, panel, 16.0f, theme.void_col, hdr_col, 240.0f, 2.2f, true);

    draw_neon_title(r, font_, world.victory ? "SECTOR CLEARED!" : "SYSTEM OFFLINE", 36.0f, hdr_col,
                    theme.primary, Vec2{panel.center().x, panel.y + 48.0f});
    if (is_new_high) {
        const Rect nh{panel.center().x - 105.0f, panel.y + 78.0f, 210.0f, 28.0f};
        draw_rounded_panel(r, nh, 14.0f, kDarkBg, kGoodGold, 220.0f, 1.2f, true);
        font_.draw_text(r, "NEW HIGH SCORE!", 14.0f, kGoodGold, nh.center(), TextAnchor::Center);
    }

    font_.draw_text(r, "FINAL SCORE", 13.0f, theme.dim, Vec2{panel.center().x, panel.y + 130.0f}, TextAnchor::Center);
    font_.draw_text(r, fmt_int(world.score), 38.0f, theme.accent, Vec2{panel.center().x, panel.y + 164.0f},
                    TextAnchor::Center, 255.0f, true, true, theme.accent);

    // 3 Stat Cards
    const char* s_lbl[3] = {"WAVE", "KILLS", "SHARDS"};
    const std::string s_val[3] = {std::to_string(world.wave), fmt_int(world.kills), "+" + std::to_string(world.shards_earned)};
    const Color3 s_col[3] = {theme.primary, theme.secondary, kGoodGold};
    const float scw = 156.0f, scgap = 18.0f;
    float scx = panel.center().x - (3.0f * scw + 2.0f * scgap) * 0.5f;
    for (int i = 0; i < 3; ++i) {
        const Rect sr{scx, panel.y + 208.0f, scw, 76.0f};
        draw_rounded_panel(r, sr, 10.0f, kDarkBg, s_col[i], 220.0f, 1.3f);
        font_.draw_text(r, s_lbl[i], 12.0f, theme.dim, Vec2{sr.center().x, sr.y + 22.0f}, TextAnchor::Center);
        font_.draw_text(r, s_val[i], 22.0f, s_col[i], Vec2{sr.center().x, sr.y + 52.0f}, TextAnchor::Center);
        scx += scw + scgap;
    }

    if (!newly_unlocked.empty()) {
        font_.draw_text(r, "ACHIEVEMENTS UNLOCKED", 13.0f, kGoodGold,
                        Vec2{panel.center().x, panel.y + 318.0f}, TextAnchor::Center);
        float ay = panel.y + 346.0f;
        for (size_t i = 0; i < std::min<size_t>(4, newly_unlocked.size()); ++i) {
            const auto* ac = find_achievement(newly_unlocked[i]);
            font_.draw_text(r, ac ? ac->name : newly_unlocked[i], 15.0f, kGoodEmerald,
                            Vec2{panel.center().x, ay}, TextAnchor::Center);
            ay += 24.0f;
        }
    }

    const std::string fam = show_pad_prompts(&save) ? gamepad_family_ : "keyboard";
    const Rect retry_btn{panel.x + 56.0f, panel.bottom() - 88.0f, 224.0f, 50.0f};
    const Rect menu_btn{panel.right() - 280.0f, panel.bottom() - 88.0f, 224.0f, 50.0f};
    draw_button(r, retry_btn, "RETRY", theme.primary, theme, retry_btn.contains(mouse_pos), true, false, 16.0f,
                show_pad_prompts(&save) ? "a" : "enter", fam, 20.0f);
    draw_button(r, menu_btn, "HANGAR", theme.dim, theme, menu_btn.contains(mouse_pos), false, false, 16.0f,
                show_pad_prompts(&save) ? "b" : "esc", fam, 20.0f);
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
