THE BACKROOMS: LEVEL 0
Build 0.4.0 - procedural Level 0 is the default; --level fixed keeps the test layout

HOW TO RUN
  1. Unzip this folder anywhere.
  2. Double-click BACKROOMS.exe
  3. If nothing happens, open backrooms-log.txt in the same folder - it says why.

REQUIREMENTS
  Windows 10/11 64-bit, a GPU driver with OpenGL 3.3 (GeForce GT 210 or better).
  Nothing to install: the exe carries its own runtime.

CONTROLS
  W A S D     move
  Mouse       look
  Shift       sprint (uses stamina)
  Ctrl or C   crouch
  Alt         slow walk
  E           interact (doors, notes)
  Esc         pause
  F3          debug overlay (fps, frame time, position)
  F11         fullscreen

SETTINGS
  Title screen -> SETTINGS, or Esc -> SETTINGS while playing.
  Sensitivity, field of view, render scale, master volume, invert mouse Y,
  fullscreen, VSync, debug overlay, quality preset (LOW / MEDIUM / HIGH) and
  resolution. Everything applies immediately and is saved.

WHAT IS IN THIS BUILD
  - Native C++17 engine, OpenGL 3.3 renderer, window, input, camera
  - First-person controller: inertia, sprint, crouch, slow walk, stamina,
    head bob, landing dip, collision and sliding
  - A corridor-scale test area with rooms, columns, doors, notes and 16
    fluorescent fixtures that each behave differently
  - Procedural wallpaper, carpet, ceiling, door and light materials
  - Mouse-driven menus, HUD, settings, reading overlay

WHAT IS NOT IN IT YET (next phases)
  Phase 3 procedural world and chunk streaming
  Phase 4 material detail pass
  Phase 5 lighting, shadows, ambient occlusion, post processing
  Phase 6 spatial audio
  Phase 7 objectives, electrical puzzles, inventory, flashlight
  Phase 8 horror encounter director
  Phase 9 save system, full menus, Level 0 ending
  Phase 10 optimisation and final presets

CREDITS
  Lato font (SIL Open Font License 1.1), GLFW (zlib), GLM (MIT),
  stb (public domain). All game textures and geometry are generated in code.

CHANGES IN 0.3.0
  - Camera and movement smoothing: mouse look is applied once per frame instead of
    once per physics step (it was being multiplied at low frame rates), the camera
    is interpolated between fixed steps, head bob is gentler, sprint FOV change is
    smaller, strafe lean is smaller.
  - Fixed falling through the floor when pushed into a wall: collision now ignores
    floor/ceiling slabs in the horizontal pass, substeps movement, and pushes out
    along the smallest overlap. A safety net returns you to the last floor if you
    ever leave the world.
  - Fixed the door leaf flickering (leaf inset inside its frame, no coplanar faces).
  - Procedural generation (phase 3) is in the build but opt-in for now:
    BACKROOMS.exe --level proc   (default is the fixed test layout)

CHANGES IN 0.3.1
  - Procedural generator rebuilt on a corridor grid: corridors on a 14 m grid,
    cells filled with rooms that open onto a corridor along their own wall,
    a fraction of segments removed for dead ends and junctions, connectivity
    validated, rooms that would be unreachable are not generated.
  - Still opt-in: BACKROOMS.exe --level proc

CHANGES IN 0.4.0
  - The procedural Level 0 is now the default. BACKROOMS.exe --level fixed runs the
    hand-built test layout for comparison.
  - Fixed: corridor ends that led nowhere are now capped with a wall (that was the
    black hole at the end of a corridor).
  - Fixed: ceiling fixtures now draw their glowing diffuser panel in the procedural
    layout (the shared meshes were only being built for the fixed layout).
  - Doors, notes and fixtures now all appear in generated levels.
