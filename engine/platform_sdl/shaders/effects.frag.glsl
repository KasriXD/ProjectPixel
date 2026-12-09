#version 450
// Project Pixel's GPU renderer: screen effects (docs/screen-effects.md, ADR
// 0069). Each effect is a few passes over pictures of the whole screen (the
// engine plans them: render::planEffects); this shader runs one pass,
// writing one pixel of its picture.
//
// Every pass copies engine/render/src/EffectsMachine.cpp's arithmetic in the
// same order ("precise": no fused multiply-adds), with colours as whole
// numbers from 0 to 255 between passes, so the classic renderer and browsers,
// which run that file on the processor, make the same picture. The pass
// numbers are the engine's (render::EffectPassMode): tests/test_gpu_shaders.cpp
// compares each "case N: // Name" line below with them.
// Edit this file, then run tools/build_shaders.py.

layout(location = 0) in vec2 inUv;    // this pixel in the picture's pixels (x + 0.5, y + 0.5)
layout(location = 1) in vec4 inColor; // white

layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D pictureA;    // the picture the pass reads
layout(set = 2, binding = 1) uniform sampler2D pictureB;    // glow: the picture before the glow
layout(set = 2, binding = 2) uniform sampler2D lookupTable; // colour grading's look-up picture
layout(set = 3, binding = 0) uniform Effect {
    ivec4 info;      // the pass's mode, then nothing
    vec4 params[96]; // its numbers (render::EffectPass::params)
} e;

float P(int i) {
    return e.params[i >> 2][i & 3];
}

// A pixel's colour (0 to 255), edges repeating.
vec3 fetchA(int x, int y) {
    ivec2 s = textureSize(pictureA, 0);
    ivec2 at = clamp(ivec2(x, y), ivec2(0), s - ivec2(1));
    return floor(texelFetch(pictureA, at, 0).rgb * 255.0 + 0.5);
}

vec3 fetchB(int x, int y) {
    ivec2 s = textureSize(pictureB, 0);
    ivec2 at = clamp(ivec2(x, y), ivec2(0), s - ivec2(1));
    return floor(texelFetch(pictureB, at, 0).rgb * 255.0 + 0.5);
}

float mixf(float a, float b, float t) {
    precise float v = a + (b - a) * t;
    return v;
}

vec3 mix3(vec3 a, vec3 b, float t) {
    precise vec3 v = a + (b - a) * t;
    return v;
}

// The four nearest pixels to a point (pixel middles at + 0.5), mixed.
vec3 bilinear(float px, float py) {
    precise float sx = px - 0.5;
    precise float sy = py - 0.5;
    precise float x0 = floor(sx);
    precise float y0 = floor(sy);
    precise float fx = sx - x0;
    precise float fy = sy - y0;
    int ix = int(clamp(x0, -1.0, 1e8));
    int iy = int(clamp(y0, -1.0, 1e8));
    vec3 a = fetchA(ix, iy);
    vec3 b = fetchA(ix + 1, iy);
    vec3 c = fetchA(ix, iy + 1);
    vec3 d = fetchA(ix + 1, iy + 1);
    return mix3(mix3(a, b, fx), mix3(c, d, fx), fy);
}

// The input read at this pixel of a picture of the output's size (P(0), P(1): their ratio).
vec3 larger(ivec2 at) {
    precise float px = (float(at.x) + 0.5) * P(0);
    precise float py = (float(at.y) + 0.5) * P(1);
    return bilinear(px, py);
}

uint mixBits(uint h) {
    h ^= h >> 15;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    h *= 0xc2b2ae35u;
    h ^= h >> 16;
    return h;
}

float hash2(int x, int y) {
    uint h = mixBits(uint(x) * 0x27d4eb2du + uint(y) * 0x165667b1u);
    return float(h >> 8) * (1.0 / 16777216.0);
}

float hash3(int x, int y, uint z) {
    uint h = mixBits((uint(x) * 0x27d4eb2du) ^ (uint(y) * 0x165667b1u) ^ (z * 0x9e3779b9u));
    return float(h >> 8) * (1.0 / 16777216.0);
}

float valueNoise(float x, float y) {
    precise float x0 = floor(x);
    precise float y0 = floor(y);
    precise float fx = x - x0;
    precise float fy = y - y0;
    int ix = int(clamp(x0, -1e8, 1e8));
    int iy = int(clamp(y0, -1e8, 1e8));
    precise float ux = fx * fx * (3.0 - 2.0 * fx);
    precise float uy = fy * fy * (3.0 - 2.0 * fy);
    precise float top = mixf(hash2(ix, iy), hash2(ix + 1, iy), ux);
    precise float bottom = mixf(hash2(ix, iy + 1), hash2(ix + 1, iy + 1), ux);
    return mixf(top, bottom, uy);
}

// render::effectSin: the sine as a polynomial, the same everywhere.
float effectSin(float x) {
    precise float turns = floor(x * 0.15915494309189533577 + 0.5);
    precise float a = x - turns * 6.28318530717958647692;
    if (a > 1.57079632679489661923) a = 3.14159265358979323846 - a;
    if (a < -1.57079632679489661923) a = -3.14159265358979323846 - a;
    precise float a2 = a * a;
    precise float s = -2.5052108385441718775e-8;
    s = s * a2 + 2.7557319223985890653e-6;
    s = s * a2 - 1.9841269841269841270e-4;
    s = s * a2 + 8.3333333333333333333e-3;
    s = s * a2 - 1.6666666666666666667e-1;
    s = s * a2;
    precise float r = a + a * s;
    return r;
}

vec3 takeBright(int x, int y, bool bright) {
    precise vec3 t = fetchA(x, y);
    if (bright) {
        int l = int(max(t.r, max(t.g, t.b)));
        float f = P(128 + l);
        t = t * f;
    }
    return t;
}

vec3 blur(ivec2 at, bool across) {
    int taps = int(P(0));
    precise vec3 s = vec3(0.0);
    for (int i = -taps; i <= taps; ++i) {
        vec3 t = across ? fetchA(at.x + i, at.y) : fetchA(at.x, at.y + i);
        float w = P(128 + i + taps);
        s = s + w * t;
    }
    return s;
}

vec3 tableAt(int r, int g, int b, int n) {
    return floor(texelFetch(lookupTable, ivec2(b * n + r, g), 0).rgb * 255.0 + 0.5);
}

void split(float v, float scale, int n, out int i, out float f) {
    precise float s = v * scale;
    float whole = floor(s);
    i = min(int(whole), n - 2);
    precise float rest = s - float(i);
    f = rest;
}

vec3 lookUp(int n, vec3 c, float scale) {
    int ri;
    int gi;
    int bi;
    float rf;
    float gf;
    float bf;
    split(c.r, scale, n, ri, rf);
    split(c.g, scale, n, gi, gf);
    split(c.b, scale, n, bi, bf);
    vec3 c00 = mix3(tableAt(ri, gi, bi, n), tableAt(ri + 1, gi, bi, n), rf);
    vec3 c10 = mix3(tableAt(ri, gi + 1, bi, n), tableAt(ri + 1, gi + 1, bi, n), rf);
    vec3 c01 = mix3(tableAt(ri, gi, bi + 1, n), tableAt(ri + 1, gi, bi + 1, n), rf);
    vec3 c11 = mix3(tableAt(ri, gi + 1, bi + 1, n), tableAt(ri + 1, gi + 1, bi + 1, n), rf);
    return mix3(mix3(c00, c10, gf), mix3(c01, c11, gf), bf);
}

vec3 grade(ivec2 at) {
    vec3 c = fetchA(at.x, at.y);
    precise float vr = c.r * P(0) + P(4);
    precise float vg = c.g * P(1) + P(5);
    precise float vb = c.b * P(2) + P(6);
    precise vec3 o = vec3((P(8) * vr + P(9) * vg) + P(10) * vb, (P(12) * vr + P(13) * vg) + P(14) * vb,
                          (P(16) * vr + P(17) * vg) + P(18) * vb);
    o = clamp(o, 0.0, 255.0);
    int n = int(P(21));
    if (n >= 2 && textureSize(lookupTable, 0) == ivec2(n * n, n)) o = lookUp(n, o, P(22));
    return vec3(mixf(c.r, o.r, P(20)), mixf(c.g, o.g, P(20)), mixf(c.b, o.b, P(20)));
}

vec3 distort(ivec2 at) {
    int kind = int(P(0));
    precise float fx = float(at.x) + 0.5;
    precise float fy = float(at.y) + 0.5;
    precise float sx = fx;
    precise float sy = fy;
    if (kind == 0) {
        sx = fx + P(1) * effectSin(fy * P(2) + P(3));
    } else if (kind == 1) {
        precise float dx = fx - P(4);
        precise float dy = fy - P(5);
        precise float r = sqrt(dx * dx + dy * dy);
        precise float m = P(1) * effectSin(r * P(2) - P(3)) / max(r, 1.0);
        sx = fx + dx * m;
        sy = fy + dy * m;
    } else if (kind == 2) {
        precise float nx = fx * P(2);
        precise float ny = fy * P(2) + P(3);
        float n1 = valueNoise(nx, ny);
        float n2 = valueNoise(nx + 17.0, ny);
        sx = fx + P(1) * (n1 * 2.0 - 1.0);
        sy = fy + P(1) * (n2 * 2.0 - 1.0) * 0.5;
    } else {
        precise float dx = fx - P(4);
        precise float dy = fy - P(5);
        precise float q = (dx * dx + dy * dy) * P(6);
        if (q < 1.0) {
            precise float k = 1.0 - q;
            precise float f = 1.0 - P(1) * k * k;
            sx = P(4) + dx * f;
            sy = P(5) + dy * f;
        }
    }
    return bilinear(sx, sy);
}

vec3 retro(ivec2 at) {
    uint frame = uint(P(12));
    precise float fx = float(at.x) + 0.5;
    precise float fy = float(at.y) + 0.5;
    precise float u = fx * P(10) - 1.0;
    precise float v = fy * P(11) - 1.0;
    precise float r2 = u * u + v * v;
    precise float k = 1.0 + P(0) * r2;
    precise float cu = u * k;
    precise float cv = v * k;
    if (cu < -1.0 || cu > 1.0 || cv < -1.0 || cv > 1.0) return vec3(0.0);
    precise float sx = (cu + 1.0) * P(13);
    precise float sy = (cv + 1.0) * P(14);
    precise vec3 c;
    if (P(1) > 0.0) {
        precise float ox = cu * P(1);
        precise float oy = cv * P(1);
        c.r = bilinear(sx + ox, sy + oy).r;
        c.g = bilinear(sx, sy).g;
        c.b = bilinear(sx - ox, sy - oy).b;
    } else {
        c = bilinear(sx, sy);
    }
    if (P(4) > 0.0) {
        int column = at.x % 3;
        precise float dim = 1.0 - P(4);
        c = c * vec3(column == 0 ? 1.0 : dim, column == 1 ? 1.0 : dim, column == 2 ? 1.0 : dim);
    }
    if (P(2) > 0.0) {
        precise float t = sy * P(3);
        precise float fr = t - floor(t);
        precise float d = abs(fr * 2.0 - 1.0);
        precise float line = 1.0 - P(2) * (d * d);
        c = c * line;
    }
    if (P(5) > 0.0) {
        precise float vg = min(r2 * 0.5, 1.0);
        precise float f = 1.0 - P(5) * (vg * vg);
        c = c * f;
    }
    c = c * P(7);
    if (P(6) > 0.0) {
        precise float n = (hash3(at.x, at.y, frame) - 0.5) * P(6);
        c = c + n;
    }
    if (P(8) > 0.0) {
        c = clamp(c, 0.0, 255.0);
        c = floor(c * P(8) + 0.5) * P(9);
    }
    return c;
}

void main() {
    ivec2 at = ivec2(floor(inUv));
    precise vec3 c = vec3(0.0);
    switch (e.info.x) {
    case 1: // Down
    {
        bool bright = P(0) > 0.5;
        ivec2 s = textureSize(pictureA, 0);
        int x0 = 2 * at.x;
        int x1 = min(x0 + 1, s.x - 1);
        int y0 = 2 * at.y;
        int y1 = min(y0 + 1, s.y - 1);
        vec3 a = takeBright(x0, y0, bright);
        vec3 b = takeBright(x1, y0, bright);
        vec3 cc = takeBright(x0, y1, bright);
        vec3 d = takeBright(x1, y1, bright);
        c = (((a + b) + cc) + d) * 0.25;
        break;
    }
    case 2: // BlurX
        c = blur(at, true);
        break;
    case 3: // BlurY
        c = blur(at, false);
        break;
    case 4: // Up
        c = larger(at);
        break;
    case 5: // GlowAdd
    {
        vec3 g = larger(at);
        vec3 b = fetchB(at.x, at.y);
        c = b + g * vec3(P(4), P(5), P(6));
        break;
    }
    case 6: // Grade
        c = grade(at);
        break;
    case 7: // Distort
        c = distort(at);
        break;
    case 8: // Retro
        c = retro(at);
        break;
    case 9: // Shader (never here: the shader machine, material.frag.glsl, runs it)
    default:
        c = fetchA(at.x, at.y);
        break;
    }
    precise vec3 whole = clamp(floor(c + 0.5), 0.0, 255.0);
    outColor = vec4(whole / 255.0, 1.0) * inColor;
}
