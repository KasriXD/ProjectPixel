#include "px/avatar/Avatar.hpp"

#include "AvatarFiles.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <mutex>
#include <stdexcept>

namespace px::avatar {

namespace {

using nlohmann::json;

std::string_view compiledIn(const char* name) {
    const auto file = embedded::findAvatarFile(name);
    return file ? file->content : std::string_view();
}

// The atlas, decoded once.
const assets::Image& atlas() {
    static const assets::Image image = [] {
        const std::string_view png = compiledIn("atlas.png");
        auto decoded = assets::decodeImage(
            std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(png.data()), png.size()), "avatar atlas");
        if (!decoded) throw std::runtime_error("the avatar atlas is damaged: " + decoded.error().message);
        return std::move(decoded.value());
    }();
    return image;
}

// Draws sheet `index` of the atlas over `out` (alpha blending).
void blendSheet(assets::Image& out, int index, int atlasColumns) {
    const assets::Image& a = atlas();
    const int sx = (index % atlasColumns) * kSheetWidth;
    const int sy = (index / atlasColumns) * kSheetHeight;
    if (index < 0 || sx + kSheetWidth > a.width || sy + kSheetHeight > a.height) return;
    for (int y = 0; y < kSheetHeight; ++y) {
        const std::uint8_t* src = &a.pixels[(static_cast<std::size_t>(sy + y) * a.width + sx) * 4];
        std::uint8_t* dst = &out.pixels[static_cast<std::size_t>(y) * kSheetWidth * 4];
        for (int x = 0; x < kSheetWidth; ++x, src += 4, dst += 4) {
            const int alpha = src[3];
            if (alpha == 0) continue;
            if (alpha == 255) {
                std::copy(src, src + 4, dst);
                continue;
            }
            const int inverse = 255 - alpha;
            for (int c = 0; c < 3; ++c) dst[c] = static_cast<std::uint8_t>((src[c] * alpha + dst[c] * inverse) / 255);
            dst[3] = static_cast<std::uint8_t>(alpha + dst[3] * inverse / 255);
        }
    }
}

// A one-pixel outline around the figure, inside each cell.
void outlineCells(assets::Image& image, Color color) {
    const std::vector<std::uint8_t> src = image.pixels;
    const auto opaque = [&](int x, int y) { return src[(static_cast<std::size_t>(y) * image.width + x) * 4 + 3] != 0; };
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            if (opaque(x, y)) continue;
            const int cx = x % kCellWidth;
            const int cy = y % kCellHeight;
            const bool edge = (cx > 0 && opaque(x - 1, y)) || (cx + 1 < kCellWidth && opaque(x + 1, y)) ||
                              (cy > 0 && opaque(x, y - 1)) || (cy + 1 < kCellHeight && opaque(x, y + 1));
            if (!edge) continue;
            std::uint8_t* p = &image.pixels[(static_cast<std::size_t>(y) * image.width + x) * 4];
            p[0] = color.r;
            p[1] = color.g;
            p[2] = color.b;
            p[3] = color.a;
        }
    }
}

Color hexColor(const json& j, const char* key) {
    return Color::parseHex(j.at(key).get<std::string>()).value_or(colors::black);
}

} // namespace

Result<Catalog> Catalog::parse(std::string_view text) {
    try {
        const json j = json::parse(text);
        if (j.value("format", std::string()) != "px.avatar-catalog") {
            return makeError(ErrorCode::InvalidData, "Not an avatar catalog");
        }
        Catalog c;
        c.m_atlasColumns = j.value("atlasColumns", 16);
        c.m_outline = hexColor(j, "outline");
        c.m_defaultLook = j.value("default", std::string());
        for (const auto& s : j.at("slots")) c.m_slots.push_back(s.get<std::string>());
        for (const auto& s : j.at("drawOrder")) c.m_drawOrder.push_back(s.get<std::string>());
        for (const auto& s : j.at("skins")) {
            c.m_skins.push_back(
                {s.at("id").get<int>(), s.at("name").get<std::string>(), hexColor(s, "color"), s.at("sheet").get<int>(),
                 s.at("front").get<int>()});
        }
        for (const auto& i : j.at("items")) {
            Item item;
            item.id = i.at("id").get<std::string>();
            item.name = i.at("name").get<std::string>();
            item.slot = i.at("slot").get<std::string>();
            item.description = i.value("description", std::string());
            item.price = i.value("price", 0);
            item.sheet = i.at("sheet").get<int>();
            item.front = i.value("front", -1);
            item.starter = i.value("starter", false);
            if (std::find(c.m_slots.begin(), c.m_slots.end(), item.slot) == c.m_slots.end()) {
                return makeError(ErrorCode::InvalidData, "Avatar item {} is in an unknown slot", item.id);
            }
            c.m_items.push_back(std::move(item));
        }
        if (c.m_skins.empty()) return makeError(ErrorCode::InvalidData, "The avatar catalog has no skins");
        return c;
    } catch (const std::exception& e) {
        return makeError(ErrorCode::InvalidData, "The avatar catalog is damaged: {}", e.what());
    }
}

const Catalog& Catalog::builtIn() {
    static const Catalog catalog = [] {
        auto parsed = parse(compiledIn("catalog.json"));
        if (!parsed) throw std::runtime_error(parsed.error().message);
        return std::move(parsed.value());
    }();
    return catalog;
}

const Item* Catalog::find(std::string_view id) const {
    for (const Item& item : m_items) {
        if (item.id == id) return &item;
    }
    return nullptr;
}

std::string Look::toString(const Catalog& catalog) const {
    std::string out = "s" + std::to_string(skin);
    for (const std::string& slot : catalog.slots()) {
        if (const auto it = items.find(slot); it != items.end()) out += ";" + it->second;
    }
    return out;
}

Look parseLook(std::string_view text, const Catalog& catalog) {
    if (text.size() > kMaxLookLength) text = text.substr(0, kMaxLookLength);
    while (!text.empty() && (text.front() == ' ' || text.front() == ';')) text.remove_prefix(1);
    if (text.empty()) {
        if (catalog.defaultLook().empty()) return {};
        return parseLook(catalog.defaultLook(), catalog);
    }
    Look look;
    bool first = true;
    std::size_t start = 0;
    while (start <= text.size()) {
        auto end = text.find(';', start);
        if (end == std::string_view::npos) end = text.size();
        std::string_view token = text.substr(start, end - start);
        while (!token.empty() && token.front() == ' ') token.remove_prefix(1);
        while (!token.empty() && token.back() == ' ') token.remove_suffix(1);
        if (first && token.size() >= 2 && token[0] == 's' && token.size() <= 3 &&
            std::all_of(token.begin() + 1, token.end(), [](char c) { return c >= '0' && c <= '9'; })) {
            const int skin = std::stoi(std::string(token.substr(1)));
            look.skin = skin >= 0 && skin < static_cast<int>(catalog.skins().size()) ? skin : 0;
        } else if (const Item* item = catalog.find(token)) {
            look.items[item->slot] = item->id;
        }
        first = false;
        start = end + 1;
    }
    return look;
}

std::string normalizeLook(std::string_view text, const Catalog& catalog) { return parseLook(text, catalog).toString(catalog); }

assets::Image composeSheet(const Look& look, const Catalog& catalog) {
    assets::Image out;
    out.width = kSheetWidth;
    out.height = kSheetHeight;
    out.pixels.assign(static_cast<std::size_t>(kSheetWidth) * kSheetHeight * 4, 0);
    const auto skinIndex = static_cast<std::size_t>(std::clamp(look.skin, 0, static_cast<int>(catalog.skins().size()) - 1));
    const Skin& skin = catalog.skins()[skinIndex];
    std::vector<int> fronts;
    for (const std::string& slot : catalog.drawOrder()) {
        if (slot == "body") {
            blendSheet(out, skin.sheet, catalog.atlasColumns());
            fronts.push_back(skin.front);
            continue;
        }
        const auto it = look.items.find(slot);
        if (it == look.items.end()) continue;
        const Item* item = catalog.find(it->second);
        if (item == nullptr) continue;
        blendSheet(out, item->sheet, catalog.atlasColumns());
        if (item->front >= 0) fronts.push_back(item->front);
    }
    for (const int front : fronts) blendSheet(out, front, catalog.atlasColumns());
    outlineCells(out, catalog.outline());
    return out;
}

namespace {
struct Row {
    int row;
    int frames;
};
Row rowFor(Pose pose, Direction direction) {
    switch (direction) {
        case Direction::Right:
        case Direction::Left:
            switch (pose) {
                case Pose::Idle: return {0, 2};
                case Pose::Walk: return {1, 4};
                case Pose::Jump: return {2, 1};
                case Pose::Fall: return {2, 1};
            }
            break;
        case Direction::Down: return pose == Pose::Walk ? Row{4, 4} : Row{3, pose == Pose::Idle ? 2 : 1};
        case Direction::Up: return pose == Pose::Walk ? Row{6, 4} : Row{5, pose == Pose::Idle ? 2 : 1};
    }
    return {0, 2};
}
} // namespace

int frameCount(Pose pose, Direction direction) { return rowFor(pose, direction).frames; }

Rect frameRect(Pose pose, Direction direction, int frame) {
    const Row r = rowFor(pose, direction);
    int column = r.frames > 0 ? ((frame % r.frames) + r.frames) % r.frames : 0;
    if (pose == Pose::Fall && (direction == Direction::Right || direction == Direction::Left)) column = 1;
    return {static_cast<float>(column * kCellWidth), static_cast<float>(r.row * kCellHeight),
            static_cast<float>(kCellWidth), static_cast<float>(kCellHeight)};
}

float framesPerSecond(Pose pose) { return pose == Pose::Walk ? 8.0f : pose == Pose::Idle ? 2.0f : 1.0f; }

std::string_view atlasPng() { return compiledIn("atlas.png"); }
std::string_view catalogJson() { return compiledIn("catalog.json"); }

} // namespace px::avatar
