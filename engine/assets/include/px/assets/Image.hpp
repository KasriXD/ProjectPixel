#pragma once

#include "px/core/Result.hpp"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace px::assets {

// Decoded image: 8-bit RGBA, rows top to bottom, no padding.
struct Image {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;
};

// Uploaded assets are untrusted; dimensions are checked before decoding so a
// tiny file cannot request a huge allocation.
struct ImageLimits {
    int maxWidth = 8192;
    int maxHeight = 8192;
};

// Decodes PNG, JPEG, BMP or TGA bytes. sourceName is used in error messages.
[[nodiscard]] Result<Image> decodeImage(std::span<const std::uint8_t> bytes, std::string_view sourceName,
                                        ImageLimits limits = {});

// Writes an image as PNG.
[[nodiscard]] Result<std::vector<std::uint8_t>> encodePng(const Image& image);

// How two pictures differ (the renderers' picture checks, docs/gpu-renderer.md):
// the pixels whose colour differs (see-through-ness is not compared: screens
// have none) and the largest difference in one colour, 0 to 255.
struct PictureDifference {
    bool sameSize = true;
    std::int64_t pixels = 0;    // in each picture (0 when the sizes differ)
    std::int64_t differing = 0;
    int largest = 0;
    [[nodiscard]] bool same() const { return sameSize && differing == 0; }
};
// `where`, when given, becomes a picture of the differences: the first
// picture faded, with every differing pixel in red.
[[nodiscard]] PictureDifference comparePictures(const Image& a, const Image& b, Image* where = nullptr);

} // namespace px::assets
