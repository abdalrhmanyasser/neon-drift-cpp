#define SDL_MAIN_HANDLED
#include "core/Config.hpp"
#include "core/Math.hpp"
#include "game/CombatWorld.hpp"
#include "gfx/VFXSystem.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <map>
#include <numeric>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Clock = std::chrono::high_resolution_clock;

struct StrategyDef {
    const char* name;
    std::vector<const char*> priority;
};

const std::vector<StrategyDef>& build_strategies() {
    static const std::vector<StrategyDef> s{
        {"spread_rapid", {"spread", "rapid", "pierce", "ricochet", "homing", "lightning", "shield", "hyper_dash", "orbitals", "magnet"}},
        {"homing_ricochet", {"homing", "ricochet", "rapid", "spread", "magnet", "pierce", "lightning", "shield", "orbitals", "hyper_dash"}},
        {"pierce_lightning", {"pierce", "lightning", "rapid", "spread", "ricochet", "homing", "shield", "orbitals", "hyper_dash", "magnet"}},
        {"orbitals_shield", {"orbitals", "shield", "magnet", "hyper_dash", "lightning", "homing", "rapid", "pierce", "spread", "ricochet"}},
        {"dash_magnet", {"hyper_dash", "magnet", "shield", "orbitals", "lightning", "homing", "rapid", "spread", "pierce", "ricochet"}},
        {"balanced_mix", {"spread", "orbitals", "homing", "shield", "lightning", "rapid", "pierce", "hyper_dash", "ricochet", "magnet"}},
        {"no_upgrades", {}},
    };
    return s;
}

struct BuildTelemetry {
    std::string strategy;
    double wave_reached = 1.0;
    double early_clear_s = 0.0;
    double mid_clear_s = 0.0;
    double eff_dps = 0.0;
    double hits_taken = 0.0;
    double final_level = 1.0;
    std::map<int, double> xp_curve;
    double synergies = 0.0;
    double kills = 0.0;
    double elapsed_s = 0.0;
    bool survived_to_target = false;
};

class SmartKitingAI {
public:
    explicit SmartKitingAI(const StrategyDef& strat) : strat_(strat) {}

    void pick_upgrade(nd::CombatWorld& world) const {
        if (!world.pending_upgrade || world.upgrade_choices.empty()) return;
        if (std::string_view(strat_.name) == "no_upgrades") {
            world.skip_upgrade_draft();
            return;
        }

        auto prio_index = [&](std::string_view id) -> int {
            for (std::size_t i = 0; i < strat_.priority.size(); ++i) {
                if (id == strat_.priority[i]) return static_cast<int>(i);
            }
            return 99;
        };

        const nd::UpgradeConfig* best = &world.upgrade_choices[0];
        if (std::string_view(strat_.name) == "balanced_mix") {
            for (const auto& c : world.upgrade_choices) {
                const int cur_s = world.upgrade_level(c.id);
                const int best_s = world.upgrade_level(best->id);
                if (cur_s < best_s || (cur_s == best_s && prio_index(c.id) < prio_index(best->id))) {
                    best = &c;
                }
            }
        } else {
            for (const auto& c : world.upgrade_choices) {
                if (prio_index(c.id) < prio_index(best->id)) {
                    best = &c;
                }
            }
        }
        world.apply_upgrade(best->id);
    }

    nd::PlayerInput compute_input(const nd::CombatWorld& world, float dt) {
        strafe_t_ += dt;
        if (strafe_t_ > 2.4f) {
            strafe_t_ = 0.0f;
            orbit_dir_ *= -1.0f;
        }

        const nd::Vec2 ppos = world.players[0].pos;
        nd::Vec2 steer{0.0f, 0.0f};

        constexpr float margin = 95.0f;
        if (ppos.x < margin) steer.x += (margin - ppos.x) / margin * 2.2f;
        else if (ppos.x > static_cast<float>(nd::kScreenW) - margin) steer.x -= (ppos.x - (static_cast<float>(nd::kScreenW) - margin)) / margin * 2.2f;
        if (ppos.y < margin) steer.y += (margin - ppos.y) / margin * 2.2f;
        else if (ppos.y > static_cast<float>(nd::kScreenH) - margin) steer.y -= (ppos.y - (static_cast<float>(nd::kScreenH) - margin)) / margin * 2.2f;

        int bullet_threat = 0;
        for (const auto& eb : world.enemy_bullets) {
            const nd::Vec2 dvec = ppos - eb.pos;
            const float d2 = dvec.length_sq();
            if (d2 < 150.0f * 150.0f && d2 > 1e-3f) {
                const float d = std::sqrt(d2);
                const float w = std::pow((150.0f - d) / 150.0f, 2.0f) * 3.8f;
                steer += (dvec / d) * w;
                if (d < 95.0f) ++bullet_threat;
            }
        }

        for (const auto& m : world.mines) {
            const nd::Vec2 dvec = ppos - m.pos;
            const float d2 = dvec.length_sq();
            if (d2 < 110.0f * 110.0f && d2 > 1e-3f) {
                const float d = std::sqrt(d2);
                steer += (dvec / d) * (((110.0f - d) / 110.0f) * 3.0f);
            }
        }

        const nd::Enemy* nearest_e = nullptr;
        float nearest_d2 = 1e30f;
        int close_enemies = 0;
        const int orb_stacks = world.upgrade_stacks_[nd::CombatWorld::UpgOrbitals];
        const int dash_stacks = world.upgrade_stacks_[nd::CombatWorld::UpgHyperDash];
        float desired_range = 175.0f;
        if (orb_stacks >= 2 && world.players[0].shield > 0) desired_range = 72.0f;

        for (const auto& e : world.enemies) {
            if (e.dead || e.spawn_t > 0.0f) continue;
            const nd::Vec2 dvec = e.pos - ppos;
            const float d2 = dvec.length_sq();
            if (d2 < nearest_d2) {
                nearest_d2 = d2;
                nearest_e = &e;
            }
            if (d2 < 140.0f * 140.0f) ++close_enemies;
            if (d2 < desired_range * desired_range && d2 > 1e-3f) {
                const float d = std::sqrt(d2);
                steer -= (dvec / d) * (((desired_range - d) / desired_range) * 2.6f);
            }
        }

        if (world.boss.has_value() && world.boss->invuln_entry <= 0.0f) {
            const nd::Vec2 bvec = world.boss->pos - ppos;
            const float bd = bvec.length();
            if (bd < 230.0f && bd > 1e-3f) steer -= (bvec / bd) * 2.5f;
        }

        if (nearest_e) {
            const float nd_val = std::sqrt(std::max(1.0f, nearest_d2));
            const nd::Vec2 to_e = (nearest_e->pos - ppos) / nd_val;
            steer += nd::Vec2{-to_e.y, to_e.x} * orbit_dir_ * 0.9f;
            if (nd_val > desired_range + 85.0f) steer += to_e * 0.75f;
        } else if (world.boss.has_value()) {
            const nd::Vec2 bvec = world.boss->pos - ppos;
            const float bd = std::max(1.0f, bvec.length());
            const nd::Vec2 to_b = bvec / bd;
            steer += nd::Vec2{-to_b.y, to_b.x} * orbit_dir_ * 0.9f;
            if (bd > 280.0f) steer += to_b * 0.6f;
        }

        if (bullet_threat == 0 && !world.powerups.empty()) {
            const nd::PowerupOrb* best_pu = &world.powerups[0];
            float best_d2 = nd::dist_sq(best_pu->pos, ppos);
            for (const auto& pu : world.powerups) {
                const float d2 = nd::dist_sq(pu.pos, ppos);
                if (d2 < best_d2) { best_d2 = d2; best_pu = &pu; }
            }
            if (best_d2 < 340.0f * 340.0f) steer += (best_pu->pos - ppos).normalized() * 1.15f;
        } else if (bullet_threat == 0 && !world.xp_shards.empty()) {
            const nd::XPShard* best_xp = &world.xp_shards[0];
            float best_d2 = nd::dist_sq(best_xp->pos, ppos);
            for (const auto& xp : world.xp_shards) {
                const float d2 = nd::dist_sq(xp.pos, ppos);
                if (d2 < best_d2) { best_d2 = d2; best_xp = &xp; }
            }
            if (best_d2 > 100.0f && best_d2 < 280.0f * 280.0f) {
                steer += (best_xp->pos - ppos).normalized() * 0.7f;
            }
        }

        nd::Vec2 aim_target{static_cast<float>(nd::kScreenW) * 0.5f, static_cast<float>(nd::kScreenH) * 0.5f};
        if (nearest_e && (!world.boss.has_value() || nearest_d2 < 240.0f * 240.0f)) {
            aim_target = nearest_e->pos + nearest_e->vel * 0.08f;
        } else if (world.boss.has_value()) {
            aim_target = world.boss->pos + world.boss->vel * 0.06f;
        } else if (!world.enemies.empty()) {
            aim_target = world.enemies[0].pos;
        }

        bool dash_pressed = false;
        if (world.players[0].dash_charges > 0 && world.players[0].dash_t <= 0.0f) {
            if (bullet_threat >= 2 || (nearest_e && nearest_d2 < 46.0f * 46.0f)) {
                dash_pressed = true;
            } else if (dash_stacks >= 2 && nearest_e && nearest_d2 > 2500.0f && nearest_d2 < 25600.0f && world.players[0].shield > 0) {
                steer = (nearest_e->pos - ppos).normalized();
                dash_pressed = true;
            }
        }

        const bool emp_pressed = (world.players[0].emp_charges > 0) && (bullet_threat >= 7 || close_enemies >= 6);

        nd::PlayerInput inp;
        inp.move_vec = (steer.length_sq() > 1e-4f) ? steer.normalized() : steer;
        inp.aim_pos = aim_target;
        inp.has_aim_pos = true;
        inp.fire_held = true;
        inp.dash_pressed = dash_pressed;
        inp.emp_pressed = emp_pressed;
        inp.aim_assist = true;
        return inp;
    }

private:
    const StrategyDef& strat_;
    float orbit_dir_ = 1.0f;
    float strafe_t_ = 0.0f;
};

BuildTelemetry simulate_build(const StrategyDef& strat, int max_wave, float max_sim_seconds, std::uint64_t seed) {
    nd::CombatWorld world("arcade", "interceptor", "cyber", nullptr, nullptr, nullptr, "high", {}, 0, seed);
    SmartKitingAI ai(strat);

    constexpr float dt = 1.0f / 60.0f;
    const int max_steps = static_cast<int>(max_sim_seconds / dt);

    float wave_start_t = 0.0f;
    int current_wave = world.wave;
    std::vector<double> early_times;
    std::vector<double> mid_times;
    std::map<int, double> xp_curve;
    xp_curve[1] = world.level;

    int prev_shield = world.players[0].shield;
    int prev_lives = world.players[0].lives;
    int hits_taken = 0;

    for (int step = 0; step < max_steps; ++step) {
        if (world.game_over) break;
        if (world.dying) {
            world.update(dt);
            continue;
        }
        if (world.pending_upgrade) ai.pick_upgrade(world);

        const nd::PlayerInput inp = ai.compute_input(world, dt);
        world.update(dt, inp);

        if (world.players[0].lives < prev_lives) {
            hits_taken += prev_lives - world.players[0].lives;
        } else if (world.players[0].shield < prev_shield) {
            hits_taken += prev_shield - world.players[0].shield;
        }
        prev_shield = world.players[0].shield;
        prev_lives = world.players[0].lives;

        if (world.wave != current_wave) {
            const double dur = static_cast<double>(world.elapsed - wave_start_t);
            if (current_wave >= 1 && current_wave <= 5) early_times.push_back(dur);
            else if (current_wave >= 6 && current_wave <= 15) mid_times.push_back(dur);
            xp_curve[world.wave] = world.level;
            current_wave = world.wave;
            wave_start_t = world.elapsed;
            if (world.wave > max_wave) break;
        }
    }

    auto mean = [](const std::vector<double>& v) {
        if (v.empty()) return 0.0;
        return std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(v.size());
    };

    const double elapsed = std::max(0.01, static_cast<double>(world.elapsed));
    BuildTelemetry out;
    out.strategy = strat.name;
    out.wave_reached = std::min(max_wave, world.wave);
    out.early_clear_s = mean(early_times);
    out.mid_clear_s = mean(mid_times);
    out.eff_dps = world.total_damage_dealt / elapsed;
    out.hits_taken = hits_taken;
    out.final_level = world.level;
    out.xp_curve = std::move(xp_curve);
    out.synergies = world.synergy_count();
    out.kills = world.kills;
    out.elapsed_s = elapsed;
    out.survived_to_target = (world.wave > max_wave && !world.game_over);
    return out;
}

struct StressResult {
    double avg_ms = 0.0;
    double p95_ms = 0.0;
    double max_ms = 0.0;
};

StressResult run_level80_stress(int frames, bool with_vfx, std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    std::unique_ptr<nd::gfx::VFXSystem> vfx;
    if (with_vfx) {
        vfx = std::make_unique<nd::gfx::VFXSystem>(nd::kScreenW, nd::kScreenH, "high");
    }
    nd::CombatWorld world("endless", "interceptor", "cyber", vfx.get(), nullptr, nullptr, "high", {}, 0, seed);

    const auto& upgs = nd::upgrades();
    for (std::size_t i = 0; i < upgs.size() && i < nd::CombatWorld::UpgCount; ++i) {
        world.upgrade_stacks_[i] = upgs[i].max_stacks;
    }
    for (bool& syn : world.synergy_flags_) syn = true;
    world.level = 80;
    world.wave = 80;
    world.players[0].shield_max = 6;
    world.players[0].shield = 6;
    world.players[0].lives = 99;
    world.players[0].invuln_t = 999.0f;

    constexpr std::array<nd::EnemyKind, 6> kinds{
        nd::EnemyKind::Drone, nd::EnemyKind::Viper, nd::EnemyKind::Sniper,
        nd::EnemyKind::Splitter, nd::EnemyKind::Weaver, nd::EnemyKind::Tank
    };

    auto populate = [&]() {
        std::uniform_real_distribution<float> ang_d(0.0f, nd::kTwoPi);
        std::uniform_real_distribution<float> dist_d(140.0f, 420.0f);
        std::uniform_int_distribution<int> kind_d(0, 5);
        while (static_cast<int>(world.enemies.size()) < nd::kMaxEnemies) {
            const float a = ang_d(rng);
            const float d = dist_d(rng);
            const nd::Vec2 pos{
                nd::clamp(static_cast<float>(nd::kScreenW) * 0.5f + std::cos(a) * d, 40.0f, static_cast<float>(nd::kScreenW) - 40.0f),
                nd::clamp(static_cast<float>(nd::kScreenH) * 0.5f + std::sin(a) * d, 40.0f, static_cast<float>(nd::kScreenH) - 40.0f)
            };
            world.spawn_enemy(kinds[static_cast<std::size_t>(kind_d(rng))], pos, false);
        }
        for (auto& e : world.enemies) {
            e.spawn_t = 0.0f;
            e.hp = std::max(e.hp, 120.0f);
            e.max_hp = e.hp;
        }
        while (static_cast<int>(world.missiles.size()) < nd::kMaxMissiles) {
            world.spawn_missile(0, 1, 4);
        }
        if (world.wave_queue.size() < 48) {
            world.wave_queue.resize(48);
            for (auto& wk : world.wave_queue) wk = kinds[static_cast<std::size_t>(kind_d(rng))];
            world.wave_spawn_t = 0.0f;
        }
    };

    SmartKitingAI ai(build_strategies()[5]);
    constexpr float dt = 1.0f / 60.0f;

    for (int i = 0; i < 10; ++i) {
        populate();
        world.update(dt, ai.compute_input(world, dt));
        if (vfx) vfx->update(dt, world.players[0].vel);
    }

    std::vector<double> frame_ms;
    frame_ms.reserve(static_cast<std::size_t>(frames));
    for (int i = 0; i < frames; ++i) {
        populate();
        world.players[0].invuln_t = 999.0f;
        const nd::PlayerInput inp = ai.compute_input(world, dt);
        const auto t0 = Clock::now();
        world.update(dt, inp);
        if (vfx) vfx->update(dt, world.players[0].vel);
        const auto t1 = Clock::now();
        frame_ms.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    }

    const double sum = std::accumulate(frame_ms.begin(), frame_ms.end(), 0.0);
    std::sort(frame_ms.begin(), frame_ms.end());
    StressResult res;
    res.avg_ms = sum / static_cast<double>(frame_ms.size());
    res.p95_ms = frame_ms[static_cast<std::size_t>(static_cast<double>(frame_ms.size()) * 0.95)];
    res.max_ms = frame_ms.back();
    return res;
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    try {
    int max_wave = 20;
    int stress_frames = 180;
    bool stress_only = false;
    std::vector<std::uint64_t> seeds{42, 1337};

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--stress-only") {
            stress_only = true;
        } else if (arg == "--max-wave" && i + 1 < argc) {
            max_wave = std::stoi(argv[++i]);
        } else if (arg == "--stress-frames" && i + 1 < argc) {
            stress_frames = std::stoi(argv[++i]);
        } else if (arg == "--seeds") {
            seeds.clear();
            while (i + 1 < argc && argv[i + 1][0] != '-') {
                seeds.push_back(std::stoull(argv[++i]));
            }
            if (seeds.empty()) seeds.push_back(42);
        }
    }

    if (!stress_only) {
        std::printf("=== NEON DRIFT C++20 BALANCE TELEMETRY (Waves 1-%d) ===\n", max_wave);
        std::printf("%-18s | %4s | %7s | %8s | %7s | %4s | %3s | %3s | %-22s\n",
                    "Build", "Wave", "W1-5(s)", "W6-15(s)", "EffDPS", "Hits", "Lvl", "Syn", "XP Curve (W5/10/15/20)");
        std::printf("-------------------------------------------------------------------------------------------------\n");

        for (const auto& strat : build_strategies()) {
            BuildTelemetry agg;
            agg.strategy = strat.name;
            double w_sum = 0, e_sum = 0, m_sum = 0, d_sum = 0, h_sum = 0, l_sum = 0, s_sum = 0;
            std::map<int, std::pair<double, int>> curve_acc;
            for (std::uint64_t seed : seeds) {
                const auto r = simulate_build(strat, max_wave, 420.0f, seed);
                w_sum += r.wave_reached;
                e_sum += r.early_clear_s;
                m_sum += r.mid_clear_s;
                d_sum += r.eff_dps;
                h_sum += r.hits_taken;
                l_sum += r.final_level;
                s_sum += r.synergies;
                for (int wm : {5, 10, 15, 20}) {
                    auto it = r.xp_curve.find(wm);
                    if (it != r.xp_curve.end()) {
                        curve_acc[wm].first += it->second;
                        curve_acc[wm].second += 1;
                    }
                }
            }
            const double n = static_cast<double>(seeds.size());
            std::string curve_str;
            for (int wm : {5, 10, 15, 20}) {
                if (!curve_str.empty()) curve_str += "/";
                auto it = curve_acc.find(wm);
                if (it != curve_acc.end() && it->second.second > 0) {
                    curve_str += std::to_string(static_cast<int>(std::lround(it->second.first / it->second.second)));
                } else {
                    curve_str += "-";
                }
            }
            std::printf("%-18s | %4d | %7.2f | %8.2f | %7.1f | %4d | %3d | %3d | %-22s\n",
                        strat.name,
                        static_cast<int>(std::lround(w_sum / n)),
                        e_sum / n,
                        m_sum / n,
                        d_sum / n,
                        static_cast<int>(std::lround(h_sum / n)),
                        static_cast<int>(std::lround(l_sum / n)),
                        static_cast<int>(std::lround(s_sum / n)),
                        curve_str.c_str());
        }
    }

    const auto sc = run_level80_stress(stress_frames, false, 99);
    const auto sv = run_level80_stress(stress_frames, true, 99);
    std::printf("\n=== LEVEL 80+ STRESS BENCHMARK (10/10 Upgrades + 5 Synergies + 42 Missiles + 72 Enemies) ===\n");
    std::printf("%-30s: avg=%.3f ms/f | p95=%.3f ms/f | max=%.3f ms/f\n",
                "CombatWorld.update (headless)", sc.avg_ms, sc.p95_ms, sc.max_ms);
    std::printf("%-30s: avg=%.3f ms/f | p95=%.3f ms/f | max=%.3f ms/f\n",
                "CombatWorld + VFXSystem", sv.avg_ms, sv.p95_ms, sv.max_ms);

    return 0;
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "EXCEPTION: %s\n", ex.what());
        return 1;
    }
}
