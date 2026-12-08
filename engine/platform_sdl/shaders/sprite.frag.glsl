#version 450
// Project Pixel's GPU renderer (docs/gpu-renderer.md): the picture times the
// tint. Plain rectangles use a white 1 x 1 picture, so they are the tint.
// Edit this file, then run tools/build_shaders.py.

layout(location = 0) in vec2 inUv;
layout(location = 1) in vec4 inColor;

layout(location = 0) out vec4 outColor;

// SDL's GPU interface keeps a fragment shader's pictures in descriptor set 2.
layout(set = 2, binding = 0) uniform sampler2D picture;

void main() {
    outColor = texture(picture, inUv) * inColor;
}
