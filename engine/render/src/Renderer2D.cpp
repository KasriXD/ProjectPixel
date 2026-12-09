#include "px/render/Renderer2D.hpp"

namespace px::render {

void IRenderer2D::bakeMaterial(const MaterialBake& bake) {
    // On the processor (the classic renderer, browsers): the same shader
    // machine the GPU renderer runs, then the picture sent to the texture.
    if (bake.program == nullptr || bake.image == nullptr || bake.target == kNoTexture) return;
    const shading::Picture picture{bake.image->pixels.data(), bake.image->width, bake.image->height};
    assets::Image out;
    shading::bake(*bake.program, picture, bake.settings, out.pixels);
    out.width = bake.settings.frame.w + 2 * bake.program->margin;
    out.height = bake.settings.frame.h + 2 * bake.program->margin;
    if (out.width <= 0 || out.height <= 0) return;
    updateTexture(bake.target, out);
}

} // namespace px::render
