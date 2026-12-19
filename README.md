# THE BACKROOMS: LEVEL 0

**Version 1.0.4.** Endless streamed world with a maintenance cell, an earned exit,
and progress inside the endless world saved and restored: the circuit, the note you
read, the pickups and where the exit was placed all come back on load.

A first-person psychological horror game in pure C++17 with its own small engine.
This repository is the build in progress: **Phase 1 (engine foundation) and Phase 2
(player, physics, collision, interaction)** are done and playable. The rest of the
specification (procedural world, materials pass, lighting pass, audio, gameplay,
horror director, progression, optimisation) comes in later phases.

## What this build contains

- A native window and an OpenGL 3.3 core renderer written from scratch (no engine
  middleware). GLFW for the window and input, GLM for maths, stb for image I/O.
- A forward renderer with normal-mapped, roughness-driven materials, up to eight
  distance-selected point lights, distance fog, ACES tone mapping, a cheap contact
  shading pass and a light vignette. Everything renders into an offscreen target so
  the render-scale setting works the same at any window size.
- Procedurally generated materials at startup (wallpaper with seams, damp and water
  marks; carpet with pile and wear; ceiling panels with recessed borders and water
  rings; light diffusers; trim; painted doors; metal; paper). No external texture
  files, so a build can never arrive missing assets.
- A modular corridor-scale environment: a 36 m corridor, two side rooms, a north
  corridor, columns, door frames, baseboards, 16 fluorescent fixtures with their own
  behaviour (steady, flickering, dimmed, dead) and two doors that open and close.
- A complete first-person controller: acceleration and deceleration with inertia,
  walk/sprint/crouch/slow movement, stamina with exhaustion and recovery, smooth
  crouch height and headroom checks, head bob tied to real speed, landing dip, a
  subtle lean while strafing, sprint FOV, and axis-separated collision with sliding
  and step-up.
- An interaction framework: ray from the eye, contextual prompt, doors and
  inspectable notes/panels, with a reading overlay.
- A mouse-driven UI: title screen, pause menu, settings (sensitivity, FOV, render
  scale, master volume, invert Y, fullscreen, VSync, debug overlay, quality preset,
  resolution), HUD crosshair and prompt, stamina bar, debug overlay on F3.

## Controls

| Key | Action |
| --- | --- |
| W A S D | move |
| Mouse | look |
| Shift | sprint (uses stamina) |
| Ctrl or C | crouch |
| Alt | slow walk |
| E | interact (open/close doors, read notes) |
| Esc | pause / back |
| F3 | debug overlay |
| F11 | toggle fullscreen |

## Running

1. Unzip anywhere and double-click `BACKROOMS.exe`.
2. The first run writes `backrooms-log.txt` next to the exe. If the game ever fails
   to start, that file says why.
3. Settings are saved to `configs/settings.cfg` (and `settings.cfg` beside the exe).

Requires a GPU driver with OpenGL 3.3. The LOW preset is the target for older
hardware (GeForce GT 210 class): 512 px source textures, one forward pass, eight
dynamic lights, no shadow maps.

Command line (optional): `--bench 300` runs a scripted benchmark and writes
`benchmark.txt`; `--width 800 --height 600` starts at a smaller resolution.

## Building from source

Requirements: CMake 3.16+, a C++17 compiler, Python 3 (used once to embed the UI
font), and GLFW 3.4 built as a static library in `third_party/glfw_include/`
(`libglfw3.a`, built with the same toolchain).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

On Windows the build is produced with an LLVM-MinGW toolchain; the exe is linked
against the system OpenGL, GDI, user32, shell32 and winmm libraries, and the C++
runtime is linked statically, so the single exe has no extra DLLs to install.

There is also a headless verification build (`-DBACKROOMS_HEADLESS=ON`) that renders
through EGL with no display. It provides `--selftest` (drives the real controller
through the real collision world and checks the numbers), `--shots <dir>` (renders
verification frames) and `--bench`.

## Layout

```
src/Core        platform abstraction (GLFW window, headless EGL), input, logging, GL loader
src/Renderer    shaders, meshes, textures, forward renderer, render targets
src/Graphics    procedural material library
src/World       geometry builder, level layout, fixtures, doors, inspectables
src/Physics     AABB collision world, swept movement, ray casts
src/Player      first-person controller
src/UI          font atlas, immediate-mode widgets, text rendering
src/Game        game states, settings, interaction, HUD, benchmark, self test
assets/fonts    Lato (SIL Open Font License), embedded at build time
third_party     GLFW headers + static lib, GLM, stb, Khronos GL constants
```

## Verification

Every build is checked with the headless harness before it is published:

- `--selftest` covers spawn, walking, wall collision, crouch transitions, sprint
  speed, stamina exhaustion, collision at sixteen headings, door interaction and
  camera sanity. All ten checks pass on the shipped build.
- `--shots` renders the corridor, ceiling, wall close-up, big room, door, note,
  north corridor, room floor, HUD, pause, settings, reading overlay and title
  screens for visual review.
- `--bench 300` records real frame times. Numbers recorded on a software rasteriser
  are not representative of a real GPU, so the shipped build prints its own
  benchmark on the machine it runs on.

## Credits

- Lato font, SIL Open Font License 1.1.
- GLFW (zlib licence), GLM (MIT), stb_image / stb_image_write / stb_truetype (public
  domain), Khronos OpenGL Registry headers.
- All textures and geometry in this build are generated by the game's own code.

THE BACKROOMS is a creepypasta; this is an original fan interpretation with original
code and assets.
