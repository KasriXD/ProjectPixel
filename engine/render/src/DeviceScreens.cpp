#include "px/render/DeviceScreens.hpp"

#include <array>

namespace px::render {

namespace {
// Sizes, densities and safe areas as the systems report them for a game
// shown full screen (no status bar). iPhones: points times 3.
constexpr std::array<DeviceScreen, 8> kDevices{{
    {"iphone-14-pro", "iPhone 14 Pro", ScreenKind::Phone, {1179, 2556}, 460.0f, 3.0f,
     {0, 177, 0, 102}, {177, 0, 177, 63}, 165.0f, {400, 33, 378, 111}},
    {"iphone-se", "iPhone SE (small phone)", ScreenKind::Phone, {750, 1334}, 326.0f, 2.0f,
     {0, 0, 0, 0}, {0, 0, 0, 0}, 0.0f, {}},
    {"android-phone", "Android phone (20:9)", ScreenKind::Phone, {1080, 2400}, 400.0f, 2.625f,
     {0, 84, 0, 0}, {84, 0, 0, 0}, 90.0f, {508, 26, 64, 64}},
    // The narrowest phones in use: 320 points wide (cheap Android phones, the CI emulator).
    {"android-small", "Small Android phone (320 points)", ScreenKind::Phone, {720, 1440}, 293.0f, 2.25f,
     {0, 0, 0, 0}, {0, 0, 0, 0}, 0.0f, {}},
    {"ipad", "iPad (10th generation)", ScreenKind::Tablet, {1640, 2360}, 264.0f, 2.0f,
     {0, 0, 0, 40}, {0, 0, 0, 40}, 36.0f, {}},
    {"android-tablet", "Android tablet", ScreenKind::Tablet, {1600, 2560}, 274.0f, 2.0f,
     {0, 0, 0, 0}, {0, 0, 0, 0}, 30.0f, {}},
    {"computer", "Computer (1920 x 1080)", ScreenKind::Computer, {1920, 1080}, 96.0f, 1.0f,
     {}, {}, 0.0f, {}},
    {"laptop", "Small laptop (1366 x 768)", ScreenKind::Computer, {1366, 768}, 112.0f, 1.0f,
     {}, {}, 0.0f, {}},
}};
} // namespace

std::span<const DeviceScreen> deviceScreens() { return kDevices; }

const DeviceScreen* findDeviceScreen(std::string_view id) {
    for (const DeviceScreen& d : kDevices) {
        if (d.id == id) return &d;
    }
    return nullptr;
}

DeviceView deviceView(const DeviceScreen& device, bool sideways) {
    DeviceView view;
    if (device.kind == ScreenKind::Computer || !sideways) {
        view.pixels = device.pixels;
        const ScreenInsets& in = device.upright;
        view.safe = {in.left, in.top, static_cast<float>(device.pixels.x) - in.left - in.right,
                     static_cast<float>(device.pixels.y) - in.top - in.bottom};
        view.cutout = device.cutout;
        return view;
    }
    // Turned to the left: the upright top edge becomes the left edge.
    view.pixels = {device.pixels.y, device.pixels.x};
    const ScreenInsets& in = device.sideways;
    view.safe = {in.left, in.top, static_cast<float>(view.pixels.x) - in.left - in.right,
                 static_cast<float>(view.pixels.y) - in.top - in.bottom};
    const Rect c = device.cutout;
    if (c.w > 0.0f && c.h > 0.0f) {
        view.cutout = {c.y, static_cast<float>(device.pixels.x) - c.x - c.w, c.h, c.w};
    }
    return view;
}

} // namespace px::render
