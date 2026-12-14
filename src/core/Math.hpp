#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace nd {

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kTwoPi = 6.28318530717958647692f;
inline constexpr float kHalfPi = 1.57079632679489661923f;

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2() = default;
    constexpr Vec2(float x_, float y_) : x(x_), y(y_) {}

    constexpr Vec2 operator+(const Vec2& o) const noexcept { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(const Vec2& o) const noexcept { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(float s) const noexcept { return {x * s, y * s}; }
    constexpr Vec2 operator/(float s) const noexcept { return {x / s, y / s}; }
    constexpr Vec2 operator-() const noexcept { return {-x, -y}; }

    constexpr Vec2& operator+=(const Vec2& o) noexcept { x += o.x; y += o.y; return *this; }
    constexpr Vec2& operator-=(const Vec2& o) noexcept { x -= o.x; y -= o.y; return *this; }
    constexpr Vec2& operator*=(float s) noexcept { x *= s; y *= s; return *this; }
    constexpr Vec2& operator/=(float s) noexcept { x /= s; y /= s; return *this; }

    constexpr bool operator==(const Vec2& o) const noexcept { return x == o.x && y == o.y; }
    constexpr bool operator!=(const Vec2& o) const noexcept { return !(*this == o); }

    constexpr float length_sq() const noexcept { return x * x + y * y; }
    float length() const noexcept { return std::sqrt(x * x + y * y); }

    Vec2 normalized() const noexcept {
        const float lsq = length_sq();
        if (lsq <= 1e-8f) {
            return {0.0f, 0.0f};
        }
        const float inv = 1.0f / std::sqrt(lsq);
        return {x * inv, y * inv};
    }

    constexpr float dot(const Vec2& o) const noexcept { return x * o.x + y * o.y; }
    constexpr float cross(const Vec2& o) const noexcept { return x * o.y - y * o.x; }
    constexpr Vec2 perp() const noexcept { return {-y, x}; }

    Vec2 rotated(float rad) const noexcept {
        const float c = std::cos(rad);
        const float s = std::sin(rad);
        return {x * c - y * s, x * s + y * c};
    }

    static Vec2 from_angle(float rad, float len = 1.0f) noexcept {
        return {std::cos(rad) * len, std::sin(rad) * len};
    }
};

constexpr Vec2 operator*(float s, const Vec2& v) noexcept { return {v.x * s, v.y * s}; }

struct Color3 {
    uint8_t r = 255;
    uint8_t g = 255;
    uint8_t b = 255;

    constexpr Color3() = default;
    constexpr Color3(uint8_t r_, uint8_t g_, uint8_t b_) : r(r_), g(g_), b(b_) {}

    constexpr float rf() const noexcept { return static_cast<float>(r) / 255.0f; }
    constexpr float gf() const noexcept { return static_cast<float>(g) / 255.0f; }
    constexpr float bf() const noexcept { return static_cast<float>(b) / 255.0f; }

    constexpr bool operator==(const Color3& o) const noexcept {
        return r == o.r && g == o.g && b == o.b;
    }
    constexpr bool operator!=(const Color3& o) const noexcept { return !(*this == o); }
};

struct Color4 {
    uint8_t r = 255;
    uint8_t g = 255;
    uint8_t b = 255;
    uint8_t a = 255;

    constexpr Color4() = default;
    constexpr Color4(uint8_t r_, uint8_t g_, uint8_t b_, uint8_t a_ = 255)
        : r(r_), g(g_), b(b_), a(a_) {}
    constexpr Color4(Color3 c, uint8_t a_ = 255) : r(c.r), g(c.g), b(c.b), a(a_) {}

    constexpr float rf() const noexcept { return static_cast<float>(r) / 255.0f; }
    constexpr float gf() const noexcept { return static_cast<float>(g) / 255.0f; }
    constexpr float bf() const noexcept { return static_cast<float>(b) / 255.0f; }
    constexpr float af() const noexcept { return static_cast<float>(a) / 255.0f; }
    constexpr Color3 rgb() const noexcept { return {r, g, b}; }

    constexpr bool operator==(const Color4& o) const noexcept {
        return r == o.r && g == o.g && b == o.b && a == o.a;
    }
    constexpr bool operator!=(const Color4& o) const noexcept { return !(*this == o); }
};

struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    constexpr Rect() = default;
    constexpr Rect(float x_, float y_, float w_, float h_) : x(x_), y(y_), w(w_), h(h_) {}

    constexpr float left() const noexcept { return x; }
    constexpr float right() const noexcept { return x + w; }
    constexpr float top() const noexcept { return y; }
    constexpr float bottom() const noexcept { return y + h; }
    constexpr Vec2 center() const noexcept { return {x + w * 0.5f, y + h * 0.5f}; }

    constexpr bool contains(Vec2 p) const noexcept {
        return p.x >= x && p.x <= x + w && p.y >= y && p.y <= y + h;
    }

    constexpr bool intersects(const Rect& o) const noexcept {
        return x < o.x + o.w && x + w > o.x && y < o.y + o.h && y + h > o.y;
    }
};

template <typename T>
constexpr T clamp(T v, T lo, T hi) noexcept {
    return v < lo ? lo : (v > hi ? hi : v);
}

constexpr float lerp(float a, float b, float t) noexcept {
    return a + (b - a) * t;
}

constexpr Vec2 lerp(Vec2 a, Vec2 b, float t) noexcept {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}

inline Color3 lerp(Color3 a, Color3 b, float t) noexcept {
    const float u = clamp(t, 0.0f, 1.0f);
    return {
        static_cast<uint8_t>(std::lround(lerp(static_cast<float>(a.r), static_cast<float>(b.r), u))),
        static_cast<uint8_t>(std::lround(lerp(static_cast<float>(a.g), static_cast<float>(b.g), u))),
        static_cast<uint8_t>(std::lround(lerp(static_cast<float>(a.b), static_cast<float>(b.b), u))),
    };
}

inline Color4 lerp(Color4 a, Color4 b, float t) noexcept {
    const float u = clamp(t, 0.0f, 1.0f);
    return {
        static_cast<uint8_t>(std::lround(lerp(static_cast<float>(a.r), static_cast<float>(b.r), u))),
        static_cast<uint8_t>(std::lround(lerp(static_cast<float>(a.g), static_cast<float>(b.g), u))),
        static_cast<uint8_t>(std::lround(lerp(static_cast<float>(a.b), static_cast<float>(b.b), u))),
        static_cast<uint8_t>(std::lround(lerp(static_cast<float>(a.a), static_cast<float>(b.a), u))),
    };
}

constexpr float dist_sq(Vec2 a, Vec2 b) noexcept {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    return dx * dx + dy * dy;
}

inline float dist(Vec2 a, Vec2 b) noexcept {
    return std::sqrt(dist_sq(a, b));
}

inline float angle_of(Vec2 v) noexcept {
    return std::atan2(v.y, v.x);
}

inline float wrap_angle(float rad) noexcept {
    float a = std::fmod(rad + kPi, kTwoPi);
    if (a < 0.0f) {
        a += kTwoPi;
    }
    return a - kPi;
}

inline float exp_smooth(float rate, float dt) noexcept {
    return 1.0f - std::exp(-rate * dt);
}

}  // namespace nd
