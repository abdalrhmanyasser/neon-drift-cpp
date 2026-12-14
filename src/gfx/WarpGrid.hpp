#pragma once

#include "core/Config.hpp"
#include "core/Math.hpp"
#include "gfx/RendererGL.hpp"

#include <vector>

namespace nd::gfx {

/// Deformable mass-spring neon background grid using contiguous flat float arrays
/// and batched GL_LINES rendering.
class WarpGrid {
public:
    WarpGrid(int w = kScreenW, int h = kScreenH, int spacing = 50);

    void resize(int w, int h, int spacing);
    void reset();

    /// Apply a localized radial elastic ripple impulse (throttled to <= 3 per tick unless force=true).
    void impulse(Vec2 pos, float strength = 22.0f, float radius = 150.0f, bool force = false);

    /// Advance spring simulation with sub-stepping for stability.
    void update(float dt);

    /// Render the grid via RendererGL batched GL_LINES.
    void draw(RendererGL& renderer, const Theme& theme, float sx = 0.0f, float sy = 0.0f) const;

    int width() const { return w_; }
    int height() const { return h_; }
    int spacing() const { return spacing_; }
    int cols() const { return cols_; }
    int rows() const { return rows_; }
    bool is_calm() const { return calm_; }
    int impulses_this_tick() const { return impulses_this_tick_; }

    const std::vector<float>& dx() const { return dx_; }
    const std::vector<float>& dy() const { return dy_; }
    const std::vector<float>& vx() const { return vx_; }
    const std::vector<float>& vy() const { return vy_; }

private:
    Color3 seg_color(float mag, Color3 base_col, Color3 bright_col, Color3 peak_col) const;

    int w_ = kScreenW;
    int h_ = kScreenH;
    int spacing_ = 50;
    int cols_ = 0;
    int rows_ = 0;

    std::vector<float> rest_x_;
    std::vector<float> rest_y_;
    std::vector<float> dx_;
    std::vector<float> dy_;
    std::vector<float> vx_;
    std::vector<float> vy_;
    mutable std::vector<float> mag_;

    bool calm_ = true;
    int impulses_this_tick_ = 0;
    int max_impulses_per_tick_ = 3;

    float k_anchor_ = 48.0f;
    float k_neighbor_ = 72.0f;
    float damping_ = 4.6f;
    float max_disp_ = 39.0f;
};

}  // namespace nd::gfx
