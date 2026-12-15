#include "core/Telemetry.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <iomanip>
#include <sstream>
#include <utility>
#include <vector>

namespace nd {

namespace {

struct StageStat {
    float avg = 0.0f;
    float p95 = 0.0f;
    float max = 0.0f;
};

template <typename Getter>
StageStat compute_stat(const std::deque<FrameSample>& win, Getter getter) {
    if (win.empty()) {
        return {};
    }
    std::vector<float> vals;
    vals.reserve(win.size());
    double sum = 0.0;
    float mx = 0.0f;
    for (const auto& s : win) {
        const float v = getter(s);
        vals.push_back(v);
        sum += static_cast<double>(v);
        if (v > mx) {
            mx = v;
        }
    }
    const size_t p95_idx = std::min(vals.size() - 1, static_cast<size_t>(vals.size() * 0.95));
    std::nth_element(vals.begin(), vals.begin() + static_cast<std::ptrdiff_t>(p95_idx), vals.end());
    return {
        static_cast<float>(sum / static_cast<double>(vals.size())),
        vals[p95_idx],
        mx,
    };
}

std::pair<const char*, float> find_top_stage(const FrameSample& s) {
    const std::array<std::pair<const char*, float>, 9> stages = {{
        {"events", s.events_ms},
        {"sim", s.sim_ms},
        {"vfx_update", s.vfx_update_ms},
        {"render_bg", s.render_bg_ms},
        {"render_world", s.render_world_ms},
        {"render_ui", s.render_ui_ms},
        {"gl_flush", s.gl_flush_ms},
        {"gl_bloom", s.gl_bloom_ms},
        {"gl_swap", s.gl_swap_ms},
    }};
    auto best = stages[0];
    for (size_t i = 1; i < stages.size(); ++i) {
        if (stages[i].second > best.second) {
            best = stages[i];
        }
    }
    return best;
}

}  // namespace

Telemetry::~Telemetry() {
    shutdown();
}

bool Telemetry::init(const std::filesystem::path& save_dir, bool enabled) {
    shutdown();

    enabled_ = enabled;
    window_.clear();
    total_frames_ = 0;
    csv_rows_written_ = 0;
    spike_count_ = 0;
    spikes_logged_ = 0;
    hud_summary_ = "FPS: -- | Frame: -- ms\nWaiting for telemetry samples...";
    last_summary_time_ = std::chrono::steady_clock::now();

    if (!enabled_) {
        initialized_ = true;
        return true;
    }

    std::error_code ec;
    if (!save_dir.empty()) {
        std::filesystem::create_directories(save_dir, ec);
    }

    csv_path_ = save_dir / "neon_drift_telemetry.csv";
    summary_path_ = save_dir / "neon_drift_perf_summary.log";

    csv_file_.open(csv_path_, std::ios::out | std::ios::trunc);
    if (csv_file_.is_open()) {
        csv_file_ << "frame,fps,frame_ms,events_ms,sim_ms,vfx_update_ms,"
                  << "render_bg_ms,render_world_ms,render_ui_ms,"
                  << "gl_flush_ms,gl_bloom_ms,gl_swap_ms,"
                  << "draw_calls,vertices,enemies,bullets,missiles,particles,wave,level\n";
    }

    summary_file_.open(summary_path_, std::ios::out | std::ios::trunc);
    if (summary_file_.is_open()) {
        summary_file_ << "=== NEON DRIFT TELEMETRY LOG ===\n";
        summary_file_.flush();
    }

    initialized_ = true;
    return csv_file_.is_open() || summary_file_.is_open();
}

void Telemetry::shutdown() {
    if (!initialized_) {
        return;
    }
    if (enabled_ && total_frames_ > 0) {
        flush_summary();
    }
    if (csv_file_.is_open()) {
        csv_file_.flush();
        csv_file_.close();
    }
    if (summary_file_.is_open()) {
        summary_file_.flush();
        summary_file_.close();
    }
    initialized_ = false;
}

void Telemetry::record_frame(const FrameSample& sample) {
    if (!enabled_) {
        return;
    }

    ++total_frames_;
    if (window_.size() >= kRollingWindow) {
        window_.pop_front();
    }
    window_.push_back(sample);

    if (sample.frame_ms > kSpikeThresholdMs) {
        ++spike_count_;
        if (summary_file_.is_open() && spikes_logged_ < 64) {
            ++spikes_logged_;
            const auto [stage, ms] = find_top_stage(sample);
            char buf[256];
            std::snprintf(
                buf, sizeof(buf),
                "[SPIKE] frame=%llu total=%.2fms top=%s(%.2fms) dc=%u vtx=%u ent=%u/%u/%u\n",
                static_cast<unsigned long long>(total_frames_),
                sample.frame_ms,
                stage,
                ms,
                sample.draw_calls,
                sample.vertices,
                sample.enemies,
                sample.bullets,
                sample.particles
            );
            summary_file_ << buf;
        }
    }

    if (csv_file_.is_open() && csv_rows_written_ < kMaxCsvRows) {
        ++csv_rows_written_;
        char row[512];
        std::snprintf(
            row, sizeof(row),
            "%llu,%.2f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%u,%u,%u,%u,%u,%u,%d,%d\n",
            static_cast<unsigned long long>(total_frames_),
            sample.fps,
            sample.frame_ms,
            sample.events_ms,
            sample.sim_ms,
            sample.vfx_update_ms,
            sample.render_bg_ms,
            sample.render_world_ms,
            sample.render_ui_ms,
            sample.gl_flush_ms,
            sample.gl_bloom_ms,
            sample.gl_swap_ms,
            sample.draw_calls,
            sample.vertices,
            sample.enemies,
            sample.bullets,
            sample.missiles,
            sample.particles,
            sample.wave,
            sample.level
        );
        csv_file_ << row;
    }

    update_hud_summary(sample);

    const auto now = std::chrono::steady_clock::now();
    const double elapsed = std::chrono::duration<double>(now - last_summary_time_).count();
    if (elapsed >= kSummaryIntervalSec) {
        last_summary_time_ = now;
        flush_summary();
    }
}

std::string Telemetry::top_bottleneck_name() const {
    if (window_.empty()) {
        return "none";
    }
    struct Entry {
        const char* name;
        float avg;
    };
    const std::array<Entry, 9> entries = {{
        {"events", compute_stat(window_, [](const FrameSample& s) { return s.events_ms; }).avg},
        {"sim", compute_stat(window_, [](const FrameSample& s) { return s.sim_ms; }).avg},
        {"vfx_update", compute_stat(window_, [](const FrameSample& s) { return s.vfx_update_ms; }).avg},
        {"render_bg", compute_stat(window_, [](const FrameSample& s) { return s.render_bg_ms; }).avg},
        {"render_world", compute_stat(window_, [](const FrameSample& s) { return s.render_world_ms; }).avg},
        {"render_ui", compute_stat(window_, [](const FrameSample& s) { return s.render_ui_ms; }).avg},
        {"gl_flush", compute_stat(window_, [](const FrameSample& s) { return s.gl_flush_ms; }).avg},
        {"gl_bloom", compute_stat(window_, [](const FrameSample& s) { return s.gl_bloom_ms; }).avg},
        {"gl_swap", compute_stat(window_, [](const FrameSample& s) { return s.gl_swap_ms; }).avg},
    }};
    auto best = entries[0];
    for (size_t i = 1; i < entries.size(); ++i) {
        if (entries[i].avg > best.avg) {
            best = entries[i];
        }
    }
    return best.name;
}

void Telemetry::update_hud_summary(const FrameSample& latest) {
    const auto frame_st = compute_stat(window_, [](const FrameSample& s) { return s.frame_ms; });
    const auto sim_st = compute_stat(window_, [](const FrameSample& s) { return s.sim_ms; });
    const auto bg_st = compute_stat(window_, [](const FrameSample& s) { return s.render_bg_ms; });
    const auto world_st = compute_stat(window_, [](const FrameSample& s) { return s.render_world_ms; });
    const auto ui_st = compute_stat(window_, [](const FrameSample& s) { return s.render_ui_ms; });
    const auto flush_st = compute_stat(window_, [](const FrameSample& s) { return s.gl_flush_ms; });
    const auto bloom_st = compute_stat(window_, [](const FrameSample& s) { return s.gl_bloom_ms; });
    const auto swap_st = compute_stat(window_, [](const FrameSample& s) { return s.gl_swap_ms; });
    const std::string top = top_bottleneck_name();

    char buf[512];
    std::snprintf(
        buf, sizeof(buf),
        "FPS:%5.1f | Frame:%5.2fms (p95:%5.2f) | Sim:%4.2f | BG:%4.2f W:%4.2f UI:%4.2f\n"
        "Flush:%4.2f Bloom:%4.2f Swap:%4.2f | DC:%3u Vtx:%5u | Top:%s",
        latest.fps,
        frame_st.avg,
        frame_st.p95,
        sim_st.avg,
        bg_st.avg,
        world_st.avg,
        ui_st.avg,
        flush_st.avg,
        bloom_st.avg,
        swap_st.avg,
        latest.draw_calls,
        latest.vertices,
        top.c_str()
    );
    hud_summary_ = buf;
}

std::string Telemetry::latest_hud_summary() const {
    return hud_summary_;
}

std::string Telemetry::build_summary_report() const {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(3);
    oss << "--- Telemetry Summary (frames=" << total_frames_
        << ", window=" << window_.size()
        << ", spikes>16.67ms=" << spike_count_
        << ", top=" << top_bottleneck_name() << ") ---\n";

    auto write_line = [&](const char* label, auto getter) {
        const auto st = compute_stat(window_, getter);
        oss << "  " << std::left << std::setw(14) << label
            << " avg=" << std::setw(8) << st.avg
            << " p95=" << std::setw(8) << st.p95
            << " max=" << st.max << "\n";
    };

    write_line("frame_ms", [](const FrameSample& s) { return s.frame_ms; });
    write_line("fps", [](const FrameSample& s) { return s.fps; });
    write_line("events_ms", [](const FrameSample& s) { return s.events_ms; });
    write_line("sim_ms", [](const FrameSample& s) { return s.sim_ms; });
    write_line("vfx_update_ms", [](const FrameSample& s) { return s.vfx_update_ms; });
    write_line("render_bg_ms", [](const FrameSample& s) { return s.render_bg_ms; });
    write_line("render_world", [](const FrameSample& s) { return s.render_world_ms; });
    write_line("render_ui_ms", [](const FrameSample& s) { return s.render_ui_ms; });
    write_line("gl_flush_ms", [](const FrameSample& s) { return s.gl_flush_ms; });
    write_line("gl_bloom_ms", [](const FrameSample& s) { return s.gl_bloom_ms; });
    write_line("gl_swap_ms", [](const FrameSample& s) { return s.gl_swap_ms; });
    write_line("draw_calls", [](const FrameSample& s) { return static_cast<float>(s.draw_calls); });
    write_line("vertices", [](const FrameSample& s) { return static_cast<float>(s.vertices); });

    return oss.str();
}

void Telemetry::flush_summary() {
    if (csv_file_.is_open()) {
        csv_file_.flush();
    }
    if (summary_file_.is_open()) {
        summary_file_ << build_summary_report();
        summary_file_.flush();
    }
}

}  // namespace nd
