# The GPU renderer

Project Pixel can draw games in two ways:

- **The GPU renderer** (new in version 0.36.0 on computers, 0.37.0 on
  phones) draws with the device's graphics chip through **Vulkan,
  Direct3D 12 or Metal**, using Project Pixel's own small drawing programs
  (shaders). Later milestones build on it: shaders for creators (43),
  screen effects (44), soft lights and shadows (45, 46).
- **The classic renderer** is SDL's 2D renderer, the way every version
  before 0.36.0 drew. Browsers and older phones keep using it.

**Games look exactly the same with both.** The tests play every example
and test game with both renderers and compare the pictures, pixel by pixel
(see [Picture checks](#picture-checks) below). Nothing about making a game
changes: sprites, tilemaps, text, particles, lights, the HUD, the menu and
the touch controls all draw through the same engine interface
(`IRenderer2D`), and both renderers draw it.

![The isometric test game at dusk, drawn by the GPU renderer (left), and Studio's View > Renderer menu (right)](images/gpu-renderer.png)

## Which one is used

The player, the launcher and Studio choose by themselves; you never have
to. They use the GPU renderer **where the device can run it**:

- **Computers** (Windows, macOS, Linux) with Vulkan, Direct3D 12 or Metal.
- **Android phones and tablets with Android 10 or later** (Vulkan).
- **iPhones and iPads** (Metal; every iPhone since the 6s. Apple's iOS
  simulator cannot run it: its graphics are an older family).

They use the classic renderer:

- **In browsers.** SDL's GPU interface has no WebGL or WebGPU, so the
  browser player always draws with the classic renderer (WebGL).
- **On Android 9 and older.** Those phones often have Vulkan drivers that
  draw wrongly or crash; Android 10 is the first that needs Vulkan 1.1 on
  every new phone. (A player can still choose GPU in the menu.)
- **Where the GPU renderer cannot start**: no Vulkan, Direct3D 12 or Metal
  (an old graphics driver, a remote desktop), or a graphics chip that
  lacks what it needs.
- **Where it once stopped the app while starting.** A small file in the
  player's settings folder (`gpu-start.txt`) is there while the GPU
  renderer starts and goes once it has shown 30 frames. If the app was
  stopped before that (a crash in a phone's graphics driver), the file is
  still there at the next start, and the classic renderer is used, until
  the app is updated or the player changes the RENDERER setting.

| Graphics interface | Where |
|---|---|
| Metal | macOS, iPhone, iPad |
| Direct3D 12 | Windows (Windows 10 and later), when built with Visual Studio |
| Vulkan | Linux, Android 10 and later, and Windows when the graphics driver has it |

While the app is in the background on a phone, nothing is drawn (phones
do not allow drawing there); the game is drawn again as soon as it is back.

### Choosing yourself

- **The player** (computers and phones): the menu (Esc, or the pause
  button on a phone) has **RENDERER: AUTO (GPU)**, **GPU** or
  **CLASSIC**; the change applies at the next start (the row says
  "NEXT START" until then, and "GPU (CAN'T RUN)" when GPU is chosen but
  cannot run here). The setting is kept in the player's `settings.txt` as
  `renderer=auto|gpu|classic`. In browsers the row is not shown.
- **Studio:** **View > Renderer**: Automatic, GPU or Classic, applied the
  next time Studio starts. The menu also says which renderer is drawing now.
- **From the command line:** `px-player --renderer gpu|classic|auto` and
  `px-studio --renderer gpu|classic|auto` (instead of the setting). The
  launcher passes the choice on to the games it starts.

The log says which renderer draws and, when the GPU renderer cannot run,
why:

```
Renderer: GPU (vulkan, NVIDIA GeForce RTX 3060)
Renderer: GPU (metal, Apple A16 GPU)
Renderer: classic (direct3d11); the GPU renderer cannot run here: no Vulkan, Direct3D 12 or Metal graphics here that it can use (...)
Renderer: classic (opengles2); the GPU renderer is not used here: Android 9 is older than Android 10, ...
```

## Picture checks

Every change to Project Pixel is tested by playing both examples, the
four [test games](test-games.md) and a small pixel-art scene with
[smooth movement](smooth-movement.md#pixel-art) (`tests/data/turning-pixels`:
sprites turned, grown by odd amounts and sliding between pixels, drawn with
the pixel-art shader), a camera scene (`tests/data/camera-views`,
[cameras](cameras.md#examples)) and a layers scene (`tests/data/layers`:
parallax, repeating and tinted layers, [layers](layers.md#examples)) with
each renderer and comparing the pictures (`ctest -R gpu_pictures`):

- **at the start** (frame 120), **along the game's recorded route** (frame
  900: moving platforms, rotating turrets, particles, lights, the HUD) and
  **on an iPhone 14 Pro's screen** (the game inside the safe area, at a
  scale between whole numbers); smooth games also **on a small phone**
  (frame 300, shrunk to a quarter, where the pictures' smaller copies are
  used: [mipmaps](high-resolution.md#mipmaps));
- with the classic renderer on **the same graphics interface** (SDL's
  Vulkan renderer for our Vulkan, and so on).

**Pixel games must be exactly the same, every pixel, everywhere.** Smooth
art (the test games) and pixel art with smooth movement (its pixel-art
sampling mixes neighbouring pixels too) must be exactly the same at whole
scales; at a
phone's in-between scale, smooth scaling may land one colour step (of 255)
apart in a few pixels (at most 30), because graphics chips round smooth
scaling in slightly different ways: SDL's own renderers differ from each
other there by as much. (Today the HD platformer shows 6 such pixels and
the isometric game 2 on the iPhone's screen; every other picture, the small
phone's and the turning pixel art's included, is exact.) One more allowance,
on Macs only: Apple's shader compiler rounds the pixel-art mix of two
picture pixels one step differently from SDL's own Metal shader in a few
pixels (20 in the turning pixel art at its start, 48 in the shooter on a
phone's screen, whose radar shrinks every sprite), so pixel art with
smooth movement may be one step apart in up to 150 pixels on Metal, at
whole scales too. And for pixel art seen through a turned camera at an
in-between zoom (the camera scene, [cameras.md](cameras.md#limits)), a
screen pixel's middle can fall exactly on the edge between two picture
pixels, where an interface may pick either one: off Vulkan (and on the
phones), up to 8 such pixels may differ (1 seen on a Mac and 1 on the
Android emulator). On a Mac the checks use a 960 x 540 window: macOS shrinks a
larger window (the HD platformer's 1280 x 720) to fit the CI machine's
small screen at a moment of its own, which made two runs differ in size.

The checks play every frame of the route, but work out
[screen effects](screen-effects.md) and the shading of lights by
[normal maps](lighting.md#normal-maps) only for the frame they keep
(`px-player --effects-on-last-frame`): both keep nothing from one frame
to the next, so that picture is the same, and on software graphics
(Windows' WARP, lavapipe) or the processor under the memory checker they
were most of a run's time (the HD platformer's glow over 900 frames took
more than four minutes there).

The pictures, and a picture of where they differ (in red), are saved in
`build/<preset>/tests/gpu_pictures/`; CI keeps them with the screenshots.

### On phones

- **On the emulated Android phone** (`tools/android/picture_check.sh`, in
  the Android emulator job) both examples, the four test games, the
  turning pixel-art scene (with `--movement smooth`), the camera scene,
  the layers scene, the shaders scene, the screen effects scene and the
  shadows scene ([lighting.md](lighting.md)) are put on the phone and played along their routes to frame 300 three times: with
  the GPU renderer (Vulkan), with SDL's classic renderer on Vulkan, and with
  the classic renderer older phones fall back to (SDL's OpenGL ES renderer,
  the player's `--render-driver opengles2`). The pictures are taken back to
  the computer and compared:
  - the GPU renderer against SDL's Vulkan renderer: at most 2 colour steps
    (of 255) apart, in at most 0.5% of the pixels. This is what decides
    whether the GPU renderer draws right on the phone. It is wider than on
    computers because on the emulator's software Vulkan (SwiftShader)
    SDL's own Vulkan and OpenGL ES renderers differ from each other by one
    step in the soft edges of the touch controls (46 pixels), and the GPU
    renderer matches one of them; a real drawing mistake is many steps off;
  - the GPU renderer against OpenGL ES: pixel games must be the same, every
    pixel, except where colours are multiplied (the layers scene's tinted
    layer and the edge of its light, lights over darkness as in the
    top-down example and the shadows scene): there each interface rounds its own
    way (SDL's own Vulkan renderer is a step off from OpenGL ES there too,
    in 67 pixels on the emulator), so it may be one colour step apart.
    Smooth art is only reported: two graphics interfaces smooth
    pictures with their own texture filtering, and on the emulator SDL's
    own Vulkan and OpenGL ES renderers differ from each other there too
    (by up to about 1% of the pixels, some by a lot, where art is shrunk to
    a small phone screen).

  For these runs the phone is held upright (its display ignores the games'
  wish to turn): on a phone held sideways, SDL's classic Vulkan renderer
  draws into a turned swap chain and reads its picture back still turned.
  The results are printed in the CI log ("GPU picture checks on the
  phone"). The other Android checks make sure the phone chose the GPU
  renderer by itself ("Renderer: GPU (vulkan"), held sideways as players
  hold it, and the low-end phone's budgets (docs/performance.md) are
  measured with the renderer it chose.
- **On the simulated iPhone** the GPU renderer cannot run: Apple's
  simulator offers graphics of Apple GPU family 2, and SDL's GPU interface
  needs family 3 (every iPhone since the iPhone 6s has it).
  `tools/ios/picture_check.sh` compares the pictures where the GPU renderer
  runs; in the simulator it checks the fallback instead: the app chose the
  classic renderer (Metal) by itself, said why, and played every game to
  the end with it. The GPU renderer's Metal drawing is compared picture by
  picture on the Mac in CI (the same Metal code and shaders as an iPhone),
  including the iPhone 14 Pro's screen shape.

### In Studio

**Test > Compare** (the Renderers group) plays the first two seconds of
your game twice, with the GPU renderer and with the classic renderer on
the same graphics interface, on a phone's screen (iPhone 14 Pro first;
choose another screen in the window), and shows the two pictures and where
they differ, in red. Studio saves the project first, and two player
windows open for a moment. It says one of:

- "The same, every pixel": players see the same picture everywhere.
- "The same but for N pixels one colour step apart": smooth art at a
  phone's in-between scale; the picture checks allow this.
- "N pixels differ": please report it, with the pictures (they are in
  your computer's temporary folder, `px-studio-renderers-` and a number,
  until Studio closes).
- "This computer cannot run the GPU renderer": nothing to compare here.

![Test > Compare in Studio: the platformer on an iPhone 14 Pro's screen, the same with both renderers](images/gpu-renderer-compare.png)
To compare two pictures yourself:

```sh
px-headless --compare-pictures classic.png gpu.png --output where.png
# The pictures are the same (960x540, every pixel)
```

`--max-difference N` allows N colour steps in each pixel, `--max-differing
P` at most P pixels that differ at all.

Where neither Vulkan, Direct3D 12 nor Metal runs, the checks are skipped.
CI on Linux installs Mesa's software Vulkan (lavapipe), sets
`PX_GPU_TESTS=required` and so never skips them. To run them on a Linux
computer without a graphics chip: `sudo apt install mesa-vulkan-drivers`.

The launcher and Studio are tested with the GPU renderer too
(`launcher_gpu_renderer`, `studio_gpu_renderer`; Studio's catalog picture
is the same as with the classic renderer).

## How it works (for engine developers)

- `engine/platform_sdl/src/GpuRenderer2D.cpp` implements `IRenderer2D`
  (and `WindowRenderer`: render targets, reading pictures back, textures
  for Dear ImGui) on SDL's GPU interface (`SDL_gpu`). Everything is drawn
  as quads, batched by picture, blend mode and clip into as few draw calls
  as possible, one render pass per target.
- It draws each frame into its own texture, as big as the window in its
  pixels, with the scale and game area `SdlPlatform` set on the SDL
  renderer. An SDL renderer made on the same GPU device
  (`SDL_CreateGPURenderer`) shows that texture, and Dear ImGui (the
  launcher, Studio) keeps drawing with that SDL renderer. So input, the
  safe area, presentation and the launcher work exactly as before.
- To land on exactly the same pixels as the classic renderer, it does the
  arithmetic the way SDL does: corners relative to the game area times the
  scale; the game area in pixels rounded the same way; the same
  triangles; the same rotation; colours as floats `c / 255`; SDL's debug
  font drawn once into a picture; the same soft light picture and light map.
- **The shaders** are written once, in GLSL, in
  `engine/platform_sdl/shaders/`. `tools/build_shaders.py` turns them into
  SPIR-V (Vulkan) and MSL (Metal) inside
  `engine/platform_sdl/src/shaders/GpuShaders.inc`, and HLSL files that
  Windows builds with Visual Studio compile to Direct3D 12's byte code with
  the Windows SDK's `fxc`. The generated files are in the repository, so
  building needs none of these tools. After changing a shader, run
  `python3 tools/build_shaders.py` (it needs `glslangValidator` and
  `spirv-cross`: `apt install glslang-tools spirv-cross`); a unit test fails
  when the generated files are older than the shaders.
- There are three shaders: `sprite.vert.glsl` (corners to the screen),
  `sprite.frag.glsl` (the picture times the tint, nearest or smooth by the
  sampler) and `pixelart.frag.glsl`, pixel-art sampling for pixel-art
  sprites with [smooth movement](smooth-movement.md#pixel-art): SDL's
  `GetPixelArtUV` arithmetic in the same order, the picture's size as a
  fragment uniform (`1/w, 1/h, w, h`, worked out as SDL does) and the
  smooth sampler read with `textureGrad`, as SDL's pixel-art scale mode
  does. Draws are batched by sampling (nearest, smooth, pixel art) too.
- Windows builds made with MinGW have no Direct3D 12 shaders, so there the
  GPU renderer needs Vulkan.
- The GPU device asks for none of the 3D features a 2D renderer never uses
  (depth clamping, clip distances, anisotropic filtering, indirect drawing),
  like SDL's own GPU renderer, so more phones' graphics chips can run it.
- `SdlPlatform::create` decides: `automaticKeepsClassic()` (browsers,
  Android before 10), `gpuStoppedTheApp()` (the start file), then
  `startGpu()`, which falls back to the classic renderer by itself. The
  player's `--render-driver NAME` picks SDL's classic renderer by name, as
  the picture checks need on phones, where no environment variable can be
  set. The Android app takes `--renderer` and `--render-driver`, and in
  test runs a game package, input script and screenshot by file name, in
  the app's own folder on the phone's storage.
- `PX_GPU_DEBUG=1` turns on the graphics interface's debug checks.

Decision records: [ADR 0061](adr/0061-gpu-renderer.md) (the GPU
renderer), [ADR 0062](adr/0062-gpu-renderer-on-phones.md) (phones and
browsers), [ADR 0064](adr/0064-smooth-movement.md) (the pixel-art shader).
