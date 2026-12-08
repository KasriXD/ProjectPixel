#pragma once

#include "px/assets/Image.hpp"
#include "px/core/Math.hpp"

#include <cstdint>
#include <vector>

// Mipmaps (docs/high-resolution.md#mipmaps): smaller copies of a smooth
// picture, each half the size of the one before. A picture drawn much smaller
// than it is (a 1280 x 720 game on a small phone) is drawn from the copy
// nearest its size on the screen, so it shrinks cleanly instead of
// sparkling and flickering as it moves.
//
// They are made on the processor, the same way for both renderers
// (ADR 0063): graphics chips make their own mipmaps in their own ways, and
// SDL's classic renderer has none, so the two renderers could not draw the
// same pictures otherwise. Pixel-art pictures (nearest filtering) get none:
// they are drawn exactly as before.
namespace px::assets {

// The picture and up to 7 smaller copies (down to 1/128 of its size).
inline constexpr int kMaxMipLevels = 8;

// Half the size (each side rounded down, at least 1). Each new pixel is the
// average of the 2 x 2 old pixels it covers (2 or 3 on an odd side), weighted
// by how opaque they are: see-through pixels lend no colour, so a smooth
// picture's edges do not darken as it shrinks.
[[nodiscard]] Image halveImage(const Image& image);

// The smaller copies of `image` (not `image` itself), each half the one
// before, until both sides are 1 or there are `levels` - 1 of them.
[[nodiscard]] std::vector<Image> makeMipLevels(const Image& image, int levels = kMaxMipLevels);

// The sizes the copies of a `size` picture have (as makeMipLevels makes them).
[[nodiscard]] std::vector<Vec2i> mipLevelSizes(Vec2i size, int levels = kMaxMipLevels);

// The bytes a picture takes in memory (4 a pixel), with its copies if it has them.
[[nodiscard]] std::uint64_t textureBytes(Vec2i size, bool mipmapped);

// Which picture to draw from: 0 for the picture itself, n for the n-th copy.
// The smallest copy that still has a pixel for every window pixel the drawing
// covers, so nothing gets blurrier than the screen can show. `source` is the
// part of the picture drawn (empty: all of it), `dest` where it goes in game
// pixels, `scale` the window pixels per game pixel (the renderer's scale);
// `count` is how many copies there are.
[[nodiscard]] int mipLevelFor(const Rect& source, Vec2i size, const Rect& dest, Vec2 scale, int count);

// The same part of the picture in a copy of size `levelSize` (empty stays empty: all of it).
[[nodiscard]] Rect mipSource(const Rect& source, Vec2i size, Vec2i levelSize);

} // namespace px::assets
