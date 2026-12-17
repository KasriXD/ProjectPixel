#include "px/project/Project.hpp"

#include "JsonUtil.hpp"

#include "px/core/Version.hpp"
#include "px/project/OutlineFont.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace px::project {

using detail::fail;
using detail::Json;
using detail::ObjectReader;

namespace {

// Version 2 added settings.gameType. Every project before it was a platformer.
void migrateProject1To2(Json& root, std::vector<std::string>&) {
    if (!root.contains("settings") || !root["settings"].is_object()) root["settings"] = Json::object();
    root["settings"]["gameType"] = "platformer";
}

// Project format migrations: kProjectMigrations[i] upgrades version i+1 to i+2.
constexpr std::array<detail::Migration, 1> kProjectMigrations{&migrateProject1To2};

bool isValidActionName(std::string_view name) {
    if (name.empty() || name.size() > 64) return false;
    for (const char c : name) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    }
    return true;
}

TouchSettings readTouch(const Json& j, const std::string& path) {
    TouchSettings touch;
    ObjectReader r(j, path);
    r.optional("show", touch.show);
    const auto readAt = [](ObjectReader& o, Vec2& at) {
        if (o.optional("at", at) && (at.x < 0.0f || at.x > 1.0f || at.y < 0.0f || at.y > 1.0f)) {
            fail(detail::childPath(o.path(), "at"), "a share of the screen: [0..1, 0..1]");
        }
    };
    if (const Json* stick = r.find("stick")) {
        ObjectReader s(*stick, detail::childPath(path, "stick"));
        readAt(s, touch.stickAt);
        if (s.optional("size", touch.stickMm) &&
            !(touch.stickMm >= kMinTouchStickMm && touch.stickMm <= kMaxTouchStickMm)) {
            fail(detail::childPath(s.path(), "size"),
                 std::format("millimetres, {} to {}", kMinTouchStickMm, kMaxTouchStickMm));
        }
        s.finish();
    }
    if (const Json* buttons = r.find("buttons")) {
        const std::string buttonsPath = detail::childPath(path, "buttons");
        if (!buttons->is_array()) fail(buttonsPath, "expected a list of buttons");
        if (buttons->size() > kMaxTouchButtons) fail(buttonsPath, std::format("at most {} buttons", kMaxTouchButtons));
        for (std::size_t i = 0; i < buttons->size(); ++i) {
            ObjectReader b((*buttons)[i], std::format("{}[{}]", buttonsPath, i));
            TouchButtonDef def;
            b.required("action", def.action);
            if (!isValidActionName(def.action)) fail(detail::childPath(b.path(), "action"), "not an action name");
            b.optional("label", def.label);
            if (def.label.size() > kMaxTouchLabel) {
                fail(detail::childPath(b.path(), "label"), std::format("at most {} letters", kMaxTouchLabel));
            }
            readAt(b, def.at);
            if (b.optional("size", def.sizeMm) &&
                !(def.sizeMm >= kMinTouchButtonMm && def.sizeMm <= kMaxTouchButtonMm)) {
                fail(detail::childPath(b.path(), "size"),
                     std::format("millimetres, {} to {}", kMinTouchButtonMm, kMaxTouchButtonMm));
            }
            for (const auto& other : touch.buttons) {
                if (other.action == def.action) fail(b.path(), std::format("'{}' has a button already", def.action));
            }
            b.finish();
            touch.buttons.push_back(std::move(def));
        }
    }
    r.finish();
    return touch;
}

Json touchToJson(const TouchSettings& t) {
    Json out = Json::object();
    if (!t.show) out["show"] = false;
    Json stick = Json::object();
    if (t.stickAt.x >= 0.0f) stick["at"] = detail::toJson(t.stickAt);
    if (t.stickMm > 0.0f) stick["size"] = detail::toJson(t.stickMm);
    if (!stick.empty()) out["stick"] = std::move(stick);
    if (!t.buttons.empty()) {
        Json buttons = Json::array();
        for (const auto& b : t.buttons) {
            Json button{{"action", b.action}};
            if (!b.label.empty()) button["label"] = b.label;
            if (b.at.x >= 0.0f) button["at"] = detail::toJson(b.at);
            if (b.sizeMm > 0.0f) button["size"] = detail::toJson(b.sizeMm);
            buttons.push_back(std::move(button));
        }
        out["buttons"] = std::move(buttons);
    }
    return out;
}

ProjectSettings readSettings(const Json& j, const std::string& path) {
    ProjectSettings settings;
    ObjectReader r(j, path);
    std::string gameType = "platformer";
    r.optional("gameType", gameType);
    if (const auto parsed = parseGameType(gameType)) {
        settings.gameType = *parsed;
    } else {
        fail(detail::childPath(path, "gameType"),
             std::format("unknown game type '{}'; use \"platformer\" or \"topdown\"", gameType));
    }
    r.optional("tickRate", settings.tickRate);
    if (settings.tickRate < 1 || settings.tickRate > 240) {
        fail(detail::childPath(path, "tickRate"), "must be between 1 and 240");
    }
    if (const Json* display = r.find("display")) {
        const std::string displayPath = detail::childPath(path, "display");
        ObjectReader d(*display, displayPath);
        d.optional("virtualResolution", settings.display.virtualResolution);
        const auto& res = settings.display.virtualResolution;
        if (res.x < 16 || res.y < 16 || res.x > 7680 || res.y > 4320) {
            fail(detail::childPath(displayPath, "virtualResolution"), "must be between [16, 16] and [7680, 4320]");
        }
        std::string scaling = "integer";
        d.optional("scaling", scaling);
        if (scaling == "integer") {
            settings.display.scaling = ScalingMode::Integer;
        } else if (scaling == "letterbox") {
            settings.display.scaling = ScalingMode::Letterbox;
        } else {
            fail(detail::childPath(displayPath, "scaling"),
                 std::format("unknown scaling mode '{}'; use \"integer\" or \"letterbox\"", scaling));
        }
        d.optional("windowScale", settings.display.windowScale);
        if (settings.display.windowScale < 1 || settings.display.windowScale > 16) {
            fail(detail::childPath(displayPath, "windowScale"), "must be between 1 and 16");
        }
        std::string look = "pixel";
        d.optional("look", look);
        if (const auto parsed = parseLook(look)) {
            settings.display.look = *parsed;
        } else {
            fail(detail::childPath(displayPath, "look"),
                 std::format("unknown look '{}'; use \"pixel\" or \"smooth\"", look));
        }
        if (assets::AssetId font; d.optional("uiFont", font)) settings.display.uiFont = font;
        if (const Json* fallbacks = d.find("fallbackFonts")) {
            const std::string fallbackPath = detail::childPath(displayPath, "fallbackFonts");
            if (!fallbacks->is_array()) fail(fallbackPath, "expected a list of fonts");
            if (fallbacks->size() > 8) fail(fallbackPath, "at most 8 fonts");
            for (std::size_t i = 0; i < fallbacks->size(); ++i) {
                assets::AssetId font;
                detail::readValue((*fallbacks)[i], detail::indexPath(fallbackPath, i), font);
                if (std::find(settings.display.fallbackFonts.begin(), settings.display.fallbackFonts.end(), font) !=
                    settings.display.fallbackFonts.end()) {
                    fail(detail::indexPath(fallbackPath, i), "this font is in the list twice");
                }
                settings.display.fallbackFonts.push_back(font);
            }
        }
        if (std::string movement; d.optional("movement", movement)) {
            if (const auto parsed = parseMovement(movement)) {
                settings.display.movement = *parsed;
            } else {
                fail(detail::childPath(displayPath, "movement"),
                     std::format("unknown movement '{}'; use \"pixel\" or \"smooth\"", movement));
            }
        }
        std::string orientation = "auto";
        d.optional("orientation", orientation);
        if (const auto parsed = parseOrientation(orientation)) {
            settings.display.orientation = *parsed;
        } else {
            fail(detail::childPath(displayPath, "orientation"),
                 std::format("unknown orientation '{}'; use \"auto\", \"landscape\", \"portrait\" or \"any\"",
                             orientation));
        }
        std::string fit = "bars";
        d.optional("fit", fit);
        if (fit == "bars") {
            settings.display.fit = ScreenFit::Bars;
        } else if (fit == "expand") {
            settings.display.fit = ScreenFit::Expand;
        } else {
            fail(detail::childPath(displayPath, "fit"), std::format("unknown fit '{}'; use \"bars\" or \"expand\"", fit));
        }
        if (const Json* scale = d.find("screenScale")) {
            // {"phones": 1.5, "tablets": 1.25} (docs/game-ui.md#phones-and-tablets)
            const std::string scalePath = detail::childPath(displayPath, "screenScale");
            ObjectReader sr(*scale, scalePath);
            sr.optional("phones", settings.display.phoneScreenScale);
            sr.optional("tablets", settings.display.tabletScreenScale);
            for (const auto& [key, value] : {std::pair{"phones", settings.display.phoneScreenScale},
                                             std::pair{"tablets", settings.display.tabletScreenScale}}) {
                if (!(value >= 1.0f && value <= 3.0f)) {
                    fail(detail::childPath(scalePath, key), "must be between 1 (as designed) and 3");
                }
            }
            sr.finish();
        }
        if (const Json* zoom = d.find("worldZoom")) {
            // {"phones": 1.5, "tablets": 1.2} (docs/cameras.md#phones)
            const std::string zoomPath = detail::childPath(displayPath, "worldZoom");
            ObjectReader zr(*zoom, zoomPath);
            zr.optional("phones", settings.display.phoneWorldZoom);
            zr.optional("tablets", settings.display.tabletWorldZoom);
            for (const auto& [key, value] : {std::pair{"phones", settings.display.phoneWorldZoom},
                                             std::pair{"tablets", settings.display.tabletWorldZoom}}) {
                if (!(value >= 0.5f && value <= 4.0f)) {
                    fail(detail::childPath(zoomPath, key), "must be between 0.5 and 4 (1: as on a computer)");
                }
            }
            zr.finish();
        }
        d.finish();
    }
    if (const Json* scripting = r.find("scripting")) {
        const std::string scriptingPath = detail::childPath(path, "scripting");
        ObjectReader sr(*scripting, scriptingPath);
        sr.optional("apiVersion", settings.scripting.apiVersion);
        const int v = settings.scripting.apiVersion;
        if (v < 1) fail(detail::childPath(scriptingPath, "apiVersion"), "must be 1 or higher");
        if (v > kScriptApiVersion) {
            fail(detail::childPath(scriptingPath, "apiVersion"),
                 std::format("this project needs scripting API version {}, but this engine provides version {}; "
                             "update the engine",
                             v, kScriptApiVersion));
        }
        sr.finish();
    }
    if (const Json* chat = r.find("chat")) {
        const std::string chatPath = detail::childPath(path, "chat");
        ObjectReader cr(*chat, chatPath);
        std::string mode = "free";
        cr.optional("mode", mode);
        if (mode == "free") {
            settings.chat.mode = ChatMode::Free;
        } else if (mode == "phrases") {
            settings.chat.mode = ChatMode::Phrases;
        } else if (mode == "off") {
            settings.chat.mode = ChatMode::Off;
        } else {
            fail(detail::childPath(chatPath, "mode"),
                 std::format("unknown chat mode '{}'; use \"free\", \"phrases\" or \"off\"", mode));
        }
        if (const Json* phrases = cr.find("phrases")) {
            if (!phrases->is_array()) fail(detail::childPath(chatPath, "phrases"), "expected a list of texts");
            for (const Json& phrase : *phrases) {
                if (!phrase.is_string()) fail(detail::childPath(chatPath, "phrases"), "expected a list of texts");
                settings.chat.phrases.push_back(phrase.get<std::string>());
            }
        }
        if (settings.chat.phrases.size() > kMaxChatPhrases) {
            fail(detail::childPath(chatPath, "phrases"), std::format("at most {} phrases", kMaxChatPhrases));
        }
        for (const auto& phrase : settings.chat.phrases) {
            if (phrase.empty() || phrase.size() > kMaxChatPhraseLength) {
                fail(detail::childPath(chatPath, "phrases"),
                     std::format("a phrase is 1 to {} bytes", kMaxChatPhraseLength));
            }
        }
        cr.finish();
    }
    if (const Json* touch = r.find("touchControls")) settings.touch = readTouch(*touch, detail::childPath(path, "touchControls"));
    r.finish();
    return settings;
}

InputConfig readInput(const Json& j, const std::string& path) {
    InputConfig input;
    ObjectReader r(j, path);
    if (const Json* actions = r.find("actions")) {
        const std::string actionsPath = detail::childPath(path, "actions");
        if (!actions->is_object()) fail(actionsPath, "expected an object mapping action names to key lists");
        if (actions->size() > kMaxInputActions) {
            fail(actionsPath, std::format("too many actions ({}); the limit is {}", actions->size(), kMaxInputActions));
        }
        for (const auto& [name, keys] : actions->items()) {
            const std::string actionPath = detail::childPath(actionsPath, name);
            if (!isValidActionName(name)) {
                fail(actionPath, "action names may only contain a-z, 0-9 and '_'");
            }
            if (!keys.is_array()) fail(actionPath, "expected an array of key names");
            InputAction action;
            action.name = name;
            for (std::size_t i = 0; i < keys.size(); ++i) {
                std::string keyNameText;
                detail::readValue(keys[i], detail::indexPath(actionPath, i), keyNameText);
                const Key key = keyFromName(keyNameText);
                if (key == Key::Unknown) {
                    fail(detail::indexPath(actionPath, i), std::format("unknown key '{}'", keyNameText));
                }
                action.keys.push_back(key);
            }
            input.actions.push_back(std::move(action));
        }
    }
    r.finish();
    return input;
}

void readAssets(const Json& j, const std::string& path, assets::AssetRegistry& registry) {
    if (!j.is_array()) fail(path, "expected an array of assets");
    if (j.size() > kMaxAssets) fail(path, std::format("too many assets; the limit is {}", kMaxAssets));
    for (std::size_t i = 0; i < j.size(); ++i) {
        const std::string itemPath = detail::indexPath(path, i);
        ObjectReader r(j[i], itemPath);
        assets::AssetEntry entry;
        r.required("id", entry.id);
        std::string typeName;
        r.required("type", typeName);
        const auto type = assets::assetTypeFromName(typeName);
        if (!type) fail(detail::childPath(itemPath, "type"), std::format("unknown asset type '{}'", typeName));
        entry.type = *type;
        r.required("path", entry.path);
        entry.name = entry.path;
        r.optional("name", entry.name);
        if (entry.type == assets::AssetType::Texture) {
            std::string filter = "nearest";
            r.optional("filter", filter);
            const auto parsed = assets::textureFilterFromName(filter);
            if (!parsed) {
                fail(detail::childPath(itemPath, "filter"),
                     std::format("unknown filter '{}'; use \"nearest\" or \"linear\"", filter));
            }
            entry.filter = *parsed;
            // Picture pixels per game pixel (docs/high-resolution.md#detail).
            r.optional("detail", entry.detail);
            if (entry.detail < 1 || entry.detail > assets::kMaxPictureDetail) {
                fail(
                    detail::childPath(itemPath, "detail"),
                    std::format("must be between 1 and {} (picture pixels per game pixel)", assets::kMaxPictureDetail));
            }
        }
        r.finish();
        if (auto status = registry.add(std::move(entry)); !status) fail(itemPath, status.error().message);
    }
}

// Characters, not bytes (UTF-8 continuation bytes are 10xxxxxx).
std::size_t utf8Length(std::string_view text) {
    return static_cast<std::size_t>(std::count_if(
        text.begin(), text.end(), [](char ch) { return (static_cast<unsigned char>(ch) & 0xC0) != 0x80; }));
}

std::vector<TestGroup> readTestGroups(const Json& j, const std::string& path) {
    if (!j.is_array()) fail(path, "expected an array of groups");
    if (j.size() > kMaxTestGroups)
        fail(path, std::format("too many groups ({}); the limit is {}", j.size(), kMaxTestGroups));
    std::vector<TestGroup> out;
    for (std::size_t i = 0; i < j.size(); ++i) {
        const std::string itemPath = detail::indexPath(path, i);
        ObjectReader r(j[i], itemPath);
        TestGroup g;
        const Json& id = r.require("id");
        if (!id.is_number_integer() || id.get<std::int64_t>() < 1) {
            fail(detail::childPath(itemPath, "id"), "a group's number is a whole number, 1 or more");
        }
        g.id = id.get<std::int64_t>();
        for (const auto& other : out) {
            if (other.id == g.id)
                fail(detail::childPath(itemPath, "id"), std::format("group {} is listed twice", g.id));
        }
        r.required("name", g.name);
        if (g.name.empty() || utf8Length(g.name) > kMaxTestGroupName) {
            fail(detail::childPath(itemPath, "name"), std::format("must be 1 to {} characters", kMaxTestGroupName));
        }
        r.optional("role", g.role);
        if (g.role.empty() || utf8Length(g.role) > kMaxTestRoleName) {
            fail(detail::childPath(itemPath, "role"), std::format("must be 1 to {} characters", kMaxTestRoleName));
        }
        for (const std::string* text : {&g.name, &g.role}) {
            for (const char c : *text) {
                if (static_cast<unsigned char>(c) < 0x20) fail(itemPath, "names must be one line");
            }
        }
        r.optional("rank", g.rank);
        if (g.rank < 1 || g.rank > 255) fail(detail::childPath(itemPath, "rank"), "must be 1 to 255 (255: the owner)");
        r.finish();
        out.push_back(std::move(g));
    }
    return out;
}

std::vector<LeaderboardDef> readLeaderboards(const Json& j, const std::string& path) {
    if (!j.is_array()) fail(path, "expected an array of leaderboards");
    if (j.size() > kMaxLeaderboards) {
        fail(path, std::format("too many leaderboards ({}); the limit is {}", j.size(), kMaxLeaderboards));
    }
    std::vector<LeaderboardDef> out;
    for (std::size_t i = 0; i < j.size(); ++i) {
        const std::string itemPath = detail::indexPath(path, i);
        ObjectReader r(j[i], itemPath);
        LeaderboardDef b;
        r.required("id", b.id);
        if (!isValidLeaderboardId(b.id)) {
            fail(detail::childPath(itemPath, "id"), "leaderboard ids are 1-32 characters: a-z, 0-9 and '_'");
        }
        for (const auto& other : out) {
            if (other.id == b.id) fail(detail::childPath(itemPath, "id"), std::format("'{}' is used twice", b.id));
        }
        b.title = b.id;
        r.optional("title", b.title);
        if (b.title.empty() || b.title.size() > kMaxLeaderboardTitle) {
            fail(detail::childPath(itemPath, "title"), std::format("must be 1 to {} characters", kMaxLeaderboardTitle));
        }
        for (const char c : b.title) {
            if (static_cast<unsigned char>(c) < 0x20) fail(detail::childPath(itemPath, "title"), "must be one line");
        }
        std::string order = "highest";
        r.optional("order", order);
        const auto parsedOrder = parseLeaderboardOrder(order);
        if (!parsedOrder) fail(detail::childPath(itemPath, "order"), "use \"highest\" or \"lowest\" (which score is best)");
        b.order = *parsedOrder;
        std::string format = "number";
        r.optional("format", format);
        const auto parsedFormat = parseScoreFormat(format);
        if (!parsedFormat) fail(detail::childPath(itemPath, "format"), "use \"number\" or \"time\"");
        b.format = *parsedFormat;
        r.finish();
        out.push_back(std::move(b));
    }
    return out;
}

std::vector<ProductDef> readProducts(const Json& j, const std::string& path) {
    if (!j.is_array()) fail(path, "expected an array of products");
    if (j.size() > kMaxProducts) fail(path, std::format("too many products ({}); the limit is {}", j.size(), kMaxProducts));
    std::vector<ProductDef> out;
    for (std::size_t i = 0; i < j.size(); ++i) {
        const std::string itemPath = detail::indexPath(path, i);
        ObjectReader r(j[i], itemPath);
        ProductDef p;
        r.required("id", p.id);
        if (!isValidLeaderboardId(p.id)) {
            fail(detail::childPath(itemPath, "id"), "product ids are 1-32 characters: a-z, 0-9 and '_'");
        }
        for (const auto& other : out) {
            if (other.id == p.id) fail(detail::childPath(itemPath, "id"), std::format("'{}' is used twice", p.id));
        }
        p.name = p.id;
        r.optional("name", p.name);
        if (p.name.empty() || p.name.size() > kMaxProductName) {
            fail(detail::childPath(itemPath, "name"), std::format("must be 1 to {} characters", kMaxProductName));
        }
        r.optional("description", p.description);
        if (p.description.size() > kMaxProductDescription) {
            fail(detail::childPath(itemPath, "description"), std::format("must be at most {} characters", kMaxProductDescription));
        }
        for (const std::string* text : {&p.name, &p.description}) {
            for (const char c : *text) {
                if (static_cast<unsigned char>(c) < 0x20) fail(itemPath, "names and descriptions are one line");
            }
        }
        int price = 0;
        r.required("price", price);
        p.price = price;
        if (p.price < 1 || p.price > kMaxProductPrice) {
            fail(detail::childPath(itemPath, "price"), std::format("must be 1 to {} Pixels", kMaxProductPrice));
        }
        std::string kind = "pass";
        r.optional("kind", kind);
        const auto parsed = parseProductKind(kind);
        if (!parsed) fail(detail::childPath(itemPath, "kind"), "use \"pass\" (bought once, kept) or \"consumable\" (bought again and again)");
        p.kind = *parsed;
        r.finish();
        out.push_back(std::move(p));
    }
    return out;
}

ProjectManifest readManifest(Json& root) {
    std::vector<std::string> warnings; // project migrations do not warn
    detail::checkAndMigrate(root, "px.project", kProjectFormatVersion, kProjectMigrations, "project", warnings);
    ProjectManifest m;
    ObjectReader r(root, "");
    (void)r.find("format");
    r.required("formatVersion", m.formatVersion);
    r.required("id", m.id);
    r.required("name", m.name);
    if (m.name.empty()) fail("name", "must not be empty");
    r.optional("description", m.description);
    if (m.description.size() > kMaxProjectDescriptionBytes) {
        fail("description", std::format("is longer than {} bytes", kMaxProjectDescriptionBytes));
    }
    r.optional("engineVersion", m.engineVersion);
    if (const Json* settings = r.find("settings")) m.settings = readSettings(*settings, "settings");
    if (const Json* input = r.find("input")) m.input = readInput(*input, "input");
    if (const Json* assetList = r.find("assets")) readAssets(*assetList, "assets", m.assets);
    if (const Json* boards = r.find("leaderboards")) m.leaderboards = readLeaderboards(*boards, "leaderboards");
    if (const Json* products = r.find("products")) m.products = readProducts(*products, "products");
    if (const Json* groups = r.find("testGroups")) m.testGroups = readTestGroups(*groups, "testGroups");
    r.required("startScene", m.startScene);
    const auto* start = m.assets.find(m.startScene);
    if (start == nullptr) {
        fail("startScene", std::format("refers to asset {}, which is not listed in \"assets\"", m.startScene.toString()));
    }
    if (start->type != assets::AssetType::Scene) {
        fail("startScene", std::format("asset '{}' is a {}, not a scene", start->name, assets::assetTypeName(start->type)));
    }
    if (const auto& font = m.settings.display.uiFont) {
        const auto* entry = m.assets.find(*font);
        if (entry == nullptr) {
            fail("settings.display.uiFont",
                 std::format("refers to asset {}, which is not listed in \"assets\"", font->toString()));
        }
        if (entry->type != assets::AssetType::Font) {
            fail("settings.display.uiFont",
                 std::format("asset '{}' is a {}, not a font", entry->name, assets::assetTypeName(entry->type)));
        }
    }
    for (std::size_t i = 0; i < m.settings.display.fallbackFonts.size(); ++i) {
        const assets::AssetId font = m.settings.display.fallbackFonts[i];
        const std::string where = std::format("settings.display.fallbackFonts[{}]", i);
        const auto* entry = m.assets.find(font);
        if (entry == nullptr) {
            fail(where, std::format("refers to asset {}, which is not listed in \"assets\"", font.toString()));
        }
        if (entry->type != assets::AssetType::Font || !isOutlineFontPath(entry->path)) {
            fail(where, std::format("asset '{}' is not an outline font (.pxfont): only those can stand in for "
                                    "letters a text's font lacks",
                                    entry->name));
        }
    }
    r.finish();
    return m;
}

} // namespace

std::string testGroupProblem(const TestGroup& g) {
    if (g.id < 1) return "a group's number is 1 or more";
    if (g.name.empty() || utf8Length(g.name) > kMaxTestGroupName) {
        return std::format("the group's name is 1 to {} characters", kMaxTestGroupName);
    }
    if (g.role.empty() || utf8Length(g.role) > kMaxTestRoleName) {
        return std::format("the role's name is 1 to {} characters", kMaxTestRoleName);
    }
    for (const std::string* text : {&g.name, &g.role}) {
        for (const char c : *text) {
            if (static_cast<unsigned char>(c) < 0x20) return "names must be one line";
        }
    }
    if (g.rank < 1 || g.rank > 255) return "the rank is 1 to 255 (255: the owner)";
    return {};
}

std::string_view productKindName(ProductKind kind) noexcept { return kind == ProductKind::Consumable ? "consumable" : "pass"; }
std::optional<ProductKind> parseProductKind(std::string_view name) noexcept {
    if (name == "pass") return ProductKind::Pass;
    if (name == "consumable") return ProductKind::Consumable;
    return std::nullopt;
}

std::string_view leaderboardOrderName(LeaderboardOrder order) noexcept {
    return order == LeaderboardOrder::Lowest ? "lowest" : "highest";
}
std::string_view scoreFormatName(ScoreFormat format) noexcept { return format == ScoreFormat::Time ? "time" : "number"; }
std::optional<LeaderboardOrder> parseLeaderboardOrder(std::string_view name) noexcept {
    if (name == "highest") return LeaderboardOrder::Highest;
    if (name == "lowest") return LeaderboardOrder::Lowest;
    return std::nullopt;
}
std::optional<ScoreFormat> parseScoreFormat(std::string_view name) noexcept {
    if (name == "number") return ScoreFormat::Number;
    if (name == "time") return ScoreFormat::Time;
    return std::nullopt;
}
bool isValidLeaderboardId(std::string_view id) noexcept {
    if (id.empty() || id.size() > 32) return false;
    for (const char c : id) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    }
    return true;
}
std::string formatScore(double value, ScoreFormat format) {
    if (format == ScoreFormat::Time) {
        // Hundredths, rounded once, so 59.999 becomes 1:00.00, not 0:60.00.
        const auto hundredths = static_cast<long long>(std::llround(std::max(0.0, std::min(value, 1e12)) * 100.0));
        return std::format("{}:{:02}.{:02}", hundredths / 6000, (hundredths / 100) % 60, hundredths % 100);
    }
    if (value == std::floor(value) && std::abs(value) < 1e15) return std::format("{}", static_cast<long long>(value));
    return std::format("{:.2f}", value);
}

std::string_view gameTypeName(GameType type) noexcept {
    switch (type) {
        case GameType::Platformer: return "platformer";
        case GameType::TopDown: return "topdown";
    }
    return "platformer";
}

std::string_view orientationName(Orientation o) noexcept {
    switch (o) {
        case Orientation::Landscape: return "landscape";
        case Orientation::Portrait: return "portrait";
        case Orientation::Any: return "any";
        case Orientation::Auto: break;
    }
    return "auto";
}

std::string_view lookName(Look look) noexcept { return look == Look::Smooth ? "smooth" : "pixel"; }

std::optional<Look> parseLook(std::string_view name) noexcept {
    if (name == "pixel") return Look::Pixel;
    if (name == "smooth") return Look::Smooth;
    return std::nullopt;
}

std::string_view movementName(Movement movement) noexcept { return movement == Movement::Smooth ? "smooth" : "pixel"; }

std::optional<Movement> parseMovement(std::string_view name) noexcept {
    if (name == "pixel") return Movement::Pixel;
    if (name == "smooth") return Movement::Smooth;
    return std::nullopt;
}

std::optional<Orientation> parseOrientation(std::string_view name) noexcept {
    if (name == "auto") return Orientation::Auto;
    if (name == "landscape") return Orientation::Landscape;
    if (name == "portrait") return Orientation::Portrait;
    if (name == "any") return Orientation::Any;
    return std::nullopt;
}

std::optional<GameType> parseGameType(std::string_view name) noexcept {
    if (name == "platformer") return GameType::Platformer;
    if (name == "topdown") return GameType::TopDown;
    return std::nullopt;
}

Result<ProjectManifest> parseProjectManifest(std::string_view json, std::string_view sourceName) {
    try {
        Json root = detail::parseJsonText(json);
        return readManifest(root);
    } catch (const detail::FormatError& e) {
        return makeError(ErrorCode::InvalidData, "{}: {}", sourceName, e.what());
    }
}

Result<TouchSettings> parseTouchLayout(std::string_view json, std::string_view sourceName) {
    try {
        const Json root = detail::parseJsonText(json);
        ObjectReader r(root, "");
        std::string format;
        r.required("format", format);
        if (format != "px.touchLayout") fail("format", "expected \"px.touchLayout\"");
        TouchSettings layout;
        if (const Json* l = r.find("layout")) layout = readTouch(*l, "layout");
        r.finish();
        return layout;
    } catch (const detail::FormatError& e) {
        return makeError(ErrorCode::InvalidData, "{}: {}", sourceName, e.what());
    }
}

std::string serializeTouchLayout(const TouchSettings& layout) {
    return detail::dumpPretty(Json{{"format", "px.touchLayout"}, {"layout", touchToJson(layout)}});
}

Result<ProjectManifest> loadProjectManifest(const IFileSystem& fs) {
    auto text = fs.readText(kProjectFileName);
    if (!text) return text.error();
    return parseProjectManifest(text.value(), fs.describe(kProjectFileName));
}

std::string serializeProjectManifest(const ProjectManifest& m) {
    Json root;
    root["format"] = "px.project";
    root["formatVersion"] = kProjectFormatVersion;
    root["id"] = detail::toJson(m.id);
    root["name"] = m.name;
    if (!m.description.empty()) root["description"] = m.description;
    root["engineVersion"] = version::string;
    root["startScene"] = detail::toJson(m.startScene);

    Json display;
    display["virtualResolution"] = detail::toJson(m.settings.display.virtualResolution);
    display["scaling"] = m.settings.display.scaling == ScalingMode::Integer ? "integer" : "letterbox";
    display["windowScale"] = m.settings.display.windowScale;
    // Written only when changed (docs/input-devices.md#screen-shapes).
    if (m.settings.display.orientation != Orientation::Auto) {
        display["orientation"] = std::string(orientationName(m.settings.display.orientation));
    }
    if (m.settings.display.fit == ScreenFit::Expand) display["fit"] = "expand";
    if (m.settings.display.look != Look::Pixel) display["look"] = std::string(lookName(m.settings.display.look));
    if (m.settings.display.movement) display["movement"] = std::string(movementName(*m.settings.display.movement));
    if (m.settings.display.uiFont) display["uiFont"] = detail::toJson(*m.settings.display.uiFont);
    if (!m.settings.display.fallbackFonts.empty()) {
        Json fonts = Json::array();
        for (const assets::AssetId& f : m.settings.display.fallbackFonts)
            fonts.push_back(detail::toJson(f));
        display["fallbackFonts"] = std::move(fonts);
    }
    if (m.settings.display.phoneScreenScale != 1.0f || m.settings.display.tabletScreenScale != 1.0f) {
        Json scale = Json::object();
        // Two decimals: 1.35, not 1.350000023841858.
        const auto tidy = [](float v) { return std::round(static_cast<double>(v) * 100.0) / 100.0; };
        if (m.settings.display.phoneScreenScale != 1.0f) scale["phones"] = tidy(m.settings.display.phoneScreenScale);
        if (m.settings.display.tabletScreenScale != 1.0f) scale["tablets"] = tidy(m.settings.display.tabletScreenScale);
        display["screenScale"] = scale;
    }
    if (m.settings.display.phoneWorldZoom != 1.0f || m.settings.display.tabletWorldZoom != 1.0f) {
        Json zoom = Json::object();
        const auto tidy = [](float v) { return std::round(static_cast<double>(v) * 100.0) / 100.0; };
        if (m.settings.display.phoneWorldZoom != 1.0f) zoom["phones"] = tidy(m.settings.display.phoneWorldZoom);
        if (m.settings.display.tabletWorldZoom != 1.0f) zoom["tablets"] = tidy(m.settings.display.tabletWorldZoom);
        display["worldZoom"] = zoom;
    }
    root["settings"] = Json{{"gameType", std::string(gameTypeName(m.settings.gameType))},
                            {"tickRate", m.settings.tickRate},
                            {"display", display},
                            {"scripting", Json{{"apiVersion", m.settings.scripting.apiVersion}}}};
    // Written only when the creator changed it (docs/chat.md).
    if (m.settings.chat != ChatSettings{}) {
        Json chat{{"mode", std::string(chatModeName(m.settings.chat.mode))}};
        if (!m.settings.chat.phrases.empty()) chat["phrases"] = m.settings.chat.phrases;
        root["settings"]["chat"] = std::move(chat);
    }
    // Written only when the creator changed it (docs/input-devices.md#your-layout).
    if (m.settings.touch != TouchSettings{}) root["settings"]["touchControls"] = touchToJson(m.settings.touch);

    Json actions = Json::object();
    for (const auto& action : m.input.actions) {
        Json keys = Json::array();
        for (const Key k : action.keys) keys.push_back(std::string(keyName(k)));
        actions[action.name] = std::move(keys);
    }
    root["input"] = Json{{"actions", actions}};
    if (!m.leaderboards.empty()) {
        Json boards = Json::array();
        for (const auto& b : m.leaderboards) {
            boards.push_back(Json{{"id", b.id},
                                  {"title", b.title},
                                  {"order", std::string(leaderboardOrderName(b.order))},
                                  {"format", std::string(scoreFormatName(b.format))}});
        }
        root["leaderboards"] = std::move(boards);
    }
    if (!m.products.empty()) {
        Json products = Json::array();
        for (const auto& p : m.products) {
            Json item{{"id", p.id}, {"name", p.name}, {"price", p.price}, {"kind", std::string(productKindName(p.kind))}};
            if (!p.description.empty()) item["description"] = p.description;
            products.push_back(std::move(item));
        }
        root["products"] = std::move(products);
    }
    if (!m.testGroups.empty()) {
        Json groups = Json::array();
        for (const auto& g : m.testGroups) {
            groups.push_back(Json{{"id", g.id}, {"name", g.name}, {"role", g.role}, {"rank", g.rank}});
        }
        root["testGroups"] = std::move(groups);
    }

    Json assetList = Json::array();
    for (const auto& entry : m.assets.entries()) {
        Json a;
        a["id"] = detail::toJson(entry.id);
        a["type"] = std::string(assets::assetTypeName(entry.type));
        a["name"] = entry.name;
        a["path"] = entry.path;
        if (entry.type == assets::AssetType::Texture) a["filter"] = std::string(assets::textureFilterName(entry.filter));
        if (entry.type == assets::AssetType::Texture && entry.detail != 1)
            a["detail"] = entry.detail; // only when changed
        assetList.push_back(std::move(a));
    }
    root["assets"] = std::move(assetList);
    return detail::dumpPretty(root);
}

std::string_view chatModeName(ChatMode mode) noexcept {
    switch (mode) {
        case ChatMode::Free: return "free";
        case ChatMode::Phrases: return "phrases";
        case ChatMode::Off: return "off";
    }
    return "free";
}

const std::vector<std::string>& defaultChatPhrases() {
    static const std::vector<std::string> phrases{"Hi!",          "Good game!", "Follow me!", "Over here!",
                                                  "Help!",        "Thanks!",    "Wait for me!", "Let's go!",
                                                  "Nice!",        "Sorry!",     "Bye!"};
    return phrases;
}

const std::vector<std::string>& chatPhrases(const ChatSettings& chat) {
    return chat.phrases.empty() ? defaultChatPhrases() : chat.phrases;
}

} // namespace px::project
