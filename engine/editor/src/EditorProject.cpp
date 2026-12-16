#include "px/editor/EditorProject.hpp"

#include "px/assets/Image.hpp"
#include "px/assets/NormalMaps.hpp"
#include "px/audio/Sound.hpp"
#include "px/core/Log.hpp"
#include "px/core/Utf8.hpp"
#include "px/project/Font.hpp"
#include "px/project/OutlineFont.hpp"
#include "px/project/Prefab.hpp"
#include "px/project/SceneFormat.hpp"
#include "px/scene/ComponentInfo.hpp"
#include "px/scripting/Graph.hpp"
#include "px/shading/Shader.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <system_error>

namespace px::editor {

namespace {

constexpr std::size_t kMaxNameLength = 100;

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool endsWith(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

Status checkName(std::string_view name, std::string_view what) {
    if (name.empty()) return makeError(ErrorCode::InvalidArgument, "The {} name may not be empty", what);
    if (name.size() > kMaxNameLength) {
        return makeError(ErrorCode::InvalidArgument, "The {} name is longer than {} characters", what, kMaxNameLength);
    }
    return {};
}

Result<std::vector<std::uint8_t>> readExternalFile(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) {
        return makeError(ErrorCode::NotFound, "{} is not a file", path.generic_string());
    }
    const auto size = std::filesystem::file_size(path, ec);
    if (ec) return makeError(ErrorCode::IoError, "Cannot read {}: {}", path.generic_string(), ec.message());
    if (size > IFileSystem::kMaxFileSize) {
        return makeError(ErrorCode::LimitExceeded, "{} is larger than {} MiB", path.generic_string(),
                         IFileSystem::kMaxFileSize / (1024 * 1024));
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) return makeError(ErrorCode::IoError, "Cannot open {}", path.generic_string());
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    if (size > 0 && !in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size))) {
        return makeError(ErrorCode::IoError, "Failed while reading {}", path.generic_string());
    }
    return data;
}

// Relative path of `file` inside `root`, if it is inside.
std::optional<std::string> pathInside(const std::filesystem::path& root, const std::filesystem::path& file) {
    std::error_code ec;
    const auto r = std::filesystem::weakly_canonical(root, ec);
    if (ec) return std::nullopt;
    const auto f = std::filesystem::weakly_canonical(file, ec);
    if (ec) return std::nullopt;
    const auto rel = f.lexically_relative(r);
    if (rel.empty() || rel.native().starts_with(std::filesystem::path("..").native())) return std::nullopt;
    auto normalized = normalizeRelativePath(rel.generic_string());
    if (!normalized) return std::nullopt;
    return normalized.value();
}

std::string scriptTemplate(std::string_view displayName, const std::string& identifier) {
    return std::format(R"lua(-- {0}: describe what this behaviour does.
-- Attach it to an entity in Studio (Properties > Add Script). Values
-- declared below appear in Properties and can be set per entity.
-- API reference: docs/scripting-api.md

local {1} = {{
    properties = {{
        speed = 60,
    }},
}}

function {1}:Start()
    -- Runs once, before the first Tick.
end

function {1}:Tick(dt)
    -- Runs every simulation tick; dt is the tick length in seconds.
end

return {1}
)lua",
                       displayName, identifier);
}

std::string serverScriptTemplate(std::string_view displayName, const std::string& identifier) {
    return std::format(R"lua(-- {0}: runs on the server when the game starts (it is in Server Scripts).
-- Players never get this script. API reference: docs/scripting-api.md

local {1} = {{}}

function {1}:Start()
    -- Runs once when the game starts: set the game up here.
end

function {1}:PlayerJoined(player)
    -- Runs for every player who joins (playing alone: once, at the start).
end

return {1}
)lua",
                       displayName, identifier);
}

std::string clientScriptTemplate(std::string_view displayName, const std::string& identifier) {
    return std::format(R"lua(-- {0}: a client script. It runs on each player's own computer and can
-- change only that player's screen and setup items; it sees the world but
-- cannot change it. Talk to the server with Events.toServer and
-- Events.onServer. Guide: docs/client-scripts.md

local {1} = {{}}

function {1}:Start()
    -- Runs once on the player's computer: Players.localPlayer() is your character.
    Events.onServer("message", function(text)
        -- The server sent this player a message: Events.toPlayer(player, "message", text)
        print(text)
    end)
end

function {1}:Tick(dt)
    -- Runs every frame on the player's computer.
end

return {1}
)lua",
                       displayName, identifier);
}

std::string moduleTemplate(std::string_view displayName, const std::string& identifier) {
    return std::format(R"lua(-- {0}: code that scripts share. A script gets the table below with
--     local {1} = require("{0}")
-- (the name of this module script in the Explorer). Its code runs once, the
-- first time it is required. API reference: docs/scripting-api.md

local {1} = {{}}

function {1}.greet(name)
    return "Hello, " .. name
end

return {1}
)lua",
                       displayName, identifier);
}

// A name as a Luau string literal.
std::string luauString(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') out += '\\';
        if (c == '\n') {
            out += "\\n";
            continue;
        }
        out += c;
    }
    return out + "\"";
}

scene::Scene newSceneContent(std::string_view name, Vec2i resolution, project::GameType type) {
    scene::Scene scene;
    scene.setName(std::string(name));
    if (type == project::GameType::Platformer) {
        // Players who fall off the level respawn instead of falling forever.
        scene.settings().killPlaneY = static_cast<float>(resolution.y) * 2.0f;
    } else {
        scene.settings().backgroundColor = Color{62, 142, 65, 255}; // grass beyond the map's edge
    }
    const scene::Entity camera = scene.createEntity("Main Camera");
    const Vec2 center{static_cast<float>(resolution.x) * 0.5f, static_cast<float>(resolution.y) * 0.5f};
    scene.set(camera, scene::Transform{center});
    scene::Camera cam;
    cam.clampToBounds = true;
    scene.set(camera, cam);
    return scene;
}

} // namespace

std::string toFileStem(std::string_view name) {
    std::string out;
    bool pendingSeparator = false;
    for (const char raw : name) {
        const auto c = static_cast<unsigned char>(raw);
        if (std::isalnum(c) != 0 && c < 128) {
            if (pendingSeparator && !out.empty()) out += '_';
            pendingSeparator = false;
            out += static_cast<char>(std::tolower(c));
        } else {
            pendingSeparator = true;
        }
        if (out.size() >= 48) break;
    }
    return out;
}

std::string toIdentifier(std::string_view name) {
    std::string out;
    bool upperNext = true;
    for (const char raw : name) {
        const auto c = static_cast<unsigned char>(raw);
        if (std::isalnum(c) != 0 && c < 128) {
            out += upperNext ? static_cast<char>(std::toupper(c)) : static_cast<char>(c);
            upperNext = false;
        } else {
            upperNext = true;
        }
        if (out.size() >= 48) break;
    }
    if (out.empty()) return "Behaviour";
    if (std::isdigit(static_cast<unsigned char>(out.front())) != 0) out.insert(out.begin(), 'B');
    return out;
}

EditorProject::EditorProject(std::filesystem::path root, project::ProjectManifest manifest)
    : m_root(std::move(root)), m_files(m_root), m_manifest(std::move(manifest)) {}

Result<std::unique_ptr<EditorProject>> EditorProject::open(const std::filesystem::path& folder) {
    std::error_code ec;
    const auto root = std::filesystem::absolute(folder, ec).lexically_normal();
    if (ec) return makeError(ErrorCode::InvalidArgument, "Invalid folder {}", folder.generic_string());
    DirectoryFileSystem fs(root);
    if (!fs.exists(project::kProjectFileName)) {
        return makeError(ErrorCode::NotFound, "{} does not contain a project ({} is missing)", root.generic_string(),
                         project::kProjectFileName);
    }
    auto manifest = project::loadProjectManifest(fs);
    if (!manifest) return manifest.error();
    return std::unique_ptr<EditorProject>(new EditorProject(root, std::move(manifest.value())));
}

project::InputConfig defaultInput(project::GameType type) {
    project::InputConfig input;
    input.actions = {{"move_left", {Key::Left, Key::A}}, {"move_right", {Key::Right, Key::D}}};
    if (type == project::GameType::TopDown) {
        input.actions.push_back({"move_up", {Key::Up, Key::W}});
        input.actions.push_back({"move_down", {Key::Down, Key::S}});
    } else {
        input.actions.push_back({"jump", {Key::Space, Key::Z, Key::Up, Key::W}});
    }
    return input;
}

Result<std::unique_ptr<EditorProject>> EditorProject::create(const std::filesystem::path& folder, std::string name,
                                                             const NewProjectOptions& options) {
    const auto& templateFolder = options.templateFolder;
    if (auto ok = checkName(name, "project"); !ok) return ok.error();
    std::error_code ec;
    const auto root = std::filesystem::absolute(folder, ec).lexically_normal();
    if (ec) return makeError(ErrorCode::InvalidArgument, "Invalid folder {}", folder.generic_string());
    if (std::filesystem::exists(root, ec)) {
        if (!std::filesystem::is_directory(root, ec)) {
            return makeError(ErrorCode::InvalidArgument, "{} exists and is not a folder", root.generic_string());
        }
        if (!std::filesystem::is_empty(root, ec)) {
            return makeError(ErrorCode::InvalidArgument, "{} is not empty; choose a new or empty folder",
                             root.generic_string());
        }
    }
    std::filesystem::create_directories(root, ec);
    if (ec) return makeError(ErrorCode::IoError, "Cannot create {}: {}", root.generic_string(), ec.message());

    if (templateFolder) {
        std::filesystem::copy(*templateFolder, root,
                              std::filesystem::copy_options::recursive | std::filesystem::copy_options::skip_symlinks,
                              ec);
        if (ec) {
            return makeError(ErrorCode::IoError, "Cannot copy the template {}: {}", templateFolder->generic_string(),
                             ec.message());
        }
        auto opened = open(root);
        if (!opened) return opened.error();
        auto& project = *opened.value();
        project.m_manifest.id = Guid::generate();
        project.m_manifest.name = std::move(name);
        if (auto saved = project.saveManifest(); !saved) return saved.error();
        return opened;
    }

    project::ProjectManifest manifest;
    manifest.id = Guid::generate();
    manifest.name = std::move(name);
    manifest.settings.gameType = options.gameType;
    manifest.input = defaultInput(options.gameType);
    std::unique_ptr<EditorProject> project(new EditorProject(root, std::move(manifest)));
    auto scene = project->createScene("Main");
    if (!scene) return scene.error();
    return project;
}

// --- Manifest ----------------------------------------------------------------------------------

Status EditorProject::saveManifest() {
    const std::string text = project::serializeProjectManifest(m_manifest);
    if (auto check = project::parseProjectManifest(text, project::kProjectFileName); !check) {
        return makeError(ErrorCode::InvalidData, "The project settings are invalid and were not saved: {}",
                         check.error().message);
    }
    if (auto written = m_files.writeText(project::kProjectFileName, text); !written) return written;
    m_manifestDirty = false;
    return {};
}

Status EditorProject::reloadManifest() {
    auto manifest = project::loadProjectManifest(m_files);
    if (!manifest) return manifest.error();
    m_manifest = std::move(manifest.value());
    m_manifestDirty = false;
    m_scriptsStale = true;
    return {};
}

// --- Assets -----------------------------------------------------------------------------------

std::string EditorProject::uniqueAssetName(std::string_view wanted, assets::AssetType type) const {
    const auto taken = [&](std::string_view name) {
        const auto& entries = m_manifest.assets.entries();
        return std::any_of(entries.begin(), entries.end(),
                           [&](const assets::AssetEntry& e) { return e.type == type && e.name == name; });
    };
    if (!taken(wanted)) return std::string(wanted);
    for (int i = 2;; ++i) {
        std::string candidate = std::format("{} {}", wanted, i);
        if (!taken(candidate)) return candidate;
    }
}

Result<std::string> EditorProject::uniquePath(std::string_view folder, std::string_view stem,
                                              std::string_view extension) const {
    const std::string base = stem.empty() ? std::string("asset") : std::string(stem);
    for (int n = 1; n < 10000; ++n) {
        const std::string candidate =
            std::format("{}/{}{}{}", folder, base, n == 1 ? std::string() : std::format("-{}", n), extension);
        auto normalized = normalizeRelativePath(candidate);
        if (!normalized) return normalized.error();
        const bool registered = std::any_of(m_manifest.assets.entries().begin(), m_manifest.assets.entries().end(),
                                            [&](const assets::AssetEntry& e) { return e.path == normalized.value(); });
        if (!registered && !m_files.exists(normalized.value())) return normalized.value();
    }
    return makeError(ErrorCode::LimitExceeded, "Could not find a free file name for {}", base);
}

Result<assets::AssetId> EditorProject::importFile(const std::filesystem::path& source) {
    const std::string fileName = source.filename().string();
    const std::string lowered = lower(fileName);
    assets::AssetType type;
    std::string folder;
    std::string extension;
    std::string stem;
    if (endsWith(lowered, ".scene.json")) {
        type = assets::AssetType::Scene;
        folder = "scenes";
        extension = ".scene.json";
        stem = fileName.substr(0, fileName.size() - extension.size());
    } else if (endsWith(lowered, ".graph.json")) {
        type = assets::AssetType::Graph;
        folder = "graphs";
        extension = ".graph.json";
        stem = fileName.substr(0, fileName.size() - extension.size());
    } else if (endsWith(lowered, ".tileset.json")) {
        type = assets::AssetType::Tileset;
        folder = "tilesets";
        extension = ".tileset.json";
        stem = fileName.substr(0, fileName.size() - extension.size());
    } else if (endsWith(lowered, ".anim.json")) {
        type = assets::AssetType::Animation;
        folder = "animations";
        extension = ".anim.json";
        stem = fileName.substr(0, fileName.size() - extension.size());
    } else if (endsWith(lowered, ".font.json")) {
        type = assets::AssetType::Font;
        folder = "fonts";
        extension = ".font.json";
        stem = fileName.substr(0, fileName.size() - extension.size());
    } else if (endsWith(lowered, ".pxfont")) {
        type = assets::AssetType::Font;
        folder = "fonts";
        extension = ".pxfont";
        stem = fileName.substr(0, fileName.size() - extension.size());
    } else if (endsWith(lowered, ".prefab.json")) {
        type = assets::AssetType::Prefab;
        folder = "prefabs";
        extension = ".prefab.json";
        stem = fileName.substr(0, fileName.size() - extension.size());
    } else {
        const std::string ext = lower(source.extension().string());
        stem = source.stem().string();
        if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga") {
            type = assets::AssetType::Texture;
            folder = "assets";
            extension = ext;
        } else if (ext == ".wav" || ext == ".ogg" || ext == ".qoa") {
            type = assets::AssetType::Sound;
            folder = "sounds";
            extension = ext;
        } else if (ext == ".ttf" || ext == ".otf" || ext == ".ttc") {
            return makeError(ErrorCode::Unsupported,
                             "'{}' is a TrueType or OpenType font: use Import Font to make an outline font or a "
                             "bitmap font of it",
                             fileName);
        } else if (ext == ".luau" || ext == ".lua") {
            type = assets::AssetType::Script;
            folder = "scripts";
            extension = ".luau";
        } else if (ext == ".shader") {
            type = assets::AssetType::Shader;
            folder = "shaders";
            extension = ".shader";
        } else {
            return makeError(
                ErrorCode::Unsupported,
                "Cannot import '{}': supported files are images (.png .jpg .bmp .tga), sounds (.wav "
                ".ogg .qoa), Luau scripts (.luau), visual scripts (.graph.json), scenes (.scene.json), "
                "prefabs (.prefab.json), animations (.anim.json), tilesets (.tileset.json), shaders (.shader) and "
                "fonts (.pxfont and .font.json, or .ttf and .otf with Import Font)",
                fileName);
        }
    }

    auto bytes = readExternalFile(source);
    if (!bytes) return bytes.error();
    if (type == assets::AssetType::Texture) {
        auto image = assets::decodeImage(bytes.value(), fileName);
        if (!image) return makeError(image.error().code, "Cannot import '{}': {}", fileName, image.error().message);
    } else if (type == assets::AssetType::Sound) {
        auto sound = audio::decodeSound(bytes.value());
        if (!sound) return makeError(sound.error().code, "Cannot import '{}': {}", fileName, sound.error().message);
    } else if (type == assets::AssetType::Font && extension == ".pxfont") {
        auto font = project::decodeOutlineFont(bytes.value(), fileName);
        if (!font) return makeError(font.error().code, "Cannot import '{}': {}", fileName, font.error().message);
    } else if (type == assets::AssetType::Font) {
        const std::string text(bytes->begin(), bytes->end());
        auto font = project::parseFont(text, fileName, &m_manifest.assets);
        if (!font) return makeError(font.error().code, "Cannot import '{}': {}", fileName, font.error().message);
    } else if (type == assets::AssetType::Scene) {
        const std::string text(bytes->begin(), bytes->end());
        auto scene = project::parseScene(text, fileName, &m_manifest.assets);
        if (!scene) return makeError(scene.error().code, "Cannot import '{}': {}", fileName, scene.error().message);
    } else if (type == assets::AssetType::Graph) {
        const std::string text(bytes->begin(), bytes->end());
        auto graph = scripting::parseGraph(text, fileName);
        if (!graph) return makeError(graph.error().code, "Cannot import '{}': {}", fileName, graph.error().message);
    } else if (type == assets::AssetType::Tileset) {
        const std::string text(bytes->begin(), bytes->end());
        auto tileset = project::parseTileset(text, fileName, &m_manifest.assets);
        if (!tileset) return makeError(tileset.error().code, "Cannot import '{}': {}", fileName, tileset.error().message);
    } else if (type == assets::AssetType::Animation) {
        const std::string text(bytes->begin(), bytes->end());
        auto clip = project::parseAnimation(text, fileName, &m_manifest.assets);
        if (!clip) return makeError(clip.error().code, "Cannot import '{}': {}", fileName, clip.error().message);
    } else if (type == assets::AssetType::Prefab) {
        const std::string text(bytes->begin(), bytes->end());
        auto prefab = project::parsePrefab(text, fileName, &m_manifest.assets);
        if (!prefab) return makeError(prefab.error().code, "Cannot import '{}': {}", fileName, prefab.error().message);
    }

    // A file that is already inside the project is registered where it is.
    std::string path;
    bool copied = false;
    if (auto inside = pathInside(m_root, source)) {
        for (const auto& e : m_manifest.assets.entries()) {
            if (e.path == *inside) return e.id; // already part of the project
        }
        path = *inside;
    } else {
        auto unique = uniquePath(folder, toFileStem(stem).empty() ? std::string("asset") : toFileStem(stem), extension);
        if (!unique) return unique.error();
        path = unique.value();
        const std::string_view content(reinterpret_cast<const char*>(bytes->data()), bytes->size());
        if (auto written = m_files.writeText(path, content); !written) return written.error();
        copied = true;
    }

    assets::AssetEntry entry;
    entry.id = assets::AssetId{Guid::generate()};
    entry.type = type;
    entry.name = uniqueAssetName(stem, type);
    entry.path = path;
    // New pictures follow the game's look (docs/high-resolution.md): smooth in a smooth game.
    if (type == assets::AssetType::Texture && m_manifest.settings.display.look == project::Look::Smooth) {
        entry.filter = assets::TextureFilter::Linear;
    }
    if (auto added = m_manifest.assets.add(entry); !added) return added.error();
    if (auto saved = saveManifest(); !saved) {
        (void)m_manifest.assets.remove(entry.id);
        if (copied) {
            std::error_code ec;
            std::filesystem::remove(m_root / std::filesystem::path(path), ec);
        }
        return saved.error();
    }
    m_scriptsStale = true;
    log::info("Imported {} as {} '{}'", fileName, assets::assetTypeName(type), entry.name);
    return entry.id;
}

Result<assets::AssetId> EditorProject::importFont(const std::filesystem::path& source,
                                                  const fontbake::BakeOptions& options) {
    const std::string fileName = source.filename().string();
    auto bytes = readExternalFile(source);
    if (!bytes) return bytes.error();
    auto baked = fontbake::bakeFont(bytes.value(), options);
    if (!baked) return makeError(baked.error().code, "Cannot import '{}': {}", fileName, baked.error().message);
    auto png = assets::encodePng(baked->image);
    if (!png) return png.error();

    std::string stem = toFileStem(source.stem().string());
    if (stem.empty()) stem = "font";
    stem += std::format("_{}", options.pixelSize);
    auto imagePath = uniquePath("fonts", stem, ".png");
    if (!imagePath) return imagePath.error();
    auto fontPath = uniquePath("fonts", std::filesystem::path(imagePath.value()).stem().string(), ".font.json");
    if (!fontPath) return fontPath.error();

    const std::string name = std::format("{} {}", baked->familyName.empty() ? source.stem().string() : baked->familyName,
                                         options.pixelSize);
    assets::AssetEntry texture;
    texture.id = assets::AssetId{Guid::generate()};
    texture.type = assets::AssetType::Texture;
    texture.name = uniqueAssetName(name + " letters", assets::AssetType::Texture);
    texture.path = imagePath.value();
    texture.filter = options.smooth ? assets::TextureFilter::Linear : assets::TextureFilter::Nearest;
    texture.detail = options.detail; // the letters' pixels per game pixel, like the font's
    assets::AssetEntry font;
    font.id = assets::AssetId{Guid::generate()};
    font.type = assets::AssetType::Font;
    font.name = uniqueAssetName(name, assets::AssetType::Font);
    font.path = fontPath.value();
    baked->font.texture = texture.id;
    if (baked->font.source.empty()) baked->font.source = std::format("{} ({})", name, fileName);

    const auto removeFiles = [&] {
        std::error_code ec;
        std::filesystem::remove(m_root / std::filesystem::path(texture.path), ec);
        std::filesystem::remove(m_root / std::filesystem::path(font.path), ec);
    };
    const std::string_view pngText(reinterpret_cast<const char*>(png->data()), png->size());
    if (auto written = m_files.writeText(texture.path, pngText); !written) return written.error();
    if (auto written = m_files.writeText(font.path, project::serializeFont(baked->font)); !written) {
        removeFiles();
        return written.error();
    }
    if (auto added = m_manifest.assets.add(texture); !added) {
        removeFiles();
        return added.error();
    }
    if (auto added = m_manifest.assets.add(font); !added) {
        (void)m_manifest.assets.remove(texture.id);
        removeFiles();
        return added.error();
    }
    if (auto saved = saveManifest(); !saved) {
        (void)m_manifest.assets.remove(font.id);
        (void)m_manifest.assets.remove(texture.id);
        removeFiles();
        return saved.error();
    }
    log::info("Made font '{}' from {}: {} letters in a {}x{} image{}", font.name, fileName, baked->font.glyphs.size(),
              baked->image.width, baked->image.height,
              baked->missing.empty() ? std::string() : std::format(" ({} characters are not in it)", baked->missing.size()));
    return font.id;
}

std::vector<char32_t> EditorProject::charactersUsed() const {
    std::vector<char32_t> out;
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(m_root, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const std::string ext = it->path().extension().string();
        if (ext != ".json" && ext != ".luau") continue;
        if (it->file_size(ec) > (8u << 20)) continue;
        std::ifstream in(it->path(), std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        for (std::size_t pos = 0; pos < text.size();) {
            const char32_t c = utf8::next(text, pos);
            if (c >= 0x80 && c != 0xFFFD) out.push_back(c);
        }
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
    }
    return out;
}

Result<assets::AssetId> EditorProject::importOutlineFont(const std::filesystem::path& source,
                                                         const fontbake::ImportOptions& options) {
    const std::string fileName = source.filename().string();
    auto bytes = readExternalFile(source);
    if (!bytes) return bytes.error();
    auto imported = fontbake::importFont(bytes.value(), options);
    if (!imported) {
        return makeError(imported.error().code, "Cannot import '{}': {}", fileName, imported.error().message);
    }
    std::string stem = toFileStem(source.stem().string());
    if (stem.empty()) stem = "font";
    auto path = uniquePath("fonts", stem, ".pxfont");
    if (!path) return path.error();
    const std::string name = imported->familyName.empty() ? source.stem().string() : imported->familyName;
    assets::AssetEntry font;
    font.id = assets::AssetId{Guid::generate()};
    font.type = assets::AssetType::Font;
    font.name = uniqueAssetName(name, assets::AssetType::Font);
    font.path = path.value();
    if (imported->font.source.empty()) imported->font.source = std::format("{} ({})", name, fileName);
    const std::vector<std::uint8_t> file = project::encodeOutlineFont(imported->font);
    const std::string_view text(reinterpret_cast<const char*>(file.data()), file.size());
    if (auto written = m_files.writeText(font.path, text); !written) return written.error();
    const auto removeFile = [&] {
        std::error_code ec;
        std::filesystem::remove(m_root / std::filesystem::path(font.path), ec);
    };
    if (auto added = m_manifest.assets.add(font); !added) {
        removeFile();
        return added.error();
    }
    if (auto saved = saveManifest(); !saved) {
        (void)m_manifest.assets.remove(font.id);
        removeFile();
        return saved.error();
    }
    for (const std::string& warning : imported->warnings)
        log::warn("Font '{}': {}", font.name, warning);
    log::info("Made outline font '{}' from {}: {} letters, {} kerning pairs, {} rules{}", font.name, fileName,
              imported->font.glyphs.size(), imported->font.kerningPairs(), imported->font.ruleCount(),
              imported->missing.empty() ? std::string()
                                        : std::format(" ({} characters are not in it)", imported->missing.size()));
    return font.id;
}

Result<assets::AssetId> EditorProject::addLibraryAsset(const project::LibraryAsset& asset,
                                                       const std::filesystem::path& file) {
    const assets::AssetEntry& source = asset.entry;
    if (const auto* existing = m_manifest.assets.find(source.id)) {
        if (existing->type != source.type) {
            return makeError(ErrorCode::InvalidData, "The project already has a different asset with the id of '{}'",
                             source.name);
        }
        return existing->id;
    }
    auto bytes = readExternalFile(file);
    if (!bytes) return bytes.error();
    std::string folder;
    std::string extension = lower(file.extension().string());
    if (source.type == assets::AssetType::Texture) {
        auto image = assets::decodeImage(bytes.value(), source.name);
        if (!image) return makeError(image.error().code, "Library image '{}': {}", source.name, image.error().message);
        folder = "assets";
    } else if (source.type == assets::AssetType::Script) {
        folder = "scripts";
        extension = ".luau";
    } else if (source.type == assets::AssetType::Tileset) {
        const std::string text(bytes->begin(), bytes->end());
        if (auto tileset = project::parseTileset(text, source.name, &m_manifest.assets); !tileset) {
            return makeError(tileset.error().code, "Library tileset '{}': {}", source.name, tileset.error().message);
        }
        folder = "tilesets";
        extension = ".tileset.json";
    } else if (source.type == assets::AssetType::Animation) {
        const std::string text(bytes->begin(), bytes->end());
        if (auto clip = project::parseAnimation(text, source.name, &m_manifest.assets); !clip) {
            return makeError(clip.error().code, "Library animation '{}': {}", source.name, clip.error().message);
        }
        folder = "animations";
        extension = ".anim.json";
    } else if (source.type == assets::AssetType::Shader) {
        const std::string text(bytes->begin(), bytes->end());
        if (const auto compiled = shading::compile(text); !compiled.ok()) {
            return makeError(ErrorCode::InvalidData, "Library shader '{}': {}", source.name, compiled.error.describe());
        }
        folder = "shaders";
        extension = ".shader";
    } else {
        return makeError(ErrorCode::Unsupported, "Library asset '{}' has an unsupported type", source.name);
    }
    std::string fileStem = file.stem().string();
    if (source.type == assets::AssetType::Animation && endsWith(lower(fileStem), ".anim")) {
        fileStem.resize(fileStem.size() - 5);
    }
    if (source.type == assets::AssetType::Tileset && endsWith(lower(fileStem), ".tileset")) {
        fileStem.resize(fileStem.size() - 8);
    }
    const std::string stem = toFileStem(fileStem);
    auto path = uniquePath(folder, stem.empty() ? std::string("asset") : stem, extension);
    if (!path) return path.error();
    const std::string_view content(reinterpret_cast<const char*>(bytes->data()), bytes->size());
    if (auto written = m_files.writeText(path.value(), content); !written) return written.error();

    assets::AssetEntry entry = source;
    entry.path = path.value();
    entry.name = uniqueAssetName(source.name, source.type);
    if (auto added = m_manifest.assets.add(entry); !added) return added.error();
    if (auto saved = saveManifest(); !saved) {
        (void)m_manifest.assets.remove(entry.id);
        std::error_code ec;
        std::filesystem::remove(m_root / std::filesystem::path(entry.path), ec);
        return saved.error();
    }
    m_scriptsStale = true;
    log::info("Added {} '{}' from the library", assets::assetTypeName(entry.type), entry.name);
    return entry.id;
}

Result<assets::AssetId> EditorProject::createScript(std::string_view name, ScriptTemplate kind) {
    if (auto ok = checkName(name, "script"); !ok) return ok.error();
    auto path = uniquePath("scripts", toFileStem(name).empty() ? std::string("script") : toFileStem(name), ".luau");
    if (!path) return path.error();
    const std::string identifier = toIdentifier(name);
    const std::string text = kind == ScriptTemplate::Module   ? moduleTemplate(name, identifier)
                             : kind == ScriptTemplate::Server ? serverScriptTemplate(name, identifier)
                             : kind == ScriptTemplate::Client ? clientScriptTemplate(name, identifier)
                                                              : scriptTemplate(name, identifier);
    if (auto written = m_files.writeText(path.value(), text); !written) {
        return written.error();
    }
    assets::AssetEntry entry{assets::AssetId{Guid::generate()}, assets::AssetType::Script,
                             uniqueAssetName(name, assets::AssetType::Script),
                             path.value(), assets::TextureFilter::Nearest};
    if (auto added = m_manifest.assets.add(entry); !added) return added.error();
    if (auto saved = saveManifest(); !saved) {
        (void)m_manifest.assets.remove(entry.id);
        return saved.error();
    }
    m_scriptsStale = true;
    return entry.id;
}

Result<assets::AssetId> EditorProject::createShader(std::string_view name) {
    if (auto ok = checkName(name, "shader"); !ok) return ok.error();
    auto path = uniquePath("shaders", toFileStem(name).empty() ? std::string("shader") : toFileStem(name), ".shader");
    if (!path) return path.error();
    const std::string text = std::format("-- {}: a shader changes how a sprite's picture looks (docs/shaders.md).\n"
                                         "-- It runs for every pixel of the sprite: `color` starts as the picture's\n"
                                         "-- colour there, and what it holds at the end is drawn.\n"
                                         "\n"
                                         "-- A param: each sprite can set it (Properties, under Sprite).\n"
                                         "param strength = 0.5 from 0 to 1\n"
                                         "param tint = #ffd040\n"
                                         "\n"
                                         "-- Turns the picture towards the tint colour.\n"
                                         "color.rgb = mix(color.rgb, tint.rgb, strength)\n",
                                         name);
    if (auto written = m_files.writeText(path.value(), text); !written) return written.error();
    assets::AssetEntry entry{assets::AssetId{Guid::generate()}, assets::AssetType::Shader,
                             uniqueAssetName(name, assets::AssetType::Shader), path.value(),
                             assets::TextureFilter::Nearest};
    if (auto added = m_manifest.assets.add(entry); !added) return added.error();
    if (auto saved = saveManifest(); !saved) {
        (void)m_manifest.assets.remove(entry.id);
        return saved.error();
    }
    return entry.id;
}

Result<assets::AssetId> EditorProject::makeNormalMap(assets::AssetId picture, const assets::NormalMapSettings& settings,
                                                     assets::AssetId into) {
    const auto* entry = m_manifest.assets.find(picture);
    if (entry == nullptr || entry->type != assets::AssetType::Texture) {
        return makeError(ErrorCode::InvalidArgument, "Choose a picture to make a normal map for");
    }
    auto bytes = m_files.readBinary(entry->path);
    if (!bytes) return bytes.error();
    auto image = assets::decodeImage(bytes.value(), entry->name);
    if (!image) return image.error();
    auto png = assets::encodePng(assets::makeNormalMap(image.value(), settings));
    if (!png) return png.error();
    const std::string_view pngText(reinterpret_cast<const char*>(png->data()), png->size());
    if (const auto* old = into.isNil() ? nullptr : m_manifest.assets.find(into);
        old != nullptr && old->type == assets::AssetType::Texture && into != picture) {
        // Made again (other settings): the same picture, so sprites keep it.
        if (auto written = m_files.writeText(old->path, pngText); !written) return written.error();
        log::info("Made the normal map '{}' again", old->name);
        return into;
    }
    const std::filesystem::path where(entry->path);
    const std::string folder = where.has_parent_path() ? where.parent_path().generic_string() : std::string("images");
    std::string stem = toFileStem(where.stem().string());
    if (stem.empty()) stem = "picture";
    auto path = uniquePath(folder, stem + "_normal", ".png");
    if (!path) return path.error();
    if (auto written = m_files.writeText(path.value(), pngText); !written) return written.error();
    assets::AssetEntry normals;
    normals.id = assets::AssetId{Guid::generate()};
    normals.type = assets::AssetType::Texture;
    normals.name = uniqueAssetName(entry->name + " normal map", assets::AssetType::Texture);
    normals.path = path.value();
    // Read with the picture: the same filtering and detail.
    normals.filter = entry->filter;
    normals.detail = entry->detail;
    const std::string name = normals.name;
    if (auto added = m_manifest.assets.add(normals); !added) {
        std::error_code ec;
        std::filesystem::remove(m_root / std::filesystem::path(path.value()), ec);
        return added.error();
    }
    if (auto saved = saveManifest(); !saved) {
        (void)m_manifest.assets.remove(normals.id);
        std::error_code ec;
        std::filesystem::remove(m_root / std::filesystem::path(path.value()), ec);
        return saved.error();
    }
    log::info("Made the normal map '{}' ({})", name, path.value());
    return normals.id;
}

Result<assets::AssetId> EditorProject::createScene(std::string_view name) {
    if (auto ok = checkName(name, "scene"); !ok) return ok.error();
    auto path = uniquePath("scenes", toFileStem(name).empty() ? std::string("scene") : toFileStem(name), ".scene.json");
    if (!path) return path.error();
    const scene::Scene content =
        newSceneContent(name, m_manifest.settings.display.virtualResolution, m_manifest.settings.gameType);
    if (auto written = m_files.writeText(path.value(), project::serializeScene(content)); !written) {
        return written.error();
    }
    assets::AssetEntry entry{assets::AssetId{Guid::generate()}, assets::AssetType::Scene,
                             uniqueAssetName(name, assets::AssetType::Scene),
                             path.value(), assets::TextureFilter::Nearest};
    if (auto added = m_manifest.assets.add(entry); !added) return added.error();
    const bool first = m_manifest.startScene.isNil() || m_manifest.assets.find(m_manifest.startScene) == nullptr;
    if (first) m_manifest.startScene = entry.id;
    if (auto saved = saveManifest(); !saved) {
        (void)m_manifest.assets.remove(entry.id);
        return saved.error();
    }
    return entry.id;
}

Status EditorProject::renameAsset(assets::AssetId id, std::string name) {
    if (auto ok = checkName(name, "asset"); !ok) return ok;
    const auto* entry = m_manifest.assets.find(id);
    if (entry == nullptr) return makeError(ErrorCode::NotFound, "Asset {} does not exist", id.toString());
    const std::string previous = entry->name;
    if (auto renamed = m_manifest.assets.rename(id, std::move(name)); !renamed) return renamed;
    if (auto saved = saveManifest(); !saved) {
        (void)m_manifest.assets.rename(id, previous);
        return saved;
    }
    return {};
}

Status EditorProject::setPictureLook(assets::AssetId id, assets::TextureFilter filter, int detail) {
    const auto* entry = m_manifest.assets.find(id);
    if (entry == nullptr) return makeError(ErrorCode::NotFound, "Asset {} does not exist", id.toString());
    const assets::TextureFilter previousFilter = entry->filter;
    const int previousDetail = entry->detail;
    if (auto set = m_manifest.assets.setPictureLook(id, filter, detail); !set) return set;
    if (auto saved = saveManifest(); !saved) {
        (void)m_manifest.assets.setPictureLook(id, previousFilter, previousDetail);
        return saved;
    }
    return {};
}

Result<int> EditorProject::setAllPicturesFilter(assets::TextureFilter filter) {
    std::vector<std::pair<assets::AssetId, assets::TextureFilter>> changed;
    for (const auto& entry : m_manifest.assets.entries()) {
        if (entry.type == assets::AssetType::Texture && entry.filter != filter)
            changed.emplace_back(entry.id, entry.filter);
    }
    if (changed.empty()) return 0;
    for (const auto& [id, before] : changed)
        (void)m_manifest.assets.setPictureLook(id, filter, m_manifest.assets.detailOf(id));
    if (auto saved = saveManifest(); !saved) {
        for (const auto& [id, before] : changed) {
            (void)m_manifest.assets.setPictureLook(id, before, m_manifest.assets.detailOf(id));
        }
        return saved.error();
    }
    log::info("Made {} picture{} {}", changed.size(), changed.size() == 1 ? "" : "s",
              filter == assets::TextureFilter::Linear ? "smooth" : "pixel art");
    return static_cast<int>(changed.size());
}

std::vector<AssetUse> EditorProject::findUses(
    assets::AssetId id, const std::vector<std::pair<assets::AssetId, const scene::Scene*>>& openScenes) const {
    std::vector<AssetUse> uses;
    for (const auto& entry : m_manifest.assets.entries()) {
        if (entry.type == assets::AssetType::Animation) {
            auto clip = loadAnimation(entry.id);
            if (clip && clip.value().texture == id) uses.push_back({entry.id, entry.name, {}, entry.type});
            continue;
        }
        if (entry.type == assets::AssetType::Font && !project::isOutlineFont(m_manifest.assets, entry.id)) {
            auto font = project::loadFont(m_files, m_manifest.assets, entry.id);
            if (font && font->texture == id) uses.push_back({entry.id, entry.name, {}, entry.type});
        }
        if (entry.type == assets::AssetType::Tileset) {
            auto tileset = loadTileset(entry.id);
            if (tileset && tileset.value().texture == id) uses.push_back({entry.id, entry.name, {}, entry.type});
            continue;
        }
        if (entry.type != assets::AssetType::Scene && entry.type != assets::AssetType::Prefab) continue;
        const scene::Scene* scene = nullptr;
        for (const auto& [openId, openScene] : openScenes) {
            if (openId == entry.id) scene = openScene;
        }
        std::optional<scene::Scene> loaded;
        if (scene == nullptr) {
            if (entry.type == assets::AssetType::Prefab) {
                auto result = loadPrefab(entry.id);
                if (!result) continue;
                loaded = std::move(result.value().scene);
            } else {
                auto result = loadScene(entry.id);
                if (!result) continue; // a broken scene is reported when it is opened
                loaded = std::move(result.value());
            }
            scene = &*loaded;
        }
        for (const scene::Entity e : scene->entities()) {
            const auto refs = scene::assetReferences(*scene, e);
            if (std::find(refs.begin(), refs.end(), id) == refs.end()) continue;
            const auto* info = scene->tryGet<scene::EntityInfo>(e);
            uses.push_back({entry.id, entry.name, info != nullptr ? info->name : std::string(), entry.type});
        }
    }
    return uses;
}

Status EditorProject::deleteAsset(assets::AssetId id,
                                  const std::vector<std::pair<assets::AssetId, const scene::Scene*>>& openScenes) {
    const auto* entry = m_manifest.assets.find(id);
    if (entry == nullptr) return makeError(ErrorCode::NotFound, "Asset {} does not exist", id.toString());
    if (id == m_manifest.startScene) {
        return makeError(ErrorCode::InvalidArgument, "'{}' is the start scene; choose another start scene first",
                         entry->name);
    }
    if (m_manifest.settings.display.uiFont == id) {
        return makeError(ErrorCode::InvalidArgument,
                         "'{}' is the font of the engine's own words (Project Settings); choose another first",
                         entry->name);
    }
    if (std::ranges::find(m_manifest.settings.display.fallbackFonts, id) !=
        m_manifest.settings.display.fallbackFonts.end()) {
        return makeError(ErrorCode::InvalidArgument,
                         "'{}' is a fallback font (Project Settings, Fonts for other writing systems); take it out "
                         "of the list first",
                         entry->name);
    }
    for (const auto& [openId, openScene] : openScenes) {
        if (openId == id) return makeError(ErrorCode::InvalidArgument, "'{}' is open; close it first", entry->name);
    }
    const auto uses = findUses(id, openScenes);
    if (!uses.empty()) {
        return makeError(ErrorCode::InvalidArgument, "'{}' is used by {} entit{} (for example '{}' in '{}')",
                         entry->name, uses.size(), uses.size() == 1 ? "y" : "ies", uses.front().entityName,
                         uses.front().sceneName);
    }
    const std::string path = entry->path;
    const std::string name = entry->name;
    assets::AssetEntry backup = *entry;
    (void)m_manifest.assets.remove(id);
    if (auto saved = saveManifest(); !saved) {
        (void)m_manifest.assets.add(backup);
        return saved;
    }
    std::error_code ec;
    if (auto normalized = normalizeRelativePath(path)) {
        std::filesystem::remove(m_root / std::filesystem::path(normalized.value()), ec);
    }
    if (ec) log::warn("'{}' was removed from the project, but its file could not be deleted: {}", name, ec.message());
    m_scriptBuffers.erase(id);
    m_scriptInfo.erase(id);
    log::info("Deleted asset '{}' ({})", name, path);
    return {};
}

Status EditorProject::setStartScene(assets::AssetId id) {
    const auto* entry = m_manifest.assets.find(id);
    if (entry == nullptr || entry->type != assets::AssetType::Scene) {
        return makeError(ErrorCode::InvalidArgument, "The start scene must be a scene asset");
    }
    const assets::AssetId previous = m_manifest.startScene;
    m_manifest.startScene = id;
    if (auto saved = saveManifest(); !saved) {
        m_manifest.startScene = previous;
        return saved;
    }
    return {};
}

std::filesystem::path EditorProject::absolutePath(assets::AssetId id) const {
    const auto* entry = m_manifest.assets.find(id);
    return entry == nullptr ? std::filesystem::path() : m_root / std::filesystem::path(entry->path);
}

// --- Prefabs ----------------------------------------------------------------------------------

Result<assets::AssetId> EditorProject::createPrefab(std::string_view name, const scene::Scene& content) {
    if (auto ok = checkName(name, "prefab"); !ok) return ok.error();
    const std::string text = project::serializePrefab(content);
    if (auto check = project::parsePrefab(text, name, &m_manifest.assets); !check) {
        return makeError(ErrorCode::InvalidData, "The prefab was not created because it would not load: {}",
                         check.error().message);
    }
    auto path = uniquePath("prefabs", toFileStem(name).empty() ? std::string("prefab") : toFileStem(name),
                           ".prefab.json");
    if (!path) return path.error();
    if (auto written = m_files.writeText(path.value(), text); !written) return written.error();
    assets::AssetEntry entry{assets::AssetId{Guid::generate()}, assets::AssetType::Prefab,
                             uniqueAssetName(name, assets::AssetType::Prefab), path.value(),
                             assets::TextureFilter::Nearest};
    if (auto added = m_manifest.assets.add(entry); !added) return added.error();
    if (auto saved = saveManifest(); !saved) {
        (void)m_manifest.assets.remove(entry.id);
        std::error_code ec;
        std::filesystem::remove(m_root / std::filesystem::path(entry.path), ec);
        return saved.error();
    }
    log::info("Created prefab '{}' ({})", entry.name, entry.path);
    return entry.id;
}

Result<project::Prefab> EditorProject::loadPrefab(assets::AssetId id) const {
    return project::loadPrefab(m_files, m_manifest, id);
}

Status EditorProject::savePrefab(assets::AssetId id, const scene::Scene& content) {
    const auto* entry = m_manifest.assets.find(id);
    if (entry == nullptr || entry->type != assets::AssetType::Prefab) {
        return makeError(ErrorCode::NotFound, "Prefab {} is not part of the project", id.toString());
    }
    const std::string text = project::serializePrefab(content);
    if (auto check = project::parsePrefab(text, entry->path, &m_manifest.assets); !check) {
        return makeError(ErrorCode::InvalidData, "'{}' was not saved because it would not load: {}", entry->name,
                         check.error().message);
    }
    return m_files.writeText(entry->path, text);
}

Result<std::shared_ptr<const project::PrefabLibrary>> EditorProject::buildPrefabLibrary() const {
    return project::loadPrefabLibrary(m_files, m_manifest);
}

// --- Animation clips -------------------------------------------------------------------------

Result<assets::AssetId> EditorProject::createAnimation(std::string_view name, const project::AnimationClip& clip) {
    if (auto ok = checkName(name, "animation"); !ok) return ok.error();
    const std::string text = project::serializeAnimation(clip);
    if (auto check = project::parseAnimation(text, name, &m_manifest.assets); !check) {
        return makeError(ErrorCode::InvalidData, "The animation was not created: {}", check.error().message);
    }
    auto path = uniquePath("animations", toFileStem(name).empty() ? std::string("animation") : toFileStem(name),
                           ".anim.json");
    if (!path) return path.error();
    if (auto written = m_files.writeText(path.value(), text); !written) return written.error();
    assets::AssetEntry entry{assets::AssetId{Guid::generate()}, assets::AssetType::Animation,
                             uniqueAssetName(name, assets::AssetType::Animation), path.value(),
                             assets::TextureFilter::Nearest};
    if (auto added = m_manifest.assets.add(entry); !added) return added.error();
    if (auto saved = saveManifest(); !saved) {
        (void)m_manifest.assets.remove(entry.id);
        std::error_code ec;
        std::filesystem::remove(m_root / std::filesystem::path(entry.path), ec);
        return saved.error();
    }
    log::info("Created animation '{}' ({})", entry.name, entry.path);
    return entry.id;
}

Result<project::AnimationClip> EditorProject::loadAnimation(assets::AssetId id) const {
    return project::loadAnimation(m_files, m_manifest, id);
}

Status EditorProject::saveAnimation(assets::AssetId id, const project::AnimationClip& clip) {
    const auto* entry = m_manifest.assets.find(id);
    if (entry == nullptr || entry->type != assets::AssetType::Animation) {
        return makeError(ErrorCode::NotFound, "Animation {} is not part of the project", id.toString());
    }
    const std::string text = project::serializeAnimation(clip);
    if (auto check = project::parseAnimation(text, entry->path, &m_manifest.assets); !check) {
        return makeError(ErrorCode::InvalidData, "'{}' was not saved: {}", entry->name, check.error().message);
    }
    return m_files.writeText(entry->path, text);
}

Result<std::shared_ptr<const project::AnimationLibrary>> EditorProject::buildAnimationLibrary() const {
    return project::loadAnimationLibrary(m_files, m_manifest);
}

Result<project::AnimationClip> EditorProject::clipFromSheet(assets::AssetId texture, Vec2 cellSize) const {
    const auto* entry = m_manifest.assets.find(texture);
    if (entry == nullptr || entry->type != assets::AssetType::Texture) {
        return makeError(ErrorCode::InvalidArgument, "Choose an image for the animation");
    }
    auto bytes = m_files.readBinary(entry->path);
    if (!bytes) return bytes.error();
    auto image = assets::decodeImage(bytes.value(), entry->name);
    if (!image) return image.error();
    project::AnimationClip clip;
    clip.texture = texture;
    clip.cellSize = cellSize;
    const auto& img = image.value();
    for (const Rect& cell : project::gridCells({img.width, img.height}, cellSize)) {
        if (cell.y > 0.0f) break; // the first row only
        bool visible = false;
        for (int y = static_cast<int>(cell.y); y < static_cast<int>(cell.y + cell.h) && !visible; ++y) {
            for (int x = static_cast<int>(cell.x); x < static_cast<int>(cell.x + cell.w); ++x) {
                if (img.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(img.width) +
                                static_cast<std::size_t>(x)) * 4 + 3] != 0) {
                    visible = true;
                    break;
                }
            }
        }
        if (visible) clip.frames.push_back(cell);
    }
    if (clip.frames.empty() && img.width >= 1 && img.height >= 1) {
        clip.frames.push_back({0.0f, 0.0f, std::min(cellSize.x, static_cast<float>(img.width)),
                               std::min(cellSize.y, static_cast<float>(img.height))});
    }
    return clip;
}

// --- Visual scripts -------------------------------------------------------------------------------

Result<assets::AssetId> EditorProject::createGraph(std::string_view name) {
    if (auto ok = checkName(name, "visual script"); !ok) return ok.error();
    // A start: when the game starts, print a greeting (shows how chains work).
    scripting::Graph graph;
    graph.nodes.push_back({"n1", "event.Start", {40, 40}, {}, {}});
    graph.nodes.push_back({"n2", "call.print", {300, 40}, {}, {{"value", std::format("Hello from {}!", name)}}});
    graph.links.push_back({"n1", "then", "n2", "in"});
    auto path = uniquePath("graphs", toFileStem(name).empty() ? std::string("graph") : toFileStem(name), ".graph.json");
    if (!path) return path.error();
    if (auto written = m_files.writeText(path.value(), scripting::serializeGraph(graph)); !written) return written.error();
    assets::AssetEntry entry{assets::AssetId{Guid::generate()}, assets::AssetType::Graph,
                             uniqueAssetName(name, assets::AssetType::Graph), path.value(), assets::TextureFilter::Nearest};
    if (auto added = m_manifest.assets.add(entry); !added) return added.error();
    if (auto saved = saveManifest(); !saved) {
        (void)m_manifest.assets.remove(entry.id);
        return saved.error();
    }
    m_scriptsStale = true;
    log::info("Created visual script '{}' ({})", entry.name, entry.path);
    return entry.id;
}

Result<scripting::Graph> EditorProject::loadGraph(assets::AssetId id) const {
    const auto* entry = m_manifest.assets.find(id);
    if (entry == nullptr || entry->type != assets::AssetType::Graph) {
        return makeError(ErrorCode::NotFound, "Visual script {} is not part of the project", id.toString());
    }
    auto text = scriptText(id);
    if (!text) return text.error();
    return scripting::parseGraph(text.value(), entry->path);
}

Status EditorProject::saveGraph(assets::AssetId id, const scripting::Graph& graph) {
    const auto* entry = m_manifest.assets.find(id);
    if (entry == nullptr || entry->type != assets::AssetType::Graph) {
        return makeError(ErrorCode::NotFound, "Visual script {} is not part of the project", id.toString());
    }
    // A graph with problems is saved too (it is work in progress); they are
    // reported where the graph is used, like a script with an error.
    if (auto written = m_files.writeText(entry->path, scripting::serializeGraph(graph)); !written) return written;
    m_scriptBuffers.erase(id);
    m_staleScripts.insert(id);
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(m_root / std::filesystem::path(entry->path), ec);
    if (!ec) m_scriptTimes[id] = time;
    return {};
}

// --- Tilesets -----------------------------------------------------------------------------------

Result<project::Tileset> EditorProject::loadTileset(assets::AssetId id) const {
    return project::loadTileset(m_files, m_manifest, id);
}

Status EditorProject::saveTileset(assets::AssetId id, const project::Tileset& tileset) {
    const auto* entry = m_manifest.assets.find(id);
    if (entry == nullptr || entry->type != assets::AssetType::Tileset) {
        return makeError(ErrorCode::NotFound, "Tileset {} is not part of the project", id.toString());
    }
    const std::string text = project::serializeTileset(tileset);
    if (auto check = project::parseTileset(text, entry->path, &m_manifest.assets); !check) {
        return makeError(ErrorCode::InvalidData, "'{}' was not saved: {}", entry->name, check.error().message);
    }
    return m_files.writeText(entry->path, text);
}

Result<std::shared_ptr<const project::TilesetLibrary>> EditorProject::buildTilesetLibrary() const {
    return project::loadTilesetLibrary(m_files, m_manifest);
}

assets::AssetId EditorProject::tilesetFor(assets::AssetId texture, Vec2 tileSize) const {
    for (const auto& entry : m_manifest.assets.entries()) {
        if (entry.type != assets::AssetType::Tileset) continue;
        auto tileset = loadTileset(entry.id);
        if (tileset && tileset.value().texture == texture && tileset.value().tileSize == tileSize) return entry.id;
    }
    return {};
}

Result<assets::AssetId> EditorProject::createTileset(assets::AssetId texture, Vec2 tileSize) {
    if (const assets::AssetId existing = tilesetFor(texture, tileSize); !existing.isNil()) return existing;
    const auto* image = m_manifest.assets.find(texture);
    if (image == nullptr || image->type != assets::AssetType::Texture) {
        return makeError(ErrorCode::InvalidArgument, "A tileset needs a tileset image");
    }
    project::Tileset tileset;
    tileset.texture = texture;
    tileset.tileSize = tileSize;
    const std::string text = project::serializeTileset(tileset);
    auto path = uniquePath("tilesets", toFileStem(image->name).empty() ? std::string("tiles") : toFileStem(image->name),
                           ".tileset.json");
    if (!path) return path.error();
    if (auto written = m_files.writeText(path.value(), text); !written) return written.error();
    assets::AssetEntry entry{assets::AssetId{Guid::generate()}, assets::AssetType::Tileset,
                             uniqueAssetName(image->name, assets::AssetType::Tileset), path.value(),
                             assets::TextureFilter::Nearest};
    if (auto added = m_manifest.assets.add(entry); !added) return added.error();
    if (auto saved = saveManifest(); !saved) {
        (void)m_manifest.assets.remove(entry.id);
        std::error_code ec;
        std::filesystem::remove(m_root / std::filesystem::path(entry.path), ec);
        return saved.error();
    }
    log::info("Created tileset '{}' ({})", entry.name, entry.path);
    return entry.id;
}

// --- Scenes -----------------------------------------------------------------------------------

Result<scene::Scene> EditorProject::loadScene(assets::AssetId id, std::vector<std::string>* warnings) const {
    const auto* entry = m_manifest.assets.find(id);
    if (entry == nullptr || entry->type != assets::AssetType::Scene) {
        return makeError(ErrorCode::NotFound, "Scene {} is not part of the project", id.toString());
    }
    auto text = m_files.readText(entry->path);
    if (!text) return text.error();
    return project::parseScene(text.value(), m_files.describe(entry->path), &m_manifest.assets, warnings);
}

Status EditorProject::saveScene(assets::AssetId id, const scene::Scene& scene) {
    const auto* entry = m_manifest.assets.find(id);
    if (entry == nullptr || entry->type != assets::AssetType::Scene) {
        return makeError(ErrorCode::NotFound, "Scene {} is not part of the project", id.toString());
    }
    const std::string text = project::serializeScene(scene);
    // Saving must never produce a file that does not load.
    if (auto check = project::parseScene(text, entry->path, &m_manifest.assets); !check) {
        return makeError(ErrorCode::InvalidData, "'{}' was not saved because it would not load: {}", entry->name,
                         check.error().message);
    }
    return m_files.writeText(entry->path, text);
}

// --- Scripts -----------------------------------------------------------------------------------

Result<std::string> EditorProject::readSource(assets::AssetId id) const {
    const auto* entry = m_manifest.assets.find(id);
    if (entry == nullptr || (!assets::isBehaviour(entry->type) && entry->type != assets::AssetType::Shader)) {
        return makeError(ErrorCode::NotFound, "Script {} is not part of the project", id.toString());
    }
    return m_files.readText(entry->path);
}

Result<std::string> EditorProject::scriptText(assets::AssetId id) const {
    if (const auto it = m_scriptBuffers.find(id); it != m_scriptBuffers.end()) return it->second.text;
    return readSource(id);
}

void EditorProject::setScriptBuffer(assets::AssetId id, std::string text) {
    auto& buffer = m_scriptBuffers[id];
    if (buffer.text == text && !buffer.text.empty()) return;
    buffer.text = std::move(text);
    auto disk = readSource(id);
    buffer.dirty = !disk || disk.value() != buffer.text;
    m_staleScripts.insert(id);
}

void EditorProject::discardScriptBuffer(assets::AssetId id) {
    if (m_scriptBuffers.erase(id) > 0) m_staleScripts.insert(id);
}

bool EditorProject::scriptBufferDirty(assets::AssetId id) const {
    const auto it = m_scriptBuffers.find(id);
    return it != m_scriptBuffers.end() && it->second.dirty;
}

bool EditorProject::anyScriptBufferDirty() const {
    return std::any_of(m_scriptBuffers.begin(), m_scriptBuffers.end(), [](const auto& b) { return b.second.dirty; });
}

Status EditorProject::saveScript(assets::AssetId id) {
    const auto it = m_scriptBuffers.find(id);
    if (it == m_scriptBuffers.end() || !it->second.dirty) return {};
    const auto* entry = m_manifest.assets.find(id);
    if (entry == nullptr) return makeError(ErrorCode::NotFound, "Script {} is not part of the project", id.toString());
    if (auto written = m_files.writeText(entry->path, it->second.text); !written) return written;
    m_scriptBuffers.erase(it);
    m_staleScripts.insert(id);
    // Our own write is not an outside change.
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(m_root / std::filesystem::path(entry->path), ec);
    if (!ec) m_scriptTimes[id] = time;
    return {};
}

Status EditorProject::saveAllScripts() {
    std::vector<assets::AssetId> dirty;
    for (const auto& [id, buffer] : m_scriptBuffers) {
        if (buffer.dirty) dirty.push_back(id);
    }
    for (const auto& id : dirty) {
        if (auto saved = saveScript(id); !saved) return saved;
    }
    return {};
}

bool EditorProject::checkScriptsChangedOnDisk() {
    bool changed = false;
    for (const auto& entry : m_manifest.assets.entries()) {
        if (!assets::isBehaviour(entry.type)) continue;
        std::error_code ec;
        const auto time = std::filesystem::last_write_time(m_root / std::filesystem::path(entry.path), ec);
        if (ec) continue;
        const auto it = m_scriptTimes.find(entry.id);
        if (it == m_scriptTimes.end() || it->second != time) {
            if (it != m_scriptTimes.end()) {
                changed = true;
                m_staleScripts.insert(entry.id);
            }
            m_scriptTimes[entry.id] = time;
        }
    }
    return changed;
}

ScriptInfo EditorProject::describeScript(const assets::AssetEntry& entry) const {
    ScriptInfo info;
    auto source = scriptText(entry.id);
    auto library = std::make_shared<scripting::ScriptLibrary>();
    const auto module = std::find_if(m_modules.begin(), m_modules.end(), [&](const auto& m) { return m.second == entry.id; });
    info.module = module != m_modules.end();
    if (!source) {
        info.error = source.error().message;
    } else if (auto added = entry.type == assets::AssetType::Graph
                                ? library->addGraph(entry.id, entry.path, source.value())
                                : library->add(entry.id, entry.path, source.value());
               !added) {
        info.error = added.error().message;
    } else {
        info.compiled = true;
        // The module scripts it may require come along (their own errors show on them).
        for (const auto& [name, id] : m_modules) {
            if (id == entry.id || library->find(id) != nullptr) continue;
            const auto* moduleEntry = m_manifest.assets.find(id);
            auto moduleSource = scriptText(id);
            if (moduleEntry != nullptr && moduleSource) (void)library->add(id, moduleEntry->path, moduleSource.value());
        }
        // A module script is checked by requiring it, as a script would.
        assets::AssetId describedId = entry.id;
        if (info.module) {
            describedId = assets::AssetId{Guid(0x6d6f64756c65ull, 1)};
            (void)library->add(describedId, entry.path + " (required)",
                               std::format("local _ = require({})\nreturn {{}}\n", luauString(module->first)));
        }
        // Each script is described in its own sandbox, so one broken script
        // does not hide the others; client scripts as client scripts.
        const bool client = m_clientScripts.contains(entry.id);
        const scripting::ModuleList& modules = client ? m_clientModules : (m_serverModules ? *m_serverModules : m_modules);
        auto described = scripting::ScriptSystem::describe(library, describedId, {}, modules,
                                                           client ? scripting::Realm::Client : scripting::Realm::Authority);
        if (described) {
            info.behaviour = std::move(described.value());
        } else {
            info.error = described.error().message;
        }
    }
    return info;
}

void EditorProject::refreshScripts() {
    m_scriptInfo.clear();
    for (const auto& entry : m_manifest.assets.entries()) {
        if (assets::isBehaviour(entry.type)) m_scriptInfo.emplace(entry.id, describeScript(entry));
    }
    m_scriptsStale = false;
    m_staleScripts.clear();
}

void EditorProject::setModules(scripting::ModuleList modules) {
    if (modules == m_modules) return;
    m_modules = std::move(modules);
    m_scriptsStale = true;
}

void EditorProject::setClientScripts(std::set<assets::AssetId> scripts, scripting::ModuleList clientModules,
                                     scripting::ModuleList serverModules) {
    if (scripts == m_clientScripts && clientModules == m_clientModules && m_serverModules == serverModules) return;
    m_clientScripts = std::move(scripts);
    m_clientModules = std::move(clientModules);
    m_serverModules = std::move(serverModules);
    m_scriptsStale = true;
}

const ScriptInfo* EditorProject::scriptInfo(assets::AssetId id) {
    if (m_scriptsStale) {
        refreshScripts();
    } else if (m_staleScripts.erase(id) > 0) {
        // Only the script that changed is compiled again (typing in the editor).
        if (const auto* entry = m_manifest.assets.find(id)) m_scriptInfo[id] = describeScript(*entry);
    }
    const auto it = m_scriptInfo.find(id);
    return it == m_scriptInfo.end() ? nullptr : &it->second;
}

Result<std::shared_ptr<const scripting::ScriptLibrary>> EditorProject::buildScriptLibrary() const {
    auto library = std::make_shared<scripting::ScriptLibrary>();
    for (const auto& entry : m_manifest.assets.entries()) {
        if (!assets::isBehaviour(entry.type)) continue;
        auto source = scriptText(entry.id);
        if (!source) return source.error();
        const Status added = entry.type == assets::AssetType::Graph
                                 ? library->addGraph(entry.id, entry.path, source.value())
                                 : library->add(entry.id, entry.path, source.value());
        if (!added) return added.error();
    }
    return std::shared_ptr<const scripting::ScriptLibrary>(std::move(library));
}

} // namespace px::editor
