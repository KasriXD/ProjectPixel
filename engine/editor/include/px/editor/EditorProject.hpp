#pragma once

#include "px/assets/AssetRegistry.hpp"
#include "px/assets/NormalMaps.hpp"
#include "px/core/FileSystem.hpp"
#include "px/core/Result.hpp"
#include "px/fontbake/FontBaker.hpp"
#include "px/project/Animation.hpp"
#include "px/project/Library.hpp"
#include "px/project/Prefab.hpp"
#include "px/project/Project.hpp"
#include "px/project/Tileset.hpp"
#include "px/scene/Scene.hpp"
#include "px/scripting/Graph.hpp"
#include "px/scripting/ScriptLibrary.hpp"
#include "px/scripting/ScriptSystem.hpp"

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// The editor model: everything Studio does to a project, without any UI.
// Studio's panels call these classes; tests drive them directly. See
// docs/studio.md and docs/adr/0015-studio-architecture.md.
namespace px::editor {

// Where an asset is used, for "find references" and safe deletion.
struct AssetUse {
    assets::AssetId scene; // the scene, prefab or animation that uses it
    std::string sceneName;
    std::string entityName; // empty for an animation
    assets::AssetType where = assets::AssetType::Scene;
};

// A script's compile result and what it declares (for the inspector).
struct ScriptInfo {
    bool compiled = false;
    std::string error; // compile or load error, empty if fine
    scripting::BehaviourDescription behaviour;
    bool module = false; // a module script of the open scene: checked by requiring it
};

// What a new script starts as.
enum class ScriptTemplate {
    Behaviour, // attached to entities: properties, Start, Tick
    Server,    // in Server Scripts: Start and PlayerJoined
    Module,    // a module script: a table of functions for require
    Client,    // in Player Screen, Player Setup or Loads First: runs on each player's computer
};

struct NewProjectOptions {
    project::GameType gameType = project::GameType::Platformer;
    std::optional<std::filesystem::path> templateFolder; // an example project to copy
};

// Input actions a new project of this game type starts with.
[[nodiscard]] project::InputConfig defaultInput(project::GameType type);

// An open project folder.
//
// Asset operations (import, create, rename, delete) change files on disk
// and save project.json immediately, so the folder is always consistent.
// Settings edits (manifest()) are kept in memory until saveManifest().
class EditorProject {
public:
    // Opens a folder containing project.json.
    [[nodiscard]] static Result<std::unique_ptr<EditorProject>> open(const std::filesystem::path& folder);

    // Creates a new project in `folder`, which must not exist or be empty.
    // With a template folder (an example project), its files are copied and
    // the project gets a new id and the given name (the game type is the
    // template's); otherwise an empty project of `options.gameType` with one
    // scene containing a camera is created.
    [[nodiscard]] static Result<std::unique_ptr<EditorProject>> create(const std::filesystem::path& folder,
                                                                      std::string name,
                                                                      const NewProjectOptions& options = {});

    [[nodiscard]] const std::filesystem::path& root() const { return m_root; }
    [[nodiscard]] const IFileSystem& files() const { return m_files; }
    [[nodiscard]] std::string displayName() const { return m_manifest.name; }

    // --- Manifest (settings) -----------------------------------------------------------
    [[nodiscard]] const project::ProjectManifest& manifest() const { return m_manifest; }
    // For settings edits; call markManifestDirty() after changing it.
    [[nodiscard]] project::ProjectManifest& manifestForEdit() { return m_manifest; }
    void markManifestDirty() { m_manifestDirty = true; }
    [[nodiscard]] bool manifestDirty() const { return m_manifestDirty; }
    // Validates (by parsing the written text back) and writes project.json.
    [[nodiscard]] Status saveManifest();
    // Re-reads project.json from disk, discarding unsaved settings edits.
    [[nodiscard]] Status reloadManifest();

    // --- Assets ----------------------------------------------------------------------------
    [[nodiscard]] const assets::AssetRegistry& assets() const { return m_manifest.assets; }
    [[nodiscard]] const assets::AssetEntry* asset(assets::AssetId id) const { return m_manifest.assets.find(id); }

    // Copies a file from outside the project into it and registers it.
    // The type comes from the extension: .png .jpg .jpeg .bmp .tga (texture),
    // .wav .ogg .qoa (sound), .luau (script), .scene.json (scene), .prefab.json
    // (prefab), .anim.json (animation), .tileset.json (tileset), .font.json
    // (bitmap font; its texture must be in the project), .pxfont (outline
    // font). Files are checked
    // first (images and sounds decoded, scenes and prefabs parsed), so a broken
    // file is refused. TrueType and OpenType fonts go through importFont.
    [[nodiscard]] Result<assets::AssetId> importFile(const std::filesystem::path& source);
    // Bakes a TrueType or OpenType font into fonts/<name>.png (a texture) and
    // fonts/<name>.font.json (the font) and registers both. Returns the font.
    [[nodiscard]] Result<assets::AssetId> importFont(const std::filesystem::path& source,
                                                     const fontbake::BakeOptions& options);
    // Turns a TrueType or OpenType font into an outline font, drawn at any
    // size (fonts/<name>.pxfont, docs/text.md#outline-fonts), and registers it.
    [[nodiscard]] Result<assets::AssetId> importOutlineFont(const std::filesystem::path& source,
                                                            const fontbake::ImportOptions& options);
    // Every character other than plain English letters that the project's
    // saved scenes, prefabs, settings and scripts hold, sorted: Import Font
    // can keep only these (a Chinese game uses a few hundred of a font's
    // 30 000 letters, docs/text.md#chinese-japanese-and-korean).
    [[nodiscard]] std::vector<char32_t> charactersUsed() const;
    // Copies an asset from the starter library (see Library.hpp) into the
    // project, keeping its id, unless the project already has that id.
    [[nodiscard]] Result<assets::AssetId> addLibraryAsset(const project::LibraryAsset& asset,
                                                          const std::filesystem::path& file);
    // Creates scripts/<name>.luau from a template behaviour.
    [[nodiscard]] Result<assets::AssetId> createScript(std::string_view name,
                                                       ScriptTemplate kind = ScriptTemplate::Behaviour);
    // Creates shaders/<name>.shader from a starter shader (docs/shaders.md).
    [[nodiscard]] Result<assets::AssetId> createShader(std::string_view name);
    // Guesses a normal map for a picture (docs/lighting.md#normal-maps) and
    // saves it next to it as <name>_normal.png, a picture with the same look
    // and detail. With `into` (a normal map made before), that picture is
    // made again instead. Returns the normal map.
    [[nodiscard]] Result<assets::AssetId>
    makeNormalMap(assets::AssetId picture, const assets::NormalMapSettings& settings, assets::AssetId into = {});
    // Creates scenes/<name>.scene.json containing a camera.
    [[nodiscard]] Result<assets::AssetId> createScene(std::string_view name);
    [[nodiscard]] Status renameAsset(assets::AssetId id, std::string name);
    // A picture's filtering (smooth or pixel art) and detail (picture pixels
    // per game pixel, docs/high-resolution.md#detail); saved at once.
    [[nodiscard]] Status setPictureLook(assets::AssetId id, assets::TextureFilter filter, int detail);
    // Every picture smooth or pixel art (Project Settings' Look); returns how many changed.
    [[nodiscard]] Result<int> setAllPicturesFilter(assets::TextureFilter filter);
    // Removes an unused asset from the project and deletes its file.
    // Refused while scenes use it (see findUses) or for the start scene.
    [[nodiscard]] Status deleteAsset(assets::AssetId id, const std::vector<std::pair<assets::AssetId, const scene::Scene*>>&
                                                             openScenes = {});
    // Scenes, prefabs and entities that use the asset. Files are read from
    // disk unless given in `openScenes` (unsaved editor state).
    [[nodiscard]] std::vector<AssetUse> findUses(
        assets::AssetId id, const std::vector<std::pair<assets::AssetId, const scene::Scene*>>& openScenes = {}) const;
    [[nodiscard]] Status setStartScene(assets::AssetId id);

    // Full path of an asset's file on disk (for "open in external editor").
    [[nodiscard]] std::filesystem::path absolutePath(assets::AssetId id) const;

    // --- Prefabs ---------------------------------------------------------------------------
    // Creates prefabs/<name>.prefab.json with `content` (one root entity; see
    // project::prefabFromEntities). Prefab files are written at once: they
    // have no unsaved state.
    [[nodiscard]] Result<assets::AssetId> createPrefab(std::string_view name, const scene::Scene& content);
    [[nodiscard]] Result<project::Prefab> loadPrefab(assets::AssetId id) const;
    // Validates and writes a prefab file.
    [[nodiscard]] Status savePrefab(assets::AssetId id, const scene::Scene& content);
    // Every prefab as saved, for play mode.
    [[nodiscard]] Result<std::shared_ptr<const project::PrefabLibrary>> buildPrefabLibrary() const;

    // --- Animation clips ----------------------------------------------------------------
    // Creates animations/<name>.anim.json. Written at once, like prefabs.
    [[nodiscard]] Result<assets::AssetId> createAnimation(std::string_view name, const project::AnimationClip& clip);
    [[nodiscard]] Result<project::AnimationClip> loadAnimation(assets::AssetId id) const;
    [[nodiscard]] Status saveAnimation(assets::AssetId id, const project::AnimationClip& clip);
    [[nodiscard]] Result<std::shared_ptr<const project::AnimationLibrary>> buildAnimationLibrary() const;
    // A clip of `texture` cut into `cellSize` cells: the cells of the first
    // row that are not fully transparent (a sprite strip), at 8 frames per second.
    [[nodiscard]] Result<project::AnimationClip> clipFromSheet(assets::AssetId texture, Vec2 cellSize) const;

    // --- Visual scripts (graphs) --------------------------------------------------------------
    // Creates graphs/<name>.graph.json with a small starting graph. Graphs are
    // behaviours like scripts: attached the same way, described by scriptInfo.
    [[nodiscard]] Result<assets::AssetId> createGraph(std::string_view name);
    [[nodiscard]] Result<scripting::Graph> loadGraph(assets::AssetId id) const;
    // Writes the graph at once (Studio's graph editor saves as it goes).
    [[nodiscard]] Status saveGraph(assets::AssetId id, const scripting::Graph& graph);

    // --- Tilesets (what the tiles of a tileset image are) -----------------------------------
    [[nodiscard]] Result<project::Tileset> loadTileset(assets::AssetId id) const;
    [[nodiscard]] Status saveTileset(assets::AssetId id, const project::Tileset& tileset);
    [[nodiscard]] Result<std::shared_ptr<const project::TilesetLibrary>> buildTilesetLibrary() const;
    // The tileset of an image with tiles of `tileSize` (nil if it has none).
    [[nodiscard]] assets::AssetId tilesetFor(assets::AssetId texture, Vec2 tileSize) const;
    // The tileset of the image, creating tilesets/<image>.tileset.json (every
    // tile solid) if there is none yet.
    [[nodiscard]] Result<assets::AssetId> createTileset(assets::AssetId texture, Vec2 tileSize);

    // --- Scenes ----------------------------------------------------------------------------
    [[nodiscard]] Result<scene::Scene> loadScene(assets::AssetId id, std::vector<std::string>* warnings = nullptr) const;
    // Validates and writes a scene file.
    [[nodiscard]] Status saveScene(assets::AssetId id, const scene::Scene& scene);

    // --- Scripts (and shaders, whose text is kept the same way) ----------------------------
    // Text of a script or shader as Studio's editors show it: the unsaved
    // buffer if there is one, otherwise the file.
    [[nodiscard]] Result<std::string> scriptText(assets::AssetId id) const;
    // Keeps unsaved script text in memory; play mode and the inspector use it.
    void setScriptBuffer(assets::AssetId id, std::string text);
    void discardScriptBuffer(assets::AssetId id);
    [[nodiscard]] bool scriptBufferDirty(assets::AssetId id) const;
    [[nodiscard]] bool anyScriptBufferDirty() const;
    [[nodiscard]] Status saveScript(assets::AssetId id);
    [[nodiscard]] Status saveAllScripts();

    // Compiles every script (unsaved buffers included); one broken script
    // does not hide the others. Called on demand and cached.
    void refreshScripts();
    [[nodiscard]] const ScriptInfo* scriptInfo(assets::AssetId id);
    // The open scene's module scripts (scene::moduleScripts), which scripts may
    // require; when they change, every script is checked again.
    void setModules(scripting::ModuleList modules);
    // Where the scene's scripts run (docs/client-scripts.md): scripts on the
    // client services' items are checked as client scripts, with the module
    // scripts client scripts can require; the others with the server's.
    void setClientScripts(std::set<assets::AssetId> scripts, scripting::ModuleList clientModules,
                          scripting::ModuleList serverModules);
    [[nodiscard]] bool isClientScript(assets::AssetId id) const { return m_clientScripts.contains(id); }
    [[nodiscard]] const scripting::ModuleList& modules() const { return m_modules; }
    // True (once) if a script file was changed by another program since the
    // last refresh; the next scriptInfo() call recompiles.
    [[nodiscard]] bool checkScriptsChangedOnDisk();
    // All scripts compiled together, for play mode. Fails on the first error.
    [[nodiscard]] Result<std::shared_ptr<const scripting::ScriptLibrary>> buildScriptLibrary() const;

private:
    EditorProject(std::filesystem::path root, project::ProjectManifest manifest);

    [[nodiscard]] Result<std::string> uniquePath(std::string_view folder, std::string_view stem,
                                                 std::string_view extension) const;
    // `wanted`, or "wanted 2", "wanted 3", ... if another asset of the type has that name.
    [[nodiscard]] std::string uniqueAssetName(std::string_view wanted, assets::AssetType type) const;
    [[nodiscard]] Result<std::string> readSource(assets::AssetId id) const;
    [[nodiscard]] ScriptInfo describeScript(const assets::AssetEntry& entry) const;

    std::filesystem::path m_root;
    DirectoryFileSystem m_files;
    project::ProjectManifest m_manifest;
    bool m_manifestDirty = false;

    struct ScriptBuffer {
        std::string text;
        bool dirty = false;
    };
    std::map<assets::AssetId, ScriptBuffer> m_scriptBuffers;
    std::map<assets::AssetId, ScriptInfo> m_scriptInfo;
    std::map<assets::AssetId, std::filesystem::file_time_type> m_scriptTimes;
    std::set<assets::AssetId> m_staleScripts; // changed since last described
    scripting::ModuleList m_modules;
    std::set<assets::AssetId> m_clientScripts;
    scripting::ModuleList m_clientModules;
    std::optional<scripting::ModuleList> m_serverModules; // until set: m_modules
    bool m_scriptsStale = true;               // everything must be described again
};

// "Enemy Patrol" -> "enemy_patrol" (file names); empty if nothing usable.
[[nodiscard]] std::string toFileStem(std::string_view name);
// "enemy patrol" -> "EnemyPatrol" (Luau identifiers); "Behaviour" if nothing usable.
[[nodiscard]] std::string toIdentifier(std::string_view name);

} // namespace px::editor
