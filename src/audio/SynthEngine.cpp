#include "audio/SynthEngine.hpp"

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace nd {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

inline float clamp01(float v) noexcept {
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

struct SfxMeta {
    std::string_view name;
    float cooldown;
    float gain;
    bool jitter;
    std::uint8_t group; // 0 = normal, 1 = UI, 2 = priority
};

constexpr std::array<SfxMeta, static_cast<std::size_t>(SfxId::Count)> kSfxMeta = {{
    {"shoot",         0.035f, 0.48f, true,  0},
    {"shoot_heavy",   0.060f, 0.62f, true,  0},
    {"railgun",       0.080f, 0.72f, false, 0},
    {"missile",       0.060f, 0.56f, false, 0},
    {"ricochet",      0.045f, 0.50f, true,  0},
    {"hit",           0.040f, 0.46f, true,  0},
    {"explode_small", 0.045f, 0.58f, true,  0},
    {"explode_big",   0.090f, 0.78f, false, 0},
    {"shield_break",  0.120f, 0.72f, false, 0},
    {"graze",         0.055f, 0.42f, true,  0},
    {"lightning",     0.055f, 0.54f, true,  0},
    {"sniper_charge", 0.220f, 0.48f, false, 0},
    {"dash",          0.080f, 0.60f, false, 0},
    {"emp_bomb",      0.250f, 0.82f, false, 2},
    {"powerup",       0.060f, 0.64f, false, 0},
    {"xp",            0.035f, 0.40f, true,  0},
    {"shard",         0.045f, 0.46f, true,  0},
    {"levelup",       0.200f, 0.76f, false, 2},
    {"evolve",        0.250f, 0.78f, false, 2},
    {"player_death",  0.500f, 0.88f, false, 2},
    {"wave",          0.200f, 0.68f, false, 2},
    {"boss_warn",     0.400f, 0.80f, false, 2},
    {"boss_kill",     0.400f, 0.86f, false, 2},
    {"puzzle_solve",  0.150f, 0.72f, false, 2},
    {"gate_open",     0.180f, 0.74f, false, 2},
    {"pvp_ko",        0.250f, 0.82f, false, 2},
    {"ui_hover",      0.050f, 0.32f, true,  1},
    {"ui_click",      0.040f, 0.52f, false, 1},
    {"ui_upgrade",    0.120f, 0.68f, false, 1},
    {"armory_buy",    0.080f, 0.62f, false, 1},
}};

// DSP Helpers
std::vector<float> time_axis(float dur, int sr) {
    const int n = std::max(1, static_cast<int>(std::lround(dur * static_cast<float>(sr))));
    std::vector<float> t(static_cast<std::size_t>(n));
    const float dt = dur / static_cast<float>(n);
    for (int i = 0; i < n; ++i) {
        t[static_cast<std::size_t>(i)] = static_cast<float>(i) * dt;
    }
    return t;
}

std::vector<float> phase_sweep(const std::vector<float>& freq, int sr) {
    std::vector<float> ph(freq.size());
    const float k = kTwoPi / static_cast<float>(sr);
    float acc = 0.0f;
    for (std::size_t i = 0; i < freq.size(); ++i) {
        acc += freq[i] * k;
        ph[i] = acc;
    }
    return ph;
}

inline float soft_square(float ph, float drive = 3.0f) noexcept {
    return std::tanh(drive * std::sin(ph));
}

inline float warm_saw(float ph, int harmonics = 5) noexcept {
    float out = std::sin(ph);
    for (int k = 2; k <= harmonics; ++k) {
        out += (1.0f / static_cast<float>(k)) * std::sin(static_cast<float>(k) * ph);
    }
    return out * 0.62f;
}

inline float triangle_wave(float ph) noexcept {
    float norm = std::fmod(ph / kTwoPi, 1.0f);
    if (norm < 0.0f) norm += 1.0f;
    return 2.0f * std::abs(2.0f * norm - 1.0f) - 1.0f;
}

std::vector<float> uniform_noise(std::size_t n, std::mt19937& rng) {
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    std::vector<float> out(n);
    for (std::size_t i = 0; i < n; ++i) {
        out[i] = dist(rng);
    }
    return out;
}

std::vector<float> lowpass_hann(const std::vector<float>& sig, int taps) {
    if (taps <= 1 || static_cast<int>(sig.size()) < taps) {
        return sig;
    }
    std::vector<float> kernel(static_cast<std::size_t>(taps));
    float sum = 0.0f;
    const int m = taps + 1;
    for (int i = 0; i < taps; ++i) {
        const float w = 0.5f * (1.0f - std::cos(kTwoPi * static_cast<float>(i + 1) / static_cast<float>(m)));
        kernel[static_cast<std::size_t>(i)] = w;
        sum += w;
    }
    for (float& k : kernel) {
        k /= sum;
    }
    const int n = static_cast<int>(sig.size());
    const int half = taps / 2;
    std::vector<float> out(sig.size(), 0.0f);
    for (int i = 0; i < n; ++i) {
        float acc = 0.0f;
        for (int j = 0; j < taps; ++j) {
            const int idx = i + j - half;
            if (idx >= 0 && idx < n) {
                acc += sig[static_cast<std::size_t>(idx)] * kernel[static_cast<std::size_t>(j)];
            }
        }
        out[static_cast<std::size_t>(i)] = acc;
    }
    return out;
}

void fade_edges(std::vector<float>& buf, int sr, float fade_in_ms = 2.0f, float fade_out_ms = 5.0f) {
    const std::size_t n = buf.size();
    if (n < 4) return;
    const std::size_t fi = std::min(n / 4, std::max<std::size_t>(1, static_cast<std::size_t>(sr * fade_in_ms * 0.001f)));
    const std::size_t fo = std::min(n / 2, std::max<std::size_t>(1, static_cast<std::size_t>(sr * fade_out_ms * 0.001f)));
    for (std::size_t i = 0; i < fi; ++i) {
        buf[i] *= static_cast<float>(i) / static_cast<float>(fi);
    }
    for (std::size_t i = 0; i < fo; ++i) {
        buf[n - fo + i] *= 1.0f - (static_cast<float>(i) / static_cast<float>(fo));
    }
}

std::vector<float> make_stereo_buffer(
    std::vector<float> left,
    std::vector<float> right,
    float gain,
    bool edge_fade,
    int sr
) {
    if (edge_fade) {
        fade_edges(left, sr);
        fade_edges(right, sr);
    }
    float peak = 1e-6f;
    for (std::size_t i = 0; i < left.size(); ++i) {
        peak = std::max(peak, std::abs(left[i]));
        peak = std::max(peak, std::abs(right[i]));
    }
    if (peak > 1.0f) {
        const float inv = 1.0f / peak;
        for (std::size_t i = 0; i < left.size(); ++i) {
            left[i] *= inv;
            right[i] *= inv;
        }
    }
    std::vector<float> stereo(left.size() * 2);
    for (std::size_t i = 0; i < left.size(); ++i) {
        const float l = (left[i] / (0.86f + 0.24f * std::abs(left[i]))) * gain;
        const float r = (right[i] / (0.86f + 0.24f * std::abs(right[i]))) * gain;
        stereo[i * 2] = std::clamp(l, -1.0f, 1.0f);
        stereo[i * 2 + 1] = std::clamp(r, -1.0f, 1.0f);
    }
    return stereo;
}

using StereoPair = std::pair<std::vector<float>, std::vector<float>>;

// ---------------- Weapon SFX ----------------
StereoPair build_shoot(int sr, float pitch, std::mt19937& rng) {
    auto t = time_axis(0.085f, sr);
    std::vector<float> freq(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        freq[i] = (940.0f * pitch) * std::exp(-t[i] * 24.0f) + 175.0f * pitch;
    }
    auto ph = phase_sweep(freq, sr);
    auto noise = uniform_noise(t.size(), rng);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float tone = 0.65f * std::sin(ph[i]) + 0.35f * triangle_wave(ph[i] * 1.5f);
        const float snap = noise[i] * std::exp(-t[i] * 140.0f) * 0.35f;
        const float env = std::exp(-t[i] * 34.0f);
        const float sig = (tone + snap) * env;
        left[i] = sig;
        right[i] = sig * 0.96f;
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_shoot_heavy(int sr, float pitch, std::mt19937& rng) {
    auto t = time_axis(0.15f, sr);
    std::vector<float> freq(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        freq[i] = (420.0f * pitch) * std::exp(-t[i] * 18.0f) + 68.0f * pitch;
    }
    auto ph = phase_sweep(freq, sr);
    auto punch = lowpass_hann(uniform_noise(t.size(), rng), 9);
    std::vector<float> left(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float body = 0.6f * soft_square(ph[i], 2.4f) + 0.5f * std::sin(ph[i] * 0.5f);
        const float p = punch[i] * std::exp(-t[i] * 55.0f) * 0.55f;
        left[i] = (body + p) * std::exp(-t[i] * 19.0f);
    }
    auto right = left;
    return {std::move(left), std::move(right)};
}

StereoPair build_railgun(int sr, float pitch, std::mt19937& rng) {
    auto t = time_axis(0.32f, sr);
    std::vector<float> freq(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        freq[i] = (1950.0f * pitch) * std::exp(-t[i] * 11.5f) + 140.0f * pitch;
    }
    auto ph = phase_sweep(freq, sr);
    auto noise = uniform_noise(t.size(), rng);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float mod = std::sin(kTwoPi * 240.0f * t[i]) * std::exp(-t[i] * 9.0f) * 2.4f;
        const float beam = 0.7f * std::sin(ph[i] + mod) + 0.35f * warm_saw(ph[i] * 0.5f, 4);
        const float crack = noise[i] * std::exp(-t[i] * 48.0f) * 0.7f;
        const float env = std::exp(-t[i] * 8.5f);
        left[i] = (beam + crack) * env;
        right[i] = (beam * 0.96f - crack * 0.85f) * env;
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_missile(int sr, float pitch, std::mt19937& rng) {
    auto t = time_axis(0.24f, sr);
    std::vector<float> freq(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        freq[i] = (120.0f + 180.0f * (1.0f - std::exp(-t[i] * 14.0f))) * pitch;
    }
    auto ph = phase_sweep(freq, sr);
    auto noise = uniform_noise(t.size(), rng);
    auto wl = lowpass_hann(noise, 13);
    auto wr = lowpass_hann(noise, 17);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float thruster = warm_saw(ph[i], 4) * 0.45f;
        const float env = std::min(1.0f, t[i] / 0.02f) * std::exp(-t[i] * 9.0f);
        left[i] = (thruster + wl[i] * 0.75f) * env;
        right[i] = (thruster + wr[i] * 0.75f) * env;
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_ricochet(int sr, float pitch, std::mt19937&) {
    auto t = time_axis(0.12f, sr);
    std::vector<float> freq(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        freq[i] = (1050.0f + 1250.0f * std::sin(kPi * std::min(1.0f, t[i] / 0.07f))) * pitch;
    }
    auto ph = phase_sweep(freq, sr);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float ping = 0.7f * std::sin(ph[i]) + 0.3f * std::sin(ph[i] * 2.02f);
        const float env = std::exp(-t[i] * 25.0f);
        left[i] = ping * env;
        right[i] = ping * env * 0.92f;
    }
    return {std::move(left), std::move(right)};
}

// ---------------- Combat SFX ----------------
StereoPair build_hit(int sr, float pitch, std::mt19937& rng) {
    auto t = time_axis(0.065f, sr);
    std::vector<float> freq(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        freq[i] = (320.0f * pitch) * std::exp(-t[i] * 42.0f) + 85.0f * pitch;
    }
    auto ph = phase_sweep(freq, sr);
    auto noise = uniform_noise(t.size(), rng);
    std::vector<float> left(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float thud = std::sin(ph[i]) * 0.75f + soft_square(ph[i] * 1.5f, 2.0f) * 0.25f;
        const float click = noise[i] * std::exp(-t[i] * 130.0f) * 0.45f;
        left[i] = (thud + click) * std::exp(-t[i] * 44.0f);
    }
    auto right = left;
    return {std::move(left), std::move(right)};
}

StereoPair build_explode_small(int sr, float pitch, std::mt19937& rng) {
    auto t = time_axis(0.26f, sr);
    std::vector<float> freq(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        freq[i] = (190.0f * pitch) * std::exp(-t[i] * 16.0f) + 42.0f;
    }
    auto ph = phase_sweep(freq, sr);
    auto nl = lowpass_hann(uniform_noise(t.size(), rng), 15);
    auto nr = lowpass_hann(uniform_noise(t.size(), rng), 15);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float sub = std::sin(ph[i]) * std::exp(-t[i] * 14.0f) * 0.75f;
        const float nenv = std::exp(-t[i] * 12.0f) * 0.85f;
        left[i] = sub + nl[i] * nenv;
        right[i] = sub + nr[i] * nenv;
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_explode_big(int sr, float pitch, std::mt19937& rng) {
    auto t = time_axis(0.58f, sr);
    std::vector<float> freq(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        freq[i] = (135.0f * pitch) * std::exp(-t[i] * 8.0f) + 28.0f;
    }
    auto ph = phase_sweep(freq, sr);
    auto nl = lowpass_hann(uniform_noise(t.size(), rng), 23);
    auto nr = lowpass_hann(uniform_noise(t.size(), rng), 23);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float sub = (std::sin(ph[i]) * 0.85f + soft_square(ph[i] * 0.5f, 1.8f) * 0.25f) * std::exp(-t[i] * 5.2f);
        const float blast_env = std::exp(-t[i] * 6.5f) + 0.35f * std::exp(-t[i] * 22.0f);
        left[i] = sub + nl[i] * blast_env * 0.85f;
        right[i] = sub + nr[i] * blast_env * 0.85f;
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_shield_break(int sr, float pitch, std::mt19937& rng) {
    auto t = time_axis(0.38f, sr);
    std::vector<float> f1(t.size()), f2(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        f1[i] = (1550.0f * pitch) * std::exp(-t[i] * 6.5f) + 220.0f;
        f2[i] = (2120.0f * pitch) * std::exp(-t[i] * 7.5f) + 310.0f;
    }
    auto ph1 = phase_sweep(f1, sr);
    auto ph2 = phase_sweep(f2, sr);
    auto noise = uniform_noise(t.size(), rng);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float shimmer = (std::sin(ph1[i]) + 0.7f * std::sin(ph2[i])) * std::exp(-t[i] * 8.5f) * 0.55f;
        const float shatter = noise[i] * std::exp(-t[i] * 14.0f) * 0.65f * (0.6f + 0.4f * std::sin(kTwoPi * 68.0f * t[i]));
        left[i] = shimmer + shatter;
        right[i] = shimmer * 0.9f - shatter * 0.85f;
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_graze(int sr, float pitch, std::mt19937&) {
    auto t = time_axis(0.06f, sr);
    std::vector<float> freq(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        freq[i] = (1450.0f + 1300.0f * (t[i] / 0.06f)) * pitch;
    }
    auto ph = phase_sweep(freq, sr);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float sig = (std::sin(ph[i]) * 0.7f + std::sin(ph[i] * 1.498f) * 0.3f) * std::exp(-t[i] * 46.0f);
        left[i] = sig * 0.9f;
        right[i] = sig;
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_lightning(int sr, float pitch, std::mt19937& rng) {
    auto t = time_axis(0.19f, sr);
    std::vector<float> freq(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float wobble = std::sin(kTwoPi * 95.0f * t[i]) * 420.0f;
        freq[i] = std::max(120.0f, (1150.0f * pitch + wobble) * std::exp(-t[i] * 3.5f));
    }
    auto ph = phase_sweep(freq, sr);
    auto noise = uniform_noise(t.size(), rng);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float arc = soft_square(ph[i], 2.8f) * 0.55f;
        const float crackle = (std::abs(std::sin(kTwoPi * 42.0f * t[i])) > 0.35f) ? noise[i] * 0.65f : 0.0f;
        const float env = std::exp(-t[i] * 12.0f);
        left[i] = (arc + crackle) * env;
        right[i] = (arc - crackle * 0.8f) * env;
    }
    return {std::move(left), std::move(right)};
}

// ---------------- Player / Ability SFX ----------------
StereoPair build_dash(int sr, float pitch, std::mt19937& rng) {
    auto t = time_axis(0.19f, sr);
    std::vector<float> freq(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        freq[i] = (300.0f + 680.0f * std::sin(kPi * t[i] / 0.19f)) * pitch;
    }
    auto ph = phase_sweep(freq, sr);
    auto air = lowpass_hann(uniform_noise(t.size(), rng), 11);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float tone = triangle_wave(ph[i]) * 0.55f;
        const float env = std::pow(std::max(0.0f, std::sin(kPi * t[i] / 0.19f)), 0.7f) * std::exp(-t[i] * 4.5f);
        left[i] = (tone + air[i] * 0.65f) * env;
        right[i] = (triangle_wave(ph[i] * 1.01f) * 0.55f + air[i] * 0.65f * 0.9f) * env;
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_emp_bomb(int sr, float pitch, std::mt19937&) {
    auto t = time_axis(0.68f, sr);
    std::vector<float> sub_f(t.size()), sweep_f(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        sub_f[i] = (165.0f * pitch) * std::exp(-t[i] * 5.5f) + 28.0f;
        sweep_f[i] = (920.0f * pitch) * std::exp(-t[i] * 4.2f) + 110.0f;
    }
    auto sub_ph = phase_sweep(sub_f, sr);
    auto sweep_ph = phase_sweep(sweep_f, sr);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float sub = std::sin(sub_ph[i]) * std::exp(-t[i] * 4.0f) * 0.85f;
        const float wobble = 0.65f + 0.35f * std::sin(kTwoPi * 16.0f * t[i]);
        const float synth = warm_saw(sweep_ph[i], 4) * wobble * std::exp(-t[i] * 4.8f) * 0.55f;
        const float ring = std::sin(kTwoPi * 1320.0f * t[i]) * std::exp(-t[i] * 6.5f) * 0.25f;
        left[i] = sub + synth + ring;
        right[i] = sub + synth * 0.95f - ring * 0.85f;
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_powerup(int sr, float pitch, std::mt19937&) {
    constexpr std::array<float, 4> notes = {523.25f, 659.25f, 783.99f, 1046.50f};
    auto t = time_axis(0.34f, sr);
    std::vector<float> left(t.size(), 0.0f), right(t.size(), 0.0f);
    for (std::size_t idx = 0; idx < notes.size(); ++idx) {
        const float start = static_cast<float>(idx) * 0.068f;
        const float f = notes[idx];
        for (std::size_t i = 0; i < t.size(); ++i) {
            if (t[i] < start) continue;
            const float dt_n = t[i] - start;
            const float env = std::exp(-dt_n * 14.0f) * 0.45f;
            left[i] += (std::sin(kTwoPi * (f * pitch) * dt_n) + 0.4f * triangle_wave(kTwoPi * (f * 2.0f) * dt_n)) * env;
            right[i] += (std::sin(kTwoPi * (f * pitch * 1.006f) * dt_n) + 0.4f * triangle_wave(kTwoPi * (f * 2.006f) * dt_n)) * env;
        }
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_xp(int sr, float pitch, std::mt19937&) {
    auto t = time_axis(0.075f, sr);
    std::vector<float> freq(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        freq[i] = (t[i] < 0.028f ? 1046.5f : 1318.5f) * pitch;
    }
    auto ph = phase_sweep(freq, sr);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float sig = (std::sin(ph[i]) * 0.8f + std::sin(ph[i] * 2.0f) * 0.2f) * std::exp(-t[i] * 36.0f);
        left[i] = sig;
        right[i] = sig * 0.95f;
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_levelup(int sr, float pitch, std::mt19937&) {
    constexpr std::array<float, 5> notes = {523.25f, 783.99f, 1046.50f, 1318.51f, 1567.98f};
    auto t = time_axis(0.62f, sr);
    std::vector<float> left(t.size(), 0.0f), right(t.size(), 0.0f);
    for (std::size_t idx = 0; idx < notes.size(); ++idx) {
        const float start = static_cast<float>(idx) * 0.075f;
        const float f = notes[idx];
        for (std::size_t i = 0; i < t.size(); ++i) {
            if (t[i] < start) continue;
            const float dt_n = t[i] - start;
            const float env = std::min(1.0f, dt_n / 0.008f) * std::exp(-dt_n * 7.5f);
            left[i] += (warm_saw(kTwoPi * (f * 0.997f * pitch) * dt_n, 4) * 0.35f + std::sin(kTwoPi * (f * pitch) * dt_n) * 0.45f) * env;
            right[i] += (warm_saw(kTwoPi * (f * 1.003f * pitch) * dt_n, 4) * 0.35f + std::sin(kTwoPi * (f * pitch) * dt_n) * 0.45f) * env;
        }
    }
    return {std::move(left), std::move(right)};
}

// ---------------- Boss / Wave SFX ----------------
StereoPair build_wave(int sr, float, std::mt19937&) {
    constexpr std::array<std::pair<float, float>, 3> notes = {{{261.63f, 0.0f}, {392.00f, 0.11f}, {523.25f, 0.22f}}};
    auto t = time_axis(0.45f, sr);
    std::vector<float> left(t.size(), 0.0f), right(t.size(), 0.0f);
    for (const auto& [f, start] : notes) {
        for (std::size_t i = 0; i < t.size(); ++i) {
            if (t[i] < start) continue;
            const float dt_n = t[i] - start;
            const float env = std::min(1.0f, dt_n / 0.01f) * std::exp(-dt_n * 9.0f);
            left[i] += (warm_saw(kTwoPi * f * 0.996f * dt_n, 4) * 0.4f + std::sin(kTwoPi * f * dt_n) * 0.5f) * env;
            right[i] += (warm_saw(kTwoPi * f * 1.004f * dt_n, 4) * 0.4f + std::sin(kTwoPi * f * dt_n) * 0.5f) * env;
        }
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_boss_warn(int sr, float, std::mt19937&) {
    auto t = time_axis(0.88f, sr);
    std::vector<float> siren_f(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float pulse_t = std::fmod(t[i], 0.29f);
        const float clamped_pt = std::min(pulse_t, 0.24f);
        siren_f[i] = 220.0f + 210.0f * std::sin((kPi / 0.24f) * clamped_pt);
    }
    auto ph = phase_sweep(siren_f, sr);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float pulse_t = std::fmod(t[i], 0.29f);
        const float clamped_pt = std::min(pulse_t, 0.24f);
        const float siren = warm_saw(ph[i], 5) * 0.55f + soft_square(ph[i] * 0.5f, 2.2f) * 0.45f;
        const float gate = (pulse_t < 0.24f) ? std::sqrt(std::max(0.0f, std::sin((kPi / 0.24f) * clamped_pt))) : 0.0f;
        const float sub = std::sin(kTwoPi * 55.0f * t[i]) * 0.45f;
        const float env = std::min(1.0f, t[i] / 0.03f) * std::exp(-t[i] * 0.9f);
        left[i] = (siren * gate + sub) * env;
        right[i] = (siren * gate * 0.95f - sub * 0.9f) * env;
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_boss_kill(int sr, float, std::mt19937& rng) {
    auto t = time_axis(0.95f, sr);
    std::vector<float> sub_f(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        sub_f[i] = 150.0f * std::exp(-t[i] * 4.2f) + 30.0f;
    }
    auto sub_ph = phase_sweep(sub_f, sr);
    auto nl = lowpass_hann(uniform_noise(t.size(), rng), 25);
    auto nr = lowpass_hann(uniform_noise(t.size(), rng), 25);
    constexpr std::array<float, 4> chord = {261.63f, 392.00f, 523.25f, 659.25f};
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float sub = std::sin(sub_ph[i]) * std::exp(-t[i] * 2.6f) * 0.8f;
        const float nenv = std::exp(-t[i] * 3.8f) * 0.75f;
        float cl = 0.0f, cr = 0.0f, c_env = 0.0f;
        if (t[i] >= 0.18f) {
            const float dt_c = t[i] - 0.18f;
            c_env = std::min(1.0f, dt_c / 0.04f) * std::exp(-dt_c * 2.8f);
            for (float f : chord) {
                cl += warm_saw(kTwoPi * (f * 0.996f) * dt_c, 4) * 0.22f;
                cr += warm_saw(kTwoPi * (f * 1.004f) * dt_c, 4) * 0.22f;
            }
        }
        left[i] = sub + nl[i] * nenv + cl * c_env;
        right[i] = sub + nr[i] * nenv + cr * c_env;
    }
    return {std::move(left), std::move(right)};
}

// ---------------- UI SFX ----------------
StereoPair build_ui_hover(int sr, float pitch, std::mt19937&) {
    auto t = time_axis(0.032f, sr);
    std::vector<float> freq(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        freq[i] = (740.0f + 180.0f * (t[i] / 0.032f)) * pitch;
    }
    auto ph = phase_sweep(freq, sr);
    std::vector<float> left(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        left[i] = std::sin(ph[i]) * std::exp(-t[i] * 75.0f);
    }
    auto right = left;
    return {std::move(left), std::move(right)};
}

StereoPair build_ui_click(int sr, float pitch, std::mt19937&) {
    auto t = time_axis(0.052f, sr);
    std::vector<float> freq(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        freq[i] = (1180.0f * pitch) * std::exp(-t[i] * 35.0f) + 340.0f;
    }
    auto ph = phase_sweep(freq, sr);
    std::vector<float> left(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        left[i] = (std::sin(ph[i]) * 0.75f + triangle_wave(ph[i] * 2.0f) * 0.25f) * std::exp(-t[i] * 50.0f);
    }
    auto right = left;
    return {std::move(left), std::move(right)};
}

StereoPair build_ui_upgrade(int sr, float, std::mt19937&) {
    constexpr std::array<float, 4> chord = {392.00f, 587.33f, 783.99f, 987.77f};
    auto t = time_axis(0.34f, sr);
    std::vector<float> left(t.size(), 0.0f), right(t.size(), 0.0f);
    for (std::size_t idx = 0; idx < chord.size(); ++idx) {
        const float start = static_cast<float>(idx) * 0.035f;
        const float f = chord[idx];
        for (std::size_t i = 0; i < t.size(); ++i) {
            if (t[i] < start) continue;
            const float dt_n = t[i] - start;
            const float env = std::exp(-dt_n * 10.5f) * 0.36f;
            left[i] += std::sin(kTwoPi * f * 0.997f * dt_n) * env;
            right[i] += std::sin(kTwoPi * f * 1.003f * dt_n) * env;
        }
    }
    return {std::move(left), std::move(right)};
}

// ---------------- Phase 2 & Phase 5 SFX ----------------
StereoPair build_sniper_charge(int sr, float pitch, std::mt19937&) {
    constexpr float dur = 0.68f;
    auto t = time_axis(dur, sr);
    std::vector<float> freq(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float norm = t[i] / dur;
        const float base_f = (260.0f * std::exp(norm * 1.96f)) * pitch;
        const float vib = std::sin(kTwoPi * (14.0f + 22.0f * norm) * t[i]) * (18.0f + 42.0f * norm);
        freq[i] = base_f + vib;
    }
    auto ph = phase_sweep(freq, sr);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float norm = t[i] / dur;
        const float whine = std::sin(ph[i]) * 0.65f + warm_saw(ph[i], 3) * 0.35f;
        const float env = std::pow(norm, 1.25f) * (1.0f - std::exp(-t[i] * 22.0f));
        const float sig = whine * env;
        left[i] = sig;
        right[i] = sig * 0.95f;
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_evolve(int sr, float pitch, std::mt19937&) {
    auto t = time_axis(0.72f, sr);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float sub_env = std::min(1.0f, t[i] / 0.05f) * std::exp(-t[i] * 4.2f);
        const float sub = std::sin(kTwoPi * 130.81f * t[i]) * sub_env * 0.45f;
        left[i] = sub;
        right[i] = sub;
    }
    constexpr std::array<float, 5> notes = {261.63f, 392.00f, 523.25f, 587.33f, 783.99f};
    for (std::size_t idx = 0; idx < notes.size(); ++idx) {
        const float start = static_cast<float>(idx) * 0.055f;
        const float f = notes[idx];
        for (std::size_t i = 0; i < t.size(); ++i) {
            if (t[i] < start) continue;
            const float dt_n = t[i] - start;
            const float env = std::min(1.0f, dt_n / 0.02f) * std::exp(-dt_n * 3.8f) * 0.32f;
            const float ph_l = kTwoPi * f * 0.996f * pitch * dt_n;
            const float ph_r = kTwoPi * f * 1.004f * pitch * dt_n;
            left[i] += (warm_saw(ph_l, 4) * 0.35f + std::sin(ph_l * 2.0f) * 0.25f) * env;
            right[i] += (warm_saw(ph_r, 4) * 0.35f + std::sin(ph_r * 2.0f) * 0.25f) * env;
        }
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_armory_buy(int sr, float, std::mt19937&) {
    auto t = time_axis(0.28f, sr);
    std::vector<float> click_f(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        click_f[i] = 1400.0f * std::exp(-t[i] * 55.0f) + 220.0f;
    }
    auto click_ph = phase_sweep(click_f, sr);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float click = triangle_wave(click_ph[i]) * std::exp(-t[i] * 48.0f) * 0.45f;
        left[i] = click;
        right[i] = click;
    }
    constexpr std::array<float, 3> notes = {659.25f, 987.77f, 1479.98f};
    for (std::size_t idx = 0; idx < notes.size(); ++idx) {
        const float start = 0.02f + static_cast<float>(idx) * 0.045f;
        const float f = notes[idx];
        for (std::size_t i = 0; i < t.size(); ++i) {
            if (t[i] < start) continue;
            const float dt_n = t[i] - start;
            const float env = std::exp(-dt_n * 14.0f) * 0.36f;
            const float mod = std::sin(kTwoPi * f * 2.0f * dt_n) * std::exp(-dt_n * 22.0f) * 0.6f;
            left[i] += std::sin(kTwoPi * f * 0.997f * dt_n + mod) * env;
            right[i] += std::sin(kTwoPi * f * 1.003f * dt_n + mod) * env;
        }
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_shard(int sr, float pitch, std::mt19937&) {
    auto t = time_axis(0.11f, sr);
    std::vector<float> freq(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        freq[i] = (t[i] < 0.04f ? 1318.5f : 1975.5f) * pitch;
    }
    auto ph = phase_sweep(freq, sr);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float env = std::exp(-t[i] * 28.0f);
        left[i] = (std::sin(ph[i]) * 0.75f + std::sin(ph[i] * 2.5f) * 0.25f) * env;
        right[i] = (std::sin(ph[i] * 1.005f) * 0.75f + std::sin(ph[i] * 2.51f) * 0.25f) * env;
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_player_death(int sr, float, std::mt19937& rng) {
    auto t = time_axis(1.05f, sr);
    std::vector<float> sub_f(t.size()), down_f_l(t.size()), down_f_r(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        sub_f[i] = 145.0f * std::exp(-t[i] * 5.2f) + 24.0f;
        const float df = 580.0f * std::exp(-t[i] * 2.85f) + 42.0f;
        down_f_l[i] = df * 0.996f;
        down_f_r[i] = df * 1.004f;
    }
    auto sub_ph = phase_sweep(sub_f, sr);
    auto ph_l = phase_sweep(down_f_l, sr);
    auto ph_r = phase_sweep(down_f_r, sr);
    auto bl = lowpass_hann(uniform_noise(t.size(), rng), 27);
    auto br = lowpass_hann(uniform_noise(t.size(), rng), 27);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float sub = std::sin(sub_ph[i]) * std::exp(-t[i] * 2.4f) * 0.85f;
        const float benv = std::exp(-t[i] * 4.2f) * 0.72f;
        const float flutter = 0.78f + 0.22f * std::sin(kTwoPi * 19.0f * t[i]);
        const float denv = std::min(1.0f, t[i] / 0.03f) * std::exp(-t[i] * 2.1f) * flutter * 0.46f;
        left[i] = sub + bl[i] * benv + warm_saw(ph_l[i], 4) * denv;
        right[i] = sub + br[i] * benv + warm_saw(ph_r[i], 4) * denv;
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_puzzle_solve(int sr, float, std::mt19937&) {
    constexpr std::array<float, 5> notes = {523.25f, 659.25f, 783.99f, 987.77f, 1174.66f};
    auto t = time_axis(0.48f, sr);
    std::vector<float> left(t.size(), 0.0f), right(t.size(), 0.0f);
    for (std::size_t idx = 0; idx < notes.size(); ++idx) {
        const float start = static_cast<float>(idx) * 0.048f;
        const float f = notes[idx];
        for (std::size_t i = 0; i < t.size(); ++i) {
            if (t[i] < start) continue;
            const float dt_n = t[i] - start;
            const float env = std::min(1.0f, dt_n / 0.008f) * std::exp(-dt_n * 7.5f) * 0.34f;
            const float ph_l = kTwoPi * f * 0.997f * dt_n;
            const float ph_r = kTwoPi * f * 1.003f * dt_n;
            left[i] += (std::sin(ph_l) * 0.65f + triangle_wave(ph_l * 2.0f) * 0.35f) * env;
            right[i] += (std::sin(ph_r) * 0.65f + triangle_wave(ph_r * 2.0f) * 0.35f) * env;
        }
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_gate_open(int sr, float, std::mt19937& rng) {
    auto t = time_axis(0.52f, sr);
    std::vector<float> thud_f(t.size()), hum_f(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        thud_f[i] = 175.0f * std::exp(-t[i] * 16.0f) + 48.0f;
        hum_f[i] = 430.0f * std::exp(-t[i] * 4.4f) + 68.0f;
    }
    auto thud_ph = phase_sweep(thud_f, sr);
    auto hum_ph = phase_sweep(hum_f, sr);
    auto air = lowpass_hann(uniform_noise(t.size(), rng), 15);
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float thud = std::sin(thud_ph[i]) * std::exp(-t[i] * 9.5f) * 0.75f;
        const float hum = soft_square(hum_ph[i], 2.3f) * std::min(1.0f, t[i] / 0.015f) * std::exp(-t[i] * 4.8f) * 0.45f;
        const float a = air[i] * std::exp(-t[i] * 7.5f) * 0.48f;
        left[i] = thud + hum + a;
        right[i] = thud + hum * 0.95f - a * 0.85f;
    }
    return {std::move(left), std::move(right)};
}

StereoPair build_pvp_ko(int sr, float, std::mt19937&) {
    auto t = time_axis(0.58f, sr);
    std::vector<float> punch_f(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        punch_f[i] = 260.0f * std::exp(-t[i] * 24.0f) + 55.0f;
    }
    auto punch_ph = phase_sweep(punch_f, sr);
    constexpr std::array<float, 4> chord = {261.63f, 392.00f, 523.25f, 659.25f};
    std::vector<float> left(t.size()), right(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        const float punch = std::sin(punch_ph[i]) * std::exp(-t[i] * 12.0f) * 0.8f;
        const float c_env = std::min(1.0f, t[i] / 0.012f) * std::exp(-t[i] * 4.6f) * 0.24f;
        float cl = 0.0f, cr = 0.0f;
        for (float f : chord) {
            cl += warm_saw(kTwoPi * f * 0.996f * t[i], 4) * c_env;
            cr += warm_saw(kTwoPi * f * 1.004f * t[i], 4) * c_env;
        }
        left[i] = punch + cl;
        right[i] = punch + cr;
    }
    return {std::move(left), std::move(right)};
}

StereoPair synthesize_sfx_by_id(SfxId id, int sr, float pitch, std::mt19937& rng) {
    switch (id) {
    case SfxId::Shoot:        return build_shoot(sr, pitch, rng);
    case SfxId::ShootHeavy:   return build_shoot_heavy(sr, pitch, rng);
    case SfxId::Railgun:      return build_railgun(sr, pitch, rng);
    case SfxId::Missile:      return build_missile(sr, pitch, rng);
    case SfxId::Ricochet:     return build_ricochet(sr, pitch, rng);
    case SfxId::Hit:          return build_hit(sr, pitch, rng);
    case SfxId::ExplodeSmall: return build_explode_small(sr, pitch, rng);
    case SfxId::ExplodeBig:   return build_explode_big(sr, pitch, rng);
    case SfxId::ShieldBreak:  return build_shield_break(sr, pitch, rng);
    case SfxId::Graze:        return build_graze(sr, pitch, rng);
    case SfxId::Lightning:    return build_lightning(sr, pitch, rng);
    case SfxId::SniperCharge: return build_sniper_charge(sr, pitch, rng);
    case SfxId::Dash:         return build_dash(sr, pitch, rng);
    case SfxId::EmpBomb:      return build_emp_bomb(sr, pitch, rng);
    case SfxId::Powerup:      return build_powerup(sr, pitch, rng);
    case SfxId::Xp:           return build_xp(sr, pitch, rng);
    case SfxId::Shard:        return build_shard(sr, pitch, rng);
    case SfxId::LevelUp:      return build_levelup(sr, pitch, rng);
    case SfxId::Evolve:       return build_evolve(sr, pitch, rng);
    case SfxId::PlayerDeath:  return build_player_death(sr, pitch, rng);
    case SfxId::Wave:         return build_wave(sr, pitch, rng);
    case SfxId::BossWarn:     return build_boss_warn(sr, pitch, rng);
    case SfxId::BossKill:     return build_boss_kill(sr, pitch, rng);
    case SfxId::PuzzleSolve:  return build_puzzle_solve(sr, pitch, rng);
    case SfxId::GateOpen:     return build_gate_open(sr, pitch, rng);
    case SfxId::PvpKo:        return build_pvp_ko(sr, pitch, rng);
    case SfxId::UiHover:      return build_ui_hover(sr, pitch, rng);
    case SfxId::UiClick:      return build_ui_click(sr, pitch, rng);
    case SfxId::UiUpgrade:    return build_ui_upgrade(sr, pitch, rng);
    case SfxId::ArmoryBuy:    return build_armory_buy(sr, pitch, rng);
    default:                  return {{0.0f}, {0.0f}};
    }
}

} // namespace

SynthEngine::SynthEngine(float sfx_vol, float music_vol, bool muted)
    : muted_(muted), sfx_vol_(clamp01(sfx_vol)), music_vol_(clamp01(music_vol)) {
    for (std::size_t i = 0; i < kSfxCount; ++i) {
        name_map_[kSfxMeta[i].name] = static_cast<SfxId>(i);
    }
    init_audio_and_assets();
}

SynthEngine::~SynthEngine() {
    shutdown();
}

void SynthEngine::shutdown() {
    if (device_id_ != 0) {
        SDL_PauseAudioDevice(device_id_, 1);
        SDL_CloseAudioDevice(device_id_);
        device_id_ = 0;
    }
    enabled_ = false;
    music_started_ = false;
}

std::size_t SynthEngine::sfx_count() const noexcept {
    if (!enabled_) return 0;
    std::size_t count = 0;
    for (const auto& v : sfx_variants_) {
        if (!v.empty()) ++count;
    }
    return count;
}

SfxId SynthEngine::sfx_id_from_name(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kSfxCount; ++i) {
        if (kSfxMeta[i].name == name) {
            return static_cast<SfxId>(i);
        }
    }
    return SfxId::Count;
}

std::string_view SynthEngine::sfx_name(SfxId id) noexcept {
    const auto idx = static_cast<std::size_t>(id);
    if (idx < kSfxCount) return kSfxMeta[idx].name;
    return "";
}

MusicState SynthEngine::music_state_from_name(std::string_view name) noexcept {
    if (name == "menu") return MusicState::Menu;
    if (name == "play") return MusicState::Play;
    if (name == "boss") return MusicState::Boss;
    if (name == "gameover") return MusicState::GameOver;
    return MusicState::None;
}

void SynthEngine::init_audio_and_assets() {
    if ((SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) == 0) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
            enabled_ = false;
            return;
        }
    }

    SDL_AudioSpec want{};
    SDL_AudioSpec have{};
    want.freq = 44100;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 512;
    want.callback = &SynthEngine::audio_callback;
    want.userdata = this;

    device_id_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    if (device_id_ == 0) {
        enabled_ = false;
        return;
    }

    sample_rate_ = (have.freq > 0) ? have.freq : 44100;
    channels_ = (have.channels == 1) ? 1 : 2;
    audio_float_ = (have.format == AUDIO_F32SYS);

    synthesize_all_sfx();
    synthesize_music_loops();

    enabled_ = true;
    SDL_PauseAudioDevice(device_id_, 0);
}

void SynthEngine::synthesize_all_sfx() {
    constexpr std::array<float, 3> kPitchShifts = {0.955f, 1.0f, 1.048f};
    for (std::size_t i = 0; i < kSfxCount; ++i) {
        const auto id = static_cast<SfxId>(i);
        const auto& meta = kSfxMeta[i];
        sfx_variants_[i].clear();
        if (meta.jitter) {
            for (float mult : kPitchShifts) {
                auto [l, r] = synthesize_sfx_by_id(id, sample_rate_, mult, rng_);
                sfx_variants_[i].push_back(make_stereo_buffer(std::move(l), std::move(r), meta.gain, true, sample_rate_));
            }
        } else {
            auto [l, r] = synthesize_sfx_by_id(id, sample_rate_, 1.0f, rng_);
            sfx_variants_[i].push_back(make_stereo_buffer(std::move(l), std::move(r), meta.gain, true, sample_rate_));
        }
    }
}

void SynthEngine::synthesize_music_loops() {
    const int sr = sample_rate_;
    constexpr float beat = 0.5f;   // 120 BPM
    constexpr float bar = 2.0f;    // 4 beats
    constexpr int bars = 4;
    const int n_bar = static_cast<int>(std::lround(bar * static_cast<float>(sr)));
    const int n_samples = n_bar * bars; // 8.0s seamless loop

    constexpr std::array<float, 4> bass_roots = {65.406f, 51.913f, 77.782f, 58.270f};
    constexpr std::array<std::array<float, 4>, 4> chords = {{
        {{261.63f, 311.13f, 392.00f, 523.25f}}, // Cm
        {{207.65f, 261.63f, 311.13f, 415.30f}}, // Ab
        {{311.13f, 392.00f, 466.16f, 622.25f}}, // Eb
        {{233.08f, 293.66f, 349.23f, 466.16f}}, // Bb
    }};

    std::vector<float> t_bar(static_cast<std::size_t>(n_bar));
    const float dt = bar / static_cast<float>(n_bar);
    for (int i = 0; i < n_bar; ++i) {
        t_bar[static_cast<std::size_t>(i)] = static_cast<float>(i) * dt;
    }

    // 1-bar drums
    std::vector<float> kick_bar(static_cast<std::size_t>(n_bar));
    std::vector<float> snare_bar(static_cast<std::size_t>(n_bar), 0.0f);
    std::vector<float> hat_bar(static_cast<std::size_t>(n_bar));

    auto snare_noise = lowpass_hann(uniform_noise(static_cast<std::size_t>(n_bar), rng_), 7);
    auto hat_raw = uniform_noise(static_cast<std::size_t>(n_bar), rng_);
    auto hat_lp = lowpass_hann(hat_raw, 5);

    constexpr float step16 = beat * 0.25f;
    constexpr float step8 = beat * 0.5f;

    for (int i = 0; i < n_bar; ++i) {
        const float t = t_bar[static_cast<std::size_t>(i)];
        const float bt = std::fmod(t, beat);
        const float kick_ph = kTwoPi * (46.0f * bt + (135.0f / 42.0f) * (1.0f - std::exp(-bt * 42.0f)));
        kick_bar[static_cast<std::size_t>(i)] = std::sin(kick_ph) * std::exp(-bt * 11.0f);

        if (t >= beat) {
            const float st = std::fmod(t - beat, 2.0f * beat);
            if (st < 0.22f) {
                const float s_tone = std::sin(kTwoPi * 185.0f * st) * std::exp(-st * 28.0f);
                snare_bar[static_cast<std::size_t>(i)] =
                    (snare_noise[static_cast<std::size_t>(i)] * 0.75f + s_tone * 0.45f) * std::exp(-st * 14.0f);
            }
        }

        const int snum = static_cast<int>(t / step16);
        const float h_st = t - static_cast<float>(snum) * step16;
        const float accent = ((snum % 4) == 2) ? 1.0f : 0.45f;
        const float hp = hat_raw[static_cast<std::size_t>(i)] - hat_lp[static_cast<std::size_t>(i)];
        hat_bar[static_cast<std::size_t>(i)] = hp * std::exp(-h_st * 65.0f) * accent;
    }

    std::vector<float> calm_l(static_cast<std::size_t>(n_samples), 0.0f);
    std::vector<float> calm_r(static_cast<std::size_t>(n_samples), 0.0f);
    std::vector<float> play_l(static_cast<std::size_t>(n_samples), 0.0f);
    std::vector<float> play_r(static_cast<std::size_t>(n_samples), 0.0f);
    std::vector<float> boss_l(static_cast<std::size_t>(n_samples), 0.0f);
    std::vector<float> boss_r(static_cast<std::size_t>(n_samples), 0.0f);

    constexpr std::array<int, 8> pat_calm = {0, 1, 2, 3, 2, 1, 2, 3};
    constexpr std::array<int, 8> pat_play = {0, 2, 1, 3, 2, 3, 1, 2};
    constexpr std::array<int, 8> pat_boss = {3, 2, 3, 1, 3, 2, 0, 2};
    constexpr std::array<float, 8> oct_pat = {1.0f, 1.0f, 2.0f, 1.0f, 1.0f, 2.0f, 1.0f, 2.0f};

    for (int b = 0; b < bars; ++b) {
        const float root = bass_roots[static_cast<std::size_t>(b)];
        const auto& chord = chords[static_cast<std::size_t>(b)];
        const int base_idx = b * n_bar;

        for (int i = 0; i < n_bar; ++i) {
            const float t = t_bar[static_cast<std::size_t>(i)];
            const std::size_t out_idx = static_cast<std::size_t>(base_idx + i);
            const std::size_t bi = static_cast<std::size_t>(i);

            const float bar_env = std::min(1.0f, t / 0.12f) * std::min(1.0f, (bar - t) / 0.12f);
            const float bt = std::fmod(t, beat);
            const float sub_env = std::exp(-bt * 4.2f);
            const float kick_duck = 1.0f - 0.42f * std::exp(-bt * 15.0f);

            // Pad + Sub
            float pad_l = 0.0f, pad_r = 0.0f;
            for (float f : chord) {
                pad_l += std::sin(kTwoPi * f * 0.9965f * t);
                pad_r += std::sin(kTwoPi * f * 1.0035f * t);
            }
            pad_l *= bar_env * 0.16f;
            pad_r *= bar_env * 0.16f;
            const float sub_p = (std::sin(kTwoPi * root * t) * 0.72f + std::sin(kTwoPi * root * 2.0f * t) * 0.28f) * sub_env * 0.28f;

            // Calm 8th-note arp
            const int s8_idx = static_cast<int>(t / step8);
            const float s8_loc = t - static_cast<float>(s8_idx) * step8;
            const float f_calm = chord[static_cast<std::size_t>(pat_calm[static_cast<std::size_t>(s8_idx % 8)])];
            const float ph_calm = kTwoPi * f_calm * s8_loc;
            const float env_calm = std::min(1.0f, s8_loc / 0.003f) * std::exp(-s8_loc * 8.5f) * 0.18f;
            const float tone_calm = (std::sin(ph_calm) * (1.0f - 0.22f * 0.4f) + triangle_wave(ph_calm) * (0.22f * 0.45f) + std::sin(2.0f * ph_calm) * (0.22f * 0.3f)) * env_calm;
            const float pan_l8 = ((s8_idx % 2) == 0) ? 1.0f : 0.44f;
            const float pan_r8 = 1.44f - pan_l8;

            calm_l[out_idx] = pad_l + sub_p + tone_calm * pan_l8;
            calm_r[out_idx] = pad_r + sub_p + tone_calm * pan_r8;

            // 16th-note rolling bass & arps
            const int s16_idx = static_cast<int>(t / step16);
            const float s16_loc = t - static_cast<float>(s16_idx) * step16;
            const float oct_mul = oct_pat[static_cast<std::size_t>(s16_idx % 8)];
            const float bass_env = std::min(1.0f, s16_loc / 0.004f) * std::exp(-s16_loc * 14.5f);
            const float bass_ph = kTwoPi * root * oct_mul * s16_loc;
            const float bass_clean = (std::sin(bass_ph) * 0.72f + std::sin(2.0f * bass_ph) * 0.45f + std::sin(3.0f * bass_ph) * 0.25f) * bass_env;
            const float bass_grit = bass_clean + soft_square(bass_ph, 2.2f) * 0.30f * bass_env;

            const float pan_l16 = ((s16_idx % 2) == 0) ? 1.0f : 0.44f;
            const float pan_r16 = 1.44f - pan_l16;

            // Play arp
            const float f_play = chord[static_cast<std::size_t>(pat_play[static_cast<std::size_t>(s16_idx % 8)])];
            const float ph_play = kTwoPi * f_play * s16_loc;
            const float env_play = std::min(1.0f, s16_loc / 0.003f) * std::exp(-s16_loc * 12.0f) * 0.25f;
            const float tone_play = (std::sin(ph_play) * (1.0f - 0.55f * 0.4f) + triangle_wave(ph_play) * (0.55f * 0.45f) + std::sin(2.0f * ph_play) * (0.55f * 0.3f)) * env_play;

            play_l[out_idx] = (bass_clean * 0.44f * kick_duck) + tone_play * pan_l16 + kick_bar[bi] * 0.50f + snare_bar[bi] * 0.34f + hat_bar[bi] * 0.13f;
            play_r[out_idx] = (bass_clean * 0.44f * 0.98f * kick_duck) + tone_play * pan_r16 + kick_bar[bi] * 0.50f + snare_bar[bi] * 0.36f + hat_bar[bi] * 0.15f;

            // Boss lead
            const float f_boss = chord[static_cast<std::size_t>(pat_boss[static_cast<std::size_t>(s16_idx % 8)])] * 2.0f;
            const float ph_boss = kTwoPi * f_boss * s16_loc;
            const float env_boss = std::min(1.0f, s16_loc / 0.003f) * std::exp(-s16_loc * 9.5f) * 0.28f;
            const float tone_boss = (std::sin(ph_boss) * (1.0f - 0.85f * 0.4f) + triangle_wave(ph_boss) * (0.85f * 0.45f) + std::sin(2.0f * ph_boss) * (0.85f * 0.3f)) * env_boss;

            boss_l[out_idx] = (bass_grit * 0.50f * kick_duck) + tone_boss * pan_l16 + kick_bar[bi] * 0.58f + snare_bar[bi] * 0.42f + hat_bar[bi] * 0.18f;
            boss_r[out_idx] = (bass_grit * 0.50f * 0.98f * kick_duck) + tone_boss * pan_r16 + kick_bar[bi] * 0.58f + snare_bar[bi] * 0.40f + hat_bar[bi] * 0.18f;
        }
    }

    // 12ms seam crossfade
    const int seam = std::min(n_samples / 10, static_cast<int>(0.012f * static_cast<float>(sr)));
    auto wrap_seam = [seam, n_samples](std::vector<float>& arr) {
        for (int i = 0; i < seam; ++i) {
            const float w = static_cast<float>(i) / static_cast<float>(seam);
            const std::size_t head = static_cast<std::size_t>(i);
            const std::size_t tail = static_cast<std::size_t>(n_samples - seam + i);
            arr[head] = arr[head] * w + arr[tail] * (1.0f - w);
        }
    };
    wrap_seam(calm_l); wrap_seam(calm_r);
    wrap_seam(play_l); wrap_seam(play_r);
    wrap_seam(boss_l); wrap_seam(boss_r);

    music_layers_[0] = make_stereo_buffer(std::move(calm_l), std::move(calm_r), 0.85f, false, sr);
    music_layers_[1] = make_stereo_buffer(std::move(play_l), std::move(play_r), 0.85f, false, sr);
    music_layers_[2] = make_stereo_buffer(std::move(boss_l), std::move(boss_r), 0.88f, false, sr);
}

void SynthEngine::play(std::string_view name, float volume, bool jitter) {
    const auto it = name_map_.find(name);
    if (it != name_map_.end()) {
        play(it->second, volume, jitter);
    }
}

void SynthEngine::play(SfxId id, float volume, bool jitter) {
    if (!enabled_ || muted_ || sfx_vol_ <= 0.0f) return;
    const auto idx = static_cast<std::size_t>(id);
    if (idx >= kSfxCount) return;
    const auto& variants = sfx_variants_[idx];
    if (variants.empty()) return;

    const auto now = std::chrono::steady_clock::now();
    const float cd = kSfxMeta[idx].cooldown;
    const float elapsed = std::chrono::duration<float>(now - last_play_[idx]).count();
    if (last_play_[idx].time_since_epoch().count() != 0 && elapsed < cd) {
        return;
    }
    last_play_[idx] = now;

    const std::vector<float>* buf = &variants[0];
    if (jitter && variants.size() > 1) {
        std::uniform_int_distribution<std::size_t> dist(0, variants.size() - 1);
        buf = &variants[dist(rng_)];
    } else if (variants.size() > 1) {
        buf = &variants[1];
    }

    float gain = clamp01(volume) * sfx_vol_;
    if (jitter) {
        std::uniform_real_distribution<float> gdist(0.92f, 1.0f);
        gain *= gdist(rng_);
    }
    gain = clamp01(gain);
    if (gain <= 0.001f) return;

    const std::uint8_t group = kSfxMeta[idx].group;
    std::lock_guard<std::mutex> lock(audio_mutex_);

    // Dedicated single-voice slot for UI or priority group if desired, else find free slot
    int target_slot = -1;
    if (group == 1 || group == 2) {
        for (int i = 0; i < kMaxVoices; ++i) {
            if (voices_[static_cast<std::size_t>(i)].active && voices_[static_cast<std::size_t>(i)].group == group) {
                target_slot = i;
                break;
            }
        }
    }
    if (target_slot < 0) {
        for (int i = 0; i < kMaxVoices; ++i) {
            if (!voices_[static_cast<std::size_t>(i)].active) {
                target_slot = i;
                break;
            }
        }
    }
    if (target_slot < 0) {
        // Drop oldest normal voice
        std::size_t max_pos = 0;
        target_slot = 0;
        for (int i = 0; i < kMaxVoices; ++i) {
            if (voices_[static_cast<std::size_t>(i)].frame_pos >= max_pos) {
                max_pos = voices_[static_cast<std::size_t>(i)].frame_pos;
                target_slot = i;
            }
        }
    }

    voices_[static_cast<std::size_t>(target_slot)] = Voice{buf, 0, gain, group, true};
}

void SynthEngine::set_music_state(std::string_view state) {
    const MusicState st = music_state_from_name(state);
    if (st != MusicState::None) {
        set_music_state(st);
    }
}

void SynthEngine::set_music_state(MusicState state) {
    if (state == MusicState::None) return;
    const bool first_transition = (music_state_ == MusicState::None);
    music_state_ = state;

    std::array<float, 3> target{0.0f, 0.0f, 0.0f};
    switch (state) {
    case MusicState::Menu:     target = {0.85f, 0.0f, 0.0f}; break;
    case MusicState::Play:     target = {0.28f, 0.88f, 0.0f}; break;
    case MusicState::Boss:     target = {0.14f, 0.38f, 0.94f}; break;
    case MusicState::GameOver: target = {0.36f, 0.0f, 0.0f}; break;
    default: break;
    }

    std::lock_guard<std::mutex> lock(audio_mutex_);
    layer_target_ = target;
    if (!enabled_) return;
    music_started_ = true;
    if (first_transition) {
        layer_curr_ = layer_target_;
    }
}

void SynthEngine::set_volumes(float sfx_vol, float music_vol) {
    std::lock_guard<std::mutex> lock(audio_mutex_);
    sfx_vol_ = clamp01(sfx_vol);
    music_vol_ = clamp01(music_vol);
}

bool SynthEngine::toggle_mute() {
    std::lock_guard<std::mutex> lock(audio_mutex_);
    muted_ = !muted_;
    if (muted_) {
        for (auto& v : voices_) {
            v.active = false;
        }
    }
    return muted_;
}

void SynthEngine::update(float dt) {
    if (!enabled_ || !music_started_ || dt <= 0.0f) return;
    const float step = std::min(1.0f, dt * 2.2f);
    std::lock_guard<std::mutex> lock(audio_mutex_);
    for (int i = 0; i < 3; ++i) {
        const float diff = layer_target_[static_cast<std::size_t>(i)] - layer_curr_[static_cast<std::size_t>(i)];
        if (std::abs(diff) > 0.002f) {
            layer_curr_[static_cast<std::size_t>(i)] += diff * step;
        } else {
            layer_curr_[static_cast<std::size_t>(i)] = layer_target_[static_cast<std::size_t>(i)];
        }
    }
}

void SynthEngine::stop_music() {
    std::lock_guard<std::mutex> lock(audio_mutex_);
    layer_target_ = {0.0f, 0.0f, 0.0f};
    layer_curr_ = {0.0f, 0.0f, 0.0f};
    music_started_ = false;
    music_frame_pos_ = 0;
}

void SynthEngine::audio_callback(void* userdata, std::uint8_t* stream, int len) {
    auto* self = static_cast<SynthEngine*>(userdata);
    if (!self || !stream || len <= 0) return;

    const int bytes_per_sample = self->audio_float_ ? sizeof(float) : sizeof(std::int16_t);
    const int num_frames = len / (bytes_per_sample * self->channels_);
    if (num_frames <= 0) return;

    if (self->audio_float_ && self->channels_ == 2) {
        self->mix_audio(reinterpret_cast<float*>(stream), num_frames);
    } else {
        std::vector<float> tmp(static_cast<std::size_t>(num_frames * 2), 0.0f);
        self->mix_audio(tmp.data(), num_frames);
        if (self->audio_float_) {
            auto* out = reinterpret_cast<float*>(stream);
            for (int i = 0; i < num_frames; ++i) {
                out[i] = 0.5f * (tmp[static_cast<std::size_t>(i * 2)] + tmp[static_cast<std::size_t>(i * 2 + 1)]);
            }
        } else if (self->channels_ == 2) {
            auto* out = reinterpret_cast<std::int16_t*>(stream);
            for (int i = 0; i < num_frames * 2; ++i) {
                out[i] = static_cast<std::int16_t>(std::clamp(tmp[static_cast<std::size_t>(i)] * 32767.0f, -32767.0f, 32767.0f));
            }
        } else {
            auto* out = reinterpret_cast<std::int16_t*>(stream);
            for (int i = 0; i < num_frames; ++i) {
                const float mono = 0.5f * (tmp[static_cast<std::size_t>(i * 2)] + tmp[static_cast<std::size_t>(i * 2 + 1)]);
                out[i] = static_cast<std::int16_t>(std::clamp(mono * 32767.0f, -32767.0f, 32767.0f));
            }
        }
    }
}

void SynthEngine::mix_audio(float* out_stereo, int num_frames) {
    std::memset(out_stereo, 0, static_cast<std::size_t>(num_frames) * 2 * sizeof(float));

    std::lock_guard<std::mutex> lock(audio_mutex_);
    if (muted_) return;

    // Mix 3 phase-locked music layers
    if (music_started_ && music_vol_ > 0.0f && !music_layers_[0].empty()) {
        const std::size_t total_frames = music_layers_[0].size() / 2;
        const float g0 = layer_curr_[0] * music_vol_;
        const float g1 = layer_curr_[1] * music_vol_;
        const float g2 = layer_curr_[2] * music_vol_;
        std::size_t pos = music_frame_pos_;
        for (int i = 0; i < num_frames; ++i) {
            const std::size_t idx = pos * 2;
            out_stereo[i * 2] += music_layers_[0][idx] * g0 + music_layers_[1][idx] * g1 + music_layers_[2][idx] * g2;
            out_stereo[i * 2 + 1] += music_layers_[0][idx + 1] * g0 + music_layers_[1][idx + 1] * g1 + music_layers_[2][idx + 1] * g2;
            if (++pos >= total_frames) pos = 0;
        }
        music_frame_pos_ = pos;
    }

    // Mix active SFX voices
    for (auto& v : voices_) {
        if (!v.active || !v.buffer) continue;
        const std::size_t total_frames = v.buffer->size() / 2;
        const float* data = v.buffer->data();
        const float g = v.gain;
        int i = 0;
        while (i < num_frames && v.frame_pos < total_frames) {
            const std::size_t idx = v.frame_pos * 2;
            out_stereo[i * 2] += data[idx] * g;
            out_stereo[i * 2 + 1] += data[idx + 1] * g;
            ++v.frame_pos;
            ++i;
        }
        if (v.frame_pos >= total_frames) {
            v.active = false;
        }
    }

    // Soft tanh saturation
    for (int i = 0; i < num_frames * 2; ++i) {
        out_stereo[i] = std::tanh(out_stereo[i]);
    }
}

} // namespace nd
