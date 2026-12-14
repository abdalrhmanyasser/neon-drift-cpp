#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <random>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace nd {

enum class SfxId : std::uint8_t {
    Shoot = 0,
    ShootHeavy,
    Railgun,
    Missile,
    Ricochet,
    Hit,
    ExplodeSmall,
    ExplodeBig,
    ShieldBreak,
    Graze,
    Lightning,
    SniperCharge,
    Dash,
    EmpBomb,
    Powerup,
    Xp,
    Shard,
    LevelUp,
    Evolve,
    PlayerDeath,
    Wave,
    BossWarn,
    BossKill,
    PuzzleSolve,
    GateOpen,
    PvpKo,
    UiHover,
    UiClick,
    UiUpgrade,
    ArmoryBuy,
    Count
};

enum class MusicState : std::uint8_t {
    None = 0,
    Menu,
    Play,
    Boss,
    GameOver
};

class SynthEngine {
public:
    explicit SynthEngine(float sfx_vol = 0.75f, float music_vol = 0.45f, bool muted = false);
    ~SynthEngine();

    SynthEngine(const SynthEngine&) = delete;
    SynthEngine& operator=(const SynthEngine&) = delete;
    SynthEngine(SynthEngine&&) = delete;
    SynthEngine& operator=(SynthEngine&&) = delete;

    void shutdown();

    bool is_enabled() const noexcept { return enabled_; }
    bool is_muted() const noexcept { return muted_; }
    float sfx_volume() const noexcept { return sfx_vol_; }
    float music_volume() const noexcept { return music_vol_; }
    MusicState music_state() const noexcept { return music_state_; }
    int sample_rate() const noexcept { return sample_rate_; }
    std::size_t sfx_count() const noexcept;

    void play(SfxId id, float volume = 1.0f, bool jitter = true);
    void play(std::string_view name, float volume = 1.0f, bool jitter = true);

    void set_music_state(MusicState state);
    void set_music_state(std::string_view state);
    void set_volumes(float sfx_vol, float music_vol);
    bool toggle_mute();
    void update(float dt);
    void stop_music();

    static SfxId sfx_id_from_name(std::string_view name) noexcept;
    static std::string_view sfx_name(SfxId id) noexcept;
    static MusicState music_state_from_name(std::string_view name) noexcept;

private:
    struct Voice {
        const std::vector<float>* buffer = nullptr;
        std::size_t frame_pos = 0;
        float gain = 1.0f;
        std::uint8_t group = 0; // 0 = normal, 1 = UI, 2 = priority
        bool active = false;
    };

    static constexpr int kMaxVoices = 32;
    static constexpr std::size_t kSfxCount = static_cast<std::size_t>(SfxId::Count);

    bool enabled_ = false;
    bool muted_ = false;
    float sfx_vol_ = 0.75f;
    float music_vol_ = 0.45f;
    MusicState music_state_ = MusicState::None;

    int sample_rate_ = 44100;
    int channels_ = 2;
    std::uint32_t device_id_ = 0;
    bool audio_float_ = true;

    std::array<std::vector<std::vector<float>>, kSfxCount> sfx_variants_;
    std::array<std::chrono::steady_clock::time_point, kSfxCount> last_play_{};
    std::unordered_map<std::string_view, SfxId> name_map_;

    std::array<std::vector<float>, 3> music_layers_;
    std::size_t music_frame_pos_ = 0;
    bool music_started_ = false;
    std::array<float, 3> layer_curr_{0.0f, 0.0f, 0.0f};
    std::array<float, 3> layer_target_{0.0f, 0.0f, 0.0f};

    std::array<Voice, kMaxVoices> voices_{};
    std::mutex audio_mutex_;
    std::mt19937 rng_{1337u};

    void init_audio_and_assets();
    void synthesize_all_sfx();
    void synthesize_music_loops();

    static void audio_callback(void* userdata, std::uint8_t* stream, int len);
    void mix_audio(float* out_stereo, int num_frames);
};

} // namespace nd
