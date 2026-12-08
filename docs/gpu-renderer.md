# The GPU renderer

Project Pixel can draw games in two ways:

- **The GPU renderer** (new in version 0.36.0) draws with the computer's
  graphics chip through **Vulkan, Direct3D 12 or Metal**, using Project
  Pixel's own small drawing programs (shaders). Later milestones build on
  it: shaders for creators (43), screen effects (44), soft lights and
  shadows (45, 46).
- **The classic renderer** is SDL's 2D renderer, the way every version
  before 0.36.0 drew.

**Games look exactly the same with both.** The tests play every example
and test game with both renderers and compare the pictures, pixel by pixel
(see [Picture checks](#picture-checks) below). Nothing about making a game
changes: sprites, tilemaps, text, particles, lights, the HUD, the menu and
the touch controls all draw through the same engine interface
(`IRenderer2D`), and both renderers draw it.

![The isometric test game at dusk, drawn by the GPU renderer (left), and Studio's View > Renderer menu (right)](images/gpu-renderer.png)

## Which one is used

On **computers** (Windows, macOS, Linux) the player, the launcher and
Studio use the GPU renderer **when the computer can run it**, and the
classic renderer when it cannot (no Vulkan, Direct3D 12 or Metal, for
example an old graphics driver or a remote desktop). You never have to
choose.

On **phones and in browsers** the classic renderer is used for now:
Milestone 37 brings the GPU renderer to Android and iPhone, with the
classic one kept for old phones and browsers.

| Graphics interface | Where |
|---|---|
| Metal | macOS |
| Direct3D 12 | Windows (Windows 10 and later), when built with Visual Studio |
| Vulkan | Linux, and Windows when the graphics driver has it |

### Choosing yourself

- **The player:** the menu (Esc) has **RENDERER: AUTO (GPU)**, **GPU** or
  **CLASSIC**; the change applies at the next start (the row says
  "NEXT START" until then). The setting is kept in the player's
  `settings.txt` as `renderer=auto|gpu|classic`. On phones the row is not
  shown.
- **Studio:** **View > Renderer**: Automatic, GPU or Classic, applied the
  next time Studio starts. The menu also says which renderer is drawing now.
- **From the command line:** `px-player --renderer gpu|classic|auto` and
  `px-studio --renderer gpu|classic|auto` (instead of the setting). The
  launcher passes the choice on to the games it starts.

The log says which renderer draws and, when the GPU renderer cannot run,
why:

```
Renderer: GPU (vulkan, NVIDIA GeForce RTX 3060)
Renderer: classic (direct3d11); the GPU renderer cannot run here: no Vulkan, Direct3D 12 or Metal graphics here (...)
```

## Picture checks

Every change to Project Pixel is tested by playing both examples and the
four [test games](test-games.md) with each renderer and comparing the
pictures (`ctest -R gpu_pictures`):

- **at the start** (frame 120), **along the game's recorded route** (frame
  900: moving platforms, rotating turrets, particles, lights, the HUD) and
  **on an iPhone 14 Pro's screen** (the game inside the safe area, at a
  scale between whole numbers);
- with the classic renderer on **the same graphics interface** (SDL's
  Vulkan renderer for our Vulkan, and so on).

**Pixel games must be exactly the same, every pixel, everywhere.** Smooth
art (the test games) must be exactly the same at whole scales; at a
phone's in-between scale, smooth scaling may land one colour step (of 255)
apart in a few pixels (at most 30), because graphics chips round smooth
scaling in slightly different ways: SDL's own renderers differ from each
other there by as much. (Today the isometric game shows 2 such pixels; the
other five pictures are exact.)

The pictures, and a picture of where they differ (in red), are saved in
`build/<preset>/tests/gpu_pictures/`; CI keeps them with the screenshots.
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
- Windows builds made with MinGW have no Direct3D 12 shaders, so there the
  GPU renderer needs Vulkan.
- `PX_GPU_DEBUG=1` turns on the graphics interface's debug checks.

Decision record: [ADR 0061](adr/0061-gpu-renderer.md).
