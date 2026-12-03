#pragma once

#include "px/editor/Markdown.hpp"
#include "px/render/Renderer2D.hpp"

#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace px::studio {

class StudioApp;

// Studio's guide reader (docs/studio.md#guides): shows the guides (docs/*.md)
// inside Studio, with their pictures, tables and links. Links to other guides
// open here (Back and Forward return); web links open in the browser. Drawn
// into whatever window holds it: the Guide panel, or the start page's Learn.
class GuideView {
public:
    // `docs` holds the guides; `target` is a guide ("studio", "adr/0043-studio-2.md")
    // with an optional section ("studio#saving").
    void setFolder(std::filesystem::path docs) { m_docs = std::move(docs); }
    void open(const std::string& target);
    [[nodiscard]] bool hasGuide() const { return !m_name.empty(); }
    [[nodiscard]] const std::string& title() const { return m_doc.title; }
    [[nodiscard]] const std::string& current() const { return m_name; }
    // Every guide in the folder, by title (for the Guides menu and Learn).
    struct Entry {
        std::string name;
        std::string title;
    };
    [[nodiscard]] const std::vector<Entry>& guides();
    // The toolbar (Back, Forward, Guides, Contents) and the guide, filling the window.
    void draw(StudioApp& app);
    void release(StudioApp& app);
    // A link as a click on it would follow it (guides here, the web in the browser).
    void follow(StudioApp& app, const std::string& link);

private:
    bool load(const std::string& name);
    void drawBlocks(StudioApp& app);
    render::TextureHandle picture(StudioApp& app, const std::string& path, float& width, float& height);

    std::filesystem::path m_docs;
    std::string m_name;          // "studio", "adr/0043-studio-2"
    editor::markdown::Document m_doc;
    std::string m_error;
    std::string m_scrollTo;      // a heading's anchor to show, set by a link
    int m_scrollFrames = 0;
    bool m_scrollTop = false;
    std::vector<std::string> m_history;
    std::size_t m_at = 0;        // the current place in m_history
    std::vector<Entry> m_guides; // read once
    struct Picture {
        render::TextureHandle texture = render::kNoTexture;
        float width = 0.0f;
        float height = 0.0f;
    };
    std::unordered_map<std::string, Picture> m_pictures;
};

} // namespace px::studio
