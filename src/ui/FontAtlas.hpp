#pragma once

#include "core/Math.hpp"
#include "gfx/GlLoader.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace nd::gfx {
class RendererGL;
}

namespace nd::ui {

enum class TextAnchor : uint8_t {
    Center = 0,
    TopLeft,
    TopRight,
    MidLeft,
    MidRight,
    BottomLeft,
    BottomCenter,
    BottomRight,
};

struct GlyphInfo {
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 0.0f;
    float v1 = 0.0f;
    float xoff = 0.0f;
    float yoff = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    float xadvance = 0.0f;
    bool valid = false;
};

/// Monospace UI font atlas baked via stb_truetype into an RGBA8 OpenGL texture.
/// Works headlessly (metrics-only) when renderer is null or gl_active is false.
class FontAtlas {
public:
    FontAtlas() = default;
    ~FontAtlas();

    FontAtlas(const FontAtlas&) = delete;
    FontAtlas& operator=(const FontAtlas&) = delete;

    bool init(gfx::RendererGL* renderer = nullptr,
              float bake_px_height = 36.0f,
              const std::string& font_path = "");
    void shutdown(gfx::RendererGL* renderer = nullptr);

    bool is_initialized() const noexcept { return initialized_; }
    bool has_gl_texture() const noexcept { return tex_id_ != 0; }
    GLuint texture_id() const noexcept { return tex_id_; }
    float bake_height() const noexcept { return bake_height_; }

    Vec2 measure_text(std::string_view text, float px_size) const;
    std::vector<std::string> wrap_text(std::string_view text, float px_size, float max_width) const;

    void draw_text(
        gfx::RendererGL& renderer,
        std::string_view text,
        float px_size,
        Color3 color,
        Vec2 pos,
        TextAnchor anchor = TextAnchor::Center,
        float alpha = 255.0f,
        bool shadow = true,
        bool glow = false,
        Color3 glow_color = {255, 255, 255}) const;

private:
    static constexpr int kFirstChar = 32;
    static constexpr int kLastChar = 126;
    static constexpr int kCharCount = kLastChar - kFirstChar + 1;

    bool bake_from_ttf(const std::vector<uint8_t>& ttf_bytes, std::vector<uint8_t>& out_rgba);
    void bake_fallback_bitmap(std::vector<uint8_t>& out_rgba);
    void draw_text_pass(
        gfx::RendererGL& renderer,
        std::string_view text,
        float scale,
        Color3 color,
        Vec2 top_left,
        float alpha,
        bool additive,
        float hdr_scale) const;

    bool initialized_ = false;
    GLuint tex_id_ = 0;
    int atlas_w_ = 512;
    int atlas_h_ = 512;
    float bake_height_ = 36.0f;
    float ascent_ = 28.0f;
    float line_height_ = 36.0f;
    std::array<GlyphInfo, kCharCount> glyphs_{};
};

} // namespace nd::ui
