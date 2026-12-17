#include "PlayerApp.hpp"

#include "px/render/DeviceScreens.hpp"

#include "px/project/Package.hpp"
#if defined(PX_HAVE_PLATFORM)
#include "px/online/PlatformClient.hpp"
#endif

#include "px/core/Log.hpp"
#include "px/core/Memory.hpp"
#include "px/render/FrameRecorder.hpp"
#include "px/core/Version.hpp"
#include "NetworkGames.hpp"
#include "px/net/GameShare.hpp"
#include "px/net/Lan.hpp"
#include "px/net/Secure.hpp"
#include "px/net/Udp.hpp"
#include "px/net/WebSocket.hpp"
#include "px/render/SceneRenderer.hpp"
#include "px/runtime/GameLoader.hpp"

#include <SDL3/SDL.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <format>
#include <string_view>

namespace px::player {

namespace {

// Browsers have only the classic renderer, so their menu has no renderer
// row; computers and phones have both (docs/gpu-renderer.md).
constexpr bool kRendererChoice =
#if defined(__EMSCRIPTEN__)
    false;
#else
    true;
#endif

// How the game's picture fills the window when the player keeps the game's choice.
// In a browser the page sets the game's box, so the picture fills it (whole-number
// scaling there left wide borders); elsewhere the game's own setting.
platform::Presentation gamePresentation(project::ScalingMode scaling) {
#if defined(__EMSCRIPTEN__)
    (void)scaling;
    return platform::Presentation::Letterbox;
#else
    return scaling == project::ScalingMode::Integer ? platform::Presentation::IntegerScale
                                                    : platform::Presentation::Letterbox;
#endif
}

bool parseInt(const char* text, int& out) {
    const std::string_view s(text);
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc() && ptr == s.data() + s.size();
}

constexpr Color kHudText{255, 236, 140, 255};
constexpr Color kHudShadow{30, 24, 40, 200};

std::string upper(std::string text) {
    for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

// The name other players see: --name, else PX_PLAYER_NAME, else the user's login name.
std::string defaultPlayerName() {
    for (const char* variable : {"PX_PLAYER_NAME", "USER", "USERNAME"}) {
        if (const char* value = std::getenv(variable); value != nullptr && *value != '\0') return value;
    }
    return "Player";
}

} // namespace

const char* playerUsage() {
    return "usage: px-player [project-dir] [--frames N] [--screenshot FILE.png]\n"
           "                 [--input-script FILE] [--debug] [--scale N] [--verbose]\n"
           "                 [--connect ADDRESS[:PORT] | --host [--port N]] [--name NAME]\n"
           "\n"
           "  project-dir         folder containing project.json; without one, the launcher opens\n"
           "                      (with --frames, the bundled example plays)\n"
           "  --connect ADDRESS   join a multiplayer server (px-server or another player's --host),\n"
           "                      over UDP (HOST[:PORT]) or WebSockets (ws://HOST:PORT/play, wss://...);\n"
           "                      without a project, the game comes from the server (most servers give\n"
           "                      it); the port defaults to 7777\n"
           "  --host              start a server in this window and play on it; others --connect, or\n"
           "                      find it in the launcher (On your network) and get the game from it\n"
           "  --port N            with --host: the UDP port to use (default 7777)\n"
           "  --name NAME         your name in multiplayer (default: your login name)\n"
           "  --avatar LOOK       your avatar (default: the one from your platform login; docs/avatars.md)\n"
           "  --platform URL      a platform (px-platform), with --play ID: play a published game on\n"
           "                      one of its servers, as the account logged in from Studio or\n"
           "                      given with --user NAME --password TEXT [--register]\n"
           "  --window-pos X,Y    place the window at this screen position\n"
           "  --window-size WxH   the window's size in points (try a phone's shape: 844x390)\n"
           "  --safe-area L,T,R,B keep the game this far from the window's edges (a notch: 47,0,47,21)\n"
           "  --device NAME       show the game as on a phone or tablet: its shape, safe area, density\n"
           "                      and text size, scaled to points (iphone-14-pro, iphone-se,\n"
           "                      android-phone, ipad, android-tablet, computer, laptop)\n"
           "  --held HOW          the launcher on --device held upright (the default) or sideways\n"
           "  --check-layout      with --launcher --frames: fail if a button is smaller than a finger\n"
           "                      (44 points on phones) or anything is cut off (docs/launcher.md)\n"
           "  --frames N          run exactly N frames, one simulation tick per frame, then exit\n"
           "                      (online: N ticks on the server, at its pace)\n"
           "  --screenshot FILE   with --frames: save the last frame as a PNG\n"
           "  --effects-on-last-frame  with --frames: work out screen effects and normal-map\n"
           "                      shading for the last frame only (they keep nothing\n"
           "                      between frames; picture checks)\n"
           "  --input-script FILE play scripted input (see docs/input-scripts.md)\n"
           "  --debug             start with the debug overlay (toggle with F1)\n"
           "  --touch             show touch controls; the mouse acts as a finger (to try them)\n"
           "  --test-tools        online: F4 goes away and comes back (as a phone in the background), F6\n"
           "                      loses the connection (it reconnects); Studio's multiplayer test uses it\n"
           "  --performance       log the frame rate, frames drawn and skipped, frame times and memory\n"
           "                      every 5 s (docs/performance.md)\n"
           "  --battery-level N   act as if on the battery with N% left (tests the battery saver)\n"
           "  --renderer WHICH    gpu, classic or auto (the default: the GPU renderer where it runs,\n"
           "                      else the classic one; docs/gpu-renderer.md)\n"
           "  --render-driver NAME the classic renderer on this SDL driver (vulkan, metal, opengles2...;\n"
           "                      the picture checks compare it with the GPU renderer on the same one)\n"
           "  --movement HOW      pixel or smooth: how things move on the screen, whatever the game says\n"
           "                      (docs/smooth-movement.md)\n"
           "  --launcher          open the launcher (the default when no game is given): log in to a\n"
           "                      platform (--platform URL [--user NAME --password TEXT]), browse, play\n"
           "  --invite NAME       with --play: invite this friend once in the game (also from the menu)\n"
           "  --open PAGE         the launcher's first page: game:ID, friends or you; play:ID, join:NAME,\n"
           "                      local:N, lan:N (the Nth game on your network) or server:ID:N (server N\n"
           "                      of a platform game) start a game (with --frames, it also runs N frames)\n"
           "  --package FILE      play a game package (*.pxpkg) instead of a project folder\n"
           "  --token TEXT        with --connect: the connect token of a platform ticket\n"
           "  --server-key KEY    with --connect: the key the server must prove (a ticket's serverKey,\n"
           "                      or what px-server logs); traffic is encrypted either way\n"
           "  --scale N           initial window scale (default: from the project)\n"
           "  --answer-purchases yes|no   with --input-script: how to answer the game's questions\n"
           "                      about buying (default: no; docs/store.md)\n"
           "  --say TEXT          say this in the chat once the game is going (docs/chat.md)\n"
           "\n"
           "  In game: arrows/WASD move, Space/Z/W jump, R restart, F5 reload scripts and\n"
           "           scenes from disk, F1 debug overlay, F2 screenshot, Esc menu (settings, quit).\n"
           "           Gamepads work at once; touch screens get on-screen controls.\n";
}

std::optional<PlayerOptions> parsePlayerArgs(int argc, char** argv, std::string& error) {
    PlayerOptions o;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        const auto value = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        if (arg == "--frames") {
            const char* v = value();
            if (v == nullptr || !parseInt(v, o.frames) || o.frames < 1) {
                error = "--frames needs a positive number";
                return std::nullopt;
            }
        } else if (arg == "--screenshot") {
            const char* v = value();
            if (v == nullptr) {
                error = "--screenshot needs a file name";
                return std::nullopt;
            }
            o.screenshotPath = v;
        } else if (arg == "--say") {
            const char* v = value();
            if (v == nullptr) {
                error = "--say needs the text to say";
                return std::nullopt;
            }
            o.say = v;
        } else if (arg == "--answer-purchases") {
            const char* v = value();
            if (v == nullptr || (std::string_view(v) != "yes" && std::string_view(v) != "no")) {
                error = "--answer-purchases needs yes or no";
                return std::nullopt;
            }
            o.answerPurchasesYes = std::string_view(v) == "yes";
        } else if (arg == "--input-script") {
            const char* v = value();
            if (v == nullptr) {
                error = "--input-script needs a file name";
                return std::nullopt;
            }
            o.inputScriptPath = v;
        } else if (arg == "--scale") {
            const char* v = value();
            if (v == nullptr || !parseInt(v, o.windowScale) || o.windowScale < 1 || o.windowScale > 16) {
                error = "--scale needs a number from 1 to 16";
                return std::nullopt;
            }
        } else if (arg == "--debug") {
            o.debugOverlay = true;
        } else if (arg == "--connect") {
            const char* v = value();
            if (v == nullptr) {
                error = "--connect needs a server address";
                return std::nullopt;
            }
            o.connectAddress = v;
        } else if (arg == "--host") {
            o.host = true;
        } else if (arg == "--window-pos") {
            const char* v = value();
            const std::string_view text = v != nullptr ? v : "";
            const auto comma = text.find(',');
            Vec2i position;
            if (comma == std::string_view::npos ||
                std::from_chars(text.data(), text.data() + comma, position.x).ec != std::errc() ||
                std::from_chars(text.data() + comma + 1, text.data() + text.size(), position.y).ec != std::errc()) {
                error = "--window-pos needs X,Y";
                return std::nullopt;
            }
            o.windowPosition = position;
        } else if (arg == "--window-size" || arg == "--safe-area") {
            // A phone's shape on a computer: its screen (points) and the
            // edges a notch or a home bar keeps clear (left,top,right,bottom).
            const char* v = value();
            std::vector<float> numbers;
            std::string_view text = v != nullptr ? v : "";
            while (!text.empty()) {
                const auto cut = text.find_first_of(",x");
                // strtof, not from_chars: Apple's standard library has no
                // from_chars for floating-point numbers.
                const std::string part(text.substr(0, cut));
                char* end = nullptr;
                const float n = std::strtof(part.c_str(), &end);
                if (part.empty() || end != part.c_str() + part.size() || !(n >= 0.0f)) break;
                numbers.push_back(n);
                if (cut == std::string_view::npos) {
                    text = {};
                } else {
                    text.remove_prefix(cut + 1);
                }
            }
            if (arg == "--window-size") {
                if (numbers.size() != 2 || numbers[0] < 64 || numbers[1] < 64) {
                    error = "--window-size needs WIDTHxHEIGHT (points, at least 64)";
                    return std::nullopt;
                }
                o.windowSize = Vec2i{static_cast<int>(numbers[0]), static_cast<int>(numbers[1])};
            } else {
                if (numbers.size() != 4) {
                    error = "--safe-area needs LEFT,TOP,RIGHT,BOTTOM (points)";
                    return std::nullopt;
                }
                o.safeArea = platform::SafeInsets{numbers[0], numbers[1], numbers[2], numbers[3]};
            }
        } else if (arg == "--device") {
            const char* v = value();
            if (v == nullptr || render::findDeviceScreen(v) == nullptr) {
                std::string names;
                for (const auto& d : render::deviceScreens()) names += std::string(names.empty() ? "" : ", ") + std::string(d.id);
                error = "--device needs one of: " + names;
                return std::nullopt;
            }
            o.device = v;
        } else if (arg == "--held") {
            const char* v = value();
            const std::string_view held = v != nullptr ? v : "";
            if (held != "upright" && held != "sideways") {
                error = "--held needs upright or sideways";
                return std::nullopt;
            }
            o.held = held;
        } else if (arg == "--port") {
            const char* v = value();
            if (v == nullptr || !parseInt(v, o.port) || o.port < 1 || o.port > 65535) {
                error = "--port needs a number from 1 to 65535";
                return std::nullopt;
            }
        } else if (arg == "--name") {
            const char* v = value();
            if (v == nullptr) {
                error = "--name needs a name";
                return std::nullopt;
            }
            o.playerName = v;
        } else if (arg == "--avatar") {
            const char* v = value();
            if (v == nullptr) {
                error = "--avatar needs a look (\"s2;face_smile;...\", docs/avatars.md)";
                return std::nullopt;
            }
            o.avatar = v;
        } else if (arg == "--verbose") {
            o.verbose = true;
        } else if (arg == "--platform" || arg == "--user" || arg == "--password") {
            const char* v = value();
            if (v == nullptr) {
                error = std::format("{} needs a value", arg);
                return std::nullopt;
            }
            (arg == "--platform" ? o.platformUrl : arg == "--user" ? o.user : o.password) = v;
        } else if (arg == "--play") {
            const char* v = value();
            if (v == nullptr || std::from_chars(v, v + std::strlen(v), o.playGame).ec != std::errc() || o.playGame < 1) {
                error = "--play needs a game id";
                return std::nullopt;
            }
        } else if (arg == "--register") {
            o.registerAccount = true;
        } else if (arg == "--launcher") {
            o.launcher = true;
        } else if (arg == "--invite") {
            const char* v = value();
            if (v == nullptr) {
                error = "--invite needs a friend's name";
                return std::nullopt;
            }
            o.invite.emplace_back(v);
        } else if (arg == "--open") {
            const char* v = value();
            if (v == nullptr) {
                error = "--open needs game:ID, friends or you";
                return std::nullopt;
            }
            o.open = v;
        } else if (arg == "--check-layout") {
            o.checkLayout = true;
        } else if (arg == "--touch") {
            o.touch = true;
        } else if (arg == "--test-tools") {
            o.testTools = true;
        } else if (arg == "--performance") {
            o.performance = true;
        } else if (arg == "--effects-on-last-frame") {
            o.effectsOnLastFrame = true;
        } else if (arg == "--battery-level") {
            const char* v = value();
            if (v == nullptr || !parseInt(v, o.batteryLevel) || o.batteryLevel < 0 || o.batteryLevel > 100) {
                error = "--battery-level needs a number from 0 to 100";
                return std::nullopt;
            }
        } else if (arg == "--renderer") {
            const char* v = value();
            o.renderer = v != nullptr ? platform::rendererChoiceFromName(v) : std::nullopt;
            if (!o.renderer) {
                error = "--renderer needs gpu, classic or auto";
                return std::nullopt;
            }
        } else if (arg == "--movement") {
            const char* v = value();
            o.movement = v != nullptr ? project::parseMovement(v) : std::nullopt;
            if (!o.movement) {
                error = "--movement needs pixel or smooth";
                return std::nullopt;
            }
        } else if (arg == "--render-driver") {
            const char* v = value();
            if (v == nullptr || *v == '\0') {
                error = "--render-driver needs the name of one of SDL's renderers (vulkan, metal, opengles2...)";
                return std::nullopt;
            }
            o.renderDriver = v;
        } else if (arg == "--package" || arg == "--token" || arg == "--server-key") {
            const char* v = value();
            if (v == nullptr) {
                error = std::format("{} needs a value", arg);
                return std::nullopt;
            }
            (arg == "--package" ? o.packagePath : arg == "--token" ? o.token : o.serverKey) = v;
        } else if (arg == "--help" || arg == "-h") {
            error.clear();
            return std::nullopt;
        } else if (!arg.starts_with("-") && o.projectDir.empty()) {
            o.projectDir = arg;
        } else {
            error = std::format("unknown argument '{}'", arg);
            return std::nullopt;
        }
    }
    if (!o.screenshotPath.empty() && o.frames == 0) {
        error = "--screenshot requires --frames";
        return std::nullopt;
    }
    if (o.effectsOnLastFrame && o.frames == 0) {
        error = "--effects-on-last-frame requires --frames";
        return std::nullopt;
    }
    if (o.host && !o.connectAddress.empty()) {
        error = "use either --host or --connect, not both";
        return std::nullopt;
    }
    if (o.port != 0 && !o.host) {
        error = "--port goes with --host (with --connect, write ADDRESS:PORT)";
        return std::nullopt;
    }
    if (o.playGame != 0 && o.platformUrl.empty()) {
        error = "--play needs --platform";
        return std::nullopt;
    }
    if (!o.platformUrl.empty() && o.playGame == 0 && !wantsLauncher(o)) {
        error = "--platform goes with --play ID or the launcher (--launcher)";
        return std::nullopt;
    }
    if (!o.invite.empty() && o.playGame == 0) {
        error = "--invite goes with --play (in the launcher, the game's menu invites)";
        return std::nullopt;
    }
    if (!o.open.empty() && !wantsLauncher(o)) {
        error = "--open is for the launcher (--launcher)";
        return std::nullopt;
    }
    if (o.playGame != 0 && (o.host || !o.connectAddress.empty() || !o.projectDir.empty())) {
        error = "--play downloads the game; do not give a project, --host or --connect";
        return std::nullopt;
    }
    return o;
}

namespace {

// Without a project argument: prefer examples/platformer next to the
// executable (packaged builds), then the source tree's copy (dev builds).
// Reads a game package through SDL, which also reaches files inside an
// Android app's assets ("game.pxpkg") and the iOS app bundle.
Result<project::Package> loadPackage(const std::string& path) {
    std::size_t size = 0;
    void* data = SDL_LoadFile(path.c_str(), &size);
    if (data == nullptr) return makeError(ErrorCode::NotFound, "Could not read {}: {}", path, SDL_GetError());
    if (size > project::kMaxPackageBytes) {
        SDL_free(data);
        return makeError(ErrorCode::LimitExceeded, "{} is larger than a game package may be", path);
    }
    auto package = project::decodePackage({static_cast<const std::uint8_t*>(data), size});
    SDL_free(data);
    return package;
}

// Phones and tablets: the game comes in the app as a package.
std::string mobilePackage() {
#if defined(PX_MOBILE_PACKAGE)
#if defined(SDL_PLATFORM_ANDROID)
    return PX_MOBILE_PACKAGE; // in the APK's assets
#else
    const char* base = SDL_GetBasePath();
    return std::string(base != nullptr ? base : "") + PX_MOBILE_PACKAGE;
#endif
#else
    return {};
#endif
}

std::filesystem::path defaultProjectDir() {
    if (const char* base = SDL_GetBasePath()) {
        const auto packaged = std::filesystem::path(base) / "examples" / "platformer";
        std::error_code ec;
        if (std::filesystem::is_regular_file(packaged / "project.json", ec)) return packaged;
    }
    return std::filesystem::path(PX_DEFAULT_PROJECT_DIR);
}

} // namespace

std::vector<DeviceGame> gamesOnThisDevice() {
    std::vector<DeviceGame> out;
    if (const std::string package = mobilePackage(); !package.empty()) {
        auto loaded = loadPackage(package);
        if (!loaded) {
            log::warn("{}", loaded.error().message);
            return out;
        }
        auto files = loaded->toFileSystem();
        auto manifest = project::loadProjectManifest(*files);
        if (!manifest) return out;
        out.push_back({manifest->name, std::string(project::gameTypeName(manifest->settings.gameType)), {}, package});
        return out;
    }
    // The folder of examples (each with a project.json).
    std::error_code ec;
    const auto examples = defaultProjectDir().parent_path();
    for (const auto& entry : std::filesystem::directory_iterator(examples, ec)) {
        if (!entry.is_directory(ec) || !std::filesystem::is_regular_file(entry.path() / "project.json", ec)) continue;
        DirectoryFileSystem files(entry.path());
        auto manifest = project::loadProjectManifest(files);
        if (!manifest) continue;
        out.push_back({manifest->name, std::string(project::gameTypeName(manifest->settings.gameType)), entry.path(), {}});
    }
    std::sort(out.begin(), out.end(), [](const DeviceGame& a, const DeviceGame& b) { return a.title < b.title; });
    return out;
}

void applyScreenOptions(platform::WindowSettings& window, const PlayerOptions& options, bool sideways,
                        std::string_view what) {
    window.windowSize = options.windowSize;
    window.safeArea = options.safeArea;
    const render::DeviceScreen* device = render::findDeviceScreen(options.device);
    if (device == nullptr) return;
    // A phone or tablet on a computer: its screen in points (its pixels
    // divided by its own scale), held the way asked, its safe area, and how
    // many points make an inch there (touch controls in mm).
    const render::DeviceView view = render::deviceView(*device, sideways);
    const float s = device->displayScale;
    window.windowSize = Vec2i{static_cast<int>(std::lround(static_cast<float>(view.pixels.x) / s)),
                              static_cast<int>(std::lround(static_cast<float>(view.pixels.y) / s))};
    window.safeArea = platform::SafeInsets{view.safe.x / s, view.safe.y / s,
                                           (static_cast<float>(view.pixels.x) - view.safe.x - view.safe.w) / s,
                                           (static_cast<float>(view.pixels.y) - view.safe.y - view.safe.h) / s};
    window.pointsPerInch = device->pixelsPerInch / s;
    window.handheld = device->kind != render::ScreenKind::Computer;
    log::info("Showing {} as on {} ({}x{} points{})", what, device->name, window.windowSize->x, window.windowSize->y,
              device->kind == render::ScreenKind::Computer ? "" : sideways ? ", held sideways" : ", held upright");
}

platform::RendererChoice rendererFor(const PlayerOptions& options, const PlayerSettings& settings) {
    if (options.renderer) return *options.renderer;
    return settings.renderer == RendererSetting::Gpu       ? platform::RendererChoice::Gpu
           : settings.renderer == RendererSetting::Classic ? platform::RendererChoice::Classic
                                                           : platform::RendererChoice::Automatic;
}

std::filesystem::path gpuStartFile(const PlayerOptions& options, const std::filesystem::path& settingsFolder) {
    // --renderer (tests, Studio's comparison) is tried every time, whatever happened before.
    if (options.renderer || settingsFolder.empty()) return {};
    return settingsFolder / "gpu-start.txt";
}

bool wantsLauncher(const PlayerOptions& o) {
    if (o.launcher) return true;
#if defined(PX_HAVE_LAUNCHER)
    return o.projectDir.empty() && o.packagePath.empty() && o.connectAddress.empty() && !o.host && o.playGame == 0 &&
           o.frames == 0;
#else
    return false;
#endif
}

Result<std::unique_ptr<PlayerApp>> PlayerApp::create(PlayerOptions options, std::unique_ptr<platform::SdlPlatform>* reuse) {
    if (options.verbose) log::setMinLevel(log::Level::Debug);
#if !defined(__EMSCRIPTEN__)
    if (options.projectDir.empty() && options.packagePath.empty() && !options.connectAddress.empty() && !options.host &&
        options.playGame == 0) {
        // Joining without the game: it comes from the server (docs/multiplayer.md#games-on-your-network).
        std::filesystem::path dir = std::filesystem::temp_directory_path() / "px-network-games";
        if (char* prefs = SDL_GetPrefPath("ProjectPixel", "player")) {
            dir = std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(prefs))) / "network-games";
            SDL_free(prefs);
        }
        log::info("Getting the game from {}", options.connectAddress);
        auto file = fetchNetworkGame(options.connectAddress, options.serverKey, dir);
        if (!file) {
            return makeError(file.error().code, "{} (or give the game: px-player <project> --connect {})",
                             file.error().message, options.connectAddress);
        }
        const std::u8string path = file->u8string();
        options.packagePath.assign(path.begin(), path.end());
    }
#endif
    if (options.projectDir.empty() && options.packagePath.empty()) options.packagePath = mobilePackage();
    std::filesystem::path dir = options.projectDir.empty() ? defaultProjectDir() : options.projectDir;
    const bool platformGame = options.playGame != 0;
    std::unique_ptr<PlayerApp> app(new PlayerApp(std::move(options), dir));
    std::string source = dir.generic_string();
    if (platformGame) {
        if (auto prepared = app->preparePlatformGame(); !prepared) return prepared.error();
        source = std::format("game {} on {}", app->m_options.playGame, app->m_options.platformUrl);
    } else if (!app->m_options.packagePath.empty() || dir.extension() == ".pxpkg") {
        source = app->m_options.packagePath.empty() ? dir.generic_string() : app->m_options.packagePath;
        auto package = loadPackage(source);
        if (!package) return package.error();
        app->m_files = package->toFileSystem();
    }

    auto game = runtime::loadGame(*app->m_files);
    if (!game) return game.error();
    app->m_game = std::move(game.value());
    for (const auto& w : app->m_game.warnings) log::warn("{}", w);
    log::info("Loaded project '{}' from {} ({} scripts)", app->m_game.manifest.name, source,
              app->m_game.scripts->size());

    const auto& display = app->m_game.manifest.settings.display;
    platform::WindowSettings window;
    window.title = std::format("{} - {}", app->m_game.manifest.name, version::productName);
    if (platformGame) {
        window.title = std::format("{} - {} - {}", app->m_game.manifest.name, app->m_platformName, version::productName);
    } else if (!app->m_options.gameTitle.empty()) {
        window.title = std::format("{} - {} - {}", app->m_options.gameTitle, app->m_options.playerName, version::productName);
    } else if (app->m_options.host || !app->m_options.connectAddress.empty()) {
        // Online, several windows of the same game are told apart by name.
        window.title = std::format("{} - {} - {}", app->m_game.manifest.name,
                                   app->m_options.playerName.empty() ? defaultPlayerName() : app->m_options.playerName,
                                   version::productName);
    }
    window.position = app->m_options.windowPosition;
    window.virtualResolution = display.virtualResolution;
    window.presentation = gamePresentation(display.scaling);
    window.windowScale = app->m_options.windowScale > 0 ? app->m_options.windowScale : display.windowScale;
    window.expand = display.fit == project::ScreenFit::Expand;
    applyScreenOptions(window, app->m_options, display.heldAs() != project::Orientation::Portrait, "the game");
    app->m_deterministic = app->m_options.frames > 0;
    // Saved settings; runs with --frames (tests, screenshots) use the defaults.
    const char* prefs = app->m_deterministic ? nullptr : SDL_GetPrefPath("ProjectPixel", "player");
    if (prefs != nullptr) {
        app->m_settingsFile = std::filesystem::path(prefs) / "settings.txt";
        SDL_free(const_cast<char*>(prefs));
        app->m_settings = PlayerSettings::load(app->m_settingsFile);
        app->loadTouchLayout(app->m_settingsFile.parent_path());
    }
    app->m_savedTouch = app->m_settings.touch;
    if (app->m_options.touch) app->m_settings.touch = TouchMode::On;
    window.vsync = !app->m_deterministic && app->m_settings.vsync;
    window.mouseAsTouch = app->m_options.touch;
    window.renderer = rendererFor(app->m_options, app->m_settings);
    window.renderDriver = app->m_options.renderDriver;
    app->m_rendererAtStart = window.renderer;
    window.gpuStartFile = gpuStartFile(app->m_options, app->m_settingsFile.parent_path());
    if (app->m_settings.scaling != Scaling::GameDefault) {
        window.presentation = app->m_settings.scaling == Scaling::PixelPerfect ? platform::Presentation::IntegerScale
                                                                               : platform::Presentation::Letterbox;
    }
    if (reuse != nullptr && *reuse) {
        // Everything that can fail is done: take the window now.
        app->m_platform = std::move(*reuse);
        app->m_platform->reconfigure(window);
    } else {
        auto platform = platform::SdlPlatform::create(window);
        if (!platform) return platform.error();
        app->m_platform = std::move(platform.value());
    }
    // Phones and tablets: held the way the game is made for.
    const project::Orientation held = display.heldAs();
    app->m_platform->setOrientation(held == project::Orientation::Portrait ? platform::Orientation::Portrait
                                    : held == project::Orientation::Any    ? platform::Orientation::Any
                                                                           : platform::Orientation::Landscape);
    app->m_mixer = std::make_unique<audio::Mixer>();
    app->m_audioDevice = platform::SdlAudio::open(*app->m_mixer);
    app->makeGameMedia();
    // The game's look (docs/high-resolution.md) and movement
    // (docs/smooth-movement.md); the phone checks read these lines.
    if (display.look == project::Look::Smooth) {
        log::info("Look: smooth (smooth pictures shrink through their smaller copies)");
    } else {
        log::info("Look: pixel (pixel-perfect pictures)");
    }
    if (app->smoothMovement()) {
        log::info("Movement: smooth (things move by the screen's pixels, {:.2f} a game pixel, drawn between "
                  "ticks; pixel art stays sharp when turned or scaled)",
                  app->m_platform->gameScale());
    } else {
        log::info("Movement: pixel (things move by whole game pixels)");
    }

    app->m_clock = FixedStepClock(1.0 / app->m_game.manifest.settings.tickRate);
    app->m_showDebug = app->m_options.debugOverlay;
    app->m_actions = runtime::ActionSet(app->m_game.manifest.input);
    app->layoutTouchControls();
    if (platformGame || app->m_options.host || !app->m_options.connectAddress.empty()) {
        if (auto started = app->startNetwork(); !started) return started.error();
    } else if (auto started = app->restart(); !started) {
        return started.error();
    }

    if (!app->m_options.inputScriptPath.empty()) {
        const auto& path = app->m_options.inputScriptPath;
        DirectoryFileSystem scriptDir(path.has_parent_path() ? path.parent_path() : std::filesystem::path("."));
        auto text = scriptDir.readText(path.filename().generic_string());
        if (!text) return text.error();
        auto script = runtime::InputScript::parse(text.value(), app->m_actions);
        if (!script) return makeError(script.error().code, "{}: {}", path.generic_string(), script.error().message);
        app->m_script = std::move(script.value());
        app->m_scriptPlayer.emplace(*app->m_script);
        log::info("Playing input script {} ({} ticks)", path.generic_string(), app->m_script->totalTicks());
    }
    app->m_pendingInvites = app->m_options.invite;
    app->m_lastTime = app->m_platform->secondsSinceStart();
    app->m_statsSince = app->m_lastTime;
    app->m_sameSince = app->m_lastTime;
#if defined(__EMSCRIPTEN__)
    app->m_skipSame = false; // the browser asks for each frame and keeps the canvas itself
#endif
    app->m_pacer.setRefreshRate(app->m_platform->refreshRate());
    log::info("Frames: the screen refreshes {}; {}", app->m_pacer.refreshRate() > 0.0
                  ? std::format("{:.0f} times a second", app->m_pacer.refreshRate()) : std::string("at an unknown rate"),
              app->m_skipSame ? "frames the same as the last one are not drawn again" : "every frame is drawn");
    return app;
}

std::unique_ptr<platform::SdlPlatform> PlayerApp::releaseWindow() {
    if (networked()) m_net->disconnect();
    m_net.reset();
    m_hostServer.reset();
    m_session.reset();
    m_gameAudio.reset();
    m_sounds.reset();
    m_audioDevice.reset();
    m_mixer.reset();
    m_fonts.reset();
    m_avatars.reset();
    m_shapes.reset();
    m_textures.reset(); // frees the game's textures in the window's renderer
    m_ui.reset();
    m_recorder.reset();
    if (m_platform) m_platform->clearInput();
    return std::move(m_platform);
}

std::string PlayerApp::endMessage() const {
    if (m_quitRequested) return {}; // the player left
    if (networked() && m_net->status() == net::GameClient::Status::Disconnected) return m_net->statusText();
    return {};
}

PlayerApp::PlayerApp(PlayerOptions options, std::filesystem::path projectDir)
    : m_options(std::move(options)), m_files(std::make_unique<DirectoryFileSystem>(std::move(projectDir))) {}

px::Status PlayerApp::preparePlatformGame() {
#if defined(PX_HAVE_PLATFORM)
    online::PlatformClient platform(m_options.platformUrl);
    const auto dir = online::userPlatformDir();
    if (!m_options.user.empty()) {
        auto auth = m_options.registerAccount ? platform.registerAccount(m_options.user, m_options.password)
                                              : platform.login(m_options.user, m_options.password);
        if (!auth) return auth.error();
        m_platformName = auth->user.username;
        m_options.platformToken = auth->token;
        if (auto saved = online::saveLogin(dir, {m_options.platformUrl, m_platformName, auth->token}); !saved) {
            log::warn("{}", saved.error().message);
        }
    } else {
        const auto saved = online::loadSavedLogin(dir);
        if (!saved || saved->platformUrl != platform.baseUrl()) {
            return makeError(ErrorCode::AccessDenied,
                             "Not logged in to {}: log in from Studio (Platform panel) or add --user NAME --password TEXT",
                             m_options.platformUrl);
        }
        platform.setToken(saved->token);
        auto me = platform.me();
        if (!me) return makeError(me.error().code, "Logging in as {}: {}", saved->username, me.error().message);
        m_platformName = me->username;
        m_options.platformToken = saved->token;
    }
    log::info("Joining game {} on {} as {}", m_options.playGame, m_options.platformUrl, m_platformName);
    auto ticket = platform.join(m_options.playGame);
    if (!ticket) return ticket.error();
    online::PackageCache cache(dir / "packages");
    auto bytes = cache.get(platform, ticket->packageHash);
    if (!bytes) return bytes.error();
    auto package = project::decodePackage(bytes.value());
    if (!package) return package.error();
    m_files = package->toFileSystem();
    m_ticketToken = ticket->token;
    m_ticketServerKey = ticket->serverKey;
    m_ticketAddress = std::format("{}:{}", ticket->host, ticket->port);
    return {};
#else
    return makeError(ErrorCode::Unsupported, "This build cannot connect to a platform");
#endif
}

void PlayerApp::makeGameMedia() {
    m_gameAudio.reset();
    m_fonts.reset();
    m_textures = std::make_unique<render::TextureCache>(m_platform->renderer(), *m_files, m_game.manifest.assets);
    m_fonts = std::make_unique<render::FontCache>(m_platform->renderer(), *m_textures, *m_files, m_game.manifest.assets);
    m_fonts->setFallbacks(m_game.manifest.settings.display.fallbackFonts);
    m_avatars = std::make_unique<render::AvatarTextures>(m_platform->renderer());
    if (!m_shapes) m_shapes = std::make_unique<render::ShapeTextures>(gfx());
    m_sounds = std::make_unique<audio::SoundLibrary>(*m_files, m_game.manifest.assets);
    m_sounds->preload();
    m_gameAudio = std::make_unique<audio::GameAudio>(*m_mixer, *m_sounds);
    applyVolumes();
}

void PlayerApp::applyVolumes() {
    m_mixer->setMasterVolume(static_cast<float>(m_settings.volume) / 100.0f);
    m_mixer->setBusVolume(audio::Bus::Music, static_cast<float>(m_settings.musicVolume) / 100.0f);
    m_mixer->setBusVolume(audio::Bus::Effects, static_cast<float>(m_settings.effectsVolume) / 100.0f);
}

// Sounds of the ticks just played, then everything that follows the scene.
void PlayerApp::playSounds() {
    const Vec2i res = screenSize();
    scene::Scene& scene = currentScene();
    // Letters typing out make their sound on this device (docs/text.md#typing-out).
    std::vector<runtime::SoundEvent> typing;
    m_typingSounds.update(scene, pictureGameTime(), typing);
    if (!typing.empty()) {
        m_gameAudio->play(typing, scene);
        if (!m_typingLogged) {
            m_typingLogged = true;
            log::info("Typing out: letters appear one after another, with their sound made on this device");
        }
    }
    if (networked()) {
        const auto sounds = m_net->takeSounds();
        m_gameAudio->play(sounds, scene, m_net->player());
        m_gameAudio->update(scene, m_net->music(),
                            audio::listenerForScene(scene, {static_cast<float>(res.x), static_cast<float>(res.y)}));
    } else {
        m_gameAudio->update(scene, m_session->musicFor(runtime::kNoPlayer),
                            audio::listenerForScene(scene, {static_cast<float>(res.x), static_cast<float>(res.y)}));
    }
}

// The avatar you wear (docs/avatars.md): --avatar, else the one the
// launcher (or Studio) saved when you logged in to a platform.
std::string PlayerApp::avatarLook() const {
    if (!m_options.avatar.empty()) return m_options.avatar;
#if defined(PX_HAVE_PLATFORM)
    return online::loadSavedAvatar(online::userPlatformDir());
#else
    return {};
#endif
}

runtime::SessionOptions PlayerApp::sessionOptions() const {
    runtime::SessionOptions options;
    options.localAvatar = avatarLook();
    return options;
}

px::Status PlayerApp::restart() {
    auto session = runtime::startSession(m_game, sessionOptions());
    if (!session) return session.error();
    if (m_gameAudio) m_gameAudio->stopAll();
    m_session = std::move(session.value());
    m_bindings = runtime::KeyBindings(m_game.manifest.input, m_session->actions());
    m_previousHeld = 0;
    m_clock.reset();
    m_tickBlend.forget();
    m_typingSounds.clear();
    m_tickProgress = 1.0f;
    m_loadError.clear();
    if (m_script) m_scriptPlayer.emplace(*m_script);
    return {};
}

px::Status PlayerApp::startNetwork() {
    std::string target = m_ticketAddress.empty() ? m_options.connectAddress : m_ticketAddress;
    const bool webSocket = target.starts_with("ws://") || target.starts_with("wss://");
    if (!webSocket && !net::udpSupported()) {
        return makeError(ErrorCode::Unsupported, "This build joins games over WebSockets only (ws:// or wss:// addresses)");
    }
    std::uint16_t port = net::kDefaultPort;
    if (m_options.host) {
        if (m_options.port > 0) port = static_cast<std::uint16_t>(m_options.port);
        // Others on the network find the game in their launcher and get it from here.
        auto beacon = std::make_shared<net::LanBeacon>();
        auto endpoint = net::listenUdp(port, 8, beacon);
        if (!endpoint) return endpoint.error();
        net::ServerOptions serverOptions;
        serverOptions.name = std::format("{}'s game", m_options.playerName.empty() ? defaultPlayerName()
                                                                                    : m_options.playerName);
        serverOptions.lanBeacon = beacon;
        auto full = project::collectPackage(*m_files);
        auto shared = full ? net::shareGame(*full) : Result<net::SharedGame>(full.error());
        if (shared) {
            serverOptions.sharedGame = std::make_shared<const net::SharedGame>(std::move(*shared));
        } else {
            log::warn("Players who do not have the game cannot get it from here: {}", shared.error().message);
        }
        auto server = net::GameServer::create(m_game, std::move(endpoint.value()), serverOptions);
        if (!server) return server.error();
        m_hostServer = std::move(server.value());
        log::info("Hosting '{}' on UDP port {}. Others join with: px-player --connect <this computer's address>:{}",
                  m_game.manifest.name, port, port);
        target = std::format("127.0.0.1:{}", port);
    }
    m_connectTarget = target;
    auto endpoint = net::connectToServer(target, net::kDefaultPort);
    if (!endpoint) return endpoint.error();
    net::ClientOptions clientOptions;
    clientOptions.avatar = avatarLook();
    clientOptions.playerName = !m_platformName.empty() ? m_platformName
                               : m_options.playerName.empty() ? defaultPlayerName()
                                                              : m_options.playerName;
    clientOptions.token = !m_ticketToken.empty() ? m_ticketToken : m_options.token;
    const std::string& serverKey = !m_ticketServerKey.empty() ? m_ticketServerKey : m_options.serverKey;
    if (!serverKey.empty()) {
        auto key = net::decodeServerKey(serverKey);
        if (!key) return makeError(ErrorCode::InvalidArgument, "--server-key: {}", key.error().message);
        clientOptions.serverKey = *key;
    }
    auto client = net::GameClient::create(m_game, std::move(endpoint.value()), clientOptions);
    if (!client) return client.error();
    m_net = std::move(client.value());
    m_bindings = runtime::KeyBindings(m_game.manifest.input, m_actions);
    m_previousHeld = 0;
    m_clock.reset();
    log::info("Connecting to {} as '{}'", m_connectTarget, clientOptions.playerName);
    return {};
}

scene::Scene& PlayerApp::currentScene() { return networked() ? m_net->view() : m_session->scene(); }

bool PlayerApp::smoothMovement() const {
    return m_options.movement.value_or(m_game.manifest.settings.display.movementOrLook()) == project::Movement::Smooth;
}

double PlayerApp::gameSeconds() const {
    return networked() ? m_platform->secondsSinceStart() : m_session->elapsedSeconds();
}

std::optional<double> PlayerApp::pictureGameTime() const {
    if (networked()) return m_net->viewTime();
    if (m_session == nullptr) return std::nullopt;
    return m_session->elapsedSeconds();
}

PlayerApp::HudState PlayerApp::hudState() const {
    HudState h;
    if (networked()) {
        const net::NetGameState& g = m_net->game();
        h.objective = g.objective;
        h.levelComplete = g.levelComplete;
        h.completionMessage = g.completionMessage;
        h.scriptErrors = g.scriptErrors;
        h.lastScriptError = g.lastScriptError;
        h.restartTicks = g.restartTicks;
    } else {
        const auto& s = m_session->state();
        h.objective = s.objective;
        h.levelComplete = s.levelComplete;
        h.completionMessage = s.completionMessage;
        h.scriptErrors = s.scriptErrors;
        h.lastScriptError = s.lastScriptError;
    }
    return h;
}

void PlayerApp::reload() {
    if (networked()) {
        log::warn("Reloading from disk is not available while playing online");
        return;
    }
    // Reads project.json, the start scene and every script again, so edits to
    // Luau scripts or scene files take effect without restarting the program.
    // If anything fails to load, the current game keeps running and the
    // error is shown on screen. (Window and resolution settings are not re-applied.)
    auto game = runtime::loadGame(*m_files);
    if (!game) {
        m_loadError = game.error().message;
        log::error("Reload failed: {}", m_loadError);
        return;
    }
    auto session = runtime::startSession(game.value(), sessionOptions());
    if (!session) {
        m_loadError = session.error().message;
        log::error("Reload failed: {}", m_loadError);
        return;
    }
    for (const auto& w : game->warnings) log::warn("{}", w);
    m_session.reset(); // the old session references the old game's scripts
    m_game = std::move(game.value());
    makeGameMedia();
    m_session = std::move(session.value());
    m_bindings = runtime::KeyBindings(m_game.manifest.input, m_session->actions());
    m_previousHeld = 0;
    m_clock.reset();
    m_tickBlend.forget();
    m_typingSounds.clear();
    m_tickProgress = 1.0f;
    m_loadError.clear();
    if (m_script) m_scriptPlayer.emplace(*m_script);
    log::info("Reloaded '{}' ({} scripts)", m_game.manifest.name, m_game.scripts->size());
}

render::SceneRenderOptions PlayerApp::uiOptions() {
    render::SceneRenderOptions options;
    options.viewer = networked() ? static_cast<int>(m_net->player()) : 0;
    // Online, the loading screen (Loads First) shows until the game has loaded.
    options.screenItems = networked() && !m_net->loaded() ? scene::ScreenItems::LoadingScreen
                                                          : scene::ScreenItems::PlayerScreen;
    applyScreenItemScale(options);
    return options;
}

std::uint32_t PlayerApp::buttonActions(const std::vector<Vec2>& points) {
    if (points.empty()) return 0;
    const scene::Scene& scene = currentScene();
    const Vec2i res = screenSize();
    // The game's buttons are on its screen, whatever the cameras show.
    render::Camera2D camera;
    camera.viewport = {static_cast<float>(res.x), static_cast<float>(res.y)};
    const render::SceneRenderOptions options = uiOptions();
    std::uint32_t held = 0;
    for (const Vec2 p : points) {
        const std::string action = render::buttonActionAt(scene, camera, p, options);
        if (action.empty()) continue;
        const int index = m_actions.find(action);
        if (index >= 0 && index < 32) held |= 1u << index;
    }
    return held;
}

runtime::InputFrame PlayerApp::nextInput() {
    if (m_scriptPlayer) return m_scriptPlayer->next();
    if (m_menuOpen || m_storeAsk || m_chatOpen || m_chatPick || m_layoutEditing) {
        // Nothing pressed in the menu (or a question about buying) reaches the game,
        // not even after it closes.
        m_platform->clearPressedKeys();
        m_platform->clearPressedPad();
        m_platform->clearTaps();
        m_platform->clearClicks();
        m_previousHeld = 0;
        return {};
    }
    // Keyboard, gamepads and touch together. A key, button or tap released
    // between two ticks still counts as one press.
    const std::vector<Vec2> fingers = m_platform->touches();
    std::uint32_t touchHeld = 0;
    std::uint32_t touchTapped = 0;
    std::optional<Vec2> stick;
    if (touchVisible()) {
        // Turning the phone or moving the window to another screen changes
        // how many pixels make a millimetre.
        const float density = m_platform->virtualPixelsPerMm();
        if (std::fabs(density - m_touchDensity) > 0.05f * std::max(density, 0.1f)) layoutTouchControls();
        std::vector<runtime::TouchFinger> tracked;
        for (const auto& f : m_platform->fingers()) tracked.push_back({f.id, f.position});
        // A thumb landing on one of the game's own buttons presses it, not the joystick.
        m_touch.update(tracked, [this](Vec2 p) { return buttonActions({p}) != 0; });
        touchHeld = m_touch.held();
        touchTapped = m_touch.tappedActions(m_platform->taps());
        stick = m_touch.move();
        if (stick && !m_stickLogged && stick->x * stick->x + stick->y * stick->y > 0.8f) {
            m_stickLogged = true; // once: for tests on phones (tools/android/emulator_check.sh)
            log::info("Touch joystick pushed ({:.2f}, {:.2f})", stick->x, stick->y);
        }
        // A quick tap (down and up between two frames) counts as pressed too.
        if (m_settings.vibration && (m_touch.newlyPressed() | touchTapped) != 0) {
            if (!m_tapLogged) log::info("Touch button pressed (a tap of vibration)");
            m_tapLogged = true;
            m_platform->tapFeedback();
        }
    }
    // The game's own buttons: fingers and the mouse on them press their actions.
    std::vector<Vec2> pointing = fingers;
    if (m_platform->mouseDown() && m_platform->mouse()) pointing.push_back(*m_platform->mouse());
    touchHeld |= buttonActions(pointing);
    std::vector<Vec2> quick = m_platform->taps();
    quick.insert(quick.end(), m_platform->clicks().begin(), m_platform->clicks().end());
    touchTapped |= buttonActions(quick);
    m_touchHeld = touchHeld;
    const std::uint32_t tapped = m_bindings.heldActions(m_platform->keysPressed()) |
                                 m_bindings.heldActions(m_platform->padPressed()) | touchTapped;
    const std::uint32_t held =
        m_bindings.heldActions(m_platform->keysDown()) | m_bindings.heldActions(m_platform->padDown()) | touchHeld | tapped;
    m_platform->clearPressedKeys();
    m_platform->clearPressedPad();
    m_platform->clearTaps();
    m_platform->clearClicks();
    runtime::InputFrame frame{held, (held & ~m_previousHeld) | tapped};
    // How far the joystick or a gamepad's stick is pushed (docs/input-devices.md#analog-movement).
    if (stick) {
        frame.setMove(*stick);
    } else if (const auto pad = m_platform->padStick()) {
        frame.setMove(*pad);
    }
    m_previousHeld = held;
    return frame;
}

void PlayerApp::runTick() {
    if (networked()) {
        if (m_hostServer) m_hostServer->tick();
        // Input (and a scripted route) starts once the server has let us in;
        // until then only the loading screen's scripts run (Loads First).
        if (m_net->status() != net::GameClient::Status::Playing) {
            m_net->tick({});
            return;
        }
        m_net->tick(nextInput());
        ++m_netTicks;
        return;
    }
    m_session->tick(nextInput());
    m_gameAudio->play(m_session->sounds(), m_session->scene());
    for (const auto& event : m_session->events()) {
        switch (event.type) {
            case runtime::GameEvent::Type::ObjectiveChanged:
                log::info("{}", event.text);
                break;
            case runtime::GameEvent::Type::PlayerRespawned:
                log::info("Player fell and respawned");
                break;
            case runtime::GameEvent::Type::LevelCompleted:
                log::info("Level complete after {:.2f} s: {}", m_session->elapsedSeconds(), event.text);
                break;
            case runtime::GameEvent::Type::ScoreChanged:
            case runtime::GameEvent::Type::ScriptError: // already logged by the session
            case runtime::GameEvent::Type::ScriptEvent:
                break;
        }
    }
}

PlayerApp::Status PlayerApp::iterate() {
    const double now = m_platform->secondsSinceStart();
    const double elapsed = now - m_lastTime;
    m_lastTime = now;

    processLifecycle(now);
    updateUiScale();
    handleMenuInput();
    handleChatInput(chatClock());
    if (m_quitRequested) return Status::Success;
    if (!m_menuOpen) m_inviteOpen = false;
    updateInvites();
    // Deterministic runs alone advance exactly one tick per frame regardless
    // of speed; online the server's clock rules, so ticks follow real time.
    // Real time snapped to the screen's refresh, so frames that come a little
    // early or late still move the game evenly (docs/performance.md#smooth-frames).
    const double paced = m_deterministic ? elapsed : m_pacer.pace(elapsed);
    updateBatterySaver(now);
    int steps = m_deterministic && !networked() ? 1 : m_clock.advance(paced);
    // Playing alone, the menu (and a question about buying) pauses the game.
    if ((m_menuOpen || m_storeAsk || m_layoutEditing) && !networked()) steps = 0;
    if (networked()) {
        m_net->receive(now);
        updateReconnect(now);
        if (const int status = static_cast<int>(m_net->status()); status != m_netStatus) {
            m_netStatus = status;
            if (m_net->status() == net::GameClient::Status::Disconnected) log::warn("{}", m_net->statusText());
        }
        const auto& g = m_net->game();
        m_netMostPlayers = std::max(m_netMostPlayers, g.players.size());
        if (g.levelComplete && !m_netLevelComplete) log::info("Level complete (online), score {}", g.score);
        m_netLevelComplete = g.levelComplete;
        m_netCompletedOnce = m_netCompletedOnce || g.levelComplete;
    }
    // A turned phone or a resized window: the game's screen may have grown
    // or shrunk (fit: expand). Cameras and the touch controls follow.
    const Vec2 view{static_cast<float>(screenSize().x), static_cast<float>(screenSize().y)};
    if (m_session) {
        m_session->setViewSize(view);
        m_session->setViewZoom(m_worldZoom);
    }
    if (m_net) {
        m_net->setViewSize(view);
        m_net->setViewZoom(m_worldZoom);
    }
    if (m_platform->screenChanges() != m_screenSeen) {
        m_screenSeen = m_platform->screenChanges();
        layoutTouchControls();
        m_redraw = true;
        m_pacer.setRefreshRate(m_platform->refreshRate()); // maybe another screen
    }
    // Smooth movement (docs/smooth-movement.md): the picture is drawn the part
    // of the way from the last tick to the next that time has gone, so a
    // screen showing more pictures a second than the game's ticks moves
    // evenly. Test runs (--frames) show each tick as it is, the same every time.
    const bool paused = (m_menuOpen || m_storeAsk || m_layoutEditing) && !networked();
    const bool betweenTicks = smoothMovement() && !m_deterministic;
    for (int i = 0; i < steps; ++i) {
        if (betweenTicks && !networked() && i + 1 == steps) m_tickBlend.remember(m_session->scene());
        runTick();
    }
    if (!paused) m_tickProgress = betweenTicks ? static_cast<float>(std::clamp(m_clock.alpha(), 0.0, 1.0)) : 1.0f;
    if (networked()) m_net->updateView(now, m_tickProgress);
    collectChat(chatClock());
    // Effects follow the game: frozen while it is paused, one tick a frame in deterministic runs.
    m_effectsDt = paused ? 0.0 : (m_deterministic && !networked() ? steps * m_session->fixedDelta() : paced);
    m_effectsTime += m_effectsDt;
    collectStore(now);
    collectDevices(now);
    playSounds();

    drawFrame();
    ++m_frame;
    // The FPS counter shows frames drawn on the screen.
    if (m_shownLast) ++m_fpsFrames;
    m_fpsTimer += elapsed;
    if (m_fpsTimer >= 0.5) {
        m_fps = m_fpsFrames / m_fpsTimer;
        m_fpsFrames = 0;
        m_fpsTimer = 0.0;
    }
    m_stats.add(m_workDone - now, m_shownLast);
    if (m_options.performance) reportPerformance(m_platform->secondsSinceStart(), false);
    waitForNextFrame(now);
    if (m_options.frames > 0 && networked()) {
        // Online, --frames counts ticks played on the server (or ends at a disconnect).
        const bool gone = m_net->status() == net::GameClient::Status::Disconnected && !m_reconnect.active;
        if (m_netTicks >= m_options.frames || gone) {
            if (m_options.performance) reportPerformance(m_platform->secondsSinceStart(), true);
            log::info("Finished {} ticks online: {}, score {}, level complete: {}, {} players (most at once {})",
                      m_netTicks, m_net->statusText(), m_net->game().score, m_netCompletedOnce,
                      m_net->game().players.size(), m_netMostPlayers);
            return Status::Success;
        }
        return Status::Continue;
    }
    if (m_options.frames > 0 && m_frame >= m_options.frames) {
        if (m_options.performance) reportPerformance(m_platform->secondsSinceStart(), true);
        const auto& state = m_session->state();
        log::info("Finished {} frames: score {}, objective \"{}\", level complete: {}, {} respawns, {} script errors",
                  m_frame, state.score, state.objective, state.levelComplete, state.respawns, state.scriptErrors);
        return Status::Success;
    }
    return Status::Continue;
}

void PlayerApp::drawFrame() {
    auto& renderer = gfx();
    const Vec2i res = screenSize();
    const Vec2 viewport{static_cast<float>(res.x), static_cast<float>(res.y)};
    scene::Scene& scene = currentScene();
    // Playing alone with smooth movement: everything a part of the way from
    // the last tick, for this picture only (put back after drawing the scene).
    std::optional<runtime::TickBlend::Scope> blended;
    if (!networked() && m_tickProgress < 1.0f) blended.emplace(m_tickBlend, scene, m_tickProgress);
    // Every enabled camera in its part of the screen (docs/cameras.md); the
    // main one for the debug outlines and name tags.
    std::vector<render::Camera2D> cameras = render::camerasForScene(scene, viewport, m_worldZoom, shakeFactor());
    render::Camera2D camera = render::cameraForScene(scene, viewport, m_worldZoom, shakeFactor());
    // Smooth movement: things move by the screen's own pixels, not the game's,
    // and pixel art stays sharp between them (docs/smooth-movement.md).
    if (smoothMovement() && m_platform->gameScale() > 0.0f) {
        camera.snap = m_platform->gameScale();
        camera.smoothPixelArt = true;
        for (render::Camera2D& c : cameras) {
            c.snap = m_platform->gameScale();
            c.smoothPixelArt = true;
        }
    }

    renderer.beginFrame(scene.settings().backgroundColor);
    m_particles.update(scene, static_cast<float>(m_effectsDt));
    render::SceneRenderOptions drawing;
    drawing.fonts = m_fonts.get();
    drawing.avatars = m_avatars.get();
    drawing.viewer = networked() ? static_cast<int>(m_net->player()) : 0;
    drawing.screenItems = uiOptions().screenItems;
    drawing.particles = &m_particles;
    drawing.time = m_effectsTime;
    drawing.gameTime = pictureGameTime(); // texts typing out (docs/text.md#typing-out)
    drawing.tilesets = m_game.tilesets.get();
    drawing.effects = m_settings.screenEffects;
    // Light detail stops at the screen's own pixels (docs/lighting.md#detail).
    drawing.screenPixels = m_platform->gameScale();
    applyScreenItemScale(drawing);
    if (!m_menuOpen && !m_storeAsk) {
        if (const auto fingers = m_platform->touches(); !fingers.empty()) {
            drawing.pointer = fingers.front();
            drawing.pointerDown = true;
        } else if (!m_platform->touchUsed()) {
            drawing.pointer = m_platform->mouse();
            drawing.pointerDown = m_platform->mouseDown();
        }
    }
    render::renderScene(scene, cameras, viewport, renderer, *m_textures, drawing);
    if (m_showDebug) render::renderCollisionOverlay(scene, camera, renderer, m_textures.get());
    if (networked()) drawNameTags(camera);
    blended.reset(); // the game's own places again
    drawHud();
    if (networked() && m_net->status() != net::GameClient::Status::Playing) drawConnectionStatus();
    if (m_showDebug) drawDebugInfo();
    if (touchVisible() && !m_menuOpen && !m_chatOpen && !m_layoutEditing) drawTouchControls();
    if (!m_menuOpen) drawChat();
    if (m_settings.showFps) {
        const std::string fps = std::format("{:.0f} FPS", m_fps);
        // In UI pixels, below the touch controls' pause button (game pixels).
        const float width = uiSize().x;
        const Vec2 at{std::round(width - 6 - render::IRenderer2D::kDebugGlyphSize * static_cast<float>(fps.size())),
                      touchVisible() ? std::round(toUi({0, m_touch.pauseButton().y + m_touch.pauseButton().h}).y + 4) : 6.0f};
        ui().drawDebugText({at.x + 1, at.y + 1}, fps, kHudShadow);
        ui().drawDebugText(at, fps, colors::white);
    }
    if (m_storeAsk && !m_menuOpen) drawStore();
    if (!m_storeNotice.empty() && m_platform->secondsSinceStart() < m_storeNoticeUntil) {
        const float width = static_cast<float>(uiScreen().x);
        constexpr float g = render::IRenderer2D::kDebugGlyphSize;
        const std::string text = upper(m_storeNotice);
        const float w = g * static_cast<float>(text.size()) + 12;
        const Rect box{std::round((width - w) * 0.5f), 20, w, g + 8};
        ui().fillRect(box, Color{20, 16, 40, 220});
        ui().drawRect(box, kHudText);
        ui().drawDebugText({box.x + 6, box.y + 4}, text, colors::white);
    }
    if (m_layoutEditing) drawLayoutEdit();
    if (m_menuOpen) drawMenu();

    const bool lastFrame = m_options.frames > 0 && m_frame + 1 >= m_options.frames;
    const bool shotNow = lastFrame && !m_options.screenshotPath.empty();
    if (!showFrame(m_platform->secondsSinceStart(), shotNow || !m_pendingScreenshot.empty())) return;
    m_platform->frameShown();
    if (shotNow) saveScreenshot(m_options.screenshotPath);
    if (!m_pendingScreenshot.empty()) {
        saveScreenshot(m_pendingScreenshot);
        m_pendingScreenshot.clear();
    }
    m_platform->renderer().endFrame();
}

render::IRenderer2D& PlayerApp::gfx() {
    // The window (and its renderer) can be handed over to the launcher and back.
    if (!m_recorder || &m_recorder->target() != &m_platform->renderer()) {
        m_recorder = std::make_unique<render::FrameRecorder>(m_platform->renderer());
    }
    return *m_recorder;
}

bool PlayerApp::showFrame(double now, bool mustShow) {
    const bool changed = !m_recorder->sameAsShown();
    if (changed) m_sameSince = now;
    // A frame like the last one shown is not drawn again; once a second it
    // is anyway, in case the system lost what was on the screen.
    // Nothing reaches the screen of an app in the background, and phones do
    // not allow drawing there (iOS stops graphics work from the background).
    const bool show = !m_inBackground &&
                      (changed || mustShow || m_redraw || !m_skipSame || now - m_lastShown >= 1.0);
    m_workDone = m_platform->secondsSinceStart();
    m_shownLast = show;
    if (!show) {
        ++m_framesSkipped;
        return false;
    }
    // Picture checks (--effects-on-last-frame): screen effects (and the
    // shading of lights by normal maps) keep nothing
    // from one frame to the next, so only the frame kept needs them; on
    // software graphics and the processor they are most of a run's time.
    const bool lastFrame = m_options.frames > 0 && m_frame + 1 >= m_options.frames;
    m_recorder->replay(!m_options.effectsOnLastFrame || lastFrame);
    m_workDone = m_platform->secondsSinceStart();
    m_redraw = false;
    m_lastShown = now;
    ++m_framesShown;
    return true;
}

void PlayerApp::waitForNextFrame(double frameStart) {
#if defined(__EMSCRIPTEN__)
    (void)frameStart; // the browser paces frames itself
#else
    if (m_deterministic) return; // tests run as fast as they can
    // The player's frame limit and the battery saver cap the frame rate.
    double rate = m_settings.frameLimit > 0 ? m_settings.frameLimit : 0.0;
    if (m_batterySaving) rate = rate > 0.0 ? std::min(rate, kBatterySaverRate) : kBatterySaverRate;
    if (!m_shownLast) {
        // Nothing was drawn, so nothing waited for the screen: wait for its
        // next refresh here, or longer once nothing has moved for a while
        // (docs/performance.md#nothing-moves). A touch or a key still counts
        // at the next frame.
        const double screen = m_pacer.refreshRate() > 0.0 ? m_pacer.refreshRate() : 60.0;
        const double idle = frameStart - m_sameSince >= kIdleAfter ? std::min(screen, kIdleRate) : screen;
        rate = rate > 0.0 ? std::min(rate, idle) : idle;
    } else if (!m_settings.vsync && rate <= 0.0) {
        m_limiter.reset();
        return; // the player turned vsync off and has no limit: as fast as it goes
    }
    if (rate <= 0.0) {
        m_limiter.reset(); // vsync paced this frame
        return;
    }
    const double wait = m_limiter.wait(m_platform->secondsSinceStart(), rate);
    if (wait > 0.0) SDL_DelayPrecise(static_cast<Uint64>(wait * 1.0e9));
#endif
}

void PlayerApp::updateBatterySaver(double now) {
    // Battery levels change slowly: asking every 20 s is plenty.
    if (now - m_batteryChecked < 20.0 && m_batteryChecked >= 0.0) return;
    m_batteryChecked = now;
    int percent = -1;
    bool battery = false;
    if (m_options.batteryLevel >= 0) {
        battery = true;
        percent = m_options.batteryLevel;
    } else {
        battery = platform::SdlPlatform::onBattery(percent);
    }
    const bool low = battery && percent >= 0 && percent <= kBatteryLowPercent;
    const bool saving = m_settings.batterySaver == BatterySaver::On || (m_settings.batterySaver == BatterySaver::Auto && low);
    m_batterySaving = saving && !m_deterministic;
    // For tests on phones (tools/android/perf_check.sh) and the player's log.
    std::string line;
    if (m_batterySaving) {
        line = std::format("Battery saver on: at most {:.0f} frames a second ({})", kBatterySaverRate,
                           m_settings.batterySaver == BatterySaver::On ? std::string("turned on in the menu")
                                                                        : std::format("on the battery, {}% left", percent));
    } else {
        line = battery && percent >= 0 ? std::format("Battery saver off (on the battery, {}% left)", percent)
                                       : std::string("Battery saver off");
    }
    if (line != m_batteryLogged) {
        // The first "off" is only interesting in a detailed log.
        if (m_batteryLogged.empty() && !m_batterySaving) {
            log::debug("{}", line);
        } else {
            log::info("{}", line);
        }
        m_batteryLogged = std::move(line);
    }
}

void PlayerApp::reportPerformance(double now, bool final) {
    if (!final && now - m_statsSince < 5.0) return;
    const double seconds = std::max(1e-6, now - m_statsSince);
    const auto s = m_stats.summary();
    const ProcessMemory memory = processMemory();
    constexpr double mib = 1024.0 * 1024.0;
    // One line that tools/android/perf_check.sh reads (docs/performance.md#measuring).
    log::info("Performance: {:.0f} frames a second, {:.0f} drawn ({} drawn, {} the same and not drawn in {:.1f} s); "
              "frame work {:.2f} ms on average, {:.2f} ms for 95%, {:.2f} ms at worst; memory {:.0f} MiB (most {:.0f} "
              "MiB), textures {:.2f} MiB; battery saver {}",
              s.frames / seconds, s.drawn / seconds, s.drawn, s.skipped, seconds, s.averageMs, s.p95Ms, s.worstMs,
              static_cast<double>(memory.resident) / mib, static_cast<double>(memory.peak) / mib,
              m_textures ? static_cast<double>(m_textures->bytes()) / mib : 0.0, m_batterySaving ? "on" : "off");
    if (final) {
        log::info("Frames in this run: {} drawn, {} the same as the last and not drawn", m_framesShown, m_framesSkipped);
    }
    m_stats.clear();
    m_statsSince = now;
}

void PlayerApp::drawHud() {
    auto& r = ui();
    const HudState state = hudState();
    const float width = static_cast<float>(uiScreen().x);
    const float height = static_cast<float>(uiScreen().y);
    constexpr float g = render::IRenderer2D::kDebugGlyphSize;
    // The engine's own words: the small pixel font, or the font the game
    // chose for them (docs/text.md#the-engines-own-words), at about the same
    // size: letters as tall as the pixel font's.
    const std::optional<assets::AssetId> wordsFont = m_game.manifest.settings.display.uiFont;
    constexpr float kWordsSize = 11.0f; // UI pixels an em: capitals about 8 tall
    const auto wordsIn = [&](const std::string& s) -> std::optional<std::pair<render::LoadedFont, float>> {
        if (!wordsFont || !m_fonts) return std::nullopt;
        const render::LoadedFont font = m_fonts->get(*wordsFont, kWordsSize, m_uiScale.screenPerPixel, s);
        if (font.data == nullptr || font.data == m_fonts->builtIn().data) return std::nullopt;
        // Outline fonts come at the size asked; a bitmap font is scaled to it.
        const float fontPixels =
            static_cast<float>(font.data->size) / static_cast<float>(std::max(font.data->detail, 1));
        const float k = m_fonts->isOutline(*wordsFont) ? 1.0f : kWordsSize / std::max(fontPixels, 1.0f);
        return std::pair{font, k};
    };
    const auto measure = [&](const std::string& s) {
        if (const auto f = wordsIn(s)) return render::layoutText(*f->first.data, s).size.x * f->second;
        return g * static_cast<float>(s.size());
    };
    const auto text = [&](Vec2 p, const std::string& s, Color c) {
        if (const auto f = wordsIn(s)) {
            const render::TextLayout layout = render::layoutText(*f->first.data, s);
            scene::Text style;
            style.color = c;
            style.shadow = kHudShadow;
            // The pixel font's 8 rows hold capitals from the top: lift the
            // font's line so its capitals land about there too.
            const float lift = std::round(kWordsSize * 0.2f);
            render::drawTextLayout(r, f->first, layout, style, {p.x, p.y - lift}, f->second,
                                   std::max(m_uiScale.screenPerPixel, 1.0f));
            return;
        }
        r.drawDebugText({p.x + 1, p.y + 1}, s, kHudShadow);
        r.drawDebugText(p, s, c);
    };

    // The objective line is set by scripts (Game.setObjective).
    if (!state.objective.empty()) text({6, 6}, state.objective, kHudText);
    const std::string& error = !m_loadError.empty() ? m_loadError : state.lastScriptError;
    if (gameSeconds() < 6.0 && !m_scriptPlayer && error.empty()) {
        // For what the player is holding: the keyboard, a gamepad or the screen.
        const bool padInUse = m_platform->gamepadCount() > 0 && m_platform->lastPadUse() > m_platform->lastTouchUse();
        std::string hint;
        float y = height - 14;
        if (m_layoutEditing) {
            // The layout's own hints are at the top.
        } else if (touchVisible()) {
            // The floating joystick shows only faintly until a thumb lands.
            if (m_touch.style() == runtime::TouchStyle::FloatingStick && m_touch.stick().shown) {
                hint = "THUMB ON THE LEFT TO MOVE";
                y = std::round(height * 0.55f);
            }
        } else if (padInUse) {
            hint = "STICK MOVES  START: MENU";
        } else {
            hint = m_game.manifest.settings.gameType == project::GameType::TopDown ? "ARROWS MOVE  R RESTART"
                                                                                 : "ARROWS MOVE  SPACE JUMP  R RESTART";
            if (networked()) {
                hint.resize(hint.size() - std::string_view("  R RESTART").size()); // the server restarts
                if (chatAllowed()) hint += "  ENTER CHAT";
            }
        }
        // A narrow screen (a game held upright): the short way of saying it.
        if (measure(hint) > width - 8.0f) {
            if (hint == "THUMB ON THE LEFT TO MOVE") hint = "THUMB HERE TO MOVE";
            if (hint.starts_with("ARROWS MOVE")) hint = "ARROWS MOVE";
            if (hint.starts_with("STICK MOVES")) hint = "STICK MOVES";
        }
        if (!hint.empty()) text({std::round((width - measure(hint)) * 0.5f), y}, hint, colors::white);
    }
    if (state.levelComplete) {
        std::string line1 = state.completionMessage.empty() ? std::string("LEVEL COMPLETE!") : state.completionMessage;
        const std::size_t maxChars = static_cast<std::size_t>((width - 32) / g);
        if (line1.size() > maxChars) line1.resize(maxChars);
        while (line1.size() > 1 && measure(line1) > width - 32)
            line1.pop_back();
        std::string line2 = "PRESS R TO PLAY AGAIN";
        if (networked()) {
            line2 = state.restartTicks > 0
                        ? std::format("NEXT ROUND IN {}", (state.restartTicks + m_net->tickRate() - 1) / m_net->tickRate())
                        : std::string("WAITING FOR THE SERVER");
        }
        const float boxW = std::max(measure(line1), measure(line2)) + 24;
        const Rect box{(width - boxW) * 0.5f, height * 0.5f - 22, boxW, 44};
        r.fillRect(box, Color{20, 16, 40, 200});
        r.drawRect(box, kHudText);
        text({std::round((width - measure(line1)) * 0.5f), box.y + 9}, line1, kHudText);
        text({std::round((width - measure(line2)) * 0.5f), box.y + 27}, line2, colors::white);
    }

    // Online: how many are playing, top right.
    if (networked() && m_net->status() == net::GameClient::Status::Playing) {
        const std::size_t n = m_net->game().players.size();
        const std::string line = n == 1 ? std::string("1 PLAYER") : std::format("{} PLAYERS", n);
        text({width - 6 - measure(line), 18}, line, colors::white); // below the objective
    }

    // Script and reload errors are shown on screen so creators notice them.
    if (!error.empty()) {
        const std::size_t perLine = static_cast<std::size_t>((width - 8) / g);
        std::vector<std::string> lines = {!m_loadError.empty() ? "RELOAD FAILED (F5 TO RETRY):"
                                                                : std::format("SCRIPT ERRORS: {}", state.scriptErrors)};
        for (std::size_t i = 0; i < error.size() && lines.size() < 4; i += perLine) lines.push_back(error.substr(i, perLine));
        const float boxH = static_cast<float>(lines.size()) * 10.0f + 4.0f;
        const float y0 = height - boxH;
        r.fillRect({0, y0, width, boxH}, Color{120, 20, 30, 220});
        for (std::size_t i = 0; i < lines.size(); ++i) {
            r.drawDebugText({4, y0 + 3 + static_cast<float>(i) * 10.0f}, lines[i], colors::white);
        }
    }
}

void PlayerApp::drawNameTags(const render::Camera2D& camera) {
    auto& r = ui();
    scene::Scene& scene = m_net->view();
    const scene::Entity own = m_net->character();
    constexpr float g = render::IRenderer2D::kDebugGlyphSize;
    for (const scene::Entity e : scene.entities()) {
        const auto* player = scene.tryGet<scene::Player>(e);
        if (player == nullptr || player->name.empty() || e == own) continue;
        const Vec2 position = scene.worldPosition(e);
        float top = position.y;
        if (const auto* sprite = scene.tryGet<scene::Sprite>(e)) top -= sprite->size.y * sprite->pivot.y;
        const Vec2 at = toUi(camera.worldToScreen({position.x, top}));
        // Away (their app is in the background, or their connection was lost): greyed.
        const std::string name = upper(player->name) + (player->away ? " (AWAY)" : "");
        const Vec2 p{std::round(at.x - g * static_cast<float>(name.size()) * 0.5f), std::round(at.y - g - 3.0f)};
        r.drawDebugText({p.x + 1, p.y + 1}, name, kHudShadow);
        r.drawDebugText(p, name, player->away ? Color{150, 150, 160, 255} : colors::white);
    }
}

namespace {
constexpr double kSilenceSeconds = 5.0;    // nothing from the server for this long: the connection is gone
constexpr double kReconnectSeconds = 55.0; // trying for this long (servers keep places for 60 s)
double retryDelay(int attempts) { return attempts <= 1 ? 1.0 : attempts == 2 ? 2.0 : attempts == 3 ? 3.0 : 5.0; }
} // namespace

void PlayerApp::processLifecycle(double now) {
    const int bits = m_lifecycle.exchange(0);
    if (bits == 0) return;
    if ((bits & 1) != 0 && !m_inBackground) {
        m_inBackground = true;
        m_backgroundSince = now;
        // Alone, the game pauses behind the menu; online, the others see this player as away.
        if (!m_deterministic && !m_menuOpen) {
            m_menuOpen = true;
            m_menuItem = 0;
        }
        if (networked() && m_net->status() == net::GameClient::Status::Playing) m_net->setAway(true);
        log::info("The app went to the background");
    }
    if ((bits & 2) != 0 && m_inBackground) {
        m_inBackground = false;
        m_redraw = true; // the system may have thrown away what was on the screen
        if (networked()) m_net->setAway(false);
        log::info("The app is back in front after {:.0f} s", now - m_backgroundSince);
    }
}

bool PlayerApp::platformConnection() const {
    return !m_options.platformUrl.empty() && !m_options.platformToken.empty() &&
           (!m_ticketToken.empty() || !m_options.token.empty());
}

void PlayerApp::updateReconnect(double now) {
    if (m_hostServer) return; // this window is the server
    const auto status = m_net->status();
    if (!m_reconnect.active) {
        // A server that stops answering (another network, a tunnel, the app
        // was asleep) is treated as gone at once rather than after ENet's timeout.
        if (status == net::GameClient::Status::Playing && !m_inBackground && m_net->secondsSinceHeard(now) > kSilenceSeconds) {
            m_net->dropConnection("The server stopped answering");
        }
        if (m_net->status() != net::GameClient::Status::Disconnected || !m_net->canReconnect() || m_quitRequested ||
            m_reconnect.gaveUp || !m_net->joinedOnce()) {
            return;
        }
        m_reconnect = {};
        m_reconnect.active = true;
        m_reconnect.since = now;
        m_reconnect.nextAt = now;
        m_reconnect.why = m_net->statusText();
        log::warn("Connection lost ({}); reconnecting", m_reconnect.why);
        return;
    }
    if (status == net::GameClient::Status::Playing) {
        log::info("Reconnected after {:.1f} s ({} {}){}", now - m_reconnect.since, m_reconnect.attempts,
                  m_reconnect.attempts == 1 ? "try" : "tries", m_net->resumed() ? "" : ": the old place was gone");
        m_reconnect = {};
        return;
    }
    // A platform ticket on its way.
    if (m_reconnect.ticket.valid()) {
        if (m_reconnect.ticket.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        auto ticket = m_reconnect.ticket.get();
        if (!ticket) {
            log::warn("Reconnecting: {}", ticket.error().message);
        } else if (auto endpoint = net::connectToServer(ticket->address, net::kDefaultPort); endpoint) {
            std::optional<crypto::PublicKey> key;
            if (auto decoded = net::decodeServerKey(ticket->serverKey); decoded) key = *decoded;
            m_connectTarget = ticket->address;
            m_net->reconnect(std::move(endpoint.value()), ticket->token, key);
            return;
        }
    }
    if (status != net::GameClient::Status::Disconnected) return; // an attempt is under way
    if (!m_net->canReconnect() || now - m_reconnect.since > kReconnectSeconds) {
        m_reconnect.active = false;
        m_reconnect.gaveUp = true;
        log::warn("Could not reconnect: {}", m_net->statusText());
        return;
    }
    if (now >= m_reconnect.nextAt) startReconnectAttempt(now);
}

void PlayerApp::startReconnectAttempt(double now) {
    ++m_reconnect.attempts;
    m_reconnect.nextAt = now + retryDelay(m_reconnect.attempts);
    log::info("Reconnecting (try {})", m_reconnect.attempts);
    if (platformConnection()) {
#if defined(PX_HAVE_PLATFORM)
        // Platform servers take each ticket once: a fresh one, back to the same server.
        m_reconnect.ticket = std::async(std::launch::async, [url = m_options.platformUrl, token = m_options.platformToken]()
                                                                -> Result<Reconnect::Ticket> {
            online::PlatformClient platform(url);
            platform.setToken(token);
            platform.setTimeoutSeconds(8);
            auto ticket = platform.rejoin();
            if (!ticket) return ticket.error();
            Reconnect::Ticket t;
            t.address = net::udpSupported() ? std::format("{}:{}", ticket->host, ticket->port) : ticket->webSocket;
            t.token = ticket->token;
            t.serverKey = ticket->serverKey;
            return t;
        });
        return;
#endif
    }
    auto endpoint = net::connectToServer(m_connectTarget, net::kDefaultPort);
    if (!endpoint) {
        log::warn("Reconnecting: {}", endpoint.error().message);
        return;
    }
    m_net->reconnect(std::move(endpoint.value()));
}

void PlayerApp::drawConnectionStatus() {
    auto& r = ui();
    const float width = static_cast<float>(uiScreen().x);
    const float height = static_cast<float>(uiScreen().y);
    constexpr float g = render::IRenderer2D::kDebugGlyphSize;
    const std::size_t maxChars = static_cast<std::size_t>((width - 24) / g);
    std::vector<std::string> lines;
    if (m_reconnect.active && m_net->status() != net::GameClient::Status::Playing) {
        static const char* dots[] = {"", ".", "..", "..."};
        lines = {"CONNECTION LOST",
                 std::format("RECONNECTING{}", dots[static_cast<int>(m_platform->secondsSinceStart() * 3.0) % 4]),
                 m_reconnect.attempts > 1 ? std::format("TRY {}", m_reconnect.attempts) : std::string(),
                 "YOUR PLACE IS KEPT FOR A MINUTE"};
        std::erase(lines, std::string());
    } else switch (m_net->status()) {
        case net::GameClient::Status::Connecting: lines = {upper("Connecting to " + m_connectTarget) + "..."}; break;
        case net::GameClient::Status::Joining: lines = {"JOINING..."}; break;
        case net::GameClient::Status::Disconnected: {
            lines.push_back(m_reconnect.gaveUp ? "COULD NOT RECONNECT" : "DISCONNECTED");
            const std::string why = upper(m_net->statusText());
            for (std::size_t i = 0; i < why.size() && lines.size() < 5; i += maxChars) lines.push_back(why.substr(i, maxChars));
            lines.push_back("PRESS ESC TO QUIT");
            break;
        }
        case net::GameClient::Status::Playing: return;
    }
    for (auto& line : lines) {
        if (line.size() > maxChars) line.resize(maxChars);
    }
    std::size_t widest = 0;
    for (const auto& line : lines) widest = std::max(widest, line.size());
    const float boxW = g * static_cast<float>(widest) + 24;
    const float boxH = static_cast<float>(lines.size()) * 12.0f + 14.0f;
    const Rect box{std::round((width - boxW) * 0.5f), std::round((height - boxH) * 0.5f), boxW, boxH};
    r.fillRect(box, Color{20, 16, 40, 220});
    r.drawRect(box, kHudText);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const float x = std::round((width - g * static_cast<float>(lines[i].size())) * 0.5f);
        r.drawDebugText({x, box.y + 8 + static_cast<float>(i) * 12.0f}, lines[i], i == 0 ? kHudText : colors::white);
    }
}

void PlayerApp::drawDebugInfo() {
    auto& r = ui();
    std::vector<std::string> lines;
    if (networked()) {
        const net::ClientStats st = m_net->stats();
        const double seconds = std::max(1.0, m_platform->secondsSinceStart());
        const auto own = m_net->predictedPosition();
        lines = {
            std::format("FPS {:.0f}  PING {:.0f} MS  LOSS {:.0f}%", m_fps, st.roundTripMs, st.packetLoss * 100.0),
            std::format("DOWN {:.1f} KB/S  UP {:.1f} KB/S", static_cast<double>(st.bytesReceived) / 1024.0 / seconds,
                        static_cast<double>(st.bytesSent) / 1024.0 / seconds),
            std::format("SNAPSHOTS {}  DROPPED {}  {} B", st.snapshots, st.snapshotsDropped, st.lastSnapshotBytes),
            std::format("CORRECTIONS {}  LAST {:.2f}  PENDING {}", st.corrections, st.lastCorrection, st.pendingInputs),
            own ? std::format("PLAYER {} AT {:.1f},{:.1f}", m_net->player(), own->x, own->y)
                : std::format("PLAYER {}", m_net->player()),
        };
        if (m_hostServer) {
            lines.push_back(std::format("HOSTING: {} PLAYING, TICK {}", m_hostServer->playerCount(),
                                        m_hostServer->ticksRun()));
        }
    } else {
        std::string playerLine = "PLAYER -";
        if (const auto* t = m_session->scene().tryGet<scene::Transform>(m_session->player())) {
            playerLine = std::format("PLAYER {:.1f},{:.1f}", t->position.x, t->position.y);
        }
        lines = {
            std::format("FPS {:.0f}  TICK {}", m_fps, m_session->tickCount()),
            std::format("ENTITIES {}", m_session->scene().entityCount()),
            playerLine,
            std::format("SCRIPTS {}  LUAU {} KIB", m_session->scripts().stats().instances,
                        m_session->scripts().stats().memoryBytes / 1024),
        };
    }
    float y = 18;
    for (const auto& line : lines) {
        r.fillRect({4, y - 1, render::IRenderer2D::kDebugGlyphSize * static_cast<float>(line.size()) + 4, 10},
                   Color{0, 0, 0, 150});
        r.drawDebugText({6, y}, line, colors::white);
        y += 10;
    }
}

void PlayerApp::saveScreenshot(const std::filesystem::path& path) {
    if (auto status = m_platform->saveScreenshot(path); !status) {
        log::error("{}", status.error().message);
    } else {
        log::info("Saved screenshot {}", path.generic_string());
    }
}

PlayerApp::Status PlayerApp::handleEvent(const SDL_Event& event) {
    // A phone call, the home button, another app (docs/multiplayer.md#staying-connected).
    // These can come on the system's thread: they set bits for the game's
    // thread, and are handled at once when this is it (iOS may not run
    // another frame before it suspends the app).
    if (event.type == SDL_EVENT_WILL_ENTER_BACKGROUND || event.type == SDL_EVENT_DID_ENTER_BACKGROUND) {
        m_lifecycle.fetch_or(1);
        // No sound from an app in the background.
        if (event.type == SDL_EVENT_DID_ENTER_BACKGROUND && m_audioDevice) m_audioDevice->pause(true);
        if (SDL_IsMainThread()) processLifecycle(m_platform->secondsSinceStart());
        return Status::Continue;
    }
    if (event.type == SDL_EVENT_WILL_ENTER_FOREGROUND || event.type == SDL_EVENT_DID_ENTER_FOREGROUND) {
        m_lifecycle.fetch_or(2);
        if (event.type == SDL_EVENT_WILL_ENTER_FOREGROUND && m_audioDevice) m_audioDevice->pause(false);
        if (SDL_IsMainThread()) processLifecycle(m_platform->secondsSinceStart());
        return Status::Continue;
    }
    switch (event.type) {
        // What was on the screen may be gone: the next frame is drawn even if it did not change.
        case SDL_EVENT_WINDOW_EXPOSED:
        case SDL_EVENT_WINDOW_SHOWN:
        case SDL_EVENT_WINDOW_RESTORED:
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        case SDL_EVENT_RENDER_TARGETS_RESET:
        case SDL_EVENT_RENDER_DEVICE_RESET: m_redraw = true; break;
        default: break;
    }
    // A key, a touch, the mouse or a pad: back to full speed at once (the
    // loop slows down only when nothing has changed or been touched for a while).
    if (event.type >= SDL_EVENT_KEY_DOWN && event.type < SDL_EVENT_CLIPBOARD_UPDATE) {
        m_sameSince = m_platform->secondsSinceStart();
    }
    if (m_platform->processEvent(event)) return Status::Success;
    // The chat box takes the keyboard while it is open (docs/chat.md).
    if (event.type == SDL_EVENT_KEY_DOWN && (!event.key.repeat || m_chatOpen) && handleChatKey(event.key.scancode)) {
        return Status::Continue;
    }
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && m_storeAsk && !m_menuOpen) {
        // A question about buying takes the keyboard until it is answered.
        switch (event.key.scancode) {
            case SDL_SCANCODE_LEFT:
            case SDL_SCANCODE_RIGHT:
            case SDL_SCANCODE_UP:
            case SDL_SCANCODE_DOWN:
            case SDL_SCANCODE_TAB: m_storeChoice = 1 - m_storeChoice; break;
            case SDL_SCANCODE_RETURN:
            case SDL_SCANCODE_KP_ENTER:
            case SDL_SCANCODE_SPACE: answerStore(m_storeChoice == 0); break;
            case SDL_SCANCODE_Y: answerStore(true); break;
            case SDL_SCANCODE_N:
            case SDL_SCANCODE_ESCAPE:
            case SDL_SCANCODE_AC_BACK: answerStore(false); break;
            default: break;
        }
        return Status::Continue;
    }
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        switch (event.key.scancode) {
            case SDL_SCANCODE_ESCAPE:
            case SDL_SCANCODE_AC_BACK: // Android's back button
                if (networked() && m_net->status() == net::GameClient::Status::Disconnected) return Status::Success;
                if (m_layoutEditing) {
                    finishLayoutEdit(); // back: done, kept
                    break;
                }
                if (m_inviteOpen) {
                    m_inviteOpen = false; // back to the menu
                    break;
                }
                m_menuOpen = !m_menuOpen;
                m_menuItem = 0;
                log::info("Menu {}", m_menuOpen ? "opened" : "closed");
                break;
            case SDL_SCANCODE_UP:
                if (m_menuOpen) menuMove(-1);
                break;
            case SDL_SCANCODE_DOWN:
                if (m_menuOpen) menuMove(1);
                break;
            case SDL_SCANCODE_LEFT:
                if (m_menuOpen) menuChange(-1);
                break;
            case SDL_SCANCODE_RIGHT:
                if (m_menuOpen) menuChange(1);
                break;
            case SDL_SCANCODE_RETURN:
            case SDL_SCANCODE_SPACE:
                if (m_menuOpen) menuChange(0);
                break;
            case SDL_SCANCODE_R:
                if (networked()) break; // the server restarts the level
                log::info("Restarting");
                if (auto status = restart(); !status) m_loadError = status.error().message;
                break;
            case SDL_SCANCODE_F5:
                log::info("Reloading project from disk");
                reload();
                break;
            case SDL_SCANCODE_F1:
                m_showDebug = !m_showDebug;
                break;
            case SDL_SCANCODE_F4:
                // Trying PlayerAway / PlayerBack (docs/studio.md#testing-multiplayer).
                if (m_options.testTools && networked()) {
                    m_testAway = !m_testAway;
                    m_net->setAway(m_testAway);
                    log::info("Test: {}", m_testAway ? "away (as if the app were in the background)" : "back");
                }
                break;
            case SDL_SCANCODE_F6:
                if (m_options.testTools && networked() && m_net->status() == net::GameClient::Status::Playing) {
                    log::info("Test: losing the connection");
                    m_net->dropConnection("Test: the connection was dropped (F6)");
                }
                break;
            case SDL_SCANCODE_F2:
                // Captured during the next frame, after drawing and before presenting.
                ++m_screenshotCounter;
                m_pendingScreenshot = std::format("px-screenshot-{}.png", m_screenshotCounter);
                break;
            default:
                break;
        }
    }
    if (m_quitRequested) {
        if (networked()) m_net->disconnect();
        return Status::Success;
    }
    return Status::Continue;
}

// --- Touch controls and the menu ----------------------------------------------------------------

namespace {
constexpr int kInviteRows = 8; // friends shown at once
const char* scalingName(Scaling s) {
    return s == Scaling::PixelPerfect ? "PIXEL PERFECT" : s == Scaling::Fit ? "FIT SCREEN" : "GAME DEFAULT";
}
const char* touchName(TouchMode t) { return t == TouchMode::On ? "ON" : t == TouchMode::Off ? "OFF" : "AUTO"; }
const char* stickName(StickMode s) { return s == StickMode::Fixed ? "FIXED" : s == StickMode::DPad ? "D-PAD" : "FLOATING"; }
const char* sizeName(ControlSize s) { return s == ControlSize::Small ? "SMALL" : s == ControlSize::Large ? "LARGE" : "MEDIUM"; }
const char* batterySaverName(BatterySaver s) { return s == BatterySaver::On ? "ON" : s == BatterySaver::Off ? "OFF" : "AUTO"; }
const char* textSizeName(TextSize s) { return s == TextSize::Large ? "LARGE" : s == TextSize::Largest ? "LARGEST" : "NORMAL"; }
} // namespace

// The renderer's menu row: the setting, what draws now, and that a change
// waits for the next start.
std::string PlayerApp::rendererMenuText() const {
    const char* setting = m_settings.renderer == RendererSetting::Gpu       ? "GPU"
                          : m_settings.renderer == RendererSetting::Classic ? "CLASSIC"
                                                                            : "AUTO";
    const bool gpuNow = m_platform->gpuRenderer() != nullptr;
    const bool same = m_settings.renderer == RendererSetting::Auto
                          ? m_options.renderer.value_or(platform::RendererChoice::Automatic) ==
                                platform::RendererChoice::Automatic
                          : (m_settings.renderer == RendererSetting::Gpu) == gpuNow;
    // Asked for the GPU renderer, but it does not run here (or stopped the app once).
    if (m_settings.renderer == RendererSetting::Gpu && m_rendererAtStart == platform::RendererChoice::Gpu && !gpuNow) {
        return "RENDERER: GPU (CAN'T RUN)";
    }
    if (!same) return std::format("RENDERER: {} (NEXT START)", setting);
    if (m_settings.renderer == RendererSetting::Auto) return std::format("RENDERER: AUTO ({})", gpuNow ? "GPU" : "CLASSIC");
    return std::format("RENDERER: {}", setting);
}

render::ScaledRenderer& PlayerApp::ui() {
    // The window (and its renderer) can be handed over to the launcher and back.
    if (!m_ui || &m_ui->target() != &gfx()) m_ui = std::make_unique<render::ScaledRenderer>(gfx(), m_uiScale.factor);
    return *m_ui;
}

void PlayerApp::updateUiScale() {
    render::UiScaleInput in;
    in.screen = screenSize();
    in.gameScale = m_platform->gameScale();
    in.displayScale = m_platform->displayScale();
    in.textSize = m_settings.textSize == TextSize::Large ? 1.5f : m_settings.textSize == TextSize::Largest ? 2.0f : 1.0f;
    m_uiScale = render::computeUiScale(in);
    ui().setFactor(m_uiScale.factor);
    // The game's own screen items: larger on phones and tablets if the creator asked.
    const Vec2i output = m_platform->outputSize();
    m_screenKind = render::screenKind({static_cast<float>(output.x), static_cast<float>(output.y)},
                                      m_platform->outputPixelsPerMm(), m_platform->handheld());
    const auto& display = m_game.manifest.settings.display;
    const float wanted = m_screenKind == render::ScreenKind::Phone    ? display.phoneScreenScale
                         : m_screenKind == render::ScreenKind::Tablet ? display.tabletScreenScale
                                                                      : 1.0f;
    const float gameScale = m_platform->gameScale();
    m_screenItemScale = render::screenItemScale(wanted, gameScale, gameScale == std::floor(gameScale));
    // The world closer on phones and tablets if the creator asked (docs/cameras.md#phones).
    m_worldZoom = m_screenKind == render::ScreenKind::Phone    ? display.phoneWorldZoom
                  : m_screenKind == render::ScreenKind::Tablet ? display.tabletWorldZoom
                                                               : 1.0f;
    if (m_session) m_session->setViewZoom(m_worldZoom);
    if (m_net) m_net->setViewZoom(m_worldZoom);
    std::string zoomLine = std::format("Cameras: the world at {:.2f}x its zoom on a {} screen", m_worldZoom,
                                       render::screenKindName(m_screenKind));
    if (zoomLine != m_zoomLogged) {
        log::info("{}", zoomLine);
        m_zoomLogged = std::move(zoomLine);
    }
    // For tests on phones (tools/android/emulator_check.sh, tools/ios/online_check.sh).
    std::string line = std::format("Player text at {:.0f} screen pixels a letter pixel (menus {:.0f}x{:.0f}); a {} "
                                   "screen, the game's screen items at {:.2f}x",
                                   m_uiScale.screenPerPixel, m_uiScale.size.x, m_uiScale.size.y,
                                   render::screenKindName(m_screenKind), m_screenItemScale);
    if (line != m_uiLogged) {
        log::info("{}", line);
        m_uiLogged = std::move(line);
    }
}

void PlayerApp::applyScreenItemScale(render::SceneRenderOptions& options) const {
    if (m_screenItemScale == 1.0f) return;
    const Vec2i res = screenSize();
    options.screenArea = {0.0f, 0.0f, static_cast<float>(res.x), static_cast<float>(res.y)};
    options.screenScale = m_screenItemScale;
}

void PlayerApp::layoutTouchControls() {
    const Vec2i res = screenSize();
    runtime::TouchLayout layout;
    layout.style = m_settings.stick == StickMode::Fixed  ? runtime::TouchStyle::FixedStick
                   : m_settings.stick == StickMode::DPad ? runtime::TouchStyle::DPad
                                                         : runtime::TouchStyle::FloatingStick;
    layout.scale = m_settings.controlSize == ControlSize::Small ? 0.8f
                   : m_settings.controlSize == ControlSize::Large ? 1.25f
                                                                  : 1.0f;
    m_touchDensity = m_platform ? m_platform->virtualPixelsPerMm() : 0.0f;
    layout.pixelsPerMm = m_touchDensity;
    layout.game = &m_game.manifest.settings.touch;
    layout.player = &m_touchMine;
    m_touch = runtime::TouchControls(m_actions, {static_cast<float>(res.x), static_cast<float>(res.y)}, layout);
    if (m_touchDensity > 0.0f) {
        log::info("Touch controls: {:.1f} virtual pixels a millimetre, joystick {}, size {}", m_touchDensity,
                  stickName(m_settings.stick), sizeName(m_settings.controlSize));
    }
}

void PlayerApp::showNotice(const std::string& text, double seconds) {
    m_storeNotice = text;
    m_storeNoticeUntil = m_platform->secondsSinceStart() + seconds;
}

void PlayerApp::vibrate(float strength, float seconds) {
    if (!m_settings.vibration || m_deterministic) return;
    // A game asking every tick does not restart the motor 60 times a second:
    // a new vibration within 50 ms of the last only if it is stronger.
    const double now = m_platform->secondsSinceStart();
    if (m_lastVibration >= 0.0 && now - m_lastVibration < 0.05 && strength <= m_lastVibrationStrength) return;
    m_lastVibration = now;
    m_lastVibrationStrength = strength;
    m_platform->vibrate(strength, seconds);
}

void PlayerApp::collectDevices(double now) {
    (void)now;
    for (const auto& change : m_platform->takePadChanges()) {
        showNotice(change.connected ? "CONTROLLER CONNECTED" : "CONTROLLER DISCONNECTED", 3.0);
    }
    std::vector<runtime::Vibration> vibrations;
    if (networked()) {
        vibrations = m_net->takeVibrations();
    } else if (m_session) {
        vibrations = m_session->takeVibrations();
    }
    for (const runtime::Vibration& v : vibrations) {
        log::debug("Vibrate {:.2f} for {:.2f} s", v.strength, v.seconds);
        vibrate(v.strength, v.seconds);
    }
}

bool PlayerApp::touchVisible() const {
    if (m_scriptPlayer) return false;
    // Auto: from the first touch, or from the start on phones and tablets.
    const bool mobile = m_platform->handheld(); // or trying one (--device)
    if (m_settings.touch != TouchMode::Auto) return m_settings.touch == TouchMode::On;
    if (!mobile && !m_platform->touchUsed()) return false;
    // A gamepad in use: the controls step aside until the screen is touched again.
    return !(m_platform->gamepadCount() > 0 && m_platform->lastPadUse() > m_platform->lastTouchUse());
}

float PlayerApp::shakeFactor() const {
    return m_settings.screenShake == ScreenShake::Off    ? 0.0f
           : m_settings.screenShake == ScreenShake::Less ? 0.5f
                                                         : 1.0f;
}

std::vector<PlayerApp::MenuItem> PlayerApp::menuItems() const {
    std::vector<MenuItem> items{MenuItem::Resume,   MenuItem::Volume,      MenuItem::Music,         MenuItem::Effects,
                                MenuItem::Vsync,    MenuItem::FrameLimit,  MenuItem::BatterySaver,  MenuItem::Scaling,
                                MenuItem::TextSize, MenuItem::ScreenShake, MenuItem::ScreenEffects, MenuItem::ShowFps};
    // Phones and browsers keep the classic renderer for now (Milestone 37).
    if (kRendererChoice) items.push_back(MenuItem::Renderer);
    for (const MenuItem item : {MenuItem::Touch, MenuItem::Stick, MenuItem::ControlSize, MenuItem::Vibration}) {
        items.push_back(item);
    }
    if (canEditLayout()) items.push_back(MenuItem::EditLayout);
    if (canInvite()) items.push_back(MenuItem::Invite);
    items.push_back(MenuItem::Quit);
    return items;
}

int PlayerApp::menuShownRows() const {
    const int height = uiScreen().y;
    // Room above for the title, which moves up with taller rows.
    const int pitch = static_cast<int>(menuPitch());
    return std::max(4, (height - 40 - 2 * (pitch - 12)) / pitch);
}

int PlayerApp::firstMenuRow() const {
    const int count = static_cast<int>(menuItems().size());
    const int shown = menuShownRows();
    return std::clamp(m_menuItem - shown / 2, 0, std::max(0, count - shown));
}

int PlayerApp::menuRows() const {
    if (!m_inviteOpen) return std::min(static_cast<int>(menuItems().size()), menuShownRows());
    return std::min(static_cast<int>(m_inviteFriends.size()), kInviteRows) + 1;
}

int PlayerApp::firstInvite() const {
    const int count = static_cast<int>(m_inviteFriends.size());
    return std::clamp(m_inviteItem - kInviteRows / 2, 0, std::max(0, count - kInviteRows));
}

void PlayerApp::menuMove(int delta) {
    if (m_inviteOpen) {
        const int n = static_cast<int>(m_inviteFriends.size()) + 1;
        m_inviteItem = (m_inviteItem + delta + n) % n;
        return;
    }
    const int n = static_cast<int>(menuItems().size());
    m_menuItem = (m_menuItem + delta + n) % n;
}

void PlayerApp::menuChange(int delta) {
    if (m_inviteOpen) {
        if (delta != 0) return;
        if (m_inviteItem >= static_cast<int>(m_inviteFriends.size())) {
            m_inviteOpen = false; // BACK
        } else {
            invite(m_inviteFriends[static_cast<std::size_t>(m_inviteItem)].name);
        }
        return;
    }
    const auto items = menuItems();
    if (m_menuItem < 0 || m_menuItem >= static_cast<int>(items.size())) m_menuItem = 0;
    const int step = delta == 0 ? 1 : delta;
    switch (items[static_cast<std::size_t>(m_menuItem)]) {
        case MenuItem::Resume:
            if (delta == 0) m_menuOpen = false;
            return;
        case MenuItem::Volume:
        case MenuItem::Music:
        case MenuItem::Effects: {
            const MenuItem item = items[static_cast<std::size_t>(m_menuItem)];
            int& percent = item == MenuItem::Volume ? m_settings.volume
                           : item == MenuItem::Music ? m_settings.musicVolume
                                                     : m_settings.effectsVolume;
            // Left and right step by 10; activating goes round (100 -> 0).
            percent = delta == 0 ? (percent >= 100 ? 0 : percent + 10) : std::clamp(percent + delta * 10, 0, 100);
            break;
        }
        case MenuItem::Vsync: m_settings.vsync = !m_settings.vsync; break;
        case MenuItem::FrameLimit: {
            const int limits[] = {0, 30, 60, 120};
            int i = 0;
            while (i < 4 && limits[i] != m_settings.frameLimit) ++i;
            m_settings.frameLimit = limits[((i % 4) + step + 4) % 4];
            break;
        }
        case MenuItem::BatterySaver:
            m_settings.batterySaver =
                static_cast<BatterySaver>((static_cast<int>(m_settings.batterySaver) + step + 3) % 3);
            m_batteryChecked = -100.0; // at once
            break;
        case MenuItem::Scaling:
            m_settings.scaling = static_cast<Scaling>((static_cast<int>(m_settings.scaling) + step + 3) % 3);
            break;
        case MenuItem::TextSize:
            m_settings.textSize = static_cast<TextSize>((static_cast<int>(m_settings.textSize) + step + 3) % 3);
            break;
        case MenuItem::ScreenShake:
            m_settings.screenShake =
                static_cast<ScreenShake>((static_cast<int>(m_settings.screenShake) + step + 3) % 3);
            break;
        case MenuItem::ScreenEffects: m_settings.screenEffects = !m_settings.screenEffects; break;
        case MenuItem::ShowFps: m_settings.showFps = !m_settings.showFps; break;
        case MenuItem::Renderer:
            // Used from the next start (the window keeps the renderer it was made with).
            m_settings.renderer = static_cast<RendererSetting>((static_cast<int>(m_settings.renderer) + step + 3) % 3);
            // A GPU renderer that once stopped the app is tried again (docs/gpu-renderer.md#which-one-is-used).
            if (!m_settingsFile.empty()) {
                std::error_code ec;
                std::filesystem::remove(m_settingsFile.parent_path() / "gpu-start.txt", ec);
            }
            break;
        case MenuItem::Touch:
            m_settings.touch = static_cast<TouchMode>((static_cast<int>(m_settings.touch) + step + 3) % 3);
            m_savedTouch = m_settings.touch;
            break;
        case MenuItem::Stick:
            m_settings.stick = static_cast<StickMode>((static_cast<int>(m_settings.stick) + step + 3) % 3);
            break;
        case MenuItem::ControlSize:
            m_settings.controlSize = static_cast<ControlSize>((static_cast<int>(m_settings.controlSize) + step + 3) % 3);
            break;
        case MenuItem::EditLayout:
            if (delta == 0) startLayoutEdit();
            return;
        case MenuItem::Vibration:
            m_settings.vibration = !m_settings.vibration;
            if (m_settings.vibration) m_platform->vibrate(0.5f, 0.08f); // so the player feels what it is
            break;
        case MenuItem::Invite:
            if (delta == 0) openInvites();
            return;
        case MenuItem::Quit:
            if (delta == 0) m_quitRequested = true;
            return;
    }
    applySettings();
}

// --- Inviting friends --------------------------------------------------------------------------

bool PlayerApp::canInvite() const {
#if defined(PX_HAVE_PLATFORM)
    return networked() && !m_options.platformUrl.empty() && !m_options.platformToken.empty();
#else
    return false;
#endif
}

void PlayerApp::openInvites() {
    m_inviteOpen = true;
    m_inviteItem = 0;
#if defined(PX_HAVE_PLATFORM)
    if (m_inviteJob.valid()) return;
    m_inviteStatus = "LOOKING FOR YOUR FRIENDS...";
    online::PlatformClient client(m_options.platformUrl);
    client.setToken(m_options.platformToken);
    client.setTimeoutSeconds(10);
    m_inviteJob = std::async(std::launch::async, [client]() mutable -> std::function<void(PlayerApp&)> {
        auto social = client.social();
        if (!social) return [m = social.error().message](PlayerApp& app) { app.m_inviteStatus = upper(m); };
        std::vector<InviteFriend> list;
        for (const char* state : {"playing", "online", "offline"}) {
            for (const auto& f : social->friends) {
                if (f.presence.state == state) list.push_back({f.username, upper(state)});
            }
        }
        return [list](PlayerApp& app) {
            app.m_inviteFriends = list;
            app.m_inviteItem = 0;
            app.m_inviteStatus = list.empty() ? "NO FRIENDS YET: ADD THEM IN THE LAUNCHER" : "";
        };
    });
#endif
}

void PlayerApp::invite(const std::string& name) {
#if defined(PX_HAVE_PLATFORM)
    if (m_inviteJob.valid()) return; // one request at a time
    m_inviteStatus = "INVITING " + upper(name) + "...";
    online::PlatformClient client(m_options.platformUrl);
    client.setToken(m_options.platformToken);
    client.setTimeoutSeconds(10);
    m_inviteJob = std::async(std::launch::async, [client, name]() mutable -> std::function<void(PlayerApp&)> {
        auto sent = client.invite(name);
        if (!sent) {
            return [name, m = sent.error().message](PlayerApp& app) {
                log::warn("Could not invite {}: {}", name, m);
                app.m_inviteStatus = upper(m);
            };
        }
        return [name](PlayerApp& app) {
            log::info("Invited {} to this game", name);
            app.m_inviteStatus = "INVITED " + upper(name);
        };
    });
#else
    (void)name;
#endif
}

void PlayerApp::updateInvites() {
    if (m_inviteJob.valid() && m_inviteJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        if (auto apply = m_inviteJob.get()) apply(*this);
    }
    // --invite: once the server has let us in.
    if (!m_pendingInvites.empty() && !m_inviteJob.valid() && canInvite() &&
        m_net->status() == net::GameClient::Status::Playing) {
        invite(m_pendingInvites.front());
        m_pendingInvites.erase(m_pendingInvites.begin());
    }
}

void PlayerApp::applySettings() {
    m_platform->setVsync(m_settings.vsync && !m_deterministic);
    const auto& display = m_game.manifest.settings.display;
    platform::Presentation p = gamePresentation(display.scaling);
    if (m_settings.scaling == Scaling::PixelPerfect) p = platform::Presentation::IntegerScale;
    if (m_settings.scaling == Scaling::Fit) p = platform::Presentation::Letterbox;
    m_platform->setPresentation(p);
    if (m_mixer) applyVolumes();
    layoutTouchControls();
    PlayerSettings saved = m_settings;
    saved.touch = m_savedTouch;
    if (!m_settingsFile.empty() && !saved.save(m_settingsFile)) log::warn("Could not save the settings");
}

void PlayerApp::handleMenuInput() {
    if (m_layoutEditing) {
        handleLayoutEdit();
        return;
    }
    if (m_storeAsk && !m_menuOpen) {
        handleStoreInput();
        return;
    }
    // Gamepad: Start opens and closes the menu; the D-pad, South and East use it.
    const PadStates& pad = m_platform->padPressed();
    const auto pressed = [&pad](PadButton b) { return pad[static_cast<std::size_t>(b)]; };
    bool used = false;
    if (pressed(PadButton::Start)) {
        m_menuOpen = !m_menuOpen;
        m_menuItem = 0;
        used = true;
    } else if (m_menuOpen) {
        if (pressed(PadButton::DPadUp)) menuMove(-1);
        if (pressed(PadButton::DPadDown)) menuMove(1);
        if (pressed(PadButton::DPadLeft)) menuChange(-1);
        if (pressed(PadButton::DPadRight)) menuChange(1);
        if (pressed(PadButton::South)) menuChange(0);
        if (pressed(PadButton::East) || pressed(PadButton::Back)) {
            if (m_inviteOpen) {
                m_inviteOpen = false;
            } else {
                m_menuOpen = false;
            }
        }
        used = true;
    }
    // Touch: the pause button, and rows of the menu.
    if (touchVisible() || m_menuOpen) {
        for (const Vec2 t : m_platform->taps()) {
            if (!m_menuOpen && !m_chatOpen && touchVisible() && m_touch.hitsPause(t)) {
                m_menuOpen = true;
                m_menuItem = 0;
                used = true;
                break; // one tap, one action
            }
            if (m_menuOpen) {
                const float height = static_cast<float>(uiScreen().y);
                const int rows = menuRows();
                const float pitch = menuPitch();
                const float top = std::round(height * 0.5f - static_cast<float>(rows) * pitch * 0.5f);
                const int row = static_cast<int>(std::floor((toUi(t).y - top + menuRowLift()) / pitch));
                if (row >= 0 && row < rows) {
                    if (m_inviteOpen) {
                        const int shown = rows - 1; // friends, then BACK
                        m_inviteItem = row < shown ? firstInvite() + row : static_cast<int>(m_inviteFriends.size());
                    } else {
                        // A row at the edge with more beyond it scrolls (it is
                        // chosen, not changed); tap it again to change it.
                        const int first = firstMenuRow();
                        const int all = static_cast<int>(menuItems().size());
                        const bool edge = (row == 0 && first > 0) || (row == rows - 1 && first + rows < all);
                        m_menuItem = first + row;
                        if (edge) {
                            used = true;
                            break;
                        }
                    }
                    menuChange(0);
                }
                used = true;
                break;
            }
        }
    }
    if (used) {
        m_platform->clearPressedPad();
        m_platform->clearTaps();
    }
}

void PlayerApp::drawTouchControls() {
    auto& r = gfx();
    if (!m_touchPlaceLogged && gameSeconds() > 2.0) {
        // Once the window has settled: where the controls are on the screen, so
        // tests on phones can touch them (tools/android/emulator_check.sh).
        m_touchPlaceLogged = true;
        const Vec2 stickAt = m_platform->screenPoint(m_touch.stick().base);
        Vec2 buttonAt{-1.0f, -1.0f};
        for (const runtime::TouchButton& b : m_touch.buttons()) {
            if (b.primary) buttonAt = m_platform->screenPoint({b.area.x + b.area.w * 0.5f, b.area.y + b.area.h * 0.5f});
        }
        log::info("Touch controls on the screen: joystick at {:.0f},{:.0f}, first button at {:.0f},{:.0f}", stickAt.x,
                  stickAt.y, buttonAt.x, buttonAt.y);
    }
    const project::FontData& font = render::builtInFontData();
    const render::LoadedFont loaded = m_fonts->builtIn();
    // A label centred in a box, made smaller if it would not fit (the screen
    // is drawn at its real resolution, so a smaller pixel font stays legible).
    const auto label = [&](Vec2 centre, float width, const std::string& text, Color color) {
        const render::TextLayout layout = render::layoutText(font, text);
        if (layout.size.x <= 0.0f) return;
        // Never smaller than the player's other text (a high-resolution game's buttons).
        const float u = uiFactor();
        const float scale = std::clamp(width / layout.size.x, 0.5f * u, std::max(u, width >= 80.0f ? 2.0f : 1.0f));
        scene::Text style;
        style.color = color;
        style.shadow = Color{0, 0, 0, 160};
        // The game's font for the engine's own words, if it chose an outline
        // font (docs/text.md#the-engines-own-words): capitals as tall as the
        // pixel font's would be, smaller if the word would not fit.
        if (const auto& id = m_game.manifest.settings.display.uiFont; id && m_fonts->isOutline(*id)) {
            const float screen = std::max(m_platform->gameScale(), 1.0f);
            // A pixel-art outline font is drawn at the screen's pixels here:
            // a button's word is only a few game pixels tall, too small for
            // letters made of whole game pixels.
            const project::OutlineFont* shapes = m_fonts->outlineFont(*id);
            const bool pixelArt = shapes != nullptr && !shapes->smooth;
            const float unit = pixelArt ? screen : 1.0f;
            const float detail = pixelArt ? 1.0f : screen;
            float size = std::round(11.0f * scale * unit);
            render::LoadedFont own = m_fonts->get(*id, size, detail, text);
            render::TextLayout words = render::layoutText(*own.data, text);
            if (words.size.x > width * unit && words.size.x > 0.0f) {
                size = std::max(4.0f, std::floor(size * width * unit / words.size.x));
                own = m_fonts->get(*id, size, detail, text);
                words = render::layoutText(*own.data, text);
            }
            render::drawTextLayout(r, own, words, style,
                                   {centre.x - words.size.x * 0.5f / unit, centre.y - words.size.y * 0.5f / unit},
                                   1.0f / unit, screen);
            return;
        }
        render::drawTextLayout(r, loaded, layout, style,
                               {centre.x - layout.size.x * scale * 0.5f, centre.y - layout.size.y * scale * 0.5f}, scale);
    };
    const Color outline{255, 255, 255, 170};
    const Color fill{16, 16, 28, 110};

    const runtime::TouchControls::Stick stick = m_touch.stick();
    if (stick.shown && m_shapes) {
        // The base and the knob; faint while no thumb is on them.
        const bool on = stick.active || m_layoutEditing; // fully shown while being moved
        m_shapes->circle(stick.base, stick.radius, Color{16, 16, 28, static_cast<std::uint8_t>(on ? 120 : 70)},
                         Color{255, 255, 255, static_cast<std::uint8_t>(on ? 210 : 110)});
        m_shapes->circle(stick.knob, stick.knobRadius, Color{255, 255, 255, static_cast<std::uint8_t>(on ? 190 : 90)},
                         Color{255, 255, 255, static_cast<std::uint8_t>(on ? 255 : 140)});
    }
    for (const runtime::TouchButton& b : m_touch.buttons()) {
        const bool down = (m_touchHeld & b.actions) != 0;
        const Vec2 centre{b.area.x + b.area.w * 0.5f, b.area.y + b.area.h * 0.5f};
        if (b.round && m_shapes) {
            // Pressed: lit and a little smaller, as if pushed in.
            const float radius = b.area.w * (down ? 0.47f : 0.5f);
            m_shapes->circle(centre, radius, down ? Color{255, 255, 255, 150} : fill,
                             down ? Color{255, 255, 255, 255} : outline);
            label(centre, b.area.w * 0.8f, b.label, down ? Color{20, 20, 30, 255} : colors::white);
        } else {
            r.fillRect(b.area, down ? Color{255, 255, 255, 110} : fill);
            r.drawRect(b.area, Color{255, 255, 255, static_cast<std::uint8_t>(down ? 230 : 150)});
            label(centre, b.area.w * 0.8f, b.label, colors::white);
        }
    }
    const Rect& p = m_touch.pauseButton();
    const Vec2 pc{p.x + p.w * 0.5f, p.y + p.h * 0.5f};
    if (m_shapes) {
        m_shapes->circle(pc, p.w * 0.5f, fill, outline);
    } else {
        r.fillRect(p, fill);
        r.drawRect(p, outline);
    }
    // Two bars: the pause sign.
    const float bar = std::max(2.0f, std::round(p.w * 0.12f));
    const float tall = std::round(p.h * 0.4f);
    r.fillRect({std::round(pc.x - bar * 1.5f), std::round(pc.y - tall * 0.5f), bar, tall}, colors::white);
    r.fillRect({std::round(pc.x + bar * 0.5f), std::round(pc.y - tall * 0.5f), bar, tall}, colors::white);
}

void PlayerApp::drawMenu() {
    auto& r = ui();
    const Vec2i res = uiScreen();
    const float width = static_cast<float>(res.x);
    const float height = static_cast<float>(res.y);
    constexpr float g = render::IRenderer2D::kDebugGlyphSize;
    r.fillRect({0, 0, width, height}, Color{10, 8, 24, 190});
    if (m_inviteOpen) {
        drawInviteMenu();
        return;
    }
    std::vector<std::string> items;
    for (const MenuItem item : menuItems()) {
        switch (item) {
            case MenuItem::Resume: items.emplace_back(networked() ? "BACK TO THE GAME" : "RESUME"); break;
            case MenuItem::Volume:
                items.push_back(m_audioDevice ? std::format("VOLUME: {}%", m_settings.volume) : "VOLUME: NO SOUND");
                break;
            case MenuItem::Music: items.push_back(std::format("MUSIC: {}%", m_settings.musicVolume)); break;
            case MenuItem::Effects: items.push_back(std::format("EFFECTS: {}%", m_settings.effectsVolume)); break;
            case MenuItem::Vsync: items.push_back(std::format("VSYNC: {}", m_settings.vsync ? "ON" : "OFF")); break;
            case MenuItem::FrameLimit:
                items.push_back(m_settings.frameLimit == 0 ? std::string("FRAME LIMIT: NONE")
                                                           : std::format("FRAME LIMIT: {}", m_settings.frameLimit));
                break;
            case MenuItem::BatterySaver:
                items.push_back(std::format("BATTERY SAVER: {}", batterySaverName(m_settings.batterySaver)));
                break;
            case MenuItem::Scaling: items.push_back(std::format("SCALING: {}", scalingName(m_settings.scaling))); break;
            case MenuItem::TextSize: items.push_back(std::format("TEXT SIZE: {}", textSizeName(m_settings.textSize))); break;
            case MenuItem::ScreenShake:
                items.push_back(std::format("SCREEN SHAKE: {}", m_settings.screenShake == ScreenShake::Off    ? "OFF"
                                                                : m_settings.screenShake == ScreenShake::Less ? "LESS"
                                                                                                              : "ON"));
                break;
            case MenuItem::ScreenEffects:
                items.push_back(std::format("SCREEN EFFECTS: {}", m_settings.screenEffects ? "ON" : "OFF"));
                break;
            case MenuItem::ShowFps: items.push_back(std::format("SHOW FPS: {}", m_settings.showFps ? "ON" : "OFF")); break;
            case MenuItem::Renderer: items.push_back(rendererMenuText()); break;
            case MenuItem::Touch: items.push_back(std::format("TOUCH CONTROLS: {}", touchName(m_settings.touch))); break;
            case MenuItem::Stick: items.push_back(std::format("JOYSTICK: {}", stickName(m_settings.stick))); break;
            case MenuItem::ControlSize:
                items.push_back(std::format("BUTTON SIZE: {}", sizeName(m_settings.controlSize)));
                break;
            case MenuItem::Vibration:
                items.push_back(std::format("VIBRATION: {}", m_settings.vibration ? "ON" : "OFF"));
                break;
            case MenuItem::EditLayout: items.emplace_back("MOVE TOUCH CONTROLS..."); break;
            case MenuItem::Invite: items.emplace_back("INVITE A FRIEND"); break;
            case MenuItem::Quit:
                items.emplace_back(networked() ? "LEAVE THE GAME" : m_options.fromLauncher ? "BACK TO GAMES" : "QUIT");
                break;
        }
    }
    // Rows that do not fit scroll with the selection (arrows show there are more).
    const int all = static_cast<int>(items.size());
    const int count = menuRows();
    const int first = firstMenuRow();
    const float pitch = menuPitch();
    const float top = std::round(height * 0.5f - static_cast<float>(count) * pitch * 0.5f);
    const std::string title = networked() ? "MENU (THE GAME GOES ON)" : "PAUSED";
    r.drawDebugText({std::round((width - g * static_cast<float>(title.size())) * 0.5f), top - 8 - pitch * 0.5f - menuRowLift()}, title, kHudText);
    for (int row = 0; row < count; ++row) {
        const int i = first + row;
        const std::string& s = items[static_cast<std::size_t>(i)];
        const float y = top + static_cast<float>(row) * pitch;
        if (i == m_menuItem) {
            // As wide as the row's text when that is wider (large text on a small screen).
            const float w = std::min(width, std::max(width * 0.7f, g * static_cast<float>(s.size()) + 12.0f));
            r.fillRect({std::round((width - w) * 0.5f), y - menuRowLift(), w, pitch}, Color{255, 255, 255, 50});
        }
        r.drawDebugText({std::round((width - g * static_cast<float>(s.size())) * 0.5f), y}, s,
                        i == m_menuItem ? kHudText : colors::white);
    }
    // The arrows clear of the longest row (at the right edge when it is wide).
    std::size_t longest = 0;
    for (const auto& s : items) longest = std::max(longest, s.size());
    const float arrowX = std::round(std::min(std::max(width * 0.85f - g, (width + g * static_cast<float>(longest)) * 0.5f + 4.0f),
                                             width - g - 2.0f));
    if (first > 0) r.drawDebugText({arrowX, top}, "^", kHudText);
    if (first + count < all) r.drawDebugText({arrowX, top + static_cast<float>(count - 1) * pitch}, "v", kHudText);
}

void PlayerApp::drawInviteMenu() {
    auto& r = ui();
    const Vec2i res = uiScreen();
    const float width = static_cast<float>(res.x);
    const float height = static_cast<float>(res.y);
    constexpr float g = render::IRenderer2D::kDebugGlyphSize;
    const std::size_t columns = static_cast<std::size_t>(std::max(8.0f, width / g - 2.0f));
    const auto centred = [&](std::string text, float y, Color color) {
        if (text.size() > columns) text = text.substr(0, columns - 3) + "...";
        r.drawDebugText({std::round((width - g * static_cast<float>(text.size())) * 0.5f), y}, text, color);
    };
    const int rows = menuRows();
    const float pitch = menuPitch();
    const float top = std::round(height * 0.5f - static_cast<float>(rows) * pitch * 0.5f);
    centred("INVITE A FRIEND TO THIS GAME", top - 8 - pitch * 0.5f - menuRowLift(), kHudText);
    const int first = firstInvite();
    const int shown = rows - 1;
    for (int row = 0; row < rows; ++row) {
        const bool back = row == shown;
        const int index = back ? static_cast<int>(m_inviteFriends.size()) : first + row;
        const float y = top + static_cast<float>(row) * pitch;
        const bool selected = index == m_inviteItem;
        if (selected) r.fillRect({width * 0.1f, y - menuRowLift(), width * 0.8f, pitch}, Color{255, 255, 255, 50});
        const std::string label =
            back ? std::string("BACK")
                 : std::format("{}  {}", upper(m_inviteFriends[static_cast<std::size_t>(index)].name),
                               m_inviteFriends[static_cast<std::size_t>(index)].state);
        centred(label, y, selected ? kHudText : colors::white);
    }
    if (!m_inviteStatus.empty()) centred(m_inviteStatus, top + static_cast<float>(rows) * pitch + 6.0f, kHudText);
}

// --- The store (docs/store.md) --------------------------------------------------------------

void PlayerApp::collectStore(double now) {
    const auto add = [this](StoreAsk ask) {
        log::info("The game asks: buy {} for {} Pixels{}?", ask.name, ask.price, ask.test ? " (a test)" : "");
        if (m_storeQueue.size() < 8) m_storeQueue.push_back(std::move(ask));
    };
    const auto notice = [this, now](bool ok, const std::string& text) {
        log::info("{}", text);
        (void)ok;
        m_storeNotice = text;
        m_storeNoticeUntil = now + 4.0;
    };
    if (networked()) {
        for (const auto& p : m_net->takeStorePrompts()) {
            add({p.prompt, p.name, p.description, p.price, p.consumable, p.test});
        }
        for (const auto& r : m_net->takeStoreResults()) notice(r.ok, r.text);
    } else if (m_session) {
        for (const auto& p : m_session->takePurchasePrompts()) {
            add({p.id, p.name, p.description, p.price, p.kind == project::ProductKind::Consumable, p.test});
        }
        for (const auto& n : m_session->takePurchaseNotices()) notice(n.ok, n.text);
    }
    if (!m_storeAsk && !m_storeQueue.empty()) {
        m_storeAsk = std::move(m_storeQueue.front());
        m_storeQueue.pop_front();
        m_storeChoice = 0;
        // A scripted run answers by itself (--answer-purchases).
        if (m_scriptPlayer) answerStore(m_options.answerPurchasesYes);
    }
}

void PlayerApp::answerStore(bool yes) {
    if (!m_storeAsk) return;
    log::info("Answered {} to buying {}", yes ? "yes" : "no", m_storeAsk->name);
    if (networked()) {
        m_net->answerStore(m_storeAsk->prompt, yes);
    } else if (m_session) {
        (void)m_session->answerPurchase(runtime::kNoPlayer, m_storeAsk->prompt, yes);
    }
    m_storeAsk.reset();
    m_platform->clearPressedKeys();
    m_platform->clearPressedPad();
    m_platform->clearTaps();
    m_platform->clearClicks();
}

std::pair<Rect, Rect> PlayerApp::storeButtons() const {
    const Vec2i res = uiScreen();
    const float width = static_cast<float>(res.x);
    const float height = static_cast<float>(res.y);
    const float y = std::round(height * 0.5f + 28);
    const Rect buy{std::round(width * 0.5f - 86), y, 80, 18};
    const Rect no{std::round(width * 0.5f + 6), y, 80, 18};
    return {buy, no};
}

void PlayerApp::handleStoreInput() {
    const PadStates& pad = m_platform->padPressed();
    const auto pressed = [&pad](PadButton b) { return pad[static_cast<std::size_t>(b)]; };
    if (pressed(PadButton::DPadLeft) || pressed(PadButton::DPadRight)) m_storeChoice = 1 - m_storeChoice;
    if (pressed(PadButton::South)) {
        answerStore(m_storeChoice == 0);
        return;
    }
    if (pressed(PadButton::East) || pressed(PadButton::Back) || pressed(PadButton::Start)) {
        answerStore(false);
        return;
    }
    const auto [buy, no] = storeButtons();
    std::vector<Vec2> points = m_platform->taps();
    points.insert(points.end(), m_platform->clicks().begin(), m_platform->clicks().end());
    for (const Vec2 gamePoint : points) {
        const Vec2 p = toUi(gamePoint);
        if (buy.contains(p)) {
            answerStore(true);
            return;
        }
        if (no.contains(p)) {
            answerStore(false);
            return;
        }
    }
    m_platform->clearPressedPad();
    m_platform->clearTaps();
    m_platform->clearClicks();
}

void PlayerApp::drawStore() {
    auto& r = ui();
    const Vec2i res = uiScreen();
    const float width = static_cast<float>(res.x);
    const float height = static_cast<float>(res.y);
    constexpr float g = render::IRenderer2D::kDebugGlyphSize;
    const StoreAsk& ask = *m_storeAsk;
    r.fillRect({0, 0, width, height}, Color{10, 8, 24, 170});
    const float panelW = std::min(width - 16, 260.0f);
    const Rect panel{std::round((width - panelW) * 0.5f), std::round(height * 0.5f - 56), panelW, 108};
    r.fillRect(panel, Color{31, 28, 48, 245});
    r.drawRect(panel, kHudText);
    const std::size_t columns = static_cast<std::size_t>(std::max(8.0f, (panelW - 12) / g));
    const auto centred = [&](std::string text, float y, Color color) {
        if (text.size() > columns) text = text.substr(0, columns - 3) + "...";
        r.drawDebugText({std::round((width - g * static_cast<float>(text.size())) * 0.5f), y}, text, color);
    };
    centred(ask.consumable ? "BUY THIS?" : "BUY THIS PASS?", panel.y + 8, kHudText);
    centred(upper(ask.name), panel.y + 22, colors::white);
    // The description on up to two lines.
    std::string description = upper(ask.description);
    float y = panel.y + 36;
    for (int line = 0; line < 2 && !description.empty(); ++line) {
        std::string part = description.substr(0, columns);
        if (description.size() > columns) {
            const auto space = part.find_last_of(' ');
            if (space != std::string::npos && space > columns / 2) part = part.substr(0, space);
        }
        description.erase(0, part.size());
        while (!description.empty() && description.front() == ' ') description.erase(0, 1);
        centred(part, y, Color{200, 196, 220, 255});
        y += 10;
    }
    centred(std::format("{} PIXELS", ask.price), panel.y + 60, kHudText);
    if (ask.test) centred("TEST: NOTHING IS CHARGED", panel.y + 72, Color{130, 220, 148, 255});
    const auto [buy, no] = storeButtons();
    for (int i = 0; i < 2; ++i) {
        const Rect& b = i == 0 ? buy : no;
        const bool chosen = i == m_storeChoice;
        r.fillRect(b, chosen ? kHudText : Color{20, 20, 30, 200});
        r.drawRect(b, kHudText);
        const std::string label = i == 0 ? "BUY" : "NOT NOW";
        r.drawDebugText({std::round(b.x + (b.w - g * static_cast<float>(label.size())) * 0.5f), std::round(b.y + (b.h - g) * 0.5f)},
                        label, chosen ? Color{27, 22, 6, 255} : colors::white);
    }
}

} // namespace px::player
