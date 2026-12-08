# ADR 0061: The GPU renderer: IRenderer2D on SDL's GPU interface, checked picture by picture

- Status: Accepted
- Date: 2026-12-08

## Context

Milestone 36: "GPU renderer: the core: sprites, tilemaps, text, particles
and lighting drawn through SDL3's GPU interface on computers; pixel games
look exactly the same (compared picture by picture in CI)." Until now
everything was drawn by SDL's 2D renderer (`SdlRenderer2D`), which cannot
run our own shaders: the later drawing milestones (shaders for creators,
screen effects, soft lights and shadows, normal maps) need them. Milestone
37 brings the GPU renderer to phones and browsers.

What has to keep working: everything draws through `render::IRenderer2D`
(ADR 0055's `ScaledRenderer`, ADR 0056's `FrameRecorder`); `SdlPlatform`
shows the game inside the safe area by setting a scale and a viewport on
the SDL renderer, and converts input with SDL's render coordinates (ADR
0054); the launcher (Dear ImGui) shares the window with games; Studio
draws scenes into render targets that Dear ImGui shows.

## Decision

1. **A second `IRenderer2D`, `GpuRenderer2D`, on SDL_gpu** (Vulkan,
   Direct3D 12, Metal). What a window needs beyond drawing games (render
   targets, reading pictures back, SDL textures for Dear ImGui, a name)
   moves into a small base class, `WindowRenderer`, that both renderers
   implement. Quads are batched by picture, blend mode, clip and drawing
   area; one render pass per target texture; one pipeline per blend mode
   (SDL's blend, add, multiply, none).
2. **The SDL renderer stays as the window's presenter.** The GPU renderer
   draws each frame into its own texture (the window's size in pixels),
   reading the scale and viewport `SdlPlatform` set on the SDL renderer.
   An SDL renderer made with `SDL_CreateGPURenderer` on the same GPU device
   shows that texture (wrapped with `SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER`).
   So presentation, input conversion, the launcher's and Studio's Dear
   ImGui stay exactly as they were. One extra full-window copy a frame is
   the price.
3. **Exactly the same pixels as the classic renderer on the same
   interface.** The GPU renderer does SDL's arithmetic: corners relative to
   the drawing area times the scale, the area rounded to pixels like SDL's
   `UpdatePixelViewport`, the transform `p * (2/w, -2/h) + (-1, 1)` kept as
   two rounded steps (`precise`), quads as the triangles 0-1-2 and 0-2-3,
   SDL's rotation, colours as floats `c / 255`, samplers with SDL's
   settings, SDL's debug font drawn once into a picture with SDL's software
   renderer (code points 0-255 plus one for every other letter, SDL's UTF-8
   rules), the same soft light picture, light map size and blending.
4. **Picture checks in ctest** (`gpu_pictures_<game>`, a CMake script):
   both examples and the four test games, at the start, along their routes
   and on an iPhone 14 Pro's screen, drawn by the GPU renderer and by SDL's
   classic renderer **on the same interface**, compared with the new
   `px-headless --compare-pictures`. SDL's software renderer is no
   reference: it rounds, clips and rotates its own way (thousands of pixels
   differ by small amounts). Pixel games must match exactly everywhere;
   smooth art exactly at whole scales and within 1 colour step in at most 30
   pixels at an in-between scale, where SDL's own Vulkan, OpenGL and GPU
   renderers differ from each other by 8 to 15 such pixels (we differ from
   SDL's Vulkan renderer by 2). CI on Linux installs Mesa's software Vulkan
   (lavapipe) and sets `PX_GPU_TESTS=required`, so the checks cannot be
   skipped there; elsewhere they skip without a GPU interface. The launcher
   and Studio's smoke test also run on the GPU renderer.
5. **Shaders written once in GLSL**, turned into SPIR-V and MSL by
   `tools/build_shaders.py` (glslang, SPIRV-Cross) and checked in with a
   hash of their sources (a unit test fails when they are stale), so
   building needs no shader tools. For Direct3D 12 the script writes HLSL;
   Visual Studio builds compile it with the Windows SDK's `fxc` (DXBC,
   shader model 5.1), because no Linux tool makes Direct3D byte code and
   the shader compiler DXC is not reachable from here. MinGW builds have
   no Direct3D 12 shaders: the GPU renderer needs Vulkan there.
6. **Chosen by itself, on computers only for now.** "Automatic" uses the
   GPU renderer where a device and the window's swap chain can be made,
   else the classic one, and logs why. Players choose in the menu
   (RENDERER, next start; `renderer=` in settings.txt), Studio in View >
   Renderer, both with `--renderer gpu|classic|auto`; the launcher passes
   the choice to its games. Phones and browsers keep the classic renderer
   until Milestone 37 (ADR 0062 brings it to phones).

## Consequences

- Every computer that runs Vulkan, Direct3D 12 or Metal now draws with our
  own shaders; Milestones 43-46 can add materials, screen effects and
  lights to this renderer.
- Pictures are proven equal only where CI can run both renderers: Linux
  with Mesa's software Vulkan. Direct3D 12 (WARP on the Windows runner)
  and Metal (the macOS runner) run the checks only if the runner offers
  them; real graphics chips have not been tried. The Direct3D 12 shader
  build (fxc) is compiled only in CI's Visual Studio builds.
- An extra full-window texture and copy each frame (a few megabytes and a
  fraction of a millisecond on a real GPU); measured only in software.
- Studio keeps a window-sized frame texture it does not draw into.
- The classic renderer stays, as the fallback and as the reference the
  pictures are compared with; changing how either draws needs the other
  changed too, or the picture checks fail.
