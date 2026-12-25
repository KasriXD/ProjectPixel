#include "StudioApp.hpp"

#include "px/online/PlatformClient.hpp"

#include "Panels.hpp"
#include "StudioFiles.hpp"
#include "Theme.hpp"
#include "Utf8.hpp"

#include "px/avatar/Avatar.hpp"
#include "px/core/Log.hpp"
#include "px/core/Version.hpp"
#include "px/editor/ColliderFit.hpp"
#include "px/editor/EffectLooks.hpp"
#include "px/editor/Picking.hpp"
#include "px/editor/Prefabs.hpp"
#include "px/editor/RichTextEditing.hpp"
#include "px/editor/Templates.hpp"
#include "px/platform_sdl/GpuRenderer2D.hpp"
#include "px/platform_sdl/SdlKeys.hpp"
#include "px/project/SceneFormat.hpp"
#include "px/render/DeviceScreens.hpp"
#include "px/render/OutlineText.hpp"
#include "px/render/SceneRenderer.hpp"
#include "px/scene/ComponentInfo.hpp"
#include "px/text/Typing.hpp"

#include <SDL3/SDL.h>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>
#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <set>

namespace px::studio {

namespace {

// The computer's own fonts with letters Studio's interface fonts lack, in the
// order Dear ImGui tries them: Chinese first (its fonts also have Japanese
// kana), then Japanese, Korean, then the rest. Only files that exist and are
// at most 64 MB; at most 8.
std::vector<std::vector<char>> systemFallbackFonts() {
    std::vector<std::string> candidates;
#if defined(_WIN32)
    const char* windows = std::getenv("WINDIR");
    const std::string fonts = std::string(windows != nullptr ? windows : "C:\\Windows") + "\\Fonts\\";
    for (const char* name : {"msyh.ttc", "simsun.ttc", "YuGothM.ttc", "meiryo.ttc", "malgun.ttf", "segoeui.ttf",
                             "Nirmala.ttf", "LeelawUI.ttf", "mmrtext.ttf"})
        candidates.push_back(fonts + name);
#elif defined(__APPLE__)
    for (const char* path : {"/System/Library/Fonts/PingFang.ttc", "/System/Library/Fonts/Hiragino Sans GB.ttc",
                             "/System/Library/Fonts/AppleSDGothicNeo.ttc",
                             "/System/Library/Fonts/Supplemental/Arial Unicode.ttf", "/Library/Fonts/Arial Unicode.ttf",
                             "/System/Library/Fonts/Kohinoor.ttc", "/System/Library/Fonts/Thonburi.ttc"})
        candidates.emplace_back(path);
#else
    for (const char* path :
         {"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
          "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc",
          "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc", "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
          "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf"})
        candidates.emplace_back(path);
#endif
    std::vector<std::vector<char>> out;
    for (const std::string& path : candidates) {
        if (out.size() >= 8) break;
        std::error_code error;
        const auto size = std::filesystem::file_size(std::filesystem::path(path), error);
        if (error || size < 12 || size > (64u << 20)) continue;
        std::ifstream in(std::filesystem::path(path), std::ios::binary);
        std::vector<char> bytes(static_cast<std::size_t>(size));
        if (!in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()))) continue;
        log::info("Studio's text boxes: letters its own fonts lack drawn from {}", path);
        out.push_back(std::move(bytes));
    }
    return out;
}

constexpr const char* kDockSpace = "StudioDockSpace";
// Bump when the default layouts or panel names change, so saved layouts
// are rebuilt instead of leaving new panels floating.
constexpr int kLayoutVersion = 6;

bool parseInt(const char* text, int& out) {
    char* end = nullptr;
    const long v = std::strtol(text, &end, 10);
    if (end == text || *end != '\0') return false;
    out = static_cast<int>(v);
    return true;
}

// Content shipped with Studio (examples, the starter library): next to the
// executable in a package, otherwise in the source tree.
std::filesystem::path findContentFolder(const char* name, const char* marker, const char* sourceTreePath) {
    if (const char* base = SDL_GetBasePath()) {
        const auto packaged = std::filesystem::path(base) / name;
        std::error_code ec;
        if (std::filesystem::exists(packaged / marker, ec)) return packaged;
    }
    return std::filesystem::path(sourceTreePath);
}

const char* exampleFolderName(project::GameType type) {
    return type == project::GameType::TopDown ? "topdown" : "platformer";
}

// Where new projects go: the folder used last time, else
// "Documents/<product> Games" (created when the first project is made).
std::filesystem::path defaultNewProjectFolder(const StudioSettings& settings) {
    if (!settings.newProjectFolder.empty()) return settings.newProjectFolder;
    const std::string games = std::string(version::productName) + " Games";
    if (const char* documents = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS)) return fromUtf8(documents) / fromUtf8(games);
    if (const char* home = SDL_GetUserFolder(SDL_FOLDER_HOME)) return fromUtf8(home) / fromUtf8(games);
    return {};
}

// The guides opened from the Help menu: next to the executable in a
// package, otherwise the source tree's docs folder.
std::filesystem::path findDocsFolder() {
    if (const char* base = SDL_GetBasePath()) {
        const auto packaged = std::filesystem::path(base) / "docs";
        std::error_code ec;
        if (std::filesystem::is_regular_file(packaged / "studio.md", ec) ||
            std::filesystem::is_regular_file(packaged / "studio.html", ec)) {
            return packaged;
        }
    }
    return std::filesystem::path(PX_DOCS_DIR);
}

} // namespace

const char* studioUsage() {
    return "usage: px-studio [project-dir] [--reset-layout] [--verbose] [--renderer auto|gpu|classic]\n"
           "                 [--smoke-test [--screenshot FILE.png]]\n"
           "                 [--smoke-test --projects-folder DIR [--welcome-screenshot FILE.png]]\n"
           "                 [--smoke-test --script-screenshot FILE.png] [--smoke-test --explorer-screenshot FILE.png]\n"
           "\n"
           "  project-dir     open this project (folder containing project.json)\n"
           "  --reset-layout  restore the default window layout\n"
           "  --renderer R    gpu, classic or auto (the GPU renderer where it runs); instead of\n"
           "                  View > Renderer (docs/gpu-renderer.md)\n"
           "  --smoke-test    automated UI run used by the test suite: opens the project,\n"
           "                  edits, undoes, plays for two seconds and exits; nothing is saved\n"
           "  --screenshot F  with --smoke-test: save a PNG of the window at the end\n"
           "  --picture F     with --smoke-test: save the catalog picture Publish sends\n"
           "  --projects-folder DIR\n"
           "                  --smoke-test without a project: from the start page through\n"
           "                  the tutorial (a first game in DIR), then a template's project\n"
           "  --new-project DIR --template ID [--name NAME]\n"
           "                  make a project from a template (see docs/templates.md) and exit\n";
}

std::optional<StudioOptions> parseStudioArgs(int argc, char** argv, std::string& error) {
    StudioOptions o;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--smoke-test") {
            o.smokeTest = true;
        } else if (arg == "--screenshot") {
            if (i + 1 >= argc) {
                error = "--screenshot needs a file name";
                return std::nullopt;
            }
            o.screenshotPath = fromUtf8(argv[++i]);
        } else if (arg == "--picture") {
            if (i + 1 >= argc) {
                error = "--picture needs a file name";
                return std::nullopt;
            }
            o.picturePath = fromUtf8(argv[++i]);
        } else if (arg == "--projects-folder" || arg == "--welcome-screenshot" || arg == "--script-screenshot" ||
                   arg == "--explorer-screenshot") {
            if (i + 1 >= argc) {
                error = std::format("{} needs a path", arg);
                return std::nullopt;
            }
            (arg == "--projects-folder"        ? o.projectsFolder
             : arg == "--script-screenshot"   ? o.scriptScreenshotPath
             : arg == "--explorer-screenshot" ? o.explorerScreenshotPath
                                              : o.welcomeScreenshotPath) = fromUtf8(argv[++i]);
        } else if (arg == "--new-project" || arg == "--template" || arg == "--name") {
            if (i + 1 >= argc) {
                error = std::format("{} needs a value", arg);
                return std::nullopt;
            }
            const char* value = argv[++i];
            if (arg == "--new-project") {
                o.newProjectDir = fromUtf8(value);
            } else if (arg == "--template") {
                o.templateId = value;
            } else {
                o.newProjectName = value;
            }
        } else if (arg == "--reset-layout") {
            o.resetLayout = true;
        } else if (arg == "--renderer") {
            if (i + 1 >= argc || (std::string_view(argv[i + 1]) != "auto" && std::string_view(argv[i + 1]) != "gpu" &&
                                  std::string_view(argv[i + 1]) != "classic")) {
                error = "--renderer needs auto, gpu or classic";
                return std::nullopt;
            }
            o.renderer = argv[++i];
        } else if (arg == "--verbose") {
            o.verbose = true;
        } else if (arg == "--help" || arg == "-h") {
            error.clear();
            return std::nullopt;
        } else if (!arg.starts_with("-") && o.projectDir.empty()) {
            o.projectDir = fromUtf8(arg);
        } else {
            error = std::format("unknown argument '{}'", arg);
            return std::nullopt;
        }
    }
    if ((!o.screenshotPath.empty() || !o.picturePath.empty() || !o.projectsFolder.empty() ||
         !o.welcomeScreenshotPath.empty() || !o.scriptScreenshotPath.empty() ||
         !o.explorerScreenshotPath.empty()) &&
        !o.smokeTest) {
        error = "--screenshot, --picture, --projects-folder and the other screenshots require --smoke-test";
        return std::nullopt;
    }
    if (o.newProjectDir.empty() != o.templateId.empty()) {
        error = "--new-project and --template go together";
        return std::nullopt;
    }
    if (!o.newProjectDir.empty()) return o;
    if (o.smokeTest && o.projectDir.empty() == o.projectsFolder.empty()) {
        error = "--smoke-test needs a project folder, or --projects-folder for the tutorial run";
        return std::nullopt;
    }
    (void)parseInt;
    return o;
}

int makeProjectFromTemplate(const StudioOptions& options) {
    const auto templatesFolder = findContentFolder("templates", "empty-platformer.template.json", PX_TEMPLATES_DIR);
    std::vector<std::string> problems;
    const auto templates = editor::loadTemplates(templatesFolder, &problems);
    for (const auto& p : problems) log::warn("{}", p);
    const auto info = std::find_if(templates.begin(), templates.end(),
                                   [&](const editor::TemplateInfo& t) { return t.id == options.templateId; });
    if (info == templates.end()) {
        std::string names;
        for (const auto& t : templates) names += (names.empty() ? "" : ", ") + t.id;
        log::error("No template '{}' in {} (there are: {})", options.templateId, toUtf8(templatesFolder), names);
        return 1;
    }
    auto library = editor::Library::load(findContentFolder("library", "library.json", PX_LIBRARY_DIR));
    if (!library) {
        log::error("The starter library is not available: {}", library.error().message);
        return 1;
    }
    const std::string name = options.newProjectName.empty() ? info->manifest.projectName : options.newProjectName;
    auto project = editor::createFromTemplate(options.newProjectDir, name, *info, library.value());
    if (!project) {
        log::error("{}", project.error().message);
        return 1;
    }
    return 0;
}

// --- Lifetime --------------------------------------------------------------------------------

StudioApp::StudioApp(StudioOptions options) : m_options(std::move(options)) {}

Result<std::unique_ptr<StudioApp>> StudioApp::create(StudioOptions options) {
    if (options.verbose) log::setMinLevel(log::Level::Debug);
    std::unique_ptr<StudioApp> app(new StudioApp(std::move(options)));
    if (app->initWindowAndUi() != Status::Continue) {
        return makeError(ErrorCode::Unsupported, "Could not start Studio: {}", SDL_GetError());
    }
    log::info("{} Studio {} ({})", version::productName, version::string, app->m_renderer2d->name());
    if (!app->m_options.projectDir.empty()) {
        app->openProjectNow(app->m_options.projectDir);
        if (!app->m_project) {
            if (app->m_options.smokeTest) return makeError(ErrorCode::NotFound, "Smoke test: the project did not open");
        }
    }
    if (app->m_options.smokeTest && !app->m_options.projectsFolder.empty()) {
        app->m_newParent = toUtf8(app->m_options.projectsFolder);
    }
    app->m_lastTime = static_cast<double>(SDL_GetTicksNS()) * 1.0e-9;
    return app;
}

StudioApp::Status StudioApp::initWindowAndUi() {
    SDL_SetAppMetadata((std::string(version::productName) + " Studio").c_str(), version::string, "dev.px.studio");
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) return Status::Failure;

    if (!m_options.smokeTest) {
        if (char* pref = SDL_GetPrefPath("px", "studio")) {
            m_prefDir = fromUtf8(pref);
            SDL_free(pref);
            m_settingsFile = m_prefDir / "studio-settings.txt";
            m_iniPath = toUtf8(m_prefDir / "studio-layout.ini");
            m_settings = StudioSettings::load(m_settingsFile);
        }
    }
    m_examplesFolder = findContentFolder("examples", "platformer/project.json", PX_EXAMPLES_DIR);
    const std::filesystem::path libraryFolder = findContentFolder("library", "library.json", PX_LIBRARY_DIR);
    if (auto library = editor::Library::load(libraryFolder)) {
        m_library = std::move(library.value());
        m_libraryFiles = std::make_unique<DirectoryFileSystem>(libraryFolder);
        m_libraryRegistry = m_library->manifest().registry();
    } else {
        m_libraryError = library.error().message;
        log::warn("The starter library is not available: {}", m_libraryError);
    }
    m_newParent = toUtf8(defaultNewProjectFolder(m_settings));
    m_startPage.load(findContentFolder("templates", "empty-platformer.template.json", PX_TEMPLATES_DIR));
    m_guide.setFolder(findDocsFolder());

    float displayScale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    if (displayScale <= 0.0f) displayScale = 1.0f;
    m_uiScale = displayScale * m_settings.uiScale;
    int width = static_cast<int>(1600.0f * displayScale);
    int height = static_cast<int>(940.0f * displayScale);
    SDL_Rect usable{};
    if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable) && usable.w > 0 && usable.h > 0) {
        width = std::min(width, usable.w - 40);
        height = std::min(height, usable.h - 60);
    }
    m_window = SDL_CreateWindow(std::format("{} Studio", version::productName).c_str(), std::max(width, 800),
                                std::max(height, 500), SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (m_window == nullptr) return Status::Failure;
    startRenderer();
    if (m_sdlRenderer == nullptr) return Status::Failure;
    SDL_SetRenderVSync(m_sdlRenderer, m_options.smokeTest ? 0 : 1);
    if (!m_icons.load(*m_renderer2d)) log::warn("Studio's icons are missing; buttons show names only");
    m_accountAvatars = std::make_unique<render::AvatarTextures>(*m_renderer2d, 2);
    m_mixer = std::make_unique<audio::Mixer>();
    m_audioDevice = platform::SdlAudio::open(*m_mixer);
    if (m_libraryFiles) {
        m_libraryTextures = std::make_unique<render::TextureCache>(*m_renderer2d, *m_libraryFiles, m_libraryRegistry);
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
#ifdef NDEBUG
    io.ConfigDebugHighlightIdConflicts = false; // a box for programmers (the smoke test looks for what it is about)
#endif
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    io.IniFilename = m_iniPath.empty() ? nullptr : m_iniPath.c_str();
    ui::applyTheme(ui::themeFromName(m_settings.theme).value_or(ui::Theme::Pixel), m_uiScale);
    // Inter for the interface (the first font is the default), JetBrains Mono for
    // scripts and Output; Dear ImGui draws each at the exact pixel size needed.
    const auto addFont = [&io](const char* file, float size) -> ImFont* {
        const auto data = embedded::findStudioFile(file);
        if (!data) return nullptr;
        ImFontConfig config;
        config.FontDataOwnedByAtlas = false; // compiled in
        config.OversampleH = 1;
        config.PixelSnapH = true;
        return io.Fonts->AddFontFromMemoryTTF(const_cast<char*>(data->content.data()),
                                              static_cast<int>(data->content.size()), size, &config);
    };
    // Letters Inter and JetBrains Mono lack (Chinese, Japanese, Korean, Arabic,
    // Hebrew, Indian scripts...) come from the computer's own fonts, so the
    // Inspector and Explorer show a game's texts instead of "?". Dear ImGui
    // draws each letter the first time it is needed, so big fonts cost little.
    // Studio runs on the creator's computer: players' devices never read font
    // files (docs/text.md#why-games-carry-no-font-files).
    m_systemFonts = systemFallbackFonts();
    const auto mergeSystemFonts = [&io, this](float size) {
        for (const std::vector<char>& file : m_systemFonts) {
            ImFontConfig config;
            config.MergeMode = true;
            config.FontDataOwnedByAtlas = false; // kept in m_systemFonts
            config.OversampleH = 1;
            config.PixelSnapH = true;
            (void)io.Fonts->AddFontFromMemoryTTF(const_cast<char*>(file.data()), static_cast<int>(file.size()), size,
                                                 &config);
        }
    };
    ImFont* uiFont = addFont("Inter-Regular.ttf", 16.0f);
    if (uiFont == nullptr) {
        ImFontConfig font;
        font.SizePixels = 15.0f;
        uiFont = io.Fonts->AddFontDefaultVector(&font);
    }
    mergeSystemFonts(16.0f);
    m_boldFont = addFont("Inter-SemiBold.ttf", 16.0f);
    if (m_boldFont != nullptr) mergeSystemFonts(16.0f);
    m_monoFont = addFont("JetBrainsMono-Regular.ttf", 15.0f);
    if (m_monoFont != nullptr) mergeSystemFonts(15.0f);
    if (m_boldFont == nullptr) m_boldFont = uiFont;
    if (m_monoFont == nullptr) m_monoFont = uiFont;
    if (!ImGui_ImplSDL3_InitForSDLRenderer(m_window, m_sdlRenderer)) return Status::Failure;
    if (!ImGui_ImplSDLRenderer3_Init(m_sdlRenderer)) return Status::Failure;
    m_imguiReady = true;

    m_hierarchy = std::make_unique<HierarchyPanel>();
    m_inspector = std::make_unique<InspectorPanel>();
    m_viewport = std::make_unique<ViewportPanel>();
    m_assets = std::make_unique<AssetsPanel>();
    m_console = std::make_unique<ConsolePanel>();
    m_scripts = std::make_unique<ScriptEditorPanel>();
    m_animationEditor = std::make_unique<AnimationEditorPanel>();
    m_tilesetEditor = std::make_unique<TilesetEditorPanel>();
    m_shaderEditor = std::make_unique<ShaderEditorPanel>();
    m_normalMaps = std::make_unique<NormalMapPanel>();
    m_graphEditor = std::make_unique<GraphEditorPanel>();
    m_platformPanel = std::make_unique<PlatformPanel>();
    m_projectSettings = std::make_unique<ProjectSettingsPanel>();
    m_touchControls = std::make_unique<TouchControlsPanel>();
    m_layers = std::make_unique<LayersPanel>();
    m_toolbox = std::make_unique<ToolboxPanel>();
    if (m_options.resetLayout) m_layoutBuilt = false;
    return Status::Continue;
}

namespace {
// One folder per running Studio: two Studios (or two tests run at once)
// must not delete each other's pictures.
std::filesystem::path rendererCompareFolder() {
#ifdef _WIN32
    const int pid = _getpid();
#else
    const int pid = static_cast<int>(getpid());
#endif
    std::error_code ec;
    return std::filesystem::temp_directory_path(ec) / std::format("px-studio-renderers-{}", pid);
}
} // namespace

StudioApp::~StudioApp() {
    if (m_project && m_renderer2d) m_startPage.rememberPicture(*this);
    m_gameAudio.reset();
    m_play.reset();
    m_libraryTextures.reset();
    if (!m_options.smokeTest && !m_settingsFile.empty()) (void)m_settings.save(m_settingsFile);
    m_audioDevice.reset();
    m_sounds.reset();
    m_fonts.reset();
    m_avatars.reset();
    m_textures.reset(); // GPU textures before the renderer
    m_accountAvatars.reset();
    m_rendererCompare.cancel();
    if (std::error_code ec; std::filesystem::exists(rendererCompareFolder(), ec)) {
        std::filesystem::remove_all(rendererCompareFolder(), ec);
    }
    for (auto& texture : m_compareTextures) {
        if (texture != render::kNoTexture && m_renderer2d) m_renderer2d->destroyTexture(texture);
        texture = render::kNoTexture;
    }
    if (m_renderer2d) {
        m_startPage.release(*this);
        m_guide.release(*this);
        m_icons.release(*m_renderer2d);
    }
    m_renderer2d.reset();
    if (m_imguiReady) {
        ImGui_ImplSDLRenderer3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
    }
    if (m_sdlRenderer != nullptr) SDL_DestroyRenderer(m_sdlRenderer);
    if (m_gpuDevice != nullptr) SDL_DestroyGPUDevice(m_gpuDevice); // after the SDL renderer that uses it
    if (m_window != nullptr) SDL_DestroyWindow(m_window);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

// The GPU renderer where it runs and was not turned off (docs/gpu-renderer.md),
// on SDL's GPU interface with Dear ImGui's SDL renderer on the same device;
// else the classic renderer.
void StudioApp::startRenderer() {
    const std::string choice = m_options.renderer.empty() ? m_settings.renderer : m_options.renderer;
    if (choice != "classic") {
        m_gpuDevice = platform::GpuRenderer2D::createDevice(m_gpuWhy);
        if (m_gpuDevice != nullptr) {
            m_sdlRenderer = SDL_CreateGPURenderer(m_gpuDevice, m_window);
            if (m_sdlRenderer == nullptr) {
                m_gpuWhy = std::format("the window cannot show it ({})", SDL_GetError());
            } else if (auto gpu = platform::GpuRenderer2D::create(m_gpuDevice, m_sdlRenderer, true, m_gpuWhy)) {
                m_renderer2d = std::move(gpu);
            } else {
                SDL_DestroyRenderer(m_sdlRenderer);
                m_sdlRenderer = nullptr;
            }
            if (m_renderer2d == nullptr) {
                SDL_DestroyGPUDevice(m_gpuDevice);
                m_gpuDevice = nullptr;
            }
        }
    }
    if (m_renderer2d == nullptr) {
        m_sdlRenderer = SDL_CreateRenderer(m_window, nullptr);
        if (m_sdlRenderer == nullptr) {
            log::error("Studio cannot draw its window: {}", SDL_GetError());
            return;
        }
        m_renderer2d = std::make_unique<platform::SdlRenderer2D>(m_sdlRenderer);
    }
    if (m_gpuWhy.empty()) {
        log::info("Renderer: {}", m_renderer2d->name());
    } else {
        log::info("Renderer: {}; the GPU renderer cannot run here: {}", m_renderer2d->name(), m_gpuWhy);
    }
}

// --- Project and scene -----------------------------------------------------------------------------

scene::Scene* StudioApp::activeScene() {
    if (m_play) return &m_play->session().scene();
    if (m_document) return &m_document->sceneForEdit();
    return nullptr;
}

std::vector<scene::Entity> StudioApp::selection() {
    if (!m_document) return {};
    if (!m_play) return m_document->selection();
    std::vector<scene::Entity> out;
    const scene::Scene& running = m_play->session().scene();
    for (const scene::Entity e : m_document->selection()) {
        const Guid id = m_document->scene().get<scene::EntityInfo>(e).id;
        const scene::Entity live = running.findById(id);
        if (!live.isNull()) out.push_back(live);
    }
    return out;
}

scene::Entity StudioApp::primarySelection() {
    if (!m_document) return scene::kNullEntity;
    const scene::Entity e = m_document->primarySelection();
    if (!m_play || e.isNull()) return e;
    const auto* info = m_document->scene().tryGet<scene::EntityInfo>(e);
    return info != nullptr ? m_play->session().scene().findById(info->id) : scene::kNullEntity;
}

void StudioApp::select(scene::Entity entity, editor::SelectMode mode) {
    if (!m_document) return;
    if (m_play) {
        // Map from the running copy back to the edited scene (same ids).
        const auto* info = m_play->session().scene().tryGet<scene::EntityInfo>(entity);
        entity = info != nullptr ? m_document->scene().findById(info->id) : scene::kNullEntity;
    }
    if (entity.isNull()) {
        if (mode == editor::SelectMode::Replace) m_document->clearSelection();
        return;
    }
    m_document->select(entity, mode);
}

void StudioApp::requestOpenProject(const std::filesystem::path& folder) {
    runAfterSaveCheck("open another project", [this, folder] { openProjectNow(folder); });
}

void StudioApp::openProjectNow(const std::filesystem::path& folder) {
    auto project = editor::EditorProject::open(folder);
    if (!project) {
        m_errorModal = project.error().message;
        log::error("{}", project.error().message);
        m_settings.removeRecent(folder);
        return;
    }
    closeProjectNow();
    m_project = std::move(project.value());
    m_textures = std::make_unique<render::TextureCache>(*m_renderer2d, m_project->files(), m_project->assets());
    m_fonts = std::make_unique<render::FontCache>(*m_renderer2d, *m_textures, m_project->files(), m_project->assets());
    m_avatars = std::make_unique<render::AvatarTextures>(*m_renderer2d);
    m_sounds = std::make_unique<audio::SoundLibrary>(m_project->files(), m_project->assets());
    m_settings.addRecent(m_project->root());
    if (!m_settingsFile.empty() && !m_options.smokeTest) (void)m_settings.save(m_settingsFile);
    log::info("Opened project '{}' ({})", m_project->displayName(), toUtf8(m_project->root()));
    (void)m_project->checkScriptsChangedOnDisk(); // remember the current file times
    openSceneNow(m_project->manifest().startScene);
}

std::filesystem::path StudioApp::exampleFolder(project::GameType type) const {
    const auto folder = m_examplesFolder / exampleFolderName(type);
    std::error_code ec;
    return std::filesystem::is_regular_file(folder / "project.json", ec) ? folder : std::filesystem::path();
}

void StudioApp::requestNewProject(const std::filesystem::path& folder, const std::string& name, project::GameType type,
                                  bool fromExample) {
    runAfterSaveCheck("create a project", [this, folder, name, type, fromExample] {
        editor::NewProjectOptions options;
        options.gameType = type;
        if (fromExample) {
            options.templateFolder = exampleFolder(type);
            if (options.templateFolder->empty()) {
                m_errorModal = "The example project for this game type was not found.";
                return;
            }
        }
        auto project = editor::EditorProject::create(folder, name, options);
        if (!project) {
            m_errorModal = project.error().message;
            log::error("{}", project.error().message);
            return;
        }
        log::info("Created project '{}' in {}", name, toUtf8(folder));
        m_settings.newProjectFolder = folder.parent_path();
        project.value().reset();
        openProjectNow(folder);
        if (m_tutorialAfterOpen && m_project) startTutorial();
        m_tutorialAfterOpen = false;
    });
}

void StudioApp::requestNewProjectFromTemplate(const std::filesystem::path& folder, const std::string& name,
                                              const editor::TemplateInfo& info) {
    runAfterSaveCheck("create a project", [this, folder, name, info] {
        if (!m_library) {
            m_errorModal = "Templates need the starter library (the Toolbox), which was not found: " + m_libraryError;
            return;
        }
        auto project = editor::createFromTemplate(folder, name, info, *m_library);
        if (!project) {
            m_errorModal = project.error().message;
            log::error("{}", project.error().message);
            return;
        }
        m_settings.newProjectFolder = folder.parent_path();
        project.value().reset();
        openProjectNow(folder);
    });
}

void StudioApp::requestCloseProject() {
    runAfterSaveCheck("close the project", [this] { closeProjectNow(); });
}

void StudioApp::closeProjectNow() {
    if (m_project) m_startPage.rememberPicture(*this); // for its card on the start page
    m_multiplayer.stop();
    m_gameAudio.reset();
    m_play.reset();
    stopPreview();
    m_mixer->stopAll();
    m_document.reset();
    m_sounds.reset();
    m_shaderEditor->close(*this, true); // before the textures it previews with
    m_normalMaps->close(*this);
    m_fonts.reset();
    m_avatars.reset();
    m_textures.reset();
    m_project.reset();
    m_viewport->resetCamera();
    *m_scripts = ScriptEditorPanel{};
    m_animationEditor->close();
    m_tilesetEditor->close();
    m_graphEditor->close();
    m_playerData.reset(); // saved data belongs to the project being tested
    m_tilesets.reset();
    showProjectSettings = false;
    showTouchControls = false;
    m_touchControls->reload();
    updateTitle();
}

void StudioApp::requestOpenScene(assets::AssetId scene) {
    if (m_document && m_document->assetId() == scene) return;
    runAfterSaveCheck("open another scene", [this, scene] { openSceneNow(scene); });
}

void StudioApp::openSceneNow(assets::AssetId sceneId) {
    if (!m_project) return;
    stopPlay();
    std::vector<std::string> warnings;
    auto scene = m_project->loadScene(sceneId, &warnings);
    if (!scene) {
        m_errorModal = scene.error().message;
        log::error("{}", scene.error().message);
        return;
    }
    for (const auto& w : warnings) log::warn("{}", w);
    m_document = std::make_unique<editor::SceneDocument>(sceneId, std::move(scene.value()));
    m_viewport->resetCamera();
    const auto* entry = m_project->asset(sceneId);
    log::info("Opened scene '{}'", entry != nullptr ? entry->name : sceneId.toString());
    updateTitle();
}

void StudioApp::requestQuit() {
    runAfterSaveCheck("quit", [this] { m_quit = true; });
}

bool StudioApp::hasUnsavedChanges() const {
    if (!m_project) return false;
    return (m_document && m_document->isDirty()) || m_project->anyScriptBufferDirty() || m_project->manifestDirty();
}

std::string StudioApp::unsavedSummary() const {
    std::vector<std::string> parts;
    if (m_document && m_document->isDirty()) {
        const auto* entry = m_project->asset(m_document->assetId());
        parts.push_back(std::format("the scene '{}'", entry != nullptr ? entry->name : "?"));
    }
    if (m_project && m_project->anyScriptBufferDirty()) parts.emplace_back("edited scripts");
    if (m_project && m_project->manifestDirty()) parts.emplace_back("the project settings");
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) out += i + 1 == parts.size() ? " and " : ", ";
        out += parts[i];
    }
    return out;
}

bool StudioApp::saveAll() {
    if (!m_project) return true;
    bool ok = true;
    if (m_document && m_document->isDirty()) {
        if (auto saved = m_document->save(*m_project); !saved) {
            ok = false;
            m_errorModal = saved.error().message;
            log::error("{}", saved.error().message);
        }
    }
    if (auto saved = m_project->saveAllScripts(); !saved) {
        ok = false;
        log::error("{}", saved.error().message);
        notify(saved.error().message, true);
    }
    if (m_project->manifestDirty()) {
        if (auto saved = m_project->saveManifest(); !saved) {
            ok = false;
            log::error("{}", saved.error().message);
            notify(saved.error().message, true);
        }
    }
    if (ok) {
        notify("Saved");
        m_tutorial.notify(editor::TutorialEvent::Saved);
        // A fresh picture for the project's card on the start page (between frames).
        if (!m_prefDir.empty()) defer([this] { m_startPage.rememberPicture(*this); });
    }
    updateTitle();
    return ok;
}

void StudioApp::runDeferred() {
    // Actions may defer more actions; those run next frame.
    std::vector<std::function<void()>> actions = std::move(m_deferred);
    m_deferred.clear();
    for (auto& action : actions) action();
}

void StudioApp::runAfterSaveCheck(std::string actionLabel, std::function<void()> action) {
    if (!hasUnsavedChanges()) {
        defer(std::move(action));
        return;
    }
    m_pending = PendingAction{std::move(actionLabel), std::move(action)};
    m_openSaveModal = true;
}

// --- Play mode ---------------------------------------------------------------------------------------

void StudioApp::startPlay() {
    if (!m_project || !m_document || m_play) return;
    if (m_settings.clearConsoleOnPlay) {
        m_clearedErrors += m_log.count(log::Level::Error);
        m_log.clear();
    }
    // Saved player data (Data.get / Data.set) lasts between plays until the
    // project is closed, so creators can test saving.
    if (!m_playerData) m_playerData = std::make_shared<runtime::PlayerData>();
    runtime::SessionOptions sessionOptions;
    sessionOptions.localData = m_playerData;
    sessionOptions.localAvatar = online::loadSavedAvatar(online::userPlatformDir()); // docs/avatars.md
    auto play = editor::PlayMode::start(*m_project, m_document->scene(), sessionOptions);
    if (!play) {
        log::error("Cannot play: {}", play.error().message);
        notify("Cannot play: " + play.error().message, true);
        return;
    }
    m_play = std::move(play.value());
    stopPreview();
    if (m_sounds) {
        m_sounds->preload();
        m_gameAudio = std::make_unique<audio::GameAudio>(*m_mixer, *m_sounds);
    }
    m_playClock = FixedStepClock(1.0 / m_project->manifest().settings.tickRate);
    m_playBlend.forget();
    m_typingSounds.clear();
    m_playProgress = 1.0f;
    m_bindings = runtime::KeyBindings(m_project->manifest().input, m_play->session().actions());
    m_keysDown = {};
    m_keysPressed = {};
    m_previousHeld = 0;
    m_gameHasFocus = true;
    ImGui::SetWindowFocus(kSceneWindow);
    m_tutorial.notify(editor::TutorialEvent::PlayStarted);
    log::info("Playing '{}'", m_document->scene().name());
    updateTitle();
}

void StudioApp::stopPlay() {
    if (!m_play) return;
    const auto& state = m_play->session().state();
    log::info("Stopped after {:.1f} s: score {}, level complete: {}, {} script errors",
              m_play->session().elapsedSeconds(), state.score, state.levelComplete, state.scriptErrors);
    m_gameAudio.reset(); // fades out what the game played
    m_storeAsks.clear();
    m_playBlend.forget();
    m_playProgress = 1.0f;
    m_play.reset();
    updateTitle();
}

void StudioApp::requestStartPlay() {
    defer([this] { startPlay(); });
}

void StudioApp::requestStopPlay() {
    defer([this] { stopPlay(); });
}

void StudioApp::togglePause() {
    if (m_play) m_play->setPaused(!m_play->paused());
}

void StudioApp::stepOnce() {
    if (!m_play) return;
    m_play->setPaused(true);
    m_play->requestStep();
}

bool StudioApp::smoothMovement() const {
    return m_project && m_project->manifest().settings.display.movementOrLook() == project::Movement::Smooth;
}

void StudioApp::blendPlay(std::optional<runtime::TickBlend::Scope>& scope, scene::Scene& scene) {
    if (m_play && m_playProgress < 1.0f && &scene == &m_play->session().scene()) {
        scope.emplace(m_playBlend, scene, m_playProgress);
    }
}

void StudioApp::advancePlay(double elapsed) {
    if (!m_play) return;
    int steps = m_play->paused() ? 1 : m_playClock.advance(elapsed);
    const bool waiting = !m_storeAsks.empty();
    if (waiting) steps = 0; // the game waits for the answer
    // Smooth movement: pictures between ticks (as px-player draws them).
    const bool betweenTicks = smoothMovement() && !m_play->paused();
    if (!betweenTicks) {
        m_playProgress = 1.0f;
    } else if (!waiting) {
        m_playProgress = static_cast<float>(std::clamp(m_playClock.alpha(), 0.0, 1.0));
    }
    for (int i = 0; i < steps; ++i) {
        std::uint32_t held = 0;
        std::uint32_t tapped = 0;
        if (m_gameHasFocus) {
            tapped = m_bindings.heldActions(m_keysPressed);
            held = m_bindings.heldActions(m_keysDown) | tapped;
        }
        tapped |= m_uiClicked;
        held |= m_uiHeld | m_uiClicked;
        m_uiClicked = 0;
        m_keysPressed = {};
        const runtime::InputFrame frame{held, (held & ~m_previousHeld) | tapped};
        if (betweenTicks && i + 1 == steps) m_playBlend.remember(m_play->session().scene());
        if (!m_play->advance(frame)) break; // paused
        m_previousHeld = held;
        if (m_gameAudio) m_gameAudio->play(m_play->session().sounds(), m_play->session().scene());
        for (const auto& event : m_play->session().events()) {
            if (event.type == runtime::GameEvent::Type::LevelCompleted) {
                log::info("Level complete after {:.2f} s: {}", m_play->session().elapsedSeconds(), event.text);
                m_tutorial.notify(editor::TutorialEvent::LevelCompleted);
            } else if (event.type == runtime::GameEvent::Type::PlayerRespawned) {
                log::info("Player fell and respawned");
            }
        }
    }
    // Chat (docs/chat.md): what the game's scripts and you say shows in Output.
    for (const auto& d : m_play->session().takeChat()) {
        log::info("Chat: {}{}{}", d.line.name, d.line.name.empty() ? "" : ": ", d.line.text);
    }
    for (auto& prompt : m_play->session().takePurchasePrompts()) {
        log::info("The game asks the player to buy {} for {} Pixels", prompt.name, prompt.price);
        m_storeAsks.push_back(std::move(prompt));
    }
    for (const auto& notice : m_play->session().takePurchaseNotices()) log::info("{}", notice.text);
    if (m_gameAudio) {
        const Vec2i res = m_project->manifest().settings.display.virtualResolution;
        const scene::Scene& scene = m_play->session().scene();
        // Letters typing out make their sound (docs/text.md#typing-out).
        std::vector<runtime::SoundEvent> typing;
        m_typingSounds.update(scene, m_play->session().elapsedSeconds(), typing);
        if (!typing.empty()) m_gameAudio->play(typing, scene);
        m_gameAudio->update(scene, m_play->session().musicFor(runtime::kNoPlayer),
                            audio::listenerForScene(scene, {static_cast<float>(res.x), static_cast<float>(res.y)}));
    }
}

void StudioApp::previewSound(assets::AssetId sound) {
    stopPreview();
    if (!m_sounds) return;
    auto loaded = m_sounds->get(sound);
    if (!loaded) {
        notify("This sound cannot be played (see the Console)", true);
        return;
    }
    m_previewVoice = m_mixer->play(std::move(loaded), {});
    m_previewSound = sound;
}

void StudioApp::stopPreview() {
    if (m_previewVoice != audio::kNoVoice) m_mixer->stop(m_previewVoice, 0.05f);
    m_previewVoice = audio::kNoVoice;
    m_previewSound = {};
}

bool StudioApp::previewing(assets::AssetId sound) const {
    return m_previewVoice != audio::kNoVoice && m_previewSound == sound && m_mixer->isPlaying(m_previewVoice);
}

// --- Misc commands -------------------------------------------------------------------------------------

void StudioApp::openScript(assets::AssetId script, int line) {
    const auto* entry = m_project ? m_project->asset(script) : nullptr;
    if (entry != nullptr && entry->type == assets::AssetType::Graph) {
        m_graphEditor->open(*this, script);
    } else {
        m_scripts->open(*this, script, line);
    }
}

void StudioApp::openAnimation(assets::AssetId clip) { m_animationEditor->open(*this, clip); }

void StudioApp::openTileset(assets::AssetId tileset) { m_tilesetEditor->open(*this, tileset); }

void StudioApp::openShader(assets::AssetId shader) { m_shaderEditor->open(*this, shader); }

void StudioApp::openNormalMap(assets::AssetId picture, scene::Entity target) {
    m_normalMaps->open(*this, picture, target);
}

void StudioApp::editTileProperties(assets::AssetId texture, Vec2 tileSize) {
    if (!m_project) return;
    auto id = m_project->createTileset(texture, tileSize);
    if (!id) {
        notify(id.error().message, true);
        return;
    }
    tilesetsChanged();
    openTileset(id.value());
}

const project::Tileset* StudioApp::tilesetFor(assets::AssetId texture, Vec2 tileSize) {
    const project::TilesetLibrary* library = tilesets();
    return library != nullptr ? library->forTexture(texture, tileSize) : nullptr;
}

const project::TilesetLibrary* StudioApp::tilesets() {
    if (!m_project) return nullptr;
    if (!m_tilesets) {
        auto loaded = m_project->buildTilesetLibrary();
        m_tilesets = loaded ? loaded.value() : std::make_shared<const project::TilesetLibrary>();
    }
    return m_tilesets.get();
}

void StudioApp::useAnimation(assets::AssetId clip, scene::Entity entity) {
    if (!m_project || !m_document || m_play || !m_document->scene().isAlive(entity)) return;
    auto loaded = m_project->loadAnimation(clip);
    if (!loaded) {
        notify(loaded.error().message, true);
        return;
    }
    const auto* animator = scene::findComponentType("Animator");
    m_document->beginEdit("Use Animation");
    if (m_document->scene().tryGet<scene::Animator>(entity) == nullptr) {
        if (auto added = m_document->addComponent(entity, *animator); !added) {
            m_document->cancelEdit();
            notify(added.error().message, true);
            return;
        }
    }
    scene::Scene& scene = m_document->sceneForEdit();
    auto& a = scene.get<scene::Animator>(entity);
    // A character gets the clip as its idle animation; anything else plays it always.
    const bool character = scene.tryGet<scene::PlatformerController>(entity) != nullptr ||
                           scene.tryGet<scene::TopDownController>(entity) != nullptr;
    (character ? a.idle : a.clip) = clip;
    if (auto* sprite = scene.tryGet<scene::Sprite>(entity); sprite != nullptr && !loaded.value().frames.empty()) {
        sprite->texture = loaded.value().texture;
        sprite->source = loaded.value().frames.front();
    }
    m_document->markChanged();
    m_document->endEdit();
    m_document->select(entity);
    const auto* entry = m_project->asset(clip);
    notify(std::format("{} plays {}{}", scene.get<scene::EntityInfo>(entity).name, entry != nullptr ? entry->name : "it",
                       character ? " when standing still (set run, jump and fall in Properties)" : ""));
}

namespace {

bool nameContains(const std::string& name, std::string_view word) {
    std::string lower = name;
    for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return lower.find(word) != std::string::npos;
}

} // namespace

assets::AssetId StudioApp::defaultTexture(editor::EntityPreset preset) const {
    if (!m_project) return {};
    std::string_view prefer;
    bool avoidTiles = false;
    switch (preset) {
        case editor::EntityPreset::Player: prefer = "player"; break;
        case editor::EntityPreset::TopDownPlayer: prefer = "hero"; break;
        case editor::EntityPreset::Tilemap: prefer = "tile"; break;
        case editor::EntityPreset::SolidBlock: prefer = "platform"; break;
        default: avoidTiles = true; break;
    }
    assets::AssetId first;
    assets::AssetId fallback;
    for (const auto& e : m_project->assets().entries()) {
        if (e.type != assets::AssetType::Texture) continue;
        if (!prefer.empty() && nameContains(e.name, prefer)) return e.id;
        if (fallback.isNil()) fallback = e.id;
        if (first.isNil() && !(avoidTiles && nameContains(e.name, "tile"))) first = e.id;
    }
    return first.isNil() ? fallback : first;
}

scene::Entity StudioApp::createEntity(editor::EntityPreset preset, scene::Entity parent) {
    if (!m_document || m_play) return scene::kNullEntity;
    const scene::Scene& sc = m_document->scene();
    const Vec2 at = parent.isNull() ? newEntityPosition() : sc.worldPosition(parent);
    const bool topDown = gameType() == project::GameType::TopDown;
    if (preset == editor::EntityPreset::Player) {
        // The library's ready-made player for this kind of game, art included.
        if (const int object = libraryPlayerObject(); object >= 0 && m_library && m_project) {
            auto inserted = editor::insertLibraryObject(*m_project, *m_document, *m_library,
                                                        static_cast<std::size_t>(object), at, parent);
            if (inserted && !inserted->empty()) {
                assetsChanged();
                return inserted->front();
            }
        }
        if (topDown) preset = editor::EntityPreset::TopDownPlayer;
    }
    if (preset == editor::EntityPreset::Tilemap && parent.isNull() && defaultTexture(preset).isNil() && m_library &&
        m_project) {
        // No tileset in the project yet: start with the library's one for this kind of game.
        for (const auto& asset : m_library->manifest().assets) {
            if (!asset.isTileset() || !asset.fits(gameType())) continue;
            auto map = editor::insertLibraryImage(*m_project, *m_document, *m_library, asset.entry.id, at);
            if (map) {
                assetsChanged();
                return map.value();
            }
            break;
        }
    }
    const bool usesTexture = preset == editor::EntityPreset::Sprite || preset == editor::EntityPreset::Tilemap ||
                             preset == editor::EntityPreset::SolidBlock || preset == editor::EntityPreset::Player ||
                             preset == editor::EntityPreset::TopDownPlayer;
    const assets::AssetId texture = usesTexture ? defaultTexture(preset) : assets::AssetId{};
    m_document->beginEdit(std::format("Create {}", editor::presetName(preset)));
    const scene::Entity e = m_document->createEntity(preset, {}, parent, at, texture);
    if (!e.isNull() && !texture.isNil() && m_textures) {
        // Size the sprite like its image (in game pixels: a picture with more
        // detail is drawn smaller); tilemaps get the tileset's column count.
        const Vec2i size = m_renderer2d->textureSize(m_textures->get(texture));
        const auto detail = static_cast<float>(m_project->assets().detailOf(texture));
        scene::Scene& edit = m_document->sceneForEdit();
        if (size.x > 0 && size.y > 0) {
            const bool player =
                preset == editor::EntityPreset::Player || preset == editor::EntityPreset::TopDownPlayer;
            if (auto* sprite = edit.tryGet<scene::Sprite>(e); sprite && !player) {
                sprite->size = {static_cast<float>(size.x) / detail, static_cast<float>(size.y) / detail};
                if (auto* box = edit.tryGet<scene::BoxCollider>(e); box && preset == editor::EntityPreset::SolidBlock) {
                    box->size = sprite->size;
                }
            }
            if (auto* map = edit.tryGet<scene::Tilemap>(e)) {
                map->tilesetColumns =
                    std::max(1, static_cast<int>(static_cast<float>(size.x) / (map->tileSize.x * detail)));
            }
            m_document->markChanged();
        }
    }
    // A tilemap's position is its top-left corner: centre the map in the view
    // and put its corner on a grid line, so tiles line up with the grid.
    if (const auto* map = e.isNull() ? nullptr : m_document->scene().tryGet<scene::Tilemap>(e); map && parent.isNull()) {
        Vec2 corner = m_viewport->viewCenter() - Vec2{static_cast<float>(map->width) * map->tileSize.x * 0.5f,
                                                      static_cast<float>(map->height) * map->tileSize.y * 0.5f};
        if (m_settings.snapToGrid) corner = editor::snapToGrid(corner, m_settings.gridSize);
        m_document->sceneForEdit().setWorldPosition(e, corner);
        m_document->markChanged();
    }
    m_document->endEdit();
    return e;
}

Vec2 StudioApp::placeOnGrid(Vec2 world) const {
    if (!m_settings.snapToGrid) return world;
    // The centre of the grid cell, where a sprite of the grid's size lines up with tiles.
    const float g = m_settings.gridSize;
    return {std::floor(world.x / g) * g + g * 0.5f, std::floor(world.y / g) * g + g * 0.5f};
}

Vec2 StudioApp::newEntityPosition() const { return placeOnGrid(m_viewport->viewCenter()); }

void StudioApp::frameSelection() { m_viewport->frameSelection(*this); }

void StudioApp::drawEntityMenu(scene::Entity entity) { m_hierarchy->drawEntityMenu(*this, entity); }

scene::Entity StudioApp::createScriptItem(scene::Entity parent, const std::string& name, bool module) {
    if (!m_document || !m_project || m_play) return scene::kNullEntity;
    const scene::ServiceKind where =
        parent.isNull() ? scene::ServiceKind::World : scene::serviceOf(m_document->scene(), parent);
    const auto kind = module                                      ? editor::ScriptTemplate::Module
                      : where == scene::ServiceKind::ServerScripts ? editor::ScriptTemplate::Server
                      : scene::isClientService(where)              ? editor::ScriptTemplate::Client
                                                                   : editor::ScriptTemplate::Behaviour;
    auto script = m_project->createScript(name, kind);
    if (!script) {
        notify(script.error().message, true);
        return scene::kNullEntity;
    }
    assetsChanged();
    const scene::Entity item = m_document->createScriptItem(script.value(), name, parent, module);
    if (item.isNull()) {
        notify("Scripts cannot go there", true);
        return item;
    }
    openScript(script.value());
    revealInExplorer(item);
    return item;
}

void StudioApp::askNewScript(scene::Entity parent, bool module) {
    if (m_document && !m_play) m_hierarchy->askScriptName(parent, module, m_document->scene());
}

void StudioApp::revealInExplorer(scene::Entity entity) {
    if (m_document && m_document->scene().isAlive(entity)) m_hierarchy->reveal(m_document->scene(), entity);
}

void StudioApp::importFiles(const std::vector<std::filesystem::path>& files) {
    if (!m_project) {
        notify("Open a project before importing files", true);
        return;
    }
    int imported = 0;
    for (const auto& file : files) {
        std::string ext = toUtf8(file.extension());
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext == ".ttf" || ext == ".otf" || ext == ".ttc") {
            // Fonts are baked at a size first: ask for it.
            prepareFontImport(file);
            m_openFontModal = true;
            // Fonts follow the game's look: smooth with 2x detail in a smooth game.
            const bool smoothLook = m_project && m_project->manifest().settings.display.look == project::Look::Smooth;
            m_fontSmooth = smoothLook;
            m_fontDetail = smoothLook ? 2 : 1;
            continue;
        }
        auto id = m_project->importFile(file);
        if (!id) {
            log::error("{}", id.error().message);
            notify(id.error().message, true);
        } else {
            ++imported;
        }
    }
    if (imported > 0) {
        assetsChanged();
        notify(std::format("Imported {} file{}", imported, imported == 1 ? "" : "s"));
    }
}

void StudioApp::prepareFontImport(const std::filesystem::path& file) {
    m_fontToImport = file;
    const auto& sets = fontbake::characterSets();
    m_fontSets.assign(sets.size(), 0);
    m_fontSets[0] = 1; // Latin, Greek and Cyrillic
    m_fontSetCounts.clear();
    m_fontEverything = false;
    m_fontUsedCharacters = m_project ? m_project->charactersUsed() : std::vector<char32_t>{};
    m_fontUsedInFont = 0;
    std::ifstream in(file, std::ios::binary);
    if (!in) return;
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (auto has = fontbake::fontHasCharacters(bytes, m_fontUsedCharacters)) m_fontUsedInFont = *has;
    // A game with words in other writing systems keeps their characters (a few
    // hundred Chinese characters rather than thousands).
    m_fontUsed = m_fontUsedInFont > 0;
    auto counts = fontbake::charactersInSets(bytes);
    if (!counts) return;
    m_fontSetCounts = std::move(counts.value());
    // Tick what the font is made for: a set it has a good part of (an Arabic font often has few
    // Latin letters: those are kept only if it has most of them).
    for (std::size_t i = 0; i < sets.size(); ++i) {
        std::size_t size = 0;
        for (const auto& [first, last] : sets[i].ranges)
            if (!fontbake::sharedCharacters(first, last)) size += last - first + 1;
        // Big sets (thousands of Chinese characters) only when asked.
        m_fontSets[i] = !sets[i].big && m_fontSetCounts[i] * 3 >= size ? 1 : 0;
    }
    if (std::none_of(m_fontSets.begin(), m_fontSets.end(), [](char c) { return c != 0; })) m_fontSets[0] = 1;
}

void StudioApp::assetsChanged() {
    // GPU textures may already be in this frame's draw list; free them between frames.
    defer([this] {
        if (m_fonts) m_fonts->clear();
        if (m_textures) m_textures->clear();
    });
    // Sounds are read again when next played (one may have been replaced).
    if (m_project && !m_play) {
        stopPreview();
        m_sounds = std::make_unique<audio::SoundLibrary>(m_project->files(), m_project->assets());
    }
    if (m_project) m_project->refreshScripts();
    m_tilesets.reset();
}

int StudioApp::libraryPlayerObject() const {
    if (!m_library) return -1;
    const auto& objects = m_library->manifest().objects;
    for (std::size_t i = 0; i < objects.size(); ++i) {
        if (objects[i].category == "Characters" && objects[i].fits(gameType())) return static_cast<int>(i);
    }
    return -1;
}

void StudioApp::insertLibraryObject(std::size_t index, std::optional<Vec2> at) {
    if (!m_library || !m_project || !m_document || m_play) return;
    const Vec2 position = at ? placeOnGrid(*at) : newEntityPosition();
    auto inserted = editor::insertLibraryObject(*m_project, *m_document, *m_library, index, position);
    if (!inserted) {
        notify(inserted.error().message, true);
        return;
    }
    assetsChanged();
}

void StudioApp::insertLibraryImage(const assets::AssetId& image, std::optional<Vec2> at) {
    if (!m_library || !m_project || !m_document || m_play) return;
    const Vec2 position = at ? placeOnGrid(*at) : newEntityPosition();
    auto inserted = editor::insertLibraryImage(*m_project, *m_document, *m_library, image, position);
    if (!inserted) {
        notify(inserted.error().message, true);
        return;
    }
    assetsChanged();
}

void StudioApp::attachLibraryScript(const assets::AssetId& script, scene::Entity entity) {
    if (!m_library || !m_project || !m_document || m_play) return;
    if (entity.isNull()) {
        notify("Select an entity first, then add the behaviour to it", true);
        return;
    }
    if (auto attached = editor::attachLibraryScript(*m_project, *m_document, *m_library, script, entity); !attached) {
        notify(attached.error().message, true);
        return;
    }
    assetsChanged();
    const auto* entry = m_project->asset(script);
    notify(std::format("Added {} to {}", entry != nullptr ? entry->name : "the behaviour",
                       m_document->scene().get<scene::EntityInfo>(entity).name));
}

bool StudioApp::addComponent(scene::Entity entity, const scene::ComponentInfo& component) {
    if (!m_document || m_play) return false;
    std::vector<std::string_view> had;
    for (const scene::ComponentInfo& c : scene::componentTypes()) {
        if (c.has(m_document->scene(), entity)) had.push_back(c.name);
    }
    m_document->beginEdit(std::format("Add {}", component.name)); // one undo step
    const auto added = m_document->addComponent(entity, component);
    if (added) {
        for (const scene::ComponentInfo& c : scene::componentTypes()) {
            const bool isNew = c.has(m_document->scene(), entity) && std::ranges::find(had, c.name) == had.end();
            if (isNew && editor::canFitCollider(c.name) &&
                m_document->scene().tryGet<scene::Sprite>(entity) != nullptr) {
                fitCollider(entity, c.name);
            }
            if (isNew && c.name == "SpriteAnimation") {
                // It starts with the picture as it is for its one frame: a level with an animation of none would not
                // load again.
                scene::Scene& scene = m_document->sceneForEdit();
                Rect frame{0, 0, 16, 16};
                if (const auto* sprite = scene.tryGet<scene::Sprite>(entity); sprite != nullptr && m_textures) {
                    const Vec2i size = m_renderer2d->textureSize(m_textures->get(sprite->texture));
                    if (sprite->source.w > 0.0f && sprite->source.h > 0.0f) {
                        frame = sprite->source;
                    } else if (!sprite->texture.isNil() && size.x > 0 && size.y > 0) {
                        frame = {0, 0, static_cast<float>(size.x), static_cast<float>(size.y)};
                    }
                }
                scene.get<scene::SpriteAnimation>(entity).frames = {frame};
                m_document->markChanged();
            }
        }
    }
    m_document->endEdit();
    if (!added) notify(added.error().message, true);
    return added.ok();
}

void StudioApp::groupSelection() {
    if (!m_document || m_play || m_document->selection().empty()) return;
    if (auto group = m_document->groupSelection(); !group) notify(group.error().message, true);
}

void StudioApp::fitCollider(scene::Entity entity, std::string_view component) {
    if (!m_document || m_play || !m_textures) return;
    const auto* sprite = m_document->scene().tryGet<scene::Sprite>(entity);
    std::vector<render::Outline> outlines;
    if (sprite != nullptr && !sprite->texture.isNil()) {
        outlines = m_textures->pictureOutlines(sprite->texture, sprite->source);
    }
    if (auto fitted = editor::fitCollider(*m_document, entity, component, outlines); !fitted) {
        notify(fitted.error().message, true);
    }
}

void StudioApp::applyLibraryShader(const assets::AssetId& shader, scene::Entity entity) {
    if (!m_library || !m_project || !m_document || m_play) return;
    if (auto applied = editor::applyLibraryShader(*m_project, *m_document, *m_library, shader, entity); !applied) {
        notify(applied.error().message, true);
        return;
    }
    assetsChanged();
    const auto* entry = m_project->asset(shader);
    notify(std::format("{} now draws with the {} shader", m_document->scene().get<scene::EntityInfo>(entity).name,
                       entry != nullptr ? entry->name : "new"));
}

void StudioApp::addEffectLook(std::size_t index) {
    if (!m_document || m_play) return;
    const scene::Entity effect = editor::addEffectLook(*m_document, index);
    if (effect.isNull()) return;
    revealInExplorer(effect);
    // Seen at once while editing (docs/screen-effects.md#in-studio).
    m_settings.showEffects = true;
    notify(
        std::format("Added the {} screen effect; its settings are in Properties", editor::effectLooks()[index].name));
}

void StudioApp::placePrefab(const assets::AssetId& prefab, std::optional<Vec2> at, scene::Entity parent) {
    if (!m_project || !m_document || m_play) return;
    Vec2 position = at ? placeOnGrid(*at) : newEntityPosition();
    if (!at && !parent.isNull()) position = m_document->scene().worldPosition(parent);
    auto placed = editor::placePrefab(*m_project, *m_document, prefab, position, parent);
    if (!placed) notify(placed.error().message, true);
}

void StudioApp::selectPrefabInstances(const assets::AssetId& prefab) {
    if (!m_document) return;
    const auto instances = project::findInstances(m_document->scene(), prefab);
    m_document->setSelection(instances);
    const auto* entry = m_project ? m_project->asset(prefab) : nullptr;
    notify(std::format("{} cop{} of {} in this scene", instances.size(), instances.size() == 1 ? "y" : "ies",
                       entry != nullptr ? entry->name : "the prefab"));
}

void StudioApp::requestSaveAsPrefab(scene::Entity entity) {
    if (!m_document || m_play || !m_document->scene().isAlive(entity)) return;
    m_savePrefabEntity = m_document->scene().get<scene::EntityInfo>(entity).id;
    m_savePrefabName = m_document->scene().get<scene::EntityInfo>(entity).name;
    m_openSavePrefab = true;
}

void StudioApp::applyToPrefab(scene::Entity instanceRoot) {
    if (!m_project || !m_document || m_play) return;
    auto applied = editor::applyToPrefab(*m_project, *m_document, instanceRoot);
    if (!applied) {
        notify(applied.error().message, true);
        return;
    }
    const auto& report = applied.value();
    std::string text = std::format("Prefab saved; {} other cop{} updated", report.instancesUpdated,
                                   report.instancesUpdated == 1 ? "y" : "ies");
    if (!report.filesUpdated.empty()) text += std::format(" ({} other file(s) saved)", report.filesUpdated.size());
    if (!report.warnings.empty()) text += " - see Output for warnings";
    notify(text, !report.warnings.empty());
    assetsChanged();
}

void StudioApp::revertToPrefab(scene::Entity instanceRoot) {
    if (!m_project || !m_document || m_play) return;
    if (auto reverted = editor::revertToPrefab(*m_project, *m_document, instanceRoot); !reverted) {
        notify(reverted.error().message, true);
    }
}

void StudioApp::notify(std::string text, bool error) {
    const double now = static_cast<double>(SDL_GetTicksNS()) * 1.0e-9;
    m_toasts.push_back({std::move(text), error, now + (error ? 6.0 : 2.5)});
    if (m_toasts.size() > 4) m_toasts.erase(m_toasts.begin());
}

void StudioApp::openPath(const std::filesystem::path& path) {
    std::string url = "file://" + toUtf8(std::filesystem::absolute(path));
#ifdef _WIN32
    std::replace(url.begin(), url.end(), '\\', '/');
    if (url.size() > 7 && url[7] != '/') url.insert(7, "/");
#endif
    if (!SDL_OpenURL(url.c_str())) notify(std::format("Could not open {}: {}", toUtf8(path), SDL_GetError()), true);
}

void StudioApp::openGuide(std::string_view name) {
    m_guide.open(std::string(name));
    if (m_project) {
        m_showGuide = true;
        m_focusGuide = true;
    } else {
        m_startPage.showGuide(); // the start page's Learn shows it
    }
}

void StudioApp::chooseLayout(const std::string& name) {
    m_settings.layout = name;
    m_options.resetLayout = true;
    m_layoutBuilt = false;
}

void StudioApp::openPlatformPanel() { m_platformPanel->open(); }

void StudioApp::showToolboxCategory(std::string category) {
    m_settings.showToolbox = true;
    m_toolbox->showCategory(std::move(category));
    ImGui::SetWindowFocus(kToolboxWindow);
}

void StudioApp::setTheme(ui::Theme theme) {
    // Applied between frames: Dear ImGui's style must not change while it draws.
    defer([this, theme] {
        ui::applyTheme(theme, m_uiScale);
        m_settings.theme = std::string(ui::themeName(theme));
        saveSettings();
    });
}

void StudioApp::saveSettings() {
    if (!m_settingsFile.empty() && !m_options.smokeTest) (void)m_settings.save(m_settingsFile);
}

void StudioApp::updateTitle() {
    std::string title = std::format("{} Studio", version::productName);
    if (m_project) {
        title = std::format("{} - {}", m_project->displayName(), title);
        if (m_document) {
            const auto* entry = m_project->asset(m_document->assetId());
            title = std::format("{}{} - {}", entry != nullptr ? entry->name : "?", hasUnsavedChanges() ? " *" : "", title);
        }
        if (m_play) title = "[Playing] " + title;
    }
    if (title != m_title) {
        m_title = title;
        SDL_SetWindowTitle(m_window, m_title.c_str());
    }
}

// --- Events ---------------------------------------------------------------------------------------------

StudioApp::Status StudioApp::handleEvent(const SDL_Event& event) {
    ImGui_ImplSDL3_ProcessEvent(&event);
    switch (event.type) {
        case SDL_EVENT_QUIT:
            requestQuit();
            break;
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            if (event.window.windowID == SDL_GetWindowID(m_window)) requestQuit();
            break;
        case SDL_EVENT_KEY_DOWN: {
            const Key key = platform::keyFromScancode(event.key.scancode);
            if (key != Key::Unknown) {
                if (!event.key.repeat) m_keysPressed[static_cast<std::size_t>(key)] = true;
                m_keysDown[static_cast<std::size_t>(key)] = true;
            }
            break;
        }
        case SDL_EVENT_KEY_UP: {
            const Key key = platform::keyFromScancode(event.key.scancode);
            if (key != Key::Unknown) m_keysDown[static_cast<std::size_t>(key)] = false;
            break;
        }
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            m_keysDown = {};
            break;
        case SDL_EVENT_DROP_FILE:
            if (event.drop.data != nullptr) importFiles({fromUtf8(event.drop.data)});
            break;
        default:
            break;
    }
    return m_quit ? Status::Success : Status::Continue;
}

// --- Frame ----------------------------------------------------------------------------------------------

StudioApp::Status StudioApp::iterate() {
    const double now = static_cast<double>(SDL_GetTicksNS()) * 1.0e-9;
    double elapsed = now - m_lastTime;
    m_lastTime = now;
    if (m_options.smokeTest) {
        if (!m_watchdog) m_watchdog.emplace(std::chrono::seconds(100), "Studio's smoke test");
        m_watchdog->beat();
        elapsed = 1.0 / 60.0; // deterministic: one tick per frame
        // The smooth movement step (frames 58-62) needs a picture half way
        // between ticks: frame 60 runs 1.5 ticks' time and frame 62 half a
        // tick's, so every frame still runs one tick.
        if (m_frame == 60) elapsed = 1.5 / 60.0;
        if (m_frame == 62) elapsed = 0.5 / 60.0 + 1.0e-9;
    }

    handleDialogResults();
    runDeferred();
    m_scriptPollTimer += elapsed;
    if (m_project && m_scriptPollTimer > 1.0) {
        m_scriptPollTimer = 0.0;
        if (m_project->checkScriptsChangedOnDisk()) log::info("Scripts changed on disk; recompiled");
    }
    // Scripts are checked knowing the open scene's module scripts (require finds them by name).
    if (m_project && m_document) {
        scripting::ModuleList modules;
        for (const scene::Entity e : m_document->scene().entities()) {
            const auto* module = m_document->scene().tryGet<scene::ModuleScript>(e);
            if (module == nullptr) continue;
            const std::string& name = m_document->scene().get<scene::EntityInfo>(e).name;
            if (std::none_of(modules.begin(), modules.end(), [&](const auto& m) { return m.first == name; })) {
                modules.emplace_back(name, module->script);
            }
        }
        m_project->setModules(std::move(modules));
        // Scripts on the player's own items are checked as client scripts (docs/client-scripts.md).
        const scene::Scene& sc = m_document->scene();
        const scene::ServiceIndex index(sc);
        std::set<assets::AssetId> client;
        for (const scene::Entity e : sc.entities()) {
            const auto* scripts = sc.tryGet<scene::Scripts>(e);
            if (scripts == nullptr || !scene::isClientService(index.serviceOf(e))) continue;
            for (const auto& attached : scripts->items) client.insert(attached.script);
        }
        const auto table = [&](scene::ModuleScope scope) {
            auto found = scene::moduleScripts(sc, scope);
            return found ? scripting::ModuleList(found->begin(), found->end()) : scripting::ModuleList{};
        };
        m_project->setClientScripts(std::move(client), table(scene::ModuleScope::Client), table(scene::ModuleScope::Server));
    }
    advancePlay(elapsed);
    m_multiplayer.update();
    m_rendererCompare.update();

    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    if (m_options.smokeTest) m_sharedIds.beginFrame();
    drawUi();
    if (m_options.smokeTest) {
        for (const std::string& wrong : m_sharedIds.endFrame())
            log::error("Smoke test: {}", wrong);
    }
    if (m_options.smokeTest && !m_options.picturePath.empty() && m_frame == 2) {
        const std::vector<std::uint8_t> png = PlatformPanel::capturePicture(*this);
        std::ofstream out(m_options.picturePath, std::ios::binary);
        out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
        if (png.empty() || !out) log::error("Smoke test: the catalog picture could not be made");
    }
    if (m_options.smokeTest) runSmokeTest();
    ImGui::Render();

    const ImGuiIO& io = ImGui::GetIO();
    SDL_SetRenderTarget(m_sdlRenderer, nullptr);
    SDL_SetRenderScale(m_sdlRenderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
    SDL_SetRenderDrawColorFloat(m_sdlRenderer, 0.08f, 0.09f, 0.10f, 1.0f);
    SDL_RenderClear(m_sdlRenderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), m_sdlRenderer);
    // At the end, or when it fails (to see why).
    if (m_options.smokeTest && m_smokeStep < 0 && !m_options.screenshotPath.empty()) {
        saveScreenshot(m_options.screenshotPath);
    }
    if (m_options.smokeTest && m_frame == m_scriptShotFrame) {
        saveScreenshot(m_options.scriptScreenshotPath.empty() ? m_options.explorerScreenshotPath
                                                              : m_options.scriptScreenshotPath);
    }
    if (m_options.smokeTest && m_frame == 3 && !m_options.welcomeScreenshotPath.empty()) {
        saveScreenshot(m_options.welcomeScreenshotPath);
    }
    SDL_RenderPresent(m_sdlRenderer);
    ++m_frame;
    updateTitle();

    if (m_options.smokeTest && m_smokeStep == -1) {
        const std::size_t errors = m_clearedErrors + m_log.count(log::Level::Error);
        if (errors > 0) {
            log::error("Smoke test: {} error(s) were logged", errors);
            return Status::Failure;
        }
        log::info("Smoke test passed");
        return Status::Success;
    }
    if (m_options.smokeTest && m_smokeStep == -2) return Status::Failure;
    return m_quit ? Status::Success : Status::Continue;
}

void StudioApp::handleDialogResults() {
    for (auto& result : m_dialogs.poll()) {
        if (!result.error.empty()) {
            log::warn("The system file dialog is not available ({}); type the path instead", result.error);
            notify("The file dialog is not available; type the path instead", true);
            continue;
        }
        if (result.paths.empty()) continue; // cancelled
        switch (result.purpose) {
            case FileDialogs::Purpose::OpenProjectFolder: requestOpenProject(result.paths.front()); break;
            case FileDialogs::Purpose::NewProjectParent: m_newParent = toUtf8(result.paths.front()); break;
            case FileDialogs::Purpose::ImportAssets: importFiles(result.paths); break;
        }
    }
}

void StudioApp::drawUi() {
    entityShortcuts = false; // set by the hierarchy and scene view when they have focus
    drawMenuBar();
    drawHelpLine(*this);
    if (!m_project) {
        m_startPage.draw(*this);
        m_platformPanel->draw(*this);
    } else {
        m_ribbon.draw(*this);
        const ImGuiID dockspace = ImGui::GetID(kDockSpace);
        if (!m_layoutBuilt) {
            // Rebuild when asked, when nothing is saved, or when the saved
            // layout predates the current defaults (panels were renamed).
            if (m_options.resetLayout || ImGui::DockBuilderGetNode(dockspace) == nullptr ||
                m_settings.layoutVersion != kLayoutVersion) {
                // 0.18 showed the Help panel beside Output; it now opens only when asked for.
                if (m_settings.layoutVersion == 4) m_settings.showHelp = false;
                // (6: Output under the Scene view again, between the side columns.)
                for (bool* shown : {&m_settings.showExplorer, &m_settings.showProperties, &m_settings.showToolbox,
                                    &m_settings.showAssets, &m_settings.showOutput}) {
                    *shown = true; // a new layout has every panel
                }
                buildDefaultLayout(dockspace);
                m_settings.layoutVersion = kLayoutVersion;
                m_options.resetLayout = false;
                if (!m_settingsFile.empty() && !m_options.smokeTest) (void)m_settings.save(m_settingsFile);
            }
            m_layoutBuilt = true;
        }
        // Each panel closes with the x on its tab (not a second x at the end of the tab row).
        ImGui::DockSpaceOverViewport(dockspace, ImGui::GetMainViewport(),
                                     static_cast<ImGuiDockNodeFlags>(ImGuiDockNodeFlags_NoCloseButton));
        m_hierarchy->draw(*this);
        m_inspector->draw(*this);
        m_viewport->draw(*this);
        m_toolbox->draw(*this);
        m_assets->draw(*this);
        m_console->draw(*this);
        m_scripts->draw(*this);
        m_animationEditor->draw(*this);
        m_tilesetEditor->draw(*this);
        m_shaderEditor->draw(*this);
        m_normalMaps->draw(*this);
        m_graphEditor->draw(*this);
        m_platformPanel->draw(*this);
        m_help.draw(*this);
        drawGuidePanel();
        drawTutorial();
        if (showProjectSettings) m_projectSettings->draw(*this, showProjectSettings);
        if (showTouchControls) m_touchControls->draw(*this, showTouchControls);
        if (showLayers) m_layers->draw(*this, showLayers);
        if (showRendererCompare) drawRendererComparison();
        if (showDemoWindow) ImGui::ShowDemoWindow(&showDemoWindow);
    }
    handleShortcuts();
    drawModals();
    drawStatusToasts();
}

void StudioApp::buildDefaultLayout(unsigned int dockspace) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::DockBuilderRemoveNode(dockspace);
    ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspace, viewport->WorkSize);
    ImGuiID center = dockspace;
    // The side columns run the full height; Output sits under the Scene view between them.
    if (m_settings.layout == "classic") {
        // Explorer left, Properties right, Toolbox and Assets tabbed with Explorer.
        const ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.17f, nullptr, &center);
        const ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.27f, nullptr, &center);
        ImGuiID leftTop = 0;
        const ImGuiID leftBottom = ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, 0.5f, nullptr, &leftTop);
        ImGui::DockBuilderDockWindow(kExplorerWindow, leftTop);
        ImGui::DockBuilderDockWindow(kToolboxWindow, leftBottom);
        ImGui::DockBuilderDockWindow(kAssetsWindow, leftBottom);
        ImGui::DockBuilderDockWindow(kPropertiesWindow, right);
    } else {
        // Standard: Explorer above Properties on the right, Toolbox and
        // Assets on the left (to drag things from).
        const ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.24f, nullptr, &center);
        ImGuiID rightTop = 0;
        const ImGuiID rightBottom = ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.58f, nullptr, &rightTop);
        const ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.2f, nullptr, &center);
        ImGui::DockBuilderDockWindow(kExplorerWindow, rightTop);
        ImGui::DockBuilderDockWindow(kPropertiesWindow, rightBottom);
        ImGui::DockBuilderDockWindow(kToolboxWindow, left);
        ImGui::DockBuilderDockWindow(kAssetsWindow, left);
    }
    const ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.26f, nullptr, &center);
    ImGui::DockBuilderDockWindow(kOutputWindow, bottom);
    ImGui::DockBuilderDockWindow(kSceneWindow, center);
    for (const std::string& script : m_scripts->windowIds()) ImGui::DockBuilderDockWindow(script.c_str(), center);
    ImGui::DockBuilderDockWindow(AnimationEditorPanel::windowId(), center);
    ImGui::DockBuilderDockWindow(TilesetEditorPanel::windowId(), center);
    ImGui::DockBuilderDockWindow(ShaderEditorPanel::windowId(), center);
    ImGui::DockBuilderDockWindow(GraphEditorPanel::windowId(), center);
    ImGui::DockBuilderDockWindow(kGuideWindow, center);
    ImGui::DockBuilderFinish(dockspace);
}

void StudioApp::drawMenuBar() {
    if (!ImGui::BeginMainMenuBar()) return;
    const bool haveProject = m_project != nullptr;
    const bool haveDoc = m_document != nullptr;
    const bool editable = haveDoc && !m_play;
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New Project...")) {
            m_startPage.show(StartPage::Page::Templates);
            requestCloseProject();
        }
        ui::tooltip("Close this project and pick a template for a new one on the start page");
        if (ImGui::MenuItem("Open Project...", "Ctrl+O")) {
            m_dialogs.pickFolder(m_window, FileDialogs::Purpose::OpenProjectFolder);
        }
        if (ImGui::BeginMenu("Open Recent", !m_settings.recentProjects.empty())) {
            for (const auto& recent : m_settings.recentProjects) {
                if (ImGui::MenuItem(toUtf8(recent).c_str())) requestOpenProject(recent);
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Save All", "Ctrl+S", false, haveProject && !m_play)) saveAll();
        if (ImGui::MenuItem("Project Settings...", nullptr, false, haveProject)) showProjectSettings = true;
        if (ImGui::MenuItem("Touch Controls...", nullptr, false, haveProject)) showTouchControls = true;
        ui::tooltip("Where the joystick and the buttons go on phones and tablets, and which buttons there are.");
        if (ImGui::MenuItem("Show Project Folder", nullptr, false, haveProject)) openPath(m_project->root());
        ImGui::Separator();
        if (ImGui::MenuItem("Close Project", nullptr, false, haveProject)) requestCloseProject();
        if (ImGui::MenuItem("Quit", "Alt+F4")) requestQuit();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit")) {
        const std::string undo = haveDoc && m_document->canUndo() ? "Undo " + m_document->undoLabel() : "Undo";
        const std::string redo = haveDoc && m_document->canRedo() ? "Redo " + m_document->redoLabel() : "Redo";
        if (ImGui::MenuItem(undo.c_str(), "Ctrl+Z", false, editable && m_document->canUndo())) m_document->undo();
        if (ImGui::MenuItem(redo.c_str(), "Ctrl+Y", false, editable && m_document->canRedo())) m_document->redo();
        ImGui::Separator();
        const bool hasSelection = haveDoc && !m_document->selection().empty();
        if (ImGui::MenuItem("Copy", "Ctrl+C", false, editable && hasSelection)) {
            SDL_SetClipboardText(m_document->copySelection().c_str());
        }
        if (ImGui::MenuItem("Paste", "Ctrl+V", false, editable && SDL_HasClipboardText())) {
            if (char* text = SDL_GetClipboardText()) {
                auto pasted = m_document->paste(text, &m_project->assets());
                if (!pasted) notify(pasted.error().message, true);
                SDL_free(text);
            }
        }
        if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, editable && hasSelection)) m_document->duplicateSelection();
        if (ImGui::MenuItem("Group", "Ctrl+G", false, editable && hasSelection)) groupSelection();
        if (ImGui::MenuItem("Delete", "Del", false, editable && hasSelection)) m_document->deleteSelection();
        ImGui::Separator();
        if (ImGui::MenuItem("Select All", "Ctrl+A", false, haveDoc)) {
            std::vector<scene::Entity> all = m_document->scene().children(scene::kNullEntity);
            m_document->setSelection(all);
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Create", editable)) {
        for (const auto preset : {editor::EntityPreset::Empty, editor::EntityPreset::Group, editor::EntityPreset::Sprite,
                                  editor::EntityPreset::Tilemap, editor::EntityPreset::SolidBlock,
                                  editor::EntityPreset::Trigger, editor::EntityPreset::Player,
                                  editor::EntityPreset::Camera, editor::EntityPreset::Text,
                                  editor::EntityPreset::SoundSource}) {
            if (ImGui::MenuItem(std::string(editor::presetName(preset)).c_str())) createEntity(preset);
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Scene", haveProject)) {
        for (const auto& entry : m_project->assets().entries()) {
            if (entry.type != assets::AssetType::Scene) continue;
            const bool current = haveDoc && m_document->assetId() == entry.id;
            const std::string label = entry.name + (entry.id == m_project->manifest().startScene ? "  (start)" : "");
            if (ImGui::MenuItem(label.c_str(), nullptr, current, !m_play)) requestOpenScene(entry.id);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Set as Start Scene", nullptr, false,
                            haveDoc && m_document->assetId() != m_project->manifest().startScene)) {
            if (auto ok = m_project->setStartScene(m_document->assetId()); !ok) notify(ok.error().message, true);
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Play", haveDoc)) {
        if (ImGui::MenuItem(m_play ? "Stop" : "Play", "F5")) m_play ? requestStopPlay() : requestStartPlay();
        if (ImGui::MenuItem("Pause", "F6", m_play && m_play->paused(), m_play != nullptr)) togglePause();
        if (ImGui::MenuItem("Step One Tick", "F7", false, m_play != nullptr)) stepOnce();
        ImGui::Separator();
        if (ImGui::BeginMenu("Test Multiplayer", !m_play)) {
            for (int n = 1; n <= 4; ++n) {
                const std::string label = std::format("Server + {} Player{}", n, n == 1 ? "" : "s");
                if (ImGui::MenuItem(label.c_str())) startMultiplayerTest(n);
                ui::tooltip("Saves the project, then runs a server and player windows on this computer. Each "
                            "window is one player; the start scene is played. Their output appears in Output.");
            }
            ImGui::Separator();
            ImGui::MenuItem("Phones on This Network Can Join", nullptr, &m_settings.phonesJoinTests);
            ui::tooltip("The test server shows up in the Pixel Player app on phones and computers on this Wi-Fi "
                        "(On your network), and gives them the game. Takes effect when a test starts.");
            ImGui::MenuItem("Touch Controls in Player Windows", nullptr, &m_settings.touchTests);
            ui::tooltip("The player windows show the touch controls of phones (joystick and buttons) and the mouse "
                        "acts as a finger. Takes effect when a test starts.");
            if (ImGui::MenuItem("Stop Multiplayer Test", nullptr, false, m_multiplayer.active())) m_multiplayer.stop();
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Compare Renderers...", nullptr, false, !m_play && !m_rendererCompare.running())) {
            startRendererComparison(m_compareDevice);
        }
        ui::tooltip("Plays the start of the game with the GPU renderer (computers, newer phones) and the classic "
                    "renderer (browsers, older phones) and shows any pixels that differ (docs/gpu-renderer.md).");
        ImGui::Separator();
        ImGui::MenuItem("Game Camera While Playing", nullptr, &gameCameraInPlay);
        ImGui::MenuItem("Clear Output On Play", nullptr, &m_settings.clearConsoleOnPlay);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View")) {
        ImGui::SeparatorText("Scene view");
        ImGui::MenuItem("Grid", nullptr, &m_settings.showGrid);
        ImGui::MenuItem("Colliders", nullptr, &m_settings.showColliders);
        ImGui::MenuItem("Lighting", nullptr, &m_settings.showLighting);
        ImGui::MenuItem("Parallax Preview", nullptr, &m_settings.showParallax);
        ui::tooltip("Show each layer moved by its parallax as the view moves, as the game does (docs/layers.md)");
        ImGui::MenuItem("Screen Effects", nullptr, &m_settings.showEffects);
        ui::tooltip("Show the screen effects while editing, as the game does (docs/screen-effects.md)");
        ImGui::MenuItem("Snap To Grid", nullptr, &m_settings.snapToGrid);
        if (ImGui::MenuItem("Frame Selection", "F", false, haveDoc)) m_viewport->frameSelection(*this);
        ImGui::SeparatorText("Panels");
        ImGui::MenuItem("Explorer", nullptr, &m_settings.showExplorer);
        ImGui::MenuItem("Properties", nullptr, &m_settings.showProperties);
        ImGui::MenuItem("Toolbox", nullptr, &m_settings.showToolbox);
        ImGui::MenuItem("Assets", nullptr, &m_settings.showAssets);
        ImGui::MenuItem("Output", nullptr, &m_settings.showOutput);
        ImGui::MenuItem("Layers", nullptr, &showLayers);
        ui::tooltip("The layers the scene draws on: show, hide, lock, name them (docs/layers.md)");
        if (ImGui::MenuItem("Help Panel", "F1", &m_settings.showHelp)) saveSettings();
        ui::tooltip("Explains whatever the mouse is over, at length");
        ImGui::SeparatorText("Window");
        if (ImGui::BeginMenu("Theme")) {
            for (const ui::Theme t : {ui::Theme::Pixel, ui::Theme::Dark, ui::Theme::Light}) {
                if (ImGui::MenuItem(std::string(ui::themeLabel(t)).c_str(), nullptr, ui::currentTheme() == t)) {
                    setTheme(t);
                }
            }
            ImGui::EndMenu();
        }
        ui::tooltip("Studio's colours: Pixel (colourful), Dark or Light");
        if (ImGui::MenuItem("Explain Every Property", nullptr, &m_settings.fieldDescriptions)) saveSettings();
        ui::tooltip("Properties shows what each property does under its name");
        if (ImGui::MenuItem("Compact Toolbar", nullptr, &m_settings.compactRibbon)) saveSettings();
        ui::tooltip("The toolbar shows only its tabs");
        if (ImGui::BeginMenu("Layout")) {
            const auto choose = [this](const char* name) { chooseLayout(name); };
            if (ImGui::MenuItem("Standard", nullptr, m_settings.layout != "classic")) choose("standard");
            ui::tooltip("Explorer and Properties on the right, Assets on the left, Output below the scene");
            if (ImGui::MenuItem("Classic", nullptr, m_settings.layout == "classic")) choose("classic");
            ui::tooltip("Explorer on the left, Properties on the right, Assets and Output below the scene");
            ImGui::Separator();
            if (ImGui::MenuItem("Reset Layout")) {
                m_options.resetLayout = true;
                m_layoutBuilt = false;
            }
            ui::tooltip("Put every panel back where the chosen layout has it");
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Renderer")) {
            const auto choose = [this](const char* name, const char* label, const char* help) {
                if (ImGui::MenuItem(label, nullptr, m_settings.renderer == name)) {
                    m_settings.renderer = name;
                    saveSettings();
                    notify("The renderer changes after restarting Studio");
                }
                ui::tooltip(help);
            };
            choose("auto", "Automatic", "The GPU renderer where this computer runs it, else the classic one");
            choose("gpu", "GPU", "Vulkan, Direct3D 12 or Metal with Project Pixel's own shaders");
            choose("classic", "Classic", "SDL's 2D renderer, as before");
            ImGui::Separator();
            // (No tooltip on "Renderer" itself: it would cover these choices.)
            ImGui::TextDisabled("Now: %s", m_renderer2d->name().c_str());
            ui::tooltip(m_gpuWhy.empty()
                            ? std::string("How scenes and games are drawn; both look the same. Applies when Studio starts.")
                            : std::format("The GPU renderer cannot run here: {}", m_gpuWhy));
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("UI Scale")) {
            for (const float s : {0.75f, 1.0f, 1.25f, 1.5f, 2.0f}) {
                if (ImGui::MenuItem(std::format("{:.0f}%", s * 100.0f).c_str(), nullptr, m_settings.uiScale == s)) {
                    m_settings.uiScale = s;
                    notify("The UI scale applies after restarting Studio");
                }
            }
            ImGui::EndMenu();
        }
        if (m_options.verbose) ImGui::MenuItem("Dear ImGui Demo (developers)", nullptr, &showDemoWindow);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Platform")) {
        if (ImGui::MenuItem("Publish, Play and Log In...")) m_platformPanel->open();
        ui::tooltip("Publish this game to a platform, play published games, manage yours (docs/platform.md)");
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Help")) {
        if (ImGui::MenuItem("Tutorial: Your First Level", nullptr, m_tutorial.active())) {
            if (m_project) {
                startTutorial();
            } else {
                startTutorialProject();
            }
        }
        ui::tooltip("Step by step: a hero, ground, coins and a goal, then play and win");
        if (ImGui::MenuItem("Start Here (the simple guide)")) openGuide("start-here");
        if (ImGui::MenuItem("Templates")) openGuide("templates");
        ImGui::Separator();
        if (ImGui::MenuItem("Studio Guide")) openGuide("studio");
        if (ImGui::MenuItem("Scripting Guide")) openGuide("scripting");
        if (ImGui::MenuItem("Scripting API Reference")) openGuide("scripting-api");
        if (ImGui::MenuItem("Component Reference")) openGuide("components");
        ImGui::Separator();
        ImGui::TextDisabled("%s Studio %s", version::productName, version::string);
        ImGui::EndMenu();
    }
    drawToolbar();
    drawProfileButton();
    ImGui::EndMainMenuBar();
}

void StudioApp::drawGuidePanel() {
    if (!m_showGuide) return;
    if (const ImGuiWindow* scene = ImGui::FindWindowByName(kSceneWindow); scene != nullptr && scene->DockId != 0) {
        ImGui::SetNextWindowDockID(scene->DockId, ImGuiCond_FirstUseEver); // a tab beside the Scene view
    }
    if (m_focusGuide) {
        ImGui::SetNextWindowFocus();
        m_focusGuide = false;
    }
    ImGui::SetNextWindowSize({ImGui::GetFontSize() * 42.0f, ImGui::GetFontSize() * 36.0f}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin(kGuideWindow, &m_showGuide)) m_guide.draw(*this);
    ImGui::End();
}

void StudioApp::drawProfileButton() {
    if (m_platformPanel->accountChanges() != m_accountSeen) {
        m_accountSeen = m_platformPanel->accountChanges();
        m_accountLook = m_options.smokeTest ? std::string() : online::loadSavedAvatar(online::userPlatformDir());
    }
    const std::string name = m_options.smokeTest ? std::string() : m_platformPanel->accountName();
    const bool loggedIn = !name.empty();
    const std::string label = loggedIn ? name : "Log In";
    const float em = ImGui::GetFontSize();
    const float pic = em * 1.3f;
    const float width = pic + em * 0.5f + ImGui::CalcTextSize(label.c_str()).x + em * 1.0f;
    const float x = ImGui::GetWindowWidth() - width - em * 0.4f;
    if (x < ImGui::GetCursorPosX()) return; // no room
    ImGui::SetCursorPosX(x);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = ImGui::GetFrameHeight();
    if (ImGui::InvisibleButton("##profile", {width, h})) m_platformPanel->openAccount();
    const bool hovered = ImGui::IsItemHovered();
    ui::explain(loggedIn ? name : "Log In",
                loggedIn ? "Your account on the website: publish games, see yours, play others'. Click for the "
                           "account."
                         : "Log in to a website to publish your game and play other people's, wearing your avatar.");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hovered) dl->AddRectFilled(p, {p.x + width, p.y + h}, ui::palette().hoverFill, em * 0.3f);
    const ImVec2 a{p.x + em * 0.5f, p.y + (h - pic) * 0.5f};
    if (loggedIn && m_accountAvatars) {
        // The head and shoulders of the front-facing frame, in a round frame.
        const render::TextureHandle sheet = m_accountAvatars->get(m_accountLook);
        if (sheet != render::kNoTexture) {
            const Rect cell = avatar::frameRect(avatar::Pose::Idle, avatar::Direction::Down, 0);
            const Vec2i size = m_renderer2d->textureSize(sheet);
            const float sw = static_cast<float>(std::max(1, size.x));
            const float sh = static_cast<float>(std::max(1, size.y));
            const float side = cell.w * 0.75f;
            const float sx = cell.x + (cell.w - side) * 0.5f;
            const float sy = cell.y + cell.h * 0.06f;
            dl->AddCircleFilled({a.x + pic * 0.5f, a.y + pic * 0.5f}, pic * 0.5f, ui::palette().onFill);
            ui::addPixelImage(dl, ui::textureId(*this, sheet), a, {a.x + pic, a.y + pic}, {sx / sw, sy / sh},
                              {(sx + side) / sw, (sy + side) / sh});
        }
    } else {
        m_icons.draw(dl, ui::textureId(*this, m_icons.texture()), "login", a, {a.x + pic, a.y + pic});
    }
    dl->AddText({a.x + pic + em * 0.5f, p.y + (h - em) * 0.5f},
                loggedIn ? ui::palette().text : ImGui::ColorConvertFloat4ToU32(ui::kAccentColor), label.c_str());
}

void StudioApp::drawToolbar() {
    if (!m_document) return;
    // Play controls in the middle of the menu bar.
    const float width = ImGui::GetFontSize() * 14.0f;
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX() + 20.0f, (ImGui::GetWindowWidth() - width) * 0.5f));
    if (m_play) {
        ImGui::PushStyleColor(ImGuiCol_Button, ui::kPlayColor);
        if (ImGui::Button(" Stop ")) requestStopPlay();
        ImGui::PopStyleColor();
        ui::tooltip("Stop the game and return to editing (F5). Changes made while playing are discarded.");
        if (ImGui::Button(m_play->paused() ? "Resume" : "Pause")) togglePause();
        ui::tooltip("F6");
        if (ImGui::Button("Step")) stepOnce();
        ui::tooltip("Advance one tick while paused (F7)");
        ImGui::TextColored(ui::kPlayColor, "PLAYING  %.1f s", m_play->session().elapsedSeconds());
    } else {
        if (ImGui::Button(" Play ")) requestStartPlay();
        ui::tooltip("Play the scene as it is now, unsaved changes included (F5)");
    }
    if (m_multiplayer.active()) {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ui::kPlayColor);
        if (ImGui::Button("Stop Multiplayer")) m_multiplayer.stop();
        ImGui::PopStyleColor();
        ui::tooltip("Close the test server and its player windows");
        ImGui::TextColored(ui::kPlayColor, "%s %d PLAYER%s", m_multiplayer.serverRunning() ? "SERVER +" : "NO SERVER,",
                           m_multiplayer.playersOpen(), m_multiplayer.playersOpen() == 1 ? "" : "S");
    }
}

void StudioApp::startMultiplayerTest(int players) {
    if (!m_project) return;
    // The server and the windows load the project from disk.
    if (!saveAll()) {
        notify("Save the project first: the multiplayer test runs what is on disk");
        return;
    }
    if (m_document && m_document->assetId() != m_project->manifest().startScene) {
        log::warn("The multiplayer test plays the start scene, not the scene open here");
    }
    MultiplayerTestOptions options;
    options.project = m_project->root();
    options.players = players;
    options.resolution = m_project->manifest().settings.display.virtualResolution;
    options.windowScale = options.resolution.x <= 400 ? 2 : 1;
    options.phonesCanJoin = m_settings.phonesJoinTests;
    options.touch = m_settings.touchTests;
    if (auto started = m_multiplayer.start(options); !started) {
        log::error("{}", started.error().message);
        notify(started.error().message);
    }
}

void StudioApp::startRendererComparison(const std::string& device) {
    if (!m_project) return;
    showRendererCompare = true;
    m_compareDevice = device;
    // px-player plays what is on disk.
    if (hasUnsavedChanges() && !saveAll()) {
        notify("Save the project first: the comparison plays what is on disk");
        return;
    }
    RendererCompareOptions options;
    options.project = m_project->root();
    options.device = device;
    options.folder = rendererCompareFolder();
    if (auto started = m_rendererCompare.start(options); !started) notify(started.error().message, true);
}

void StudioApp::drawRendererComparison() {
    ImGui::SetNextWindowSize({ImGui::GetFontSize() * 52.0f, ImGui::GetFontSize() * 26.0f}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Renderer Comparison", &showRendererCompare)) {
        ImGui::End();
        return;
    }
    ImGui::TextWrapped("Plays the first two seconds of your game twice: with the GPU renderer (computers and "
                       "newer phones) and with the classic renderer (browsers and older phones), on the same "
                       "graphics interface, and compares the pictures pixel by pixel. Two player windows open "
                       "for a moment.");
    const auto devices = render::deviceScreens();
    std::string shown = "Game window";
    for (const auto& d : devices) {
        if (d.id == m_compareDevice) shown = std::string(d.name);
    }
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
    if (ImGui::BeginCombo("Screen", shown.c_str())) {
        if (ImGui::Selectable("Game window", m_compareDevice.empty())) m_compareDevice.clear();
        for (const auto& d : devices) {
            if (ImGui::Selectable(d.name.data(), d.id == m_compareDevice)) m_compareDevice = std::string(d.id);
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    const bool busy = m_rendererCompare.running();
    ImGui::BeginDisabled(busy || !m_project || m_play != nullptr);
    if (ImGui::Button("Compare")) startRendererComparison(m_compareDevice);
    ImGui::EndDisabled();
    const auto& c = m_rendererCompare;
    if (busy) {
        ImGui::SameLine();
        ImGui::TextDisabled(c.state() == RendererCompare::State::Gpu ? "Playing with the GPU renderer..."
                                                                       : "Playing with the classic renderer...");
    }
    if (!c.summary().empty() && !busy) {
        const ImVec4 colour = c.state() == RendererCompare::State::Failed ? ImVec4(1.0f, 0.45f, 0.4f, 1.0f)
                              : c.withinAllowance() || !c.compared()   ? ImVec4(0.55f, 0.9f, 0.55f, 1.0f)
                                                                       : ImVec4(1.0f, 0.75f, 0.35f, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, colour);
        ImGui::TextWrapped("%s", c.summary().c_str());
        ImGui::PopStyleColor();
    }
    // The three pictures, side by side: GPU, classic, where they differ.
    if (c.compared() && !busy) {
        if (m_compareShown != c.resultNumber()) {
            const assets::Image* images[3] = {&c.gpuPicture(), &c.classicPicture(), &c.wherePicture()};
            for (int i = 0; i < 3; ++i) {
                if (m_compareTextures[i] != render::kNoTexture) renderer().destroyTexture(m_compareTextures[i]);
                m_compareTextures[i] = renderer().createTexture(*images[i], assets::TextureFilter::Linear);
            }
            m_compareShown = c.resultNumber();
        }
        const char* labels[3] = {"GPU renderer", "Classic renderer", "Where they differ (red)"};
        const float gap = ImGui::GetStyle().ItemSpacing.x;
        const float w = std::max(40.0f, (ImGui::GetContentRegionAvail().x - 2.0f * gap) / 3.0f);
        const auto& picture = c.gpuPicture();
        const float h = picture.width > 0 ? w * static_cast<float>(picture.height) / static_cast<float>(picture.width) : w;
        for (int i = 0; i < 3; ++i) {
            if (i > 0) ImGui::SameLine();
            ImGui::BeginGroup();
            ImGui::TextDisabled("%s", labels[i]);
            if (m_compareTextures[i] != render::kNoTexture) {
                ImGui::Image(ImTextureRef(ui::textureId(*this, m_compareTextures[i])), {w, h});
            }
            ImGui::EndGroup();
        }
    }
    ImGui::End();
}

void StudioApp::handleShortcuts() {
    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, ImGuiInputFlags_RouteGlobal) && !m_play) saveAll();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_O, ImGuiInputFlags_RouteGlobal)) {
        m_dialogs.pickFolder(m_window, FileDialogs::Purpose::OpenProjectFolder);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) {
        if (m_play) {
            requestStopPlay();
        } else {
            requestStartPlay();
        }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F6, false)) togglePause();
    if (ImGui::IsKeyPressed(ImGuiKey_F7, false)) stepOnce();
    if (ImGui::IsKeyPressed(ImGuiKey_F1, false) && m_project) {
        m_settings.showHelp = !m_settings.showHelp;
        saveSettings();
    }
    if (!m_document || m_play || io.WantTextInput) return;
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Z, ImGuiInputFlags_RouteGlobal)) m_document->undo();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Y, ImGuiInputFlags_RouteGlobal) ||
        ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, ImGuiInputFlags_RouteGlobal)) {
        m_document->redo();
    }
    // Entity shortcuts only while the hierarchy or the scene view has focus.
    if (!entityShortcuts) return;
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_D, ImGuiInputFlags_RouteGlobal)) m_document->duplicateSelection();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_G, ImGuiInputFlags_RouteGlobal)) groupSelection();
    // Draw order on its layer (docs/layers.md#draw-order).
    using Move = editor::SceneDocument::OrderMove;
    const scene::Entity ordered = m_document->primarySelection();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_RightBracket, ImGuiInputFlags_RouteGlobal)) {
        m_document->moveInDrawOrder(ordered, Move::Forward);
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_LeftBracket, ImGuiInputFlags_RouteGlobal)) {
        m_document->moveInDrawOrder(ordered, Move::Backward);
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_RightBracket, ImGuiInputFlags_RouteGlobal)) {
        m_document->moveInDrawOrder(ordered, Move::ToFront);
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_LeftBracket, ImGuiInputFlags_RouteGlobal)) {
        m_document->moveInDrawOrder(ordered, Move::ToBack);
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_G, ImGuiInputFlags_RouteGlobal)) {
        if (auto done = m_document->ungroup(m_document->primarySelection()); !done) notify(done.error().message, true);
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C, ImGuiInputFlags_RouteGlobal)) {
        const std::string text = m_document->copySelection();
        if (!text.empty()) SDL_SetClipboardText(text.c_str());
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_V, ImGuiInputFlags_RouteGlobal)) {
        if (char* text = SDL_GetClipboardText()) {
            auto pasted = m_document->paste(text, &m_project->assets());
            if (!pasted) notify(pasted.error().message, true);
            SDL_free(text);
        }
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_A, ImGuiInputFlags_RouteGlobal)) {
        m_document->setSelection(m_document->scene().children(scene::kNullEntity)); // top level: moves everything
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) m_document->deleteSelection();
}

void StudioApp::drawModals() {
    if (m_openSavePrefab) {
        ImGui::OpenPopup("Save As Prefab");
        m_openSavePrefab = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (ImGui::BeginPopupModal("Save As Prefab", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Name of the prefab (scripts spawn it by this name):");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter = ImGui::InputText("##name", &m_savePrefabName, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::TextDisabled("Creates prefabs/%s.prefab.json; the entity becomes a copy of it.",
                            editor::toFileStem(m_savePrefabName).c_str());
        if (enter || ImGui::Button("Save")) {
            const scene::Entity e = m_document ? m_document->scene().findById(m_savePrefabEntity) : scene::kNullEntity;
            if (m_project && m_document && !e.isNull()) {
                auto created = editor::createPrefabFromEntity(*m_project, *m_document, e, m_savePrefabName);
                if (!created) {
                    notify(created.error().message, true);
                } else {
                    notify(std::format("Saved prefab '{}'", m_project->asset(created.value())->name));
                    assetsChanged();
                }
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    if (m_openSaveModal) {
        ImGui::OpenPopup("Unsaved changes");
        m_openSaveModal = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Save %s before you %s?", unsavedSummary().c_str(), m_pending ? m_pending->label.c_str() : "continue");
        ImGui::Spacing();
        if (ImGui::Button("Save")) {
            ImGui::CloseCurrentPopup();
            if (saveAll() && m_pending) {
                defer(std::move(m_pending->action));
                m_pending.reset();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Don't Save")) {
            ImGui::CloseCurrentPopup();
            if (m_pending) {
                defer([this, action = std::move(m_pending->action)] {
                    if (m_project) {
                        // Discard: forget unsaved script edits and settings.
                        for (const auto& entry : m_project->assets().entries()) {
                            m_project->discardScriptBuffer(entry.id);
                        }
                        if (m_project->manifestDirty()) (void)m_project->reloadManifest();
                    }
                    m_play.reset();
                    m_document.reset();
                    action();
                });
                m_pending.reset();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            m_pending.reset();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (m_openFontModal) {
        ImGui::OpenPopup("Import Font");
        m_openFontModal = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (ImGui::BeginPopupModal("Import Font", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        m_fontModalShown = true;
        if (m_fontModalCancel) { // the smoke test is done with it
            m_fontModalCancel = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::Text("Make a font of %s", toUtf8(m_fontToImport.filename()).c_str());
        ImGui::Spacing();
        if (ImGui::RadioButton("Outline font (any size)", m_fontOutline)) m_fontOutline = true;
        ImGui::SameLine();
        if (ImGui::RadioButton("Bitmap font (one size)", !m_fontOutline)) m_fontOutline = false;
        ImGui::TextDisabled(m_fontOutline
                                ? "The letters' shapes: drawn sharp at any size a text asks for, on every screen."
                                : "Games carry the letters as a picture, made once here at one size.");
        ImGui::Spacing();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
        ImGui::InputInt(m_fontOutline ? "Size texts use (pixels)" : "Size (pixels)", &m_fontSize);
        m_fontSize = std::clamp(m_fontSize, 4, m_fontOutline ? 256 : 128);
        if (m_fontOutline) {
            ImGui::TextDisabled("A Text can ask for any other size.");
            bool pixelArt = !m_fontSmooth;
            if (ImGui::Checkbox("Pixel art (every pixel on or off)", &pixelArt)) m_fontSmooth = !pixelArt;
            ImGui::TextDisabled(pixelArt ? "Drawn at the game's pixels, crisp when scaled."
                                         : "Soft edges, drawn at the screen's own pixels.");
            ImGui::Checkbox("Kerning (letter pairs such as AV set closer)", &m_fontKerning);
        } else {
            ImGui::Checkbox("Smooth edges", &m_fontSmooth);
            ImGui::TextDisabled(m_fontSmooth ? "For fonts drawn at their own size: soft edges."
                                             : "Pixel font: every pixel on or off (crisp when scaled).");
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
            int detailChoice = std::clamp(m_fontDetail, 1, 4) - 1;
            if (ImGui::Combo("Detail", &detailChoice,
                             "1x\0"
                             "2x\0"
                             "3x\0"
                             "4x\0"))
                m_fontDetail = detailChoice + 1;
            if (m_fontDetail > 1) {
                ImGui::TextDisabled("Letters made %dx larger and drawn at the size above: sharp on screens with "
                                    "more pixels (phones).",
                                    m_fontDetail);
            } else {
                ImGui::TextDisabled("Letters made at the size above.");
            }
        }
        // Which characters to keep: the writing systems the font has are ticked
        // (docs/text.md#right-to-left-and-joined-letters).
        ImGui::Spacing();
        ImGui::TextUnformatted("Characters to keep");
        const auto& sets = fontbake::characterSets();
        m_fontSets.resize(sets.size(), 0);
        if (m_fontOutline) ImGui::Checkbox("Everything in the font", &m_fontEverything);
        const bool everything = m_fontOutline && m_fontEverything;
        if (everything) ImGui::BeginDisabled();
        // Sets a font has none of are folded away at the end, under "Other writing systems" (there are many).
        const auto setRow = [&](std::size_t i) {
            bool on = m_fontSets[i] != 0;
            const std::string label = i < m_fontSetCounts.size() ? std::format("{} ({} in this font)##set{}",
                                                                               sets[i].name, m_fontSetCounts[i], i)
                                                                 : std::format("{}##set{}", sets[i].name, i);
            // Letters that combine need an outline font's rules (a bitmap font draws each alone).
            const bool cannot = sets[i].needsRules && !m_fontOutline;
            if (cannot) ImGui::BeginDisabled();
            if (ImGui::Checkbox(label.c_str(), &on)) m_fontSets[i] = on ? 1 : 0;
            if (cannot) {
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    ImGui::SetTooltip("Its letters combine and move: only an outline font shows them right.");
                }
            }
        };
        const auto folded = [&](std::size_t i) {
            return !m_fontSetCounts.empty() && (i >= m_fontSetCounts.size() || m_fontSetCounts[i] == 0) &&
                   m_fontSets[i] == 0;
        };
        for (std::size_t i = 0; i < sets.size(); ++i)
            if (!folded(i)) setRow(i);
        bool anyFolded = false;
        for (std::size_t i = 0; i < sets.size(); ++i)
            anyFolded = anyFolded || folded(i);
        if (anyFolded && ImGui::TreeNode("Other writing systems (not in this font)")) {
            for (std::size_t i = 0; i < sets.size(); ++i)
                if (folded(i)) setRow(i);
            ImGui::TreePop();
        }
        if (!m_fontUsedCharacters.empty()) {
            ImGui::Checkbox(std::format("Characters the game's texts and scripts use ({}, {} in this font)",
                                        m_fontUsedCharacters.size(), m_fontUsedInFont)
                                .c_str(),
                            &m_fontUsed);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("From the saved scenes and scripts. A game in Chinese, Japanese or Korean often "
                                  "needs a few hundred of a font's thousands of letters: make the font again when "
                                  "new words need more.");
            }
        }
        if (everything) ImGui::EndDisabled();
        if (m_fontOutline) {
            ImGui::Checkbox("The font's rules (joined letters, ligatures, marks)", &m_fontShaping);
            ImGui::TextDisabled(m_fontShaping ? "Arabic letters join, Indian and South-East Asian letters combine, "
                                                "accents sit on their letters."
                                              : "Each character is its own letter (Arabic joins only if the font "
                                                "has Unicode's joined forms; Indian scripts stay apart).");
        }
        std::vector<fontbake::CharRange> ranges;
        for (std::size_t i = 0; i < sets.size(); ++i)
            if (m_fontSets[i] != 0 && (m_fontOutline || !sets[i].needsRules))
                ranges.insert(ranges.end(), sets[i].ranges.begin(), sets[i].ranges.end());
        if (m_fontUsed) {
            for (char32_t c : m_fontUsedCharacters) {
                if (!ranges.empty() && ranges.back().second + 1 == c) {
                    ranges.back().second = c;
                } else {
                    ranges.emplace_back(c, c);
                }
            }
        }
        ImGui::Spacing();
        if (!everything && ranges.empty()) ImGui::BeginDisabled();
        if (ImGui::Button("Make Font")) {
            if (m_project) {
                Result<assets::AssetId> id = assets::AssetId{};
                if (m_fontOutline) {
                    fontbake::ImportOptions options;
                    options.size = m_fontSize;
                    options.smooth = m_fontSmooth;
                    options.kerning = m_fontKerning;
                    options.shaping = m_fontShaping;
                    options.ranges = everything ? std::vector<fontbake::CharRange>{} : ranges;
                    id = m_project->importOutlineFont(m_fontToImport, options);
                } else {
                    fontbake::BakeOptions options;
                    options.ranges = ranges;
                    options.pixelSize = m_fontSize;
                    options.smooth = m_fontSmooth;
                    options.detail = m_fontDetail;
                    id = m_project->importFont(m_fontToImport, options);
                }
                if (!id) {
                    log::error("{}", id.error().message);
                    notify(id.error().message, true);
                } else {
                    assetsChanged();
                    notify(std::format("Made the font '{}'", m_project->asset(id.value())->name));
                }
            }
            ImGui::CloseCurrentPopup();
        }
        if (!everything && ranges.empty()) ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // The game asks the player to buy something (docs/store.md): in Studio, a test.
    if (!m_storeAsks.empty() && m_play && !ImGui::IsPopupOpen("Test purchase")) ImGui::OpenPopup("Test purchase");
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (ImGui::BeginPopupModal("Test purchase", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (m_storeAsks.empty() || !m_play) {
            ImGui::CloseCurrentPopup();
        } else {
            const runtime::PurchasePrompt& ask = m_storeAsks.front();
            ImGui::TextUnformatted("The game asks the player:");
            ImGui::Spacing();
            ImGui::Text("%s %s for %lld Pixels?", ask.kind == project::ProductKind::Pass ? "Buy the pass" : "Buy",
                        ask.name.c_str(), static_cast<long long>(ask.price));
            if (!ask.description.empty()) ImGui::TextDisabled("%s", ask.description.c_str());
            ImGui::Spacing();
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
            ImGui::TextDisabled("In Studio purchases are tests: nothing is charged, and passes last until you stop "
                                "playing. Players see this question drawn by the player app, with their Pixels.");
            ImGui::PopTextWrapPos();
            int choice = -1; // 1: buy, 0: not now
            if (ImGui::Button("Buy (test)")) choice = 1;
            ImGui::SameLine();
            if (ImGui::Button("Not now") || ImGui::IsKeyPressed(ImGuiKey_Escape)) choice = 0;
            if (choice >= 0) {
                const runtime::PurchasePrompt answered = m_storeAsks.front();
                m_storeAsks.pop_front();
                (void)m_play->session().answerPurchase(answered.player, answered.id, choice == 1);
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }

    if (!m_errorModal.empty() && !ImGui::IsPopupOpen("Error")) ImGui::OpenPopup("Error");
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    ImGui::SetNextWindowSizeConstraints({ImGui::GetFontSize() * 20.0f, 0}, {ImGui::GetFontSize() * 45.0f, FLT_MAX});
    if (ImGui::BeginPopupModal("Error", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 42.0f);
        ImGui::TextUnformatted(m_errorModal.c_str());
        ImGui::PopTextWrapPos();
        if (ImGui::Button("OK") || ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            m_errorModal.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void StudioApp::drawStatusToasts() {
    const double now = static_cast<double>(SDL_GetTicksNS()) * 1.0e-9;
    std::erase_if(m_toasts, [now](const Toast& t) { return t.until < now; });
    if (m_toasts.empty()) return;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({viewport->WorkPos.x + viewport->WorkSize.x - 16.0f, viewport->WorkPos.y + viewport->WorkSize.y - 16.0f},
                            ImGuiCond_Always, {1.0f, 1.0f});
    ImGui::SetNextWindowBgAlpha(0.92f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoInputs;
    if (ImGui::Begin("##toasts", nullptr, flags)) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34.0f);
        for (const Toast& t : m_toasts) {
            if (t.error) {
                ImGui::TextColored(ui::kErrorColor, "%s", t.text.c_str());
            } else {
                ImGui::TextUnformatted(t.text.c_str());
            }
        }
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
}

// --- Tutorial -----------------------------------------------------------------------------------------

void StudioApp::startTutorial() {
    m_tutorial.start();
    m_tutorialChangesSeen = 0;
    log::info("Tutorial started: {}", m_tutorial.step().title);
}

void StudioApp::startTutorialProject() {
    std::filesystem::path parent = fromUtf8(m_newParent);
    if (parent.empty()) parent = defaultNewProjectFolder(m_settings);
    // "My First Game", or "My First Game 2" (3, ...) when that folder is taken.
    std::string name = "My First Game";
    std::error_code ec;
    for (int n = 2; std::filesystem::exists(parent / fromUtf8(name), ec) && n < 1000; ++n) {
        name = std::format("My First Game {}", n);
    }
    m_tutorialAfterOpen = true;
    requestNewProject(parent / fromUtf8(name), name, m_newGameType, false);
}

void StudioApp::drawTutorial() {
    if (!m_tutorial.active() || !m_project) return;
    if (m_document) m_tutorial.update(editor::describeForTutorial(m_document->scene(), m_project->assets()));
    if (m_tutorial.changes() != m_tutorialChangesSeen) {
        // A step that uses the Toolbox brings it forward.
        m_tutorialChangesSeen = m_tutorial.changes();
        if (m_tutorial.step().toolbox && !m_play) {
            m_settings.showToolbox = true;
            ImGui::SetWindowFocus(kToolboxWindow);
        }
    }
    const auto steps = editor::tutorialSteps();
    const editor::TutorialStep& step = m_tutorial.step();
    const project::GameType type = m_project->manifest().settings.gameType;
    const float em = ImGui::GetFontSize();
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({viewport->WorkPos.x + viewport->WorkSize.x - em, viewport->WorkPos.y + em * 2.5f},
                            ImGuiCond_Appearing, {1.0f, 0.0f});
    ImGui::SetNextWindowSizeConstraints({em * 22.0f, 0.0f},
                                        {em * 22.0f, std::max(em * 10.0f, viewport->WorkSize.y - em * 3.5f)});
    bool open = true;
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse |
                                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoFocusOnAppearing;
    if (!ImGui::Begin("Tutorial###tutorial", &open, flags)) {
        ImGui::End();
        return;
    }
    ImGui::TextColored(ui::kDimColor, "Your first level - step %zu of %zu", m_tutorial.current() + 1, steps.size());
    ImGui::ProgressBar(static_cast<float>(m_tutorial.current()) / static_cast<float>(steps.size() - 1),
                       {-1.0f, em * 0.35f}, "");
    ImGui::Spacing();
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.3f);
    ImGui::TextColored(m_tutorial.finished() ? ui::kPlayColor : ui::kAccentColor, "%s", std::string(step.title).c_str());
    ImGui::PopFont();
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(std::string(step.how(type)).c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    // The step's action, one click away.
    switch (step.id) {
        case editor::TutorialStepId::FirstPlay:
        case editor::TutorialStepId::Win:
            if (m_play) {
                ImGui::TextColored(ui::kPlayColor, "Playing. F5 (or Stop) goes back to editing.");
            } else if (ImGui::Button("Play (F5)")) {
                requestStartPlay();
            }
            break;
        case editor::TutorialStepId::Save:
            ImGui::BeginDisabled(m_play != nullptr);
            if (ImGui::Button("Save (Ctrl+S)")) saveAll();
            ImGui::EndDisabled();
            if (m_play) ImGui::TextColored(ui::kDimColor, "Stop the game first.");
            break;
        default: break;
    }
    ImGui::Separator();
    for (std::size_t i = 0; i + 1 < steps.size() && !m_tutorial.finished(); ++i) {
        const std::string line = std::format("{} {}", i < m_tutorial.current() ? "[x]" : "[ ]", steps[i].title);
        if (i == m_tutorial.current()) {
            ImGui::TextUnformatted(line.c_str());
        } else {
            ImGui::TextColored(ui::kDimColor, "%s", line.c_str());
        }
    }
    if (!m_tutorial.finished()) ImGui::Separator();
    ImGui::BeginDisabled(m_tutorial.current() == 0);
    if (ImGui::Button("Back")) m_tutorial.back();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (!m_tutorial.finished()) {
        if (ImGui::Button("Skip This Step")) m_tutorial.skip();
        ui::tooltip("Move on without doing it");
        ImGui::SameLine();
    }
    if (ImGui::Button(m_tutorial.finished() ? "Finish" : "Close")) open = false;
    ImGui::End();
    if (!open) {
        m_tutorial.stop();
        log::info("Tutorial closed (Help > Tutorial starts it again)");
    }
}

// --- Smoke test -------------------------------------------------------------------------------------------
// A scripted run through the real UI code for the automated tests: every
// panel is drawn with real content, edits are made and undone, the game is
// played for two seconds. Nothing is written to the project.

// From the start page through the whole tutorial, as a new creator
// would: a project is made, Toolbox objects are put in the scene (the same
// call as dragging them), the game is played with the keyboard until the
// level is complete, and saved.
void StudioApp::runTutorialSmokeTest() {
    const auto fail = [this](const std::string& why) {
        log::error("Smoke test (tutorial) failed: {}", why);
        m_smokeStep = -2;
    };
    const auto expect = [&](editor::TutorialStepId id) {
        if (!m_tutorial.active() || m_tutorial.step().id != id) {
            fail(std::format("the tutorial is at '{}'", m_tutorial.active() ? m_tutorial.step().title : "(closed)"));
            return false;
        }
        return true;
    };
    const auto object = [&](std::string_view name) -> std::size_t {
        if (m_library) {
            for (std::size_t i = 0; i < m_library->manifest().objects.size(); ++i) {
                if (m_library->manifest().objects[i].name == name) return i;
            }
        }
        fail(std::format("the Toolbox has no '{}'", name));
        return 0;
    };
    switch (m_frame) {
        case 2:
            if (m_project) return fail("a project is open on the start page");
            if (!m_library) return fail("the starter library (the Toolbox) was not found");
            if (exampleFolder(project::GameType::Platformer).empty()) return fail("the examples were not found");
            break;
        case 4: startTutorialProject(); break; // the start page's button
        case 8:
            if (!m_project || !m_document) return fail("the tutorial's project did not open");
            if (!expect(editor::TutorialStepId::Hero)) return;
            insertLibraryObject(object("Platformer Hero"), Vec2{48, 32});
            break;
        case 10:
            if (!expect(editor::TutorialStepId::Ground)) return;
            // Places snap to the middle of a grid cell; the ground (256 x 48) is
            // centred there, so its top is at y = 64 and it reaches x = 200.
            insertLibraryObject(object("Ground"), Vec2{64, 80});
            break;
        case 12:
            if (!expect(editor::TutorialStepId::FirstPlay)) return;
            requestStartPlay();
            break;
        case 14:
            if (!m_play) return fail("play mode did not start");
            if (!expect(editor::TutorialStepId::Coins)) return;
            requestStopPlay();
            break;
        case 16:
            // At the hero's height, on its way right (before the ground ends).
            for (const float x : {80.0f, 112.0f, 144.0f}) insertLibraryObject(object("Coin"), Vec2{x, 50});
            break;
        case 18:
            if (!expect(editor::TutorialStepId::Goal)) return;
            insertLibraryObject(object("Collect-All Rules"), Vec2{0, 0});
            break;
        case 20:
            if (!expect(editor::TutorialStepId::Win)) return;
            requestStartPlay();
            break;
        default: break;
    }
    // Walk right through the coins until the level is complete.
    if (m_frame > 21 && m_frame < 400 && m_tutorial.active() && m_tutorial.step().id == editor::TutorialStepId::Win) {
        if (!m_play) return fail("play mode stopped by itself");
        m_gameHasFocus = true;
        m_keysDown[static_cast<std::size_t>(Key::Right)] = true;
        return;
    }
    if (m_frame == 400) return fail("the level was not completed by walking right through the coins");
    if (m_frame > 21 && m_smokeStep == 0 && m_tutorial.step().id == editor::TutorialStepId::Save) {
        m_keysDown = {};
        if (m_play) {
            requestStopPlay();
        } else if (!saveAll()) {
            return fail("saving failed");
        }
        return;
    }
    if (m_frame > 21 && m_smokeStep == 0 && m_tutorial.finished()) {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(m_project->root() / "project.json", ec)) {
            return fail("the project was not saved");
        }
        log::info("Smoke test (tutorial): finished at frame {} in {}", m_frame, toUtf8(m_project->root()));
        // Then back to the start page, and a new project from a template.
        m_tutorial.stop();
        requestCloseProject();
        m_smokeStep = m_frame;
        return;
    }
    if (m_smokeStep <= 0) return;
    const int at = m_frame - m_smokeStep;
    if (at == 2) {
        if (m_project) return fail("the project did not close");
        m_startPage.show(StartPage::Page::Templates);
    } else if (at == 4) {
        const auto& templates = m_startPage.templates();
        const auto it = std::find_if(templates.begin(), templates.end(), [](const auto& t) { return t.id == "dungeon"; });
        if (it == templates.end()) return fail("the start page has no 'dungeon' template");
        m_startPage.chooseTemplate(*this, static_cast<std::size_t>(it - templates.begin())); // clicking its card
    } else if (at == 6) {
        const editor::TemplateInfo* dungeon = m_startPage.findTemplate("dungeon");
        requestNewProjectFromTemplate(m_options.projectsFolder / "Dark Dungeon", "Dark Dungeon", *dungeon); // Create
    } else if (at == 8) {
        if (!m_project || !m_document) return fail("the template's project did not open");
        const scene::Scene& level = m_document->scene();
        const scene::ComponentInfo* player = scene::findComponentType("Player");
        if (player == nullptr || std::none_of(level.entities().begin(), level.entities().end(),
                                              [&](scene::Entity e) { return player->has(level, e); })) {
            return fail("the template's level has no player");
        }
        requestStartPlay();
    } else if (at == 70) {
        if (!m_play) return fail("the template's game did not play");
        if (m_play->session().state().scriptErrors > 0) return fail("script errors in the template's game");
        requestStopPlay();
    } else if (at == 72) {
        log::info("Smoke test (tutorial): made and played '{}' from a template", m_project->displayName());
        m_smokeStep = -1;
    }
}

void StudioApp::runSmokeTest() {
    if (m_smokeStep < 0) return;
    if (!m_options.projectsFolder.empty()) {
        runTutorialSmokeTest();
        return;
    }
    const auto fail = [this](const std::string& why) {
        log::error("Smoke test failed: {}", why);
        m_smokeStep = -2;
    };
    if (!m_project || !m_document) {
        fail("no project or scene is open");
        return;
    }
    switch (m_frame) {
        case 2: {
            const scene::Entity player = m_document->scene().findByName("Player");
            if (player.isNull()) return fail("the example scene has no Player");
            m_document->select(player);
            startTutorial(); // the example already has a hero and ground
            // The Toolbox with everything in it and every section open (each description has a
            // space): things, their pictures and their scripts often have the same name.
            m_toolbox->search(" ", true);
            ImGui::SetWindowFocus(kToolboxWindow);
            break;
        }
        case 4:
            for (const auto& entry : m_project->assets().entries()) {
                if (entry.type == assets::AssetType::Script) {
                    openScript(entry.id, 3);
                    break;
                }
            }
            showProjectSettings = true;
            showTouchControls = true; // drawn from the next frame: the preview and the list
            m_ribbon.show(Ribbon::Tab::Insert);
            m_settings.fieldDescriptions = true; // Properties explains every field
            m_toolbox->search({}, false);
            m_settings.showToolbox = false;      // a panel closed (View opens it again)
            openGuide("studio#the-toolbar");     // the guide reader, at a section
            setTheme(ui::Theme::Light);           // every panel drawn in each theme
            // Listen to a sound (the same path as double-clicking it in Assets).
            for (const auto& entry : m_project->assets().entries()) {
                if (entry.type == assets::AssetType::Sound) {
                    previewSound(entry.id);
                    break;
                }
            }
            break;
        case 6: {
            assets::AssetId texture;
            assets::AssetId sound;
            for (const auto& e : m_project->assets().entries()) {
                if (e.type == assets::AssetType::Texture) texture = e.id;
                if (e.type == assets::AssetType::Sound) sound = e.id;
            }
            std::vector<scene::Entity> created;
            for (const auto preset : {editor::EntityPreset::Empty, editor::EntityPreset::Group,
                                      editor::EntityPreset::Sprite, editor::EntityPreset::Tilemap,
                                      editor::EntityPreset::SolidBlock, editor::EntityPreset::Trigger,
                                      editor::EntityPreset::Player, editor::EntityPreset::TopDownPlayer,
                                      editor::EntityPreset::Camera, editor::EntityPreset::Text,
                                      editor::EntityPreset::SoundSource}) {
                // The preset's asset: an image, a sound for a sound source, the built-in font for a text.
                const assets::AssetId asset = preset == editor::EntityPreset::SoundSource ? sound
                                              : preset == editor::EntityPreset::Text      ? assets::AssetId{}
                                                                                          : texture;
                created.push_back(m_document->createEntity(preset, {}, scene::kNullEntity, {100, 100}, asset));
            }
            // Toolbox objects whose files the project already has (so nothing is written to it).
            if (!m_library) return fail("the starter library did not load: " + m_libraryError);
            int inserted = 0;
            for (std::size_t i = 0; i < m_library->manifest().objects.size(); ++i) {
                const auto& needs = m_library->objectAssets(i);
                const bool present = std::all_of(needs.begin(), needs.end(),
                                                 [&](const assets::AssetId& id) { return m_project->asset(id); });
                if (!present) continue;
                auto objects = editor::insertLibraryObject(*m_project, *m_document, *m_library, i, {120, 100});
                if (!objects) return fail(objects.error().message);
                created.insert(created.end(), objects->begin(), objects->end());
                ++inserted;
            }
            if (inserted < 3) return fail("expected several Toolbox objects to fit the example project");
            // Insert > Light, Particles, Darkness and Shadows (on the selected Player, then new entities).
            for (const char* component : {"Light", "ParticleEmitter", "Lighting", "Light", "ShadowCaster", "Panel"}) {
                insertComponent(*this, component);
                created.push_back(primarySelection());
            }
            // The shadow caster stops light where the Scene view outlines it (docs/lighting.md#in-studio).
            if (const scene::Entity caster = created[created.size() - 2];
                m_document->scene().tryGet<scene::ShadowCaster>(caster) == nullptr ||
                render::shadowOutlines(m_document->scene(), caster, textures(), tilesets()).empty()) {
                return fail("Insert > Shadows made no shadow caster with an outline");
            }
            // Colliders added to a picture have the size of what is drawn on it
            // (docs/physics.md#fitting-a-shape-to-its-picture).
            for (const scene::Entity e : m_document->scene().entities()) {
                const auto* drawn = m_document->scene().tryGet<scene::Sprite>(e);
                if (drawn == nullptr || drawn->texture.isNil()) continue;
                const scene::Sprite sprite = *drawn;
                const auto& outlines = m_textures->pictureOutlines(sprite.texture, sprite.source);
                if (outlines.empty()) continue; // nothing solid on it
                Rect solid = boundsAround(outlines.front());
                for (const auto& outline : outlines)
                    solid = unite(solid, boundsAround(outline));
                const scene::Entity rock = m_document->createEntity(editor::EntityPreset::Sprite, "Rock",
                                                                    scene::kNullEntity, {100, 100}, sprite.texture);
                created.push_back(rock);
                m_document->beginEdit("Edit Sprite");
                m_document->sceneForEdit().get<scene::Sprite>(rock) = sprite;
                m_document->markChanged();
                m_document->endEdit();
                if (!addComponent(rock, *scene::findComponentType("PhysicsBody")) ||
                    !addComponent(rock, *scene::findComponentType("PolygonCollider"))) {
                    return fail("a physics body and a shape could not be added to a sprite");
                }
                const auto* box = m_document->scene().tryGet<scene::BoxCollider>(rock);
                const auto* shape = m_document->scene().tryGet<scene::PolygonCollider>(rock);
                if (box == nullptr || shape == nullptr || shape->points.size() < 4 ||
                    std::fabs(box->size.x - solid.w * sprite.size.x) > 0.02f ||
                    std::fabs(box->size.y - solid.h * sprite.size.y) > 0.02f) {
                    return fail("colliders added to a sprite were not fitted to its picture");
                }
                log::info("Smoke test: a box of {:g} x {:g} and a shape with {} corners fitted to a picture",
                          box->size.x, box->size.y, shape->points.size());
                // A new animation shows the picture as it is (without a frame the level would not load).
                if (!addComponent(rock, *scene::findComponentType("SpriteAnimation"))) {
                    return fail("an animation could not be added to a sprite");
                }
                const auto* animation = m_document->scene().tryGet<scene::SpriteAnimation>(rock);
                if (animation == nullptr || animation->frames.size() != 1 || animation->frames[0].w <= 0.0f ||
                    (sprite.source.w > 0.0f && animation->frames[0] != sprite.source)) {
                    return fail("a new animation does not start with its sprite's picture");
                }
                break;
            }
            // The Normal Map window for a sprite's picture (docs/lighting.md#making-a-normal-map),
            // its preview checked next frame; not made (nothing is saved into the example).
            for (const scene::Entity e : m_document->scene().entities()) {
                const auto* sprite = m_document->scene().tryGet<scene::Sprite>(e);
                if (sprite == nullptr || sprite->texture.isNil()) continue;
                openNormalMap(sprite->texture, e);
                break;
            }
            if (!m_normalMaps->isOpen()) return fail("the Normal Map window did not open");
            m_ribbon.show(Ribbon::Tab::Test);
            setTheme(ui::Theme::Dark);
            m_document->setSelection(created);
            break;
        }
        case 8: {
            if (!m_normalMaps->previewReady()) return fail("the Normal Map window made no preview");
            log::info("Smoke test: the Normal Map window guessed a {}x{} normal map", m_normalMaps->preview().width,
                      m_normalMaps->preview().height);
            m_normalMaps->close(*this);
            {
                // Dragging the jump button in Touch Controls places it there (not saved).
                m_touchControls->moveControl(m_project->manifest(), "jump", {40.0f, 40.0f});
                const project::TouchButtonDef* jump = m_touchControls->editing().find("jump");
                const float res = static_cast<float>(m_project->manifest().settings.display.virtualResolution.x);
                if (jump == nullptr || std::fabs(jump->at.x * res - 40.0f) > 1.0f) {
                    return fail("moving the jump button in Touch Controls did not place it");
                }
            }
            // The script editor: typing with suggestions, finding, undoing it all.
            CodeEditorView* code = nullptr;
            for (const auto& entry : m_project->assets().entries()) {
                if (entry.type == assets::AssetType::Script) {
                    code = m_scripts->editor(entry.id);
                    break;
                }
            }
            if (code == nullptr) return fail("the script did not open in the script editor");
            const std::string before = code->text().text();
            code->text().moveToEnd(false);
            code->typeText("\nlocal t = Ga");
            const auto& offered = code->suggestions();
            if (std::none_of(offered.begin(), offered.end(), [](const auto& c) { return c.label == "Game"; })) {
                return fail("typing 'Ga' did not suggest Game");
            }
            code->typeText("me.addSc");
            if (code->suggestions().empty() || code->suggestions().front().label != "addScore") {
                return fail("typing 'Game.addSc' did not suggest addScore first");
            }
            code->acceptSuggestion();
            if (code->text().text().find("local t = Game.addScore()") == std::string::npos) {
                return fail("choosing the suggestion did not write Game.addScore()");
            }
            code->openFind(false);
            code->setFindText("addScore");
            if (code->findMatchCount() < 1) return fail("find did not find what was typed");
            while (code->text().canUndo()) code->text().undo();
            if (code->text().text() != before) return fail("undoing the typing did not restore the script");

            m_document->duplicateSelection();
            if (!m_document->groupSelection()) return fail("grouping the selection did nothing");
            if (auto ungrouped = m_document->ungroup(m_document->primarySelection()); !ungrouped) {
                return fail(ungrouped.error().message);
            }
            m_settings.showToolbox = true;
            const std::string clip = m_document->copySelection();
            if (auto pasted = m_document->paste(clip, &m_project->assets()); !pasted) return fail(pasted.error().message);
            // The game tree: every service there; services stay; a module script in Shared;
            // Server Scripts refuses objects; the example's rules are in Server Scripts.
            const scene::Scene& tree = m_document->scene();
            for (const scene::ServiceInfo& service : scene::services()) {
                if (scene::findService(tree, service.kind).isNull()) {
                    return fail(std::format("the scene has no {} service", service.label));
                }
            }
            const scene::Entity shared = scene::findService(tree, scene::ServiceKind::Shared);
            const scene::Entity serverScripts = scene::findService(tree, scene::ServiceKind::ServerScripts);
            m_document->select(shared);
            m_document->deleteSelection();
            if (scene::findService(m_document->scene(), scene::ServiceKind::Shared).isNull()) {
                return fail("deleting a service was not refused");
            }
            const scene::Entity rules = m_document->scene().findByName("Level Rules");
            if (rules.isNull() || scene::serviceOf(m_document->scene(), rules) != scene::ServiceKind::ServerScripts) {
                return fail("the example's Level Rules are not in Server Scripts");
            }
            const scene::Entity rulesScriptHolder = rules;
            const auto rulesScript = m_document->scene().get<scene::Scripts>(rulesScriptHolder).items.front().script;
            const scene::Entity module = m_document->createScriptItem(rulesScript, "Maths", shared, true);
            if (module.isNull()) return fail("a module script could not be made in Shared");
            const scene::Entity level = m_document->scene().findByName("Level");
            if (m_document->setParent(level, serverScripts).ok()) return fail("Server Scripts took a tile map");
            revealInExplorer(module);
            revealInExplorer(rules);
            m_document->select(level);
            tool = Tool::Paint;
            m_ribbon.show(Ribbon::Tab::View);
            setTheme(ui::Theme::Pixel);
            break;
        }
        case 9: {
            {
                // Outline fonts (docs/text.md#outline-fonts): Studio's own copy of
                // Inter becomes one in memory; a text drawn with it at two sizes
                // gets letters drawn for each. Then the Import Font window opens
                // (it offers outline fonts first) and is closed next frame.
                const auto inter = embedded::findStudioFile("Inter-SemiBold.ttf");
                if (!inter) return fail("Studio has no Inter to make an outline font of");
                auto imported = fontbake::importFont(
                    std::span(reinterpret_cast<const std::uint8_t*>(inter->content.data()), inter->content.size()));
                if (!imported || imported->font.kerningPairs() == 0)
                    return fail("Inter did not become an outline font");
                render::OutlineAtlas small(imported->font, 12, 1);
                render::OutlineAtlas big(imported->font, 48, 2);
                const auto f = static_cast<char32_t>(imported->font.glyphOf(U'F')); // atlases hold letters by number
                if (!small.add("Fonts") || !big.add("Fonts") || big.data().find(f) == nullptr ||
                    big.data().find(f)->source.h <= small.data().find(f)->source.h * 4) {
                    return fail("an outline font was not drawn larger at a larger size");
                }
                log::info("Smoke test: Inter as an outline font, {} letters, {} kerning pairs",
                          imported->font.glyphs.size(), imported->font.kerningPairs());
                prepareFontImport("Inter-SemiBold.ttf"); // not a file: every set offered, Latin ticked
                m_fontOutline = true;
                m_openFontModal = true;
                m_fontModalShown = false;
            }
            // A picture with 2x detail (docs/high-resolution.md#detail): a new
            // sprite of it is half its size in pixels. Changed in memory only,
            // and put back at once (the example is not saved).
            const assets::AssetId texture = defaultTexture(editor::EntityPreset::Sprite);
            const auto* entry = m_project->asset(texture);
            if (entry == nullptr || !m_textures) return fail("the example has no picture for a sprite");
            const assets::TextureFilter filter = entry->filter;
            const int detail = entry->detail;
            if (!m_project->manifestForEdit().assets.setPictureLook(texture, assets::TextureFilter::Linear, 2)) {
                return fail("could not give a picture 2x detail");
            }
            const Vec2i size = m_renderer2d->textureSize(m_textures->get(texture));
            const scene::Entity sprite = createEntity(editor::EntityPreset::Sprite, scene::kNullEntity);
            const auto* made = sprite.isNull() ? nullptr : m_document->scene().tryGet<scene::Sprite>(sprite);
            (void)m_project->manifestForEdit().assets.setPictureLook(texture, filter, detail);
            if (made == nullptr || made->size.x != static_cast<float>(size.x) / 2.0f ||
                made->size.y != static_cast<float>(size.y) / 2.0f) {
                return fail("a sprite of a picture with 2x detail is not half the picture's size");
            }
            // Layers and parallax (docs/layers.md), undone below: the player on a named far layer at half
            // parallax, picked where the Parallax preview draws it, then sent to the back of the drawing order.
            const scene::Entity hero = m_document->scene().findByName("Player");
            if (hero.isNull() || m_document->scene().tryGet<scene::Sprite>(hero) == nullptr) {
                return fail("the example's Player has no sprite");
            }
            const scene::Entity far = m_document->nameLayer(-10, "Far");
            if (far.isNull()) return fail("a layer could not be named");
            m_document->beginEdit("Far parallax");
            m_document->sceneForEdit().get<scene::Layer>(far).parallax = {0.5f, 0.5f};
            m_document->markChanged();
            m_document->endEdit();
            m_document->select(hero);
            if (m_document->setSelectionLayer(-10) != 1) return fail("Move to Layer did not move the player");
            const scene::Scene& edited = m_document->scene();
            const Vec2 center = m_viewport->viewCenter() + Vec2{200.0f, 0.0f};
            const auto views = editor::LayerViews::of(edited, true, center, 2.0f);
            const Vec2 drawnAt = views.fromEntity(edited, hero, edited.worldPosition(hero));
            const auto hits = editor::pickAll(edited, drawnAt, 4.0f, &views);
            if (std::find(hits.begin(), hits.end(), hero) == hits.end()) {
                return fail("the player was not picked where the Parallax preview draws it");
            }
            const auto plain = editor::LayerViews::of(edited, false, center, 2.0f, {-10});
            const auto lockedHits = editor::pickAll(edited, edited.worldPosition(hero), 4.0f, &plain);
            if (std::find(lockedHits.begin(), lockedHits.end(), hero) != lockedHits.end()) {
                return fail("a locked layer was picked");
            }
            const auto before = m_document->scene().children(scene::kNullEntity);
            const auto heroAt = std::find(before.begin(), before.end(), hero) - before.begin();
            if (heroAt > 0 && !m_document->moveInDrawOrder(hero, editor::SceneDocument::OrderMove::ToBack)) {
                return fail("Send to Back did nothing");
            }
            if (m_document->scene().children(scene::kNullEntity).front() != hero) {
                return fail("Send to Back did not put the player first");
            }
            showLayers = true;
            m_settings.showParallax = true;
            log::info("Smoke test: layers: the player on layer -10 'Far' (parallax 0.5) is drawn at {:.0f},{:.0f} "
                      "instead of {:.0f},{:.0f} and picked there; sent to the back",
                      drawnAt.x, drawnAt.y, edited.worldPosition(hero).x, edited.worldPosition(hero).y);
            // Shaders (docs/shaders.md#in-studio), in memory only: the Toolbox's outline as an
            // unsaved shader of the project, on the player (undone below), open in the shader editor.
            if (!m_library) return fail("the starter library did not load: " + m_libraryError);
            std::ifstream outlineFile(m_library->root() / "shaders" / "outline.shader", std::ios::binary);
            const std::string outline((std::istreambuf_iterator<char>(outlineFile)), std::istreambuf_iterator<char>());
            if (outline.empty()) return fail("the library has no outline shader");
            m_smokeShader = assets::AssetId{Guid::generate()};
            if (!m_project->manifestForEdit().assets.add(
                    {m_smokeShader, assets::AssetType::Shader, "Smoke Outline", "shaders/smoke_outline.shader"})) {
                return fail("could not add a shader in memory");
            }
            m_project->setScriptBuffer(m_smokeShader, outline);
            if (auto set = editor::setSpriteShader(*m_document, hero, m_smokeShader); !set)
                return fail(set.error().message);
            m_document->beginEdit("Edge colour");
            m_document->sceneForEdit().get<scene::Sprite>(hero).shaderParams = {"edge=#ff00ff"};
            m_document->markChanged();
            m_document->endEdit();
            openShader(m_smokeShader);
            if (!m_shaderEditor->isOpen()) return fail("the shader editor did not open");
            // Screen effects (docs/screen-effects.md#in-studio), undone below: a glow from the
            // Explorer's Screen Effects menu and the Toolbox's Old TV, previewed in the scene view.
            const scene::Entity glow = createEntity(editor::EntityPreset::Glow, scene::kNullEntity);
            const auto looks = editor::effectLooks();
            const auto oldTv =
                std::find_if(looks.begin(), looks.end(), [](const auto& l) { return l.name == "Old TV"; });
            if (oldTv == looks.end()) return fail("the Toolbox has no Old TV look");
            addEffectLook(static_cast<std::size_t>(oldTv - looks.begin()));
            const scene::Entity tv = m_document->scene().findByName("Old TV");
            for (const scene::Entity effect : {glow, tv}) {
                if (effect.isNull() ||
                    scene::serviceOf(m_document->scene(), effect) != scene::ServiceKind::ScreenEffects) {
                    return fail("a screen effect was not made in the Screen Effects service");
                }
            }
            if (m_document->scene().get<scene::RetroScreen>(tv).flicker != 0.05f) {
                return fail("the Old TV look did not get its settings");
            }
            m_settings.showEffects = true;
            // Rich text (docs/text.md#rich-text), undone below: a text whose first word the B button
            // makes bold, in gold, with the sprite's picture after it; the Inspector shows its buttons.
            m_smokeRichText = createEntity(editor::EntityPreset::Text, scene::kNullEntity);
            if (m_smokeRichText.isNull()) return fail("a text could not be made");
            {
                std::string words = editor::wrapInTags("Rich coins ", {0, 4}, "[b]", "[/b]").text;
                words = editor::wrapInTags(words, {words.size(), 0}, "[color=gold]", "[/color]").text;
                words += editor::iconTag(*m_project->asset(texture)); // (looked up again: the list has grown)
                // The Wave button around the picture (docs/text.md#text-effects).
                words = editor::wrapInTags(words, {words.rfind("[icon="), words.size()}, "[wave]", "[/wave]").text;
                m_document->beginEdit("Rich text");
                auto& rich = m_document->sceneForEdit().get<scene::Text>(m_smokeRichText);
                rich.text = words;
                rich.richText = true;
                rich.typingSpeed = 10.0f; // typing out, previewed in the Scene view (docs/text.md#typing-out)
                m_document->markChanged();
                m_document->endEdit();
            }
            m_document->select(m_smokeRichText);
            typingPreviewStart = ImGui::GetTime();
            break;
        }
        case 10: {
            if (!m_fontModalShown) return fail("the Import Font window did not open");
            // It offers the writing systems to keep (docs/text.md#right-to-left-and-joined-letters).
            if (m_fontSets.size() != fontbake::characterSets().size() || m_fontSets[0] == 0 || !m_fontShaping) {
                return fail("the Import Font window does not offer the character sets and the font's rules");
            }
            // Indian and South-East Asian scripts are offered too (docs/text.md#indic-and-south-east-asian-scripts).
            if (std::ranges::count_if(fontbake::characterSets(),
                                      [](const fontbake::CharacterSet& s) { return s.needsRules; }) < 15) {
                return fail("the Import Font window does not offer the Indian and South-East Asian scripts");
            }
            // And Chinese, Japanese and Korean, whose whole sets are never ticked by
            // themselves (docs/text.md#chinese-japanese-and-korean).
            for (std::size_t i = 0; i < m_fontSets.size(); ++i) {
                if (fontbake::characterSets()[i].big && m_fontSets[i] != 0)
                    return fail(
                        std::format("the Import Font window ticked '{}' by itself", fontbake::characterSets()[i].name));
            }
            if (std::ranges::count_if(fontbake::characterSets(),
                                      [](const fontbake::CharacterSet& s) { return s.big; }) < 4) {
                return fail("the Import Font window does not offer Chinese, Japanese and Korean");
            }
            // Studio's own text boxes draw letters its fonts lack from the computer's fonts.
            log::info("Smoke test: Studio's text boxes take letters from {} of the computer's fonts ({})",
                      m_systemFonts.size(),
                      ImGui::GetIO().Fonts->Fonts[0]->IsGlyphInFont(0x4F60) ? "with Chinese" : "without Chinese");
            m_fontModalCancel = true;
            // The scene view worked the two screen effects out.
            if (m_viewport->sceneStats().effects != 2) {
                return fail(std::format("the scene view worked out {} screen effects, not 2",
                                        m_viewport->sceneStats().effects));
            }
            log::info("Smoke test: the scene view showed {} screen effects ({})", m_viewport->sceneStats().effects,
                      m_renderer2d->effectsOnGpu() ? "on the graphics chip" : "on the processor");
            // The shader editor drew its preview: the outline adds pixels around the picture.
            const auto& compiled = m_shaderEditor->compiled();
            if (!compiled.ok() || compiled.program->findParam("edge") == nullptr) {
                return fail("the outline shader did not compile in the shader editor: " + compiled.error.describe());
            }
            Vec2i size;
            const std::vector<std::uint8_t> pixels = m_shaderEditor->previewPixels(*this, size);
            if (pixels.empty()) return fail("the shader editor's preview was not drawn");
            int before = 0;
            int after = 0;
            int magenta = 0;
            for (int y = 0; y < size.y; ++y) {
                for (int x = 0; x < size.x; ++x) {
                    const std::uint8_t* p = &pixels[static_cast<std::size_t>(y * size.x + x) * 4];
                    const bool background = p[0] == 46 && p[1] == 52 && p[2] == 62;
                    if (background) continue;
                    (x < size.x / 2 ? before : after) += 1;
                    if (x >= size.x / 2 && p[0] > 200 && p[1] < 60 && p[2] > 200) ++magenta;
                }
            }
            if (after <= before || magenta == 0) {
                return fail(std::format("the shader editor's preview shows no outline ({} pixels before, {} after, {} "
                                        "in the edge colour)",
                                        before, after, magenta));
            }
            log::info("Smoke test: the shader editor's preview: {} picture pixels as it is, {} with the outline ({} in "
                      "the edge colour)",
                      before, after, magenta);
            // Typing: the shader language's words are suggested; a call without its values (min()) is a problem.
            CodeEditorView* code = m_shaderEditor->editor();
            code->text().moveToEnd(false);
            code->typeText("\nlocal glow = mi");
            const auto& offered = code->suggestions();
            if (std::none_of(offered.begin(), offered.end(), [](const auto& c) { return c.label == "mix"; })) {
                return fail("typing 'mi' in a shader did not suggest mix");
            }
            code->acceptSuggestion();
            {
                // The rich text: laid out with a bold word, gold letters and the picture.
                const auto* made = m_document->scene().tryGet<scene::Text>(m_smokeRichText);
                if (made == nullptr || fonts() == nullptr) return fail("the rich text was not made");
                if (made->text.rfind("[color=gold][b]Rich[/b] coins [/color][wave][icon=", 0) != 0) {
                    return fail("the rich text buttons wrote '" + made->text + "'");
                }
                const text::RichText rich = text::parseRichText(made->text);
                const render::LoadedFont font =
                    fonts()->get(made->font, made->size, 1.0f, rich, render::directionOf(made->direction));
                if (font.data == nullptr) return fail("the rich text has no font");
                render::TextLayoutOptions options = render::textLayoutOptions(*made);
                options.rich = &rich;
                options.icon = [&](const text::IconRef& ref) { return fonts()->icon(ref, tilesets()); };
                const render::TextLayout laid = render::layoutText(*font.data, made->text, options);
                const auto gold = std::ranges::count_if(laid.glyphs, [](const render::PlacedGlyph& g) {
                    return g.ownColor && g.color == *text::parseTextColor("gold");
                });
                const bool pictured = laid.icons.size() == 1 && laid.icons[0].texture != m_textures->missingTexture();
                if (!pictured || gold < 10 || !editor::missingIcons(m_project->assets(), made->text).empty()) {
                    return fail(std::format("the rich text was laid out with {} pictures and {} gold letters",
                                            laid.icons.size(), gold));
                }
                log::info("Smoke test: a rich text with {} gold letter pictures (bold ones drawn twice) and a "
                          "picture {}x{}",
                          gold, laid.icons[0].size.x, laid.icons[0].size.y);
                // The picture waves; the text types out in the Scene view's preview.
                const auto waving = std::ranges::count_if(
                    laid.glyphs, [](const render::PlacedGlyph& g) { return g.effect != 0 && g.icon != 0; });
                if (laid.effects.size() != 1 || waving != 1 || !typingPreviewStart) {
                    return fail(std::format("the rich text's wave was laid out as {} effects on {} pictures",
                                            laid.effects.size(), waving));
                }
                const text::TypingTimeline timeline = text::typingTimeline(rich, made->typingSpeed);
                log::info("Smoke test: the picture waves; the text types out in {:.1f} s in the Scene view's preview",
                          timeline.duration);
                typingPreviewStart.reset();
            }
            while (m_document->canUndo()) m_document->undo();
            if (m_document->isDirty()) return fail("undoing every step did not restore the saved scene");
            tool = Tool::Select;
            showProjectSettings = false;
            showTouchControls = false;
            showLayers = false;
            m_settings.showParallax = false;
            if (!scene::layerLooks(m_document->scene()).empty()) return fail("undo left a layer behind");
            m_touchControls->reload(); // the change above is discarded
            if (const auto* jump = m_project->manifest().settings.touch.find("jump"); jump != nullptr && jump->at.x >= 0.0f) {
                return fail("Touch Controls saved by itself");
            }
            m_settings.fieldDescriptions = false;
            m_ribbon.show(Ribbon::Tab::Publish);
            if (!m_showGuide || m_guide.current() != "studio") return fail("the guide reader did not open the guide");
            m_guide.follow(*this, "components.md#sprite"); // a link to another guide
            if (m_guide.current() != "components") return fail("a link in a guide did not open the other guide");
            m_showGuide = false;
            m_document->select(m_document->scene().findByName("Player"));
            break;
        }
        case 11: {
            // The broken text is marked on its line; the scene keeps the last shader that worked.
            const auto& compiled = m_shaderEditor->compiled();
            const int lastLine = m_shaderEditor->editor()->text().lineCount();
            if (compiled.ok() || compiled.error.line != lastLine) {
                return fail(std::format("a broken shader line was not found: {}", compiled.error.describe()));
            }
            if (!m_textures || m_textures->shader(m_smokeShader) == nullptr) {
                return fail("a broken edit lost the last shader that worked");
            }
            log::info("Smoke test: the shader editor found '{}'", compiled.error.describe());
            // Put back: nothing about the shader stays.
            m_project->discardScriptBuffer(m_smokeShader);
            m_shaderEditor->close(*this, true);
            m_textures->forgetShader(m_smokeShader);
            (void)m_project->manifestForEdit().assets.remove(m_smokeShader);
            if (m_project->anyScriptBufferDirty()) return fail("the shader's text was left unsaved");
            break;
        }
        case 12:
            if (m_tutorial.step().id != editor::TutorialStepId::FirstPlay) {
                return fail(std::format("the tutorial is at '{}', not 'Try it'", m_tutorial.step().title));
            }
            requestStartPlay(); // the same path as the Play button and F5
            m_ribbon.show(Ribbon::Tab::Home);
            break;
        case 13:
            if (!m_play) return fail("play mode did not start");
            break;
        default:
            break;
    }
    if (m_play && m_frame > 12 && m_frame < 135) {
        m_gameHasFocus = true;
        m_keysDown[static_cast<std::size_t>(Key::Right)] = true;
    }
    // Phone and tablet previews of the running game (docs/studio.md#phone-and-tablet-previews).
    if (m_frame == 40 && !m_viewport->previewDevice("iphone-14-pro")) return fail("no iPhone preview");
    if (m_frame == 44) {
        const auto& p = m_viewport->preview();
        if (!p.sideways || p.scale < 5.0f || p.screen.x < 320) {
            return fail(std::format("the iPhone preview shows the game {}x{} at {:.2f}x", p.screen.x, p.screen.y, p.scale));
        }
        log::info("Smoke test: previewed on an iPhone: {}x{} at {:.0f}x", p.screen.x, p.screen.y, p.scale);
        m_viewport->previewDevice("ipad");
    }
    if (m_frame == 48) {
        const auto& p = m_viewport->preview();
        if (p.scale < 4.0f) return fail("the iPad preview did not scale the game");
        if (!m_viewport->previewDevice("") || m_viewport->previewDevice("toaster")) return fail("preview choices");
    }
    // Budgets for cheap phones (docs/performance.md#budgets), from Project Settings.
    if (m_frame == 54) {
        if (!m_projectSettings->checkBudgets(m_project->root()) || !m_projectSettings->budgets()->ok()) {
            return fail("the example is not within the budgets for cheap phones");
        }
        log::info("Smoke test: within the budgets for cheap phones ({} checked)", m_projectSettings->budgets()->lines.size());
    }
    // Test > Compare Renderers (docs/gpu-renderer.md#in-studio): the example on an iPhone's screen.
    if (m_frame == 56 && m_options.scriptScreenshotPath.empty() && m_options.explorerScreenshotPath.empty()) {
        startRendererComparison("iphone-14-pro");
        if (!m_rendererCompare.running()) return fail("the renderer comparison did not start");
        m_smokeCompareStarted = SDL_GetTicks();
    }
    if (m_frame == 52 && m_viewport->preview().screen != m_project->manifest().settings.display.virtualResolution) {
        return fail("the game window preview is not the game's own size");
    }
    // Smooth movement (docs/smooth-movement.md), in memory only: the game
    // view draws at the panel's pixels and between ticks.
    if (m_frame == 58) {
        if (smoothMovement()) return fail("the pixel example moves smoothly by itself");
        m_project->manifestForEdit().settings.display.movement = project::Movement::Smooth;
    }
    if (m_frame == 61) m_smokeProgress = m_playProgress;
    if (m_frame == 62) {
        m_project->manifestForEdit().settings.display.movement.reset();
        const float drawn = m_viewport->preview().drawScale;
        if (m_smokeProgress < 0.25f || m_smokeProgress > 0.75f) {
            return fail("smooth movement did not draw half way between ticks while playing");
        }
        if (drawn < 1.0f) return fail("smooth movement: the game view was not drawn");
        log::info("Smoke test: smooth movement while playing: drawn at {:.0f}x the game's pixels, {:.2f} of the way "
                  "between ticks",
                  drawn, m_smokeProgress);
    }
    // Cameras 2.0 (docs/cameras.md), in the running game only: a minimap
    // camera in a corner, a shake, and the world closer on phones.
    if (m_frame == 64 && m_play) {
        scene::Scene& played = m_play->session().scene();
        scene::Camera* main = nullptr;
        for (const scene::Entity e : played.entities()) {
            if (auto* cam = played.tryGet<scene::Camera>(e); cam != nullptr && cam->enabled) {
                main = cam;
                break;
            }
        }
        if (main == nullptr) return fail("the example has no camera");
        scene::shakeCamera(*main, 6.0f, 0.5f, static_cast<float>(m_play->session().elapsedSeconds()));
        const scene::Entity map = played.createEntity("Smoke test minimap");
        played.set<scene::Transform>(map, {});
        scene::Camera mini;
        mini.area = {0.7f, 0.05f, 0.25f, 0.25f};
        mini.zoom = 0.25f;
        mini.order = 1;
        mini.clampToBounds = false;
        mini.background = {20, 24, 40, 255};
        played.set<scene::Camera>(map, mini);
        m_project->manifestForEdit().settings.display.phoneWorldZoom = 1.5f;
        if (!m_viewport->previewDevice("iphone-14-pro")) return fail("no iPhone preview");
    }
    if (m_frame == 67 && m_play) {
        scene::Scene& played = m_play->session().scene();
        const auto& p = m_viewport->preview();
        const auto cameras =
            render::camerasForScene(played, {static_cast<float>(p.screen.x), static_cast<float>(p.screen.y)});
        const scene::Camera* main = nullptr;
        for (const scene::Entity e : played.entities()) {
            if (const auto* cam = played.tryGet<scene::Camera>(e); cam != nullptr && cam->enabled) {
                main = cam;
                break;
            }
        }
        if (p.worldZoom != 1.5f) return fail("the phone preview does not show the world at the phones' zoom");
        if (cameras.size() != 2 || cameras[1].offset.x <= 0.0f || cameras[1].viewport.x >= cameras[0].viewport.x) {
            return fail("the minimap camera is not drawn in its corner");
        }
        if (main == nullptr || (main->shakeOffset.x == 0.0f && main->shakeOffset.y == 0.0f)) {
            return fail("the camera did not shake");
        }
        log::info("Smoke test: cameras while playing: {} drawn (the second {:.0f}x{:.0f} at {:.0f},{:.0f}), the world "
                  "at {:.2f}x on a phone, shaking {:.1f},{:.1f}",
                  cameras.size(), cameras[1].viewport.x, cameras[1].viewport.y, cameras[1].offset.x,
                  cameras[1].offset.y, p.worldZoom, main->shakeOffset.x, main->shakeOffset.y);
        played.destroyEntity(played.findByName("Smoke test minimap"));
        m_project->manifestForEdit().settings.display.phoneWorldZoom = 1.0f;
        m_viewport->previewDevice("");
    }
    if (m_frame == 135) {
        m_keysDown = {};
        if (!m_play) return fail("play mode stopped by itself");
        const auto& state = m_play->session().state();
        if (state.score < 1) return fail("the player did not collect a coin while walking right");
        if (state.scriptErrors > 0) return fail("script errors while playing");
        if (!m_gameAudio) return fail("play mode has no sound");
        log::info("Smoke test: played {} ticks, score {}", m_play->session().tickCount(), state.score);
        requestStopPlay(); // the same path as the Stop button and F5
    }
    if (m_frame == 137) {
        if (m_play) return fail("play mode did not stop");
        // A button that reads the tilesets again while the palette is drawn from them.
        m_document->select(m_document->scene().findByName("Level"));
        m_sharedIds.press("Edit Tile Properties");
    }
    if (m_frame == 139) {
        if (!m_tilesetEditor->isOpen()) return fail("Edit Tile Properties did not open the tile editor");
        log::info("Smoke test: pressed Edit Tile Properties, the tile editor opened");
        m_tilesetEditor->close();
        // Two things at once have buttons of their own, which change what is selected.
        m_smokeThings = m_document->scene().entityCount();
        m_document->setSelection({m_document->scene().findByName("Player"), m_document->scene().findByName("Level")});
        m_sharedIds.press("Duplicate");
    }
    if (m_frame == 141) {
        if (m_document->selection().size() != 2 || m_document->scene().entityCount() != m_smokeThings + 2) {
            return fail("Duplicate in Properties did not copy the two selected things");
        }
        m_sharedIds.press("Delete");
    }
    if (m_frame == 143) {
        if (!m_document->selection().empty() || m_document->scene().entityCount() != m_smokeThings) {
            return fail("Delete in Properties did not take the two copies away");
        }
        log::info("Smoke test: pressed Duplicate and Delete in Properties for two things");
        while (m_document->canUndo())
            m_document->undo();
        m_document->select(m_document->scene().findByName("Player"));
    }
    if (m_frame == 144) {
        if (m_document->isDirty()) return fail("playing changed the edited scene");
        // Playing counted, and the example's coins and rules were found: next is winning.
        if (m_tutorial.step().id != editor::TutorialStepId::Win) {
            return fail(std::format("the tutorial is at '{}', not 'Play and win'", m_tutorial.step().title));
        }
        if (m_options.scriptScreenshotPath.empty() && m_options.explorerScreenshotPath.empty()) {
            m_smokeFinishing = true; // done once the renderer comparison is
        }
    }
    if (m_smokeFinishing) {
        if (m_rendererCompare.running()) {
            if (SDL_GetTicks() - m_smokeCompareStarted > 240000) return fail("the renderer comparison did not finish");
            return;
        }
        const auto& c = m_rendererCompare;
        if (c.state() != RendererCompare::State::Done) return fail(c.summary());
        // Where Studio itself draws with the GPU renderer, the comparison must have run and found the same picture.
        if (m_renderer2d->gpu() && !(c.compared() && c.same())) {
            return fail("the renderer comparison: " + c.summary());
        }
        log::info("Smoke test: compared the renderers on an iPhone: {}", c.summary());
        m_smokeFinishing = false;
        m_smokeStep = -1; // done: screenshot (if any) this frame, then exit
    }
    // --explorer-screenshot: the game tree, World closed, the rules in Server Scripts and a module in Shared.
    if (!m_options.explorerScreenshotPath.empty() && m_document) {
        const scene::Scene& tree = m_document->scene();
        if (m_frame == 146) {
            m_tutorial.stop();
            const scene::Entity rules = tree.findByName("Level Rules");
            if (rules.isNull()) return fail("the example has no Level Rules");
            const auto script = tree.get<scene::Scripts>(rules).items.front().script;
            const scene::Entity shared = scene::findService(tree, scene::ServiceKind::Shared);
            const scene::Entity utils = m_document->createScriptItem(script, "Utils", shared, true);
            m_hierarchy->collapse(tree, scene::findService(tree, scene::ServiceKind::World));
            revealInExplorer(rules);
            revealInExplorer(utils);
            m_document->select(scene::findService(tree, scene::ServiceKind::ServerScripts));
        } else if (m_frame == 150) {
            m_scriptShotFrame = m_frame;
        } else if (m_frame == 151) {
            while (m_document->canUndo()) m_document->undo();
            m_smokeStep = -1;
        }
        return;
    }
    // --script-screenshot: a script in front, suggestions open while typing in a handler.
    if (m_frame == 146) {
        m_tutorial.stop();
        for (const auto& entry : m_project->assets().entries()) {
            if (entry.type != assets::AssetType::Script) continue;
            auto text = m_project->scriptText(entry.id);
            const std::size_t at = text ? text->find("function ") : std::string::npos;
            if (at == std::string::npos) continue;
            openScript(entry.id, static_cast<int>(std::count(text->begin(), text->begin() + static_cast<std::ptrdiff_t>(at), '\n')) + 2);
            m_scriptShotEntry = entry.id;
            break;
        }
        if (m_scriptShotEntry.isNil()) return fail("no script with a function to show");
    }
    if (m_frame == 147 && m_document) {
        // The Explorer shows the game tree with the rules in Server Scripts.
        if (const scene::Entity rules = m_document->scene().findByName("Level Rules"); !rules.isNull()) {
            revealInExplorer(rules);
        }
    }
    if (m_frame == 150) {
        CodeEditorView* code = m_scripts->editor(m_scriptShotEntry);
        if (code == nullptr) return fail("the script did not open");
        code->closeFind();
        code->text().moveEnd(false);
        code->typeText("\nGame.add");
        m_scriptShotFrame = m_frame + 4;
    }
    if (m_scriptShotFrame > 0 && m_frame == m_scriptShotFrame + 1) {
        if (CodeEditorView* code = m_scripts->editor(m_scriptShotEntry)) {
            while (code->text().canUndo()) code->text().undo();
        }
        m_smokeStep = -1;
    }
}

void StudioApp::saveScreenshot(const std::filesystem::path& path) {
    SDL_Surface* surface = SDL_RenderReadPixels(m_sdlRenderer, nullptr);
    if (surface == nullptr) {
        log::error("Could not read back the window: {}", SDL_GetError());
        return;
    }
    if (!SDL_SavePNG(surface, toUtf8(path).c_str())) {
        log::error("Could not save {}: {}", toUtf8(path), SDL_GetError());
    } else {
        log::info("Saved screenshot {}", toUtf8(path));
    }
    SDL_DestroySurface(surface);
}

} // namespace px::studio
