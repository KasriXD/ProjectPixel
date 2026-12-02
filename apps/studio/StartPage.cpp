#include "StartPage.hpp"

#include "Icons.hpp"
#include "Panels.hpp"
#include "StudioApp.hpp"
#include "UiHelpers.hpp"
#include "Utf8.hpp"

#include "px/assets/Image.hpp"
#include "px/core/Log.hpp"
#include "px/core/Version.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <iterator>

namespace px::studio {

namespace {

constexpr ImU32 kSidebarColor = IM_COL32(24, 26, 32, 255);
constexpr ImU32 kCardColor = IM_COL32(38, 42, 52, 255);
constexpr ImU32 kCardHoverColor = IM_COL32(48, 54, 68, 255);
constexpr ImU32 kCardBorder = IM_COL32(60, 66, 80, 255);
constexpr ImU32 kCardHoverBorder = IM_COL32(110, 170, 255, 255);
constexpr ImU32 kTextColor = IM_COL32(235, 240, 248, 255);
constexpr ImU32 kDimTextColor = IM_COL32(160, 166, 178, 255);

const char* gameTypeLabel(project::GameType type) {
    return type == project::GameType::TopDown ? "Top-down" : "Platformer";
}

ImU32 gameTypeColor(project::GameType type) {
    return type == project::GameType::TopDown ? IM_COL32(60, 150, 90, 235) : IM_COL32(50, 110, 210, 235);
}

// The FNV-1a hash of a project's path, naming its picture in the preference folder.
std::string pictureKey(const std::filesystem::path& project) {
    std::uint64_t hash = 14695981039346656037ull;
    for (const char c : toUtf8(project.lexically_normal())) {
        hash ^= static_cast<unsigned char>(c);
        hash *= 1099511628211ull;
    }
    return std::format("{:016x}", hash);
}

std::vector<std::uint8_t> readFileBytes(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// A small rounded label ("Platformer") at `p`; returns its width.
float badge(ImDrawList* dl, ImVec2 p, const char* text, ImU32 color) {
    const float em = ImGui::GetFontSize();
    const ImVec2 size = ImGui::CalcTextSize(text);
    const ImVec2 b{p.x + size.x + em * 0.8f, p.y + size.y + em * 0.3f};
    dl->AddRectFilled(p, b, color, em * 0.35f);
    dl->AddText({p.x + em * 0.4f, p.y + em * 0.15f}, kTextColor, text);
    return b.x - p.x;
}

// Columns and card width for a grid filling the width available.
std::pair<int, float> gridLayout(float minWidth, float maxWidth) {
    const float avail = ImGui::GetContentRegionAvail().x;
    const float spacing = ImGui::GetStyle().ItemSpacing.x * 2.0f;
    int columns = std::max(1, static_cast<int>(std::floor((avail + spacing) / (minWidth + spacing))));
    float width = (avail - spacing * static_cast<float>(columns - 1)) / static_cast<float>(columns);
    if (width > maxWidth) {
        columns = std::max(1, static_cast<int>(std::ceil((avail + spacing) / (maxWidth + spacing))));
        width = std::min(maxWidth, (avail - spacing * static_cast<float>(columns - 1)) / static_cast<float>(columns));
    }
    return {columns, width};
}

// Draws a picture fitted to cover [a, b] (cut at the sides or top and bottom).
void coverImage(ImDrawList* dl, ImTextureID texture, float aspect, ImVec2 a, ImVec2 b, float rounding) {
    const float boxAspect = (b.x - a.x) / std::max(1.0f, b.y - a.y);
    ImVec2 uv0{0, 0};
    ImVec2 uv1{1, 1};
    if (aspect > boxAspect) {
        const float cut = (1.0f - boxAspect / aspect) * 0.5f;
        uv0.x = cut;
        uv1.x = 1.0f - cut;
    } else {
        const float cut = (1.0f - aspect / boxAspect) * 0.5f;
        uv0.y = cut;
        uv1.y = 1.0f - cut;
    }
    dl->AddImageRounded(ImTextureRef(texture), a, b, uv0, uv1, IM_COL32_WHITE, rounding,
                        ImDrawFlags_RoundCornersTop);
}

} // namespace

void StartPage::load(const std::filesystem::path& templatesFolder) {
    m_problems.clear();
    m_templates = editor::loadTemplates(templatesFolder, &m_problems);
    for (const auto& problem : m_problems) log::warn("Template: {}", problem);
    if (m_templates.empty()) log::warn("No templates were found in {}", toUtf8(templatesFolder));
}

void StartPage::release(StudioApp& app) {
    for (auto& [file, pic] : m_pictures) {
        if (pic.texture != render::kNoTexture) app.renderer().destroyTexture(pic.texture);
    }
    m_pictures.clear();
}

const editor::TemplateInfo* StartPage::findTemplate(std::string_view id) const {
    for (const auto& t : m_templates) {
        if (t.id == id) return &t;
    }
    return nullptr;
}

render::TextureHandle StartPage::picture(StudioApp& app, const std::filesystem::path& file) {
    if (file.empty()) return render::kNoTexture;
    const std::string key = toUtf8(file);
    if (const auto it = m_pictures.find(key); it != m_pictures.end()) return it->second.texture;
    Picture pic;
    const std::vector<std::uint8_t> bytes = readFileBytes(file);
    if (!bytes.empty()) {
        if (auto image = assets::decodeImage(bytes, key)) {
            pic.texture = app.renderer().createTexture(image.value(), assets::TextureFilter::Linear);
            if (image.value().height > 0) {
                pic.aspect = static_cast<float>(image.value().width) / static_cast<float>(image.value().height);
            }
        }
    }
    m_pictures.emplace(key, pic);
    return pic.texture;
}

void StartPage::forgetPicture(StudioApp& app, const std::filesystem::path& file) {
    const auto it = m_pictures.find(toUtf8(file));
    if (it == m_pictures.end()) return;
    if (it->second.texture != render::kNoTexture) app.renderer().destroyTexture(it->second.texture);
    m_pictures.erase(it);
}

std::filesystem::path StartPage::projectPicture(StudioApp& app, const std::filesystem::path& project) const {
    std::error_code ec;
    // The picture the creator chose for the game's page, else the one Studio kept.
    if (std::filesystem::is_regular_file(project / "thumbnail.png", ec)) return project / "thumbnail.png";
    if (app.prefDir().empty()) return {};
    const auto kept = app.prefDir() / "pictures" / (pictureKey(project) + ".png");
    return std::filesystem::is_regular_file(kept, ec) ? kept : std::filesystem::path();
}

void StartPage::rememberPicture(StudioApp& app) {
    if (app.prefDir().empty() || app.project() == nullptr || app.document() == nullptr) return;
    const std::vector<std::uint8_t> png = PlatformPanel::capturePicture(app);
    if (png.empty()) return;
    const auto folder = app.prefDir() / "pictures";
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    const auto file = folder / (pictureKey(app.project()->root()) + ".png");
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    if (!out) {
        log::warn("Could not keep the project's picture in {}", toUtf8(file));
        return;
    }
    out.close();
    forgetPicture(app, file); // the card shows the new one
}

void StartPage::chooseTemplate(StudioApp& app, std::size_t index) {
    if (index >= m_templates.size()) return;
    m_chosen = index;
    m_openDialog = true;
    // A free name: "Dark Dungeon", or "Dark Dungeon 2" (3, ...) when that folder is taken.
    const auto& manifest = m_templates[index].manifest;
    const std::string base = manifest.projectName.empty() ? manifest.name : manifest.projectName;
    m_name = base;
    const std::filesystem::path parent = fromUtf8(app.newProjectParent());
    std::error_code ec;
    for (int n = 2; !parent.empty() && std::filesystem::exists(parent / fromUtf8(m_name), ec) && n < 1000; ++n) {
        m_name = std::format("{} {}", base, n);
    }
}

// --- Drawing ---------------------------------------------------------------------------------------------

void StartPage::draw(StudioApp& app) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                                   ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    const bool visible = ImGui::Begin("Start", nullptr, flags);
    ImGui::PopStyleVar();
    if (!visible) {
        ImGui::End();
        return;
    }
    const float em = ImGui::GetFontSize();
    const float sidebar = em * 13.0f;
    drawSidebar(app, sidebar);
    ImGui::SameLine(0, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {em * 2.0f, em * 1.5f});
    ImGui::BeginChild("page", {0, 0}, ImGuiChildFlags_AlwaysUseWindowPadding);
    switch (m_page) {
        case Page::Home: drawHome(app); break;
        case Page::Templates: drawTemplates(app); break;
        case Page::Projects: drawProjects(app); break;
        case Page::Learn: drawLearn(app); break;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    drawCreateDialog(app);
    ImGui::End();
}

void StartPage::drawSidebar(StudioApp& app, float width) {
    const float em = ImGui::GetFontSize();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::ColorConvertU32ToFloat4(kSidebarColor));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {em, em * 1.5f});
    ImGui::BeginChild("sidebar", {width, 0}, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PushFont(app.boldFont(), ImGui::GetStyle().FontSizeBase * 1.5f);
    ImGui::TextUnformatted(version::productName);
    ImGui::PopFont();
    ImGui::TextColored(ui::kDimColor, "Studio %s", version::string);
    ImGui::Dummy({0, em});

    struct Item {
        Page page;
        const char* icon;
        const char* label;
        const char* help;
    };
    constexpr Item kItems[] = {
        {Page::Home, "home", "Home", "Start something new or carry on with a recent project"},
        {Page::Templates, "templates", "Templates", "Ready games to start from: pick one, give it a name, play"},
        {Page::Projects, "folder", "My Projects", "The projects you opened lately, and opening others"},
        {Page::Learn, "learn", "Learn", "The tutorial and the guides"},
    };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rowHeight = em * 2.2f;
    for (const Item& item : kItems) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        const bool selected = m_page == item.page;
        ImGui::PushID(item.label);
        if (ImGui::InvisibleButton("##nav", {w, rowHeight})) m_page = item.page;
        const bool hovered = ImGui::IsItemHovered();
        ui::explain(item.label, item.help);
        ImGui::PopID();
        if (selected || hovered) {
            dl->AddRectFilled(p, {p.x + w, p.y + rowHeight},
                              selected ? IM_COL32(50, 90, 160, 255) : IM_COL32(40, 44, 54, 255), em * 0.35f);
        }
        const float icon = em * 1.25f;
        const float iy = p.y + (rowHeight - icon) * 0.5f;
        app.icons().draw(dl, ui::textureId(app, app.icons().texture()), item.icon, {p.x + em * 0.6f, iy},
                         {p.x + em * 0.6f + icon, iy + icon});
        dl->AddText({p.x + em * 2.5f, p.y + (rowHeight - em) * 0.5f}, kTextColor, item.label);
    }

    // Opening a project folder, at the bottom.
    const float buttonHeight = em * 2.0f;
    const float bottom = ImGui::GetWindowHeight() - ImGui::GetStyle().WindowPadding.y - buttonHeight;
    if (ImGui::GetCursorPosY() < bottom) ImGui::SetCursorPosY(bottom);
    if (ImGui::Button("Open Project...", {-1, buttonHeight})) {
        app.dialogs().pickFolder(app.window(), FileDialogs::Purpose::OpenProjectFolder);
    }
    ui::explain("Open Project Folder", "Open a project that is not in the list: choose its folder (the one with "
                                       "project.json in it).", "Ctrl+O");
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

bool StartPage::sectionHeader(StudioApp& app, const char* title, const char* linkLabel) {
    ImGui::PushFont(app.boldFont(), ImGui::GetStyle().FontSizeBase * 1.25f);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    bool clicked = false;
    if (linkLabel != nullptr) {
        ImGui::SameLine();
        const float w = ImGui::CalcTextSize(linkLabel).x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - w));
        ImGui::TextColored(ui::kAccentColor, "%s", linkLabel);
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        clicked = ImGui::IsItemClicked();
    }
    ImGui::Spacing();
    return clicked;
}

void StartPage::drawHome(StudioApp& app) {
    const float em = ImGui::GetFontSize();
    ImGui::PushFont(app.boldFont(), ImGui::GetStyle().FontSizeBase * 1.8f);
    ImGui::TextUnformatted("Start creating");
    ImGui::PopFont();
    ImGui::TextColored(ui::kDimColor, "Build 2D games, then play them right here.");
    ImGui::Dummy({0, em * 0.5f});

    // New here: one button makes a project and walks through a first level.
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0.13f, 0.22f, 0.38f, 1.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, em * 0.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {em * 1.2f, em});
    ImGui::BeginChild("tutorial", {0, 0}, ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float icon = em * 3.0f;
    app.icons().draw(ImGui::GetWindowDrawList(), ui::textureId(app, app.icons().texture()), "tutorial", p,
                     {p.x + icon, p.y + icon});
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + icon + em);
    ImGui::BeginGroup();
    ImGui::PushFont(app.boldFont(), ImGui::GetStyle().FontSizeBase * 1.2f);
    ImGui::TextUnformatted("New here? Make your first level");
    ImGui::PopFont();
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted("Step by step: a hero, ground to stand on, coins and a way to win, then play it. About five "
                           "minutes. It makes a new project called \"My First Game\".");
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{0.20f, 0.45f, 0.80f, 1.0f});
    if (ImGui::Button("Start the Tutorial", {em * 11.0f, em * 1.9f})) app.startTutorialProject();
    ImGui::PopStyleColor();
    ui::explain("Start the Tutorial", std::format("Makes \"My First Game\" in {} and shows what to do, one step at a "
                                                  "time.",
                                                  app.newProjectParent().empty() ? "your Documents folder"
                                                                                 : app.newProjectParent()));
    ImGui::SameLine(0, em);
    project::GameType& type = app.tutorialGameType();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(ui::kDimColor, "as a");
    ImGui::SameLine();
    if (ImGui::RadioButton("platformer", type == project::GameType::Platformer)) type = project::GameType::Platformer;
    ImGui::SameLine();
    if (ImGui::RadioButton("top-down game", type == project::GameType::TopDown)) type = project::GameType::TopDown;
    ImGui::EndGroup();
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    ImGui::Dummy({0, em * 0.5f});

    if (sectionHeader(app, "Start from a template", "See all templates")) m_page = Page::Templates;
    std::vector<std::size_t> all(m_templates.size());
    for (std::size_t i = 0; i < all.size(); ++i) all[i] = i;
    templateGrid(app, all, true);
    ImGui::Dummy({0, em * 0.5f});

    if (sectionHeader(app, "Recent projects", "See all projects")) m_page = Page::Projects;
    projectGrid(app, true);
    ImGui::Dummy({0, em * 0.5f});

    if (sectionHeader(app, "Learn", "See all guides")) m_page = Page::Learn;
    guideGrid(app, true);
}

void StartPage::drawTemplates(StudioApp& app) {
    const float em = ImGui::GetFontSize();
    ImGui::PushFont(app.boldFont(), ImGui::GetStyle().FontSizeBase * 1.8f);
    ImGui::TextUnformatted("Templates");
    ImGui::PopFont();
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(ui::kDimColor, "Pick a game to start from. Everything in it can be changed, and you can play it "
                                      "straight away (F5).");
    ImGui::PopTextWrapPos();
    ImGui::Dummy({0, em * 0.3f});
    constexpr const char* kFilters[] = {"All", "Platformers", "Top-down"};
    for (int i = 0; i < 3; ++i) {
        if (i > 0) ImGui::SameLine();
        const bool on = m_filter == i;
        if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{0.20f, 0.45f, 0.80f, 1.0f});
        if (ImGui::Button(kFilters[i], {em * 7.0f, 0})) m_filter = i;
        if (on) ImGui::PopStyleColor();
    }
    ImGui::Dummy({0, em * 0.3f});
    std::vector<std::size_t> which;
    for (std::size_t i = 0; i < m_templates.size(); ++i) {
        const auto type = m_templates[i].manifest.gameType;
        if (m_filter == 0 || (m_filter == 1) == (type == project::GameType::Platformer)) which.push_back(i);
    }
    templateGrid(app, which, false);
    if (m_templates.empty()) {
        ImGui::TextColored(ui::kWarningColor, "No templates were found. They live in the \"templates\" folder next to "
                                              "Studio.");
    }
    for (const auto& problem : m_problems) ImGui::TextColored(ui::kWarningColor, "%s", problem.c_str());
}

void StartPage::templateGrid(StudioApp& app, const std::vector<std::size_t>& which, bool oneRow) {
    const float em = ImGui::GetFontSize();
    const auto [columns, width] = gridLayout(em * 14.0f, em * 19.0f);
    const float pictureHeight = std::round(width * 9.0f / 16.0f);
    const float height = pictureHeight + em * 3.4f;
    const float spacing = ImGui::GetStyle().ItemSpacing.x * 2.0f;
    const ImTextureID icons = ui::textureId(app, app.icons().texture());
    std::size_t shown = 0;
    for (const std::size_t index : which) {
        if (oneRow && shown == static_cast<std::size_t>(columns)) break;
        const editor::TemplateInfo& info = m_templates[index];
        if (shown % static_cast<std::size_t>(columns) != 0) ImGui::SameLine(0, spacing);
        ++shown;
        ImGui::PushID(info.id.c_str());
        const ImVec2 a = ImGui::GetCursorScreenPos();
        const ImVec2 b{a.x + width, a.y + height};
        if (ImGui::InvisibleButton("##card", {width, height})) chooseTemplate(app, index);
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ui::explain(info.manifest.name,
                    info.manifest.description +
                        (info.copyFrom.empty() ? "\n\nA level of Toolbox objects." : "\n\nA whole example game.") +
                        " Click to make a new project from it.");
        ImGui::PopID();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float rounding = em * 0.5f;
        dl->AddRectFilled(a, b, hovered ? kCardHoverColor : kCardColor, rounding);
        const ImVec2 pb{b.x, a.y + pictureHeight};
        const render::TextureHandle tex = picture(app, info.picture);
        if (tex != render::kNoTexture) {
            coverImage(dl, ui::textureId(app, tex), m_pictures[toUtf8(info.picture)].aspect, a, pb, rounding);
        } else {
            dl->AddRectFilled(a, pb, IM_COL32(30, 34, 44, 255), rounding, ImDrawFlags_RoundCornersTop);
            const float s = em * 3.0f;
            const ImVec2 c{(a.x + b.x) * 0.5f, (a.y + pb.y) * 0.5f};
            app.icons().draw(dl, icons, "templates", {c.x - s * 0.5f, c.y - s * 0.5f}, {c.x + s * 0.5f, c.y + s * 0.5f},
                             IM_COL32(255, 255, 255, 90));
        }
        badge(dl, {a.x + em * 0.5f, a.y + em * 0.5f}, gameTypeLabel(info.manifest.gameType),
              gameTypeColor(info.manifest.gameType));
        ImGui::PushFont(app.boldFont(), ImGui::GetStyle().FontSizeBase * 1.15f);
        dl->AddText({a.x + em * 0.7f, pb.y + em * 0.5f}, kTextColor, info.manifest.name.c_str());
        ImGui::PopFont();
        std::string features;
        for (const auto& f : info.manifest.features) features += (features.empty() ? "" : " - ") + f;
        if (features.empty()) features = info.manifest.description;
        const std::string line = ui::fitText(features, width - em * 1.4f);
        dl->AddText({a.x + em * 0.7f, pb.y + em * 1.95f}, kDimTextColor, line.c_str());
        dl->AddRect(a, b, hovered ? kCardHoverBorder : kCardBorder, rounding, hovered ? 2.0f : 1.0f);
    }
}

void StartPage::projectGrid(StudioApp& app, bool oneRow) {
    const float em = ImGui::GetFontSize();
    const auto& recent = app.settings().recentProjects;
    if (recent.empty()) {
        ImGui::TextColored(ui::kDimColor, "No projects yet. Start from a template or the tutorial above, or open a "
                                          "project folder.");
        return;
    }
    const auto [columns, width] = gridLayout(em * 12.0f, em * 16.0f);
    const float pictureHeight = std::round(width * 9.0f / 16.0f);
    const float height = pictureHeight + em * 3.4f;
    const float spacing = ImGui::GetStyle().ItemSpacing.x * 2.0f;
    const ImTextureID icons = ui::textureId(app, app.icons().texture());
    std::optional<std::filesystem::path> open;
    std::optional<std::filesystem::path> forget;
    std::size_t shown = 0;
    for (const auto& folder : recent) {
        if (oneRow && shown == static_cast<std::size_t>(columns)) break;
        if (shown % static_cast<std::size_t>(columns) != 0) ImGui::SameLine(0, spacing);
        ++shown;
        std::error_code ec;
        const bool exists = std::filesystem::is_regular_file(folder / "project.json", ec);
        const std::string path = toUtf8(folder);
        const std::string name = toUtf8(folder.filename().empty() ? folder.parent_path().filename() : folder.filename());
        ImGui::PushID(path.c_str());
        const ImVec2 a = ImGui::GetCursorScreenPos();
        const ImVec2 b{a.x + width, a.y + height};
        if (ImGui::InvisibleButton("##card", {width, height}) && exists) open = folder;
        const bool hovered = ImGui::IsItemHovered();
        if (hovered && exists) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ui::explain(name, exists ? path + "\n\nClick to open. Right-click for more."
                                 : path + "\n\nThis folder has no project any more. Right-click to remove it.");
        if (ImGui::BeginPopupContextItem("project")) {
            if (ImGui::MenuItem("Open", nullptr, false, exists)) open = folder;
            if (ImGui::MenuItem("Show in Folder", nullptr, false, exists)) app.openPath(folder);
            if (ImGui::MenuItem("Remove from List")) forget = folder;
            ImGui::EndPopup();
        }
        ImGui::PopID();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float rounding = em * 0.5f;
        dl->AddRectFilled(a, b, hovered ? kCardHoverColor : kCardColor, rounding);
        const ImVec2 pb{b.x, a.y + pictureHeight};
        const std::filesystem::path pictureFile = exists ? projectPicture(app, folder) : std::filesystem::path();
        const render::TextureHandle tex = picture(app, pictureFile);
        if (tex != render::kNoTexture) {
            coverImage(dl, ui::textureId(app, tex), m_pictures[toUtf8(pictureFile)].aspect, a, pb, rounding);
        } else {
            dl->AddRectFilledMultiColor(a, pb, IM_COL32(44, 52, 72, 255), IM_COL32(44, 52, 72, 255),
                                        IM_COL32(30, 34, 44, 255), IM_COL32(30, 34, 44, 255));
            const float s = em * 2.6f;
            const ImVec2 c{(a.x + b.x) * 0.5f, (a.y + pb.y) * 0.5f};
            app.icons().draw(dl, icons, "folder", {c.x - s * 0.5f, c.y - s * 0.5f}, {c.x + s * 0.5f, c.y + s * 0.5f},
                             IM_COL32(255, 255, 255, exists ? 150 : 60));
        }
        dl->AddText({a.x + em * 0.7f, pb.y + em * 0.5f}, exists ? kTextColor : kDimTextColor,
                    ui::fitText(name, width - em * 1.4f).c_str());
        const std::string where = exists ? toUtf8(folder.parent_path()) : "Not found";
        dl->AddText({a.x + em * 0.7f, pb.y + em * 1.8f}, exists ? kDimTextColor : IM_COL32(255, 200, 90, 255),
                    ui::fitText(where, width - em * 1.4f).c_str());
        dl->AddRect(a, b, hovered && exists ? kCardHoverBorder : kCardBorder, rounding,
                    hovered && exists ? 2.0f : 1.0f);
    }
    if (forget) {
        app.settings().removeRecent(*forget);
        app.saveSettings();
    }
    if (open) app.requestOpenProject(*open);
}

void StartPage::drawProjects(StudioApp& app) {
    const float em = ImGui::GetFontSize();
    ImGui::PushFont(app.boldFont(), ImGui::GetStyle().FontSizeBase * 1.8f);
    ImGui::TextUnformatted("My Projects");
    ImGui::PopFont();
    ImGui::TextColored(ui::kDimColor, "The projects you opened lately. Studio keeps a picture of each when you save.");
    ImGui::Dummy({0, em * 0.3f});
    if (ImGui::Button("Open Project Folder...")) {
        app.dialogs().pickFolder(app.window(), FileDialogs::Purpose::OpenProjectFolder);
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(std::min(em * 30.0f, ImGui::GetContentRegionAvail().x - em * 5.0f));
    ImGui::InputTextWithHint("##openpath", "or type the folder path", &m_openPath);
    ImGui::SameLine();
    ImGui::BeginDisabled(m_openPath.empty());
    if (ImGui::Button("Open")) app.requestOpenProject(fromUtf8(m_openPath));
    ImGui::EndDisabled();
    ImGui::Dummy({0, em * 0.5f});
    projectGrid(app, false);
}

void StartPage::drawLearn(StudioApp& app) {
    const float em = ImGui::GetFontSize();
    ImGui::PushFont(app.boldFont(), ImGui::GetStyle().FontSizeBase * 1.8f);
    ImGui::TextUnformatted("Learn");
    ImGui::PopFont();
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(ui::kDimColor, "In Studio, hold the mouse over anything to see what it does; the Help panel "
                                      "(F1) explains it at length.");
    ImGui::PopTextWrapPos();
    ImGui::Dummy({0, em * 0.5f});
    guideGrid(app, false);
}

void StartPage::guideGrid(StudioApp& app, bool oneRow) {
    const float em = ImGui::GetFontSize();
    struct Guide {
        const char* icon;
        const char* title;
        const char* text;
        const char* doc; // nullptr: the tutorial
    };
    constexpr Guide kGuides[] = {
        {"tutorial", "Tutorial: your first level", "Make a level step by step inside Studio, then play it and win.",
         nullptr},
        {"learn", "Start here", "The simple guide: what Studio is, the words it uses, and where things are.",
         "start-here"},
        {"templates", "Templates", "What each template has, and making your own.", "templates"},
        {"panel", "Studio guide", "Every panel, tool and shortcut.", "studio"},
        {"script", "Scripting guide", "Make things happen with Luau scripts or visual scripts.", "scripting"},
        {"properties", "Component reference", "Every component and each of its properties.", "components"},
        {"multiplayer", "Multiplayer", "Games for many players, and testing them on one computer.", "multiplayer"},
        {"publish", "Publishing", "Put your game on a platform for others to play.", "platform"},
    };
    const auto [columns, width] = gridLayout(em * 16.0f, em * 22.0f);
    // Every card as tall as the longest text needs.
    float height = em * 4.6f;
    for (const Guide& g : kGuides) {
        const float text = ImGui::CalcTextSize(g.text, nullptr, false, width - em * 4.6f).y;
        height = std::max(height, em * 2.9f + text);
    }
    const float spacing = ImGui::GetStyle().ItemSpacing.x * 2.0f;
    const ImTextureID icons = ui::textureId(app, app.icons().texture());
    for (std::size_t i = 0; i < std::size(kGuides); ++i) {
        if (oneRow && i == static_cast<std::size_t>(columns)) break;
        const Guide& g = kGuides[i];
        if (i % static_cast<std::size_t>(columns) != 0) ImGui::SameLine(0, spacing);
        ImGui::PushID(g.title);
        const ImVec2 a = ImGui::GetCursorScreenPos();
        const ImVec2 b{a.x + width, a.y + height};
        if (ImGui::InvisibleButton("##guide", {width, height})) {
            if (g.doc == nullptr) {
                app.startTutorialProject();
            } else {
                app.openGuide(g.doc);
            }
        }
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::PopID();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(a, b, hovered ? kCardHoverColor : kCardColor, em * 0.5f);
        dl->AddRect(a, b, hovered ? kCardHoverBorder : kCardBorder, em * 0.5f, hovered ? 2.0f : 1.0f);
        const float s = em * 2.4f;
        app.icons().draw(dl, icons, g.icon, {a.x + em * 0.8f, a.y + (height - s) * 0.5f},
                         {a.x + em * 0.8f + s, a.y + (height + s) * 0.5f});
        const float tx = a.x + em * 4.0f;
        dl->AddText({tx, a.y + em * 0.8f}, kTextColor, ui::fitText(g.title, b.x - tx - em * 0.6f).c_str());
        dl->AddText(nullptr, 0.0f, {tx, a.y + em * 2.1f}, kDimTextColor, g.text, nullptr, b.x - tx - em * 0.6f);
    }
}

void StartPage::drawCreateDialog(StudioApp& app) {
    if (m_openDialog) {
        ImGui::OpenPopup("Create a Project###createFromTemplate");
        m_openDialog = false;
    }
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowSize({em * 36.0f, 0.0f}, ImGuiCond_Appearing);
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (!ImGui::BeginPopupModal("Create a Project###createFromTemplate", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    if (!m_chosen || *m_chosen >= m_templates.size()) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    const editor::TemplateInfo& info = m_templates[*m_chosen];
    // The picture and what the template is.
    const float pw = em * 14.0f;
    const float ph = std::round(pw * 9.0f / 16.0f);
    const ImVec2 a = ImGui::GetCursorScreenPos();
    ImGui::Dummy({pw, ph});
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (const render::TextureHandle tex = picture(app, info.picture); tex != render::kNoTexture) {
        coverImage(dl, ui::textureId(app, tex), m_pictures[toUtf8(info.picture)].aspect, a, {a.x + pw, a.y + ph},
                   em * 0.4f);
        dl->AddRectFilled({a.x, a.y + ph - 1.0f}, {a.x + pw, a.y + ph}, kCardBorder);
    }
    ImGui::SameLine(0, em);
    ImGui::BeginGroup();
    ImGui::PushFont(app.boldFont(), ImGui::GetStyle().FontSizeBase * 1.3f);
    ImGui::TextUnformatted(info.manifest.name.c_str());
    ImGui::PopFont();
    const ImVec2 bp = ImGui::GetCursorScreenPos();
    const float bw = badge(dl, bp, gameTypeLabel(info.manifest.gameType), gameTypeColor(info.manifest.gameType));
    ImGui::Dummy({bw, em * 1.4f});
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + em * 20.0f);
    ImGui::TextUnformatted(info.manifest.description.c_str());
    if (!info.manifest.features.empty()) {
        std::string features;
        for (const auto& f : info.manifest.features) features += (features.empty() ? "" : ", ") + f;
        ImGui::TextColored(ui::kDimColor, "Has: %s", features.c_str());
    }
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::TextUnformatted("Name");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::InputTextWithHint("##name", "Project name", &m_name);
    ImGui::TextUnformatted("Make it in this folder");
    std::string& parent = app.newProjectParent();
    ImGui::SetNextItemWidth(-em * 6.0f);
    ImGui::InputTextWithHint("##parent", "e.g. C:/Users/me/Games", &parent);
    ImGui::SameLine();
    if (ImGui::Button("Browse...", {-1, 0})) {
        app.dialogs().pickFolder(app.window(), FileDialogs::Purpose::NewProjectParent, fromUtf8(parent));
    }
    const std::string stem = editor::toFileStem(m_name);
    const std::filesystem::path target =
        parent.empty() || stem.empty() ? std::filesystem::path() : fromUtf8(parent) / fromUtf8(m_name);
    std::error_code ec;
    const bool taken = !target.empty() && std::filesystem::exists(target, ec) && !std::filesystem::is_empty(target, ec);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + em * 34.0f);
    if (taken) {
        ImGui::TextColored(ui::kWarningColor, "A folder named \"%s\" is already there; choose another name.",
                           m_name.c_str());
    } else if (!target.empty()) {
        ImGui::TextColored(ui::kDimColor, "Makes %s", toUtf8(target).c_str());
    } else {
        ImGui::TextColored(ui::kDimColor, "Give the project a name and a folder.");
    }
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    const float buttonWidth = em * 8.0f;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - buttonWidth * 2.0f -
                         ImGui::GetStyle().ItemSpacing.x);
    if (ImGui::Button("Cancel", {buttonWidth, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        m_chosen.reset();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(target.empty() || taken);
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{0.20f, 0.45f, 0.80f, 1.0f});
    if (ImGui::Button("Create", {buttonWidth, 0}) ||
        (!target.empty() && !taken && ImGui::IsKeyPressed(ImGuiKey_Enter))) {
        app.requestNewProjectFromTemplate(target, m_name, info);
        m_chosen.reset();
        ImGui::CloseCurrentPopup();
    }
    ImGui::PopStyleColor();
    ImGui::EndDisabled();
    ImGui::EndPopup();
}

} // namespace px::studio
