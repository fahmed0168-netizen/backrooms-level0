THE BACKROOMS: LEVEL 0
Build 0.5.2 - procedural Level 0; every generated map is checked to be walkable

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

CHANGES IN 0.4.1
  - FIXED: a room could be sealed with no way out, which is what made 0.4.0 spawn
    inside a closed box. Rooms now open through both the room wall and the
    corridor wall, and a corridor that only ends against another corridor's wall
    no longer cuts a hole into the void.
  - Every generated layout is now walked by the game before it is used: a 0.25 m
    flood fill over the real walls. Every room, every corridor and the exit must
    be reachable from spawn and no corridor end may open into the void. A layout
    that fails is thrown away and regenerated; if 40 attempts all fail the game
    refuses to start rather than showing a sealed room.
  - The player now spawns facing the doorway, so the way out is the first thing
    on screen.
  - New self-test checks: layout_walkable and sealed_room_rejected (the second
    proves the check fails on a sealed room).
  - Verified over 100 seeds: 0 generator failures.

CHANGES IN 0.4.2
  - The exit room now has a visible marker: a lit green sign panel on the wall.
    Examining it gives a short description of the way out.
  - Fixed the dark slab that was drawn next to the sign: the exit marker was
    drawn with the hatch panel mesh.

CHANGES IN 0.5.0 (phase 4, materials)
  - Three wallpaper variants, picked per wall run from the wall's own position,
    so neighbouring walls no longer share one repeated texture. Each variant has
    its own roll tone, seam and stain pattern.
  - Existing surface detail kept and now visible on more surfaces: paper fibre
    and embossed stripes, grime creeping up from the carpet, water marks, carpet
    pile with clumping and stains, ceiling panel grooves, edge grime, discolour-
    ation and water rings.

CHANGES IN 0.5.1 (phase 5, first pass: fill light)
  - Ambient fill raised (LOW 0.135 -> 0.175, MEDIUM 0.115 -> 0.135, HIGH 0.10 ->
    0.105) so an unlit corridor or a doorway beyond the lights reads as dim
    instead of black. The presets now differ in fill as well as resolution.
  - Everything else in the lighting path was already there and is unchanged:
    per-pixel point lights with squared falloff, wrapped diffuse, cheap contact
    AO on vertical surfaces, distance fog, ACES tone mapping, dither and vignette.

CHANGES IN 0.5.2 (phase 4, continued)
  - Three carpet variants and two ceiling variants, picked per 24 m tile from
    the tile's position, so the floor and the ceiling tiles change character as
    you move through the level instead of repeating one image everywhere.

CHANGES IN 0.6.1 (phase 6, audio continued)
  - Room tone: a 40 s CC0 ambience loop plays quietly under everything.
  - Doors: opening or closing one plays a recorded creak at the door's position.
  - Distant water drips at irregular intervals, placed around the player so they
    come from somewhere in the level rather than from the speakers.
  - All recordings are real; credits and licences in audio/CREDITS.txt.

CHANGES IN 0.7.0
  - Concrete utility rooms: about one room in six has a bare concrete floor
    instead of carpet, with its own texture, and footsteps change to a harder
    recording when you walk on it.
  - Save and load: F5 saves, F9 loads, and the title screen shows CONTINUE when
    a save exists. A save stores the level seed, position, view, stamina, door
    states and which notes you have read, so loading rebuilds the same level.
  - New self-test check save_roundtrip: save, walk away, load, and the position,
    view and door states must come back exactly.
