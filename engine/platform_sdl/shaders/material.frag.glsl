#version 450
#extension GL_EXT_control_flow_attributes : require
// Project Pixel's GPU renderer: the shader machine (docs/shaders.md, ADR 0068).
// Creators' shaders are compiled by the engine (engine/shading) into short
// lists of steps; this one shader runs any such list, so a creator's shader
// works the same on Vulkan, Direct3D 12 and Metal and needs no shader
// compiler on the player's device. It draws a sprite's frame (plus its
// margin) into a texture of its own, one picture pixel per pixel, which is
// then drawn like any picture.
//
// Every step copies engine/shading/src/Machine.cpp's arithmetic in the same
// order ("precise": no fused multiply-adds), so the classic renderer, which
// runs that file on the processor, draws the same picture. The step numbers
// are the engine's (shading::Op): tests/test_gpu_shaders.cpp compares each
// "case N: // Name" line below with them.
// Edit this file, then run tools/build_shaders.py.

layout(location = 0) in vec2 inUv;    // this pixel in the texture's pixels (x + 0.5, y + 0.5)
layout(location = 1) in vec4 inColor; // white

layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D picture; // the sprite's picture
// Two blocks: SDL's GPU interface gives each block at most 4 KiB, and the
// steps alone fill one.
layout(set = 3, binding = 0) uniform Steps {
    uvec4 code[256];     // the steps
} program;
layout(set = 3, binding = 1) uniform Material {
    vec4 constants[64];  // the fixed numbers
    vec4 params[8];      // the sprite's params
    vec4 frame;          // the frame in the picture: x, y, width, height (whole pixels)
    vec4 info;           // time, margin, steps, flags (1: smooth picture, 2: premultiply)
    vec4 extent;         // 1 / frame width, 1 / frame height, picture width, picture height
} m;

vec4 r[32];

int wholeOf(float v) {
    return int(clamp(floor(v), -1e9, 1e9));
}

// A picture's bytes as the processor reads them, byte / 255 rounded once
// (Machine.cpp): a graphics chip may turn a byte into a number its own way,
// a last digit apart, which a later rounding can turn into a step of colour
// (screen shaders see pictures of every colour: docs/screen-effects.md). The
// renderer sends the 256 numbers in a block of their own: a table written
// in the shader as a constant array is copied for every pixel by some
// graphics drivers (software Vulkan: five times slower).
layout(set = 3, binding = 2) uniform Bytes {
    vec4 values[64]; // byte b is values[b / 4][b % 4]
} bytes;

float byteValue(float t) {
    int b = clamp(int(floor(t * 255.0 + 0.5)), 0, 255);
    return bytes.values[b >> 2][b & 3];
}

vec4 texelAt(int x, int y) {
    ivec4 f = ivec4(m.frame);
    if (x < f.x || y < f.y || x >= f.x + f.z || y >= f.y + f.w || x < 0 || y < 0 || x >= int(m.extent.z) ||
        y >= int(m.extent.w)) {
        return vec4(0.0);
    }
    vec4 t = texelFetch(picture, ivec2(x, y), 0);
    return vec4(byteValue(t.r), byteValue(t.g), byteValue(t.b), byteValue(t.a));
}

vec4 mixv(vec4 a, vec4 b, float t) {
    precise vec4 v = a + (b - a) * t;
    return v;
}

float mixf(float a, float b, float t) {
    precise float v = a + (b - a) * t;
    return v;
}

vec4 sampleAt(vec2 p) {
    precise float tx = m.frame.x + p.x * m.frame.z;
    precise float ty = m.frame.y + p.y * m.frame.w;
    if ((uint(m.info.w) & 1u) == 0u) {
        return texelAt(wholeOf(tx), wholeOf(ty));
    }
    precise float sx = tx - 0.5;
    precise float sy = ty - 0.5;
    precise float x0 = floor(sx);
    precise float y0 = floor(sy);
    precise float fx = sx - x0;
    precise float fy = sy - y0;
    int ix = wholeOf(x0);
    int iy = wholeOf(y0);
    vec4 a = texelAt(ix, iy);
    vec4 b = texelAt(ix + 1, iy);
    vec4 c = texelAt(ix, iy + 1);
    vec4 d = texelAt(ix + 1, iy + 1);
    return mixv(mixv(a, b, fx), mixv(c, d, fx), fy);
}

uint hashBits(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float randomAt(int ix, int iy) {
    uint h = hashBits(uint(ix) ^ hashBits(uint(iy) + 0x9e3779b9u));
    return float(h >> 8) * (1.0 / 16777216.0);
}

float noise2(float x, float y) {
    precise float fx0 = floor(x);
    precise float fy0 = floor(y);
    precise float fx = x - fx0;
    precise float fy = y - fy0;
    int ix = wholeOf(fx0);
    int iy = wholeOf(fy0);
    float a = randomAt(ix, iy);
    float b = randomAt(ix + 1, iy);
    float c = randomAt(ix, iy + 1);
    float d = randomAt(ix + 1, iy + 1);
    precise float ux = fx * fx * (3.0 - 2.0 * fx);
    precise float uy = fy * fy * (3.0 - 2.0 * fy);
    return mixf(mixf(a, b, ux), mixf(c, d, ux), uy);
}

vec4 wrapAngle(vec4 x) {
    precise vec4 turns = floor(x * 0.15915494309189533577);
    precise vec4 v = x - 6.28318530717958647692 * turns;
    return v;
}

float smoothOne(float e0, float e1, float x) {
    if (e0 == e1) {
        return x < e0 ? 0.0 : 1.0;
    }
    precise float t = clamp((x - e0) / (e1 - e0), 0.0, 1.0);
    precise float v = t * t * (3.0 - 2.0 * t);
    return v;
}

vec4 fetch(uint word) {
    uint index = word & 0xffu;
    uint swizzle = (word >> 8) & 0xffu;
    vec4 v = vec4(0.0);
    if (index < 32u) {
        v = r[index];
    } else if (index < 96u) {
        v = m.constants[index - 32u];
    } else if (index < 104u) {
        v = m.params[index - 96u];
    }
    return vec4(v[swizzle & 3u], v[(swizzle >> 2) & 3u], v[(swizzle >> 4) & 3u], v[(swizzle >> 6) & 3u]);
}

float keepOne(float v) {
    precise float kept = clamp(v, -1e18, 1e18);
    return abs(kept) < 1.17549435e-38 ? 0.0 : kept;
}

// The normal maps' shading program (engine/render/src/NormalLighting.cpp),
// flag 4: the 32 steps the engine compiles it to, written out here in the
// same order with the same arithmetic and each value kept as a step keeps
// it, so the result is the same as running the steps; reading the steps one
// by one is slow on graphics chips that are programs (SwiftShader on the
// Android emulator, lavapipe). Light: params[0] (x, y, height, 1 for the
// sun), the sun's direction: params[1].
float normalShade(vec4 c, vec2 pixel) {
    vec4 light = m.params[0];
    vec4 sun = m.params[1];
    precise float nx = keepOne(keepOne(c.x * 2.0) - 1.0);
    precise float ny = keepOne(1.0 - keepOne(c.y * 2.0));
    precise float nz = keepOne(keepOne(c.z * 2.0) - 1.0);
    precise float tx = keepOne(light.x - pixel.x);
    precise float ty = keepOne(light.y - pixel.y);
    precise float tz = keepOne(light.z);
    // Sums worked out into precise values first: never fused.
    precise float mx = tx + (sun.x - tx) * light.w;
    precise float my = ty + (sun.y - ty) * light.w;
    precise float mz = tz + (sun.z - tz) * light.w;
    tx = keepOne(mx);
    ty = keepOne(my);
    tz = keepOne(mz);
    precise float d1 = (nx * tx + ny * ty) + nz * tz;
    precise float facing = keepOne(d1);
    facing = keepOne(max(facing, 0.0));
    precise float d2 = (nx * nx + ny * ny) + nz * nz;
    precise float nn = keepOne(d2);
    nn = keepOne(nn > 0.0 ? sqrt(nn) : 0.0);
    precise float d3 = (tx * tx + ty * ty) + tz * tz;
    precise float tt = keepOne(d3);
    tt = keepOne(tt > 0.0 ? sqrt(tt) : 0.0);
    precise float lengths = keepOne(nn * tt);
    lengths = keepOne(max(lengths, 0.000001));
    precise float f = keepOne(lengths == 0.0 ? 0.0 : facing / lengths);
    return c.z < 0.25 ? 1.0 : f;
}

void main() {
    precise vec2 pixel = floor(inUv) - vec2(m.info.y) + vec2(0.5);
    precise vec2 uv = pixel * m.extent.xy;
    if ((uint(m.info.w) & 4u) != 0u) {
        float f = normalShade(sampleAt(uv), pixel);
        precise float shade = floor(clamp(f, 0.0, 1.0) * 255.0 + 0.5) / 255.0;
        outColor = vec4(shade, shade, shade, 1.0) * inColor;
        return;
    }
    r[0] = sampleAt(uv);
    r[1] = vec4(uv, pixel);
    r[2] = vec4(m.frame.zw, m.extent.xy);
    r[3] = vec4(m.info.x, 0.0, 0.0, 0.0);
    for (int i = 4; i < 32; ++i) {
        r[i] = vec4(0.0);
    }
    int steps = int(m.info.z);
    [[dont_unroll]] for (int i = 0; i < 256; ++i) {
        if (i >= steps) {
            break;
        }
        uvec4 s = program.code[i];
        uint op = s.x & 0xffu;
        uint dst = (s.x >> 8) & 0xffu;
        uint mask = (s.x >> 16) & 0xfu;
        vec4 a = fetch(s.y);
        vec4 b = fetch(s.z);
        vec4 c = fetch(s.w);
        vec4 zero = vec4(0.0);
        precise vec4 v = zero;
        switch (op) {
        case 0u: // Mov
            v = a;
            break;
        case 1u: // Add
            v = a + b;
            break;
        case 2u: // Sub
            v = a - b;
            break;
        case 3u: // Mul
            v = a * b;
            break;
        case 4u: // Div
            v = mix(a / b, zero, equal(b, zero));
            break;
        case 5u: // Mod
            v = mix(a - b * floor(a / b), zero, equal(b, zero));
            break;
        case 6u: // Pow
            v = mix(zero, pow(a, b), greaterThan(a, zero));
            break;
        case 7u: // Min
            v = min(a, b);
            break;
        case 8u: // Max
            v = max(a, b);
            break;
        case 9u: // Atan2
            v = mix(atan(a, b), zero, equal(abs(a) + abs(b), zero));
            break;
        case 10u: // Step
            v = vec4(not(lessThan(b, a)));
            break;
        case 11u: // Less
            v = vec4(lessThan(a, b));
            break;
        case 12u: // LessEqual
            v = vec4(lessThanEqual(a, b));
            break;
        case 13u: // Equal
            v = vec4(equal(a, b));
            break;
        case 14u: // NotEqual
            v = vec4(notEqual(a, b));
            break;
        case 15u: // And
            v = vec4(notEqual(a, zero)) * vec4(notEqual(b, zero));
            break;
        case 16u: // Or
            v = max(vec4(notEqual(a, zero)), vec4(notEqual(b, zero)));
            break;
        case 17u: // Not
            v = vec4(equal(a, zero));
            break;
        case 18u: // Neg
            v = -a;
            break;
        case 19u: // Abs
            v = abs(a);
            break;
        case 20u: // Floor
            v = floor(a);
            break;
        case 21u: // Ceil
            v = ceil(a);
            break;
        case 22u: // Fract
            v = a - floor(a);
            break;
        case 23u: // Round
            v = floor(a + 0.5);
            break;
        case 24u: // Sign
            v = vec4(greaterThan(a, zero)) - vec4(lessThan(a, zero));
            break;
        case 25u: // Sqrt
            v = mix(zero, sqrt(max(a, zero)), greaterThan(a, zero));
            break;
        case 26u: // Exp
            v = exp(a);
            break;
        case 27u: // Log
            v = mix(zero, log(max(a, vec4(1.17549435e-38))), greaterThan(a, zero));
            break;
        case 28u: // Sin
            v = sin(wrapAngle(a));
            break;
        case 29u: // Cos
            v = cos(wrapAngle(a));
            break;
        case 30u: // Tan
            v = tan(wrapAngle(a));
            break;
        case 31u: // Asin
            v = asin(clamp(a, -1.0, 1.0));
            break;
        case 32u: // Acos
            v = acos(clamp(a, -1.0, 1.0));
            break;
        case 33u: // Atan
            v = atan(a);
            break;
        case 34u: // Mix
            v = a + (b - a) * c;
            break;
        case 35u: // Clamp
            v = min(max(a, b), c);
            break;
        case 36u: // Smoothstep
            v = vec4(smoothOne(a.x, b.x, c.x), smoothOne(a.y, b.y, c.y), smoothOne(a.z, b.z, c.z),
                     smoothOne(a.w, b.w, c.w));
            break;
        case 37u: // Select
            v = mix(c, b, notEqual(a, zero));
            break;
        case 38u: // Dot2
            v = vec4(a.x * b.x + a.y * b.y);
            break;
        case 39u: // Dot3
            v = vec4((a.x * b.x + a.y * b.y) + a.z * b.z);
            break;
        case 40u: // Dot4
            v = vec4(((a.x * b.x + a.y * b.y) + a.z * b.z) + a.w * b.w);
            break;
        case 41u: // Sample
            v = sampleAt(a.xy);
            break;
        case 42u: // Random
            v = vec4(randomAt(wholeOf(a.x), wholeOf(a.y)));
            break;
        case 43u: // Noise
            v = vec4(noise2(a.x, a.y));
            break;
        default:
            break;
        }
        // Kept between -1e18 and 1e18, tiny values 0 (as Machine.cpp's keep()).
        precise vec4 kept = clamp(v, vec4(-1e18), vec4(1e18));
        kept = mix(kept, zero, lessThan(abs(kept), vec4(1.17549435e-38)));
        if (dst < 32u) {
            vec4 old = r[dst];
            r[dst] = vec4((mask & 1u) != 0u ? kept.x : old.x, (mask & 2u) != 0u ? kept.y : old.y,
                          (mask & 4u) != 0u ? kept.z : old.z, (mask & 8u) != 0u ? kept.w : old.w);
        }
    }
    precise vec4 color = clamp(r[0], 0.0, 1.0);
    if ((uint(m.info.w) & 2u) != 0u) {
        color.rgb = color.rgb * color.a;
    }
    // Whole steps of colour, worked out here (not by the texture's own
    // rounding, which differs between chips at exact halves).
    precise vec4 steps255 = floor(color * 255.0 + 0.5) / 255.0;
    outColor = steps255 * inColor;
}
