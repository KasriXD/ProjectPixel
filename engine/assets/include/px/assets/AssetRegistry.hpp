#pragma once

#include "px/assets/AssetId.hpp"
#include "px/core/Result.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace px::assets {

// Shader: a material for sprites in the shader language (docs/shaders.md).
enum class AssetType { Texture, Scene, Script, Prefab, Animation, Tileset, Graph, Sound, Font, Shader };

// Scripts and visual scripts (graphs) are both behaviours: attached the same
// way and run by the same scripting system.
[[nodiscard]] constexpr bool isBehaviour(AssetType type) { return type == AssetType::Script || type == AssetType::Graph; }

[[nodiscard]] std::string_view assetTypeName(AssetType type) noexcept;
[[nodiscard]] std::optional<AssetType> assetTypeFromName(std::string_view name) noexcept;

// How a texture is sampled when scaled. Nearest keeps pixel art crisp.
enum class TextureFilter { Nearest, Linear };

[[nodiscard]] std::string_view textureFilterName(TextureFilter filter) noexcept;
[[nodiscard]] std::optional<TextureFilter> textureFilterFromName(std::string_view name) noexcept;

struct AssetEntry {
    AssetId id;
    AssetType type = AssetType::Texture;
    std::string name; // human-readable label shown in tools
    std::string path; // normalized path relative to the project root
    TextureFilter filter = TextureFilter::Nearest; // textures only
    // Textures only: picture pixels per game pixel (docs/high-resolution.md#detail).
    // 2 = drawn at half its size, so it stays sharp on screens with more pixels.
    int detail = 1;
};

// The most detail a picture may have (picture pixels per game pixel).
inline constexpr int kMaxPictureDetail = 8;

// The set of assets belonging to a project, keyed by stable id.
class AssetRegistry {
public:
    // Fails on nil or duplicate ids and on invalid paths.
    [[nodiscard]] Status add(AssetEntry entry);

    // Changes the display name. Fails for unknown ids.
    [[nodiscard]] Status rename(AssetId id, std::string name);
    // A picture's filtering and detail. Fails for unknown ids, other assets and detail outside 1..kMaxPictureDetail.
    [[nodiscard]] Status setPictureLook(AssetId id, TextureFilter filter, int detail);
    // Removes the entry; returns false if it did not exist.
    bool remove(AssetId id);

    [[nodiscard]] const AssetEntry* find(AssetId id) const;
    [[nodiscard]] const AssetEntry* findByName(std::string_view name) const;
    // A picture's detail (picture pixels per game pixel); 1 for anything else.
    [[nodiscard]] int detailOf(AssetId id) const;
    [[nodiscard]] const std::vector<AssetEntry>& entries() const { return m_entries; }
    [[nodiscard]] std::size_t size() const { return m_entries.size(); }

private:
    std::vector<AssetEntry> m_entries;
    std::unordered_map<AssetId, std::size_t> m_index;
};

} // namespace px::assets
