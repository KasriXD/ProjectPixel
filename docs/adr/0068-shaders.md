# ADR 0068: Shaders: a small language compiled to steps for a tiny machine, run by one GPU shader of our own or on the processor, baked into a picture per frame and param set; blend modes; a shader editor with a live preview

- Status: Accepted
- Date: 2026-12-09

## Context

Milestone 43: "Shaders: a small shader language that works on every GPU,
materials per sprite, blend modes, editing shaders in Studio." The GPU
renderer (ADRs 0061, 0062) draws through SDL's GPU interface on Vulkan,
Direct3D 12 and Metal with shaders compiled ahead of time
(`tools/build_shaders.py`: SPIR-V, MSL, HLSL with fxc on Windows). The
classic renderer (SDL's own: older phones, computers the GPU renderer
cannot use) and the browser player have no custom shaders at all. Both
renderers must keep drawing the same pictures (the `gpu_pictures_*`
checks), pixel games must not get worse, and everything must work on
phones.

Shaders written by creators run on players' phones. A GPU shader that
loops for ever can hang a phone's graphics; one that reads outside its
picture can show other games' pictures; one that makes "not a number"
draws differently on every chip. Players' devices have no shader compiler
(SDL's GPU interface takes compiled bytecode only, and Direct3D 12 needs
a compiler that does not exist on phones or in the browser).

## Decision

- **A small language of our own** (`engine/shading`, `px::shading`),
  looking like the scripts' Luau: `local`, `if/elseif/else`, `for` loops
  with fixed numbers, numbers and vectors of 2 to 4 with swizzles, colours
  written `#rrggbb[aa]`, given values (`color`, `uv`, `pixel`, `size`,
  `texel`, `time`, `pi`), 34 functions including `sample(uv)`, `random`
  and `noise`, `param name = value [from A to B]` and `margin N`. The
  compiler reports the first problem with its line in plain words.
- **Compiled to steps for a tiny machine**, not to GPU code: at most 256
  steps (loops unrolled, at most 64 rounds), 32 registers of four
  numbers, 64 groups of fixed numbers, 16 params in 8 groups. Constant
  sums are worked out while compiling. There are no jumps: `if` becomes
  `Select` steps, so every program ends after its steps. Every value is
  kept between -1e18 and 1e18 and tiny values become 0; dividing by 0,
  `sqrt`/`log` of negatives and `pow` of non-positive numbers give 0;
  angles are wrapped before `sin`/`cos`; `random`/`noise` use an integer
  hash. So no step makes NaN or infinity, on any chip.
- **One GPU shader runs any program** (`material.frag.glsl`): the steps
  in one uniform block (SDL's GPU interface allows 4 KiB a block), the
  numbers, params, frame and time in another. Its arithmetic copies
  `Machine.cpp` in the same order, marked `precise`; `Machine.cpp` is
  compiled without fused multiply-adds. A test compares the step numbers
  in both files. Nothing is compiled on the player's device.
- **The classic renderer and browsers run the same machine on the
  processor** (`shading::bake`), so they show the same picture, not a
  plain sprite. The player logs "Shaders: worked out on the graphics
  chip" or "... on the processor (...)"; both phone picture checks read it.
- **Baked, not run per screen pixel.** A shader works out a sprite's
  frame (plus its margin) once per picture pixel into a texture of its
  own (`TextureCache::material`, keyed by picture, frame, program hash,
  param values and premultiply), drawn like any picture: same filtering,
  pixel-art sampling, mipmaps (made on the GPU by `halve.frag.glsl`,
  matching `Mipmaps.cpp`), rotation and flips as before. Shaders using
  `time` are baked again when the time changes; on the processor those
  share 8 million steps a scene, and a picture over budget waits a scene
  (counted in steps, so runs stay repeatable). At most 64 MiB / 2048
  baked pictures; past that, ones unused for 8 scenes are let go. `sample()` reads
  only the frame (transparent outside it), so a shader never sees another
  picture.
- **Sprite fields** `shader` (a `shader` asset: a `.shader` text file),
  `shaderParams` (up to 16 `"name=value"` texts, checked on load) and
  `blend` (`normal`, `add`, `multiply`), all written only when set.
  Margins grow the drawn sprite around the same pivot.
- **Blend modes** in both renderers: add and multiply are SDL's own
  blend modes in the classic renderer and the same factors in GPU
  pipelines. Multiply draws a premultiplied baked picture (so see-through
  pixels do not darken), with the tint's alpha folded in.
- **Scripts**: `entity:setShaderParam(name, value)` and
  `getShaderParam(name)`; `entity:set("Sprite", "shader", name)` and
  `"blend"` through the usual field setter. **Protocol 14**: shader,
  params and blend replicate; client scripts may change their own sprites'.
- **Broken shaders never stop a game**: the sprite is drawn without the
  shader and the log names the shader and line. Publishing refuses a
  package with a shader that does not compile (`PackageCheck`).
- **Studio**: shader assets (+ New > Shader..., Assets filter, purple
  tiles), the **shader editor** (code with the language's words and
  suggestions, a live before/after preview of any picture with preview
  params and a time control, a searchable word list, mistakes on their
  line), unsaved text kept like scripts' (File > Save All) and shown in
  the scene at once while the last version that worked stays on screen
  during a mistake (`TextureCache::previewShader`, kept by `clear()`),
  Inspector rows per param (sliders, colours) with "Back to the Shader's
  Value", a Blend field, and seven ready-made shaders in the Toolbox
  (`library/shaders`). The smoke test edits a shader in memory and reads
  the preview's pixels.

## Consequences

- One shader language works on every renderer, phone and browser, with no
  compiler on players' devices; the pictures are the same everywhere (the
  `gpu_pictures_materials` check and both phone picture checks compare
  them pixel by pixel; the Android check against OpenGL ES allows 1
  colour step for the blend modes, as for tints).
- The interpreter is slower per pixel than native GPU code, and on the
  processor much slower; baking once per frame and param set makes most
  shaders cost nothing after the first frame. Shaders using `time`, and
  scripts that change params smoothly every tick, bake every frame: the
  guide says to use them for few sprites and to change params in steps.
  Their speed on real phones is unmeasured.
- Shaders change a sprite's own picture only: tilemaps, texts, particles
  and the whole screen are not shaded (screen effects are Milestone 44).
  A shader cannot read the screen behind it or another picture.
- Proven equal on lavapipe (Linux CI), the macOS (Metal) and Windows
  (Direct3D 12) CI runners and the Android emulator (SwiftShader), never
  on a real graphics chip. A real chip's `sin`, `exp` or division may
  differ in the last digit, which can move a colour by a step or flip a
  threshold (`if n < amount`) for a pixel.
- `time` is a 32-bit float: after many hours of play, `time`-based
  effects lose smoothness (seconds since the screen opened, not since the
  server started).
- New projects with shaders need engine 0.43.0 or later; the network
  protocol is 14.
