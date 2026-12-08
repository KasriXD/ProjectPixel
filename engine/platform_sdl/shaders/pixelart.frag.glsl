#version 450
// Project Pixel's GPU renderer (docs/gpu-renderer.md): pixel-art pictures
// drawn at any place, turn or size (docs/smooth-movement.md#pixel-art). Each
// picture pixel stays a sharp square; only where two of them meet inside one
// screen pixel are the two mixed, by how much of the screen pixel each covers.
// So a sprite between two screen pixels, turned or scaled by an odd amount
// neither shimmers (as plain nearest sampling does) nor blurs (as smooth
// sampling does). This is SDL's own "pixel art" scale mode
// (SDL_SCALEMODE_PIXELART, its GetPixelArtUV), the same arithmetic in the
// same order, so the classic renderer draws the same pixels.
// Edit this file, then run tools/build_shaders.py.

layout(location = 0) in vec2 inUv;
layout(location = 1) in vec4 inColor;

layout(location = 0) out vec4 outColor;

// SDL's GPU interface keeps a fragment shader's pictures in descriptor set 2
// and its uniforms in set 3.
layout(set = 2, binding = 0) uniform sampler2D picture; // a smooth (linear) sampler
layout(set = 3, binding = 0) uniform Picture {
    vec4 texelSize; // 1 / width, 1 / height, width, height
} pic;

vec2 pixelArtUv(vec2 uv) {
    // The screen pixel's size in picture pixels, at most one.
    vec2 boxSize = clamp(fwidth(uv) * pic.texelSize.zw, 1e-5, 1.0);
    // Picture pixel coordinates, moved back by half the box.
    vec2 tx = uv * pic.texelSize.zw - 0.5 * boxSize;
    // Inside a picture pixel: its middle. Where the box crosses into the
    // next one: part of the way there, smoothly.
    vec2 txOffset = smoothstep(1.0 - boxSize, vec2(1.0), fract(tx));
    return (floor(tx) + 0.5 + txOffset) * pic.texelSize.xy;
}

void main() {
    vec2 uv = pixelArtUv(inUv);
    outColor = textureGrad(picture, uv, dFdx(inUv), dFdy(inUv)) * inColor;
}
