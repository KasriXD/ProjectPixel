#include "Theme.hpp"

#include "UiHelpers.hpp"

#include <array>

namespace px::studio::ui {

namespace {

constexpr ImVec4 rgb(unsigned hex, float alpha = 1.0f) {
    return {static_cast<float>((hex >> 16) & 0xff) / 255.0f, static_cast<float>((hex >> 8) & 0xff) / 255.0f,
            static_cast<float>(hex & 0xff) / 255.0f, alpha};
}

ImU32 u32(unsigned hex, float alpha = 1.0f) { return ImGui::ColorConvertFloat4ToU32(rgb(hex, alpha)); }

Theme g_theme = Theme::Dark;
Palette g_palette{};
CodeColors g_codeColors{};
ImVec4 g_heading = rgb(0xe8ecf4);
ImVec4 g_code = rgb(0xe8c38a);

// Section colours: blue, green, gold, red, purple, teal, orange, pink.
constexpr std::array<unsigned, 8> kCategoryDark = {0x3b6fd1, 0x2f9a5a, 0xb88a1c, 0xc0444f,
                                                   0x8a52c9, 0x1f9aa6, 0xd06a24, 0xc04d93};
constexpr std::array<unsigned, 8> kCategoryLight = {0xc9dafc, 0xc8ecd4, 0xf6e3b0, 0xf7c9cd,
                                                    0xe3d1f7, 0xc4ecef, 0xf8d6bd, 0xf5cde3};

void baseStyle(ImGuiStyle& style) {
    style.WindowRounding = 4.0f;
    style.ChildRounding = 4.0f;
    style.FrameRounding = 4.0f;
    style.GrabRounding = 4.0f;
    style.TabRounding = 4.0f;
    style.PopupRounding = 6.0f;
    style.ScrollbarRounding = 6.0f;
    style.FramePadding = {6.0f, 4.0f};
    style.ItemSpacing = {7.0f, 5.0f};
    style.WindowPadding = {8.0f, 8.0f};
    style.IndentSpacing = 16.0f;
    style.TabBarOverlineSize = 2.0f;
}

void pixelTheme(ImVec4* c) {
    ImGui::StyleColorsDark();
    c[ImGuiCol_Text] = rgb(0xf0f1fa);
    c[ImGuiCol_TextDisabled] = rgb(0x8d8fb8);
    c[ImGuiCol_WindowBg] = rgb(0x1c1b30);
    c[ImGuiCol_ChildBg] = rgb(0x1a192c);
    c[ImGuiCol_PopupBg] = rgb(0x262544, 0.98f);
    c[ImGuiCol_Border] = rgb(0x3a3966);
    c[ImGuiCol_MenuBarBg] = rgb(0x15142a);
    c[ImGuiCol_TitleBg] = rgb(0x15142a);
    c[ImGuiCol_TitleBgActive] = rgb(0x23224a);
    c[ImGuiCol_FrameBg] = rgb(0x2b2a52);
    c[ImGuiCol_FrameBgHovered] = rgb(0x37366a);
    c[ImGuiCol_FrameBgActive] = rgb(0x434288);
    c[ImGuiCol_Header] = rgb(0x4255b8, 0.75f);
    c[ImGuiCol_HeaderHovered] = rgb(0x5168d8, 0.9f);
    c[ImGuiCol_HeaderActive] = rgb(0x5d75ec);
    c[ImGuiCol_Button] = rgb(0x312f5e);
    c[ImGuiCol_ButtonHovered] = rgb(0x5063d8);
    c[ImGuiCol_ButtonActive] = rgb(0x6174ee);
    c[ImGuiCol_CheckMark] = rgb(0x7de39a);
    c[ImGuiCol_SliderGrab] = rgb(0x6fb4ff);
    c[ImGuiCol_SliderGrabActive] = rgb(0x9ccbff);
    c[ImGuiCol_Separator] = rgb(0x3a3966);
    c[ImGuiCol_SeparatorHovered] = rgb(0x6fb4ff);
    c[ImGuiCol_ResizeGrip] = rgb(0x6fb4ff, 0.25f);
    c[ImGuiCol_Tab] = rgb(0x211f3e);
    c[ImGuiCol_TabHovered] = rgb(0x5063d8);
    c[ImGuiCol_TabSelected] = rgb(0x363473);
    c[ImGuiCol_TabSelectedOverline] = rgb(0xffcf5a);
    c[ImGuiCol_TabDimmed] = rgb(0x1d1c36);
    c[ImGuiCol_TabDimmedSelected] = rgb(0x2a2856);
    c[ImGuiCol_TabDimmedSelectedOverline] = rgb(0x8d8fb8, 0.6f);
    c[ImGuiCol_DockingPreview] = rgb(0x6fb4ff, 0.6f);
    c[ImGuiCol_DockingEmptyBg] = rgb(0x141326);
    c[ImGuiCol_TableHeaderBg] = rgb(0x2a2952);
    c[ImGuiCol_TableBorderStrong] = rgb(0x3a3966);
    c[ImGuiCol_TableBorderLight] = rgb(0x2e2d55);
    c[ImGuiCol_TableRowBgAlt] = rgb(0xffffff, 0.03f);
    c[ImGuiCol_TextSelectedBg] = rgb(0x6fb4ff, 0.35f);
    c[ImGuiCol_ScrollbarBg] = rgb(0x17162a);
    c[ImGuiCol_ScrollbarGrab] = rgb(0x3d3c70);
    c[ImGuiCol_ScrollbarGrabHovered] = rgb(0x504f90);
    c[ImGuiCol_ScrollbarGrabActive] = rgb(0x6fb4ff);
    c[ImGuiCol_PlotHistogram] = rgb(0xffcf5a);
    c[ImGuiCol_NavCursor] = rgb(0xffcf5a);
    kAccentColor = rgb(0x7cc0ff);
    kDimColor = rgb(0xa2a4cc);
    kWarningColor = rgb(0xffcf5a);
    kErrorColor = rgb(0xff6f80);
    kPrefabColor = rgb(0xd2a6ff);
    kPlayColor = rgb(0xffa04a);
    kGoodColor = rgb(0x7de39a);
    g_heading = rgb(0xffd56a);
    g_code = rgb(0xffb877);
    g_codeColors = {u32(0x17162a), u32(0x141327), u32(0x5d5c8c), u32(0xd6d7f5), u32(0x23224a),
                    u32(0x4a5fd0, 0.55f), u32(0xffcf5a, 0.28f), u32(0x7cc0ff, 0.45f), u32(0xffcf5a),
                    u32(0xff6f80, 0.18f), u32(0xe6e7f7), u32(0xff79c6), u32(0xffa04a), u32(0x6fe3ff),
                    u32(0xd2a6ff), u32(0x9be89b), u32(0x8486b8), u32(0xc6c7e6), u32(0xffd56a),
                    u32(0x9fd0ff)};
    g_palette = {u32(0x15142a), u32(0x121124), u32(0x28274c), u32(0x34336a), u32(0x3d3c70), u32(0x7cc0ff),
                 u32(0xf0f1fa), u32(0xa2a4cc), u32(0x3a3970), u32(0x4255b8), u32(0x5168d8), u32(0x6c6e96),
                 u32(0x2b2370)};
}

void darkTheme(ImVec4* c) {
    ImGui::StyleColorsDark();
    c[ImGuiCol_WindowBg] = {0.13f, 0.14f, 0.16f, 1.0f};
    c[ImGuiCol_ChildBg] = {0.11f, 0.12f, 0.14f, 1.0f};
    c[ImGuiCol_PopupBg] = {0.12f, 0.13f, 0.15f, 0.98f};
    c[ImGuiCol_MenuBarBg] = {0.10f, 0.11f, 0.13f, 1.0f};
    c[ImGuiCol_TitleBg] = {0.10f, 0.11f, 0.13f, 1.0f};
    c[ImGuiCol_TitleBgActive] = {0.12f, 0.14f, 0.18f, 1.0f};
    c[ImGuiCol_FrameBg] = {0.19f, 0.21f, 0.24f, 1.0f};
    c[ImGuiCol_FrameBgHovered] = {0.24f, 0.27f, 0.31f, 1.0f};
    c[ImGuiCol_FrameBgActive] = {0.27f, 0.31f, 0.37f, 1.0f};
    c[ImGuiCol_Header] = {0.22f, 0.36f, 0.55f, 0.65f};
    c[ImGuiCol_HeaderHovered] = {0.26f, 0.43f, 0.66f, 0.80f};
    c[ImGuiCol_HeaderActive] = {0.28f, 0.47f, 0.72f, 1.0f};
    c[ImGuiCol_Button] = {0.22f, 0.25f, 0.29f, 1.0f};
    c[ImGuiCol_ButtonHovered] = {0.28f, 0.42f, 0.62f, 1.0f};
    c[ImGuiCol_ButtonActive] = {0.30f, 0.48f, 0.72f, 1.0f};
    c[ImGuiCol_Tab] = {0.15f, 0.17f, 0.20f, 1.0f};
    c[ImGuiCol_TabHovered] = {0.28f, 0.42f, 0.62f, 1.0f};
    c[ImGuiCol_TabSelected] = {0.22f, 0.31f, 0.45f, 1.0f};
    c[ImGuiCol_TabDimmedSelected] = {0.18f, 0.22f, 0.28f, 1.0f};
    c[ImGuiCol_DockingPreview] = {0.30f, 0.55f, 0.90f, 0.6f};
    kAccentColor = {0.45f, 0.75f, 1.0f, 1.0f};
    kDimColor = {0.6f, 0.62f, 0.66f, 1.0f};
    kWarningColor = {1.0f, 0.78f, 0.35f, 1.0f};
    kErrorColor = {1.0f, 0.42f, 0.42f, 1.0f};
    kPrefabColor = {0.78f, 0.62f, 1.0f, 1.0f};
    kPlayColor = {1.0f, 0.6f, 0.2f, 1.0f};
    kGoodColor = {0.45f, 0.85f, 0.5f, 1.0f};
    g_heading = rgb(0xe8ecf4);
    g_code = rgb(0xe8c38a);
    g_codeColors = {u32(0x1b1d23), u32(0x181a1f), u32(0x5b6170), u32(0xc8ccd6), u32(0x252a33),
                    u32(0x2c5290, 0.65f), u32(0xe8c38a, 0.30f), u32(0x6eaaff, 0.45f), u32(0xebf0f8),
                    u32(0xff6b6b, 0.15f), u32(0xd8dee9), u32(0xc586c0), u32(0x569cd6), u32(0x4ec9b0),
                    u32(0xb5cea8), u32(0xce9178), u32(0x6a9955), u32(0xc0c5ce), u32(0xdcdcaa),
                    u32(0x9cdcfe)};
    g_palette = {u32(0x181a20), u32(0x16171b), u32(0x262a34), u32(0x303644), u32(0x3c4250), u32(0x6eaaff),
                 u32(0xebf0f8), u32(0xa0a6b2), u32(0x3c4454), u32(0x2c5290), u32(0x3c68aa), u32(0x787e8a),
                 u32(0x21385f)};
}

void lightTheme(ImVec4* c) {
    ImGui::StyleColorsLight();
    c[ImGuiCol_Text] = rgb(0x1f2333);
    c[ImGuiCol_TextDisabled] = rgb(0x8a8fa3);
    c[ImGuiCol_WindowBg] = rgb(0xf4f5fa);
    c[ImGuiCol_ChildBg] = rgb(0xf9fafd);
    c[ImGuiCol_PopupBg] = rgb(0xffffff, 0.99f);
    c[ImGuiCol_Border] = rgb(0xd5d9e6);
    c[ImGuiCol_MenuBarBg] = rgb(0xe9ecf4);
    c[ImGuiCol_TitleBg] = rgb(0xe3e7f1);
    c[ImGuiCol_TitleBgActive] = rgb(0xd7def0);
    c[ImGuiCol_FrameBg] = rgb(0xe4e8f2);
    c[ImGuiCol_FrameBgHovered] = rgb(0xd6ddf0);
    c[ImGuiCol_FrameBgActive] = rgb(0xc6d2f0);
    c[ImGuiCol_Header] = rgb(0xc4d4f7);
    c[ImGuiCol_HeaderHovered] = rgb(0xb2c7f5);
    c[ImGuiCol_HeaderActive] = rgb(0x9bb6f2);
    c[ImGuiCol_Button] = rgb(0xdfe4f0);
    c[ImGuiCol_ButtonHovered] = rgb(0xb8cbf5);
    c[ImGuiCol_ButtonActive] = rgb(0x9bb6f2);
    c[ImGuiCol_CheckMark] = rgb(0x2a8a4a);
    c[ImGuiCol_Tab] = rgb(0xe3e7f1);
    c[ImGuiCol_TabHovered] = rgb(0xb8cbf5);
    c[ImGuiCol_TabSelected] = rgb(0xf9fafd);
    c[ImGuiCol_TabSelectedOverline] = rgb(0x2f6fe0);
    c[ImGuiCol_TabDimmed] = rgb(0xe3e7f1);
    c[ImGuiCol_TabDimmedSelected] = rgb(0xeef1f8);
    c[ImGuiCol_DockingPreview] = rgb(0x2f6fe0, 0.4f);
    c[ImGuiCol_DockingEmptyBg] = rgb(0xdfe3ec);
    c[ImGuiCol_TableHeaderBg] = rgb(0xe3e8f4);
    kAccentColor = rgb(0x2f6fe0);
    kDimColor = rgb(0x6b7186);
    kWarningColor = rgb(0xb06d00);
    kErrorColor = rgb(0xc8323f);
    kPrefabColor = rgb(0x7a3fc4);
    kPlayColor = rgb(0xd0600a);
    kGoodColor = rgb(0x22803e);
    g_heading = rgb(0x9a3d12);
    g_code = rgb(0xa4430e);
    g_codeColors = {u32(0xffffff), u32(0xf4f5fa), u32(0xa1a6b6), u32(0x1f2333), u32(0xeef2fb),
                    u32(0xb9cdf6, 0.85f), u32(0xffd866, 0.55f), u32(0x2f6fe0, 0.35f), u32(0x1f2333),
                    u32(0xc8323f, 0.10f), u32(0x1f2333), u32(0xaf00db), u32(0x0000ff), u32(0x267f99),
                    u32(0x098658), u32(0xa31515), u32(0x3f7f3f), u32(0x4b5063), u32(0x795e26),
                    u32(0x001080)};
    g_palette = {u32(0xe7eaf3), u32(0xe2e6f0), u32(0xffffff), u32(0xeef3ff), u32(0xd3d8e5), u32(0x2f6fe0),
                 u32(0x1f2333), u32(0x6b7186), u32(0xd9e1f4), u32(0xb9cdf6), u32(0xa6c0f4), u32(0xa1a6b6),
                 u32(0xdbe6ff)};
}

} // namespace

std::string_view themeName(Theme theme) {
    switch (theme) {
        case Theme::Pixel: return "pixel";
        case Theme::Dark: return "dark";
        case Theme::Light: return "light";
    }
    return "pixel";
}

std::string_view themeLabel(Theme theme) {
    switch (theme) {
        case Theme::Pixel: return "Pixel";
        case Theme::Dark: return "Dark";
        case Theme::Light: return "Light";
    }
    return "Pixel";
}

std::optional<Theme> themeFromName(std::string_view name) {
    for (const Theme t : {Theme::Pixel, Theme::Dark, Theme::Light}) {
        if (themeName(t) == name) return t;
    }
    return std::nullopt;
}

void applyTheme(Theme theme, float scale) {
    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle();
    baseStyle(style);
    switch (theme) {
        case Theme::Pixel: pixelTheme(style.Colors); break;
        case Theme::Dark: darkTheme(style.Colors); break;
        case Theme::Light: lightTheme(style.Colors); break;
    }
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    g_theme = theme;
}

Theme currentTheme() { return g_theme; }
const Palette& palette() { return g_palette; }
const CodeColors& codeColors() { return g_codeColors; }
ImVec4 accentColor() { return kAccentColor; }
ImVec4 headingColor() { return g_heading; }
ImVec4 codeColor() { return g_code; }

ImVec4 categoryColor(std::string_view category) {
    // The usual ones keep their colour; others get one from their name.
    constexpr std::pair<std::string_view, std::size_t> kKnown[] = {
        {"Characters", 0}, {"Ground", 1},      {"Items", 2},     {"Hazards", 3},   {"Enemies", 6},
        {"Platforms", 5},  {"Goals", 4},       {"Effects", 7},   {"Decoration", 1}, {"UI", 4},
        {"Rendering", 0},  {"Physics", 6},     {"Gameplay", 2},  {"Audio", 4},     {"Scripting", 1},
        {"Animation", 7},  {"Lighting", 2},    {"Camera", 5},    {"Text", 0},      {"Game UI", 4},
    };
    std::size_t index = 0;
    bool found = false;
    for (const auto& [name, i] : kKnown) {
        if (name == category) {
            index = i;
            found = true;
            break;
        }
    }
    if (!found) {
        unsigned hash = 2166136261u;
        for (const char ch : category) hash = (hash ^ static_cast<unsigned char>(ch)) * 16777619u;
        index = hash % kCategoryDark.size();
    }
    const bool light = g_theme == Theme::Light;
    return rgb(light ? kCategoryLight[index] : kCategoryDark[index], light ? 1.0f : 0.8f);
}

} // namespace px::studio::ui
