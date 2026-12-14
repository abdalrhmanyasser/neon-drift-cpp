#pragma once

#include "core/Config.hpp"
#include "core/Math.hpp"
#include "gfx/RendererGL.hpp"
#include "gfx/WarpGrid.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace nd::gfx {

struct OffscreenThreat {
    Vec2 pos{};
    Color3 color{255, 60, 85};
    std::string_view kind = "elite";  // "boss", "sniper", "elite"
};

using TextDrawFn = std::function<void(RendererGL&, Vec2 center_pos, std::string_view text,
                                      Color3 color, int size, float alpha)>;

// ---------- Neon Vector Drawing Helpers ----------

void draw_neon_poly(RendererGL& renderer, Color3 color, std::span<const Vec2> pts,
                    float width = 2.0f, bool glow = true, float alpha = 255.0f);

void draw_neon_circle(RendererGL& renderer, Color3 color, Vec2 pos, float radius,
                      float width = 2.0f, bool glow = true, float alpha = 255.0f);

// ---------- Parallax Starfield & Drifting Nebula ----------

class Starfield {
public:
    Starfield(int w = kScreenW, int h = kScreenH, int star_count = 110);

    void update(float dt, Vec2 player_vel = {0.0f, 0.0f});
    void draw(RendererGL& renderer, const Theme& theme, float sx = 0.0f, float sy = 0.0f,
              float t = 0.0f, bool nebula_enabled = true) const;

private:
    struct Star {
        float x = 0.0f;
        float y = 0.0f;
        int layer = 0;
        float speed_mul = 0.04f;
        float size = 1.0f;
        float phase = 0.0f;
        int role = 0;  // 0=white, 1=primary, 2=secondary
    };

    float w_ = static_cast<float>(kScreenW);
    float h_ = static_cast<float>(kScreenH);
    std::vector<Star> stars_;
    float neb_ox_ = 0.0f;
    float neb_oy_ = 0.0f;
};

// ---------- Pooled VFXSystem ----------

class VFXSystem {
public:
    explicit VFXSystem(int w = kScreenW, int h = kScreenH, std::string_view quality = "high");

    void set_quality(std::string_view quality_id);
    void set_text_drawer(TextDrawFn fn) { text_drawer_ = std::move(fn); }
    void reset();

    // ---------- Spawners ----------
    void burst(Vec2 pos, Color3 color, int count = 16,
               Vec2 speed_range = {70.0f, 300.0f},
               Vec2 size_range = {2.0f, 5.0f},
               bool shard = false);

    void spark(Vec2 pos, Vec2 vel, Color3 color, int count = 5);

    void ring(Vec2 pos, Color3 color, float max_radius = 100.0f,
              float duration = 0.35f, int width = 3, float delay = 0.0f);

    void afterimage(std::span<const Vec2> pts, Color3 color, float duration = 0.22f);

    void lightning(Vec2 p1, Vec2 p2, Color3 color = {120, 230, 255}, float duration = 0.14f);

    void floating_text(Vec2 pos, std::string_view msg, Color3 color,
                       int size = 20, float duration = 0.85f);

    void grid_impulse(Vec2 pos, float strength = 22.0f, float radius = 150.0f, bool force = false);

    void trigger_flash(Color3 color, float alpha = 90.0f);
    void trigger_chromatic_flash(float intensity = 0.012f);

    void trigger_death_explosion(Vec2 pos, Color3 color, std::span<const Vec2> ship_pts = {});

    // ---------- Simulation Update ----------
    void update(float dt, Vec2 player_vel = {0.0f, 0.0f});

    // ---------- Rendering Layers ----------
    void draw_background(RendererGL& renderer, const Theme& theme,
                         float sx = 0.0f, float sy = 0.0f, float t = 0.0f) const;

    void draw_world_fx(RendererGL& renderer, float sx = 0.0f, float sy = 0.0f) const;

    void draw_foreground_fx(RendererGL& renderer, float sx = 0.0f, float sy = 0.0f,
                            bool scanlines = true) const;

    void draw_reticle(RendererGL& renderer, Vec2 pos, Color3 color, float radius = 14.0f,
                      bool locking = false, bool auto_fire = false, bool is_gamepad = false) const;

    void draw_offscreen_indicators(RendererGL& renderer,
                                   std::span<const OffscreenThreat> threats,
                                   const Theme& theme) const;

    void draw_damage_vignette(RendererGL& renderer, float intensity,
                              Color3 color = {255, 50, 80}) const;

    void draw_p2_ring(RendererGL& renderer, Vec2 pos, float radius = 20.0f,
                      Color3 color = {255, 130, 210}, std::string_view label = "P2",
                      float t = 0.0f) const;

    void draw_gauntlet_fx(RendererGL& renderer, std::string_view fx_type, Vec2 pos,
                          std::optional<Vec2> target_pos = std::nullopt,
                          Color3 color = {0, 255, 214}, float radius = 36.0f,
                          float progress = 1.0f, float t = 0.0f) const;

    // ---------- Accessors ----------
    WarpGrid& grid() { return grid_; }
    const WarpGrid& grid() const { return grid_; }
    const std::string& quality_id() const { return quality_id_; }
    float chromatic_flash() const { return chromatic_flash_; }
    int active_particle_count() const;
    int active_ring_count() const;
    int active_arc_count() const;
    int active_afterimage_count() const;
    int active_text_count() const;

private:
    struct Particle {
        bool alive = false;
        int kind = 0;  // 0=orb, 1=spark, 2=shard
        float x = 0.0f;
        float y = 0.0f;
        float vx = 0.0f;
        float vy = 0.0f;
        float life = 0.0f;
        float max_life = 1.0f;
        float size = 3.0f;
        Color3 color{0, 255, 214};
        float angle = 0.0f;
        float spin = 0.0f;
        float drag = 2.0f;
        int sides = 3;
    };

    struct ShockwaveRing {
        bool alive = false;
        float x = 0.0f;
        float y = 0.0f;
        Color3 color{0, 255, 214};
        float max_radius = 100.0f;
        float duration = 0.35f;
        float t = 0.0f;
        int width = 3;
    };

    struct Afterimage {
        bool alive = false;
        std::vector<Vec2> pts;
        Color3 color{0, 255, 214};
        float duration = 0.22f;
        float t = 0.0f;
    };

    struct LightningArc {
        bool alive = false;
        float x1 = 0.0f;
        float y1 = 0.0f;
        float x2 = 0.0f;
        float y2 = 0.0f;
        Color3 color{120, 230, 255};
        float duration = 0.14f;
        float t = 0.0f;
        float jitter_t = 0.0f;
        std::vector<Vec2> main_pts;
        std::vector<std::vector<Vec2>> branches;
    };

    struct FloatingText {
        bool alive = false;
        float x = 0.0f;
        float y = 0.0f;
        float vy = -44.0f;
        std::string msg;
        Color3 color{255, 255, 255};
        int size = 20;
        float duration = 0.85f;
        float t = 0.0f;
    };

    Particle& alloc_particle();
    ShockwaveRing& alloc_ring();
    Afterimage& alloc_afterimage();
    LightningArc& alloc_arc();
    FloatingText& alloc_text();
    void build_arc_points(LightningArc& arc);
    void draw_text_centered(RendererGL& renderer, Vec2 pos, std::string_view msg,
                            Color3 col, int size, float alpha) const;

    float rand_uniform(float lo, float hi);

    int w_ = kScreenW;
    int h_ = kScreenH;
    std::string quality_id_ = "high";
    float particle_scale_ = 1.0f;
    bool warp_enabled_ = true;
    bool glow_enabled_ = true;
    bool nebula_enabled_ = true;
    bool vignette_enabled_ = true;
    bool scanlines_enabled_ = true;
    bool afterimages_enabled_ = true;

    WarpGrid grid_;
    Starfield starfield_;

    std::vector<Particle> particles_;
    size_t p_cursor_ = 0;

    std::vector<ShockwaveRing> rings_;
    size_t r_cursor_ = 0;

    std::vector<Afterimage> afterimages_;
    size_t a_cursor_ = 0;

    std::vector<LightningArc> arcs_;
    size_t l_cursor_ = 0;

    std::vector<FloatingText> texts_;
    size_t t_cursor_ = 0;

    Color3 flash_color_{255, 255, 255};
    float flash_alpha_ = 0.0f;
    float chromatic_flash_ = 0.0f;

    std::mt19937 rng_{1337u};
    TextDrawFn text_drawer_;
};

}  // namespace nd::gfx
