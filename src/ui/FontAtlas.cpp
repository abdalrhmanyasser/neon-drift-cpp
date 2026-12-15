#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

#include "ui/FontAtlas.hpp"
#include "core/Config.hpp"
#include "gfx/RendererGL.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace nd::ui {

namespace {

bool read_file_bytes(const std::filesystem::path& p, std::vector<uint8_t>& out) {
    std::ifstream ifs(p, std::ios::binary | std::ios::ate);
    if (!ifs) return false;
    const auto sz = ifs.tellg();
    if (sz <= 0) return false;
    out.resize(static_cast<size_t>(sz));
    ifs.seekg(0, std::ios::beg);
    return static_cast<bool>(ifs.read(reinterpret_cast<char*>(out.data()), sz));
}

std::vector<std::filesystem::path> candidate_font_paths(const std::string& custom_path) {
    std::vector<std::filesystem::path> list;
    if (!custom_path.empty()) {
        list.emplace_back(custom_path);
    }
    list.emplace_back(nd::get_asset_path("fonts/consola.ttf"));
    list.emplace_back(nd::get_asset_path("fonts/mono.ttf"));
#ifdef _WIN32
    list.emplace_back("C:/Windows/Fonts/consolab.ttf");
    list.emplace_back("C:/Windows/Fonts/consola.ttf");
    list.emplace_back("C:/Windows/Fonts/lucon.ttf");
    list.emplace_back("C:/Windows/Fonts/arial.ttf");
#elif defined(__APPLE__)
    list.emplace_back("/System/Library/Fonts/Menlo.ttc");
    list.emplace_back("/System/Library/Fonts/Monaco.ttf");
#else
    list.emplace_back("/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf");
    list.emplace_back("/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf");
    list.emplace_back("/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf");
#endif
    return list;
}

} // namespace

FontAtlas::~FontAtlas() {
    shutdown(nullptr);
}

bool FontAtlas::init(gfx::RendererGL* renderer, float bake_px_height, const std::string& font_path) {
    shutdown(renderer);

    bake_height_ = std::max(12.0f, bake_px_height);
    atlas_w_ = 1024;
    atlas_h_ = 512;
    std::vector<uint8_t> rgba(static_cast<size_t>(atlas_w_) * atlas_h_ * 4, 0);

    bool baked = false;
    std::vector<uint8_t> ttf_bytes;
    for (const auto& p : candidate_font_paths(font_path)) {
        std::error_code ec;
        if (std::filesystem::exists(p, ec) && read_file_bytes(p, ttf_bytes)) {
            if (bake_from_ttf(ttf_bytes, rgba)) {
                baked = true;
                break;
            }
        }
    }

    if (!baked) {
        bake_fallback_bitmap(rgba);
    }

    if (renderer != nullptr && renderer->is_gl_active()) {
        tex_id_ = renderer->create_rgba_texture(atlas_w_, atlas_h_, rgba.data(), true);
    }

    initialized_ = true;
    return true;
}

void FontAtlas::shutdown(gfx::RendererGL* renderer) {
    if (tex_id_ != 0 && renderer != nullptr && renderer->is_gl_active()) {
        renderer->destroy_texture(tex_id_);
    }
    tex_id_ = 0;
    initialized_ = false;
}

bool FontAtlas::bake_from_ttf(const std::vector<uint8_t>& ttf_bytes, std::vector<uint8_t>& out_rgba) {
    stbtt_fontinfo font{};
    const int offset = stbtt_GetFontOffsetForIndex(ttf_bytes.data(), 0);
    if (offset < 0 || !stbtt_InitFont(&font, ttf_bytes.data(), offset)) {
        return false;
    }

    const float scale = stbtt_ScaleForPixelHeight(&font, bake_height_);
    int ascent = 0, descent = 0, line_gap = 0;
    stbtt_GetFontVMetrics(&font, &ascent, &descent, &line_gap);
    ascent_ = static_cast<float>(ascent) * scale;
    line_height_ = static_cast<float>(ascent - descent + line_gap) * scale;
    if (line_height_ <= 1.0f) {
        line_height_ = bake_height_;
    }

    int pen_x = 2;
    int pen_y = 2;
    int row_h = 0;

    for (int ch = kFirstChar; ch <= kLastChar; ++ch) {
        int adv = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(&font, ch, &adv, &lsb);

        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetCodepointBitmapBox(&font, ch, scale, scale, &x0, &y0, &x1, &y1);
        const int gw = std::max(0, x1 - x0);
        const int gh = std::max(0, y1 - y0);

        if (pen_x + gw + 2 >= atlas_w_) {
            pen_x = 2;
            pen_y += row_h + 2;
            row_h = 0;
        }
        if (pen_y + gh + 2 >= atlas_h_) {
            return false;
        }

        GlyphInfo& g = glyphs_[static_cast<size_t>(ch - kFirstChar)];
        g.xadvance = static_cast<float>(adv) * scale;
        g.xoff = static_cast<float>(x0);
        g.yoff = static_cast<float>(y0) + ascent_;
        g.w = static_cast<float>(gw);
        g.h = static_cast<float>(gh);
        g.valid = true;

        if (gw > 0 && gh > 0) {
            std::vector<uint8_t> mono(static_cast<size_t>(gw) * gh, 0);
            stbtt_MakeCodepointBitmap(&font, mono.data(), gw, gh, gw, scale, scale, ch);

            for (int py = 0; py < gh; ++py) {
                for (int px = 0; px < gw; ++px) {
                    const uint8_t a = mono[static_cast<size_t>(py) * gw + px];
                    const size_t dst = (static_cast<size_t>(pen_y + py) * atlas_w_ + (pen_x + px)) * 4;
                    out_rgba[dst + 0] = 255;
                    out_rgba[dst + 1] = 255;
                    out_rgba[dst + 2] = 255;
                    out_rgba[dst + 3] = a;
                }
            }
            g.u0 = static_cast<float>(pen_x) / static_cast<float>(atlas_w_);
            g.v0 = static_cast<float>(pen_y) / static_cast<float>(atlas_h_);
            g.u1 = static_cast<float>(pen_x + gw) / static_cast<float>(atlas_w_);
            g.v1 = static_cast<float>(pen_y + gh) / static_cast<float>(atlas_h_);

            pen_x += gw + 2;
            row_h = std::max(row_h, gh);
        }
    }
    return true;
}

void FontAtlas::bake_fallback_bitmap(std::vector<uint8_t>& out_rgba) {
    // Minimal deterministic fallback metrics & solid glyph blocks for headless CI without system TTFs
    ascent_ = bake_height_ * 0.78f;
    line_height_ = bake_height_;
    const float adv = bake_height_ * 0.6f;
    const int cell = 16;
    int col = 0;
    int row = 0;

    for (int ch = kFirstChar; ch <= kLastChar; ++ch) {
        GlyphInfo& g = glyphs_[static_cast<size_t>(ch - kFirstChar)];
        g.xadvance = adv;
        g.xoff = 1.0f;
        g.yoff = bake_height_ * 0.12f;
        g.w = (ch == ' ') ? 0.0f : adv * 0.8f;
        g.h = (ch == ' ') ? 0.0f : bake_height_ * 0.72f;
        g.valid = true;

        const int px0 = 2 + col * (cell + 2);
        const int py0 = 2 + row * (cell + 2);
        if (ch != ' ' && px0 + cell < atlas_w_ && py0 + cell < atlas_h_) {
            for (int py = 0; py < cell; ++py) {
                for (int px = 0; px < cell; ++px) {
                    const bool border = (px == 0 || py == 0 || px == cell - 1 || py == cell - 1);
                    const uint8_t a = border ? 220 : 140;
                    const size_t dst = (static_cast<size_t>(py0 + py) * atlas_w_ + (px0 + px)) * 4;
                    out_rgba[dst + 0] = 255;
                    out_rgba[dst + 1] = 255;
                    out_rgba[dst + 2] = 255;
                    out_rgba[dst + 3] = a;
                }
            }
            g.u0 = static_cast<float>(px0) / static_cast<float>(atlas_w_);
            g.v0 = static_cast<float>(py0) / static_cast<float>(atlas_h_);
            g.u1 = static_cast<float>(px0 + cell) / static_cast<float>(atlas_w_);
            g.v1 = static_cast<float>(py0 + cell) / static_cast<float>(atlas_h_);
        }
        ++col;
        if (2 + (col + 1) * (cell + 2) >= atlas_w_) {
            col = 0;
            ++row;
        }
    }
}

Vec2 FontAtlas::measure_text(std::string_view text, float px_size) const {
    if (!initialized_ || text.empty()) {
        return {0.0f, px_size};
    }
    const float scale = px_size / std::max(1.0f, bake_height_);
    float max_w = 0.0f;
    float cur_w = 0.0f;
    int lines = 1;

    for (char raw : text) {
        if (raw == '\n') {
            max_w = std::max(max_w, cur_w);
            cur_w = 0.0f;
            ++lines;
            continue;
        }
        const int ch = (raw >= kFirstChar && raw <= kLastChar) ? static_cast<int>(raw) : '?';
        cur_w += glyphs_[static_cast<size_t>(ch - kFirstChar)].xadvance * scale;
    }
    max_w = std::max(max_w, cur_w);
    return {max_w, static_cast<float>(lines) * line_height_ * scale};
}

std::vector<std::string> FontAtlas::wrap_text(std::string_view text, float px_size, float max_width) const {
    std::vector<std::string> lines;
    std::string current;
    size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && text[i] == ' ') ++i;
        if (i >= text.size()) break;
        size_t j = i;
        while (j < text.size() && text[j] != ' ' && text[j] != '\n') ++j;
        std::string_view word = text.substr(i, j - i);

        if (current.empty()) {
            current.assign(word);
        } else {
            std::string cand = current + " " + std::string(word);
            if (measure_text(cand, px_size).x <= max_width) {
                current = std::move(cand);
            } else {
                lines.push_back(std::move(current));
                current.assign(word);
            }
        }
        if (j < text.size() && text[j] == '\n') {
            lines.push_back(std::move(current));
            current.clear();
        }
        i = j + 1;
    }
    if (!current.empty()) {
        lines.push_back(std::move(current));
    }
    return lines;
}

void FontAtlas::draw_text_pass(
    gfx::RendererGL& renderer,
    std::string_view text,
    float scale,
    Color3 color,
    Vec2 top_left,
    float alpha,
    bool additive,
    float hdr_scale) const {
    if (tex_id_ == 0) return;

    float cursor_x = top_left.x;
    float cursor_y = top_left.y;
    for (char raw : text) {
        if (raw == '\n') {
            cursor_x = top_left.x;
            cursor_y += line_height_ * scale;
            continue;
        }
        const int ch = (raw >= kFirstChar && raw <= kLastChar) ? static_cast<int>(raw) : '?';
        const GlyphInfo& g = glyphs_[static_cast<size_t>(ch - kFirstChar)];
        if (g.w > 0.0f && g.h > 0.0f) {
            const Rect dst{
                cursor_x + g.xoff * scale,
                cursor_y + g.yoff * scale,
                g.w * scale,
                g.h * scale
            };
            const Rect uv{g.u0, g.v0, g.u1 - g.u0, g.v1 - g.v0};
            renderer.draw_textured_quad(tex_id_, dst, uv, color, alpha, additive, hdr_scale);
        }
        cursor_x += g.xadvance * scale;
    }
}

void FontAtlas::draw_text(
    gfx::RendererGL& renderer,
    std::string_view text,
    float px_size,
    Color3 color,
    Vec2 pos,
    TextAnchor anchor,
    float alpha,
    bool shadow,
    bool glow,
    Color3 glow_color) const {
    if (!initialized_ || text.empty() || tex_id_ == 0) {
        return;
    }
    const float scale = px_size / std::max(1.0f, bake_height_);
    const Vec2 sz = measure_text(text, px_size);

    Vec2 tl = pos;
    switch (anchor) {
        case TextAnchor::Center:
            tl = {pos.x - sz.x * 0.5f, pos.y - sz.y * 0.5f};
            break;
        case TextAnchor::TopLeft:
            tl = pos;
            break;
        case TextAnchor::TopRight:
            tl = {pos.x - sz.x, pos.y};
            break;
        case TextAnchor::MidLeft:
            tl = {pos.x, pos.y - sz.y * 0.5f};
            break;
        case TextAnchor::MidRight:
            tl = {pos.x - sz.x, pos.y - sz.y * 0.5f};
            break;
        case TextAnchor::BottomLeft:
            tl = {pos.x, pos.y - sz.y};
            break;
        case TextAnchor::BottomCenter:
            tl = {pos.x - sz.x * 0.5f, pos.y - sz.y};
            break;
        case TextAnchor::BottomRight:
            tl = {pos.x - sz.x, pos.y - sz.y};
            break;
    }

    if (shadow) {
        draw_text_pass(renderer, text, scale, Color3{4, 4, 12}, {tl.x + 1.5f, tl.y + 1.5f},
                       alpha * 0.8f, false, 1.0f);
    }
    if (glow && px_size >= 18.0f) {
        draw_text_pass(renderer, text, scale, glow_color, {tl.x + 1.0f, tl.y},
                       alpha * 0.40f, true, 1.3f);
    }
    draw_text_pass(renderer, text, scale, color, tl, alpha, false, 1.0f);
}

} // namespace nd::ui
