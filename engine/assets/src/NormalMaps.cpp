#include "px/assets/NormalMaps.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace px::assets {

namespace {

constexpr std::uint8_t kSolid = 128; // pixels at least this opaque are part of the shape

std::size_t at(int x, int y, int width) {
    return static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
}

// How far each pixel of the shape is from its outline, in picture pixels
// (a two-pass chamfer: 1 straight, 1.41 across; see-through pixels are 0 and
// the picture's border counts as outside).
std::vector<float> outlineDistance(const Image& picture, bool wrap) {
    const int w = picture.width;
    const int h = picture.height;
    constexpr float kFar = 1e9f;
    constexpr float kAcross = 1.41421356f;
    std::vector<float> d(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            d[at(x, y, w)] = picture.pixels[at(x, y, w) * 4 + 3] >= kSolid ? kFar : 0.0f;
        }
    }
    // Tiles (wrap): the cell's edges join the opposite ones, as tiles laid side by side.
    const auto get = [&](int x, int y) {
        if (wrap) return d[at((x + w) % w, (y + h) % h, w)];
        return x < 0 || y < 0 || x >= w || y >= h ? 0.0f : d[at(x, y, w)];
    };
    for (int round = 0; round < (wrap ? 2 : 1); ++round) {
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                float& v = d[at(x, y, w)];
                if (v == 0.0f) continue;
                v = std::min({v, get(x - 1, y) + 1.0f, get(x, y - 1) + 1.0f, get(x - 1, y - 1) + kAcross,
                              get(x + 1, y - 1) + kAcross});
            }
        }
        for (int y = h - 1; y >= 0; --y) {
            for (int x = w - 1; x >= 0; --x) {
                float& v = d[at(x, y, w)];
                if (v == 0.0f) continue;
                v = std::min({v, get(x + 1, y) + 1.0f, get(x, y + 1) + 1.0f, get(x + 1, y + 1) + kAcross,
                              get(x - 1, y + 1) + kAcross});
            }
        }
    }
    // A cell with nothing see-through: no outline (flat but for its bumps).
    for (float& v : d) {
        if (v >= kFar) v = 64.0f;
    }
    return d;
}

std::uint8_t toByte(float v) {
    return static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround((v + 1.0f) * 127.5f)), 0, 255));
}

Image normalsOf(const Image& picture, const NormalMapSettings& settings, bool wrap) {
    Image out;
    out.width = picture.width;
    out.height = picture.height;
    const int w = picture.width;
    const int h = picture.height;
    if (w <= 0 || h <= 0 || picture.pixels.size() < static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u) {
        out.width = 0;
        out.height = 0;
        return out;
    }
    out.pixels.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u, 0);

    // The shape's height at each pixel, 0 (the outline and outside) upwards.
    const float bevel = std::clamp(settings.bevel, 0.0f, 64.0f);
    const float bumps = std::clamp(settings.bumps, 0.0f, 1.0f);
    const std::vector<float> distance = outlineDistance(picture, wrap);
    std::vector<float> height(distance.size(), 0.0f);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const std::size_t i = at(x, y, w);
            if (distance[i] == 0.0f) continue;
            // A rounded edge: steep at the outline, flat on top.
            float edge = 1.0f;
            if (bevel > 0.0f) {
                const float t = std::min(1.0f, (distance[i] - 0.5f) / bevel);
                edge = std::sqrt(std::max(0.0f, 1.0f - (1.0f - t) * (1.0f - t)));
            }
            const std::uint8_t* p = &picture.pixels[i * 4];
            float light = (0.299f * static_cast<float>(p[0]) + 0.587f * static_cast<float>(p[1]) +
                           0.114f * static_cast<float>(p[2])) /
                          255.0f;
            if (settings.invert) light = 1.0f - light;
            height[i] = edge * (bevel > 0.0f ? bevel : 1.0f) * 0.5f + bumps * light * 2.0f;
        }
    }
    // Softened: each pixel of the shape the average of itself and its shape neighbours.
    std::vector<float> soft(height.size());
    for (int round = 0; round < std::clamp(settings.smoothing, 0, 4); ++round) {
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const std::size_t i = at(x, y, w);
                if (distance[i] == 0.0f) {
                    soft[i] = 0.0f;
                    continue;
                }
                float sum = 0.0f;
                float count = 0.0f;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        int nx = x + dx;
                        int ny = y + dy;
                        if (wrap) {
                            nx = (nx + w) % w;
                            ny = (ny + h) % h;
                        }
                        if (nx < 0 || ny < 0 || nx >= w || ny >= h || distance[at(nx, ny, w)] == 0.0f) continue;
                        sum += height[at(nx, ny, w)];
                        count += 1.0f;
                    }
                }
                soft[i] = sum / count;
            }
        }
        height.swap(soft);
    }

    // Slopes (Sobel) to directions: a pixel faces away from where it rises.
    const float strength = std::clamp(settings.strength, 0.1f, 10.0f);
    const auto heightAt = [&](int x, int y) {
        if (wrap) return height[at((x + w) % w, (y + h) % h, w)];
        return x < 0 || y < 0 || x >= w || y >= h ? 0.0f : height[at(x, y, w)];
    };
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const std::size_t i = at(x, y, w);
            std::uint8_t* q = &out.pixels[i * 4];
            const std::uint8_t alpha = picture.pixels[i * 4 + 3];
            q[3] = alpha;
            if (alpha == 0) {
                q[0] = 128;
                q[1] = 128;
                q[2] = 255;
                continue;
            }
            const float dx = (heightAt(x + 1, y - 1) + 2.0f * heightAt(x + 1, y) + heightAt(x + 1, y + 1)) -
                             (heightAt(x - 1, y - 1) + 2.0f * heightAt(x - 1, y) + heightAt(x - 1, y + 1));
            const float dy = (heightAt(x - 1, y + 1) + 2.0f * heightAt(x, y + 1) + heightAt(x + 1, y + 1)) -
                             (heightAt(x - 1, y - 1) + 2.0f * heightAt(x, y - 1) + heightAt(x + 1, y - 1));
            // On the screen: x right, y down, z out.
            float nx = -dx * strength / 8.0f;
            float ny = -dy * strength / 8.0f;
            float nz = 1.0f;
            const float length = std::sqrt(nx * nx + ny * ny + nz * nz);
            nx /= length;
            ny /= length;
            nz /= length;
            q[0] = toByte(nx);
            q[1] = toByte(-ny); // green is up
            q[2] = toByte(nz);
        }
    }
    return out;
}

} // namespace

Image makeNormalMap(const Image& picture, const NormalMapSettings& settings) {
    const int cw = settings.tileWidth;
    const int ch = settings.tileHeight;
    if (cw <= 0 || ch <= 0 || picture.width <= 0 || picture.height <= 0 ||
        picture.pixels.size() <
            static_cast<std::size_t>(picture.width) * static_cast<std::size_t>(picture.height) * 4u) {
        return normalsOf(picture, settings, false);
    }
    // A tileset: each tile on its own, its edges joining the opposite ones.
    Image out;
    out.width = picture.width;
    out.height = picture.height;
    out.pixels.assign(picture.pixels.size(), 0);
    for (int top = 0; top < picture.height; top += ch) {
        for (int left = 0; left < picture.width; left += cw) {
            Image cell;
            cell.width = std::min(cw, picture.width - left);
            cell.height = std::min(ch, picture.height - top);
            cell.pixels.resize(static_cast<std::size_t>(cell.width) * static_cast<std::size_t>(cell.height) * 4u);
            for (int y = 0; y < cell.height; ++y) {
                std::copy_n(&picture.pixels[at(left, top + y, picture.width) * 4],
                            static_cast<std::size_t>(cell.width) * 4u, &cell.pixels[at(0, y, cell.width) * 4]);
            }
            const Image normals = normalsOf(cell, settings, true);
            for (int y = 0; y < cell.height; ++y) {
                std::copy_n(&normals.pixels[at(0, y, cell.width) * 4], static_cast<std::size_t>(cell.width) * 4u,
                            &out.pixels[at(left, top + y, picture.width) * 4]);
            }
        }
    }
    return out;
}

std::array<float, 3> normalOf(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    const float x = static_cast<float>(r) / 127.5f - 1.0f;
    const float y = -(static_cast<float>(g) / 127.5f - 1.0f);
    const float z = static_cast<float>(b) / 127.5f - 1.0f;
    const float length = std::sqrt(x * x + y * y + z * z);
    if (length < 1e-6f) return {0.0f, 0.0f, 1.0f};
    return {x / length, y / length, z / length};
}

} // namespace px::assets
