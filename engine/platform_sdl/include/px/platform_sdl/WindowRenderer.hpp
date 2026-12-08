#pragma once

#include "px/render/Renderer2D.hpp"

#include <cstdint>
#include <string>
#include <vector>

struct SDL_Renderer;
struct SDL_Surface;
struct SDL_Texture;

namespace px::platform {

// What a window needs from a renderer besides drawing games (IRenderer2D):
// drawing into textures (Studio's views), reading pictures back
// (screenshots), and SDL textures for Dear ImGui (the launcher, Studio).
// Two renderers have it (docs/gpu-renderer.md): SdlRenderer2D, "classic",
// on SDL's own 2D renderer, and GpuRenderer2D on SDL's GPU interface.
class WindowRenderer : public render::IRenderer2D {
public:
    // The SDL renderer that shows the window (Dear ImGui draws with it).
    [[nodiscard]] virtual SDL_Renderer* sdlRenderer() const = 0;

    // Render targets (used by Studio's viewport). createRenderTarget returns a
    // texture that can be drawn into after setRenderTarget(handle) and then
    // drawn like any texture; setRenderTarget(kNoTexture) draws to the window
    // again. kNoTexture on failure.
    [[nodiscard]] virtual render::TextureHandle createRenderTarget(Vec2i size) = 0;
    virtual bool setRenderTarget(render::TextureHandle target) = 0;
    // What was drawn so far on the current render target, or on the game's
    // area of the window (like SDL_RenderReadPixels(renderer, nullptr));
    // the caller destroys it. Null on failure, with the reason logged.
    [[nodiscard]] virtual SDL_Surface* readPixels() = 0;
    // The same as a PNG; empty on failure.
    [[nodiscard]] std::vector<std::uint8_t> readPixelsPng();
    // The SDL texture behind a handle (for Dear ImGui), or nullptr.
    [[nodiscard]] virtual SDL_Texture* sdlTexture(render::TextureHandle texture) = 0;
    // Sends what was drawn so far to the graphics chip (before Dear ImGui
    // shows a render target). The classic renderer has nothing to send.
    virtual void flush() {}

    // For logs and settings: "classic (opengl)", "GPU (vulkan)".
    [[nodiscard]] virtual std::string name() const = 0;
    [[nodiscard]] virtual bool gpu() const = 0;
};

} // namespace px::platform
