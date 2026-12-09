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
// (screen shaders see pictures of every colour: docs/screen-effects.md).
const uint kByteBits[256] = uint[](
    0x00000000u, 0x3b808081u, 0x3c008081u, 0x3c40c0c1u, 0x3c808081u, 0x3ca0a0a1u, 0x3cc0c0c1u, 0x3ce0e0e1u,
    0x3d008081u, 0x3d109091u, 0x3d20a0a1u, 0x3d30b0b1u, 0x3d40c0c1u, 0x3d50d0d1u, 0x3d60e0e1u, 0x3d70f0f1u,
    0x3d808081u, 0x3d888889u, 0x3d909091u, 0x3d989899u, 0x3da0a0a1u, 0x3da8a8a9u, 0x3db0b0b1u, 0x3db8b8b9u,
    0x3dc0c0c1u, 0x3dc8c8c9u, 0x3dd0d0d1u, 0x3dd8d8d9u, 0x3de0e0e1u, 0x3de8e8e9u, 0x3df0f0f1u, 0x3df8f8f9u,
    0x3e008081u, 0x3e048485u, 0x3e088889u, 0x3e0c8c8du, 0x3e109091u, 0x3e149495u, 0x3e189899u, 0x3e1c9c9du,
    0x3e20a0a1u, 0x3e24a4a5u, 0x3e28a8a9u, 0x3e2cacadu, 0x3e30b0b1u, 0x3e34b4b5u, 0x3e38b8b9u, 0x3e3cbcbdu,
    0x3e40c0c1u, 0x3e44c4c5u, 0x3e48c8c9u, 0x3e4ccccdu, 0x3e50d0d1u, 0x3e54d4d5u, 0x3e58d8d9u, 0x3e5cdcddu,
    0x3e60e0e1u, 0x3e64e4e5u, 0x3e68e8e9u, 0x3e6cecedu, 0x3e70f0f1u, 0x3e74f4f5u, 0x3e78f8f9u, 0x3e7cfcfdu,
    0x3e808081u, 0x3e828283u, 0x3e848485u, 0x3e868687u, 0x3e888889u, 0x3e8a8a8bu, 0x3e8c8c8du, 0x3e8e8e8fu,
    0x3e909091u, 0x3e929293u, 0x3e949495u, 0x3e969697u, 0x3e989899u, 0x3e9a9a9bu, 0x3e9c9c9du, 0x3e9e9e9fu,
    0x3ea0a0a1u, 0x3ea2a2a3u, 0x3ea4a4a5u, 0x3ea6a6a7u, 0x3ea8a8a9u, 0x3eaaaaabu, 0x3eacacadu, 0x3eaeaeafu,
    0x3eb0b0b1u, 0x3eb2b2b3u, 0x3eb4b4b5u, 0x3eb6b6b7u, 0x3eb8b8b9u, 0x3ebababbu, 0x3ebcbcbdu, 0x3ebebebfu,
    0x3ec0c0c1u, 0x3ec2c2c3u, 0x3ec4c4c5u, 0x3ec6c6c7u, 0x3ec8c8c9u, 0x3ecacacbu, 0x3ecccccdu, 0x3ecececfu,
    0x3ed0d0d1u, 0x3ed2d2d3u, 0x3ed4d4d5u, 0x3ed6d6d7u, 0x3ed8d8d9u, 0x3edadadbu, 0x3edcdcddu, 0x3edededfu,
    0x3ee0e0e1u, 0x3ee2e2e3u, 0x3ee4e4e5u, 0x3ee6e6e7u, 0x3ee8e8e9u, 0x3eeaeaebu, 0x3eececedu, 0x3eeeeeefu,
    0x3ef0f0f1u, 0x3ef2f2f3u, 0x3ef4f4f5u, 0x3ef6f6f7u, 0x3ef8f8f9u, 0x3efafafbu, 0x3efcfcfdu, 0x3efefeffu,
    0x3f008081u, 0x3f018182u, 0x3f028283u, 0x3f038384u, 0x3f048485u, 0x3f058586u, 0x3f068687u, 0x3f078788u,
    0x3f088889u, 0x3f09898au, 0x3f0a8a8bu, 0x3f0b8b8cu, 0x3f0c8c8du, 0x3f0d8d8eu, 0x3f0e8e8fu, 0x3f0f8f90u,
    0x3f109091u, 0x3f119192u, 0x3f129293u, 0x3f139394u, 0x3f149495u, 0x3f159596u, 0x3f169697u, 0x3f179798u,
    0x3f189899u, 0x3f19999au, 0x3f1a9a9bu, 0x3f1b9b9cu, 0x3f1c9c9du, 0x3f1d9d9eu, 0x3f1e9e9fu, 0x3f1f9fa0u,
    0x3f20a0a1u, 0x3f21a1a2u, 0x3f22a2a3u, 0x3f23a3a4u, 0x3f24a4a5u, 0x3f25a5a6u, 0x3f26a6a7u, 0x3f27a7a8u,
    0x3f28a8a9u, 0x3f29a9aau, 0x3f2aaaabu, 0x3f2babacu, 0x3f2cacadu, 0x3f2dadaeu, 0x3f2eaeafu, 0x3f2fafb0u,
    0x3f30b0b1u, 0x3f31b1b2u, 0x3f32b2b3u, 0x3f33b3b4u, 0x3f34b4b5u, 0x3f35b5b6u, 0x3f36b6b7u, 0x3f37b7b8u,
    0x3f38b8b9u, 0x3f39b9bau, 0x3f3ababbu, 0x3f3bbbbcu, 0x3f3cbcbdu, 0x3f3dbdbeu, 0x3f3ebebfu, 0x3f3fbfc0u,
    0x3f40c0c1u, 0x3f41c1c2u, 0x3f42c2c3u, 0x3f43c3c4u, 0x3f44c4c5u, 0x3f45c5c6u, 0x3f46c6c7u, 0x3f47c7c8u,
    0x3f48c8c9u, 0x3f49c9cau, 0x3f4acacbu, 0x3f4bcbccu, 0x3f4ccccdu, 0x3f4dcdceu, 0x3f4ececfu, 0x3f4fcfd0u,
    0x3f50d0d1u, 0x3f51d1d2u, 0x3f52d2d3u, 0x3f53d3d4u, 0x3f54d4d5u, 0x3f55d5d6u, 0x3f56d6d7u, 0x3f57d7d8u,
    0x3f58d8d9u, 0x3f59d9dau, 0x3f5adadbu, 0x3f5bdbdcu, 0x3f5cdcddu, 0x3f5ddddeu, 0x3f5ededfu, 0x3f5fdfe0u,
    0x3f60e0e1u, 0x3f61e1e2u, 0x3f62e2e3u, 0x3f63e3e4u, 0x3f64e4e5u, 0x3f65e5e6u, 0x3f66e6e7u, 0x3f67e7e8u,
    0x3f68e8e9u, 0x3f69e9eau, 0x3f6aeaebu, 0x3f6bebecu, 0x3f6cecedu, 0x3f6dedeeu, 0x3f6eeeefu, 0x3f6feff0u,
    0x3f70f0f1u, 0x3f71f1f2u, 0x3f72f2f3u, 0x3f73f3f4u, 0x3f74f4f5u, 0x3f75f5f6u, 0x3f76f6f7u, 0x3f77f7f8u,
    0x3f78f8f9u, 0x3f79f9fau, 0x3f7afafbu, 0x3f7bfbfcu, 0x3f7cfcfdu, 0x3f7dfdfeu, 0x3f7efeffu, 0x3f800000u);

float byteValue(float t) {
    return uintBitsToFloat(kByteBits[clamp(int(floor(t * 255.0 + 0.5)), 0, 255)]);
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

void main() {
    precise vec2 pixel = floor(inUv) - vec2(m.info.y) + vec2(0.5);
    precise vec2 uv = pixel * m.extent.xy;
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
