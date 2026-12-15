#include "gfx/WarpGrid.hpp"

#include <algorithm>
#include <cmath>

namespace nd::gfx {

WarpGrid::WarpGrid(int w, int h, int spacing) {
    resize(w, h, spacing);
}

void WarpGrid::resize(int w, int h, int spacing) {
    w_ = std::max(64, w);
    h_ = std::max(64, h);
    spacing_ = std::max(20, spacing);

    std::vector<float> xs;
    for (int x = 0; x <= w_; x += spacing_) {
        xs.push_back(static_cast<float>(x));
    }
    if (xs.empty() || xs.back() < static_cast<float>(w_)) {
        xs.push_back(static_cast<float>(w_));
    }

    std::vector<float> ys;
    for (int y = 0; y <= h_; y += spacing_) {
        ys.push_back(static_cast<float>(y));
    }
    if (ys.empty() || ys.back() < static_cast<float>(h_)) {
        ys.push_back(static_cast<float>(h_));
    }

    cols_ = static_cast<int>(xs.size());
    rows_ = static_cast<int>(ys.size());
    const size_t total = static_cast<size_t>(rows_) * static_cast<size_t>(cols_);

    rest_x_.resize(total);
    rest_y_.resize(total);
    for (int r = 0; r < rows_; ++r) {
        for (int c = 0; c < cols_; ++c) {
            const size_t idx = static_cast<size_t>(r) * cols_ + c;
            rest_x_[idx] = xs[c];
            rest_y_[idx] = ys[r];
        }
    }

    dx_.assign(total, 0.0f);
    dy_.assign(total, 0.0f);
    vx_.assign(total, 0.0f);
    vy_.assign(total, 0.0f);
    mag_.assign(total, 0.0f);

    max_disp_ = static_cast<float>(spacing_) * 0.78f;
    calm_ = true;
    impulses_this_tick_ = 0;
}

void WarpGrid::reset() {
    std::fill(dx_.begin(), dx_.end(), 0.0f);
    std::fill(dy_.begin(), dy_.end(), 0.0f);
    std::fill(vx_.begin(), vx_.end(), 0.0f);
    std::fill(vy_.begin(), vy_.end(), 0.0f);
    calm_ = true;
    impulses_this_tick_ = 0;
}

void WarpGrid::impulse(Vec2 pos, float strength, float radius, bool force) {
    if (!force && impulses_this_tick_ >= max_impulses_per_tick_) {
        return;
    }
    ++impulses_this_tick_;

    const float rad = std::max(12.0f, radius);
    const float pad = rad + static_cast<float>(spacing_);
    const int c0 = std::max(1, static_cast<int>(std::floor((pos.x - pad) / static_cast<float>(spacing_))));
    const int c1 = std::min(cols_ - 1, static_cast<int>(std::floor((pos.x + pad) / static_cast<float>(spacing_))) + 1);
    const int r0 = std::max(1, static_cast<int>(std::floor((pos.y - pad) / static_cast<float>(spacing_))));
    const int r1 = std::min(rows_ - 1, static_cast<int>(std::floor((pos.y + pad) / static_cast<float>(spacing_))) + 1);
    if (r0 >= r1 || c0 >= c1) {
        return;
    }

    const float vel_scale = strength * 14.5f;
    bool hit_any = false;

    for (int r = r0; r < r1; ++r) {
        const size_t row_off = static_cast<size_t>(r) * cols_;
        for (int c = c0; c < c1; ++c) {
            const size_t idx = row_off + c;
            const float ox = (rest_x_[idx] + dx_[idx]) - pos.x;
            const float oy = (rest_y_[idx] + dy_[idx]) - pos.y;
            const float dist = std::sqrt(ox * ox + oy * oy);
            if (dist > 1.0f && dist < rad) {
                const float falloff = std::pow(1.0f - dist / rad, 1.45f);
                const float inv_d = 1.0f / dist;
                vx_[idx] += ox * inv_d * falloff * vel_scale;
                vy_[idx] += oy * inv_d * falloff * vel_scale;
                hit_any = true;
            }
        }
    }

    if (hit_any) {
        calm_ = false;
    }
}

void WarpGrid::update(float dt) {
    impulses_this_tick_ = 0;
    if (calm_ || dt <= 0.0f || rows_ < 3 || cols_ < 3) {
        return;
    }

    dt = std::min(dt, 0.05f);
    const int steps = (dt > 0.018f) ? 2 : 1;
    const float h = dt / static_cast<float>(steps);

    for (int step = 0; step < steps; ++step) {
        for (int r = 1; r < rows_ - 1; ++r) {
            const size_t row_off = static_cast<size_t>(r) * cols_;
            for (int c = 1; c < cols_ - 1; ++c) {
                const size_t idx = row_off + c;
                const float lap_x = dx_[idx - cols_] + dx_[idx + cols_] + dx_[idx - 1] + dx_[idx + 1] - 4.0f * dx_[idx];
                const float lap_y = dy_[idx - cols_] + dy_[idx + cols_] + dy_[idx - 1] + dy_[idx + 1] - 4.0f * dy_[idx];

                const float ax = -k_anchor_ * dx_[idx] + k_neighbor_ * lap_x - damping_ * vx_[idx];
                const float ay = -k_anchor_ * dy_[idx] + k_neighbor_ * lap_y - damping_ * vy_[idx];

                vx_[idx] += ax * h;
                vy_[idx] += ay * h;
            }
        }
        for (int r = 1; r < rows_ - 1; ++r) {
            const size_t row_off = static_cast<size_t>(r) * cols_;
            for (int c = 1; c < cols_ - 1; ++c) {
                const size_t idx = row_off + c;
                dx_[idx] = std::clamp(dx_[idx] + vx_[idx] * h, -max_disp_, max_disp_);
                dy_[idx] = std::clamp(dy_[idx] + vy_[idx] * h, -max_disp_, max_disp_);
            }
        }
    }

    float max_d = 0.0f;
    float max_v = 0.0f;
    const size_t total = dx_.size();
    for (size_t i = 0; i < total; ++i) {
        max_d = std::max(max_d, std::max(std::abs(dx_[i]), std::abs(dy_[i])));
        max_v = std::max(max_v, std::max(std::abs(vx_[i]), std::abs(vy_[i])));
    }
    if (max_d < 0.02f && max_v < 0.08f) {
        reset();
    }
}

Color3 WarpGrid::seg_color(float mag, Color3 base_col, Color3 bright_col, Color3 peak_col) const {
    const float t = std::min(0.78f, mag * (1.0f / 18.0f));
    if (t < 0.45f) {
        return lerp(base_col, bright_col, t / 0.45f);
    }
    return lerp(bright_col, peak_col, (t - 0.45f) / 0.33f);
}

void WarpGrid::draw(RendererGL& renderer, const Theme& theme, float sx, float sy) const {
    if (rows_ < 2 || cols_ < 2) return;

    const Color3 base_col = lerp(theme.grid, theme.void_col, 0.42f);
    const Color3 bright_col = lerp(theme.grid_bright, theme.void_col, 0.28f);
    const Color3 peak_col = lerp(lerp(theme.grid_bright, theme.primary, 0.28f), theme.void_col, 0.25f);

    if (calm_) {
        const float x0 = rest_x_[0] + sx;
        const float x1 = rest_x_[cols_ - 1] + sx;
        const float y0 = rest_y_[0] + sy;
        const float y1 = rest_y_[static_cast<size_t>(rows_ - 1) * cols_] + sy;
        for (int r = 0; r < rows_; ++r) {
            const float y = rest_y_[static_cast<size_t>(r) * cols_] + sy;
            renderer.draw_line({x0, y}, {x1, y}, base_col, 1.0f, 255.0f, false, 1.0f, true);
        }
        for (int c = 0; c < cols_; ++c) {
            const float x = rest_x_[c] + sx;
            renderer.draw_line({x, y0}, {x, y1}, base_col, 1.0f, 255.0f, false, 1.0f, true);
        }
        return;
    }

    const size_t total = dx_.size();
    for (size_t i = 0; i < total; ++i) {
        mag_[i] = std::sqrt(dx_[i] * dx_[i] + dy_[i] * dy_[i]);
    }

    // Horizontal lines
    for (int r = 0; r < rows_; ++r) {
        const size_t row_off = static_cast<size_t>(r) * cols_;
        float rmax = 0.0f;
        for (int c = 0; c < cols_; ++c) {
            rmax = std::max(rmax, mag_[row_off + c]);
        }
        if (rmax < 0.45f) {
            const size_t i0 = row_off;
            const size_t i1 = row_off + (cols_ - 1);
            renderer.draw_line(
                {rest_x_[i0] + dx_[i0] + sx, rest_y_[i0] + dy_[i0] + sy},
                {rest_x_[i1] + dx_[i1] + sx, rest_y_[i1] + dy_[i1] + sy},
                base_col, 1.0f, 255.0f, false, 1.0f, true);
            continue;
        }
        for (int c = 0; c < cols_ - 1; ++c) {
            const size_t i0 = row_off + c;
            const size_t i1 = i0 + 1;
            const float m = std::max(mag_[i0], mag_[i1]);
            const Color3 col = (m < 0.45f) ? base_col : seg_color(m, base_col, bright_col, peak_col);
            renderer.draw_line(
                {rest_x_[i0] + dx_[i0] + sx, rest_y_[i0] + dy_[i0] + sy},
                {rest_x_[i1] + dx_[i1] + sx, rest_y_[i1] + dy_[i1] + sy},
                col, 1.0f, 255.0f, false, 1.0f, true);
        }
    }

    // Vertical lines
    for (int c = 0; c < cols_; ++c) {
        float cmax = 0.0f;
        for (int r = 0; r < rows_; ++r) {
            cmax = std::max(cmax, mag_[static_cast<size_t>(r) * cols_ + c]);
        }
        if (cmax < 0.45f) {
            const size_t i0 = static_cast<size_t>(c);
            const size_t i1 = static_cast<size_t>(rows_ - 1) * cols_ + c;
            renderer.draw_line(
                {rest_x_[i0] + dx_[i0] + sx, rest_y_[i0] + dy_[i0] + sy},
                {rest_x_[i1] + dx_[i1] + sx, rest_y_[i1] + dy_[i1] + sy},
                base_col, 1.0f, 255.0f, false, 1.0f, true);
            continue;
        }
        for (int r = 0; r < rows_ - 1; ++r) {
            const size_t i0 = static_cast<size_t>(r) * cols_ + c;
            const size_t i1 = i0 + cols_;
            const float m = std::max(mag_[i0], mag_[i1]);
            const Color3 col = (m < 0.45f) ? base_col : seg_color(m, base_col, bright_col, peak_col);
            renderer.draw_line(
                {rest_x_[i0] + dx_[i0] + sx, rest_y_[i0] + dy_[i0] + sy},
                {rest_x_[i1] + dx_[i1] + sx, rest_y_[i1] + dy_[i1] + sy},
                col, 1.0f, 255.0f, false, 1.0f, true);
        }
    }
}

}  // namespace nd::gfx
