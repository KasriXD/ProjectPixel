#include "GuideView.hpp"

#include "StudioApp.hpp"
#include "Theme.hpp"
#include "UiHelpers.hpp"
#include "Utf8.hpp"

#include "px/assets/Image.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <fstream>
#include <iterator>
#include <sstream>

namespace px::studio {

using namespace editor::markdown;

namespace {

// The guides first in the Guides menu; the rest follow by title.
constexpr const char* kFirstGuides[] = {"start-here", "studio",        "game-structure", "client-scripts", "chat",
                                        "templates",  "scripting",     "scripting-api",  "components",
                                        "visual-scripting", "effects", "physics",        "game-ui"};

std::string readText(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

// The folder part of a guide's name ("adr/" for "adr/0043-studio-2", "" for "studio").
std::string folderOf(const std::string& name) {
    const auto slash = name.rfind('/');
    return slash == std::string::npos ? std::string() : name.substr(0, slash + 1);
}

ImFont* regularFont() { return ImGui::GetIO().Fonts->Fonts[0]; }

struct Colors {
    ImU32 text;
    ImU32 dim;
    ImU32 heading;
    ImU32 subheading;
    ImU32 link;
    ImU32 code;
    ImU32 codeBack;
    ImU32 italic;
};

Colors colors() {
    const ImVec4 text = ImGui::GetStyleColorVec4(ImGuiCol_Text);
    const ImVec4 accent = ui::accentColor();
    const ImVec4 heading = ui::headingColor();
    return {ImGui::ColorConvertFloat4ToU32(text),
            ImGui::ColorConvertFloat4ToU32(ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)),
            ImGui::ColorConvertFloat4ToU32(heading),
            ImGui::ColorConvertFloat4ToU32({(heading.x + text.x) * 0.5f, (heading.y + text.y) * 0.5f,
                                            (heading.z + text.z) * 0.5f, 1.0f}),
            ImGui::ColorConvertFloat4ToU32(accent),
            ImGui::ColorConvertFloat4ToU32(ui::codeColor()),
            ImGui::ColorConvertFloat4ToU32(ImGui::GetStyleColorVec4(ImGuiCol_FrameBg)),
            ImGui::ColorConvertFloat4ToU32({text.x * 0.85f + accent.x * 0.15f, text.y * 0.85f + accent.y * 0.15f,
                                            text.z * 0.85f + accent.z * 0.15f, 1.0f})};
}

// Styled text wrapped at `width`, from the cursor. Returns the link clicked, if any.
std::string richText(StudioApp& app, const std::vector<Span>& spans, float size, ImU32 color, bool bold, float width) {
    const Colors c = colors();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float lineHeight = std::round(size * 1.45f);
    const float maxX = origin.x + std::max(width, size * 4.0f);
    float x = origin.x;
    float y = origin.y;
    float widest = 0.0f;
    std::string clicked;
    const bool windowHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows);
    for (const Span& span : spans) {
        const bool code = (span.style & kCode) != 0;
        ImFont* font = code ? app.monoFont() : ((bold || (span.style & kBold) != 0) ? app.boldFont() : regularFont());
        const float fontSize = code ? std::round(size * 0.92f) : size;
        ImU32 col = color;
        if ((span.style & kItalic) != 0) col = c.italic;
        if (code) col = c.code;
        if (!span.link.empty()) col = c.link;
        const char* p = span.text.c_str();
        const char* end = p + span.text.size();
        while (p < end) {
            // One word and the spaces after it.
            const char* wordEnd = p;
            while (wordEnd < end && *wordEnd != ' ') ++wordEnd;
            const char* tokenEnd = wordEnd;
            while (tokenEnd < end && *tokenEnd == ' ') ++tokenEnd;
            const float wordW = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, p, wordEnd).x;
            const float tokenW = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, p, tokenEnd).x;
            if (x + wordW > maxX && x > origin.x) {
                x = origin.x;
                y += lineHeight;
                if (p == wordEnd) { // only spaces: not at the start of a line
                    p = tokenEnd;
                    continue;
                }
            }
            const float ty = y + (lineHeight - fontSize) * 0.5f;
            if (code && wordEnd > p) {
                dl->AddRectFilled({x - 2.0f, ty - 1.0f}, {x + wordW + 2.0f, ty + fontSize + 1.0f}, c.codeBack, 3.0f);
            }
            dl->AddText(font, fontSize, {x, ty}, col, p, tokenEnd);
            if (!span.link.empty() && wordEnd > p) {
                const ImVec2 a{x, y};
                const ImVec2 b{x + (tokenEnd < end || &span != &spans.back() ? tokenW : wordW), y + lineHeight};
                const bool hovered = windowHovered && ImGui::IsMouseHoveringRect(a, b);
                if (hovered) {
                    dl->AddLine({x, ty + fontSize}, {x + wordW, ty + fontSize}, col, 1.0f);
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    ImGui::SetTooltip("%s", span.link.c_str());
                    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) clicked = span.link;
                }
            }
            x += tokenW;
            widest = std::max(widest, x - origin.x);
            p = tokenEnd;
        }
    }
    ImGui::Dummy({std::max(widest, 1.0f), y + lineHeight - origin.y});
    return clicked;
}

float headingSize(int level) {
    const float base = ImGui::GetStyle().FontSizeBase;
    switch (level) {
        case 1: return std::round(base * 1.9f);
        case 2: return std::round(base * 1.45f);
        case 3: return std::round(base * 1.2f);
        default: return std::round(base * 1.05f);
    }
}

} // namespace

const std::vector<GuideView::Entry>& GuideView::guides() {
    if (!m_guides.empty() || m_docs.empty()) return m_guides;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(m_docs, ec)) {
        if (entry.path().extension() != ".md") continue;
        const std::string text = readText(entry.path());
        std::string title = toUtf8(entry.path().stem());
        if (text.starts_with("# ")) title = text.substr(2, text.find('\n') - 2);
        if (!title.empty() && title.back() == '\r') title.pop_back();
        m_guides.push_back({toUtf8(entry.path().stem()), title});
    }
    const auto rank = [](const std::string& name) {
        const auto it = std::find(std::begin(kFirstGuides), std::end(kFirstGuides), name);
        return static_cast<int>(it - std::begin(kFirstGuides));
    };
    std::sort(m_guides.begin(), m_guides.end(), [&](const Entry& a, const Entry& b) {
        const int ra = rank(a.name);
        const int rb = rank(b.name);
        return ra != rb ? ra < rb : a.title < b.title;
    });
    return m_guides;
}

bool GuideView::load(const std::string& name) {
    const std::filesystem::path file = m_docs / fromUtf8(name + ".md");
    const std::string text = readText(file);
    if (text.empty()) {
        m_error = "The guide '" + name + "' was not found in " + toUtf8(m_docs);
        return false;
    }
    m_error.clear();
    m_doc = parse(text);
    m_name = name;
    return true;
}

void GuideView::open(const std::string& target) {
    std::string name = target;
    std::string anchor;
    if (const auto hash = name.find('#'); hash != std::string::npos) {
        anchor = name.substr(hash + 1);
        name.resize(hash);
    }
    if (name.ends_with(".md")) name.resize(name.size() - 3);
    if (name.empty()) name = m_name;
    if (name != m_name || !hasGuide()) {
        if (!load(name)) return;
        if (m_at + 1 < m_history.size()) m_history.resize(m_at + 1);
        if (m_history.empty() || m_history.back() != name) m_history.push_back(name);
        m_at = m_history.size() - 1;
    }
    m_scrollTo = anchor;
    m_scrollFrames = 0;
    m_scrollTop = anchor.empty();
}

void GuideView::follow(StudioApp& app, const std::string& link) {
    if (link.starts_with("http://") || link.starts_with("https://") || link.starts_with("mailto:")) {
        if (!SDL_OpenURL(link.c_str())) app.notify("Could not open " + link, true);
        return;
    }
    if (link.starts_with('#')) {
        m_scrollTo = link.substr(1);
        m_scrollFrames = 0;
        return;
    }
    const auto hash = link.find('#');
    const std::string file = link.substr(0, hash);
    // Relative to the guide's own folder ("../studio.md" from adr/).
    const std::filesystem::path resolved = (std::filesystem::path(folderOf(m_name)) / fromUtf8(file)).lexically_normal();
    const std::string path = toUtf8(resolved.generic_string());
    if (file.ends_with(".md") && !path.starts_with("..")) {
        open(path + (hash == std::string::npos ? std::string() : link.substr(hash)));
        return;
    }
    app.openPath(m_docs / resolved); // a file that is not a guide (a script, a folder)
}

render::TextureHandle GuideView::picture(StudioApp& app, const std::string& path, float& width, float& height) {
    const std::string key = folderOf(m_name) + path;
    auto it = m_pictures.find(key);
    if (it == m_pictures.end()) {
        Picture pic;
        const std::filesystem::path file = m_docs / fromUtf8(key);
        std::ifstream in(file, std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        if (!bytes.empty()) {
            if (auto image = assets::decodeImage(bytes, key)) {
                pic.texture = app.renderer().createTexture(image.value(), assets::TextureFilter::Linear);
                pic.width = static_cast<float>(image.value().width);
                pic.height = static_cast<float>(image.value().height);
            }
        }
        it = m_pictures.emplace(key, pic).first;
    }
    width = it->second.width;
    height = it->second.height;
    return it->second.texture;
}

void GuideView::release(StudioApp& app) {
    for (auto& [key, pic] : m_pictures) {
        if (pic.texture != render::kNoTexture) app.renderer().destroyTexture(pic.texture);
    }
    m_pictures.clear();
}

void GuideView::draw(StudioApp& app) {
    const float em = ImGui::GetFontSize();
    if (!hasGuide() && m_error.empty()) open("start-here");
    // The toolbar.
    ImGui::BeginDisabled(m_at == 0 || m_history.empty());
    if (ImGui::ArrowButton("##back", ImGuiDir_Left) && m_at > 0) {
        --m_at;
        if (load(m_history[m_at])) m_scrollTop = true;
    }
    ImGui::EndDisabled();
    ui::tooltip("Back");
    ImGui::SameLine(0, em * 0.25f);
    ImGui::BeginDisabled(m_at + 1 >= m_history.size());
    if (ImGui::ArrowButton("##forward", ImGuiDir_Right) && m_at + 1 < m_history.size()) {
        ++m_at;
        if (load(m_history[m_at])) m_scrollTop = true;
    }
    ImGui::EndDisabled();
    ui::tooltip("Forward");
    ImGui::SameLine();
    if (ImGui::Button("Guides")) ImGui::OpenPopup("guides");
    ui::tooltip("Every guide");
    if (ImGui::BeginPopup("guides")) {
        for (const Entry& g : guides()) {
            if (ImGui::MenuItem(g.title.c_str(), nullptr, g.name == m_name)) open(g.name);
        }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Contents")) ImGui::OpenPopup("contents");
    ui::tooltip("The parts of this guide");
    if (ImGui::BeginPopup("contents")) {
        for (const Block& b : m_doc.blocks) {
            if (b.kind != BlockKind::Heading || b.level < 2 || b.level > 3) continue;
            const std::string label = (b.level == 3 ? "    " : "") + plainText(b.spans) + "##" + b.anchor;
            if (ImGui::MenuItem(label.c_str())) {
                m_scrollTo = b.anchor;
                m_scrollFrames = 0;
            }
        }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(ui::kDimColor, "%s", ui::fitText(m_doc.title, std::max(0.0f, ImGui::GetContentRegionAvail().x -
                                                                                     em * 9.0f)).c_str());
    ImGui::SameLine();
    const float browserWidth = ImGui::CalcTextSize("Open in browser").x + ImGui::GetStyle().FramePadding.x * 2.0f;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - browserWidth));
    if (ImGui::Button("Open in browser")) {
        std::error_code ec;
        const auto html = m_docs / fromUtf8(m_name + ".html");
        app.openPath(std::filesystem::is_regular_file(html, ec) ? html : m_docs / fromUtf8(m_name + ".md"));
    }
    ui::tooltip("The same guide as a web page or file, outside Studio");
    ImGui::Separator();

    ImGui::BeginChild("guide", {0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_None);
    if (m_scrollTop) {
        ImGui::SetScrollY(0.0f);
        m_scrollTop = false;
    }
    if (!m_error.empty()) {
        ImGui::TextColored(ui::kWarningColor, "%s", m_error.c_str());
    } else {
        drawBlocks(app);
    }
    ImGui::EndChild();
}

void GuideView::drawBlocks(StudioApp& app) {
    const float em = ImGui::GetFontSize();
    const float base = ImGui::GetStyle().FontSizeBase;
    const Colors c = colors();
    // A readable width, centred in a wide panel.
    const float avail = ImGui::GetContentRegionAvail().x;
    const float width = std::min(avail - em, em * 46.0f);
    const float left = std::max(em * 0.5f, (avail - width) * 0.5f);
    std::string clicked;
    const auto take = [&](std::string link) {
        if (!link.empty()) clicked = std::move(link);
    };
    for (std::size_t i = 0; i < m_doc.blocks.size(); ++i) {
        const Block& b = m_doc.blocks[i];
        ImGui::SetCursorPosX(left);
        switch (b.kind) {
            case BlockKind::Heading: {
                if (i > 0) ImGui::Dummy({0, em * (b.level <= 2 ? 0.9f : 0.5f)});
                ImGui::SetCursorPosX(left);
                if (!m_scrollTo.empty() && m_scrollTo == b.anchor) {
                    // Again for a few frames: the first ones may lay out at another width.
                    ImGui::SetScrollHereY(0.0f);
                    if (++m_scrollFrames >= 4) {
                        m_scrollTo.clear();
                        m_scrollFrames = 0;
                    }
                }
                take(richText(app, b.spans, headingSize(b.level), b.level <= 1 ? c.heading : c.subheading, true,
                                width));
                if (b.level == 2) {
                    const ImVec2 p = ImGui::GetCursorScreenPos();
                    ImGui::GetWindowDrawList()->AddLine({p.x + left, p.y - em * 0.2f},
                                                        {p.x + left + width, p.y - em * 0.2f},
                                                        ImGui::GetColorU32(ImGuiCol_Separator));
                }
                break;
            }
            case BlockKind::Paragraph: take(richText(app, b.spans, base, c.text, false, width)); break;
            case BlockKind::ListItem: {
                const float indent = em * (1.3f + 1.4f * static_cast<float>(b.level));
                const ImVec2 p = ImGui::GetCursorScreenPos();
                if (b.marker.empty()) {
                    const float r = em * 0.17f;
                    ImGui::GetWindowDrawList()->AddCircleFilled({p.x + indent - em * 0.7f, p.y + base * 0.72f}, r,
                                                                c.link);
                } else if (b.marker != " ") {
                    const ImVec2 size = ImGui::CalcTextSize(b.marker.c_str());
                    ImGui::GetWindowDrawList()->AddText(app.boldFont(), base,
                                                        {p.x + indent - em * 0.4f - size.x, p.y + base * 0.22f}, c.link,
                                                        b.marker.c_str());
                }
                ImGui::SetCursorPosX(left + indent);
                take(richText(app, b.spans, base, c.text, false, width - indent));
                break;
            }
            case BlockKind::Code: {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImVec2 a = ImGui::GetCursorScreenPos();
                dl->ChannelsSplit(2);
                dl->ChannelsSetCurrent(1);
                ImGui::SetCursorScreenPos({a.x + em * 0.7f, a.y + em * 0.5f});
                ImGui::PushFont(app.monoFont(), std::round(base * 0.92f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(c.code));
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width - em * 1.4f);
                ImGui::TextUnformatted(b.text.c_str());
                ImGui::PopTextWrapPos();
                ImGui::PopStyleColor();
                ImGui::PopFont();
                const float bottom = ImGui::GetItemRectMax().y + em * 0.5f;
                dl->ChannelsSetCurrent(0);
                dl->AddRectFilled(a, {a.x + width, bottom}, c.codeBack, em * 0.35f);
                dl->ChannelsMerge();
                ImGui::SetCursorScreenPos({a.x, bottom});
                ImGui::Dummy({width, 0.0f});
                break;
            }
            case BlockKind::Table: {
                std::size_t columns = 0;
                for (const auto& row : b.rows) columns = std::max(columns, row.size());
                if (columns == 0) break;
                ImGui::PushID(static_cast<int>(i));
                const ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                              ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_PadOuterX;
                if (ImGui::BeginTable("table", static_cast<int>(std::min<std::size_t>(columns, 32)), flags,
                                      {width, 0.0f})) {
                    for (std::size_t r = 0; r < b.rows.size(); ++r) {
                        ImGui::TableNextRow(r == 0 ? ImGuiTableRowFlags_Headers : ImGuiTableRowFlags_None);
                        for (std::size_t col = 0; col < b.rows[r].size() && col < 32; ++col) {
                            ImGui::TableSetColumnIndex(static_cast<int>(col));
                            take(richText(app, b.rows[r][col], base, r == 0 ? c.heading : c.text, r == 0,
                                            ImGui::GetContentRegionAvail().x));
                        }
                    }
                    ImGui::EndTable();
                }
                ImGui::PopID();
                break;
            }
            case BlockKind::Image: {
                float w = 0.0f;
                float h = 0.0f;
                const render::TextureHandle tex = picture(app, b.text, w, h);
                if (tex == render::kNoTexture || w <= 0.0f) {
                    ImGui::TextColored(ui::kDimColor, "[%s]", b.alt.c_str());
                    break;
                }
                const float shownW = std::min(w, width);
                const float shownH = h * shownW / w;
                const ImVec2 a = ImGui::GetCursorScreenPos();
                ImGui::Dummy({shownW, shownH});
                ImGui::GetWindowDrawList()->AddImageRounded(ImTextureRef(ui::textureId(app, tex)), a,
                                                            {a.x + shownW, a.y + shownH}, {0, 0}, {1, 1},
                                                            IM_COL32_WHITE, em * 0.3f);
                ImGui::SetCursorPosX(left);
                ImGui::PushTextWrapPos(left + width);
                ImGui::TextColored(ui::kDimColor, "%s", b.alt.c_str());
                ImGui::PopTextWrapPos();
                break;
            }
            case BlockKind::Rule: ImGui::Separator(); break;
            case BlockKind::Quote: {
                const ImVec2 a = ImGui::GetCursorScreenPos();
                ImGui::SetCursorPosX(left + em);
                take(richText(app, b.spans, base, c.dim, false, width - em));
                ImGui::GetWindowDrawList()->AddRectFilled(a, {a.x + em * 0.25f, ImGui::GetItemRectMax().y}, c.link);
                break;
            }
        }
        ImGui::Dummy({0, em * 0.35f});
    }
    ImGui::Dummy({0, em * 2.0f});
    if (!clicked.empty()) follow(app, clicked);
}

} // namespace px::studio
