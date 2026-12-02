#include "px/project/Template.hpp"

#include "JsonUtil.hpp"
#include "SceneJson.hpp"

#include "px/scene/ComponentInfo.hpp"

#include <array>
#include <format>

namespace px::project {

using detail::childPath;
using detail::fail;
using detail::indexPath;
using detail::Json;
using detail::ObjectReader;

namespace {

constexpr std::array<detail::Migration, 0> kTemplateMigrations{};
constexpr std::size_t kMaxTemplateObjects = 2000;

scene::ScriptValue readProperty(const Json& j, const std::string& path) {
    if (j.is_boolean()) return j.get<bool>();
    if (j.is_number()) {
        float checked = 0.0f;
        detail::readValue(j, path, checked);
        return j.get<double>();
    }
    if (j.is_string()) return j.get<std::string>();
    if (j.is_array()) {
        Vec2 v;
        detail::readValue(j, path, v);
        return v;
    }
    fail(path, "script properties are a number, true/false, text or [x, y]");
}

std::string readComponentsText(ObjectReader& r) {
    const Json* c = r.find("components");
    if (c == nullptr) return {};
    const std::string path = childPath(r.path(), "components");
    if (!c->is_object()) fail(path, "expected an object of components, e.g. {\"Sprite\": {\"layer\": 3}}");
    for (const auto& [name, value] : c->items()) {
        if (scene::findComponentType(name) == nullptr) fail(childPath(path, name), "unknown component");
        if (!value.is_object() && !value.is_array()) fail(childPath(path, name), "expected the component's fields");
    }
    return c->dump();
}

TemplatePiece readPiece(const Json& j, const std::string& path) {
    ObjectReader r(j, path);
    TemplatePiece piece;
    r.required("object", piece.object);
    r.optional("name", piece.name);
    piece.components = readComponentsText(r);
    if (const Json* props = r.find("properties")) {
        const std::string propsPath = childPath(path, "properties");
        if (!props->is_object()) fail(propsPath, "expected an object of script properties");
        for (const auto& [name, value] : props->items()) {
            piece.properties.push_back({name, readProperty(value, childPath(propsPath, name))});
        }
    }
    // (The map legend's "tile" key is read by the caller.)
    (void)r.find("tile");
    r.finish();
    return piece;
}

Vec2 readPoint(const Json& j, const std::string& path) {
    Vec2 v;
    detail::readValue(j, path, v);
    return v;
}

TemplateMap readMap(const Json& j, const std::string& path) {
    ObjectReader r(j, path);
    TemplateMap map;
    r.required("object", map.object);
    r.optional("name", map.name);
    r.optional("at", map.at);
    const Json& rows = r.require("rows");
    const std::string rowsPath = childPath(path, "rows");
    if (!rows.is_array() || rows.empty()) fail(rowsPath, "expected rows of characters");
    if (rows.size() > static_cast<std::size_t>(kMaxTemplateMapSize)) fail(rowsPath, "too many rows");
    std::size_t width = 0;
    for (std::size_t y = 0; y < rows.size(); ++y) {
        std::string row;
        detail::readValue(rows[y], indexPath(rowsPath, y), row);
        if (row.empty() || row.size() > static_cast<std::size_t>(kMaxTemplateMapSize)) {
            fail(indexPath(rowsPath, y), std::format("rows are 1 to {} characters", kMaxTemplateMapSize));
        }
        width = std::max(width, row.size());
        map.rows.push_back(std::move(row));
    }
    for (auto& row : map.rows) row.resize(width, ' '); // short rows end in empty tiles
    if (const Json* legend = r.find("legend")) {
        const std::string legendPath = childPath(path, "legend");
        if (!legend->is_object()) fail(legendPath, "expected an object: character -> tile or object");
        for (const auto& [key, value] : legend->items()) {
            const std::string keyPath = childPath(legendPath, key);
            if (key.size() != 1) fail(keyPath, "legend keys are single characters");
            const char c = key[0];
            if (value.is_number_integer()) {
                int tile = 0;
                detail::readValue(value, keyPath, tile);
                if (tile < -1 || tile > 100000) fail(keyPath, "tile indexes are -1 (empty) to 100000");
                map.tiles[c] = tile;
            } else if (value.is_object()) {
                map.pieces[c] = readPiece(value, keyPath);
                if (const auto t = value.find("tile"); t != value.end()) {
                    int tile = -1;
                    detail::readValue(*t, childPath(keyPath, "tile"), tile);
                    map.under[c] = tile;
                }
            } else {
                fail(keyPath, "expected a tile index or {\"object\": \"...\"}");
            }
        }
    }
    map.components = readComponentsText(r);
    r.finish();
    return map;
}

TemplateManifest readTemplate(Json& root) {
    std::vector<std::string> warnings;
    detail::checkAndMigrate(root, "px.template", kTemplateFormatVersion, kTemplateMigrations, "template", warnings);
    TemplateManifest t;
    ObjectReader r(root, "");
    (void)r.find("format");
    int version = 0;
    r.required("formatVersion", version);
    r.required("name", t.name);
    r.optional("description", t.description);
    r.optional("projectName", t.projectName);
    if (t.projectName.empty()) t.projectName = t.name;
    std::string type;
    r.required("gameType", type);
    const auto gameType = parseGameType(type);
    if (!gameType) fail("gameType", std::format("unknown game type '{}'; use \"platformer\" or \"topdown\"", type));
    t.gameType = *gameType;
    r.optional("order", t.order);
    if (const Json* features = r.find("features")) {
        if (!features->is_array() || features->size() > 8) fail("features", "expected up to 8 short texts");
        for (std::size_t i = 0; i < features->size(); ++i) {
            std::string f;
            detail::readValue((*features)[i], indexPath("features", i), f);
            t.features.push_back(std::move(f));
        }
    }
    r.optional("copy", t.copy);
    Color background;
    if (r.optional("background", background)) t.background = background;
    if (const Json* maps = r.find("maps")) {
        if (!maps->is_array() || maps->size() > 16) fail("maps", "expected up to 16 maps");
        for (std::size_t i = 0; i < maps->size(); ++i) t.maps.push_back(readMap((*maps)[i], indexPath("maps", i)));
    }
    if (const Json* objects = r.find("objects")) {
        if (!objects->is_array() || objects->size() > kMaxTemplateObjects) fail("objects", "expected a list of objects");
        for (std::size_t i = 0; i < objects->size(); ++i) {
            const std::string path = indexPath("objects", i);
            const Json& o = (*objects)[i];
            if (!o.is_object()) fail(path, "expected {\"object\": \"...\", \"at\": [x, y]}");
            Json piece = o;
            piece.erase("at");
            TemplatePlacement placement;
            placement.piece = readPiece(piece, path);
            const auto at = o.find("at");
            if (at == o.end()) fail(path, "missing \"at\": [x, y] or a list of points");
            const std::string atPath = childPath(path, "at");
            if (at->is_array() && !at->empty() && at->front().is_array()) {
                for (std::size_t k = 0; k < at->size(); ++k) placement.at.push_back(readPoint((*at)[k], indexPath(atPath, k)));
            } else {
                placement.at.push_back(readPoint(*at, atPath));
            }
            t.objects.push_back(std::move(placement));
        }
    }
    r.finish();
    if (t.copy.empty() && t.maps.empty() && t.objects.empty()) {
        fail("", "a template needs \"copy\" (a project folder) or maps and objects");
    }
    return t;
}

} // namespace

Result<TemplateManifest> parseTemplate(std::string_view json, std::string_view sourceName) {
    try {
        Json root = detail::parseJsonText(json);
        return readTemplate(root);
    } catch (const detail::FormatError& e) {
        return makeError(ErrorCode::InvalidData, "{}: {}", sourceName, e.what());
    }
}

Status changeEntity(scene::Scene& scene, scene::Entity entity, std::string_view componentsJson,
                    const std::vector<scene::ScriptProperty>& properties) {
    try {
        if (!componentsJson.empty()) {
            const Json components = detail::parseJsonText(componentsJson);
            for (const auto& [name, value] : components.items()) {
                const scene::ComponentInfo* info = scene::findComponentType(name);
                if (info == nullptr) fail(name, "unknown component");
                if (!info->has(scene, entity)) {
                    detail::componentFromJson(scene, entity, *info, value, name);
                    continue;
                }
                void* data = info->get(scene, entity);
                if ((info->flags & scene::kComponentInlineField) != 0) {
                    detail::fieldFromJson(info->fields.front(), data, value, name);
                    continue;
                }
                ObjectReader r(value, name);
                for (const scene::FieldInfo& f : info->fields) {
                    if (const Json* v = r.find(f.name)) detail::fieldFromJson(f, data, *v, childPath(name, f.name));
                }
                r.finish();
            }
        }
        if (!properties.empty()) {
            auto* scripts = scene.tryGet<scene::Scripts>(entity);
            if (scripts == nullptr || scripts->items.empty()) {
                return makeError(ErrorCode::InvalidArgument, "'{}' has no scripts to set properties on",
                                 scene.get<scene::EntityInfo>(entity).name);
            }
            for (const scene::ScriptProperty& p : properties) {
                bool set = false;
                for (auto& item : scripts->items) {
                    for (auto& existing : item.properties) {
                        if (existing.name == p.name) {
                            existing.value = p.value;
                            set = true;
                        }
                    }
                }
                if (!set) scripts->items.front().properties.push_back(p);
            }
        }
    } catch (const detail::FormatError& e) {
        return makeError(ErrorCode::InvalidData, "{}", e.what());
    }
    return {};
}

} // namespace px::project
