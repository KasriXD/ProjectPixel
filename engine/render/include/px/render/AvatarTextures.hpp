#pragma once

#include "px/render/Renderer2D.hpp"

#include <list>
#include <string>
#include <string_view>
#include <unordered_map>

namespace px::render {

// The sheets of the avatars being shown (docs/avatars.md), one texture per
// look, made when first needed and kept for the most recent looks.
class AvatarTextures {
public:
    explicit AvatarTextures(IRenderer2D& renderer, std::size_t keep = 96) : m_renderer(renderer), m_keep(keep) {}
    ~AvatarTextures();
    AvatarTextures(const AvatarTextures&) = delete;
    AvatarTextures& operator=(const AvatarTextures&) = delete;

    // The sheet of a look ("" : the default look).
    [[nodiscard]] TextureHandle get(std::string_view look);
    void clear();
    [[nodiscard]] std::size_t size() const { return m_textures.size(); }

private:
    IRenderer2D& m_renderer;
    std::size_t m_keep;
    std::list<std::string> m_recent; // most recent first
    std::unordered_map<std::string, std::pair<TextureHandle, std::list<std::string>::iterator>> m_textures;
};

} // namespace px::render
