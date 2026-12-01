#include "px/render/AvatarTextures.hpp"

#include "px/avatar/Avatar.hpp"

namespace px::render {

AvatarTextures::~AvatarTextures() { clear(); }

TextureHandle AvatarTextures::get(std::string_view look) {
    const std::string key(look);
    if (const auto it = m_textures.find(key); it != m_textures.end()) {
        m_recent.splice(m_recent.begin(), m_recent, it->second.second);
        return it->second.first;
    }
    const assets::Image sheet = avatar::composeSheet(avatar::parseLook(look));
    const TextureHandle handle = m_renderer.createTexture(sheet, assets::TextureFilter::Nearest);
    m_recent.push_front(key);
    m_textures.emplace(key, std::make_pair(handle, m_recent.begin()));
    while (m_textures.size() > m_keep && !m_recent.empty()) {
        const std::string oldest = m_recent.back();
        m_recent.pop_back();
        const auto it = m_textures.find(oldest);
        if (it != m_textures.end()) {
            m_renderer.destroyTexture(it->second.first);
            m_textures.erase(it);
        }
    }
    return handle;
}

void AvatarTextures::clear() {
    for (auto& [look, entry] : m_textures) m_renderer.destroyTexture(entry.first);
    m_textures.clear();
    m_recent.clear();
}

} // namespace px::render
