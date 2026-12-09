# ADR 0069: Screen effects: a Screen Effects service of effect items run in order on the captured picture; the same passes on the graphics chip and on the processor; screen items inside or outside; a player setting and a Studio preview

- Status: Accepted
- Date: 2026-12-09

## Context

Milestone 44: "Screen effects: glow, colour grading, blur, distortion,
retro screen, several at once, previewed in Studio." Shaders (ADR 0068)
work on one sprite's picture, baked once per frame and param set. A screen
effect works on the whole drawn frame, which changes every frame, so
baking per picture does not fit. The classic renderer (older phones,
computers the GPU renderer cannot use) and the browser player have no
custom GPU shaders; the processor is slow for a full-screen blur on a
phone. Both renderers must keep drawing the same pictures (the
`gpu_pictures_*` checks), pixel games must stay sharp, and everything must
work on phones.

## Decision

- **Where effects live**: a 13th service, **Screen Effects** (kind
  `screenEffects`, after Layers). Each item holds exactly one effect
  component: `Glow`, `ColorGrade`, `Blur`, `Distortion` (wave, ripple,
  heat, lens), `RetroScreen`, or `ScreenShader` (a creator's shader from
  ADR 0068, `sample(uv)` reading the screen). They run in the tree's
  order, each on what the one before made, at most 16. Sizes are in
  **game pixels**. Every effect has `enabled` and `coversScreen`: off
  (the default but for RetroScreen), it works on the world only and the
  screen items are drawn sharp after it; on, it runs after the screen
  items, after all of those that are off. Placing rules
  (`scene::placeProblems`, the Explorer) keep effects in that service
  and nothing else there. Unknown kinds are refused on load.
- **The renderer interface**: `IRenderer2D::beginEffects(clear)` starts
  capturing what is drawn (it may refuse: then nothing changes);
  `endEffects(EffectChain)` works the chain out and draws the result
  where the capture was. They nest (`renderScene`: the screen chain
  around the world chain). `canDrawEffects()`, `effectsOnGpu()`.
  FrameRecorder records them in order (a frame is drawn again only when
  the chain differs, or every frame when an effect moves with time:
  `EffectChain::moves`); ScaledRenderer passes them through.
- **One plan, two machines.** `render::planEffects` turns a chain into
  **passes over pictures** (half-size Down with a brightness table for
  the glow, separable BlurX/BlurY with Gaussian weights, Up, GlowAdd,
  Grade, Distort, Retro, Shader). Pictures between passes are bytes. The
  GPU renderer runs each pass with one fragment shader
  (`effects.frag.glsl`, `texelFetch`, `precise`); the classic renderer
  reads the captured target back and runs the same passes on the
  processor (`EffectsMachine.cpp`, no fused multiply-adds), then shows the
  result through a streaming texture. Both do the same arithmetic in the
  same order, with a polynomial sine of our own (`effectSin`) instead of
  the chip's, so they make the same picture; `test_gpu_shaders` checks the
  pass numbers match. Shader passes use ADR 0068's machine (GPU material
  shader, or `shading::bake`). The material shader now turns bytes into
  numbers through an exact table (a GPU's own byte-to-float conversion
  differed from `b / 255` in the last digit, a colour step on one pixel),
  sent in a uniform block of its own: written as a constant array in the
  shader, software Vulkan copied it for every pixel and ran five times
  slower.
- **The processor's limits.** It works effects out on at most 1/2 million
  pixels on phones and in browsers and 4 million on computers
  (`processorEffectPixels`): a larger screen is worked out at the largest
  whole multiple of the game's pixels that fits (pixel games stay sharp),
  else scaled down, then scaled up. Shader passes there may take 24
  million machine steps a frame, else they are skipped with one warning.
  `EffectsMachine.cpp` and the shader machine are built with `-O2` even in
  Debug, and the shader machine splits large bakes across up to 8 threads
  (not in browsers).
- **Players**: menu row SCREEN EFFECTS ON/OFF (`screenEffects=` in
  settings.txt): off, no effects are drawn (some players find blur or
  wobbling hard to look at; slow phones run faster). The log says
  "Screen effects: worked out on the graphics chip" or "... on the
  processor, on at most N pixels"; both phone picture checks read it.
- **Scripts and multiplayer**: `ScreenEffects.get(name)`,
  `ScreenEffects.getAll()`; fields change with `set` and `Tween`; client
  scripts may change effects for their own player. Effect components
  replicate: **protocol 15**.
- **Studio**: the scene view previews the effects while editing (toolbar
  Effects, View > Screen Effects, the ribbon; sizes follow the zoom); the
  Explorer and the service's Inspector add effects; the Toolbox has twelve
  ready-made looks (`editor::effectLooks`, one undo step each); Order runs
  an effect earlier or later.

## Consequences

- Effects look the same on every device that can play: the picture
  checks compare both renderers on the effects test scene
  (`tests/data/effects`, ctest `gpu_pictures_effects`, ctest now 45) and
  the test games that use effects (HD platformer Glow, shooter Arcade
  Monitor, isometric Dusk), and the Android and iOS picture checks run the
  effects scene too.
- On the classic renderer an effect costs a read-back of the screen and
  processor work every drawn frame; moving effects make every frame be
  drawn. Their speed on real phones is unmeasured.
- Effects cover the whole game picture (not one layer or one camera);
  distortion moves what is drawn, not where things are for clicks.
- Apple's shader compiler allows "fast math" unless told otherwise (SDL
  compiles our Metal shaders with the default options): its square root
  and division were a last digit apart from the processor's, a colour step
  in 42 pixels of the effects scene on the macOS runner.
  `tools/build_shaders.py` puts Metal 3.2's `#pragma METAL fp
  math_mode(safe)` and `fp contract(off)` at the top of the two shaders
  that must equal the processor (the shader machine and the effects); the
  others copy SDL's own Metal shaders and keep its options. Metal still
  rounds a step differently in a few dozen pixels (40 of 518400 on the
  macOS runner after the pragmas), so on Metal the effects picture check
  allows one colour step in at most 150 pixels (`METAL_STEPS`, as smooth
  movement has); Vulkan and Direct3D 12 stay exact.
- The picture checks work out effects for the frame they keep only
  (`px-player --effects-on-last-frame`; effects keep nothing between
  frames): over a 900-frame route they made the checks too slow on
  Windows' software graphics and under ASan.
- A real graphics chip's arithmetic may still differ from the processor's
  in the last digit for a pixel (as with shaders); proven equal only on
  lavapipe, the Windows CI runner and the Android emulator, and within one
  colour step in a few pixels on the macOS runner.
