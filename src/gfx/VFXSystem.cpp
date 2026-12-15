#include "gfx/VFXSystem.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

namespace nd::gfx {

namespace {

inline Color3 scale_color(Color3 c, float factor) {
    if (factor <= 0.0f) return {0, 0, 0};
    auto ch = [factor](uint8_t v) -> uint8_t {
        int iv = static_cast<int>(static_cast<float>(v) * factor);
        return static_cast<uint8_t>(iv < 0 ? 0 : (iv > 255 ? 255 : iv));
    };
    return {ch(c.r), ch(c.g), ch(c.b)};
}

// Minimal 5x7 vector-stroke fallback glyph table for standalone floating text / P2 tag
// when no FontAtlas text_drawer is bound.
void draw_stroke_char(RendererGL& r, char ch, float x, float y, float w, float h, Color3 col, float alpha) {
    ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    auto seg = [&](float x0, float y0, float x1, float y1) {
        r.draw_line({x + x0 * w, y + y0 * h}, {x + x1 * w, y + y1 * h}, col, 1.5f, alpha);
    };
    switch (ch) {
        case '0': seg(0,0,1,0); seg(1,0,1,1); seg(1,1,0,1); seg(0,1,0,0); break;
        case '1': seg(0.5f,0,0.5f,1); seg(0.2f,0.2f,0.5f,0); seg(0.2f,1,0.8f,1); break;
        case '2': seg(0,0,1,0); seg(1,0,1,0.5f); seg(1,0.5f,0,0.5f); seg(0,0.5f,0,1); seg(0,1,1,1); break;
        case '3': seg(0,0,1,0); seg(1,0,1,1); seg(0,0.5f,1,0.5f); seg(0,1,1,1); break;
        case '4': seg(0,0,0,0.5f); seg(0,0.5f,1,0.5f); seg(1,0,1,1); break;
        case '5': seg(1,0,0,0); seg(0,0,0,0.5f); seg(0,0.5f,1,0.5f); seg(1,0.5f,1,1); seg(1,1,0,1); break;
        case '6': seg(1,0,0,0); seg(0,0,0,1); seg(0,1,1,1); seg(1,1,1,0.5f); seg(1,0.5f,0,0.5f); break;
        case '7': seg(0,0,1,0); seg(1,0,0.4f,1); break;
        case '8': seg(0,0,1,0); seg(1,0,1,1); seg(1,1,0,1); seg(0,1,0,0); seg(0,0.5f,1,0.5f); break;
        case '9': seg(1,0.5f,0,0.5f); seg(0,0.5f,0,0); seg(0,0,1,0); seg(1,0,1,1); seg(0,1,1,1); break;
        case '+': seg(0.5f,0.2f,0.5f,0.8f); seg(0.15f,0.5f,0.85f,0.5f); break;
        case '-': seg(0.15f,0.5f,0.85f,0.5f); break;
        case '!': seg(0.5f,0,0.5f,0.7f); seg(0.5f,0.9f,0.5f,1.0f); break;
        case 'A': seg(0,1,0.5f,0); seg(0.5f,0,1,1); seg(0.2f,0.6f,0.8f,0.6f); break;
        case 'B': seg(0,0,0,1); seg(0,0,0.8f,0); seg(0.8f,0,0.8f,0.5f); seg(0,0.5f,0.9f,0.5f); seg(0.9f,0.5f,0.9f,1); seg(0,1,0.9f,1); break;
        case 'C': seg(1,0,0,0); seg(0,0,0,1); seg(0,1,1,1); break;
        case 'D': seg(0,0,0,1); seg(0,0,0.7f,0); seg(0.7f,0,1,0.3f); seg(1,0.3f,1,0.7f); seg(1,0.7f,0.7f,1); seg(0.7f,1,0,1); break;
        case 'E': seg(1,0,0,0); seg(0,0,0,1); seg(0,0.5f,0.8f,0.5f); seg(0,1,1,1); break;
        case 'F': seg(1,0,0,0); seg(0,0,0,1); seg(0,0.5f,0.8f,0.5f); break;
        case 'G': seg(1,0,0,0); seg(0,0,0,1); seg(0,1,1,1); seg(1,1,1,0.5f); seg(0.5f,0.5f,1,0.5f); break;
        case 'H': seg(0,0,0,1); seg(1,0,1,1); seg(0,0.5f,1,0.5f); break;
        case 'I': seg(0.2f,0,0.8f,0); seg(0.5f,0,0.5f,1); seg(0.2f,1,0.8f,1); break;
        case 'K': seg(0,0,0,1); seg(1,0,0,0.5f); seg(0,0.5f,1,1); break;
        case 'L': seg(0,0,0,1); seg(0,1,1,1); break;
        case 'M': seg(0,1,0,0); seg(0,0,0.5f,0.5f); seg(0.5f,0.5f,1,0); seg(1,0,1,1); break;
        case 'N': seg(0,1,0,0); seg(0,0,1,1); seg(1,1,1,0); break;
        case 'O': seg(0,0,1,0); seg(1,0,1,1); seg(1,1,0,1); seg(0,1,0,0); break;
        case 'P': seg(0,1,0,0); seg(0,0,1,0); seg(1,0,1,0.5f); seg(1,0.5f,0,0.5f); break;
        case 'R': seg(0,1,0,0); seg(0,0,1,0); seg(1,0,1,0.5f); seg(1,0.5f,0,0.5f); seg(0.3f,0.5f,1,1); break;
        case 'S': seg(1,0,0,0); seg(0,0,0,0.5f); seg(0,0.5f,1,0.5f); seg(1,0.5f,1,1); seg(1,1,0,1); break;
        case 'T': seg(0,0,1,0); seg(0.5f,0,0.5f,1); break;
        case 'U': seg(0,0,0,1); seg(0,1,1,1); seg(1,1,1,0); break;
        case 'V': seg(0,0,0.5f,1); seg(0.5f,1,1,0); break;
        case 'W': seg(0,0,0.25f,1); seg(0.25f,1,0.5f,0.5f); seg(0.5f,0.5f,0.75f,1); seg(0.75f,1,1,0); break;
        case 'X': seg(0,0,1,1); seg(1,0,0,1); break;
        case 'Y': seg(0,0,0.5f,0.5f); seg(1,0,0.5f,0.5f); seg(0.5f,0.5f,0.5f,1); break;
        case 'Z': seg(0,0,1,0); seg(1,0,0,1); seg(0,1,1,1); break;
        default: break;
    }
}

void draw_stroke_text(RendererGL& r, Vec2 center, std::string_view msg, Color3 col, int size, float alpha) {
    if (msg.empty()) return;
    const float ch_h = static_cast<float>(size) * 0.72f;
    const float ch_w = ch_h * 0.58f;
    const float adv = ch_w * 1.35f;
    const float total_w = static_cast<float>(msg.size()) * adv - (adv - ch_w);
    float x = center.x - total_w * 0.5f;
    const float y = center.y - ch_h * 0.5f;
    for (char c : msg) {
        draw_stroke_char(r, c, x, y, ch_w, ch_h, col, alpha);
        x += adv;
    }
}

}  // namespace

// ---------- Neon Vector Drawing Helpers ----------

void draw_neon_poly(RendererGL& renderer, Color3 color, std::span<const Vec2> pts,
                    float width, bool glow, float alpha) {
    const size_t n = pts.size();
    if (n < 2) return;

    if (n == 2) {
        if (glow) {
            const Vec2 mid{(pts[0].x + pts[1].x) * 0.5f, (pts[0].y + pts[1].y) * 0.5f};
            const float rad = std::clamp(dist(pts[0], pts[1]) * 0.65f, 8.0f, 110.0f);
            renderer.blit_glow(mid, color, rad, 115.0f * (alpha / 255.0f));
        }
        renderer.draw_line(pts[0], pts[1], color, std::max(1.0f, width), alpha, false, glow ? 1.25f : 1.0f);
        return;
    }

    if (glow) {
        Vec2 c{0.0f, 0.0f};
        for (const auto& p : pts) c += p;
        c /= static_cast<float>(n);
        float max_d = 0.0f;
        for (const auto& p : pts) max_d = std::max(max_d, dist(p, c));
        const float glow_r = std::clamp(max_d * 1.65f, 10.0f, 140.0f);
        renderer.blit_glow(c, color, glow_r, 120.0f * (alpha / 255.0f));
    }

    if (width <= 0.0f) {
        renderer.fill_poly(pts, color, alpha);
        if (glow) {
            renderer.draw_poly(pts, lerp(color, Color3{255, 255, 255}, 0.38f), 1.0f, alpha, false, 1.2f);
        }
    } else {
        renderer.draw_poly(pts, color, width, alpha, false, glow ? 1.25f : 1.0f);
        if (glow && width >= 2.0f) {
            renderer.draw_poly(pts, lerp(color, Color3{255, 255, 255}, 0.52f), 1.0f, alpha, false, 1.35f);
        }
    }
}

void draw_neon_circle(RendererGL& renderer, Color3 color, Vec2 pos, float radius,
                      float width, bool glow, float alpha) {
    const float fr = std::max(1.0f, radius);
    if (glow) {
        renderer.blit_glow(pos, color, std::clamp(fr * 2.25f, 6.0f, 160.0f), 125.0f * (alpha / 255.0f));
    }
    if (width <= 0.0f) {
        renderer.fill_circle(pos, fr, color, alpha, false, glow ? 1.2f : 1.0f);
    } else {
        renderer.draw_circle(pos, fr, color, width, alpha, false, glow ? 1.25f : 1.0f);
        if (glow && width >= 2.0f && fr >= 3.0f) {
            renderer.draw_circle(pos, fr, lerp(color, Color3{255, 255, 255}, 0.52f), 1.0f, alpha, false, 1.35f);
        }
    }
}

// ---------- Starfield ----------

Starfield::Starfield(int w, int h, int star_count)
    : w_(static_cast<float>(std::max(64, w)))
    , h_(static_cast<float>(std::max(64, h))) {
    std::mt19937 rng(42u);
    std::uniform_real_distribution<float> dist01(0.0f, 1.0f);

    const float layer_speeds[3] = {0.04f, 0.09f, 0.16f};
    const float layer_sizes[3] = {1.0f, 1.0f, 2.0f};

    stars_.reserve(static_cast<size_t>(std::max(0, star_count)));
    for (int i = 0; i < star_count; ++i) {
        const int layer = (i < star_count * 0.52f) ? 0 : ((i < star_count * 0.84f) ? 1 : 2);
        const int role = (dist01(rng) < 0.62f) ? 0 : ((dist01(rng) < 0.58f) ? 1 : 2);
        stars_.push_back({
            dist01(rng) * w_,
            dist01(rng) * h_,
            layer,
            layer_speeds[layer],
            layer_sizes[layer],
            dist01(rng) * kTwoPi,
            role,
        });
    }
}

void Starfield::update(float dt, Vec2 player_vel) {
    if (dt <= 0.0f) return;
    for (auto& s : stars_) {
        const float mul = s.speed_mul;
        s.x = std::fmod(s.x - (10.0f * mul + player_vel.x * mul * 0.45f) * dt, w_);
        if (s.x < 0.0f) s.x += w_;
        s.y = std::fmod(s.y + (14.0f * mul - player_vel.y * mul * 0.45f) * dt, h_);
        if (s.y < 0.0f) s.y += h_;
    }

    const float decay = std::exp(-1.5f * dt);
    neb_ox_ = std::clamp(neb_ox_ * decay - player_vel.x * 0.03f * dt, -24.0f, 24.0f);
    neb_oy_ = std::clamp(neb_oy_ * decay - player_vel.y * 0.03f * dt, -24.0f, 24.0f);
}

void Starfield::draw(RendererGL& renderer, const Theme& theme, float sx, float sy,
                     float t, bool nebula_enabled) const {
    if (nebula_enabled) {
        const float ox = neb_ox_ + sx * 0.14f;
        const float oy = neb_oy_ + sy * 0.14f;
        renderer.blit_glow({w_ * 0.24f + ox, h_ * 0.28f + oy}, theme.primary, 220.0f, 24.0f);
        renderer.blit_glow({w_ * 0.78f + ox, h_ * 0.34f + oy}, theme.secondary, 250.0f, 22.0f);
        renderer.blit_glow({w_ * 0.42f + ox, h_ * 0.76f + oy}, theme.primary, 200.0f, 20.0f);
        renderer.blit_glow({w_ * 0.72f + ox, h_ * 0.74f + oy}, theme.accent, 210.0f, 16.0f);
    }

    const Color3 role_cols[3] = {theme.white, theme.primary, theme.secondary};
    const float layer_alpha[3] = {0.36f, 0.62f, 0.92f};

    for (const auto& s : stars_) {
        const float twinkle = 0.72f + 0.28f * std::sin(t * (1.8f + static_cast<float>(s.layer) * 0.9f) + s.phase);
        const float brightness = layer_alpha[s.layer] * twinkle;
        Color3 col = lerp(theme.dim, role_cols[s.role], brightness);
        if (s.layer == 0) {
            col = scale_color(col, 0.55f);
        }
        const float px = s.x + sx * (0.12f + static_cast<float>(s.layer) * 0.10f);
        const float py = s.y + sy * (0.12f + static_cast<float>(s.layer) * 0.10f);
        if (s.size <= 1.0f) {
            renderer.draw_point({px, py}, col);
        } else {
            renderer.fill_rect({px - 1.0f, py - 1.0f, 2.0f, 2.0f}, col);
        }
    }
}

// ---------- VFXSystem ----------

VFXSystem::VFXSystem(int w, int h, std::string_view quality)
    : w_(std::max(64, w))
    , h_(std::max(64, h))
    , grid_(w_, h_, get_quality_preset(quality).grid_spacing)
    , starfield_(w_, h_, 110) {
    particles_.resize(720);
    rings_.resize(48);
    afterimages_.resize(64);
    arcs_.resize(32);
    texts_.resize(48);
    set_quality(quality);
}

void VFXSystem::set_quality(std::string_view quality_id) {
    const QualityPreset& preset = get_quality_preset(quality_id);
    quality_id_ = preset.id;
    particle_scale_ = preset.particle_scale;
    warp_enabled_ = preset.warp_grid;
    glow_enabled_ = preset.glow_enabled;
    nebula_enabled_ = preset.nebula_enabled;
    vignette_enabled_ = preset.vignette;
    scanlines_enabled_ = preset.scanlines;
    afterimages_enabled_ = preset.afterimages;

    if (preset.grid_spacing != grid_.spacing()) {
        grid_.resize(w_, h_, preset.grid_spacing);
    } else if (!warp_enabled_) {
        grid_.reset();
    }

    if (!afterimages_enabled_) {
        for (auto& a : afterimages_) {
            a.alive = false;
        }
    }
}

void VFXSystem::reset() {
    grid_.reset();
    for (auto& p : particles_) p.alive = false;
    for (auto& r : rings_) r.alive = false;
    for (auto& a : afterimages_) a.alive = false;
    for (auto& arc : arcs_) arc.alive = false;
    for (auto& ft : texts_) ft.alive = false;
    flash_alpha_ = 0.0f;
    chromatic_flash_ = 0.0f;
}

float VFXSystem::rand_uniform(float lo, float hi) {
    std::uniform_real_distribution<float> dist(lo, hi);
    return dist(rng_);
}

VFXSystem::Particle& VFXSystem::alloc_particle() {
    const size_t cap = particles_.size();
    for (size_t i = 0; i < cap; ++i) {
        Particle& p = particles_[p_cursor_];
        p_cursor_ = (p_cursor_ + 1) % cap;
        if (!p.alive) return p;
    }
    Particle& p = particles_[p_cursor_];
    p_cursor_ = (p_cursor_ + 1) % cap;
    return p;
}

VFXSystem::ShockwaveRing& VFXSystem::alloc_ring() {
    const size_t cap = rings_.size();
    for (size_t i = 0; i < cap; ++i) {
        ShockwaveRing& r = rings_[r_cursor_];
        r_cursor_ = (r_cursor_ + 1) % cap;
        if (!r.alive) return r;
    }
    ShockwaveRing& r = rings_[r_cursor_];
    r_cursor_ = (r_cursor_ + 1) % cap;
    return r;
}

VFXSystem::Afterimage& VFXSystem::alloc_afterimage() {
    const size_t cap = afterimages_.size();
    for (size_t i = 0; i < cap; ++i) {
        Afterimage& a = afterimages_[a_cursor_];
        a_cursor_ = (a_cursor_ + 1) % cap;
        if (!a.alive) return a;
    }
    Afterimage& a = afterimages_[a_cursor_];
    a_cursor_ = (a_cursor_ + 1) % cap;
    return a;
}

VFXSystem::LightningArc& VFXSystem::alloc_arc() {
    const size_t cap = arcs_.size();
    for (size_t i = 0; i < cap; ++i) {
        LightningArc& arc = arcs_[l_cursor_];
        l_cursor_ = (l_cursor_ + 1) % cap;
        if (!arc.alive) return arc;
    }
    LightningArc& arc = arcs_[l_cursor_];
    l_cursor_ = (l_cursor_ + 1) % cap;
    return arc;
}

VFXSystem::FloatingText& VFXSystem::alloc_text() {
    const size_t cap = texts_.size();
    for (size_t i = 0; i < cap; ++i) {
        FloatingText& ft = texts_[t_cursor_];
        t_cursor_ = (t_cursor_ + 1) % cap;
        if (!ft.alive) return ft;
    }
    FloatingText& ft = texts_[t_cursor_];
    t_cursor_ = (t_cursor_ + 1) % cap;
    return ft;
}

void VFXSystem::burst(Vec2 pos, Color3 color, int count, Vec2 speed_range, Vec2 size_range, bool shard) {
    const float sz_min = size_range.x * 0.80f;
    const float sz_max = size_range.y * 0.80f;
    const int n = std::max(1, static_cast<int>(std::lround(static_cast<float>(count) * particle_scale_)));

    for (int i = 0; i < n; ++i) {
        Particle& p = alloc_particle();
        const float ang = rand_uniform(0.0f, kTwoPi);
        const float spd = rand_uniform(speed_range.x, speed_range.y);
        p.alive = true;
        p.x = pos.x;
        p.y = pos.y;
        p.vx = std::cos(ang) * spd;
        p.vy = std::sin(ang) * spd;
        p.size = std::max(1.2f, rand_uniform(sz_min, sz_max));
        p.color = (i % 4 != 0) ? color : lerp(color, Color3{255, 255, 255}, 0.30f);

        if (shard) {
            if (i % 3 == 0) {
                p.kind = 1;
                p.life = p.max_life = rand_uniform(0.18f, 0.36f);
                p.drag = 3.8f;
            } else {
                p.kind = 2;
                p.life = p.max_life = rand_uniform(0.28f, 0.56f);
                p.angle = rand_uniform(0.0f, kTwoPi);
                p.spin = rand_uniform(-12.0f, 12.0f);
                p.sides = (i % 2 == 0) ? 3 : 4;
                p.size = std::max(2.4f, p.size * 1.32f);
                p.drag = 3.2f;
            }
        } else {
            if (i % 2 == 0) {
                p.kind = 1;
                p.life = p.max_life = rand_uniform(0.16f, 0.34f);
                p.drag = 4.0f;
            } else {
                p.kind = 0;
                p.life = p.max_life = rand_uniform(0.20f, 0.44f);
                p.drag = 3.1f;
            }
        }
    }
}

void VFXSystem::spark(Vec2 pos, Vec2 vel, Color3 color, int count) {
    const float base_ang = std::atan2(vel.y, vel.x);
    const float base_spd = std::max(90.0f, vel.length());
    const int n = std::max(1, static_cast<int>(std::lround(static_cast<float>(count) * particle_scale_)));

    for (int i = 0; i < n; ++i) {
        Particle& p = alloc_particle();
        const float ang = base_ang + rand_uniform(-0.55f, 0.55f);
        const float spd = base_spd * rand_uniform(0.55f, 1.25f);
        p.alive = true;
        p.kind = 1;
        p.x = pos.x;
        p.y = pos.y;
        p.vx = std::cos(ang) * spd;
        p.vy = std::sin(ang) * spd;
        p.life = p.max_life = rand_uniform(0.14f, 0.30f);
        p.size = rand_uniform(1.5f, 2.8f);
        p.color = color;
        p.drag = 4.0f;
    }
}

void VFXSystem::ring(Vec2 pos, Color3 color, float max_radius, float duration, int width, float delay) {
    ShockwaveRing& r = alloc_ring();
    r.alive = true;
    r.x = pos.x;
    r.y = pos.y;
    r.color = color;
    r.max_radius = std::max(8.0f, max_radius);
    r.duration = std::max(0.05f, duration);
    r.t = -std::max(0.0f, delay);
    r.width = std::max(1, width);
}

void VFXSystem::afterimage(std::span<const Vec2> pts, Color3 color, float duration) {
    if (!afterimages_enabled_ || pts.size() < 3) return;
    Afterimage& a = alloc_afterimage();
    a.alive = true;
    a.pts.assign(pts.begin(), pts.end());
    a.color = color;
    a.duration = std::max(0.04f, duration);
    a.t = 0.0f;
}

void VFXSystem::build_arc_points(LightningArc& arc) {
    const float dx = arc.x2 - arc.x1;
    const float dy = arc.y2 - arc.y1;
    const float d = std::sqrt(dx * dx + dy * dy);
    arc.main_pts.clear();
    arc.branches.clear();

    if (d < 2.0f) {
        arc.main_pts.push_back({arc.x1, arc.y1});
        arc.main_pts.push_back({arc.x2, arc.y2});
        return;
    }

    const int segs = std::clamp(static_cast<int>(d / 24.0f), 5, 14);
    const float nx = -dy / d;
    const float ny = dx / d;
    const float amp = std::clamp(d * 0.14f, 6.0f, 28.0f);

    arc.main_pts.push_back({arc.x1, arc.y1});
    for (int i = 1; i < segs; ++i) {
        const float frac = static_cast<float>(i) / static_cast<float>(segs);
        const float env = std::sin(frac * kPi);
        const float jitter = rand_uniform(-amp, amp) * env;
        const Vec2 pt{arc.x1 + dx * frac + nx * jitter, arc.y1 + dy * frac + ny * jitter};
        arc.main_pts.push_back(pt);

        if ((i == segs / 3 || i == (2 * segs) / 3) && rand_uniform(0.0f, 1.0f) < 0.7f) {
            const float sign = (rand_uniform(0.0f, 1.0f) < 0.5f) ? -1.0f : 1.0f;
            const float b_ang = std::atan2(dy, dx) + sign * rand_uniform(0.35f, 0.85f);
            const float b_len = d * rand_uniform(0.14f, 0.28f);
            const Vec2 mid{
                pt.x + std::cos(b_ang) * (b_len * 0.5f) + rand_uniform(-5.0f, 5.0f),
                pt.y + std::sin(b_ang) * (b_len * 0.5f) + rand_uniform(-5.0f, 5.0f),
            };
            const Vec2 end{
                pt.x + std::cos(b_ang) * b_len,
                pt.y + std::sin(b_ang) * b_len,
            };
            arc.branches.push_back({pt, mid, end});
        }
    }
    arc.main_pts.push_back({arc.x2, arc.y2});
}

void VFXSystem::lightning(Vec2 p1, Vec2 p2, Color3 color, float duration) {
    LightningArc& arc = alloc_arc();
    arc.alive = true;
    arc.x1 = p1.x;
    arc.y1 = p1.y;
    arc.x2 = p2.x;
    arc.y2 = p2.y;
    arc.color = color;
    arc.duration = std::max(0.03f, duration);
    arc.t = 0.0f;
    arc.jitter_t = 0.045f;
    build_arc_points(arc);
}

void VFXSystem::floating_text(Vec2 pos, std::string_view msg, Color3 color, int size, float duration) {
    FloatingText& ft = alloc_text();
    ft.alive = true;
    ft.x = pos.x;
    ft.y = pos.y;
    ft.vy = -44.0f;
    ft.msg.assign(msg);
    ft.color = color;
    ft.size = std::max(10, size);
    ft.duration = std::max(0.1f, duration);
    ft.t = 0.0f;
}

void VFXSystem::grid_impulse(Vec2 pos, float strength, float radius, bool force) {
    if (!warp_enabled_) return;
    grid_.impulse(pos, strength, radius, force);
}

void VFXSystem::trigger_flash(Color3 color, float alpha) {
    flash_color_ = color;
    flash_alpha_ = std::max(flash_alpha_, std::min(220.0f, alpha));
}

void VFXSystem::trigger_chromatic_flash(float intensity) {
    chromatic_flash_ = std::max(chromatic_flash_, std::clamp(intensity, 0.0f, 0.05f));
}

void VFXSystem::trigger_death_explosion(Vec2 pos, Color3 color, std::span<const Vec2> ship_pts) {
    const Color3 hot_col = lerp(color, Color3{255, 255, 255}, 0.65f);
    const Color3 ember_col = lerp(color, Color3{255, 95, 65}, 0.55f);

    // 1. Core implosion: inward-sucking energy streaks
    for (int i = 0; i < 18; ++i) {
        Particle& p = alloc_particle();
        const float ang = rand_uniform(0.0f, kTwoPi);
        const float r0 = rand_uniform(28.0f, 56.0f);
        const float spd = rand_uniform(160.0f, 260.0f);
        p.alive = true;
        p.kind = 1;
        p.x = pos.x + std::cos(ang) * r0;
        p.y = pos.y + std::sin(ang) * r0;
        p.vx = -std::cos(ang) * spd;
        p.vy = -std::sin(ang) * spd;
        p.life = p.max_life = rand_uniform(0.14f, 0.26f);
        p.size = rand_uniform(2.0f, 3.6f);
        p.color = hot_col;
        p.drag = 0.6f;
    }

    // 2. Three staggered shockwave rings
    ring(pos, hot_col, 135.0f, 0.45f, 4, 0.0f);
    ring(pos, color, 215.0f, 0.62f, 3, 0.07f);
    ring(pos, ember_col, 295.0f, 0.82f, 2, 0.15f);

    // 3. 36 high-speed glowing hull shards
    const int shard_count = (particle_scale_ >= 0.6f) ? 36 : 18;
    for (int i = 0; i < shard_count; ++i) {
        Particle& p = alloc_particle();
        const float ang = (static_cast<float>(i) / static_cast<float>(shard_count)) * kTwoPi + rand_uniform(-0.14f, 0.14f);
        const float spd = rand_uniform(150.0f, 520.0f);
        p.alive = true;
        p.kind = 2;
        p.x = pos.x;
        p.y = pos.y;
        p.vx = std::cos(ang) * spd;
        p.vy = std::sin(ang) * spd;
        p.life = p.max_life = rand_uniform(0.45f, 1.05f);
        p.angle = rand_uniform(0.0f, kTwoPi);
        p.spin = rand_uniform(-16.0f, 16.0f);
        p.sides = (i % 2 == 0) ? 3 : 4;
        p.size = rand_uniform(4.0f, 8.0f);
        p.color = (i % 5 == 0) ? hot_col : ((i % 3 == 0) ? ember_col : color);
        p.drag = 2.1f;
    }

    // Hull vertex sparks & afterimage echo
    if (ship_pts.size() >= 3) {
        afterimage(ship_pts, hot_col, 0.55f);
        for (const Vec2& vpt : ship_pts) {
            spark(vpt, {(vpt.x - pos.x) * 18.0f, (vpt.y - pos.y) * 18.0f}, hot_col, 3);
        }
    }

    // 4. Long-lived glowing ember cloud
    const int ember_count = std::max(10, static_cast<int>(std::lround(28.0f * std::min(1.35f, particle_scale_))));
    for (int i = 0; i < ember_count; ++i) {
        Particle& p = alloc_particle();
        const float ang = rand_uniform(0.0f, kTwoPi);
        const float spd = rand_uniform(25.0f, 155.0f);
        p.alive = true;
        p.kind = 0;
        p.x = pos.x + rand_uniform(-8.0f, 8.0f);
        p.y = pos.y + rand_uniform(-8.0f, 8.0f);
        p.vx = std::cos(ang) * spd;
        p.vy = std::sin(ang) * spd;
        p.life = p.max_life = rand_uniform(0.65f, 1.35f);
        p.size = rand_uniform(2.2f, 5.2f);
        p.color = (i % 2 == 0) ? ember_col : color;
        p.drag = 1.15f;
    }

    // 5. Giant warp grid crater + flash + chromatic aberration flash
    grid_impulse(pos, 48.0f, 260.0f, true);
    trigger_flash(lerp(color, Color3{255, 80, 130}, 0.35f), 165.0f);
    trigger_chromatic_flash(0.022f);
}

void VFXSystem::update(float dt, Vec2 player_vel) {
    if (dt <= 0.0f) return;
    dt = std::min(dt, 0.05f);

    starfield_.update(dt, player_vel);
    if (warp_enabled_) {
        grid_.update(dt);
    }

    for (auto& p : particles_) {
        if (!p.alive) continue;
        p.life -= dt;
        if (p.life <= 0.0f) {
            p.alive = false;
            continue;
        }
        const float damp = std::exp(-p.drag * dt);
        p.vx *= damp;
        p.vy *= damp;
        p.x += p.vx * dt;
        p.y += p.vy * dt;
        if (p.kind == 2) {
            p.angle += p.spin * dt;
        }
    }

    for (auto& r : rings_) {
        if (!r.alive) continue;
        r.t += dt;
        if (r.t >= r.duration) {
            r.alive = false;
        }
    }

    for (auto& a : afterimages_) {
        if (!a.alive) continue;
        a.t += dt;
        if (a.t >= a.duration) {
            a.alive = false;
        }
    }

    for (auto& arc : arcs_) {
        if (!arc.alive) continue;
        arc.t += dt;
        if (arc.t >= arc.duration) {
            arc.alive = false;
            continue;
        }
        arc.jitter_t -= dt;
        if (arc.jitter_t <= 0.0f) {
            arc.jitter_t = 0.045f;
            build_arc_points(arc);
        }
    }

    for (auto& ft : texts_) {
        if (!ft.alive) continue;
        ft.t += dt;
        if (ft.t >= ft.duration) {
            ft.alive = false;
            continue;
        }
        ft.y += ft.vy * dt;
        ft.vy *= std::exp(-2.2f * dt);
    }

    if (flash_alpha_ > 0.0f) {
        flash_alpha_ = std::max(0.0f, flash_alpha_ - 280.0f * dt);
    }
    if (chromatic_flash_ > 0.0f) {
        chromatic_flash_ = std::max(0.0f, chromatic_flash_ - 0.038f * dt);
    }
}

void VFXSystem::draw_background(RendererGL& renderer, const Theme& theme, float sx, float sy, float t) const {
    starfield_.draw(renderer, theme, sx, sy, t, nebula_enabled_);
    renderer.flush_glows();
    grid_.draw(renderer, theme, sx, sy);
}

void VFXSystem::draw_world_fx(RendererGL& renderer, float sx, float sy) const {
    // 1. Afterimages
    if (afterimages_enabled_) {
        std::vector<Vec2> spts;
        for (const auto& a : afterimages_) {
            if (!a.alive || a.pts.size() < 3) continue;
            const float fade = std::max(0.0f, 1.0f - a.t / a.duration);
            spts.resize(a.pts.size());
            for (size_t i = 0; i < a.pts.size(); ++i) {
                spts[i] = {a.pts[i].x + sx, a.pts[i].y + sy};
            }
            renderer.fill_poly(spts, a.color, 115.0f * fade * fade);
            renderer.draw_poly(spts, lerp(a.color, Color3{255, 255, 255}, 0.35f), 1.0f, 200.0f * fade);
        }
    }

    // 2. Shockwave rings
    for (const auto& r : rings_) {
        if (!r.alive || r.t < 0.0f) continue;
        const float p = r.t / r.duration;
        const float ease = 1.0f - std::pow(1.0f - p, 2.6f);
        const float rad = std::max(2.0f, r.max_radius * ease);
        const float fade = std::pow(1.0f - p, 1.35f);
        const Vec2 pos{r.x + sx, r.y + sy};
        const float a_main = 255.0f * fade;
        if (fade > 0.25f && rad > 6.0f) {
            renderer.draw_circle(pos, rad, r.color, std::min(rad, static_cast<float>(r.width + 2)), 85.0f * fade);
        }
        renderer.draw_circle(pos, rad, r.color, std::min(rad, static_cast<float>(r.width)), a_main, false, 1.2f);
        if (fade > 0.35f && r.width >= 2) {
            renderer.draw_circle(pos, rad, lerp(r.color, Color3{255, 255, 255}, 0.55f), 1.0f, a_main, false, 1.35f);
        }
    }

    // 3. Chain lightning arcs
    std::vector<Vec2> shifted;
    for (const auto& arc : arcs_) {
        if (!arc.alive || arc.main_pts.size() < 2) continue;
        const float fade = std::max(0.0f, 1.0f - arc.t / arc.duration);
        const float a_main = 255.0f * fade;

        shifted.resize(arc.main_pts.size());
        for (size_t i = 0; i < arc.main_pts.size(); ++i) {
            shifted[i] = {arc.main_pts[i].x + sx, arc.main_pts[i].y + sy};
        }
        renderer.draw_lines(shifted, arc.color, false, 4.0f, 110.0f * fade);
        renderer.draw_lines(shifted, arc.color, false, 2.0f, a_main, false, 1.25f);
        renderer.draw_lines(shifted, Color3{245, 252, 255}, false, 1.0f, a_main, false, 1.4f);

        for (const auto& b : arc.branches) {
            shifted.resize(b.size());
            for (size_t i = 0; i < b.size(); ++i) {
                shifted[i] = {b[i].x + sx, b[i].y + sy};
            }
            renderer.draw_lines(shifted, arc.color, false, 2.0f, a_main);
            renderer.draw_lines(shifted, Color3{245, 252, 255}, false, 1.0f, a_main);
        }

        if (glow_enabled_ && fade > 0.3f) {
            const float alpha_g = 140.0f * fade;
            renderer.blit_glow({arc.main_pts.front().x + sx, arc.main_pts.front().y + sy}, arc.color, 14.0f, alpha_g);
            renderer.blit_glow({arc.main_pts.back().x + sx, arc.main_pts.back().y + sy}, arc.color, 14.0f, alpha_g);
        }
    }

    // 4. Particles
    Vec2 shard_pts[4];
    for (const auto& p : particles_) {
        if (!p.alive) continue;
        const float fade = std::max(0.0f, p.life / p.max_life);
        const float px = p.x + sx;
        const float py = p.y + sy;
        const float a_p = 255.0f * fade;

        if (p.kind == 1) {
            const float tx = px - p.vx * 0.032f;
            const float ty = py - p.vy * 0.032f;
            renderer.draw_line({px, py}, {tx, ty}, p.color, std::max(1.0f, p.size * 0.6f), a_p);
            if (fade > 0.45f) {
                renderer.fill_circle({px, py}, 1.3f, lerp(p.color, Color3{255, 255, 255}, 0.5f), a_p);
            }
        } else if (p.kind == 2) {
            const float r = std::max(2.0f, p.size * (0.45f + 0.55f * fade));
            const int sides = (p.sides == 4) ? 4 : 3;
            const float step = kTwoPi / static_cast<float>(sides);
            for (int k = 0; k < sides; ++k) {
                const float ang = p.angle + static_cast<float>(k) * step;
                shard_pts[k] = {px + std::cos(ang) * r, py + std::sin(ang) * r};
            }
            const std::span<const Vec2> sp(shard_pts, static_cast<size_t>(sides));
            renderer.fill_poly(sp, p.color, a_p);
            if (fade > 0.35f) {
                renderer.draw_poly(sp, lerp(p.color, Color3{255, 255, 255}, 0.45f), 1.0f, a_p);
            }
        } else {
            const float rad = std::max(1.0f, p.size * (0.35f + 0.65f * fade));
            if (glow_enabled_ && rad >= 1.8f && fade > 0.25f) {
                renderer.blit_glow({px, py}, p.color, std::max(4.0f, rad * 2.2f), 88.0f * fade);
            }
            renderer.fill_circle({px, py}, rad, p.color, a_p);
            if (rad >= 2.0f && fade > 0.5f) {
                renderer.fill_circle({px, py}, std::max(1.0f, rad * 0.5f), lerp(p.color, Color3{255, 255, 255}, 0.6f), a_p);
            }
        }
    }

    // Flush all deferred world/entity/particle additive glows in 1 single draw call
    renderer.flush_glows();
}

void VFXSystem::draw_text_centered(RendererGL& renderer, Vec2 pos, std::string_view msg,
                                   Color3 col, int size, float alpha) const {
    if (text_drawer_) {
        text_drawer_(renderer, pos, msg, col, size, alpha);
    } else {
        draw_stroke_text(renderer, {pos.x + 1.5f, pos.y + 1.5f}, msg, Color3{6, 8, 18}, size, alpha * 0.85f);
        draw_stroke_text(renderer, pos, msg, col, size, alpha);
    }
}

void VFXSystem::draw_foreground_fx(RendererGL& renderer, float sx, float sy, bool scanlines) const {
    // Sync post-process shader toggles on RendererGL
    renderer.set_vignette_enabled(vignette_enabled_);
    renderer.set_scanlines_enabled(scanlines && scanlines_enabled_);
    renderer.set_chromatic_aberration(chromatic_flash_);

    // 1. Floating text popups
    for (const auto& ft : texts_) {
        if (!ft.alive) continue;
        const float p = ft.t / ft.duration;
        const float pop = (p < 0.14f) ? (1.28f - 0.28f * (p / 0.14f)) : 1.0f;
        const float alpha = (p < 0.55f) ? 255.0f : std::max(0.0f, 255.0f * (1.0f - (p - 0.55f) / 0.45f));
        const int sz = std::max(10, static_cast<int>(std::lround(static_cast<float>(ft.size) * pop)));
        draw_text_centered(renderer, {ft.x + sx, ft.y + sy}, ft.msg, ft.color, sz, alpha);
    }

    // 2. Screen flash overlay
    if (flash_alpha_ > 1.0f) {
        renderer.fill_rect(
            {0.0f, 0.0f, static_cast<float>(renderer.logical_width()), static_cast<float>(renderer.logical_height())},
            flash_color_, flash_alpha_);
    }
}

void VFXSystem::draw_reticle(RendererGL& renderer, Vec2 pos, Color3 color, float radius,
                             bool locking, bool auto_fire, bool is_gamepad) const {
    const float r = std::max(6.0f, radius);
    const Color3 core_col = lerp(color, Color3{255, 255, 255}, 0.68f);

    if (locking && glow_enabled_) {
        renderer.blit_glow(pos, color, std::max(8.0f, r), 95.0f);
    }
    if (is_gamepad) {
        renderer.draw_circle(pos, r, scale_color(color, 0.72f), 1.0f);
    } else {
        const float b = std::max(3.0f, r * 0.5f);
        const Vec2 dirs[4] = {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
        for (const auto& d : dirs) {
            const Vec2 corner{pos.x + d.x * r, pos.y + d.y * r};
            renderer.draw_line(corner, {corner.x - d.x * b, corner.y}, color, 2.0f);
            renderer.draw_line(corner, {corner.x, corner.y - d.y * b}, color, 2.0f);
        }
    }

    const float inner_t = std::max(3.0f, r * 0.45f);
    const float outer_t = r * 1.25f;
    renderer.draw_line({pos.x - outer_t, pos.y}, {pos.x - inner_t, pos.y}, color, 1.0f);
    renderer.draw_line({pos.x + inner_t, pos.y}, {pos.x + outer_t, pos.y}, color, 1.0f);
    renderer.draw_line({pos.x, pos.y - outer_t}, {pos.x, pos.y - inner_t}, color, 1.0f);
    renderer.draw_line({pos.x, pos.y + inner_t}, {pos.x, pos.y + outer_t}, color, 1.0f);

    if (locking) {
        const float d = std::max(4.0f, r * 0.58f);
        const Vec2 dpts[4] = {{pos.x, pos.y - d}, {pos.x + d, pos.y}, {pos.x, pos.y + d}, {pos.x - d, pos.y}};
        renderer.draw_poly(dpts, core_col, 1.0f);
    }

    if (auto_fire) {
        const float diag = std::max(5.0f, (r + 4.0f) * 0.7071f);
        const Vec2 dirs[4] = {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
        for (const auto& d : dirs) {
            renderer.fill_circle({pos.x + d.x * diag, pos.y + d.y * diag}, 2.0f, core_col);
        }
    }

    renderer.fill_circle(pos, 2.0f, core_col);
}

void VFXSystem::draw_offscreen_indicators(RendererGL& renderer,
                                          std::span<const OffscreenThreat> threats,
                                          const Theme& theme) const {
    if (threats.empty()) return;

    const float sw = static_cast<float>(renderer.logical_width());
    const float sh = static_cast<float>(renderer.logical_height());
    constexpr float kMargin = 22.0f;
    const float cx = sw * 0.5f;
    const float cy = sh * 0.5f;
    const float half_w = std::max(10.0f, cx - kMargin);
    const float half_h = std::max(10.0f, cy - kMargin);

    for (const auto& item : threats) {
        if (item.pos.x >= 8.0f && item.pos.x <= sw - 8.0f &&
            item.pos.y >= 8.0f && item.pos.y <= sh - 8.0f) {
            continue;
        }
        const float dx = item.pos.x - cx;
        const float dy = item.pos.y - cy;
        if (std::abs(dx) < 1e-4f && std::abs(dy) < 1e-4f) continue;

        const float sx_scale = (std::abs(dx) > 1e-4f) ? (half_w / std::abs(dx)) : 1e9f;
        const float sy_scale = (std::abs(dy) > 1e-4f) ? (half_h / std::abs(dy)) : 1e9f;
        const float s = std::min({sx_scale, sy_scale, 1.0f});
        const float ix = cx + dx * s;
        const float iy = cy + dy * s;
        const float ang = std::atan2(dy, dx);

        const float sz = (item.kind == "boss") ? 12.0f : ((item.kind == "sniper") ? 9.5f : 8.0f);
        const Vec2 tri[3] = {
            {ix + std::cos(ang) * sz, iy + std::sin(ang) * sz},
            {ix + std::cos(ang + 2.38f) * (sz * 0.9f), iy + std::sin(ang + 2.38f) * (sz * 0.9f)},
            {ix + std::cos(ang - 2.38f) * (sz * 0.9f), iy + std::sin(ang - 2.38f) * (sz * 0.9f)},
        };

        if (glow_enabled_) {
            renderer.blit_glow({ix, iy}, item.color, std::max(10.0f, sz * 1.6f), 90.0f);
        }
        renderer.fill_poly(tri, item.color);
        renderer.draw_poly(tri, theme.white, 1.0f);

        if (item.kind == "boss") {
            const float bx = ix - std::cos(ang) * 7.0f;
            const float by = iy - std::sin(ang) * 7.0f;
            const Vec2 chev[3] = {
                {bx + std::cos(ang + 2.38f) * (sz * 0.7f), by + std::sin(ang + 2.38f) * (sz * 0.7f)},
                {bx, by},
                {bx + std::cos(ang - 2.38f) * (sz * 0.7f), by + std::sin(ang - 2.38f) * (sz * 0.7f)},
            };
            renderer.draw_lines(chev, theme.white, false, 2.0f);
        }
    }
}

void VFXSystem::draw_damage_vignette(RendererGL& renderer, float intensity, Color3 color) const {
    const float t = std::clamp(intensity, 0.0f, 1.0f);
    if (t <= 0.01f) return;

    const float sw = static_cast<float>(renderer.logical_width());
    const float sh = static_cast<float>(renderer.logical_height());
    const float max_a = 135.0f * t;
    constexpr int kLayers = 4;
    for (int i = 0; i < kLayers; ++i) {
        const float frac = 1.0f - static_cast<float>(i) / static_cast<float>(kLayers);
        const float edge = 14.0f + static_cast<float>(i) * 16.0f;
        const float a = max_a * frac * 0.45f;
        renderer.fill_rect({0.0f, 0.0f, sw, edge}, color, a, true);
        renderer.fill_rect({0.0f, sh - edge, sw, edge}, color, a, true);
        renderer.fill_rect({0.0f, edge, edge, sh - 2.0f * edge}, color, a, true);
        renderer.fill_rect({sw - edge, edge, edge, sh - 2.0f * edge}, color, a, true);
    }
}

void VFXSystem::draw_p2_ring(RendererGL& renderer, Vec2 pos, float radius,
                             Color3 color, std::string_view label, float t) const {
    const float r = std::max(10.0f, radius);
    const float rot = t * 1.8f;

    if (glow_enabled_) {
        renderer.blit_glow(pos, color, r * 1.45f, 70.0f);
    }

    constexpr float kArcSpan = 0.92f;
    Vec2 pts[5];
    for (int k = 0; k < 4; ++k) {
        const float a0 = rot + static_cast<float>(k) * (kTwoPi * 0.25f);
        for (int s = 0; s < 5; ++s) {
            const float a = a0 + kArcSpan * (static_cast<float>(s) / 4.0f);
            pts[s] = {pos.x + std::cos(a) * r, pos.y + std::sin(a) * r};
        }
        renderer.draw_lines(pts, color, false, 2.0f, 210.0f);
    }

    if (!label.empty()) {
        const Color3 tag_col = lerp(color, Color3{255, 255, 255}, 0.35f);
        draw_text_centered(renderer, {pos.x, pos.y - r - 9.0f}, label, tag_col, 12, 240.0f);
    }
}

void VFXSystem::draw_gauntlet_fx(RendererGL& renderer, std::string_view fx_type, Vec2 pos,
                                 std::optional<Vec2> target_pos, Color3 color,
                                 float radius, float progress, float t) const {
    const Color3 core_col = lerp(color, Color3{255, 255, 255}, 0.55f);
    const float r = std::max(8.0f, radius);
    const float prog = std::clamp(progress, 0.0f, 1.0f);

    if ((fx_type == "beam" || fx_type == "pylon_beam" || fx_type == "gate" || fx_type == "barrier") && target_pos.has_value()) {
        const Vec2 q = *target_pos;
        const float dx = q.x - pos.x;
        const float dy = q.y - pos.y;
        const float d = std::sqrt(dx * dx + dy * dy);
        const float pulse = 0.72f + 0.28f * std::sin(t * 9.0f);
        const bool is_gate = (fx_type == "gate" || fx_type == "barrier");

        renderer.draw_line(pos, q, scale_color(color, 0.45f), is_gate ? 6.0f : 5.0f, 130.0f * pulse);
        renderer.draw_line(pos, q, color, is_gate ? 3.0f : 2.0f, 235.0f, false, 1.25f);
        renderer.draw_line(pos, q, core_col, 1.0f, 245.0f, false, 1.4f);
        if (glow_enabled_) {
            renderer.blit_glow(pos, color, 18.0f, 130.0f);
            renderer.blit_glow(q, color, 18.0f, 130.0f);
        }
        renderer.fill_circle(pos, 5.0f, core_col);
        renderer.fill_circle(q, 5.0f, core_col);

        if (d > 20.0f) {
            const int nodes = is_gate ? 4 : 3;
            for (int k = 0; k < nodes; ++k) {
                const float frac = std::fmod(t * (is_gate ? 0.7f : 1.2f) + static_cast<float>(k) / static_cast<float>(nodes), 1.0f);
                renderer.fill_circle({pos.x + dx * frac, pos.y + dy * frac}, 3.2f, core_col, 220.0f);
            }
        }
        return;
    }

    if (fx_type == "pylon" || fx_type == "pad") {
        draw_neon_circle(renderer, scale_color(color, 0.55f + 0.45f * prog), pos, r, 2.0f, glow_enabled_);
        if (prog > 0.02f) {
            const int segs = std::max(4, static_cast<int>(24.0f * prog));
            std::vector<Vec2> arc_pts;
            arc_pts.reserve(static_cast<size_t>(segs) + 1);
            for (int s = 0; s <= segs; ++s) {
                const float a = -kHalfPi + kTwoPi * prog * (static_cast<float>(s) / static_cast<float>(segs));
                arc_pts.push_back({pos.x + std::cos(a) * (r - 5.0f), pos.y + std::sin(a) * (r - 5.0f)});
            }
            renderer.draw_lines(arc_pts, core_col, false, 3.0f, 240.0f);
        }
        const float d = r * 0.35f;
        const float rot = t * (1.2f + 2.5f * prog);
        const Vec2 dpts[4] = {
            {pos.x + std::cos(rot) * d, pos.y + std::sin(rot) * d},
            {pos.x + std::cos(rot + kHalfPi) * d, pos.y + std::sin(rot + kHalfPi) * d},
            {pos.x + std::cos(rot + kPi) * d, pos.y + std::sin(rot + kPi) * d},
            {pos.x + std::cos(rot + kPi + kHalfPi) * d, pos.y + std::sin(rot + kPi + kHalfPi) * d},
        };
        draw_neon_poly(renderer, core_col, dpts, 2.0f, false);
        return;
    }

    // Default: "portal"
    const float pulse = 0.8f + 0.2f * std::sin(t * 5.0f);
    const float intensity = 0.35f + 0.65f * prog;
    if (glow_enabled_) {
        renderer.blit_glow(pos, color, r * 1.9f, 145.0f * intensity * pulse);
    }
    draw_neon_circle(renderer, scale_color(color, intensity), pos, r, 3.0f, false);
    draw_neon_circle(renderer, core_col, pos, r * 0.68f, 2.0f, false);
    for (int k = 0; k < 4; ++k) {
        const float ang = t * (1.8f + 1.4f * prog) + static_cast<float>(k) * kHalfPi;
        const Vec2 chev[3] = {
            {pos.x + std::cos(ang + 0.24f) * (r * 0.48f), pos.y + std::sin(ang + 0.24f) * (r * 0.48f)},
            {pos.x + std::cos(ang) * (r * 0.88f), pos.y + std::sin(ang) * (r * 0.88f)},
            {pos.x + std::cos(ang - 0.24f) * (r * 0.48f), pos.y + std::sin(ang - 0.24f) * (r * 0.48f)},
        };
        renderer.draw_lines(chev, core_col, false, 2.0f, 230.0f * intensity);
    }
}

int VFXSystem::active_particle_count() const {
    int c = 0;
    for (const auto& p : particles_) if (p.alive) ++c;
    return c;
}

int VFXSystem::active_ring_count() const {
    int c = 0;
    for (const auto& r : rings_) if (r.alive) ++c;
    return c;
}

int VFXSystem::active_arc_count() const {
    int c = 0;
    for (const auto& a : arcs_) if (a.alive) ++c;
    return c;
}

int VFXSystem::active_afterimage_count() const {
    int c = 0;
    for (const auto& a : afterimages_) if (a.alive) ++c;
    return c;
}

int VFXSystem::active_text_count() const {
    int c = 0;
    for (const auto& t : texts_) if (t.alive) ++c;
    return c;
}

}  // namespace nd::gfx
