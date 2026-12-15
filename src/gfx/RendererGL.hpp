#pragma once

#include "core/Math.hpp"
#include "gfx/GlLoader.hpp"
#include "gfx/Shader.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

struct SDL_Window;
using SDL_GLContext = void*;

namespace nd::gfx {

struct Vertex2D {
    float x = 0.0f;
    float y = 0.0f;
    float u = 0.5f;
    float v = 0.5f;
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

struct RendererOptions {
    std::string title = "NEON DRIFT";
    int window_width = 1200;
    int window_height = 800;
    int logical_width = 1200;
    int logical_height = 800;
    bool vsync = false;
    bool hidden = false;
    bool init_gl = true;  // Set false for headless/CI stub mode (no SDL window or GL context)
    std::string quality = "high";
};

struct RendererStats {
    uint32_t draw_calls = 0;
    uint32_t flushes = 0;
    uint32_t vertices_submitted = 0;
    uint32_t bloom_passes = 0;
    float flush_ms = 0.0f;
    float bloom_ms = 0.0f;
    float swap_ms = 0.0f;
};
using FrameStats = RendererStats;

/// Hardware-accelerated OpenGL 3.3 Core 2D renderer with HDR offscreen scene FBO,
/// multi-pass Gaussian bloom, post-process vignette/scanlines/chromatic aberration,
/// aspect-preserving letterboxing, and headless stub mode.
class RendererGL {
public:
    RendererGL() = default;
    ~RendererGL();

    RendererGL(const RendererGL&) = delete;
    RendererGL& operator=(const RendererGL&) = delete;

    bool init(const RendererOptions& opts = {});
    void shutdown();

    bool is_initialized() const { return initialized_; }
    bool is_gl_active() const { return gl_active_; }
    SDL_Window* window() const { return window_; }

    // ---------- Frame Lifecycle ----------
    void begin_frame(Color3 void_color = {7, 9, 22});
    void end_frame();
    void request_screenshot(std::string path) { pending_screenshot_path_ = std::move(path); }
    void flush();
    void flush_glows();

    // ---------- Batched 2D Geometry ----------
    void draw_point(Vec2 pos, Color3 col, float alpha = 255.0f, bool additive = false);

    void draw_line(Vec2 p1, Vec2 p2, Color3 col, float width = 1.0f, float alpha = 255.0f,
                   bool additive = false, float hdr_scale = 1.0f, bool force_line = false);

    void draw_lines(std::span<const Vec2> pts, Color3 col, bool closed = false,
                    float width = 1.0f, float alpha = 255.0f, bool additive = false,
                    float hdr_scale = 1.0f);

    void draw_poly(std::span<const Vec2> pts, Color3 col, float width = 2.0f,
                   float alpha = 255.0f, bool additive = false, float hdr_scale = 1.0f);

    void fill_poly(std::span<const Vec2> pts, Color3 col, float alpha = 255.0f,
                   bool additive = false, float hdr_scale = 1.0f);

    void draw_circle(Vec2 pos, float radius, Color3 col, float width = 2.0f,
                     float alpha = 255.0f, bool additive = false, float hdr_scale = 1.0f);

    void fill_circle(Vec2 pos, float radius, Color3 col, float alpha = 255.0f,
                     bool additive = false, float hdr_scale = 1.0f);

    void draw_rect(Rect rect, Color3 col, float width = 1.0f, float alpha = 255.0f,
                   bool additive = false, float hdr_scale = 1.0f);

    void fill_rect(Rect rect, Color3 col, float alpha = 255.0f,
                   bool additive = false, float hdr_scale = 1.0f);

    void draw_textured_quad(GLuint tex_id, Rect dst_rect, Rect uv_rect = {0.0f, 0.0f, 1.0f, 1.0f},
                            Color3 tint = {255, 255, 255}, float alpha = 255.0f,
                            bool additive = false, float hdr_scale = 1.0f);

    void blit_glow(Vec2 pos, Color3 col, float radius, float alpha = 140.0f);

    // ---------- Texture Helpers ----------
    GLuint create_rgba_texture(int width, int height, const uint8_t* rgba_pixels, bool linear = true);
    void destroy_texture(GLuint tex_id);

    // ---------- Quality & Post-Process Controls ----------
    void set_quality(std::string_view quality_id);
    void set_bloom_enabled(bool enabled) { bloom_enabled_ = enabled; }
    void set_bloom_passes(int passes);
    void set_bloom_intensity(float intensity) { bloom_intensity_ = intensity; }
    void set_vignette_enabled(bool enabled) { vignette_enabled_ = enabled; }
    void set_scanlines_enabled(bool enabled) { scanlines_enabled_ = enabled; }
    void set_chromatic_aberration(float amount) { chromatic_aberration_ = amount; }

    bool bloom_enabled() const { return bloom_enabled_; }
    int bloom_passes() const { return bloom_passes_; }
    bool vignette_enabled() const { return vignette_enabled_; }
    bool scanlines_enabled() const { return scanlines_enabled_; }
    float chromatic_aberration() const { return chromatic_aberration_; }

    // ---------- Window & Coordinate Mapping ----------
    void set_vsync(bool vsync);
    bool vsync() const { return vsync_; }
    bool toggle_fullscreen();
    bool fullscreen() const { return fullscreen_; }

    Vec2 logical_size() const { return {static_cast<float>(logical_w_), static_cast<float>(logical_h_)}; }
    int logical_width() const { return logical_w_; }
    int logical_height() const { return logical_h_; }
    void window_size(int& out_w, int& out_h) const;
    Vec2 map_window_pos(Vec2 raw_pos) const;
    Rect compute_letterbox_viewport(int win_w, int win_h) const;

    const RendererStats& last_frame_stats() const { return last_stats_; }

private:
    enum class PrimType : uint8_t {
        Triangles = 0,
        Lines = 1,
    };

    bool init_gl_resources();
    bool create_framebuffers();
    void destroy_framebuffers();
    void create_procedural_textures();

    void ensure_batch(PrimType prim, GLuint tex_id, bool additive);
    void submit_vertices(const Vertex2D* data, size_t count, PrimType prim, GLuint tex_id, bool additive);
    void push_quad(float x0, float y0, float x1, float y1,
                   float u0, float v0, float u1, float v1,
                   float r, float g, float b, float a);

    SDL_Window* window_ = nullptr;
    SDL_GLContext gl_context_ = nullptr;
    bool initialized_ = false;
    bool gl_active_ = false;
    bool vsync_ = false;
    bool fullscreen_ = false;

    int windowed_w_ = 1200;
    int windowed_h_ = 800;
    int logical_w_ = 1200;
    int logical_h_ = 800;

    // Quality & Post-Process
    bool bloom_enabled_ = true;
    int bloom_passes_ = 2;
    float bloom_threshold_ = 0.68f;
    float bloom_intensity_ = 0.72f;
    bool vignette_enabled_ = true;
    bool scanlines_enabled_ = true;
    float chromatic_aberration_ = 0.0f;

    // GL Objects
    Shader batch_shader_;
    Shader bright_shader_;
    Shader blur_shader_;
    Shader composite_shader_;

    GLuint batch_vao_ = 0;
    GLuint batch_vbo_ = 0;
    GLuint quad_vao_ = 0;
    GLuint quad_vbo_ = 0;

    GLuint scene_fbo_ = 0;
    GLuint scene_tex_ = 0;
    GLuint bloom_fbo_[2] = {0, 0};
    GLuint bloom_tex_[2] = {0, 0};
    int bloom_w_ = 600;
    int bloom_h_ = 400;

    GLuint white_tex_ = 0;
    GLuint glow_tex_ = 0;
    GLuint disc_tex_ = 0;
    GLuint ring_tex_ = 0;

    // Batch state
    std::vector<Vertex2D> vertices_;
    std::vector<Vertex2D> glow_vertices_;
    size_t vbo_vertex_offset_ = 0;
    PrimType cur_prim_ = PrimType::Triangles;
    GLuint cur_tex_ = 0;
    bool cur_additive_ = false;

    RendererStats cur_stats_{};
    RendererStats last_stats_{};
    std::string pending_screenshot_path_;
};

}  // namespace nd::gfx
