#pragma once

#include "px/editor/Templates.hpp"
#include "px/render/Renderer2D.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace px::studio {

class StudioApp;

// Studio's start page, shown when no project is open (docs/studio.md#the-start-page):
// a sidebar (Home, Templates, My Projects, Learn), the template gallery, recent
// projects with pictures and the guides. A template is made into a project in a
// small dialog that asks for a name and a folder.
class StartPage {
public:
    enum class Page { Home, Templates, Projects, Learn };

    // Finds the templates (the "templates" folder next to Studio, or the source tree's).
    void load(const std::filesystem::path& templatesFolder);
    // Destroys the picture textures (before the renderer goes).
    void release(StudioApp& app);
    void draw(StudioApp& app);

    // Keeps a picture of the open project (what its camera shows) for its card on
    // the start page, in Studio's preference folder. Nothing without one.
    void rememberPicture(StudioApp& app);

    [[nodiscard]] const std::vector<editor::TemplateInfo>& templates() const { return m_templates; }
    [[nodiscard]] const editor::TemplateInfo* findTemplate(std::string_view id) const;
    void show(Page page) {
        m_page = page;
        m_reading = false;
    }
    // Learn, reading the guide Studio's guide reader has open.
    void showGuide() {
        m_page = Page::Learn;
        m_reading = true;
    }
    // Opens the create dialog for a template (what clicking its card does).
    void chooseTemplate(StudioApp& app, std::size_t index);

private:
    void drawSidebar(StudioApp& app, float width);
    void drawHome(StudioApp& app);
    void drawTemplates(StudioApp& app);
    void drawProjects(StudioApp& app);
    void drawLearn(StudioApp& app);
    void drawCreateDialog(StudioApp& app);
    // Grids of cards filling the width (`oneRow`: only as many as fit in one row).
    void templateGrid(StudioApp& app, const std::vector<std::size_t>& which, bool oneRow);
    void projectGrid(StudioApp& app, bool oneRow);
    void guideGrid(StudioApp& app, bool oneRow);
    bool sectionHeader(StudioApp& app, const char* title, const char* linkLabel);

    // A picture file as a texture (kNoTexture if it cannot be read), loaded once.
    render::TextureHandle picture(StudioApp& app, const std::filesystem::path& file);
    void forgetPicture(StudioApp& app, const std::filesystem::path& file);
    [[nodiscard]] std::filesystem::path projectPicture(StudioApp& app, const std::filesystem::path& project) const;

    Page m_page = Page::Home;
    std::vector<editor::TemplateInfo> m_templates;
    std::vector<std::string> m_problems;
    struct Picture {
        render::TextureHandle texture = render::kNoTexture;
        float aspect = 16.0f / 9.0f;
    };
    std::unordered_map<std::string, Picture> m_pictures; // by file path
    int m_filter = 0; // the Templates page: 0 all, 1 platformers, 2 top-down
    std::optional<std::size_t> m_chosen; // the template in the create dialog
    bool m_openDialog = false;
    std::string m_name;
    std::string m_openPath;
    bool m_reading = false; // Learn shows a guide
};

} // namespace px::studio
