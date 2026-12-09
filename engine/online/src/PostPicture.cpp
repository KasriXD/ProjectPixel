#include "px/online/PostPicture.hpp"

#include "px/assets/Image.hpp"

#include <stb_image_write.h>

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace px::online {

namespace {

void appendBytes(void* context, void* data, int size) {
    auto* out = static_cast<std::vector<std::uint8_t>*>(context);
    const auto* p = static_cast<const std::uint8_t*>(data);
    out->insert(out->end(), p, p + size);
}

std::uint32_t read16(std::span<const std::uint8_t> b, std::size_t at, bool little) {
    return little ? (b[at] | (b[at + 1] << 8)) : ((b[at] << 8) | b[at + 1]);
}

std::uint32_t read32(std::span<const std::uint8_t> b, std::size_t at, bool little) {
    return little ? (read16(b, at, true) | (read16(b, at + 2, true) << 16))
                  : ((read16(b, at, false) << 16) | read16(b, at + 2, false));
}

// The orientation tag inside an Exif block (the bytes after "Exif\0\0").
int exifOrientation(std::span<const std::uint8_t> tiff) {
    if (tiff.size() < 8) return 1;
    bool little = false;
    if (tiff[0] == 'I' && tiff[1] == 'I')
        little = true;
    else if (!(tiff[0] == 'M' && tiff[1] == 'M'))
        return 1;
    if (read16(tiff, 2, little) != 42) return 1;
    const std::size_t ifd = read32(tiff, 4, little);
    if (ifd + 2 > tiff.size()) return 1;
    const std::size_t entries = read16(tiff, ifd, little);
    for (std::size_t i = 0; i < entries; ++i) {
        const std::size_t at = ifd + 2 + i * 12;
        if (at + 12 > tiff.size()) return 1;
        if (read16(tiff, at, little) != 0x0112) continue;
        if (read16(tiff, at + 2, little) != 3) return 1; // a SHORT
        const auto value = static_cast<int>(read16(tiff, at + 8, little));
        return value >= 1 && value <= 8 ? value : 1;
    }
    return 1;
}

} // namespace

int jpegOrientation(std::span<const std::uint8_t> file) {
    if (file.size() < 4 || file[0] != 0xFF || file[1] != 0xD8) return 1;
    std::size_t at = 2;
    // Segments: FF, a marker, then a big-endian length that counts itself.
    while (at + 4 <= file.size()) {
        if (file[at] != 0xFF) return 1;
        const std::uint8_t marker = file[at + 1];
        if (marker == 0xFF) {
            ++at; // padding
            continue;
        }
        if (marker == 0xDA || marker == 0xD9) return 1; // the picture itself starts: no tag before it
        const std::size_t length = read16(file, at + 2, false);
        if (length < 2 || at + 2 + length > file.size()) return 1;
        const auto segment = file.subspan(at + 4, length - 2);
        if (marker == 0xE1 && segment.size() > 6 && segment[0] == 'E' && segment[1] == 'x' && segment[2] == 'i' &&
            segment[3] == 'f' && segment[4] == 0 && segment[5] == 0) {
            return exifOrientation(segment.subspan(6));
        }
        at += 2 + length;
    }
    return 1;
}

Result<PostPicture> makePostPicture(std::span<const std::uint8_t> picture) {
    if (picture.size() > kMaxPostPictureUploadBytes) {
        return makeError(ErrorCode::LimitExceeded, "The picture is larger than 8 MiB");
    }
    auto image =
        assets::decodeImage(picture, "The picture", assets::ImageLimits{kMaxPostPictureSource, kMaxPostPictureSource});
    if (!image) return image.error();
    if (image->width < kMinPostPictureSide || image->height < kMinPostPictureSide) {
        return makeError(ErrorCode::InvalidData, "The picture is too small (at least {} x {} pixels)",
                         kMinPostPictureSide, kMinPostPictureSide);
    }

    // Turned the way the camera was held: orientations 5 to 8 swap the sides.
    const int orientation = jpegOrientation(picture);
    const int w = image->width;
    const int h = image->height;
    const bool swapped = orientation >= 5;
    const int shownW = swapped ? h : w;
    const int shownH = swapped ? w : h;
    // A pixel of the picture as shown, from where it is stored.
    const auto source = [&](int x, int y) {
        x = std::clamp(x, 0, shownW - 1);
        y = std::clamp(y, 0, shownH - 1);
        int sx = x;
        int sy = y;
        switch (orientation) {
        case 2: sx = w - 1 - x; break;
        case 3:
            sx = w - 1 - x;
            sy = h - 1 - y;
            break;
        case 4: sy = h - 1 - y; break;
        case 5:
            sx = y;
            sy = x;
            break;
        case 6:
            sx = y;
            sy = h - 1 - x;
            break;
        case 7:
            sx = w - 1 - y;
            sy = h - 1 - x;
            break;
        case 8:
            sx = w - 1 - y;
            sy = x;
            break;
        default: break;
        }
        return &image->pixels[(static_cast<std::size_t>(sy) * w + sx) * 4];
    };

    // At most kMaxPostPictureSide on the longer side; smaller pictures keep their size.
    const int longer = std::max(shownW, shownH);
    const double scale = longer > kMaxPostPictureSide ? static_cast<double>(longer) / kMaxPostPictureSide : 1.0;
    const int outW = std::max(1, static_cast<int>(std::lround(shownW / scale)));
    const int outH = std::max(1, static_cast<int>(std::lround(shownH / scale)));
    const double scaleX = static_cast<double>(shownW) / outW;
    const double scaleY = static_cast<double>(shownH) / outH;
    const bool nearest = (std::abs(scaleX - std::round(scaleX)) < 1e-6 && std::abs(scaleY - std::round(scaleY)) < 1e-6);

    std::vector<std::uint8_t> out(static_cast<std::size_t>(outW) * outH * 4);
    for (int ty = 0; ty < outH; ++ty) {
        for (int tx = 0; tx < outW; ++tx) {
            std::uint8_t* dst = &out[(static_cast<std::size_t>(ty) * outW + tx) * 4];
            if (nearest) {
                // The same size, or shrunk by a whole factor (pixel art): sharp edges.
                const std::uint8_t* p =
                    source(static_cast<int>((tx + 0.5) * scaleX), static_cast<int>((ty + 0.5) * scaleY));
                std::copy(p, p + 4, dst);
                continue;
            }
            // Shrunk by another factor: the average of the covered pixels, each
            // colour weighted by how solid it is (no dark rims round see-through parts).
            const int sx0 = static_cast<int>(tx * scaleX);
            const int sy0 = static_cast<int>(ty * scaleY);
            const int sx1 = std::max(sx0 + 1, static_cast<int>((tx + 1) * scaleX));
            const int sy1 = std::max(sy0 + 1, static_cast<int>((ty + 1) * scaleY));
            std::uint64_t rgb[3] = {0, 0, 0};
            std::uint64_t alpha = 0;
            std::uint64_t n = 0;
            for (int sy = sy0; sy < sy1; ++sy) {
                for (int sx = sx0; sx < sx1; ++sx) {
                    const std::uint8_t* p = source(sx, sy);
                    for (int c = 0; c < 3; ++c)
                        rgb[c] += std::uint64_t{p[c]} * p[3];
                    alpha += p[3];
                    ++n;
                }
            }
            for (int c = 0; c < 3; ++c)
                dst[c] = alpha == 0 ? 0 : static_cast<std::uint8_t>((rgb[c] + alpha / 2) / alpha);
            dst[3] = static_cast<std::uint8_t>((alpha + n / 2) / n);
        }
    }
    // Free the full-size picture before writing (the check runs with a memory limit).
    image->pixels = {};

    // PNG for pixel art, screenshots and anything see-through; JPEG for photos.
    bool photo = true;
    {
        std::unordered_set<std::uint32_t> colours;
        for (std::size_t i = 0; i < out.size(); i += 4) {
            if (out[i + 3] != 255) {
                photo = false;
                break;
            }
            colours.insert(static_cast<std::uint32_t>(out[i]) | (out[i + 1] << 8) | (out[i + 2] << 16));
            if (colours.size() > 256) break;
        }
        if (colours.size() <= 256) photo = false;
    }
    PostPicture made;
    made.width = outW;
    made.height = outH;
    if (photo) {
        made.format = "jpeg";
        std::vector<std::uint8_t> rgb(static_cast<std::size_t>(outW) * outH * 3);
        for (std::size_t i = 0, j = 0; i < out.size(); i += 4, j += 3)
            std::copy(&out[i], &out[i] + 3, &rgb[j]);
        if (stbi_write_jpg_to_func(appendBytes, &made.bytes, outW, outH, 3, rgb.data(), 88) == 0) made.bytes.clear();
    } else {
        made.format = "png";
        if (stbi_write_png_to_func(appendBytes, &made.bytes, outW, outH, 4, out.data(), outW * 4) == 0)
            made.bytes.clear();
    }
    if (made.bytes.empty()) return makeError(ErrorCode::InvalidData, "The picture could not be written");
    return made;
}

} // namespace px::online
