#pragma once

#include "px/core/Result.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

// Pictures in community posts (docs/website.md#pictures-in-posts): a PNG,
// JPEG, BMP or TGA picture is decoded, turned the way the camera held it
// (a phone photo's orientation tag), made at most 1600 pixels on its longer
// side and written again. Writing it again keeps only the pixels: a photo's
// location, camera and other hidden details are gone. Pictures with up to
// 256 colours or see-through pixels (pixel art, screenshots) become PNG and
// keep every pixel; photos become JPEG, which is far smaller for them.
// The platform runs this in a separate, limited process
// (px-headless --check-picture), like its thumbnail and package checks.
namespace px::online {

inline constexpr std::size_t kMaxPostPictureUploadBytes = 8u << 20;
inline constexpr int kMaxPostPictureSide = 1600;   // pixels on the longer side, after the check
inline constexpr int kMaxPostPictureSource = 6144; // the largest picture that is read
inline constexpr int kMinPostPictureSide = 4;

struct PostPicture {
    std::vector<std::uint8_t> bytes; // the PNG or JPEG file
    std::string format;              // "png" or "jpeg"
    int width = 0;
    int height = 0;
};

// The orientation tag (1 to 8) of a JPEG photo, 1 when it has none.
[[nodiscard]] int jpegOrientation(std::span<const std::uint8_t> file);

[[nodiscard]] Result<PostPicture> makePostPicture(std::span<const std::uint8_t> picture);

} // namespace px::online
