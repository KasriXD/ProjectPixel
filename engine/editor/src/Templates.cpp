#include "px/editor/Templates.hpp"

#include "px/core/Log.hpp"
#include "px/editor/SceneDocument.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <sstream>

namespace px::editor {

using namespace px::scene;

namespace {

constexpr float kTile = 16.0f;

std::string readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// The Toolbox object with this name that fits the game type.
Result<std::size_t> findObject(const Library& library, std::string_view name, project::GameType type) {
    const auto& objects = library.manifest().objects;
    for (std::size_t i = 0; i < objects.size(); ++i) {
        if (objects[i].name == name && objects[i].fits(type)) return i;
    }
    return makeError(ErrorCode::NotFound, "The Toolbox has no '{}' for {} games", name,
                     project::gameTypeName(type));
}

Result<Entity> place(EditorProject& project, SceneDocument& doc, const Library& library, project::GameType type,
                     const project::TemplatePiece& piece, Vec2 at) {
    auto index = findObject(library, piece.object, type);
    if (!index) return index.error();
    auto inserted = insertLibraryObject(project, doc, library, index.value(), at);
    if (!inserted) return inserted.error();
    if (inserted.value().empty()) return makeError(ErrorCode::InvalidData, "'{}' has no entities", piece.object);
    const Entity e = inserted.value().front();
    if (!piece.name.empty()) doc.rename(e, piece.name);
    if (!piece.components.empty() || !piece.properties.empty()) {
        doc.beginEdit("Template");
        auto changed = project::changeEntity(doc.sceneForEdit(), e, piece.components, piece.properties);
        doc.markChanged();
        doc.endEdit();
        if (!changed) return makeError(ErrorCode::InvalidData, "'{}': {}", piece.object, changed.error().message);
    }
    return e;
}

} // namespace

std::vector<TemplateInfo> loadTemplates(const std::filesystem::path& folder, std::vector<std::string>* problems) {
    std::vector<TemplateInfo> out;
    std::error_code ec;
    if (!std::filesystem::is_directory(folder, ec)) return out;
    for (const auto& item : std::filesystem::directory_iterator(folder, ec)) {
        const std::string fileName = item.path().filename().string();
        if (!item.is_regular_file(ec) || !fileName.ends_with(project::kTemplateFileSuffix)) continue;
        auto parsed = project::parseTemplate(readFile(item.path()), fileName);
        if (!parsed) {
            if (problems) problems->push_back(parsed.error().message);
            continue;
        }
        TemplateInfo info;
        info.id = fileName.substr(0, fileName.size() - project::kTemplateFileSuffix.size());
        info.file = item.path();
        info.manifest = std::move(parsed.value());
        const auto picture = folder / (info.id + ".png");
        if (std::filesystem::is_regular_file(picture, ec)) info.picture = picture;
        if (!info.manifest.copy.empty()) {
            info.copyFrom = (folder / info.manifest.copy).lexically_normal();
            if (!std::filesystem::is_regular_file(info.copyFrom / "project.json", ec)) {
                if (problems) {
                    problems->push_back(std::format("{}: the project to copy ({}) was not found", fileName,
                                                    info.copyFrom.generic_string()));
                }
                continue;
            }
        }
        out.push_back(std::move(info));
    }
    std::sort(out.begin(), out.end(), [](const TemplateInfo& a, const TemplateInfo& b) {
        return a.manifest.order != b.manifest.order ? a.manifest.order < b.manifest.order
                                                    : a.manifest.name < b.manifest.name;
    });
    return out;
}

Status buildTemplate(EditorProject& project, SceneDocument& doc, const Library& library,
                     const project::TemplateManifest& t) {
    const project::GameType type = t.gameType;
    float bottom = 0.0f;
    for (const project::TemplateMap& map : t.maps) {
        // The tile map: the Toolbox object (its image, tileset and solidity), with these tiles.
        project::TemplatePiece tiles;
        tiles.object = map.object;
        tiles.name = map.name;
        auto e = place(project, doc, library, type, tiles, map.at);
        if (!e) return e.error();
        doc.beginEdit("Template tiles");
        Scene& scene = doc.sceneForEdit();
        auto* tm = scene.tryGet<Tilemap>(e.value());
        if (tm == nullptr) {
            doc.cancelEdit();
            return makeError(ErrorCode::InvalidData, "'{}' is not a tile map", map.object);
        }
        tm->width = static_cast<int>(map.rows.front().size());
        tm->height = static_cast<int>(map.rows.size());
        tm->tiles.assign(static_cast<std::size_t>(tm->width) * static_cast<std::size_t>(tm->height), -1);
        for (int y = 0; y < tm->height; ++y) {
            for (int x = 0; x < tm->width; ++x) {
                const char c = map.rows[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)];
                int tile = -1;
                if (const auto it = map.tiles.find(c); it != map.tiles.end()) tile = it->second;
                if (const auto it = map.under.find(c); it != map.under.end()) tile = it->second;
                tm->tiles[static_cast<std::size_t>(y * tm->width + x)] = tile;
            }
        }
        scene.setWorldPosition(e.value(), map.at);
        doc.markChanged();
        doc.endEdit();
        if (!map.components.empty()) {
            doc.beginEdit("Template");
            auto changed = project::changeEntity(doc.sceneForEdit(), e.value(), map.components);
            doc.markChanged();
            doc.endEdit();
            if (!changed) return makeError(ErrorCode::InvalidData, "'{}': {}", map.object, changed.error().message);
        }
        bottom = std::max(bottom, map.at.y + static_cast<float>(map.rows.size()) * kTile);
        // The objects drawn in it, in the middle of their tiles.
        for (std::size_t y = 0; y < map.rows.size(); ++y) {
            for (std::size_t x = 0; x < map.rows[y].size(); ++x) {
                const auto it = map.pieces.find(map.rows[y][x]);
                if (it == map.pieces.end()) continue;
                const Vec2 at = map.at + Vec2{(static_cast<float>(x) + 0.5f) * kTile, (static_cast<float>(y) + 0.5f) * kTile};
                if (auto placed = place(project, doc, library, type, it->second, at); !placed) return placed.error();
            }
        }
    }
    for (const project::TemplatePlacement& p : t.objects) {
        for (const Vec2 at : p.at) {
            if (auto placed = place(project, doc, library, type, p.piece, at); !placed) return placed.error();
        }
    }
    doc.beginEdit("Template settings");
    if (t.background) doc.sceneForEdit().settings().backgroundColor = *t.background;
    // Side view: falling below the level brings the player back.
    if (type == project::GameType::Platformer && bottom > 0.0f) doc.sceneForEdit().settings().killPlaneY = bottom + 48.0f;
    doc.markChanged();
    doc.endEdit();
    return {};
}

Result<std::unique_ptr<EditorProject>> createFromTemplate(const std::filesystem::path& folder, std::string name,
                                                          const TemplateInfo& info, const Library& library) {
    NewProjectOptions options;
    options.gameType = info.manifest.gameType;
    if (!info.copyFrom.empty()) {
        options.templateFolder = info.copyFrom;
        auto copied = EditorProject::create(folder, std::move(name), options);
        if (copied) log::info("Made '{}' from the template '{}'", copied.value()->manifest().name, info.manifest.name);
        return copied;
    }
    auto created = EditorProject::create(folder, std::move(name), options);
    if (!created) return created.error();
    EditorProject& project = *created.value();
    const assets::AssetId sceneId = project.manifest().startScene;
    auto scene = project.loadScene(sceneId);
    if (!scene) return scene.error();
    SceneDocument doc(sceneId, std::move(scene.value()));
    if (auto built = buildTemplate(project, doc, library, info.manifest); !built) {
        return makeError(built.error().code, "The template '{}' could not be built: {}", info.manifest.name,
                         built.error().message);
    }
    if (auto saved = doc.save(project); !saved) return saved.error();
    log::info("Made '{}' from the template '{}'", project.manifest().name, info.manifest.name);
    return created;
}

} // namespace px::editor
