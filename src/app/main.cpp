#include "audio/SynthEngine.hpp"
#include "core/Config.hpp"
#include "core/Math.hpp"
#include "core/SaveData.hpp"
#include "core/Telemetry.hpp"
#include "game/CombatWorld.hpp"
#include "game/SectorGauntlet.hpp"
#include "gfx/RendererGL.hpp"
#include "gfx/VFXSystem.hpp"
#include "input/InputManager.hpp"
#include "input/PromptAtlas.hpp"
#include "net/LanDiscovery.hpp"
#include "net/P2PNet.hpp"
#include "ui/NeonUI.hpp"

#include <SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace {

enum class AppState {
    Menu = 0,
    Lobby,
    Play,
    Upgrade,
    Pause,
    Build,
    GameOver
};

enum class OverlayState {
    None = 0,
    Settings,
    Armory,
    Codex
};

enum class NetRole {
    Solo = 0,
    Local2P,
    AiAlly,
    P2PHost,
    P2PClient
};

nd::ui::HudView build_hud_view(const nd::CombatWorld& world) {
    nd::ui::HudView hv;
    hv.score = world.score;
    hv.wave = world.wave;
    hv.level = world.level;
    hv.xp = static_cast<float>(world.xp);
    hv.xp_next = static_cast<float>(std::max(1, world.xp_next));
    hv.combo = world.combo;
    hv.combo_timer = world.combo_timer;
    hv.combo_max_time = world.combo_max_time;
    hv.graze_count = world.graze_count;
    hv.shards_earned = world.shards_earned;
    hv.kills = world.kills;
    hv.mode_id = world.mode_id;
    hv.ship_id = world.ship_id;
    hv.banner_text = world.banner_text;
    hv.banner_timer = world.banner_timer;
    hv.banner_duration = world.banner_duration;
    hv.dying = world.dying;
    hv.dying_t = world.dying_t;
    hv.victory = world.victory;

    if (!world.players.empty()) {
        const auto& p1 = world.players[0];
        hv.lives = p1.lives;
        hv.max_lives = p1.max_lives;
        hv.shield = p1.shield;
        hv.shield_max = p1.shield_max;
        hv.shield_regen_progress = p1.shield_regen_progress;
        hv.dash_charges = p1.dash_charges;
        hv.dash_max_charges = p1.dash_max_charges;
        hv.dash_cd_progress = p1.dash_cd_progress;
        hv.emp_charges = p1.emp_charges;
        hv.emp_max_charges = p1.emp_max_charges;

        for (size_t i = 0; i < static_cast<size_t>(nd::PowerupKind::Count); ++i) {
            if (p1.powerup_timers[i] > 0.0f) {
                hv.powerup_timers.emplace_back(
                    nd::powerup_tag(static_cast<nd::PowerupKind>(i)),
                    p1.powerup_timers[i]);
            }
        }
    }
    if (world.players.size() > 1) {
        const auto& p2 = world.players[1];
        nd::ui::HudView::PlayerStrip strip;
        strip.ship_id = p2.ship_id;
        strip.lives = p2.lives;
        strip.max_lives = p2.max_lives;
        strip.shield = p2.shield;
        strip.shield_max = p2.shield_max;
        strip.alive = p2.alive;
        strip.respawn_t = p2.respawn_t;
        strip.score = p2.score;
        strip.ko_score = p2.ko_score;
        strip.color = p2.color;
        hv.p2 = strip;
    }

    if (world.boss.has_value()) {
        hv.has_boss = true;
        hv.boss_name = world.boss->name;
        hv.boss_hp = world.boss->hp;
        hv.boss_max_hp = world.boss->max_hp;
        hv.boss_phase = world.boss->phase;
        hv.boss_max_phases = world.boss->max_phases;
        hv.boss_color = world.boss->color;
    }

    for (const auto& [uid, cnt] : world.upgrades_map()) {
        hv.upgrades.emplace_back(uid, cnt);
    }
    hv.synergies = world.synergies_list();
    for (const auto& uc : world.upgrade_choices) {
        hv.upgrade_choices.push_back(uc.id);
    }

    hv.is_versus = (world.mode_id == "versus");
    if (hv.is_versus && world.players.size() > 1) {
        hv.p1_ko = world.players[0].ko_score;
        hv.p2_ko = world.players[1].ko_score;
        hv.versus_target_ko = world.versus_target_ko;
        hv.versus_timer = world.versus_timer;
    }

    if (world.gauntlet != nullptr) {
        hv.has_gauntlet = true;
        hv.gauntlet_sector = world.gauntlet->sector_index();
        hv.gauntlet_name = std::string(world.gauntlet->sector_name());
        hv.gauntlet_objective = world.gauntlet->objective_text();
        hv.gauntlet_progress = world.gauntlet->puzzle_progress();
        hv.gauntlet_portal_active = world.gauntlet->portal_active();
    }
    const auto cs = world.get_computed_stats();
    hv.stat_speed = cs.speed;
    hv.stat_fire_rate = cs.fire_rate;
    hv.stat_damage = cs.damage;
    hv.stat_pellets = cs.pellets;
    hv.stat_pierce = cs.pierce;
    hv.stat_ricochet = cs.ricochet;
    hv.stat_dash_cd = cs.dash_cd;
    hv.stat_magnet_radius = cs.magnet_radius;
    hv.stat_emp_radius = cs.emp_radius;
    hv.stat_shield_regen = cs.shield_regen_delay;
    return hv;
}

nd::PlayerInput compute_ai_wingman_input(const nd::CombatWorld& world) {
    nd::PlayerInput inp{};
    if (world.players.size() < 2) return inp;
    const auto& p2 = world.players[1];
    nd::Vec2 target_pos = world.players[0].pos + nd::Vec2{60.0f, -60.0f};
    float best_d2 = 1e12f;
    nd::Vec2 aim_target = p2.pos + nd::Vec2{120.0f, 0.0f};
    bool has_enemy = false;
    for (const auto& e : world.enemies) {
        if (e.hp <= 0.0f) continue;
        float d2 = nd::dist_sq(p2.pos, e.pos);
        if (d2 < best_d2) {
            best_d2 = d2;
            aim_target = e.pos;
            has_enemy = true;
        }
    }
    if (!has_enemy && world.boss.has_value()) {
        aim_target = world.boss->pos;
        has_enemy = true;
    }
    nd::Vec2 mv = target_pos - p2.pos;
    if (mv.length_sq() > 2500.0f) {
        mv = mv.normalized();
    } else {
        mv = {0.0f, 0.0f};
    }
    inp.move_vec = mv;
    inp.aim_pos = aim_target;
    inp.has_aim_pos = true;
    inp.fire_held = has_enemy;
    inp.aim_assist = true;
    return inp;
}

} // namespace

int main(int argc, char* argv[]) {
    bool telemetry_bench = false;
    std::string capture_dir;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--telemetry-bench") == 0) {
            telemetry_bench = true;
        } else if (std::strcmp(argv[i], "--capture-screens") == 0 && i + 1 < argc) {
            capture_dir = argv[++i];
        }
    }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK) != 0) {
        return 1;
    }

    nd::SaveData save = nd::SaveData::load();
    nd::Telemetry telemetry;
    telemetry.init(nd::get_save_dir(), save.telemetry_log || telemetry_bench);

    nd::gfx::RendererGL renderer;
    nd::gfx::RendererOptions ropts;
    ropts.title = nd::kTitle;
    ropts.window_width = nd::kScreenW;
    ropts.window_height = nd::kScreenH;
    ropts.logical_width = nd::kScreenW;
    ropts.logical_height = nd::kScreenH;
    ropts.vsync = telemetry_bench ? false : save.vsync;
    ropts.hidden = telemetry_bench;
    ropts.quality = save.quality;
    ropts.init_gl = true;
    if (!renderer.init(ropts)) {
        telemetry.shutdown();
        SDL_Quit();
        return 1;
    }
    renderer.set_scanlines_enabled(save.scanlines);

    nd::PromptAtlas prompts;
    prompts.load_all({}, renderer.is_gl_active());

    nd::SynthEngine audio(save.sfx_vol, save.music_vol);
    audio.set_music_state(nd::MusicState::Menu);

    nd::gfx::VFXSystem vfx(nd::kScreenW, nd::kScreenH, save.quality);
    nd::InputManager input;
    input.init();

    nd::ui::NeonUI ui;
    ui.init(&renderer, &prompts, &audio);

    auto text_drawer = [&ui](nd::gfx::RendererGL& r, nd::Vec2 center_pos, std::string_view text,
                             nd::Color3 color, int size, float alpha) {
        ui.font().draw_text(r, text, static_cast<float>(size), color, center_pos,
                            nd::ui::TextAnchor::Center, alpha, true, false);
    };
    vfx.set_text_drawer(text_drawer);

    AppState state = AppState::Menu;
    OverlayState overlay = OverlayState::None;
    NetRole net_role = NetRole::Solo;

    std::unique_ptr<nd::CombatWorld> world;
    std::unique_ptr<nd::net::RoomScanner> scanner;
    std::unique_ptr<nd::net::RoomBroadcaster> broadcaster;
    std::unique_ptr<nd::net::P2PHost> p2p_host;
    std::unique_ptr<nd::net::P2PClient> p2p_client;
    std::vector<nd::net::DiscoveredRoom> discovered_rooms;

    bool is_new_high = false;
    std::vector<std::string> newly_unlocked;

    auto start_run = [&](std::string_view mode, std::vector<std::string> ships, NetRole role) {
        net_role = role;
        const std::string primary_ship = ships.empty() ? save.selected_ship : ships[0];
        const int num_p = (role == NetRole::Solo) ? 1 : 2;
        vfx.reset();
        vfx.set_quality(save.quality);
        world = std::make_unique<nd::CombatWorld>(
            mode, primary_ship, save.selected_theme, &vfx, &audio, &save, save.quality, ships, num_p);
        world->set_text_drawer(text_drawer);
        ui.reset_run_anim();
        is_new_high = false;
        newly_unlocked.clear();
        audio.set_music_state(nd::MusicState::Play);
        state = AppState::Play;
        overlay = OverlayState::None;
    };

    auto cleanup_net = [&]() {
        if (broadcaster) { broadcaster->close(); broadcaster.reset(); }
        if (scanner) { scanner->close(); scanner.reset(); }
        if (p2p_host) { p2p_host->close(); p2p_host.reset(); }
        if (p2p_client) { p2p_client->close(); p2p_client.reset(); }
        ui.lobby_state().hosting = false;
        ui.lobby_state().client_connected = false;
    };

    auto apply_save_settings = [&]() {
        audio.set_volumes(save.sfx_vol, save.music_vol);
        renderer.set_quality(save.quality);
        renderer.set_scanlines_enabled(save.scanlines);
        renderer.set_vsync(save.vsync);
        vfx.set_quality(save.quality);
        if (world) world->set_quality(save.quality);
        save.save();
    };

    if (!capture_dir.empty()) {
        std::filesystem::create_directories(capture_dir);
    }
    int capture_step = 0;
    bool running = true;
    bool show_telemetry_overlay = false;
    int bench_frames_left = telemetry_bench ? 240 : -1;
    if (telemetry_bench) {
        start_run("endless", {"phantom"}, NetRole::Solo);
        if (world) {
            world->apply_upgrade("spread");
            world->apply_upgrade("rapid");
            world->apply_upgrade("pierce");
            world->apply_upgrade("lightning");
            world->apply_upgrade("ricochet");
            world->apply_upgrade("homing");
            for (int i = 0; i < 35; ++i) {
                world->spawn_enemy(nd::EnemyKind::Drone);
            }
            world->spawn_boss(0, 5);
        }
    }
    float total_t = 0.0f;
    float shake = 0.0f;
    float hitstop = 0.0f;
    float fps_smooth = 60.0f;
    float gpu_ms_smooth = 0.5f;
    std::mt19937 rng(std::random_device{}());

    using Clock = std::chrono::steady_clock;
    auto prev_time = Clock::now();
    nd::Vec2 logical_mouse{600.0f, 400.0f};

    while (running) {
        const auto frame_start = Clock::now();
        float dt = std::chrono::duration<float>(frame_start - prev_time).count();
        prev_time = frame_start;
        dt = telemetry_bench ? (1.0f / 60.0f) : std::clamp(dt, 0.0001f, 0.05f);
        total_t += dt;
        fps_smooth = nd::lerp(fps_smooth, 1.0f / std::max(0.0001f, dt), 0.1f);

        const auto t_ev0 = Clock::now();
        input.begin_frame();
        int win_w = nd::kScreenW, win_h = nd::kScreenH;
        renderer.window_size(win_w, win_h);
        const nd::Rect vp = renderer.compute_letterbox_viewport(win_w, win_h);

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                running = false;
                break;
            }
            if (ev.type == SDL_KEYDOWN) {
                if (ev.key.keysym.sym == SDLK_F11) {
                    renderer.toggle_fullscreen();
                    continue;
                }
                if (ev.key.keysym.sym == SDLK_F10) {
                    audio.toggle_mute();
                    continue;
                }
                if (ev.key.keysym.sym == SDLK_F3) {
                    show_telemetry_overlay = !show_telemetry_overlay;
                    continue;
                }
            }

            input.process_event(ev, static_cast<float>(win_w), static_cast<float>(win_h), vp);
            if (ev.type == SDL_MOUSEMOTION || ev.type == SDL_MOUSEBUTTONDOWN || ev.type == SDL_MOUSEBUTTONUP) {
                int mx = (ev.type == SDL_MOUSEMOTION) ? ev.motion.x : ev.button.x;
                int my = (ev.type == SDL_MOUSEMOTION) ? ev.motion.y : ev.button.y;
                logical_mouse = renderer.map_window_pos(nd::Vec2{static_cast<float>(mx), static_cast<float>(my)});
            }

            if (overlay == OverlayState::Settings) {
                auto act = ui.handle_settings_event(ev, save, logical_mouse);
                if (act.kind == nd::ui::UIActionKind::SaveDirty) apply_save_settings();
                else if (act.kind == nd::ui::UIActionKind::CloseOverlay) { apply_save_settings(); overlay = OverlayState::None; }
                continue;
            }
            if (overlay == OverlayState::Armory) {
                auto act = ui.handle_armory_event(ev, save, logical_mouse);
                if (act.kind == nd::ui::UIActionKind::BuyMetaUpgrade) save.save();
                else if (act.kind == nd::ui::UIActionKind::CloseOverlay) overlay = OverlayState::None;
                continue;
            }
            if (overlay == OverlayState::Codex) {
                if (ui.handle_codex_event(ev, logical_mouse).kind == nd::ui::UIActionKind::CloseOverlay) {
                    overlay = OverlayState::None;
                }
                continue;
            }

            if (state == AppState::Menu) {
                auto act = ui.handle_menu_event(ev, save, logical_mouse);
                if (act.kind == nd::ui::UIActionKind::ModeChanged ||
                    act.kind == nd::ui::UIActionKind::ShipChanged ||
                    act.kind == nd::ui::UIActionKind::ThemeChanged) {
                    save.save();
                } else if (act.kind == nd::ui::UIActionKind::Launch) {
                    start_run(save.selected_mode, {save.selected_ship}, NetRole::Solo);
                } else if (act.kind == nd::ui::UIActionKind::OpenLobby) {
                    state = AppState::Lobby;
                    ui.lobby_state().p1_ship = save.selected_ship;
                    if (!scanner) scanner = std::make_unique<nd::net::RoomScanner>();
                } else if (act.kind == nd::ui::UIActionKind::OpenArmory) {
                    overlay = OverlayState::Armory;
                } else if (act.kind == nd::ui::UIActionKind::OpenCodex) {
                    overlay = OverlayState::Codex;
                } else if (act.kind == nd::ui::UIActionKind::OpenSettings) {
                    overlay = OverlayState::Settings;
                }
            } else if (state == AppState::Lobby) {
                auto act = ui.handle_lobby_event(ev, discovered_rooms, logical_mouse);
                auto& ls = ui.lobby_state();
                if (act.kind == nd::ui::UIActionKind::LobbyBack) {
                    cleanup_net();
                    state = AppState::Menu;
                } else if (act.kind == nd::ui::UIActionKind::LobbyStartLocal2P) {
                    cleanup_net();
                    start_run(ls.mode, {ls.p1_ship, ls.p2_ship}, NetRole::Local2P);
                } else if (act.kind == nd::ui::UIActionKind::LobbyStartAiAlly) {
                    cleanup_net();
                    start_run(ls.mode, {ls.p1_ship, ls.p2_ship}, NetRole::AiAlly);
                } else if (act.kind == nd::ui::UIActionKind::LobbyHostToggle) {
                    if (ls.hosting) {
                        cleanup_net();
                        scanner = std::make_unique<nd::net::RoomScanner>();
                        ls.status = "Hosting stopped";
                    } else {
                        p2p_host = std::make_unique<nd::net::P2PHost>(nd::net::kDefaultGamePort, ls.mode, ls.p1_ship);
                        broadcaster = std::make_unique<nd::net::RoomBroadcaster>(ls.room_name, ls.mode, ls.p1_ship, p2p_host->port());
                        ls.hosting = true;
                        ls.status = "Hosting on UDP port " + std::to_string(p2p_host->port()) + " - waiting for P2...";
                    }
                } else if (act.kind == nd::ui::UIActionKind::LobbyJoinRoom ||
                           act.kind == nd::ui::UIActionKind::LobbyJoinDirect) {
                    const uint16_t jport = (act.index > 0) ? static_cast<uint16_t>(act.index) : nd::net::kDefaultGamePort;
                    p2p_client = std::make_unique<nd::net::P2PClient>(act.arg, jport, ls.p2_ship, "PLAYER 2");
                    ls.status = "Connecting to " + act.arg + ":" + std::to_string(jport) + "...";
                } else if (act.kind == nd::ui::UIActionKind::LobbyStartP2P && p2p_host && p2p_host->is_connected()) {
                    p2p_host->send_start(ls.mode, ls.p1_ship);
                    start_run(ls.mode, {ls.p1_ship, p2p_host->client_ship()}, NetRole::P2PHost);
                }
            } else if (state == AppState::Play) {
                if (ev.type == SDL_KEYDOWN) {
                    if (ev.key.keysym.sym == SDLK_ESCAPE) state = AppState::Pause;
                    else if (ev.key.keysym.sym == SDLK_TAB) state = AppState::Build;
                } else if (ev.type == SDL_CONTROLLERBUTTONDOWN && ev.cbutton.button == SDL_CONTROLLER_BUTTON_START) {
                    state = AppState::Pause;
                }
            } else if (state == AppState::Upgrade && world) {
                auto hv = build_hud_view(*world);
                auto act = ui.handle_upgrade_event(ev, hv, logical_mouse);
                if (act.kind == nd::ui::UIActionKind::PickUpgrade0 ||
                    act.kind == nd::ui::UIActionKind::PickUpgrade1 ||
                    act.kind == nd::ui::UIActionKind::PickUpgrade2) {
                    world->apply_upgrade(act.arg);
                    state = AppState::Play;
                }
            } else if (state == AppState::Pause) {
                auto act = ui.handle_pause_event(ev, logical_mouse);
                if (act.kind == nd::ui::UIActionKind::Resume) state = AppState::Play;
                else if (act.kind == nd::ui::UIActionKind::OpenBuildTree) state = AppState::Build;
                else if (act.kind == nd::ui::UIActionKind::OpenSettings) overlay = OverlayState::Settings;
                else if (act.kind == nd::ui::UIActionKind::Restart && world) {
                    start_run(world->mode_id, {world->ship_id}, net_role);
                } else if (act.kind == nd::ui::UIActionKind::QuitToMenu) {
                    cleanup_net();
                    world.reset();
                    audio.set_music_state(nd::MusicState::Menu);
                    state = AppState::Menu;
                }
            } else if (state == AppState::Build) {
                if (ui.handle_build_tree_event(ev, logical_mouse).kind == nd::ui::UIActionKind::CloseOverlay) {
                    state = AppState::Play;
                }
            } else if (state == AppState::GameOver && world) {
                auto act = ui.handle_gameover_event(ev, logical_mouse);
                if (act.kind == nd::ui::UIActionKind::Retry) {
                    start_run(world->mode_id, {world->ship_id}, net_role);
                } else if (act.kind == nd::ui::UIActionKind::QuitToMenu) {
                    cleanup_net();
                    world.reset();
                    audio.set_music_state(nd::MusicState::Menu);
                    state = AppState::Menu;
                }
            }
        }

        input.update();
        ui.set_gamepad_info(input.controller_count() > 0, input.controller_name(0),
                            input.resolved_gamepad_family(save.prompt_style, 0));
        ui.update(dt);
        audio.update(dt);

        // Lobby network polling
        if (state == AppState::Lobby) {
            if (scanner) discovered_rooms = scanner->poll();
            if (broadcaster) broadcaster->update(dt);
            if (p2p_host) {
                nd::net::ClientInput dummy_in;
                const bool conn = p2p_host->poll(dt, dummy_in);
                ui.lobby_state().client_connected = conn;
                if (conn) {
                    ui.lobby_state().status = "P2 connected (" + p2p_host->client_name() + ") - Ready!";
                    if (broadcaster) broadcaster->set_state(ui.lobby_state().room_name, ui.lobby_state().mode, ui.lobby_state().p1_ship, 2);
                }
            }
            if (p2p_client) {
                std::vector<uint8_t> snap;
                p2p_client->poll(dt, snap);
                if (p2p_client->is_started()) {
                    start_run(p2p_client->mode(), {p2p_client->host_ship(), ui.lobby_state().p2_ship}, NetRole::P2PClient);
                }
            }
        }

        // Simulation update
        const float events_ms = std::chrono::duration<float, std::milli>(Clock::now() - t_ev0).count();
        const auto t_sim0 = Clock::now();
        float sim_ms = 0.0f;
        float vfx_update_ms = 0.0f;

        if (state == AppState::Menu || state == AppState::Lobby) {
            const auto t_vfx0 = Clock::now();
            vfx.update(dt, {35.0f, -15.0f});
            vfx_update_ms = std::chrono::duration<float, std::milli>(Clock::now() - t_vfx0).count();
        } else if (state == AppState::Play && world) {
            if (hitstop > 0.0f) {
                hitstop = std::max(0.0f, hitstop - dt);
            } else if (net_role == NetRole::P2PClient && p2p_client) {
                auto p_in = input.get_player_input(0, save.auto_fire, save.aim_assist);
                p2p_client->send_input(p_in.move_vec.x, p_in.move_vec.y, p_in.aim_pos.x, p_in.aim_pos.y,
                                       p_in.fire_held, p_in.dash_pressed, p_in.emp_pressed, ui.lobby_state().p2_ship);
                std::vector<uint8_t> snap;
                if (p2p_client->poll(dt, snap)) {
                    world->apply_snapshot(snap);
                }
                sim_ms = std::chrono::duration<float, std::milli>(Clock::now() - t_sim0).count();
                const auto t_vfx0 = Clock::now();
                vfx.update(dt, world->players.empty() ? nd::Vec2{} : world->players[0].vel);
                vfx_update_ms = std::chrono::duration<float, std::milli>(Clock::now() - t_vfx0).count();
            } else {
                nd::PlayerInput p1_in{};
                if (telemetry_bench) {
                    p1_in.move_vec = {std::cos(total_t * 2.0f), std::sin(total_t * 2.0f)};
                    p1_in.aim_pos = {600.0f + 220.0f * std::cos(total_t * 3.0f),
                                     400.0f + 160.0f * std::sin(total_t * 3.0f)};
                    p1_in.has_aim_pos = true;
                    p1_in.fire_held = true;
                } else {
                    p1_in = input.get_player_input(0, save.auto_fire, save.aim_assist);
                }
                if (net_role == NetRole::Solo) {
                    world->update(dt, p1_in);
                } else {
                    nd::PlayerInput p2_in{};
                    if (net_role == NetRole::Local2P) {
                        p2_in = input.get_player_input(1, save.auto_fire, save.aim_assist);
                    } else if (net_role == NetRole::AiAlly) {
                        p2_in = compute_ai_wingman_input(*world);
                    } else if (net_role == NetRole::P2PHost && p2p_host) {
                        nd::net::ClientInput net_in;
                        if (p2p_host->poll(dt, net_in)) {
                            p2_in.move_vec = {net_in.mv_x, net_in.mv_y};
                            p2_in.aim_pos = {net_in.aim_x, net_in.aim_y};
                            p2_in.has_aim_pos = true;
                            p2_in.fire_held = net_in.fire_held;
                            p2_in.dash_pressed = net_in.dash_pressed;
                            p2_in.emp_pressed = net_in.emp_pressed;
                        }
                    }
                    const nd::PlayerInput inputs[2] = {p1_in, p2_in};
                    world->update_multi(dt, inputs);
                    if (net_role == NetRole::P2PHost && p2p_host && p2p_host->is_connected()) {
                        auto snap = world->export_snapshot();
                        p2p_host->send_snapshot(snap, dt, false);
                    }
                }
                sim_ms = std::chrono::duration<float, std::milli>(Clock::now() - t_sim0).count();
                auto [add_shake, add_hit] = world->consume_feedback();
                if (save.screen_shake) shake = std::min(16.0f, shake + add_shake);
                hitstop = std::max(hitstop, add_hit);
                const auto t_vfx0 = Clock::now();
                vfx.update(dt * world->time_scale, world->players.empty() ? nd::Vec2{} : world->players[0].vel);
                vfx_update_ms = std::chrono::duration<float, std::milli>(Clock::now() - t_vfx0).count();
                audio.set_music_state(world->boss.has_value() ? nd::MusicState::Boss : nd::MusicState::Play);

                if (world->pending_upgrade) {
                    if (telemetry_bench && !world->upgrade_choices.empty()) {
                        world->apply_upgrade(world->upgrade_choices[0].id);
                    } else {
                        state = AppState::Upgrade;
                    }
                } else if (world->game_over && !telemetry_bench) {
                    is_new_high = world->score > save.get_high_score(world->mode_id);
                    newly_unlocked = world->unlocked_achievements;
                    save.record_run(world->mode_id, world->score, world->wave, world->kills,
                                    world->shards_earned, newly_unlocked, true);
                    audio.set_music_state(nd::MusicState::GameOver);
                    state = AppState::GameOver;
                }
            }
        }

        shake = std::max(0.0f, shake - dt * 28.0f);
        float sx = 0.0f, sy = 0.0f;
        if (shake > 0.1f) {
            std::uniform_real_distribution<float> dist(-shake, shake);
            sx = dist(rng);
            sy = dist(rng);
        }

        // Render
        if (!capture_dir.empty()) {
            overlay = OverlayState::None;
            if (capture_step == 0) {
                state = AppState::Menu;
                renderer.request_screenshot(capture_dir + "/01_menu.png");
            } else if (capture_step == 1) {
                state = AppState::Menu;
                overlay = OverlayState::Armory;
                renderer.request_screenshot(capture_dir + "/05_armory.png");
            } else if (capture_step == 2) {
                state = AppState::Menu;
                overlay = OverlayState::Codex;
                renderer.request_screenshot(capture_dir + "/06_codex.png");
            } else if (capture_step == 3) {
                state = AppState::Menu;
                overlay = OverlayState::Settings;
                renderer.request_screenshot(capture_dir + "/07_settings.png");
            } else if (capture_step == 4) {
                state = AppState::Lobby;
                if (discovered_rooms.empty()) {
                    discovered_rooms.push_back({"demo-1", "NEON-HOST-01", "192.168.1.42", 37021, "coop", "interceptor", 1, 2, 0.2f});
                }
                renderer.request_screenshot(capture_dir + "/08_lobby.png");
            } else if (capture_step == 5) {
                start_run("endless", {"phantom"}, NetRole::Solo);
                if (world) {
                    world->apply_upgrade("spread");
                    world->apply_upgrade("rapid");
                    world->apply_upgrade("pierce");
                    world->apply_upgrade("ricochet");
                    world->apply_upgrade("lightning");
                    vfx.reset();
                    for (int k = 0; k < 6; ++k) world->spawn_enemy(nd::EnemyKind::Drone);
                    world->spawn_enemy(nd::EnemyKind::Sniper);
                    for (int f = 0; f < 18; ++f) {
                        nd::PlayerInput pin{};
                        pin.move_vec = {0.7f, -0.3f};
                        pin.aim_pos = {900.0f, 350.0f};
                        pin.has_aim_pos = true;
                        pin.fire_held = true;
                        world->update(1.0f / 60.0f, pin);
                        vfx.update(1.0f / 60.0f, world->players[0].vel);
                    }
                }
                renderer.request_screenshot(capture_dir + "/02_play_hud.png");
            } else if (capture_step == 6) {
                if (world) {
                    world->upgrade_choices.clear();
                    for (const auto& def : nd::upgrades()) {
                        if (def.id == "spread" || def.id == "lightning" || def.id == "shield") {
                            world->upgrade_choices.push_back(def);
                        }
                    }
                    if (world->upgrade_choices.empty()) {
                        for (size_t i = 0; i < std::min<size_t>(3, nd::upgrades().size()); ++i) {
                            world->upgrade_choices.push_back(nd::upgrades()[i]);
                        }
                    }
                    world->pending_upgrade = true;
                }
                state = AppState::Upgrade;
                renderer.request_screenshot(capture_dir + "/03_upgrade.png");
            } else if (capture_step == 7) {
                state = AppState::Build;
                renderer.request_screenshot(capture_dir + "/04_build_tree.png");
            } else if (capture_step == 8) {
                state = AppState::Pause;
                renderer.request_screenshot(capture_dir + "/09_pause.png");
            } else if (capture_step == 9) {
                if (world) {
                    world->score = 14850;
                    world->wave = 7;
                    world->kills = 142;
                    world->shards_earned = 64;
                }
                is_new_high = true;
                newly_unlocked = {"first_blood"};
                state = AppState::GameOver;
                renderer.request_screenshot(capture_dir + "/10_gameover.png");
            }
        }
        const auto& theme = nd::get_theme(save.selected_theme);
        const auto t_bg0 = Clock::now();
        renderer.begin_frame(theme.void_col);
        vfx.draw_background(renderer, theme, sx, sy, total_t);
        const float render_bg_ms = std::chrono::duration<float, std::milli>(Clock::now() - t_bg0).count();

        float render_world_ms = 0.0f;
        const auto t_ui0 = Clock::now();
        if (state == AppState::Menu) {
            ui.draw_menu(renderer, save, theme, logical_mouse);
        } else if (state == AppState::Lobby) {
            ui.draw_lobby(renderer, save, theme, discovered_rooms, logical_mouse);
        } else if (world) {
            const auto t_w0 = Clock::now();
            world->draw(renderer, sx, sy);
            vfx.draw_world_fx(renderer, sx, sy);
            vfx.draw_foreground_fx(renderer, sx, sy, save.scanlines);
            if (world->damage_vignette > 0.01f) {
                vfx.draw_damage_vignette(renderer, world->damage_vignette, theme.danger);
            }
            if (!world->players.empty() && state == AppState::Play) {
                const auto& p1 = world->players[0];
                vfx.draw_reticle(renderer, p1.aim_pos, p1.color, 14.0f, p1.aim_locking, p1.auto_fire, p1.is_gamepad);
            }
            render_world_ms = std::chrono::duration<float, std::milli>(Clock::now() - t_w0).count();

            const auto hv = build_hud_view(*world);
            ui.draw_hud(renderer, hv, &save, theme, save.auto_fire, fps_smooth, gpu_ms_smooth, "OpenGL 3.3");

            if (state == AppState::Upgrade) ui.draw_upgrade_modal(renderer, hv, theme, logical_mouse);
            else if (state == AppState::Pause) ui.draw_pause(renderer, save, theme, logical_mouse);
            else if (state == AppState::Build) ui.draw_build_tree(renderer, hv, theme, logical_mouse);
            else if (state == AppState::GameOver) ui.draw_gameover(renderer, hv, save, theme, is_new_high, newly_unlocked, logical_mouse);
        }

        if (overlay == OverlayState::Settings) ui.draw_settings(renderer, save, theme, logical_mouse);
        else if (overlay == OverlayState::Armory) ui.draw_armory(renderer, save, theme, logical_mouse);
        else if (overlay == OverlayState::Codex) ui.draw_codex(renderer, theme, logical_mouse);

        if (show_telemetry_overlay) {
            ui.draw_telemetry_overlay(renderer, telemetry.latest_hud_summary(), theme);
        }
        const float render_ui_ms = std::chrono::duration<float, std::milli>(Clock::now() - t_ui0).count() - render_world_ms;

        renderer.end_frame();
        if (!capture_dir.empty()) {
            ++capture_step;
            if (capture_step >= 10) {
                running = false;
            }
        }
        const float frame_ms = std::chrono::duration<float, std::milli>(Clock::now() - frame_start).count();
        gpu_ms_smooth = nd::lerp(gpu_ms_smooth, frame_ms, 0.1f);

        const auto& rstats = renderer.last_frame_stats();
        nd::FrameSample sample{};
        sample.frame_ms = frame_ms;
        sample.events_ms = events_ms;
        sample.sim_ms = sim_ms;
        sample.vfx_update_ms = vfx_update_ms;
        sample.render_bg_ms = render_bg_ms;
        sample.render_world_ms = render_world_ms;
        sample.render_ui_ms = std::max(0.0f, render_ui_ms);
        sample.gl_flush_ms = rstats.flush_ms;
        sample.gl_bloom_ms = rstats.bloom_ms;
        sample.gl_swap_ms = rstats.swap_ms;
        sample.draw_calls = rstats.draw_calls;
        sample.vertices = rstats.vertices_submitted;
        if (world) {
            sample.enemies = static_cast<uint32_t>(world->enemies.size());
            sample.bullets = static_cast<uint32_t>(world->bullets.size() + world->enemy_bullets.size());
            sample.missiles = static_cast<uint32_t>(world->missiles.size());
            sample.wave = world->wave;
            sample.level = world->level;
        }
        sample.fps = (frame_ms > 0.001f) ? (1000.0f / frame_ms) : fps_smooth;
        telemetry.record_frame(sample);

        if (telemetry_bench && --bench_frames_left <= 0) {
            running = false;
        }

        if (!telemetry_bench && save.fps_cap > 0 && !save.vsync) {
            const auto target_dur = std::chrono::duration<double>(1.0 / static_cast<double>(save.fps_cap));
            while (Clock::now() - frame_start < target_dur) {
                SDL_Delay(0);
            }
        }
    }

    if (telemetry_bench) {
        telemetry.flush_summary();
        std::cout << telemetry.build_summary_report() << std::endl;
    }

    cleanup_net();
    telemetry.shutdown();
    if (!telemetry_bench) save.save();
    ui.shutdown(&renderer);
    prompts.unload();
    audio.shutdown();
    input.shutdown();
    renderer.shutdown();
    SDL_Quit();
    return 0;
}
