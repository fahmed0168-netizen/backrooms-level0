THE BACKROOMS: LEVEL 0
Build 1.0.3

HOW TO RUN
  1. Unzip this folder anywhere. Keep the files together.
  2. Double-click BACKROOMS.exe
  3. If the window never appears, open backrooms-log.txt next to the exe. It
     says what failed.

REQUIREMENTS
  Windows 10/11 64-bit. A GPU driver with OpenGL 3.3 (GeForce GT 210 1 GB or
  better). 8 GB RAM. Nothing to install: the runtime is in the folder.
  If your card struggles, use LOW preset at 1280x720 or switch to 800x600 in
  SETTINGS. LOW renders at 0.72 of the window resolution with 256 px textures
  and no normal maps.

CONTROLS
  W A S D      move
  Mouse        look
  Shift        sprint (uses stamina)
  Ctrl or C    crouch
  Alt          slow walk
  E            interact (doors, notes, panels, cabinets, the exit)
  F            flashlight on/off (mouse wheel adjusts brightness)
  Tab or I     inventory
  Esc          pause menu
  F5 / F9      save / load
  F8           encounters on/off
  F3           debug overlay (fps, frame time, position)
  F11 or Alt+Enter   fullscreen (borderless at your desktop resolution)

THE WORLD
  Level 0 is endless. The world is generated in 24 m cells around you as you
  walk and freed behind you, so it never runs out and never grows in memory.
  Walk back the way you came and it is exactly as you left it: the same rooms,
  the same notes, the same panel, the items you did not take.
  Somewhere near where you start there is a maintenance cell with a breaker
  panel, a padlocked cabinet and a note that says which circuits hold. Get the
  panel up and read the log, and a way out appears one or two cells away, under
  the only green sign in the building.

HOW TO PLAY
  You wake in a yellow room. Find your way out.
  There is a dead wing of the building whose lights are out. The maintenance
  room holds the panel that feeds it; a note on the wall says which circuits
  hold. You will need a screwdriver, the key to the supply cabinet and a fuse
  before the main will stay up. Everything else you find - batteries, notes,
  the flashlight - is there for a reason.
  The green sign is the exit. It is not always close.

SETTINGS - CONTROLS AND AUDIO
  Settings has three tabs. CONTROLS: click a binding, press the key you want,
  Esc cancels, and RESET TO DEFAULTS puts everything back. Two actions can
  never share a key - if the key is taken, the game tells you which action has
  it and keeps waiting. Bindings are saved and reloaded with the rest of your
  settings.
  AUDIO: master volume plus separate ambient (room tone, fixture buzz),
  effects (doors, pickups, drips) and footsteps sliders.

WHAT IS IN THIS BUILD
  - Native C++17 engine: OpenGL 3.3 core renderer, GLFW, GLM, OpenAL Soft,
    procedural materials generated at load, no engine middleware
  - Procedural Level 0: rooms and corridors joined by doorways, checked for
    walkability before a single frame is drawn. A layout where any room is
    sealed, unreachable, or opens onto the void is rejected and regenerated.
  - Streamed geometry, forward rendering, up to eight lights, distance fog,
    contact shading, ACES tone mapping
  - First-person controller: inertia, sprint with stamina, crouch, slow walk,
    head bob, landing dip, collision and sliding
  - Fluorescent fixtures that flicker, brown out and die on their own schedule
  - Audio: real CC0/CC-BY recordings only (footsteps on carpet, concrete and
    stairs, room tone, buzzing fixtures, doors, drips, breathing, switches).
    Full credits are in the CREDITS screen on the title menu and in
    audio/CREDITS.txt.
  - Gameplay: pickups and inventory, the electrical panel puzzle, a padlocked
    supply cabinet, notes, a handheld flashlight with battery drain and cell
    replacement, sprint breathing
  - Encounter director: rare distant sounds, lights that misbehave, a figure
    at the end of a room that is gone when you look away. Long silences
    between events, never the same event twice in a row, reproducible from the
    level seed. F8 turns it off.
  - Saving: F5 and F9, one slot, CONTINUE on the title screen
  - An ending: the service door behind the green sign, and the level clears
  - Menus: title, pause, settings (quality preset, resolution, render scale,
    VSync, fullscreen, sensitivity, FOV, volume), inventory, credits

FULLSCREEN
  Fullscreen is a borderless window at your desktop resolution, not a display
  mode change, so it works on cards that cannot switch modes. Windowed size and
  position are restored when you come back. If the picture ever does not fill
  the screen, resize the window once or press F11 twice and send me the log.

FRAME TIME
  benchmark.txt in this folder is a real measurement taken on the machine this
  build was tested on, which is a software renderer - not your GPU. Use it to
  compare presets, not to predict your frame rate. On your machine run:

      BACKROOMS.exe --bench 300 --preset 0

  which writes benchmark.txt again with your own numbers. Please send that
  file back.

  Known limits of this build: no shadows, no ambient occlusion pass, no bloom.
  They were left out on purpose to keep the frame time inside what a GT 210
  can do.

TROUBLESHOOTING
  Black screen at start      - update the GPU driver, or run with --preset 0
  No sound                   - check audio/next to the exe; if a file is
                               missing the game runs silent, it will not crash
  Mouse won't look around    - click once inside the window
