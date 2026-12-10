#include "px/render/NormalLighting.hpp"

#include "px/core/Log.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace px::render {

namespace {

// The program's text: kept in the engine, compiled once. Bytes come in as
// 0 to 1; the normal picture's blue under a quarter means "no normal map
// here" (things without one are drawn black), which lights fully.
constexpr std::string_view kShadeSource = R"(-- How much of a light each pixel gets, facing the way its normal map says.
param light = vec4(0, 0, 32, 0)
param sun = vec4(0, 0, 1, 0)
local n = vec3(color.r * 2 - 1, 1 - color.g * 2, color.b * 2 - 1)
local towards = mix(vec3(light.x - pixel.x, light.y - pixel.y, light.z), sun.xyz, light.w)
local f = max(dot(n, towards), 0) / max(length(n) * length(towards), 0.000001)
if color.b < 0.25 then
    f = 1
end
color = vec4(f, f, f, 1)
)";

constexpr double kPi = 3.14159265358979323846;

void setParam(shading::BakeSettings& settings, std::string_view name, std::array<float, 4> values) {
    const shading::Param* param = normalShadeProgram()->findParam(name);
    if (param == nullptr) return;
    for (std::size_t i = 0; i < 4; ++i)
        settings.params[static_cast<std::size_t>(param->slot) * 4 + i] = values[i];
}

} // namespace

const std::shared_ptr<const shading::Program>& normalShadeProgram() {
    static const std::shared_ptr<const shading::Program> program = [] {
        shading::CompileResult result = shading::compile(kShadeSource);
        if (!result.ok()) {
            log::error("Normal maps: the shading program does not compile: {}", result.error.describe());
            return std::shared_ptr<const shading::Program>{};
        }
        return std::make_shared<const shading::Program>(std::move(*result.program));
    }();
    return program;
}

shading::BakeSettings shadeSettings(const LightShade& shade, const shading::Frame& frame) {
    shading::BakeSettings settings;
    settings.frame = frame;
    const auto& program = normalShadeProgram();
    if (program == nullptr) return settings;
    settings.params = shading::paramValues(*program, {});
    if (shade.sun) {
        setParam(settings, "light", {0.0f, 0.0f, 0.0f, 1.0f});
        setParam(settings, "sun", {shade.towards[0], shade.towards[1], shade.towards[2], 0.0f});
    } else {
        setParam(settings, "light", {shade.at.x, shade.at.y, std::max(shade.height, 0.0f), 0.0f});
    }
    return settings;
}

LightShade sunShade(Vec2 way, float elevation) {
    LightShade shade;
    shade.sun = true;
    const double up = std::clamp(static_cast<double>(elevation), 0.0, 90.0) * kPi / 180.0;
    const double across = std::hypot(static_cast<double>(way.x), static_cast<double>(way.y));
    // Towards the sun: against the way its light goes, and up.
    double x = 0.0;
    double y = 0.0;
    if (across > 1e-9) {
        x = -static_cast<double>(way.x) / across * std::cos(up);
        y = -static_cast<double>(way.y) / across * std::cos(up);
    }
    const double z = across > 1e-9 ? std::sin(up) : 1.0;
    shade.towards = {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
    return shade;
}

int normalTurn(float rotation) {
    if (!std::isfinite(rotation)) return 0;
    const double r = std::fmod(std::round(static_cast<double>(rotation)), 360.0);
    return static_cast<int>(r < 0.0 ? r + 360.0 : r);
}

assets::Image turnNormals(const assets::Image& picture, const Rect& frame, int degrees, bool flipX, bool flipY) {
    int x0 = 0;
    int y0 = 0;
    int x1 = picture.width;
    int y1 = picture.height;
    if (!frame.empty()) {
        const auto whole = [](float v, int most) {
            return std::clamp(static_cast<int>(std::lround(std::clamp(v, -1e6f, 1e6f))), 0, most);
        };
        x0 = whole(frame.left(), picture.width);
        y0 = whole(frame.top(), picture.height);
        x1 = whole(frame.right(), picture.width);
        y1 = whole(frame.bottom(), picture.height);
    }
    assets::Image out;
    if (x1 <= x0 || y1 <= y0 ||
        picture.pixels.size() <
            static_cast<std::size_t>(picture.width) * static_cast<std::size_t>(picture.height) * 4u) {
        return out;
    }
    out.width = x1 - x0;
    out.height = y1 - y0;
    out.pixels.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4u);
    // Exact for quarter turns, so pixel art turned by them keeps its colours.
    const int d = ((degrees % 360) + 360) % 360;
    float c = 0.0f;
    float s = 0.0f;
    switch (d) {
    case 0: c = 1.0f; break;
    case 90: s = 1.0f; break;
    case 180: c = -1.0f; break;
    case 270: s = -1.0f; break;
    default:
        c = static_cast<float>(std::cos(static_cast<double>(d) * kPi / 180.0));
        s = static_cast<float>(std::sin(static_cast<double>(d) * kPi / 180.0));
        break;
    }
    const auto byte = [](float v) {
        return static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround((v + 1.0f) * 127.5f)), 0, 255));
    };
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const std::uint8_t* p =
                &picture.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width) +
                                 static_cast<std::size_t>(x)) *
                                4];
            std::uint8_t* q = &out.pixels[(static_cast<std::size_t>(y - y0) * static_cast<std::size_t>(out.width) +
                                           static_cast<std::size_t>(x - x0)) *
                                          4];
            q[2] = p[2];
            q[3] = p[3];
            if (d == 0 && !flipX && !flipY) {
                q[0] = p[0];
                q[1] = p[1];
                continue;
            }
            // On the screen (y down): mirrored, then turned clockwise.
            float nx = static_cast<float>(p[0]) / 127.5f - 1.0f;
            float ny = 1.0f - static_cast<float>(p[1]) / 127.5f;
            if (flipX) nx = -nx;
            if (flipY) ny = -ny;
            const float tx = nx * c - ny * s;
            const float ty = nx * s + ny * c;
            q[0] = byte(tx);
            q[1] = byte(-ty);
        }
    }
    return out;
}

} // namespace px::render
