# Neon Drift (C++20)

A high-octane synthwave arcade drift racer built with C++20, SDL2, and OpenGL 3.3 Core.

## Architecture

- `src/core/` — Math, RNG, config, save persistence (`nlohmann_json`), and core utilities
- `src/gfx/` — OpenGL 3.3 Core renderer, shaders, procedural textures, HUD, and post-processing
- `src/audio/` — Procedural synthwave audio engine and SFX mixer via SDL2 audio
- `src/input/` — Keyboard + Xbox/PlayStation gamepad input with dynamic prompt icons
- `src/game/` — Vehicle physics, drift/boost mechanics, AI opponents, tracks, and game state
- `src/net/` — LAN/online multiplayer via Winsock2 (`ws2_32`)
- `src/ui/` — Menus, garage, track select, and HUD overlays
- `src/app/` — Application entry point (`main.cpp`)
- `tests/` — Catch2 unit and integration tests

## Controls

| Action | Keyboard | Controller |
| :--- | :--- | :--- |
| Steer | `A` / `D` or `Left` / `Right` | Left Stick / D-Pad |
| Accelerate | `W` or `Up` | Right Trigger (`RT` / `R2`) |
| Brake / Reverse | `S` or `Down` | Left Trigger (`LT` / `L2`) |
| Drift / Handbrake | `Space` | `A` / `Cross` |
| Nitro Boost | `Left Shift` | `B` / `Circle` |
| Pause | `Esc` | `Start` / `Options` |

## Build Instructions (Windows / MSVC)

Prerequisites:
- CMake 3.20+
- Visual Studio 2022+ (MSVC C++20)
- Git

```powershell
cmake -B build -S . -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Run the game:
```powershell
.\build\Release\NeonDrift.exe
```

## Roadmap

- [x] CMake C++20 project bootstrap & dependency fetching
- [ ] Core math, config, and save system
- [ ] OpenGL 3.3 Core renderer & synthwave shaders
- [ ] Drift physics & procedural track generation
- [ ] Procedural synthwave audio & SFX
- [ ] Gamepad + dynamic prompt UI
- [ ] LAN multiplayer
