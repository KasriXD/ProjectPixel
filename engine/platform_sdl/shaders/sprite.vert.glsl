#version 450
// Project Pixel's GPU renderer (docs/gpu-renderer.md). One shader pair draws
// every sprite, rectangle, letter and light: positions arrive in the target's
// own pixels (0,0 at the top left), colours multiply the picture (a tint).
// Edit this file, then run tools/build_shaders.py (the headers it writes are
// checked into the repository; a test fails when they are older than this).

layout(location = 0) in vec2 inPosition;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec4 inColor;

layout(location = 0) out vec2 outUv;
layout(location = 1) out vec4 outColor;

// SDL's GPU interface keeps a vertex shader's uniforms in descriptor set 1.
// Pixels (from the drawing area's corner) to SDL's normalised device
// coordinates (-1 at the left and the bottom, +1 at the right and the top):
// times (2 / width, -2 / height), plus (-1, 1), the way SDL's own renderers
// do it, so both land on exactly the same pixels. "precise" keeps the
// multiply and the add apart (each rounded, as in SDL's matrix multiply):
// fused into one step, a corner can move by a hair and a smoothly scaled
// picture can change by one colour step in a pixel.
layout(set = 1, binding = 0) uniform Area {
    vec4 transform;
} area;

void main() {
    outUv = inUv;
    outColor = inColor;
    precise vec2 scaled = inPosition * area.transform.xy;
    precise vec2 position = scaled + area.transform.zw;
    gl_Position = vec4(position, 0.0, 1.0);
}
