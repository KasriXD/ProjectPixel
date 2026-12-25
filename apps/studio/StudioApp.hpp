#pragma once

#include "FileDialogs.hpp"
#include "GuideView.hpp"
#include "Icons.hpp"
#include "MultiplayerTest.hpp"
#include "RendererCompare.hpp"
#include "Ribbon.hpp"
#include "SharedIds.hpp"
#include "StartPage.hpp"
#include "Theme.hpp"
#include "StudioSettings.hpp"

#include "px/audio/GameAudio.hpp"
#include "px/audio/Mixer.hpp"
#include "px/core/Crash.hpp"
#include "px/core/FileSystem.hpp"
#include "px/core/Keys.hpp"
#include "px/core/Result.hpp"
#include "px/core/Time.hpp"
#include "px/editor/EditorProject.hpp"
#include "px/editor/Library.hpp"
#include "px/editor/LogBuffer.hpp"
#include "px/editor/PlayMode.hpp"
#include "px/editor/SceneDocument.hpp"
#include "px/editor/Tutorial.hpp"
#include "px/platform_sdl/GpuRenderer2D.hpp"
#include "px/platform_sdl/SdlAudio.hpp"
#include "px/platform_sdl/SdlRenderer2D.hpp"
#include "px/platform_sdl/WindowRenderer.hpp"
#include "px/render/AvatarTextures.hpp"
#include "px/render/Text.hpp"
#include "px/render/TextureCache.hpp"
#include "px/runtime/Input.hpp"
#include "px/runtime/TextTyping.hpp"
#include "px/runtime/TickBlend.hpp"

#include <filesystem>
#include <functional>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <vector>

union SDL_Event;
struct SDL_Window;
struct SDL_Renderer;
struct ImFont;

namespace px::studio {

class HierarchyPanel;
class InspectorPanel;
class ViewportPanel;
class AssetsPanel;
class ConsolePanel;
class ScriptEditorPanel;
class AnimationEditorPanel;
class TilesetEditorPanel;
class ShaderEditorPanel;
class NormalMapPanel;
class GraphEditorPanel;
class PlatformPanel;
class ProjectSettingsPanel;
class TouchControlsPanel;
class LayersPanel;
class ToolboxPanel;

struct StudioOptions {
    std::filesystem::path projectDir; // open this project at start
    bool smokeTest = false;           // scripted UI run for automated tests (see docs/studio.md)
    std::filesystem::path screenshotPath;
    std::filesystem::path picturePath; // --picture: the catalog picture Publish would send
    // --smoke-test without a project: from the welcome screen through the
    // tutorial, making "My First Game" in this folder.
    std::filesystem::path projectsFolder;
    std::filesystem::path welcomeScreenshotPath; // --welcome-screenshot: the welcome screen
    std::filesystem::path scriptScreenshotPath;  // --script-screenshot: the script editor, suggesting
    std::filesystem::path explorerScreenshotPath; // --explorer-screenshot: the game tree in the Explorer
    bool resetLayout = false;
    bool verbose = false;
    // --renderer auto|gpu|classic: instead of the setting (docs/gpu-renderer.md).
    std::string renderer;
    // --new-project DIR --template ID [--name NAME]: make a project from a template and
    // exit, without a window (docs/templates.md).
    std::filesystem::path newProjectDir;
    std::string templateId;
    std::string newProjectName;
};

// --new-project: makes the project; 0 when it worked.
[[nodiscard]] int makeProjectFromTemplate(const StudioOptions& options);

[[nodiscard]] std::optional<StudioOptions> parseStudioArgs(int argc, char** argv, std::string& error);
[[nodiscard]] const char* studioUsage();

// Editing tools of the scene viewport.
enum class Tool { Select, Pan, Paint, Erase, Rectangle, Fill };
// The tools that edit the selected tilemap.
[[nodiscard]] inline bool isTileTool(Tool t) {
    return t == Tool::Paint || t == Tool::Erase || t == Tool::Rectangle || t == Tool::Fill;
}

// Studio: the desktop editor. Owns the window, Dear ImGui, the open project
// and scene (editor::EditorProject / SceneDocument), play mode and the
// panels. Panels draw the UI and call the editor model; they keep only UI
// state (filters, text being typed), so the UI can be replaced without
// touching the model. Driven by SDL's main callbacks like px-player.
class StudioApp {
public:
    enum class Status { Continue, Success, Failure };

    [[nodiscard]] static Result<std::unique_ptr<StudioApp>> create(StudioOptions options);
    ~StudioApp();
    StudioApp(const StudioApp&) = delete;
    StudioApp& operator=(const StudioApp&) = delete;

    [[nodiscard]] Status iterate();
    [[nodiscard]] Status handleEvent(const SDL_Event& event);

    // --- State the panels use ------------------------------------------------------------
    [[nodiscard]] editor::EditorProject* project() { return m_project.get(); }
    [[nodiscard]] editor::SceneDocument* document() { return m_document.get(); }
    [[nodiscard]] editor::PlayMode* play() { return m_play.get(); }
    [[nodiscard]] bool playing() const { return m_play != nullptr; }
    // The project moves things smoothly (docs/smooth-movement.md).
    [[nodiscard]] bool smoothMovement() const;
    // While playing with smooth movement: the running scene moved part of the
    // way from its last tick to the next, for one drawing (put back when
    // `scope` goes). Nothing else may change the scene meanwhile.
    void blendPlay(std::optional<runtime::TickBlend::Scope>& scope, scene::Scene& scene);
    // The scene shown and inspected: the running game's copy while playing.
    [[nodiscard]] scene::Scene* activeScene();
    [[nodiscard]] editor::LogBuffer& log() { return m_log; }
    [[nodiscard]] platform::WindowRenderer& renderer() { return *m_renderer2d; }
    // Why the GPU renderer is not drawing (empty when it is, or was not asked for).
    [[nodiscard]] const std::string& gpuUnavailable() const { return m_gpuWhy; }
    [[nodiscard]] render::TextureCache* textures() { return m_textures.get(); }
    // The fonts, with the project's fallback fonts as its settings say now.
    [[nodiscard]] render::FontCache* fonts() {
        if (m_fonts && m_project && m_fonts->fallbacks() != m_project->manifest().settings.display.fallbackFonts) {
            m_fonts->setFallbacks(m_project->manifest().settings.display.fallbackFonts);
        }
        return m_fonts.get();
    }
    [[nodiscard]] render::AvatarTextures* avatars() { return m_avatars.get(); }
    // Sound: the project's sounds, the mixer and whether a device plays it.
    [[nodiscard]] audio::SoundLibrary* sounds() { return m_sounds.get(); }
    [[nodiscard]] bool hasSound() const { return m_audioDevice != nullptr; }
    // Plays a sound asset on its own (the Assets panel), stopping the one before.
    void previewSound(assets::AssetId sound);
    void stopPreview();
    [[nodiscard]] bool previewing(assets::AssetId sound) const;
    [[nodiscard]] SDL_Window* window() const { return m_window; }
    [[nodiscard]] StudioSettings& settings() { return m_settings; }
    [[nodiscard]] FileDialogs& dialogs() { return m_dialogs; }
    [[nodiscard]] ImFont* monoFont() const { return m_monoFont; }
    [[nodiscard]] ImFont* boldFont() const { return m_boldFont; }
    [[nodiscard]] const Icons& icons() const { return m_icons; }
    // Studio's preference folder (empty in automated tests: nothing is kept there).
    [[nodiscard]] const std::filesystem::path& prefDir() const { return m_prefDir; }
    void saveSettings();
    void setTheme(ui::Theme theme);
    [[nodiscard]] float uiScale() const { return m_uiScale; }

    // Selected entities of the active scene. While playing, the editor
    // selection (kept by id) is mapped onto the running copy.
    [[nodiscard]] std::vector<scene::Entity> selection();
    [[nodiscard]] scene::Entity primarySelection();
    void select(scene::Entity entity, editor::SelectMode mode = editor::SelectMode::Replace);

    Tool tool = Tool::Select;
    int paintTile = 0;              // tile index used by the paint tool
    bool gameCameraInPlay = true;   // viewport shows the game camera while playing
    bool showProjectSettings = false;
    bool showTouchControls = false;
    bool showLayers = false; // View > Layers (docs/layers.md#in-studio)
    // Layers hidden or locked in the Scene view while editing (not saved: the game draws them all).
    std::vector<int> hiddenLayers;
    std::vector<int> lockedLayers;
    // The Inspector's Preview Typing (docs/text.md#in-studio): when it was
    // pressed (ImGui's time); while editing, texts that type out do so from then.
    std::optional<double> typingPreviewStart;
    bool showRendererCompare = false; // Test > Compare Renderers (docs/gpu-renderer.md#in-studio)
    bool showDemoWindow = false;
    bool entityShortcuts = false;   // the focused panel wants Delete, Ctrl+D, Ctrl+C/V
    // Where new entities appear: the centre of the scene view, on the grid.
    [[nodiscard]] Vec2 newEntityPosition() const;
    // With snapping on: the centre of the grid cell containing `world`.
    [[nodiscard]] Vec2 placeOnGrid(Vec2 world) const;
    // Creates an entity from a preset as one undo step, at the centre of the
    // view (or on its parent), with a fitting image from the project.
    scene::Entity createEntity(editor::EntityPreset preset, scene::Entity parent = scene::kNullEntity);
    // A new script file and its item in the tree under `parent` (a service or a
    // folder in one): a module script, or a script (a server script's template
    // in Server Scripts). Opens it in the script editor.
    scene::Entity createScriptItem(scene::Entity parent, const std::string& name, bool module);
    // Opens the Explorer's tree down to the entity.
    void revealInExplorer(scene::Entity entity);
    // Asks for the name of a new script or module script to make under `parent`.
    void askNewScript(scene::Entity parent, bool module);
    [[nodiscard]] assets::AssetId defaultTexture(editor::EntityPreset preset) const;
    void frameSelection();
    // The right-click menu of an entity, the same in the Explorer and the Scene view.
    void drawEntityMenu(scene::Entity entity);

    // --- Commands ------------------------------------------------------------------------
    void requestOpenProject(const std::filesystem::path& folder);
    // Creates a project of `type`: a copy of that type's example level, or an empty scene.
    void requestNewProject(const std::filesystem::path& folder, const std::string& name, project::GameType type,
                           bool fromExample);
    // Makes a project from a template (the start page's Create button) and opens it.
    void requestNewProjectFromTemplate(const std::filesystem::path& folder, const std::string& name,
                                       const editor::TemplateInfo& info);
    // Where new projects go (the start page's folder box).
    [[nodiscard]] std::string& newProjectParent() { return m_newParent; }
    // The kind of game the tutorial makes.
    [[nodiscard]] project::GameType& tutorialGameType() { return m_newGameType; }
    // Starts the tutorial in the open project, or makes "My First Game" for it first.
    void startTutorial();
    void startTutorialProject();
    void requestCloseProject();
    void requestOpenScene(assets::AssetId scene);
    void requestQuit();
    // Saves the scene, unsaved scripts and project settings. Returns false on failure.
    bool saveAll();
    // Saves, then starts px-server and `players` px-player windows on this computer.
    void startMultiplayerTest(int players);
    [[nodiscard]] bool hasUnsavedChanges() const;
    [[nodiscard]] std::string unsavedSummary() const;

    // Play and Stop as UI commands: applied between frames, so nothing drawn
    // later in the same frame uses a game that no longer exists.
    void requestStartPlay();
    void requestStopPlay();
    void togglePause();
    void stepOnce();

    // Opens a script in the script editor, or a visual script in the graph editor.
    void openScript(assets::AssetId script, int line = 0);
    void openAnimation(assets::AssetId clip);
    // Opens the tile properties of a tileset image (creating its tileset).
    void editTileProperties(assets::AssetId texture, Vec2 tileSize);
    void openTileset(assets::AssetId tileset);
    void openShader(assets::AssetId shader);
    [[nodiscard]] ShaderEditorPanel& shaderEditor() { return *m_shaderEditor; }
    // The Normal Map window for a picture; `target` (a sprite or tilemap) gets the map.
    void openNormalMap(assets::AssetId picture, scene::Entity target = {});
    [[nodiscard]] NormalMapPanel& normalMaps() { return *m_normalMaps; }
    // What the tiles of an image are (nullptr: plain solid tiles). Cached.
    [[nodiscard]] const project::Tileset* tilesetFor(assets::AssetId texture, Vec2 tileSize);
    // Every tileset of the project (loaded once; nullptr without a project).
    [[nodiscard]] const project::TilesetLibrary* tilesets();
    void tilesetsChanged() { m_tilesets.reset(); }
    // Puts the clip on the entity's Animator (adding one), as one undo step.
    void useAnimation(assets::AssetId clip, scene::Entity entity);
    void importFiles(const std::vector<std::filesystem::path>& files);
    // Reads which writing systems a font has, for the Import Font window.
    void prepareFontImport(const std::filesystem::path& file);
    void assetsChanged(); // textures and script info must be refreshed
    void notify(std::string text, bool error = false);
    void openPath(const std::filesystem::path& path); // in the system's file manager or editor
    // A guide from docs/ ("studio", "components#sprite") in Studio's guide reader:
    // the Guide panel, or the start page's Learn when no project is open.
    void openGuide(std::string_view name);
    [[nodiscard]] GuideView& guide() { return m_guide; }
    // "standard" or "classic"; the panels are put back where that layout has them.
    void chooseLayout(const std::string& name);
    void openPlatformPanel();
    void showToolboxCategory(std::string category);
    [[nodiscard]] bool multiplayerActive() const { return m_multiplayer.active(); }
    // Saves, then plays the game's start with both renderers on `device` (a
    // render::deviceScreens() id; empty: the game window) and compares the pictures.
    void startRendererComparison(const std::string& device);
    [[nodiscard]] RendererCompare& rendererCompare() { return m_rendererCompare; }
    void stopMultiplayerTest() { m_multiplayer.stop(); }

    // Keyboard state for the game, fed only while the viewport has focus.
    void setGameInputFocus(bool focused) { m_gameHasFocus = focused; }
    // Game UI buttons in the game view (docs/game-ui.md): actions held, and pressed since the last tick.
    void setUiActions(std::uint32_t held, std::uint32_t clicked) {
        m_uiHeld = held;
        m_uiClicked |= clicked;
    }
    // The example project for a game type (empty if it was not found).
    [[nodiscard]] std::filesystem::path exampleFolder(project::GameType type) const;
    [[nodiscard]] project::GameType gameType() const {
        return m_project ? m_project->manifest().settings.gameType : project::GameType::Platformer;
    }

    // --- Starter library (Toolbox) ------------------------------------------------------
    [[nodiscard]] const editor::Library* library() const { return m_library ? &*m_library : nullptr; }
    [[nodiscard]] const std::string& libraryError() const { return m_libraryError; }
    [[nodiscard]] render::TextureCache* libraryTextures() { return m_libraryTextures.get(); }
    // Each inserts at `at` (or the middle of the view) as one undo step, selects
    // the result and reports problems as notifications.
    void insertLibraryObject(std::size_t index, std::optional<Vec2> at = std::nullopt);
    void insertLibraryImage(const assets::AssetId& image, std::optional<Vec2> at = std::nullopt);
    void attachLibraryScript(const assets::AssetId& script, scene::Entity entity);
    // Adds a component and what it needs, as one undo step; new colliders are as large as
    // the entity's picture. False (and says why) if it cannot.
    bool addComponent(scene::Entity entity, const scene::ComponentInfo& component);
    // The selected things into a new group; says why when their service holds no groups.
    void groupSelection();
    // Gives a collider the shape of the entity's picture (docs/physics.md#fitting-a-shape-to-its-picture).
    void fitCollider(scene::Entity entity, std::string_view component);
    void applyLibraryShader(const assets::AssetId& shader, scene::Entity entity);
    // A ready-made screen effect look (editor::effectLooks()) added to the Screen Effects service.
    void addEffectLook(std::size_t index);
    // The library's player object for the project's game type (-1 if none).
    [[nodiscard]] int libraryPlayerObject() const;

    // --- Prefabs (docs/prefabs.md) -----------------------------------------------------------
    // Places a copy at `at` (or the middle of the view), or under `parent`.
    void placePrefab(const assets::AssetId& prefab, std::optional<Vec2> at,
                     scene::Entity parent = scene::kNullEntity);
    void selectPrefabInstances(const assets::AssetId& prefab);
    // Asks for a name, then saves the entity and its children as a prefab.
    void requestSaveAsPrefab(scene::Entity entity);
    void applyToPrefab(scene::Entity instanceRoot);
    void revertToPrefab(scene::Entity instanceRoot);

private:
    explicit StudioApp(StudioOptions options);
    Status initWindowAndUi();

    void beginFrame();
    void drawUi();
    void drawMenuBar();
    void drawToolbar();
    // The account at the right of the menu bar: avatar and name, or Log In.
    void drawProfileButton();
    void drawGuidePanel();
    // The first-level tutorial (Help > Tutorial, or the welcome screen).
    void drawTutorial();
    void runTutorialSmokeTest();
    void drawStatusToasts();
    void drawModals();
    void buildDefaultLayout(unsigned int dockspace);
    void handleShortcuts();
    void handleDialogResults();
    void advancePlay(double elapsed);
    void updateTitle();
    void runSmokeTest();
    void saveScreenshot(const std::filesystem::path& path);

    void startPlay();
    void stopPlay();
    // Runs `action` between frames: changes that replace the project, scene
    // or game must not happen while panels are drawing them.
    void defer(std::function<void()> action) { m_deferred.push_back(std::move(action)); }
    void runDeferred();
    // Runs `action` (between frames), after asking to save unsaved changes if any.
    void runAfterSaveCheck(std::string actionLabel, std::function<void()> action);
    void openProjectNow(const std::filesystem::path& folder);
    void closeProjectNow();
    void openSceneNow(assets::AssetId scene);
    void startRenderer();

    StudioOptions m_options;
    SDL_Window* m_window = nullptr;
    SDL_Renderer* m_sdlRenderer = nullptr;
    SDL_GPUDevice* m_gpuDevice = nullptr; // the GPU renderer's, when it draws
    std::unique_ptr<platform::WindowRenderer> m_renderer2d;
    std::string m_gpuWhy;
    bool m_imguiReady = false;
    ImFont* m_monoFont = nullptr;
    std::vector<std::vector<char>> m_systemFonts; // the computer's fonts for letters Studio's own lack
    ImFont* m_boldFont = nullptr;
    Icons m_icons;
    std::unique_ptr<render::AvatarTextures> m_accountAvatars; // the profile button's
    std::string m_accountLook;
    int m_accountSeen = -1;
    StartPage m_startPage;
    Ribbon m_ribbon;
    HelpPanel m_help;
    GuideView m_guide;
    bool m_showGuide = false;
    bool m_focusGuide = false;
    float m_uiScale = 1.0f;
    std::filesystem::path m_prefDir;
    std::filesystem::path m_settingsFile;
    std::string m_iniPath;
    std::filesystem::path m_examplesFolder;
    std::optional<editor::Library> m_library;
    std::string m_libraryError;
    std::unique_ptr<DirectoryFileSystem> m_libraryFiles;
    assets::AssetRegistry m_libraryRegistry;
    std::unique_ptr<render::TextureCache> m_libraryTextures;

    StudioSettings m_settings;
    FileDialogs m_dialogs;
    editor::LogBuffer m_log;

    std::unique_ptr<editor::EditorProject> m_project;
    std::unique_ptr<editor::SceneDocument> m_document;
    std::unique_ptr<render::TextureCache> m_textures;
    std::unique_ptr<render::FontCache> m_fonts;     // uses m_textures
    std::unique_ptr<render::AvatarTextures> m_avatars; // avatars in the scene (docs/avatars.md)
    std::unique_ptr<audio::Mixer> m_mixer;
    std::unique_ptr<platform::SdlAudio> m_audioDevice; // plays m_mixer (nullptr: no sound)
    std::unique_ptr<audio::SoundLibrary> m_sounds;  // the open project's
    std::unique_ptr<audio::GameAudio> m_gameAudio;  // while playing
    audio::VoiceId m_previewVoice = audio::kNoVoice;
    assets::AssetId m_previewSound;
    // "Import Font": a TrueType or OpenType file waiting for its size.
    std::filesystem::path m_fontToImport;
    int m_fontSize = 16;
    bool m_fontSmooth = false;
    int m_fontDetail = 1; // picture pixels per game pixel (docs/high-resolution.md#detail)
    bool m_fontOutline = true; // an outline font (any size) rather than a bitmap font
    bool m_fontKerning = true;
    bool m_fontShaping = true;                // keep the font's rules (joined letters, marks)
    bool m_fontEverything = false;            // every character the font has
    std::vector<char> m_fontSets;             // which of fontbake::characterSets() to keep
    std::vector<std::size_t> m_fontSetCounts; // how many characters of each the font has (empty: unknown)
    std::vector<char32_t> m_fontUsedCharacters; // the project's own (EditorProject::charactersUsed)
    std::size_t m_fontUsedInFont = 0;           // how many of them the font has
    bool m_fontUsed = false;                    // keep the characters the game uses
    bool m_fontModalShown = false;  // the smoke test: the window was drawn
    bool m_fontModalCancel = false; // the smoke test: close it
    bool m_openFontModal = false;
    std::unique_ptr<editor::PlayMode> m_play;
    runtime::TypingSounds m_typingSounds; // texts typing out while playing (docs/text.md#typing-out)
    // A question about buying from the game being played (docs/store.md); in Studio
    // purchases are tests and the game waits for the answer.
    std::deque<runtime::PurchasePrompt> m_storeAsks;
    MultiplayerTest m_multiplayer;
    RendererCompare m_rendererCompare;
    std::string m_compareDevice = "iphone-14-pro";
    render::TextureHandle m_compareTextures[3] = {render::kNoTexture, render::kNoTexture, render::kNoTexture};
    int m_compareShown = 0; // the comparison's result the textures show
    void drawRendererComparison();
    bool m_smokeFinishing = false; // waiting for the smoke test's renderer comparison
    std::uint64_t m_smokeCompareStarted = 0;
    FixedStepClock m_playClock{1.0 / 60.0};
    runtime::TickBlend m_playBlend; // smooth movement: the scene before the last tick
    float m_playProgress = 1.0f;    // how far the picture is from the last tick to the next
    float m_smokeProgress = 1.0f;   // the smoke test: m_playProgress seen with smooth movement
    std::size_t m_smokeThings = 0;  // the smoke test: how many things the scene had
    SharedIds m_sharedIds;          // the smoke test: things Dear ImGui would take for one
    std::optional<Watchdog> m_watchdog; // the smoke test: a frame that never ends
    std::size_t m_clearedErrors = 0; // the smoke test: errors Output showed before a game began and cleared it
    assets::AssetId m_smokeShader;  // the smoke test: a shader that exists in memory only
    scene::Entity m_smokeRichText;  // the smoke test: a rich text (docs/text.md#rich-text)
    runtime::KeyBindings m_bindings;
    KeyStates m_keysDown{};
    KeyStates m_keysPressed{};
    std::uint32_t m_previousHeld = 0;
    bool m_gameHasFocus = false;
    std::uint32_t m_uiHeld = 0;
    std::uint32_t m_uiClicked = 0;

    std::unique_ptr<HierarchyPanel> m_hierarchy;
    std::unique_ptr<InspectorPanel> m_inspector;
    std::unique_ptr<ViewportPanel> m_viewport;
    std::unique_ptr<AssetsPanel> m_assets;
    std::unique_ptr<ConsolePanel> m_console;
    std::unique_ptr<ScriptEditorPanel> m_scripts;
    std::unique_ptr<AnimationEditorPanel> m_animationEditor;
    std::unique_ptr<TilesetEditorPanel> m_tilesetEditor;
    std::unique_ptr<ShaderEditorPanel> m_shaderEditor;
    std::unique_ptr<NormalMapPanel> m_normalMaps;
    std::unique_ptr<GraphEditorPanel> m_graphEditor;
    std::unique_ptr<PlatformPanel> m_platformPanel;
    std::shared_ptr<runtime::PlayerData> m_playerData; // saved data while testing, kept between plays
    std::shared_ptr<const project::TilesetLibrary> m_tilesets; // cache; reset when tilesets change
    std::unique_ptr<ProjectSettingsPanel> m_projectSettings;
    std::unique_ptr<TouchControlsPanel> m_touchControls;
    std::unique_ptr<LayersPanel> m_layers;
    std::unique_ptr<ToolboxPanel> m_toolbox;

    struct Toast {
        std::string text;
        bool error = false;
        double until = 0.0;
    };
    std::vector<Toast> m_toasts;

    // "Save changes?" confirmation.
    struct PendingAction {
        std::string label;
        std::function<void()> action;
    };
    std::optional<PendingAction> m_pending;
    std::vector<std::function<void()>> m_deferred;
    bool m_openSaveModal = false;
    Guid m_savePrefabEntity;       // entity waiting for a name in "Save As Prefab"
    std::string m_savePrefabName;
    bool m_openSavePrefab = false;
    std::string m_errorModal;

    // Welcome screen inputs.
    std::string m_newParent;
    project::GameType m_newGameType = project::GameType::Platformer;
    editor::Tutorial m_tutorial;
    int m_tutorialChangesSeen = 0;
    bool m_tutorialAfterOpen = false; // start it once the new project is open

    bool m_layoutBuilt = false;
    bool m_quit = false;
    double m_lastTime = 0.0;
    double m_scriptPollTimer = 0.0;
    int m_frame = 0;
    int m_smokeStep = 0;
    int m_scriptShotFrame = -1;
    assets::AssetId m_scriptShotEntry;
    std::string m_title;
};

} // namespace px::studio
