#include <catch2/catch_test_macros.hpp>

#include "audio/SynthEngine.hpp"
#include "core/Config.hpp"
#include "core/Math.hpp"
#include "core/SaveData.hpp"
#include "core/Telemetry.hpp"
#include "game/CombatWorld.hpp"
#include "game/SectorGauntlet.hpp"
#include "gfx/RendererGL.hpp"
#include "gfx/VFXSystem.hpp"
#include "gfx/WarpGrid.hpp"
#include "input/InputManager.hpp"
#include "input/PromptAtlas.hpp"
#include "net/LanDiscovery.hpp"
#include "net/P2PNet.hpp"
#include "net/UdpSocket.hpp"
#include "ui/FontAtlas.hpp"
#include "ui/NeonUI.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

namespace {

struct TempDir {
    std::filesystem::path path;
    explicit TempDir(const char* name) {
        path = std::filesystem::temp_directory_path() / name;
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
        std::filesystem::create_directories(path, ec);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

SDL_Event make_mouse_click(float x, float y) {
    SDL_Event ev{};
    ev.type = SDL_MOUSEBUTTONDOWN;
    ev.button.button = SDL_BUTTON_LEFT;
    ev.button.x = static_cast<Sint32>(x);
    ev.button.y = static_cast<Sint32>(y);
    return ev;
}

SDL_Event make_key_down(SDL_Keycode sym) {
    SDL_Event ev{};
    ev.type = SDL_KEYDOWN;
    ev.key.keysym.sym = sym;
    return ev;
}

} // namespace

// ===========================================================================
// 1. Config & SaveData
// ===========================================================================

TEST_CASE("Config constants and tables match specification", "[core]") {
    REQUIRE(nd::kScreenW == 1200);
    REQUIRE(nd::kScreenH == 800);
    REQUIRE(nd::kTargetFps == 60);

    REQUIRE(nd::themes().size() == 4);
    REQUIRE(nd::ships().size() == 3);
    REQUIRE(nd::upgrades().size() == 10);
    REQUIRE(nd::synergies().size() == 5);
    REQUIRE(nd::meta_upgrades().size() == 5);
    REQUIRE(nd::achievements().size() == 8);
    REQUIRE(nd::modes().size() == 6);
    REQUIRE(nd::quality_presets().size() == 4);

    REQUIRE(nd::get_theme("cyber").id == "cyber");
    REQUIRE(nd::get_ship("phantom").id == "phantom");
    REQUIRE(nd::get_mode("gauntlet").id == "gauntlet");
    REQUIRE(nd::get_quality_preset("ultra").id == "ultra");
    REQUIRE(nd::find_upgrade("lightning") != nullptr);
    REQUIRE(nd::find_synergy("arc_railgun") != nullptr);
}

TEST_CASE("SaveData meta upgrades, achievements, JSON roundtrip, and legacy fallback", "[core]") {
    TempDir tmp("neon_drift_test_save");
    const auto save_path = tmp.path / "save.json";
    const auto legacy_path = tmp.path / "legacy_hi";

    // Legacy fallback
    {
        std::ofstream ofs(legacy_path);
        ofs << "4321\n";
    }
    nd::SaveData loaded = nd::SaveData::load(save_path, legacy_path);
    REQUIRE(loaded.get_high_score("arcade") == 4321);

    // Meta upgrades & achievements
    loaded.shards = 500;
    REQUIRE(loaded.buy_meta_upgrade("hull_plating", false));
    REQUIRE(loaded.get_meta_rank("hull_plating") == 1);
    REQUIRE(loaded.shards < 500);
    REQUIRE(loaded.unlock_achievement("first_blood"));
    REQUIRE_FALSE(loaded.unlock_achievement("first_blood"));

    loaded.selected_ship = "phantom";
    loaded.selected_theme = "synth";
    loaded.selected_mode = "boss_rush";
    loaded.sfx_vol = 0.42f;
    loaded.music_vol = 0.33f;
    loaded.scanlines = false;
    loaded.auto_fire = true;
    loaded.record_run("boss_rush", 9999, 18, 250, 40, {"boss_slayer"}, false);
    REQUIRE(loaded.save(save_path));

    nd::SaveData reloaded = nd::SaveData::load(save_path, legacy_path);
    REQUIRE(reloaded.selected_ship == "phantom");
    REQUIRE(reloaded.selected_theme == "synth");
    REQUIRE(reloaded.selected_mode == "boss_rush");
    REQUIRE(reloaded.get_meta_rank("hull_plating") == 1);
    REQUIRE(reloaded.has_achievement("first_blood"));
    REQUIRE(reloaded.has_achievement("boss_slayer"));
    REQUIRE(reloaded.get_high_score("boss_rush") == 9999);
    REQUIRE(reloaded.get_best_wave("boss_rush") == 18);
    REQUIRE(reloaded.career_kills == 250);
    REQUIRE(reloaded.auto_fire == true);
    REQUIRE(reloaded.scanlines == false);

    // Corrupt JSON resilience
    {
        std::ofstream ofs(save_path);
        ofs << "{corrupt json";
    }
    nd::SaveData fallback = nd::SaveData::load(save_path, legacy_path);
    REQUIRE(fallback.selected_ship == "interceptor");
}

// ===========================================================================
// 2. Input & PromptAtlas
// ===========================================================================

TEST_CASE("InputManager controller family detection and radial deadzone", "[input]") {
    REQUIRE(nd::detect_controller_family("DualSense Wireless Controller", "") == "playstation");
    REQUIRE(nd::detect_controller_family("Generic Pad", "030000004c050000c405000000010000") == "playstation");
    REQUIRE(nd::detect_controller_family("Xbox Series X Controller", "") == "xbox");
    REQUIRE(nd::detect_controller_family("Generic Pad", "030000005e040000ea02000000000000") == "xbox");

    const nd::Vec2 dz_zero = nd::apply_radial_deadzone(0.05f, 0.05f, 0.2f);
    REQUIRE(dz_zero.x == 0.0f);
    REQUIRE(dz_zero.y == 0.0f);

    const nd::Vec2 dz_active = nd::apply_radial_deadzone(1.0f, 0.0f, 0.2f);
    REQUIRE(dz_active.x > 0.9f);
    REQUIRE(dz_active.y == 0.0f);
}

TEST_CASE("PromptAtlas loads all 44 PNG icons headlessly", "[input]") {
    nd::PromptAtlas atlas;
    REQUIRE(atlas.load_all({}, false));
    REQUIRE(atlas.loaded_file_count() == 44);
    REQUIRE(atlas.has_icon("xbox", "a"));
    REQUIRE(atlas.has_icon("playstation", "a"));
    REQUIRE(atlas.has_icon("keyboard", "enter"));

    auto xbox_a = atlas.get_icon("xbox", "a");
    REQUIRE(xbox_a.has_value());
    REQUIRE(xbox_a->width == 128);
    REQUIRE(xbox_a->height == 128);

    auto kb_enter = atlas.get_icon("keyboard", "enter");
    REQUIRE(kb_enter.has_value());
    REQUIRE(kb_enter->valid());
    REQUIRE(kb_enter->scaled_width(24) >= 24);
}

// ===========================================================================
// 3. SynthEngine
// ===========================================================================

TEST_CASE("SynthEngine SFX, music states, volume clamp, and mute", "[audio]") {
    nd::SynthEngine engine(0.7f, 0.4f);
    REQUIRE(engine.sfx_count() == 30);

    engine.play(nd::SfxId::Shoot);
    engine.play("explode_big");
    engine.set_music_state(nd::MusicState::Menu);
    engine.update(1.0f / 60.0f);
    engine.set_music_state("boss");
    engine.update(1.0f / 60.0f);

    engine.set_volumes(1.5f, -0.5f);
    REQUIRE(engine.toggle_mute() == true);
    REQUIRE(engine.is_muted() == true);
    REQUIRE(engine.toggle_mute() == false);
    engine.stop_music();
}

// ===========================================================================
// 4. RendererGL (headless), WarpGrid, VFXSystem
// ===========================================================================

TEST_CASE("RendererGL headless stub, WarpGrid, and VFXSystem lifecycle", "[gfx]") {
    nd::gfx::RendererGL renderer;
    nd::gfx::RendererOptions opts;
    opts.init_gl = false;
    REQUIRE(renderer.init(opts));
    REQUIRE(renderer.is_initialized());
    REQUIRE_FALSE(renderer.is_gl_active());

    const auto& theme = nd::get_theme("cyber");
    nd::gfx::VFXSystem vfx(nd::kScreenW, nd::kScreenH, "high");
    vfx.burst({600.0f, 400.0f}, theme.primary, 40, {70.0f, 300.0f}, {2.0f, 5.0f}, true);
    vfx.spark({300.0f, 300.0f}, {100.0f, -50.0f}, theme.accent, 10);
    vfx.ring({600.0f, 400.0f}, theme.secondary, 180.0f, 0.4f);
    const nd::Vec2 poly[3] = {{600.0f, 400.0f}, {580.0f, 410.0f}, {580.0f, 390.0f}};
    vfx.afterimage(poly, theme.primary);
    vfx.lightning({200.0f, 200.0f}, {500.0f, 350.0f});
    vfx.floating_text({600.0f, 380.0f}, "OVERDRIVE!", theme.accent);
    vfx.grid_impulse({600.0f, 400.0f}, 25.0f, 160.0f);
    vfx.trigger_death_explosion({600.0f, 400.0f}, theme.primary, poly);

    const nd::gfx::OffscreenThreat threats[1] = {{{-50.0f, 400.0f}, theme.danger, "sniper"}};

    for (int i = 0; i < 60; ++i) {
        renderer.begin_frame(theme.void_col);
        vfx.update(1.0f / 60.0f, {120.0f, -40.0f});
        vfx.draw_background(renderer, theme, 0.0f, 0.0f, static_cast<float>(i) / 60.0f);
        vfx.draw_world_fx(renderer, 0.0f, 0.0f);
        vfx.draw_foreground_fx(renderer, 0.0f, 0.0f, true);
        vfx.draw_reticle(renderer, {700.0f, 350.0f}, theme.primary, 14.0f, true, true, false);
        vfx.draw_offscreen_indicators(renderer, threats, theme);
        vfx.draw_damage_vignette(renderer, 0.5f, theme.danger);
        renderer.end_frame();
    }
    vfx.reset();
    renderer.shutdown();
}

// ===========================================================================
// 5. FontAtlas & NeonUI State Transitions
// ===========================================================================

TEST_CASE("FontAtlas metrics and NeonUI all-screen headless render + transitions", "[ui]") {
    nd::gfx::RendererGL renderer;
    nd::gfx::RendererOptions opts;
    opts.init_gl = false;
    REQUIRE(renderer.init(opts));

    nd::PromptAtlas prompts;
    prompts.load_all({}, false);
    nd::SynthEngine audio(0.0f, 0.0f, true);

    nd::ui::NeonUI ui;
    ui.init(&renderer, &prompts, &audio);
    REQUIRE(ui.font().is_initialized());
    REQUIRE(ui.font().measure_text("NEON DRIFT", 24.0f).x > 0.0f);
    REQUIRE(ui.font().wrap_text("HYPER ARCADE TWIN STICK", 16.0f, 120.0f).size() >= 2);

    nd::SaveData save;
    const auto& theme = nd::get_theme("cyber");
    nd::ui::HudView hud;
    hud.score = 12345;
    hud.wave = 5;
    hud.has_boss = true;
    hud.boss_name = "HEXA-OVERLORD";
    hud.boss_hp = 250.0f;
    hud.boss_max_hp = 500.0f;
    hud.banner_text = "WAVE 5";
    hud.banner_timer = 1.5f;
    hud.upgrade_choices = {"spread", "rapid", "pierce"};
    hud.upgrades = {{"spread", 2}, {"rapid", 1}};
    hud.synergies = {"storm_prism"};
    hud.powerup_timers = {{"overdrive", 4.5f}};
    hud.p2 = nd::ui::HudView::PlayerStrip{};

    const std::vector<nd::net::DiscoveredRoom> rooms = {
        {"abcd1234", "ALPHA ROOM", "127.0.0.1", 37021, "coop", "interceptor", 1, 2, 0.1f}
    };

    ui.update(1.0f / 60.0f);
    renderer.begin_frame(theme.void_col);
    ui.draw_menu(renderer, save, theme, {300.0f, 670.0f});
    ui.draw_lobby(renderer, save, theme, rooms, {150.0f, 250.0f});
    ui.draw_hud(renderer, hud, &save, theme, true, 120.0f, 0.42f, "OpenGL 3.3");
    ui.draw_upgrade_modal(renderer, hud, theme, {600.0f, 350.0f});
    ui.draw_build_tree(renderer, hud, theme, {600.0f, 690.0f});
    ui.draw_armory(renderer, save, theme, {500.0f, 160.0f});
    ui.draw_codex(renderer, theme, {600.0f, 690.0f});
    ui.draw_pause(renderer, save, theme, {600.0f, 300.0f});
    ui.draw_settings(renderer, save, theme, {450.0f, 260.0f});
    ui.draw_gameover(renderer, hud, save, theme, true, {"first_blood"}, {420.0f, 590.0f});
    renderer.end_frame();

    // Event transitions
    REQUIRE(ui.handle_menu_event(make_mouse_click(260.0f, 670.0f), save, {260.0f, 670.0f}).kind == nd::ui::UIActionKind::Launch);
    REQUIRE(ui.handle_menu_event(make_mouse_click(490.0f, 670.0f), save, {490.0f, 670.0f}).kind == nd::ui::UIActionKind::OpenLobby);
    REQUIRE(ui.handle_upgrade_event(make_key_down(SDLK_2), hud, {0.0f, 0.0f}).kind == nd::ui::UIActionKind::PickUpgrade1);
    REQUIRE(ui.handle_pause_event(make_key_down(SDLK_ESCAPE), {0.0f, 0.0f}).kind == nd::ui::UIActionKind::Resume);
    REQUIRE(ui.handle_gameover_event(make_key_down(SDLK_RETURN), {0.0f, 0.0f}).kind == nd::ui::UIActionKind::Retry);

    ui.shutdown(&renderer);
    renderer.shutdown();
}

// ===========================================================================
// 6. Binary P2P Netcode & LAN Discovery
// ===========================================================================

TEST_CASE("UdpSocket non-blocking loopback send and recv", "[net]") {
    nd::net::UdpSocket rx;
    REQUIRE(rx.open(true, false));
    REQUIRE(rx.bind(0));
    const uint16_t port = rx.bound_port();
    REQUIRE(port != 0);

    nd::net::UdpSocket tx;
    REQUIRE(tx.open(false, false));

    const uint8_t payload[4] = {0xDE, 0xAD, 0xBE, 0xEF};
    REQUIRE(tx.send_to(payload, sizeof(payload), "127.0.0.1", port));

    uint8_t buf[32]{};
    nd::net::UdpEndpoint sender;
    int got = 0;
    for (int i = 0; i < 20; ++i) {
        got = rx.recv_from(buf, sizeof(buf), sender);
        if (got > 0) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(got == 4);
    REQUIRE(buf[0] == 0xDE);
    REQUIRE(buf[3] == 0xEF);
    REQUIRE(sender.ip == "127.0.0.1");
}

TEST_CASE("LAN RoomBroadcaster and RoomScanner loopback discovery", "[net]") {
    constexpr uint16_t kTestDiscPort = 37120;
    nd::net::RoomScanner scanner(kTestDiscPort, 1.5f);
    REQUIRE(scanner.is_bound());

    nd::net::RoomBroadcaster broadcaster("TEST SECTOR", "coop", "phantom", 37121, kTestDiscPort, 2, 0.2f);
    broadcaster.broadcast_now();

    std::vector<nd::net::DiscoveredRoom> rooms;
    for (int i = 0; i < 20; ++i) {
        rooms = scanner.poll();
        if (!rooms.empty()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    REQUIRE(rooms.size() == 1);
    REQUIRE(rooms[0].name == "TEST SECTOR");
    REQUIRE(rooms[0].mode == "coop");
    REQUIRE(rooms[0].host_ship == "phantom");
    REQUIRE(rooms[0].port == 37121);
    REQUIRE(rooms[0].players == 1);
    REQUIRE(rooms[0].max_players == 2);

    broadcaster.set_state("TEST SECTOR", "versus", "titan", 2);
    broadcaster.broadcast_now();
    for (int i = 0; i < 20; ++i) {
        rooms = scanner.poll();
        if (!rooms.empty() && rooms[0].mode == "versus") break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(rooms.size() == 1);
    REQUIRE(rooms[0].mode == "versus");
    REQUIRE(rooms[0].host_ship == "titan");
    REQUIRE(rooms[0].players == 2);
}

TEST_CASE("P2PHost and P2PClient binary handshake, input, snapshot, and disconnect", "[net]") {
    nd::net::P2PHost host(0, "coop", "interceptor", 60.0f);
    REQUIRE(host.is_bound());
    const uint16_t port = host.port();
    REQUIRE(port != 0);

    nd::net::P2PClient client("127.0.0.1", port, "phantom", "WINGMAN");

    nd::net::ClientInput p2_in;
    std::vector<uint8_t> snap_rx;
    for (int i = 0; i < 30; ++i) {
        host.poll(0.016f, p2_in);
        client.poll(0.016f, snap_rx);
        if (host.is_connected() && client.is_connected()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(host.is_connected());
    REQUIRE(client.is_connected());
    REQUIRE(host.client_ship() == "phantom");
    REQUIRE(host.client_name() == "WINGMAN");
    REQUIRE(client.mode() == "coop");
    REQUIRE(client.host_ship() == "interceptor");

    host.send_start("coop", "interceptor");
    for (int i = 0; i < 20; ++i) {
        client.poll(0.016f, snap_rx);
        if (client.is_started()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(client.is_started());

    client.send_input(0.75f, -0.5f, 820.0f, 310.0f, true, true, false, "phantom");
    bool got_in = false;
    for (int i = 0; i < 20; ++i) {
        if (host.poll(0.016f, p2_in)) {
            got_in = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(got_in);
    REQUIRE(p2_in.mv_x == 0.75f);
    REQUIRE(p2_in.mv_y == -0.5f);
    REQUIRE(p2_in.aim_x == 820.0f);
    REQUIRE(p2_in.aim_y == 310.0f);
    REQUIRE(p2_in.fire_held == true);
    REQUIRE(p2_in.dash_pressed == true);
    REQUIRE(p2_in.emp_pressed == false);

    REQUIRE(host.poll(0.016f, p2_in));
    REQUIRE(p2_in.dash_pressed == false);

    const std::vector<uint8_t> fake_snap = {1, 2, 3, 4, 5, 6, 7, 8, 42};
    REQUIRE(host.send_snapshot(fake_snap, 0.0f, true));
    bool got_snap = false;
    for (int i = 0; i < 20; ++i) {
        if (client.poll(0.016f, snap_rx)) {
            got_snap = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(got_snap);
    REQUIRE(snap_rx == fake_snap);
    REQUIRE(client.latest_snapshot() == fake_snap);

    client.disconnect();
    for (int i = 0; i < 20; ++i) {
        host.poll(0.016f, p2_in);
        if (!host.is_connected()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE_FALSE(host.is_connected());
}

// ===========================================================================
// 7. CombatWorld, SectorGauntlet & Level 80+ Perf
// ===========================================================================

TEST_CASE("CombatWorld all modes and ships headless simulation", "[game]") {
    for (const auto& mode_id : nd::all_mode_order()) {
        for (const auto& ship_id : nd::ship_order()) {
            nd::CombatWorld world(mode_id, ship_id, "cyber", nullptr, nullptr, nullptr, "high");
            nd::PlayerInput inp{};
            inp.move_vec = {0.6f, -0.4f};
            inp.aim_pos = {850.0f, 350.0f};
            inp.has_aim_pos = true;
            inp.fire_held = true;

            for (int f = 0; f < 120; ++f) {
                inp.dash_pressed = (f == 20);
                inp.emp_pressed = (f == 40);
                world.update(1.0f / 60.0f, inp);
                if (world.pending_upgrade && !world.upgrade_choices.empty()) {
                    world.apply_upgrade(world.upgrade_choices[0].id);
                }
            }
            REQUIRE(std::isfinite(world.players[0].pos.x));
            REQUIRE(std::isfinite(world.players[0].pos.y));
            if (mode_id == "boss_rush") {
                REQUIRE(world.boss.has_value());
            }
            if (mode_id == "gauntlet") {
                REQUIRE(world.gauntlet != nullptr);
            }
        }
    }
}

TEST_CASE("CombatWorld synergies, Overclock, slow-mo death, and P2P snapshot roundtrip", "[game]") {
    nd::CombatWorld world("arcade", "interceptor", "cyber", nullptr, nullptr, nullptr, "high");
    for (int i = 0; i < 4; ++i) {
        REQUIRE(world.apply_upgrade("pierce"));
        REQUIRE(world.apply_upgrade("lightning"));
    }
    REQUIRE(world.has_synergy("arc_railgun"));
    for (const auto& u : nd::upgrades()) {
        for (int s = 0; s < u.max_stacks; ++s) {
            world.apply_upgrade(u.id);
        }
    }
    world.add_xp(10000); // Post-max triggers Overclock automatically
    REQUIRE(world.overclock_stacks >= 1);

    // Binary snapshot roundtrip
    const auto snap = world.export_snapshot();
    REQUIRE_FALSE(snap.empty());
    nd::CombatWorld client_world("coop", "interceptor", "cyber", nullptr, nullptr, nullptr, "high",
                                 {"interceptor", "phantom"}, 2);
    REQUIRE(client_world.apply_snapshot(snap));
    REQUIRE(client_world.score == world.score);
    REQUIRE(client_world.wave == world.wave);

    // Slow-mo death sequence
    world.players[0].shield = 0;
    world.players[0].lives = 1;
    world.players[0].invuln_t = 0.0f;
    world.spawn_enemy_bullet(world.players[0].pos, {0.0f, 0.0f}, {255, 72, 42}, 10.0f);
    world.update(1.0f / 60.0f, {});
    REQUIRE(world.dying);
    REQUIRE(world.time_scale < 0.5f);
    for (int f = 0; f < 100; ++f) {
        world.update(1.0f / 60.0f, {});
        if (world.game_over) break;
    }
    REQUIRE(world.game_over);
}

TEST_CASE("CombatWorld Level 80+ stress benchmark stays under 0.30 ms/frame", "[game][perf]") {
    nd::CombatWorld world("endless", "phantom", "cyber", nullptr, nullptr, nullptr, "high");
    for (const auto& u : nd::upgrades()) {
        for (int s = 0; s < u.max_stacks; ++s) {
            world.apply_upgrade(u.id);
        }
    }
    REQUIRE(world.synergy_count() == 5);

    for (int i = 0; i < 60; ++i) {
        world.spawn_enemy(nd::EnemyKind::Drone);
    }

    nd::PlayerInput inp{};
    inp.move_vec = {0.7f, 0.3f};
    inp.aim_pos = {900.0f, 400.0f};
    inp.has_aim_pos = true;
    inp.fire_held = true;

    const auto t0 = std::chrono::steady_clock::now();
    constexpr int kFrames = 240;
    for (int f = 0; f < kFrames; ++f) {
        world.update(1.0f / 60.0f, inp);
    }
    const double total_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    const double avg_ms = total_ms / static_cast<double>(kFrames);
    REQUIRE(avg_ms < 0.30);
}

TEST_CASE("SectorGauntlet puzzle sectors initialize and advance", "[game][gauntlet]") {
    nd::CombatWorld world("gauntlet", "interceptor", "cyber", nullptr, nullptr, nullptr, "high",
                          {"interceptor", "phantom"}, 2);
    REQUIRE(world.gauntlet != nullptr);
    REQUIRE(world.gauntlet->sector_index() == 1);
    REQUIRE(world.gauntlet->conduit().has_value());

    // Simulate frames in Sector 1 (Power Core Conduit)
    nd::PlayerInput inp{};
    inp.move_vec = {0.2f, 0.0f};
    inp.fire_held = true;
    for (int f = 0; f < 60; ++f) {
        world.update(1.0f / 60.0f, inp);
    }
    REQUIRE_FALSE(world.gauntlet->objective_text().empty());
    REQUIRE(world.gauntlet->puzzle_progress() >= 0.0f);
}

// ===========================================================================
// 8. Telemetry, Playtest Balance & Single-Atlas PromptAtlas
// ===========================================================================

TEST_CASE("Telemetry logs CSV, perf summary, and spike culprits", "[core][telemetry]") {
    TempDir tmp("neon_drift_test_telemetry");
    nd::Telemetry tel;
    REQUIRE(tel.init(tmp.path, true));

    nd::FrameSample s1{};
    s1.frame_ms = 4.2f;
    s1.sim_ms = 0.05f;
    s1.gl_flush_ms = 1.1f;
    s1.draw_calls = 12;
    s1.vertices = 2400;
    s1.fps = 238.0f;
    tel.record_frame(s1);

    nd::FrameSample s2{};
    s2.frame_ms = 22.5f; // > 16.67ms spike
    s2.gl_bloom_ms = 14.0f;
    s2.draw_calls = 18;
    s2.vertices = 3200;
    s2.fps = 44.4f;
    tel.record_frame(s2);

    tel.flush_summary();
    REQUIRE(tel.total_frames() == 2);
    REQUIRE(tel.spike_count() == 1);
    REQUIRE_FALSE(tel.latest_hud_summary().empty());
    REQUIRE_FALSE(tel.build_summary_report().empty());
    tel.shutdown();

    REQUIRE(std::filesystem::exists(tmp.path / "neon_drift_telemetry.csv"));
    REQUIRE(std::filesystem::exists(tmp.path / "neon_drift_perf_summary.log"));
}

TEST_CASE("No double level-up on large XP burst and balanced ricochet scaling", "[game][balance]") {
    nd::CombatWorld world("arcade", "interceptor", "cyber", nullptr, nullptr, nullptr, "high");
    REQUIRE(world.xp_next >= 150);

    // Large XP burst must trigger only 1 upgrade modal and cap overflow XP
    world.add_xp(5000);
    REQUIRE(world.pending_upgrade);
    REQUIRE(world.xp < world.xp_next);
    REQUIRE(world.apply_upgrade("ricochet"));
    REQUIRE_FALSE(world.pending_upgrade);

    // Ricochet bullet: +15% on first bounce, 0.88x on second bounce (never >1.15x base)
    nd::Bullet b{};
    b.pos = {1.0f, 400.0f};
    b.vel = {-500.0f, 0.0f};
    b.damage = 1.0f;
    b.bounces_left = 3;
    b.life = 1.2f;
    world.bullets.push_back(b);
    world.update(1.0f / 60.0f, {});
    REQUIRE(world.bullets.size() == 1);
    REQUIRE(world.bullets[0].bounced_once);
    REQUIRE(world.bullets[0].damage <= 1.16f);
    REQUIRE(world.bullets[0].life < 1.0f); // -0.25s lifetime penalty applied

    // Second bounce reduces damage (0.88x)
    world.bullets[0].pos = {static_cast<float>(nd::kScreenW) - 1.0f, 400.0f};
    world.bullets[0].vel = {500.0f, 0.0f};
    world.update(1.0f / 60.0f, {});
    REQUIRE(world.bullets.size() == 1);
    REQUIRE(world.bullets[0].damage < 1.05f);
}

TEST_CASE("PromptAtlas packs all 44 icons with valid single-atlas UVs", "[input][ui]") {
    nd::PromptAtlas atlas;
    REQUIRE(atlas.load_all({}, false));
    REQUIRE(atlas.loaded_file_count() == 44);
    auto a = atlas.get_icon("xbox", "a");
    auto b = atlas.get_icon("playstation", "cross");
    REQUIRE(a.has_value());
    REQUIRE(b.has_value());
    REQUIRE(a->uv_min.x >= 0.0f);
    REQUIRE(a->uv_max.x <= 1.0f);
    REQUIRE(a->uv_max.x > a->uv_min.x);
    REQUIRE(a->uv_max.y > a->uv_min.y);
    REQUIRE((a->uv_min.x != b->uv_min.x || a->uv_min.y != b->uv_min.y));
}
