#pragma once

#include "CodeEditorView.hpp"
#include "UiHelpers.hpp"

#include "px/assets/AssetId.hpp"
#include "px/assets/Image.hpp"
#include "px/assets/NormalMaps.hpp"
#include "px/core/Guid.hpp"
#include "px/editor/Picking.hpp"
#include "px/project/Animation.hpp"
#include "px/project/Budgets.hpp"
#include "px/project/Project.hpp"
#include "px/project/Tileset.hpp"
#include "px/render/Camera2D.hpp"
#include "px/render/Particles.hpp"
#include "px/render/Renderer2D.hpp"
#include "px/render/SceneRenderer.hpp"
#include "px/scene/ComponentInfo.hpp"
#include "px/scripting/Graph.hpp"
#include "px/shading/Shader.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <vector>

// Studio's panels. Each draws one window with Dear ImGui and talks to the
// editor model through StudioApp; UI-only state lives here.
#include "px/online/PlatformClient.hpp"

namespace px::studio {

class StudioApp;

// Window titles (also their ImGui ids, used to build the layouts). The
// names follow what many creators know from other UGC tools: the entity
// tree is the Explorer (HierarchyPanel), the selected entity's components
// are its Properties (InspectorPanel), and the log is the Output
// (ConsolePanel).
inline constexpr const char* kExplorerWindow = "Explorer";
inline constexpr const char* kPropertiesWindow = "Properties";
inline constexpr const char* kSceneWindow = "Scene";
inline constexpr const char* kAssetsWindow = "Assets";
inline constexpr const char* kOutputWindow = "Output";
inline constexpr const char* kToolboxWindow = "Toolbox";
inline constexpr const char* kHelpWindow = "Help";
inline constexpr const char* kGuideWindow = "Guide";

class HierarchyPanel {
public:
    void draw(StudioApp& app);
    // The menu of an entity (right-click in the Explorer or the Scene view).
    void drawEntityMenu(StudioApp& app, scene::Entity entity);
    // Order (Bring Forward...) and Move to Layer, for what draws something (docs/layers.md#draw-order).
    void drawOrderMenus(StudioApp& app, scene::Entity entity);
    // Asks for the name of a new script or module script under `parent`.
    void askScriptName(scene::Entity parent, bool module, const scene::Scene& scene);
    // Opens the tree down to the entity (its service and groups) on the next frame.
    void reveal(const scene::Scene& scene, scene::Entity entity);
    // Closes the entity's tree node on the next frame.
    void collapse(const scene::Scene& scene, scene::Entity entity);

private:
    void drawServiceMenu(StudioApp& app, scene::Entity service, scene::ServiceKind kind);
    void drawCreateItems(StudioApp& app, scene::Entity parent, scene::ServiceKind where);
    void drawDialogs(StudioApp& app);

public:
    // The screen effects that can be added (Screen Effects' Create menu, Properties' buttons).
    static void drawEffectItems(StudioApp& app);

private:
    std::string m_filter;
    Guid m_renaming;
    std::string m_renameText;
    bool m_focusRename = false;
    std::set<Guid> m_reveal;   // tree nodes to open
    std::set<Guid> m_collapse; // tree nodes to close
    // The "New Script" dialog.
    bool m_openNewScript = false;
    bool m_newScriptModule = false;
    Guid m_newScriptParent;
    std::string m_newScriptName;
};

class InspectorPanel {
public:
    void draw(StudioApp& app);

private:
    void drawEntity(StudioApp& app, scene::Scene& scene, scene::Entity entity);
    void drawSceneSettings(StudioApp& app, scene::Scene& scene);
    void drawChatSettings(StudioApp& app);
    void drawService(StudioApp& app, scene::Scene& scene, scene::Entity entity, scene::ServiceKind kind);
    void drawComponent(StudioApp& app, scene::Scene& scene, scene::Entity entity, const scene::ComponentInfo& info);
    bool drawField(StudioApp& app, scene::Scene& scene, const scene::ComponentInfo& info, const scene::FieldInfo& field,
                   void* component, bool readOnly);
    void drawTilemapTools(StudioApp& app, scene::Scene& scene, scene::Entity entity);
    // Rich text (docs/text.md#rich-text): buttons that put tags around the
    // selected words of a Text, pictures to put in it, and warnings.
    void drawRichTextTools(StudioApp& app, scene::Scene& scene, scene::Entity entity, scene::Text& text);
    // A Sprite's or ScreenShader's settings for its shader's params ("Sprite" or "Effect" in undo names).
    void drawShaderParams(StudioApp& app, const scene::FieldInfo& f, assets::AssetId shader,
                          std::vector<std::string>& params, const char* what);
    void drawScripts(StudioApp& app, scene::Scene& scene, scene::Entity entity);
    void drawAddComponent(StudioApp& app, scene::Entity entity);
    void previewAnimator(StudioApp& app, scene::Scene& scene, scene::Entity entity);

    ui::EditSession m_edit;
    scene::Entity m_entity; // the entity whose component is being drawn
    std::string m_newTag;
    int m_resizeWidth = 0;
    int m_resizeHeight = 0;
    Guid m_resizeFor;
    // What was selected in a Text's text box while it was being typed in
    // (bytes), for the rich text buttons, and the entity it belongs to.
    Guid m_textSelectionFor;
    std::size_t m_textSelectionStart = 0;
    std::size_t m_textSelectionEnd = 0;
    ImVec4 m_richColor{1.0f, 0.8f, 0.3f, 1.0f}; // the rich text buttons' "other colour"
    int m_richTile = 0;                         // and the tile of a tileset to put in
};

class ViewportPanel {
public:
    void draw(StudioApp& app);
    // Centres the editor camera on the selection (or the scene).
    void frameSelection(StudioApp& app);
    void resetCamera() { m_cameraReady = false; }
    [[nodiscard]] Vec2 viewCenter() const { return m_camera.center; }
    // Previewing the running game on a phone, tablet or computer screen
    // (docs/studio.md#phone-and-tablet-previews): an id from render::deviceScreens(), or empty for the
    // game window. Returns false for an unknown id.
    bool previewDevice(std::string_view id);
    // What the last preview showed: the game's screen, its scale on the
    // device, the player's text factor and the screen items' scale.
    struct PreviewInfo {
        Vec2i screen{};
        float scale = 1.0f;
        float uiFactor = 1.0f;
        float itemScale = 1.0f;
        bool sideways = true;
        float drawScale = 1.0f; // the game's pixels drawn this many times larger (smooth movement)
        float worldZoom = 1.0f; // the game's world zoom for that kind of screen (docs/cameras.md#phones)
    };
    [[nodiscard]] const PreviewInfo& preview() const { return m_preview; }
    // What the scene view drew last (screen effects worked out, sprites, ...).
    [[nodiscard]] const render::SceneRenderStats& sceneStats() const { return m_sceneStats; }

private:
    void drawToolbar(StudioApp& app);
    void drawSceneView(StudioApp& app, ImVec2 size);
    void drawGameView(StudioApp& app, ImVec2 size);
    void drawOverlays(StudioApp& app, scene::Scene& scene, ImVec2 origin, ImVec2 size);
    void handleInput(StudioApp& app, scene::Scene& scene, ImVec2 origin, ImVec2 size);
    void handleDrop(StudioApp& app, ImVec2 origin);
    [[nodiscard]] Vec2 screenToWorld(ImVec2 screen, ImVec2 origin) const;
    [[nodiscard]] ImVec2 worldToScreen(Vec2 world, ImVec2 origin) const;
    // How the editor's view shows layers now: the hidden and locked ones, and
    // each layer's own view with the Parallax preview on (docs/layers.md#in-studio).
    [[nodiscard]] editor::LayerViews layerViews(StudioApp& app, const scene::Scene& scene) const;
    void ensureTarget(StudioApp& app, Vec2i size, render::TextureHandle& target, Vec2i& current);

    render::Camera2D m_camera;   // editor camera (framebuffer pixels)
    float m_dpi = 1.0f;          // framebuffer pixels per ImGui pixel
    bool m_cameraReady = false;
    int m_initFrames = 0;
    render::ParticleSystem m_sceneParticles; // what the editor's view shows
    render::ParticleSystem m_gameParticles;  // what the game view shows
    double m_effectsTime = 0.0;
    std::optional<Vec2> m_gamePointer; // the mouse over the game view, in game pixels
    int m_device = 0;        // 0: the game window; else 1 + an index into render::deviceScreens()
    bool m_upright = false;  // a game held either way: previewed upright
    PreviewInfo m_preview;
    render::SceneRenderStats m_sceneStats;
    void drawDeviceChoice(StudioApp& app);
    render::TextureHandle m_sceneTarget = render::kNoTexture;
    Vec2i m_sceneTargetSize{};
    render::TextureHandle m_gameTarget = render::kNoTexture;
    Vec2i m_gameTargetSize{};

    enum class Drag { None, Move, Pan, Marquee, Paint, TileRect };
    Drag m_drag = Drag::None;
    bool m_rightClick = false; // the pan started with the right button
    // The right-click menu: what was under the mouse, and where.
    void openContextMenu(StudioApp& app, scene::Scene& scene, Vec2 world);
    void drawContextMenu(StudioApp& app);
    Guid m_menuEntity;
    Vec2 m_menuWorld{};
    Vec2 m_dragStartWorld{};
    Vec2 m_dragApplied{};       // offset already applied during a move
    ImVec2 m_dragStartScreen{};
    int m_lastPaintX = 0;
    int m_lastPaintY = 0;
    int m_rectStartX = 0; // TileRect: the cell where the drag began
    int m_rectStartY = 0;
    bool m_painted = false;
    Vec2 m_lastClickWorld{};
    std::size_t m_clickCycle = 0;
    bool m_hovered = false;
};

// Ready-made objects, images and behaviours from the starter library.
// Click to add one in the middle of the view; drag into the Scene view to
// place it; drag a behaviour onto an entity to attach it.
class ToolboxPanel {
public:
    void draw(StudioApp& app);
    // Shows only one category of objects ("Enemies"); empty: all of them.
    void showCategory(std::string category) { m_category = std::move(category); m_filter.clear(); }
    // Shows what matches; allTypes: also what suits another kind of game.
    void search(std::string text, bool allTypes) {
        m_category.clear();
        m_filter = std::move(text);
        m_allTypes = allTypes;
    }

private:
    std::string m_filter;
    std::string m_category;
    bool m_allTypes = false;
};

class AssetsPanel {
public:
    void draw(StudioApp& app);

private:
    void drawAssetMenu(StudioApp& app, const assets::AssetEntry& entry);
    std::string m_filter;
    int m_typeFilter = 0; // 0 all, 1 textures, 2 scripts, 3 scenes
    assets::AssetId m_renaming;
    std::string m_renameText;
    assets::AssetId m_deleting;
    assets::AssetId m_showUses;
    std::string m_newScriptName = "New Behaviour";
    std::string m_newSceneName = "New Scene";
    std::string m_newAnimationName = "Walk";
    assets::AssetId m_newAnimationImage;
    int m_newAnimationCell[2] = {16, 16};
    bool m_openNewAnimation = false;
    std::string m_newGraphName = "My Visual Script";
    bool m_openNewGraph = false;
    std::string m_newShaderName = "Glow";
    bool m_openNewShader = false;
    std::string m_importPath;
    bool m_openNewScript = false;
    bool m_openNewScene = false;
};

class ConsolePanel {
public:
    void draw(StudioApp& app);

private:
    std::string m_say; // Say in chat, while playing
    std::string m_filter;
    bool m_showInfo = true;
    bool m_showWarnings = true;
    bool m_showErrors = true;
    bool m_autoScroll = true;
    std::uint64_t m_seenRevision = 0;
};

class ScriptEditorPanel {
public:
    void draw(StudioApp& app);
    void open(StudioApp& app, assets::AssetId script, int line);
    [[nodiscard]] bool hasOpenScripts() const { return !m_open.empty(); }
    // ImGui window ids of the open scripts ("###script-<id>"), so a layout
    // reset can dock them next to the Scene view again.
    [[nodiscard]] std::vector<std::string> windowIds() const;
    // The editor of an open script (nullptr when it is not open).
    [[nodiscard]] CodeEditorView* editor(assets::AssetId script);

private:
    struct OpenScript {
        assets::AssetId id;
        std::string text; // as last given to the project
        std::unique_ptr<CodeEditorView> view;
        bool focus = false;
        std::string runtimeError;   // the last error about this script while playing
        std::string dismissedError; // an error the script has been edited since
        std::uint64_t seenLog = 0;
    };
    std::vector<OpenScript> m_open;
    bool m_showApi = true;
};

// One param of a shader (docs/shaders.md#params) as a widget: a slider for a
// param "from A to B", a colour picker for a colour, numbers otherwise.
// Returns true when it changed `values` (the param's numbers).
bool shaderParamWidget(const shading::Param& param, std::array<float, 4>& values);
// The numbers a sprite's settings give a param (its starting value when unset).
[[nodiscard]] std::array<float, 4> shaderParamValue(const shading::Param& param,
                                                    const std::vector<std::string>& settings);

// Edits one shader (docs/shaders.md#in-studio): its text, with problems
// marked on their lines, the words of the language to pick from, and a live
// preview: the shader on a picture next to the picture as it is, its params
// Guesses a normal map for a picture (docs/lighting.md#normal-maps): sliders
// for its shape, the map and the picture lit by a light that follows the
// mouse, and Make, which saves it next to the picture and gives it to the
// selected sprite or tilemap.
class NormalMapPanel {
public:
    void draw(StudioApp& app);
    // `target`: a sprite or tilemap to give the map to (may be null).
    void open(StudioApp& app, assets::AssetId picture, scene::Entity target);
    void close(StudioApp& app);
    [[nodiscard]] bool isOpen() const { return m_open; }
    [[nodiscard]] static const char* windowId() { return "Normal Map###normal-map"; }
    // Makes it now (the smoke test); returns the normal map, nil when it could not.
    assets::AssetId make(StudioApp& app);
    [[nodiscard]] assets::NormalMapSettings& settings() { return m_settings; }
    [[nodiscard]] bool previewReady() const { return !m_normals.pixels.empty() && m_mapTexture != 0; }
    [[nodiscard]] const assets::Image& preview() const { return m_normals; }

private:
    void refresh(StudioApp& app);
    void freeTextures(StudioApp& app);

    bool m_open = false;
    assets::AssetId m_picture;
    assets::AssetId m_made; // the normal map made for it, made again with new settings
    scene::Entity m_target{};
    assets::NormalMapSettings m_settings;
    assets::Image m_image; // the picture's pixels
    assets::Image m_normals;
    bool m_stale = true;
    Vec2 m_light{0.2f, 0.2f}; // where the preview's light is, 0 to 1
    float m_lightHeight = 0.5f;
    Vec2 m_litFor{-1.0f, -1.0f};
    unsigned int m_mapTexture = 0;
    unsigned int m_litTexture = 0;
    std::string m_error;
};

// as sliders. Sprites that use the shader change in the Scene view as you
// type (the last version that works). Unsaved text is kept like a script's.
class ShaderEditorPanel {
public:
    void draw(StudioApp& app);
    void open(StudioApp& app, assets::AssetId shader);
    // Unsaved text stays in the project (and in the scene); `quiet` when the project closes.
    void close(StudioApp& app, bool quiet = false);
    [[nodiscard]] bool isOpen() const { return m_open; }
    [[nodiscard]] assets::AssetId shader() const { return m_id; }
    [[nodiscard]] static const char* windowId() { return "###shader-editor"; }
    [[nodiscard]] CodeEditorView* editor() { return m_view.get(); }
    // What compiling the text found (the smoke test reads it).
    [[nodiscard]] const shading::CompileResult& compiled() const { return m_compiled; }
    // The preview: the picture shown, and its pixels as the renderer drew them (RGBA).
    [[nodiscard]] assets::AssetId previewPicture() const { return m_picture; }
    [[nodiscard]] std::vector<std::uint8_t> previewPixels(StudioApp& app, Vec2i& size);
    void setPreviewSetting(std::string_view name, std::span<const float> values);

private:
    void drawPreview(StudioApp& app);
    void drawLanguage(StudioApp& app, float height);
    void pickPicture(StudioApp& app);
    void textChanged(StudioApp& app);

    assets::AssetId m_id;
    std::unique_ptr<CodeEditorView> m_view;
    std::string m_text; // as last given to the project
    shading::CompileResult m_compiled;
    bool m_open = false;
    bool m_focus = false;
    bool m_showLanguage = true;
    std::string m_languageFilter;
    std::uint64_t m_frame = 0;
    // The preview.
    assets::AssetId m_picture;
    Rect m_frameRect;                    // the part of the picture (a sprite sheet's frame); empty = all
    std::vector<std::string> m_settings; // the preview's param settings ("name=value")
    double m_time = 0.0;
    bool m_timeRuns = true;
    render::TextureHandle m_target = render::kNoTexture;
    Vec2i m_targetSize{};
};

// Edits one animation clip: frames picked from a sprite sheet on a grid,
// their order, speed and looping, with a live preview. Saves as it goes.
class AnimationEditorPanel {
public:
    void draw(StudioApp& app);
    void open(StudioApp& app, assets::AssetId clip);
    void close();
    [[nodiscard]] bool isOpen() const { return m_open; }
    [[nodiscard]] assets::AssetId clip() const { return m_id; }
    [[nodiscard]] static const char* windowId() { return "###animation-editor"; }

private:
    void drawContents(StudioApp& app);
    void changed();

    assets::AssetId m_id;
    project::AnimationClip m_clip;
    int m_selected = -1;
    bool m_open = false;
    bool m_focus = false;
    bool m_pendingSave = false;
    double m_previewStart = 0.0;
};

// Edits what the tiles of a tileset image are: collision (solid, none,
// one-way, slopes) and tags, tile by tile. Saves as it goes.
class TilesetEditorPanel {
public:
    void draw(StudioApp& app);
    void open(StudioApp& app, assets::AssetId tileset);
    void close();
    [[nodiscard]] bool isOpen() const { return m_open; }
    [[nodiscard]] static const char* windowId() { return "###tileset-editor"; }

private:
    void drawContents(StudioApp& app);

    assets::AssetId m_id;
    project::Tileset m_tileset;
    std::vector<int> m_selected; // tile indices
    std::string m_newTag;
    bool m_open = false;
    bool m_focus = false;
    bool m_pendingSave = false;
};

// Edits a visual script: nodes on a canvas connected pin to pin, the
// selected node's values, the graph's properties; shows problems and the
// Luau it compiles to. Saves as it goes; has its own undo.
class GraphEditorPanel {
public:
    void draw(StudioApp& app);
    void open(StudioApp& app, assets::AssetId graph);
    void close();
    [[nodiscard]] static const char* windowId() { return "###graph-editor"; }

private:
    struct Layout;
    enum class Drag { None, Pan, Nodes, Link, Box };

    void drawContents(StudioApp& app);
    void drawCanvas(StudioApp& app);
    void drawSidePanel(StudioApp& app);
    void drawAddMenu(StudioApp& app);
    void addNode(StudioApp& app, const scripting::NodeTypeInfo& type);
    void connect(StudioApp& app, const std::string& fromNode, const std::string& fromPin, const std::string& toNode,
                 const std::string& toPin);
    void deleteSelected();
    void duplicateSelected();
    void beginChange(); // records an undo step before a change
    void changed();     // marks for saving and recompiling
    void undo();
    void redo();
    [[nodiscard]] Layout layout(const scripting::GraphNode& node) const;
    [[nodiscard]] ImVec2 toScreen(ImVec2 graph) const;
    [[nodiscard]] ImVec2 toGraph(ImVec2 screen) const;
    [[nodiscard]] ImVec2 pinPosition(const scripting::GraphNode& node, const std::string& pin, bool output) const;

    assets::AssetId m_id;
    scripting::Graph m_graph;
    scripting::CompiledGraph m_compiled;
    std::vector<scripting::Graph> m_undo;
    std::vector<scripting::Graph> m_redo;
    std::vector<std::string> m_selected; // node ids
    ImVec2 m_origin{};      // screen position of the canvas
    ImVec2 m_pan{};         // graph offset
    float m_zoom = 1.0f;
    Drag m_drag = Drag::None;
    ImVec2 m_dragStart{};   // graph space
    bool m_dragMoved = false;
    float m_panMoved = 0.0f;
    std::string m_linkNode; // the pin a link is being dragged from
    std::string m_linkPin;
    bool m_linkFromOutput = true;
    ImVec2 m_addAt{};       // where the add menu puts the node (graph space)
    std::optional<std::tuple<std::string, std::string, bool>> m_addFrom; // node, pin, is output
    std::string m_search;
    bool m_openAdd = false;
    bool m_focusSearch = false;
    bool m_open = false;
    bool m_focus = false;
    bool m_pendingSave = false;
    bool m_recompile = true;
    bool m_showCode = false;
    bool m_editing = false; // a value field is being typed in (one undo step)
};

// Log in, publish, your games, browse and play, moderation (PlatformPanel.cpp).
class PlatformPanel {
public:
    // What the game's camera shows in the open scene, as a PNG (the catalog
    // picture Publish sends). Empty if there is nothing to show.
    [[nodiscard]] static std::vector<std::uint8_t> capturePicture(StudioApp& app);
    PlatformPanel();
    ~PlatformPanel();
    PlatformPanel(const PlatformPanel&) = delete;
    PlatformPanel& operator=(const PlatformPanel&) = delete;
    void draw(StudioApp& app);
    void open() {
        m_open = true;
        m_focus = true;
    }
    [[nodiscard]] bool isOpen() const { return m_open; }
    // Opens on the Account tab (the profile button), or the login when logged out.
    void openAccount() {
        open();
        m_showAccount = true;
    }
    // For Studio's profile button: the account's name (empty when logged out;
    // the saved name until the website confirms it), and a count that changes
    // whenever the account or its avatar does.
    [[nodiscard]] std::string accountName() const { return m_me ? m_me->username : (m_token.empty() ? "" : m_user); }
    [[nodiscard]] int accountChanges() const { return m_accountChanges; }

private:
    // Work runs on a worker thread and returns what to change in the panel
    // (applied on the UI thread).
    using Apply = std::function<void(PlatformPanel&, StudioApp&)>;
    using Work = std::function<Apply(online::PlatformClient&)>;
    void run(std::string what, Work work);
    void pollJob(StudioApp& app);
    [[nodiscard]] bool busy() const { return m_job.valid(); }
    [[nodiscard]] online::PlatformClient client() const;
    void fetchAvatar();
    void loggedIn(const online::AuthResult& auth);
    void drawLogin();
    void drawPublishAs();
    void groupCombo(const char* label, std::int64_t& group);
    void drawPublish(StudioApp& app);
    void drawMyGames(StudioApp& app);
    void refreshMine();
    void drawBrowse(StudioApp& app);
    void drawModeration();
    void drawReportPopup();
    void drawGameRow(StudioApp& app, const online::GameInfo& game, bool mine);
    void launchPlayer(StudioApp& app, std::int64_t gameId);
    void loadLink(StudioApp& app);
    void saveLink();

    bool m_open = false;
    bool m_focus = false;
    bool m_showAccount = false;
    int m_accountChanges = 0;
    std::string m_url = "http://127.0.0.1:8730";
    std::string m_user;
    std::string m_password;
    std::string m_token;
    bool m_checkSaved = false;
    std::optional<online::UserInfo> m_me;
    std::future<Apply> m_job;
    std::string m_jobText;
    std::string m_error;
    std::string m_status;
    // Publish
    std::filesystem::path m_linkedProject;
    std::int64_t m_linkedGame = 0; // <project>/.px/publish.json
    std::string m_title;
    std::string m_description;
    std::string m_notes;
    int m_visibility = 0;
    bool m_sendPicture = true;
    // Groups you may make games for (ADR 0078): "Publish as" offers them.
    std::vector<online::GroupSummary> m_gameGroups;
    std::int64_t m_publishGroup = 0; // 0: as yourself
    // My games
    std::vector<online::GameInfo> m_mine;
    bool m_refreshMine = false;
    std::int64_t m_editGame = 0;
    std::string m_editTitle;
    std::string m_editDescription;
    int m_editVisibility = 0;
    int m_editMaxPlayers = 8;
    std::int64_t m_editGroup = 0; // the game's group (0: none)
    bool m_editMayMove = false;   // you own the game: you may move it into or out of a group
    std::string m_dataPlayer;
    std::string m_dataText;
    // Browse
    std::vector<online::GameInfo> m_browse;
    bool m_refreshBrowse = false;
    std::string m_search;
    int m_sort = 0;
    std::int64_t m_reportGame = 0;
    std::string m_reportTitle;
    std::string m_reportReason;
    // Moderation
    std::vector<online::ReportInfo> m_reports;
    std::vector<online::AuditEntry> m_audit;
    bool m_refreshReports = true;
    std::string m_moderationNote;
    std::int64_t m_moderateGame = 0;
    std::string m_moderateUser;
};

// Where the touch controls go on phones and tablets, and which buttons there
// are (docs/input-devices.md#your-layout): a preview to drag them in.
// View > Layers (docs/layers.md#in-studio).
class LayersPanel {
public:
    void draw(StudioApp& app, bool& open);
};

class TouchControlsPanel {
public:
    void draw(StudioApp& app, bool& open);
    // For tests (the smoke test): the layout being edited, and moving a
    // control as dragging it does (centre in the game's pixels).
    [[nodiscard]] const project::TouchSettings& editing() const { return m_edit; }
    void moveControl(const project::ProjectManifest& manifest, const std::string& id, Vec2 centre);
    void reload() { m_loaded = false; }
    bool save(StudioApp& app);

private:
    void chooseButtons(const project::ProjectManifest& manifest); // automatic -> a list to change
    bool m_loaded = false;
    project::TouchSettings m_edit;
    std::string m_selected; // runtime::kStickControl or a button's action
    Vec2 m_grab;
    int m_device = 0;       // the preview: 0 phone, 1 tablet
    int m_style = 0;        // the preview: floating, fixed, D-pad
    std::string m_error;
};

class ProjectSettingsPanel {
public:
    void draw(StudioApp& app, bool& open);
    // "Budgets for cheap phones" (docs/performance.md#budgets): checks the
    // saved project folder; false when it could not be checked.
    bool checkBudgets(const std::filesystem::path& projectDir);
    [[nodiscard]] const std::optional<project::BudgetReport>& budgets() const { return m_budgets; }

private:
    void drawTestGroups(float em);
    std::optional<project::BudgetReport> m_budgets;
    std::string m_budgetError;
    bool m_loaded = false;
    project::ProjectManifest m_edit;
    std::vector<std::string> m_keyTexts;
    std::string m_error;
};

} // namespace px::studio
