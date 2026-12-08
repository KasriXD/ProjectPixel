# ADR 0062: The GPU renderer on phones, chosen by itself; the classic renderer for browsers and older phones

- Status: Accepted
- Date: 2026-12-08

## Context

Milestone 37: "GPU renderer: phones and browsers: the GPU renderer on
Android and iPhone; the current renderer kept as the fallback for old
phones and browsers, chosen by itself; picture comparisons on emulated
phones." Milestone 36 (ADR 0061) made the GPU renderer and proved it draws
the same pictures as the classic renderer on computers; phones and
browsers kept the classic renderer.

What is different on phones:

- Android has Vulkan, but older phones' Vulkan drivers are known to draw
  wrongly or crash, and some graphics chips lack features SDL's GPU
  interface asks for by default (depth clamping, clip distances,
  anisotropic filtering, indirect drawing).
- A crash inside a graphics driver cannot be caught: the app just stops,
  and a player whose phone crashes at every start cannot reach the menu to
  choose the classic renderer.
- Phones take the drawing surface away in the background (Android) or do
  not allow graphics work there (iOS).
- The phone checks cannot set environment variables (Android starts the
  app from an intent), and the Android app takes only the start options it
  trusts (`PlayerActivity.getArguments()`).
- SDL's GPU interface has no WebGL or WebGPU backend.

## Decision

1. **Automatic means the GPU renderer on phones too**: Android (Vulkan) and
   iPhone and iPad (Metal). The classic renderer stays the automatic
   fallback, decided in `SdlPlatform::create`:
   - **browsers** (`automaticKeepsClassic`): no GPU interface there; the
     browser player keeps the classic renderer (WebGL), and its menu has no
     RENDERER row;
   - **Android 9 and older** (API level below 29): Android 10 is the first
     that needs Vulkan 1.1 on every new 64-bit phone; older drivers are too
     often unreliable. The player can still choose GPU in the menu;
   - **where the GPU renderer cannot start** (no Vulkan or Metal, missing
     features, no swap chain), as on computers;
   - **where it once stopped the app**: a start file (`gpu-start.txt` in the
     player's settings folder, holding the app's version) is written before
     the GPU renderer starts and removed after 30 frames reach the screen,
     or when the app closes normally. Found at the next start for the same
     version, it means the GPU renderer stopped the app, and the classic one
     is used, for Automatic and for a chosen GPU alike (so nobody is locked
     out of the menu). An update, or changing the RENDERER setting, tries the
     GPU renderer again. `--renderer` (tests, Studio) skips the file.
   The log says which renderer draws and why: "the GPU renderer cannot run
   here: ..." (it was tried) or "... is not used here: ..." (it was not).
2. **The GPU device asks for no 3D features** (depth clamping, clip
   distances, anisotropy, indirect first instance), as SDL's own GPU
   renderer does; its pipelines clip depth. The pictures are unchanged.
3. **Nothing is drawn in the background**: the player and the launcher
   skip drawing between the background and foreground events (iOS stops
   graphics work there; Android blocks the app's loop while paused). SDL's
   Vulkan backend makes the surface and swap chain again when Android gives
   a new one.
4. **The menu's RENDERER row on phones**, with "GPU (CAN'T RUN)" when GPU
   is chosen and cannot run.
5. **Picture checks on emulated phones**: `tools/android/picture_check.sh`
   (the Android emulator job) plays both examples and the four test games
   along their routes to frame 300 on the phone with the GPU renderer
   (Vulkan), with SDL's classic renderer on Vulkan and with the classic
   renderer older phones fall back to (SDL's OpenGL ES renderer), pulls the
   pictures back and compares them on the computer with
   `px-headless --compare-pictures`. The GPU renderer must match SDL's
   Vulkan renderer within 2 colour steps in at most 0.5% of the pixels:
   that decides. (Wider than ADR 0061's 1 step in 30 pixels: on the
   emulator's SwiftShader, SDL's own Vulkan and OpenGL ES renderers differ
   by one step in 46 pixels of the touch controls' soft edges, and the GPU
   renderer matched OpenGL ES there exactly; the largest seen was 2 steps
   in 46 pixels. A drawing mistake is many steps off.) Against
   OpenGL ES, pixel games must be exact and smooth art is reported only: two
   graphics interfaces filter it with their own sampling, and on the
   emulator they differ by up to about 1% of the pixels, some by a lot,
   where high-resolution art is shrunk to a small phone (seen in the branch
   CI runs: the pixel games identical, the smooth test games 169 to 1,902 of
   189,440 pixels apart; SDL's own Vulkan and OpenGL ES renderers differ
   on a computer too). The phone is held upright for these runs (`wm
   fixed-to-user-rotation`): on a phone held sideways SDL's classic Vulkan
   renderer pre-rotates its swap chain and its read-back returns the
   picture still turned, so 83% of the pixels "differed" in the first run.
   For this the player has `--render-driver NAME` (SDL's classic renderer
   by name, instead of the `SDL_RENDER_DRIVER` environment variable), and
   the Android app takes `--renderer`, `--render-driver` and, in test runs
   only, `--package`, `--input-script` and `--screenshot` by bare file
   name, resolved to the app's own folder on the phone's storage. The
   emulator checks also require that the phone chose the GPU renderer by
   itself, held sideways, and the low-end phone job measures its budgets
   with the renderer the phone chose.
   **The iOS simulator cannot run the GPU renderer**: its Metal device is
   Apple GPU family 2, and SDL's GPU interface requires family 3 (every
   iPhone since the 6s). `tools/ios/picture_check.sh` compares pictures
   where the GPU renderer runs, and in the simulator checks the fallback
   (chosen by itself, the reason logged, every game played to the end).
   The Metal drawing itself is compared picture by picture on the macOS CI
   runner (ADR 0061), with the iPhone 14 Pro's screen shape.
6. **Studio: Test > Compare** (and Play > Compare Renderers...) plays the
   start of the open game in px-player with both renderers on a chosen
   screen (iPhone 14 Pro first), compares the pictures and shows them and
   where they differ, so creators can see that players in browsers and on
   older phones see the same game.

## Consequences

- Phones that run Vulkan or Metal draw with Project Pixel's own shaders, so
  the later drawing milestones (43-46) reach phones.
- The pictures are proven equal on the emulated Android phone (its software
  Vulkan, SwiftShader, against SDL's Vulkan renderer there; pixel games also
  against its OpenGL ES) and with Metal on the Mac,
  not on a real phone's graphics chip, and the GPU renderer has never run
  on an iPhone, real or simulated; the Android 10 line and the start file
  are guesses at what real old phones need, untried on one.
- The start file cannot tell a GPU crash from a player closing the app
  within its first half second: then the classic renderer is used until an
  update or a setting change. A crash after the first 30 frames is not
  caught.
- Browsers keep the classic renderer until SDL's GPU interface reaches
  WebGPU (not planned).
