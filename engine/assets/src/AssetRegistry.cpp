#include "px/assets/AssetRegistry.hpp"

#include "px/core/FileSystem.hpp"

namespace px::assets {

std::string_view assetTypeName(AssetType type) noexcept {
    switch (type) {
        case AssetType::Texture: return "texture";
        case AssetType::Scene: return "scene";
        case AssetType::Script: return "script";
        case AssetType::Prefab: return "prefab";
        case AssetType::Animation: return "animation";
        case AssetType::Tileset: return "tileset";
        case AssetType::Graph: return "graph";
        case AssetType::Sound: return "sound";
        case AssetType::Font: return "font";
        case AssetType::Shader: return "shader";
    }
    return "unknown";
}

std::optional<AssetType> assetTypeFromName(std::string_view name) noexcept {
    if (name == "texture") return AssetType::Texture;
    if (name == "scene") return AssetType::Scene;
    if (name == "script") return AssetType::Script;
    if (name == "prefab") return AssetType::Prefab;
    if (name == "animation") return AssetType::Animation;
    if (name == "tileset") return AssetType::Tileset;
    if (name == "graph") return AssetType::Graph;
    if (name == "sound") return AssetType::Sound;
    if (name == "font") return AssetType::Font;
    if (name == "shader") return AssetType::Shader;
    return std::nullopt;
}

std::string_view textureFilterName(TextureFilter filter) noexcept {
    return filter == TextureFilter::Nearest ? "nearest" : "linear";
}

std::optional<TextureFilter> textureFilterFromName(std::string_view name) noexcept {
    if (name == "nearest") return TextureFilter::Nearest;
    if (name == "linear") return TextureFilter::Linear;
    return std::nullopt;
}

Status AssetRegistry::add(AssetEntry entry) {
    if (entry.id.isNil()) {
        return makeError(ErrorCode::InvalidData, "Asset '{}' has a nil id", entry.name);
    }
    if (m_index.contains(entry.id)) {
        return makeError(ErrorCode::InvalidData, "Duplicate asset id {} ('{}' and '{}')", entry.id.toString(),
                         m_entries[m_index[entry.id]].name, entry.name);
    }
    auto path = normalizeRelativePath(entry.path);
    if (!path) {
        return makeError(path.error().code, "Asset '{}': {}", entry.name, path.error().message);
    }
    entry.path = std::move(path.value());
    m_index.emplace(entry.id, m_entries.size());
    m_entries.push_back(std::move(entry));
    return {};
}

Status AssetRegistry::rename(AssetId id, std::string name) {
    const auto it = m_index.find(id);
    if (it == m_index.end()) return makeError(ErrorCode::NotFound, "Asset {} does not exist", id.toString());
    m_entries[it->second].name = std::move(name);
    return {};
}

int AssetRegistry::detailOf(AssetId id) const {
    const AssetEntry* entry = find(id);
    return entry != nullptr && entry->type == AssetType::Texture ? std::max(entry->detail, 1) : 1;
}

Status AssetRegistry::setPictureLook(AssetId id, TextureFilter filter, int detail) {
    const auto it = m_index.find(id);
    if (it == m_index.end()) return makeError(ErrorCode::NotFound, "Asset {} does not exist", id.toString());
    AssetEntry& entry = m_entries[it->second];
    if (entry.type != AssetType::Texture) {
        return makeError(ErrorCode::InvalidArgument, "Asset '{}' is not a picture", entry.name);
    }
    if (detail < 1 || detail > kMaxPictureDetail) {
        return makeError(ErrorCode::InvalidArgument, "Detail must be between 1 and {}", kMaxPictureDetail);
    }
    entry.filter = filter;
    entry.detail = detail;
    return {};
}

bool AssetRegistry::remove(AssetId id) {
    const auto it = m_index.find(id);
    if (it == m_index.end()) return false;
    m_entries.erase(m_entries.begin() + static_cast<std::ptrdiff_t>(it->second));
    m_index.clear();
    for (std::size_t i = 0; i < m_entries.size(); ++i) m_index.emplace(m_entries[i].id, i);
    return true;
}

const AssetEntry* AssetRegistry::find(AssetId id) const {
    const auto it = m_index.find(id);
    return it == m_index.end() ? nullptr : &m_entries[it->second];
}

const AssetEntry* AssetRegistry::findByName(std::string_view name) const {
    for (const auto& entry : m_entries) {
        if (entry.name == name) return &entry;
    }
    return nullptr;
}

} // namespace px::assets
