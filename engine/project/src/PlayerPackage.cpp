#include "px/project/Package.hpp"

#include "px/project/Prefab.hpp"
#include "px/project/Project.hpp"
#include "px/project/SceneFormat.hpp"
#include "px/scene/Services.hpp"

#include <algorithm>
#include <set>
#include <string>

namespace px::project {

namespace {

std::string textOf(const PackageFile& file) { return std::string(file.data.begin(), file.data.end()); }

void setText(PackageFile& file, const std::string& text) { file.data.assign(text.begin(), text.end()); }

// What is left of a scene for players; the behaviours it still uses go into `used`.
void stripScene(scene::Scene& scene, std::set<assets::AssetId>& used) {
    for (const auto kind : {scene::ServiceKind::ServerScripts, scene::ServiceKind::ServerVault}) {
        const scene::Entity service = scene::findService(scene, kind);
        if (service.isNull()) continue;
        for (const scene::Entity child : scene.children(service)) scene.destroyEntity(child);
    }
    const scene::ServiceIndex index(scene);
    for (const scene::Entity e : scene.entities()) {
        if (const auto* module = scene.tryGet<scene::ModuleScript>(e)) used.insert(module->script);
        if (scene.tryGet<scene::Scripts>(e) == nullptr) continue;
        if (scene::isClientService(index.serviceOf(e))) {
            for (const auto& attached : scene.get<scene::Scripts>(e).items) used.insert(attached.script);
        } else {
            scene.registry().remove<scene::Scripts>(e);
        }
    }
}

} // namespace

Result<Package> playerPackage(const Package& full) {
    Package out = full;
    PackageFile* projectFile = nullptr;
    for (PackageFile& f : out.files) {
        if (f.path == "project.json") projectFile = &f;
    }
    if (projectFile == nullptr) return makeError(ErrorCode::InvalidData, "The package has no project.json");
    auto manifest = parseProjectManifest(textOf(*projectFile), "project.json");
    if (!manifest) return manifest.error();
    const assets::AssetRegistry& registry = manifest->assets;

    const auto fileFor = [&](const assets::AssetEntry& entry) -> PackageFile* {
        for (PackageFile& f : out.files) {
            if (f.path == entry.path) return &f;
        }
        return nullptr;
    };

    std::set<assets::AssetId> used;
    for (const assets::AssetEntry& entry : registry.entries()) {
        if (entry.type != assets::AssetType::Scene && entry.type != assets::AssetType::Prefab) continue;
        PackageFile* file = fileFor(entry);
        if (file == nullptr) return makeError(ErrorCode::NotFound, "The package has no {}", entry.path);
        if (entry.type == assets::AssetType::Scene) {
            auto scene = parseScene(textOf(*file), entry.path, &registry);
            if (!scene) return scene.error();
            stripScene(scene.value(), used);
            setText(*file, serializeScene(scene.value()));
        } else {
            auto prefab = parsePrefab(textOf(*file), entry.path, &registry);
            if (!prefab) return prefab.error();
            for (const scene::Entity e : prefab->entities()) {
                if (const auto* module = prefab->tryGet<scene::ModuleScript>(e)) used.insert(module->script);
                if (prefab->tryGet<scene::Scripts>(e) != nullptr) prefab->registry().remove<scene::Scripts>(e);
            }
            setText(*file, serializePrefab(prefab.value()));
        }
    }

    // Behaviours nothing left uses are not sent.
    std::vector<assets::AssetEntry> unused;
    for (const assets::AssetEntry& entry : registry.entries()) {
        if (assets::isBehaviour(entry.type) && !used.contains(entry.id)) unused.push_back(entry);
    }
    for (const assets::AssetEntry& entry : unused) {
        (void)manifest->assets.remove(entry.id);
        std::erase_if(out.files, [&](const PackageFile& f) { return f.path == entry.path; });
    }
    for (PackageFile& f : out.files) {
        if (f.path == "project.json") setText(f, serializeProjectManifest(manifest.value()));
    }
    return out;
}

} // namespace px::project
