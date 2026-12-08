#include "px/assets/Image.hpp"

#include <algorithm>
#include <climits>
#include <cstdlib>
#include <cstring>

#include <stb_image.h>
#include <stb_image_write.h>

namespace px::assets {

Result<Image> decodeImage(std::span<const std::uint8_t> bytes, std::string_view sourceName, ImageLimits limits) {
    if (bytes.empty()) {
        return makeError(ErrorCode::InvalidData, "{}: image file is empty", sourceName);
    }
    if (bytes.size() > static_cast<std::size_t>(INT_MAX)) {
        return makeError(ErrorCode::LimitExceeded, "{}: image file is too large", sourceName);
    }
    const auto size = static_cast<int>(bytes.size());

    int width = 0;
    int height = 0;
    int channels = 0;
    if (stbi_info_from_memory(bytes.data(), size, &width, &height, &channels) == 0) {
        return makeError(ErrorCode::InvalidData, "{}: not a supported image ({})", sourceName, stbi_failure_reason());
    }
    if (width <= 0 || height <= 0 || width > limits.maxWidth || height > limits.maxHeight) {
        return makeError(ErrorCode::LimitExceeded, "{}: image is {}x{}; the maximum is {}x{}", sourceName, width,
                         height, limits.maxWidth, limits.maxHeight);
    }

    stbi_uc* decoded = stbi_load_from_memory(bytes.data(), size, &width, &height, &channels, STBI_rgb_alpha);
    if (decoded == nullptr) {
        return makeError(ErrorCode::InvalidData, "{}: failed to decode image ({})", sourceName, stbi_failure_reason());
    }
    Image image;
    image.width = width;
    image.height = height;
    const std::size_t byteCount = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u;
    image.pixels.resize(byteCount);
    std::memcpy(image.pixels.data(), decoded, byteCount);
    stbi_image_free(decoded);
    return image;
}

namespace {
void appendPng(void* context, void* data, int size) {
    auto* out = static_cast<std::vector<std::uint8_t>*>(context);
    const auto* p = static_cast<const std::uint8_t*>(data);
    out->insert(out->end(), p, p + size);
}
} // namespace

Result<std::vector<std::uint8_t>> encodePng(const Image& image) {
    if (image.width <= 0 || image.height <= 0 ||
        image.pixels.size() != static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4u) {
        return makeError(ErrorCode::InvalidArgument, "an image of {}x{} needs {} bytes of pixels", image.width,
                         image.height, static_cast<std::size_t>(std::max(image.width, 0)) * std::max(image.height, 0) * 4u);
    }
    std::vector<std::uint8_t> png;
    if (stbi_write_png_to_func(appendPng, &png, image.width, image.height, 4, image.pixels.data(), image.width * 4) == 0 ||
        png.empty()) {
        return makeError(ErrorCode::InvalidData, "the PNG could not be written");
    }
    return png;
}

PictureDifference comparePictures(const Image& a, const Image& b, Image* where) {
    PictureDifference d;
    const auto count = static_cast<std::size_t>(std::max(a.width, 0)) * static_cast<std::size_t>(std::max(a.height, 0));
    if (a.width != b.width || a.height != b.height || a.pixels.size() != count * 4 || b.pixels.size() != count * 4) {
        d.sameSize = false;
        return d;
    }
    d.pixels = static_cast<std::int64_t>(count);
    if (where != nullptr) {
        where->width = a.width;
        where->height = a.height;
        where->pixels.assign(count * 4, 255);
    }
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint8_t* p = &a.pixels[i * 4];
        const std::uint8_t* q = &b.pixels[i * 4];
        int most = 0;
        for (int c = 0; c < 3; ++c) most = std::max(most, std::abs(static_cast<int>(p[c]) - static_cast<int>(q[c])));
        if (most > 0) ++d.differing;
        d.largest = std::max(d.largest, most);
        if (where != nullptr) {
            std::uint8_t* out = &where->pixels[i * 4];
            for (int c = 0; c < 3; ++c) out[c] = static_cast<std::uint8_t>(most > 0 ? (c == 0 ? 255 : 0) : 160 + p[c] * 95 / 255);
        }
    }
    return d;
}

} // namespace px::assets
