#include "UiHelpers.hpp"

#include "StudioApp.hpp"
#include "Theme.hpp"

#include "px/scene/Colliders.hpp"
#include "px/scene/Components.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>

namespace px::studio::ui {

namespace {

Explanation g_hovered;   // what the mouse was over last (kept until it is over another)
int g_hoveredFrame = -1;

void remember(std::string_view title, std::string_view text, std::string_view shortcut) {
    if (g_hoveredFrame == ImGui::GetFrameCount() && !g_hovered.title.empty() && title.empty()) return;
    g_hovered.title.assign(title);
    g_hovered.text.assign(text);
    g_hovered.shortcut.assign(shortcut);
    g_hoveredFrame = ImGui::GetFrameCount();
}

} // namespace

void tooltip(std::string_view text) {
    if (text.empty() || !ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) return;
    remember({}, text, {});
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled)) return;
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
    ImGui::TextUnformatted(text.data(), text.data() + text.size());
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

void explain(std::string_view title, std::string_view text, std::string_view shortcut) {
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) return;
    remember(title, text, shortcut);
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled)) return;
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
    if (!title.empty()) {
        ImGui::TextColored(kAccentColor, "%.*s", static_cast<int>(title.size()), title.data());
        if (!shortcut.empty()) {
            ImGui::SameLine();
            ImGui::TextColored(kDimColor, "(%.*s)", static_cast<int>(shortcut.size()), shortcut.data());
        }
    }
    if (!text.empty()) ImGui::TextUnformatted(text.data(), text.data() + text.size());
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

const Explanation& hoveredExplanation() { return g_hovered; }

void drawHelpMark(ImDrawList* dl, ImVec2 a, ImVec2 b, bool hovered) {
    const ImVec2 c{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
    const float r = std::min(b.x - a.x, b.y - a.y) * 0.5f;
    dl->AddCircleFilled(c, r, hovered ? IM_COL32(90, 160, 255, 255) : IM_COL32(60, 100, 170, 230));
    const float size = r * 1.5f;
    const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, "?");
    dl->AddText(ImGui::GetFont(), size, {c.x - ts.x * 0.5f, c.y - ts.y * 0.5f}, IM_COL32_WHITE, "?");
}

bool helpButton(const char* id, float diameter) {
    const float d = diameter > 0.0f ? diameter : ImGui::GetFrameHeight();
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id, {d, d});
    const bool hovered = ImGui::IsItemHovered();
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const float inset = d * 0.12f;
    drawHelpMark(ImGui::GetWindowDrawList(), {a.x + inset, a.y + inset}, {a.x + d - inset, a.y + d - inset}, hovered);
    tooltip("What is this? Click for an explanation.");
    return clicked;
}

bool helpCard(const char* id, std::string_view title, std::string_view text, std::string_view more) {
    ImGui::SetNextWindowSizeConstraints({ImGui::GetFontSize() * 14.0f, 0.0f}, {ImGui::GetFontSize() * 24.0f, FLT_MAX});
    if (!ImGui::BeginPopup(id)) return false;
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 23.0f);
    ImGui::TextColored(kAccentColor, "%.*s", static_cast<int>(title.size()), title.data());
    ImGui::Separator();
    ImGui::TextUnformatted(text.data(), text.data() + text.size());
    ImGui::PopTextWrapPos();
    bool clicked = false;
    if (!more.empty()) {
        ImGui::Spacing();
        clicked = ImGui::SmallButton(std::string(more).c_str());
        if (clicked) ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
    return clicked;
}

bool explanationIsFresh() { return g_hoveredFrame >= ImGui::GetFrameCount() - 1; }

void clearExplanation() {
    g_hovered = {};
    g_hoveredFrame = -1;
}

std::string fitText(std::string text, float width) {
    if (ImGui::CalcTextSize(text.c_str()).x <= width) return text;
    while (!text.empty()) {
        // Drop one whole UTF-8 character: continuation bytes, then its first byte.
        unsigned char removed = 0;
        do {
            removed = static_cast<unsigned char>(text.back());
            text.pop_back();
        } while (!text.empty() && (removed & 0xC0u) == 0x80u);
        if (ImGui::CalcTextSize((text + "..").c_str()).x <= width) break;
    }
    return text + "..";
}

bool coloredHeader(const char* label, std::string_view category, bool* keep, ImGuiTreeNodeFlags flags) {
    const ImVec4 c = categoryColor(category);
    ImGui::PushStyleColor(ImGuiCol_Header, c);
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, {std::min(1.0f, c.x * 1.18f + 0.04f), std::min(1.0f, c.y * 1.18f + 0.04f),
                                                   std::min(1.0f, c.z * 1.18f + 0.04f), 1.0f});
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, {c.x, c.y, c.z, 1.0f});
    const bool open = ImGui::CollapsingHeader(label, keep, flags);
    ImGui::PopStyleColor(3);
    return open;
}

void helpMarker(std::string_view text) {
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    tooltip(text);
}

bool iconButton(const char* label, const char* tooltipText, bool enabled) {
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ImGui::Button(label);
    ImGui::EndDisabled();
    if (tooltipText != nullptr) tooltip(tooltipText);
    return pressed;
}

ImVec4 toImVec4(Color c) {
    return {static_cast<float>(c.r) / 255.0f, static_cast<float>(c.g) / 255.0f, static_cast<float>(c.b) / 255.0f,
            static_cast<float>(c.a) / 255.0f};
}

Color fromImVec4(const ImVec4& v) {
    const auto channel = [](float f) {
        return static_cast<std::uint8_t>(std::clamp(f, 0.0f, 1.0f) * 255.0f + 0.5f);
    };
    return {channel(v.x), channel(v.y), channel(v.z), channel(v.w)};
}

const char* entityIcon(const scene::Scene& scene, scene::Entity e) {
    using namespace scene;
    if (const auto kind = serviceKindOf(scene, e)) return serviceIcon(*kind);
    if (scene.tryGet<ModuleScript>(e) != nullptr) return "module";
    if (scene.tryGet<Team>(e) != nullptr) return "team";
    if (scene.tryGet<Layer>(e) != nullptr) return "layers";
    if (!scene::effectOf(scene, e).empty()) return "effects";
    // The most telling component first.
    if (scene.tryGet<Player>(e) != nullptr) return scene.tryGet<Avatar>(e) != nullptr ? "avatar" : "player";
    if (scene.tryGet<Camera>(e) != nullptr) return "camera";
    if (scene.tryGet<Tilemap>(e) != nullptr) return "tilemap";
    if (scene.tryGet<Lighting>(e) != nullptr) return "moon";
    if (scene.tryGet<Light>(e) != nullptr) return "light";
    if (scene.tryGet<ParticleEmitter>(e) != nullptr) return "particles";
    if (scene.tryGet<Button>(e) != nullptr) return "button";
    if (scene.tryGet<Bar>(e) != nullptr) return "bar";
    if (scene.tryGet<Panel>(e) != nullptr) return "panel";
    if (scene.tryGet<Text>(e) != nullptr) return "text";
    if (scene.tryGet<AudioSource>(e) != nullptr) return "sound";
    if (scene.tryGet<PhysicsBody>(e) != nullptr) return "physics";
    if (scene.tryGet<Sprite>(e) != nullptr) return "sprite";
    if (const ColliderSet colliders = collidersOn(scene, e); !colliders.empty()) {
        return colliders.anySolid() ? "block" : "trigger";
    }
    if (scene.tryGet<Scripts>(e) != nullptr) return "script";
    if (scene.tryGet<Transform>(e) == nullptr) return "folder"; // a group
    return "frame";                                            // an empty entity
}

const char* serviceIcon(scene::ServiceKind kind) {
    switch (kind) {
        case scene::ServiceKind::World: return "world";
        case scene::ServiceKind::Atmosphere: return "atmosphere";
        case scene::ServiceKind::Layers: return "layers";
        case scene::ServiceKind::ScreenEffects: return "effects";
        case scene::ServiceKind::Shared: return "shared";
        case scene::ServiceKind::ServerScripts: return "server";
        case scene::ServiceKind::ServerVault: return "vault";
        case scene::ServiceKind::Audio: return "music";
        case scene::ServiceKind::Teams: return "teams";
        case scene::ServiceKind::Chat: return "chat";
        case scene::ServiceKind::LoadsFirst: return "loading";
        case scene::ServiceKind::PlayerScreen: return "screen";
        case scene::ServiceKind::PlayerSetup: return "setup";
    }
    return "folder";
}

const char* assetIcon(assets::AssetType type) {
    switch (type) {
        case assets::AssetType::Texture: return "sprite";
        case assets::AssetType::Scene: return "scene";
        case assets::AssetType::Script: return "script";
        case assets::AssetType::Prefab: return "prefab";
        case assets::AssetType::Animation: return "animation";
        case assets::AssetType::Tileset: return "tilemap";
        case assets::AssetType::Graph: return "graph";
        case assets::AssetType::Sound: return "sound";
        case assets::AssetType::Font: return "font";
        case assets::AssetType::Shader: return "particles";
    }
    return "frame";
}

ImVec2 snapToPixel(ImVec2 p) {
    const ImVec2 fb = ImGui::GetIO().DisplayFramebufferScale;
    const float sx = fb.x > 0.0f ? fb.x : 1.0f;
    const float sy = fb.y > 0.0f ? fb.y : 1.0f;
    return {std::round(p.x * sx) / sx, std::round(p.y * sy) / sy};
}

void addPixelImage(ImDrawList* dl, ImTextureID texture, ImVec2 a, ImVec2 b, ImVec2 uv0, ImVec2 uv1, ImU32 tint) {
    const ImGuiPlatformIO& io = ImGui::GetPlatformIO();
    const ImVec2 size{b.x - a.x, b.y - a.y};
    a = snapToPixel(a);
    b = snapToPixel({a.x + size.x, a.y + size.y});
    if (io.DrawCallback_SetSamplerNearest != nullptr) dl->AddCallback(io.DrawCallback_SetSamplerNearest, nullptr);
    dl->AddImage(ImTextureRef(texture), a, b, uv0, uv1, tint);
    if (io.DrawCallback_SetSamplerLinear != nullptr) dl->AddCallback(io.DrawCallback_SetSamplerLinear, nullptr);
}

ImTextureID textureId(StudioApp& app, unsigned int handle) {
    return static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(app.renderer().sdlTexture(handle)));
}

void drawTileMarker(ImDrawList* dl, ImVec2 a, ImVec2 b, const project::TileInfo& info, bool showSolid) {
    const ImU32 line = IM_COL32(255, 230, 80, 255);
    const ImU32 shadow = IM_COL32(0, 0, 0, 160);
    const float w = b.x - a.x;
    const float t = std::max(1.5f, w / 12.0f);
    using C = project::TileCollision;
    switch (info.collision) {
        case C::Solid:
            if (showSolid) dl->AddRect(a, b, IM_COL32(255, 120, 90, 160), 0.0f, t);
            break;
        case C::None: {
            const float m = w * 0.3f;
            dl->AddLine({a.x + m, a.y + m}, {b.x - m, b.y - m}, IM_COL32(150, 220, 255, 220), t);
            dl->AddLine({b.x - m, a.y + m}, {a.x + m, b.y - m}, IM_COL32(150, 220, 255, 220), t);
            break;
        }
        case C::OneWay:
            dl->AddRectFilled({a.x, a.y}, {b.x, a.y + t * 1.5f}, shadow);
            dl->AddRectFilled({a.x, a.y}, {b.x, a.y + t}, line);
            dl->AddTriangleFilled({(a.x + b.x) * 0.5f, a.y + w * 0.25f}, {(a.x + b.x) * 0.5f - w * 0.12f, a.y + w * 0.45f},
                                  {(a.x + b.x) * 0.5f + w * 0.12f, a.y + w * 0.45f}, line);
            break;
        case C::SlopeUpRight:
            dl->AddLine({a.x, b.y}, {b.x, a.y}, shadow, t * 1.8f);
            dl->AddLine({a.x, b.y}, {b.x, a.y}, line, t);
            break;
        case C::SlopeUpLeft:
            dl->AddLine({a.x, a.y}, {b.x, b.y}, shadow, t * 1.8f);
            dl->AddLine({a.x, a.y}, {b.x, b.y}, line, t);
            break;
    }
    if (!info.tags.empty()) {
        dl->AddCircleFilled({b.x - w * 0.18f, b.y - w * 0.18f}, std::max(2.0f, w * 0.1f), IM_COL32(120, 255, 160, 255));
    }
}

bool textureImage(StudioApp& app, assets::AssetId texture, ImVec2 size, Rect source, const char* id) {
    return textureImage(app, app.textures(), texture, size, source, id);
}

bool textureImage(StudioApp& app, render::TextureCache* cache, assets::AssetId texture, ImVec2 size, Rect source,
                  const char* id) {
    const auto reserve = [&] {
        if (id != nullptr) return ImGui::InvisibleButton(id, size);
        ImGui::Dummy(size);
        return false;
    };
    if (cache == nullptr || texture.isNil()) return reserve();
    const render::TextureHandle handle = cache->get(texture);
    const Vec2i texSize = app.renderer().textureSize(handle);
    if (texSize.x <= 0 || texSize.y <= 0) return reserve();
    const Rect src = source.empty() ? Rect{0, 0, static_cast<float>(texSize.x), static_cast<float>(texSize.y)} : source;
    // Whole screen pixels per image pixel when it is enlarged, so pixel art stays even.
    const float fb = std::max(1.0f, ImGui::GetIO().DisplayFramebufferScale.x);
    float scale = std::min(size.x / src.w, size.y / src.h);
    if (scale * fb >= 1.0f) scale = std::floor(scale * fb) / fb;
    const ImVec2 drawn{src.w * scale, src.h * scale};
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const bool pressed = reserve(); // reserves the space and is the hover/drag target
    const ImVec2 p0{origin.x + (size.x - drawn.x) * 0.5f, origin.y + (size.y - drawn.y) * 0.5f};
    const ImVec2 uv0{src.x / static_cast<float>(texSize.x), src.y / static_cast<float>(texSize.y)};
    const ImVec2 uv1{(src.x + src.w) / static_cast<float>(texSize.x), (src.y + src.h) / static_cast<float>(texSize.y)};
    addPixelImage(ImGui::GetWindowDrawList(), textureId(app, handle), p0, {p0.x + drawn.x, p0.y + drawn.y}, uv0, uv1);
    return pressed;
}

} // namespace px::studio::ui
