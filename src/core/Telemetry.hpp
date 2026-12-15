#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <string>

namespace nd {

struct FrameSample {
    float frame_ms = 0.0f;
    float events_ms = 0.0f;
    float sim_ms = 0.0f;
    float vfx_update_ms = 0.0f;
    float render_bg_ms = 0.0f;
    float render_world_ms = 0.0f;
    float render_ui_ms = 0.0f;
    float gl_flush_ms = 0.0f;
    float gl_bloom_ms = 0.0f;
    float gl_swap_ms = 0.0f;
    uint32_t draw_calls = 0;
    uint32_t vertices = 0;
    uint32_t enemies = 0;
    uint32_t bullets = 0;
    uint32_t missiles = 0;
    uint32_t particles = 0;
    int wave = 0;
    int level = 0;
    float fps = 0.0f;
};

class Telemetry {
public:
    static constexpr size_t kRollingWindow = 600;
    static constexpr uint64_t kMaxCsvRows = 36000;
    static constexpr float kSpikeThresholdMs = 16.67f;
    static constexpr double kSummaryIntervalSec = 2.0;

    Telemetry() = default;
    ~Telemetry();

    Telemetry(const Telemetry&) = delete;
    Telemetry& operator=(const Telemetry&) = delete;

    bool init(const std::filesystem::path& save_dir, bool enabled = true);
    void shutdown();

    void set_enabled(bool enabled) noexcept { enabled_ = enabled; }
    bool is_enabled() const noexcept { return enabled_; }
    bool is_open() const noexcept { return initialized_; }

    void record_frame(const FrameSample& sample);
    void flush_summary();

    std::string latest_hud_summary() const;
    std::string build_summary_report() const;
    std::string top_bottleneck_name() const;

    uint64_t total_frames() const noexcept { return total_frames_; }
    uint64_t spike_count() const noexcept { return spike_count_; }

    const std::filesystem::path& csv_path() const noexcept { return csv_path_; }
    const std::filesystem::path& summary_path() const noexcept { return summary_path_; }

private:
    void update_hud_summary(const FrameSample& latest);

    bool initialized_ = false;
    bool enabled_ = true;
    std::filesystem::path csv_path_;
    std::filesystem::path summary_path_;
    std::ofstream csv_file_;
    std::ofstream summary_file_;

    std::deque<FrameSample> window_;
    uint64_t total_frames_ = 0;
    uint64_t csv_rows_written_ = 0;
    uint64_t spike_count_ = 0;
    uint64_t spikes_logged_ = 0;

    std::chrono::steady_clock::time_point last_summary_time_{};
    std::string hud_summary_;
};

}  // namespace nd
