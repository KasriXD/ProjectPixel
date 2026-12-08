#include "px/assets/Mipmaps.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace px::assets {

Image halveImage(const Image& image) {
    Image out;
    if (image.width <= 0 || image.height <= 0) return out;
    out.width = std::max(1, image.width / 2);
    out.height = std::max(1, image.height / 2);
    out.pixels.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4);
    for (int y = 0; y < out.height; ++y) {
        // The old rows and columns this pixel covers: every old one belongs to exactly one new one.
        const int y0 = y * image.height / out.height;
        const int y1 = (y + 1) * image.height / out.height;
        for (int x = 0; x < out.width; ++x) {
            const int x0 = x * image.width / out.width;
            const int x1 = (x + 1) * image.width / out.width;
            std::uint64_t alpha = 0;
            std::uint64_t weighted[3] = {0, 0, 0}; // colour times alpha
            std::uint64_t plain[3] = {0, 0, 0};    // for pixels that are see-through everywhere
            std::uint64_t count = 0;
            for (int oy = y0; oy < y1; ++oy) {
                const std::uint8_t* row =
                    &image.pixels[static_cast<std::size_t>(oy) * static_cast<std::size_t>(image.width) * 4];
                for (int ox = x0; ox < x1; ++ox) {
                    const std::uint8_t* p = row + static_cast<std::size_t>(ox) * 4;
                    for (int c = 0; c < 3; ++c) {
                        weighted[c] += static_cast<std::uint64_t>(p[c]) * p[3];
                        plain[c] += p[c];
                    }
                    alpha += p[3];
                    ++count;
                }
            }
            std::uint8_t* q = &out.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(out.width) +
                                           static_cast<std::size_t>(x)) *
                                          4];
            for (int c = 0; c < 3; ++c) {
                q[c] = static_cast<std::uint8_t>(alpha > 0 ? (weighted[c] + alpha / 2) / alpha
                                                           : (plain[c] + count / 2) / count);
            }
            q[3] = static_cast<std::uint8_t>((alpha + count / 2) / count);
        }
    }
    return out;
}

std::vector<Image> makeMipLevels(const Image& image, int levels) {
    std::vector<Image> out;
    const Image* last = &image;
    for (int i = 1; i < levels; ++i) {
        if (last->width <= 1 && last->height <= 1) break;
        out.push_back(halveImage(*last));
        last = &out.back();
    }
    return out;
}

std::vector<Vec2i> mipLevelSizes(Vec2i size, int levels) {
    std::vector<Vec2i> out;
    for (int i = 1; i < levels; ++i) {
        if (size.x <= 1 && size.y <= 1) break;
        size = {std::max(1, size.x / 2), std::max(1, size.y / 2)};
        out.push_back(size);
    }
    return out;
}

std::uint64_t textureBytes(Vec2i size, bool mipmapped) {
    const auto bytes = [](Vec2i s) {
        return static_cast<std::uint64_t>(std::max(s.x, 0)) * static_cast<std::uint64_t>(std::max(s.y, 0)) * 4u;
    };
    std::uint64_t total = bytes(size);
    if (mipmapped) {
        for (const Vec2i level : mipLevelSizes(size))
            total += bytes(level);
    }
    return total;
}

int mipLevelFor(const Rect& source, Vec2i size, const Rect& dest, Vec2 scale, int count) {
    if (count <= 0) return 0;
    const float sw = source.empty() ? static_cast<float>(size.x) : source.w;
    const float sh = source.empty() ? static_cast<float>(size.y) : source.h;
    const float dw = std::abs(dest.w * scale.x);
    const float dh = std::abs(dest.h * scale.y);
    if (!(dw > 0.0f) || !(dh > 0.0f) || !(sw > 0.0f) || !(sh > 0.0f)) return 0;
    // Picture pixels per window pixel, on the side that shrinks least.
    const float ratio = std::min(sw / dw, sh / dh);
    if (!(ratio >= 2.0f)) return 0;
    // The whole-number part of log2(ratio), exactly (no rounding of a logarithm).
    return std::min(std::ilogb(ratio), count);
}

Rect mipSource(const Rect& source, Vec2i size, Vec2i levelSize) {
    if (source.empty() || size.x <= 0 || size.y <= 0) return source;
    const float kx = static_cast<float>(levelSize.x) / static_cast<float>(size.x);
    const float ky = static_cast<float>(levelSize.y) / static_cast<float>(size.y);
    return {source.x * kx, source.y * ky, source.w * kx, source.h * ky};
}

} // namespace px::assets
