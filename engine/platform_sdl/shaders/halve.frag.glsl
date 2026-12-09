#version 450
// Project Pixel's GPU renderer: the smaller copies (mipmaps) of a smooth
// shader's picture (docs/shaders.md), made on the graphics chip each time
// the shader works the picture out. Each pixel is the alpha-weighted average
// of the 2 x 2 (at an odd edge, up to 3 x 3) pixels it covers, in whole
// numbers exactly as engine/assets/src/Mipmaps.cpp's halveImage works it out,
// so the classic renderer's copies, made on the processor, are the same.
// Edit this file, then run tools/build_shaders.py.

layout(location = 0) in vec2 inUv;    // this pixel in the copy's pixels (x + 0.5, y + 0.5)
layout(location = 1) in vec4 inColor; // white

layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D picture; // the copy twice as large
layout(set = 3, binding = 0) uniform Sizes {
    ivec4 sizes; // that copy's width and height, then this one's
} s;

void main() {
    ivec2 at = ivec2(floor(inUv));
    int x0 = at.x * s.sizes.x / s.sizes.z;
    int x1 = (at.x + 1) * s.sizes.x / s.sizes.z;
    int y0 = at.y * s.sizes.y / s.sizes.w;
    int y1 = (at.y + 1) * s.sizes.y / s.sizes.w;
    uint alpha = 0u;
    uvec3 weighted = uvec3(0u); // colour times alpha
    uvec3 plain = uvec3(0u);    // for pixels that are see-through everywhere
    uint count = 0u;
    for (int dy = 0; dy < 3; ++dy) {
        for (int dx = 0; dx < 3; ++dx) {
            if (y0 + dy < y1 && x0 + dx < x1) {
                uvec4 p = uvec4(round(texelFetch(picture, ivec2(x0 + dx, y0 + dy), 0) * 255.0));
                weighted += p.rgb * p.a;
                plain += p.rgb;
                alpha += p.a;
                count += 1u;
            }
        }
    }
    count = max(count, 1u);
    uvec3 colour = alpha > 0u ? (weighted + uvec3(alpha / 2u)) / alpha : (plain + uvec3(count / 2u)) / count;
    uint a = (alpha + count / 2u) / count;
    outColor = vec4(vec3(colour), float(a)) / 255.0 * inColor;
}
