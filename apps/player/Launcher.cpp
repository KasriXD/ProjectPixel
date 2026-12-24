#include "Launcher.hpp"

#include "LauncherFiles.hpp"
#include "NetworkGames.hpp"

#include "px/assets/Image.hpp"
#include "px/core/Log.hpp"
#include "px/core/Version.hpp"
#include "px/net/Udp.hpp"
#include "px/project/Project.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>
#include <imgui_stdlib.h>
#include <px_imgui_hooks.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <format>
#include <fstream>
#include <initializer_list>
#include <set>
#include <utility>

namespace px::player {

namespace {

constexpr double kSocialPollSeconds = 10.0;   // presence, requests, invitations
constexpr double kGamesRefreshSeconds = 60.0; // the catalog, when its page opens again
constexpr double kSearchDelaySeconds = 0.4;   // typing a friend's name
constexpr int kRequestTimeoutSeconds = 15;
constexpr double kTestTimeoutSeconds = 120.0;
constexpr int kBoardRows = 10;
constexpr double kLanRoundSeconds = 10.0;     // a new round of questions while the list shows
constexpr double kServersRefreshSeconds = 10.0; // a game's server list, while its page is open
constexpr const char* kSorts[] = {"popular", "recent", "playing"};
constexpr const char* kSortNames[] = {"Popular", "New", "Playing now"};
constexpr const char* kShortSortNames[] = {"Popular", "New", "Playing"}; // three buttons across a phone

ImVec4 rgb(int r, int g, int b, float a = 1.0f) { return {r / 255.0f, g / 255.0f, b / 255.0f, a}; }

const ImVec4 kBackground = rgb(22, 20, 32);
const ImVec4 kAccent = rgb(255, 196, 72);
const ImVec4 kMuted = rgb(154, 150, 176);
const ImVec4 kErrorColor = rgb(255, 118, 104);
const ImVec4 kGood = rgb(128, 222, 146);
const ImVec4 kPlaying = rgb(120, 196, 255);

constexpr float kFontSize = 17.0f;
constexpr float kFingerPoints = 44.0f; // a finger's tap (Apple's guide; Android asks 48 dp)

void applyStyle(float scale, float pointScale, bool touch) {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 0.0f;
    style.ChildRounding = 6.0f;
    style.FrameRounding = 6.0f;
    style.PopupRounding = 6.0f;
    style.GrabRounding = 6.0f;
    style.ScrollbarRounding = 8.0f;
    style.ScrollbarSize = 12.0f;
    style.FramePadding = {12.0f, 7.0f};
    style.ItemSpacing = {10.0f, 8.0f};
    style.WindowPadding = {18.0f, 14.0f};
    style.WindowBorderSize = 0.0f;
    style.FrameBorderSize = 0.0f;
    style.SeparatorTextBorderSize = 2.0f;
    // Lines as geometry: renderers that sample textures without filtering
    // (SDL's software renderer) draw texture-based lines with seams.
    style.AntiAliasedLinesUseTex = false;
    ImVec4* c = style.Colors;
    c[ImGuiCol_WindowBg] = kBackground;
    c[ImGuiCol_ChildBg] = rgb(0, 0, 0, 0.0f);
    c[ImGuiCol_PopupBg] = rgb(36, 33, 52, 0.98f);
    c[ImGuiCol_Text] = rgb(236, 232, 246);
    c[ImGuiCol_TextDisabled] = kMuted;
    c[ImGuiCol_FrameBg] = rgb(40, 37, 58);
    c[ImGuiCol_FrameBgHovered] = rgb(50, 46, 72);
    c[ImGuiCol_FrameBgActive] = rgb(58, 54, 84);
    c[ImGuiCol_Button] = rgb(52, 48, 76);
    c[ImGuiCol_ButtonHovered] = rgb(72, 66, 104);
    c[ImGuiCol_ButtonActive] = rgb(86, 78, 124);
    c[ImGuiCol_Header] = rgb(58, 52, 86);
    c[ImGuiCol_HeaderHovered] = rgb(70, 64, 102);
    c[ImGuiCol_HeaderActive] = rgb(82, 74, 118);
    c[ImGuiCol_CheckMark] = kAccent;
    c[ImGuiCol_SliderGrab] = kAccent;
    c[ImGuiCol_Separator] = rgb(56, 52, 78);
    c[ImGuiCol_TableRowBg] = rgb(0, 0, 0, 0.0f);
    c[ImGuiCol_TableRowBgAlt] = rgb(255, 255, 255, 0.03f);
    c[ImGuiCol_TableBorderLight] = rgb(56, 52, 78);
    c[ImGuiCol_NavCursor] = kAccent;
    c[ImGuiCol_ModalWindowDimBg] = rgb(0, 0, 0, 0.55f);
    if (touch) {
        // Every button and field at least 44 points tall (docs/launcher.md#on-a-phone);
        // a thin scrollbar that only shows where the page is (fingers drag the page).
        style.FramePadding = {14.0f, std::ceil((kFingerPoints * pointScale / scale - kFontSize) * 4.0f) / 8.0f};
        style.ItemSpacing = {10.0f, 10.0f};
        style.ScrollbarSize = 5.0f;
        style.TouchExtraPadding = {2.0f, 2.0f};
    }
    style.ScaleAllSizes(scale);
    // ScaleAllSizes rounds down, which can leave a finger's button 43 points
    // tall: the padding is rounded up to whole window units instead.
    if (touch) style.FramePadding.y = std::ceil((kFingerPoints * pointScale - kFontSize * scale) * 0.5f);
    style.FontScaleDpi = scale;
}

std::string trim(std::string s) {
    const auto space = [](unsigned char ch) { return std::isspace(ch) != 0; };
    while (!s.empty() && space(static_cast<unsigned char>(s.back()))) s.pop_back();
    std::size_t start = 0;
    while (start < s.size() && space(static_cast<unsigned char>(s[start]))) ++start;
    return s.substr(start);
}

std::string toUtf8(const std::filesystem::path& path) {
    const std::u8string s = path.u8string();
    return {s.begin(), s.end()};
}

double nowSeconds() { return static_cast<double>(SDL_GetTicksNS()) * 1.0e-9; }

platform::WindowSettings launcherWindow(const PlayerOptions& base, bool test) {
    platform::WindowSettings w;
    w.title = std::format("{} Player", version::productName);
    w.virtualResolution = {320, 180};
    w.windowScale = 3;
    w.vsync = !test;
    w.position = base.windowPosition;
    if (base.windowScale > 0) w.windowScale = base.windowScale;
    // A phone on a computer (--device, held upright unless --held sideways),
    // or any window shape (--window-size, --safe-area).
    applyScreenOptions(w, base, base.held == "sideways", "the launcher");
    // The renderer: --renderer, else the player's setting. Every game started
    // from here uses this window, and so the same renderer.
    PlayerSettings settings;
    std::filesystem::path folder;
    if (char* prefs = test ? nullptr : SDL_GetPrefPath("ProjectPixel", "player")) {
        folder = std::filesystem::path(prefs);
        settings = PlayerSettings::load(folder / "settings.txt");
        SDL_free(prefs);
    }
    w.renderer = rendererFor(base, settings);
    w.renderDriver = base.renderDriver;
    w.gpuStartFile = gpuStartFile(base, folder);
    return w;
}

std::string presenceText(const online::Presence& p) {
    if (p.state == "playing") return p.gameTitle.empty() ? std::string("Playing") : "Playing " + p.gameTitle;
    if (p.state == "online") return "Online";
    return "Offline";
}

int presenceRank(const online::Presence& p) {
    if (p.state == "playing") return 0;
    if (p.state == "online") return 1;
    return 2;
}

ImVec4 presenceColor(const online::Presence& p) {
    if (p.state == "playing") return kPlaying;
    if (p.state == "online") return kGood;
    return kMuted;
}

std::string scoreText(double value, const std::string& format) {
    return project::formatScore(value, format == "time" ? project::ScoreFormat::Time : project::ScoreFormat::Number);
}

std::string countText(std::int64_t n, const char* one, const char* many) {
    return std::format("{} {}", n, n == 1 ? one : many);
}

// "2026-11-05" from Unix seconds (UTC), without the C library's time zones.
std::string dateText(std::int64_t unixSeconds) {
    const std::int64_t days = (unixSeconds >= 0 ? unixSeconds : unixSeconds - 86399) / 86400;
    // Howard Hinnant's civil_from_days.
    const std::int64_t z = days + 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const std::int64_t doe = z - era * 146097;
    const std::int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const std::int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const std::int64_t mp = (5 * doy + 2) / 153;
    const std::int64_t d = doy - (153 * mp + 2) / 5 + 1;
    const std::int64_t m = mp < 10 ? mp + 3 : mp - 9;
    const std::int64_t y = yoe + era * 400 + (m <= 2 ? 1 : 0);
    return std::format("{:04}-{:02}-{:02}", y, m, d);
}

// Cuts UTF-8 text to at most `bytes`, at a character boundary.
void limitUtf8(std::string& text, std::size_t bytes) {
    if (text.size() <= bytes) return;
    std::size_t end = bytes;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;
    text.resize(end);
}

ImTextureRef textureRef(platform::SdlPlatform& window, unsigned int handle) {
    return ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(window.sdlRenderer2D().sdlTexture(handle))));
}

float buttonWidth(const char* label) {
    return ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.0f;
}

float radioWidth(const char* label) {
    return ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(label, nullptr, true).x;
}



bool accentButton(const char* label, ImVec2 size = {0, 0}) {
    ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, rgb(255, 214, 120));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, rgb(240, 176, 48));
    ImGui::PushStyleColor(ImGuiCol_Text, rgb(34, 26, 16));
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor(4);
    return pressed;
}

void heading(const char* text, float size) {
    ImGui::PushFont(nullptr, size);
    ImGui::TextUnformatted(text);
    ImGui::PopFont();
}

void mutedText(const std::string& text) {
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

// A centred column at most `width` wide (pages that are not grids).
void beginColumn(const char* id, float width) {
    const float avail = ImGui::GetContentRegionAvail().x;
    const float w = std::min(width, avail);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::floor((avail - w) * 0.5f));
    ImGui::BeginChild(id, {w, 0.0f}, ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar);
}

void endColumn() { ImGui::EndChild(); }

// A colour per game for pictures that have not arrived (or do not exist).
ImU32 placeholderColor(std::int64_t id) {
    static const ImU32 colors[] = {IM_COL32(74, 58, 118, 255), IM_COL32(46, 92, 120, 255), IM_COL32(110, 66, 82, 255),
                                   IM_COL32(56, 104, 82, 255), IM_COL32(120, 92, 48, 255), IM_COL32(64, 70, 120, 255)};
    return colors[static_cast<std::size_t>(id) % std::size(colors)];
}

Launcher* g_launcher = nullptr; // the one whose keyboard launcherImeData opens
void (*g_backendImeData)(ImGuiContext*, ImGuiViewport*, ImGuiPlatformImeData*) = nullptr;

} // namespace

// Dear ImGui asks for the keyboard (or a new text position): the keyboard is
// first opened for the kind of field, then the SDL backend does the rest.
void launcherImeData(ImGuiContext* context, ImGuiViewport* viewport, ImGuiPlatformImeData* data) {
    if (g_launcher != nullptr && g_launcher->m_window) g_launcher->keyboardFor(data->WantVisible || data->WantTextInput);
    if (g_backendImeData != nullptr) g_backendImeData(context, viewport, data);
}

// --- Life cycle ---------------------------------------------------------------------------------------

Result<std::unique_ptr<Launcher>> Launcher::create(const PlayerOptions& base) {
    std::unique_ptr<Launcher> launcher(new Launcher(base));
    if (auto started = launcher->initialize(); !started) return started.error();
    return launcher;
}

Launcher::Launcher(PlayerOptions base) : m_base(std::move(base)) {}

px::Status Launcher::initialize() {
    if (m_base.verbose) log::setMinLevel(log::Level::Debug);
    m_test = m_base.frames > 0;
    auto settings = launcherWindow(m_base, m_test);
    auto window = platform::SdlPlatform::create(settings);
    if (!window) return window.error();
    m_window = std::move(window.value());
    m_window->useWindowPixels();

    // Sizes follow the screen's scale (high-density pixels are handled by
    // ImGui's framebuffer scale); fingers get a little more room.
    SDL_Window* w = m_window->sdlWindow();
    const float density = SDL_GetWindowPixelDensity(w);
    const float display = SDL_GetWindowDisplayScale(w);
    m_pointScale = density > 0.0f && display > 0.0f ? display / density : 1.0f;
    m_scale = m_pointScale;
    // Phones and tablets (or trying one: --device) get 15% larger text, except
    // the narrowest phones (under 360 points across), where it would not fit.
    int ww = 0;
    int wh = 0;
    SDL_GetWindowSize(w, &ww, &wh);
    const float across = static_cast<float>(std::min(ww, wh)) / m_pointScale;
    if (m_window->handheld() && across >= 360.0f) m_scale *= 1.15f;
    if (const char* forced = std::getenv("PX_UI_SCALE"); forced != nullptr && std::atof(forced) > 0.0) {
        m_scale = static_cast<float>(std::atof(forced));
    }
    m_scale = std::clamp(m_scale, 0.75f, 4.0f);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
#ifdef NDEBUG
    io.ConfigDebugHighlightIdConflicts = false; // a box for programmers
#endif
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    m_touch = m_window->handheld() || m_base.touch;
    applyStyle(m_scale, m_pointScale, m_touch);
    ImFontConfig font;
    font.SizePixels = kFontSize;
    io.Fonts->AddFontDefaultVector(&font);
    m_imgui = true;
    if (!ImGui_ImplSDL3_InitForSDLRenderer(w, m_window->sdlRenderer()) ||
        !ImGui_ImplSDLRenderer3_Init(m_window->sdlRenderer())) {
        return makeError(ErrorCode::Unsupported, "Could not start the launcher's user interface");
    }
    // The phone's keyboard opens for the kind of field typed in (keyboardFor).
    g_launcher = this;
    g_backendImeData = ImGui::GetPlatformIO().Platform_SetImeDataFn;
    ImGui::GetPlatformIO().Platform_SetImeDataFn = launcherImeData;
    // Phones and tablets: the launcher turns either way (games choose their own
    // way), once it is drawing: allowed while the app opens, iOS then did not
    // turn upright for an upright game started from it.
    m_turnAfterFrames = 10;
    if (m_touch) {
        SDL_GetWindowSize(w, &ww, &wh);
        log::info("Launcher for fingers: buttons at least {:.0f} points, on a {:.0f} x {:.0f} point screen", kFingerPoints,
                  static_cast<float>(ww) / m_pointScale, static_cast<float>(wh) / m_pointScale);
    }

    if (const auto file = findLauncherFile("avatars.png")) {
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(file->content.data());
        auto image = assets::decodeImage({bytes, file->content.size()}, "avatars.png");
        if (image) m_avatars = m_window->sdlRenderer2D().createTexture(*image, assets::TextureFilter::Nearest);
    }
    m_local = gamesOnThisDevice();
    m_dataDir = online::userPlatformDir();
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
    // Apps keep their files in their own folder.
    if (std::getenv("PX_PLATFORM_DIR") == nullptr) {
        if (char* pref = SDL_GetPrefPath("ProjectPixel", "platform")) {
            m_dataDir = std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(pref)));
            SDL_free(pref);
        }
    }
#endif
#if defined(SDL_PLATFORM_IOS)
    // iOS gives Mbed TLS no access to the trusted roots: HTTPS platforms are
    // checked against the certificates the app comes with (PX_CA_BUNDLE).
    if (std::getenv("PX_PLATFORM_CA") == nullptr) {
        const char* base = SDL_GetBasePath();
        const std::string bundle = std::string(base != nullptr ? base : "") + "ca-certificates.pem";
        std::error_code ec;
        if (std::filesystem::is_regular_file(bundle, ec)) SDL_setenv_unsafe("PX_PLATFORM_CA", bundle.c_str(), 1);
    }
#endif
    m_startedAt = nowSeconds();
    log::info("Launcher open ({} on this device)", countText(static_cast<std::int64_t>(m_local.size()), "game", "games"));

    // Where to log in: --platform, else the saved login's, else this computer.
    const auto saved = online::loadSavedLogin(m_dataDir);
    m_url = !m_base.platformUrl.empty() ? m_base.platformUrl
            : saved                     ? saved->platformUrl
                                        : std::format("http://localhost:{}", online::kDefaultPlatformPort);
    m_pendingOpen = m_base.open;
    {
        std::ifstream in(m_dataDir / "network-name.txt");
        std::getline(in, m_lanName);
        if (!m_base.playerName.empty()) m_lanName = m_base.playerName;
        limitUtf8(m_lanName, 20);
    }
    if (m_pendingOpen.starts_with("lan:")) {
        // The Nth game found on the network (tests: the phone joins a computer's game).
        m_pendingLan = std::max(0, std::atoi(m_pendingOpen.c_str() + 4));
        m_pendingOpen.clear();
        m_testGame = m_test;
    }
    if (m_pendingOpen.starts_with("local:")) {
        const std::size_t index = static_cast<std::size_t>(std::atoi(m_pendingOpen.c_str() + 6));
        m_pendingOpen.clear();
        if (index >= m_local.size()) return makeError(ErrorCode::InvalidArgument, "--open local:{}: there is no such game", index);
        m_testGame = m_test;
        playLocal(index);
    }
    if (m_pendingOpen == "forgot") { // the login page's "forgot your password?" (tests)
        m_pendingOpen.clear();
        m_forgot = true;
    }
    if (!m_base.user.empty()) {
        m_username = m_base.user;
        m_password = m_base.password;
        m_remember = !m_test; // tests do not replace the saved login
        tryLogin(m_base.registerAccount);
    } else if (saved && online::PlatformClient(saved->platformUrl).baseUrl() == online::PlatformClient(m_url).baseUrl()) {
        restoreLogin(*saved);
    } else if (!m_pendingOpen.empty()) {
        return makeError(ErrorCode::InvalidArgument, "--open {} needs a login (--user NAME --password TEXT)", m_pendingOpen);
    }
    return {};
}

Launcher::~Launcher() {
    m_jobs.clear(); // waits for requests still running
    if (g_launcher == this) g_launcher = nullptr;
    if (m_window) {
        clearPictures();
        if (m_avatars != 0) m_window->sdlRenderer2D().destroyTexture(m_avatars);
        if (m_imgui) {
            ImGui_ImplSDLRenderer3_Shutdown();
            ImGui_ImplSDL3_Shutdown();
        }
    }
    if (m_imgui) ImGui::DestroyContext();
}

PlayerOptions Launcher::takeGame() {
    PlayerOptions options = std::move(*m_launch);
    m_launch.reset();
    return options;
}

std::unique_ptr<platform::SdlPlatform> Launcher::takeWindow() {
    if (m_window) SDL_StopTextInput(m_window->sdlWindow());
    return std::move(m_window);
}

void Launcher::resume(std::unique_ptr<platform::SdlPlatform> window, const std::string& message, bool failed) {
    m_window = std::move(window);
    m_window->reconfigure(launcherWindow(m_base, m_test));
    m_window->useWindowPixels();
    m_window->setOrientation(platform::Orientation::Any);
    m_turnAfterFrames = 0;
    m_keyboardField = Field::None;
    ImGuiIO& io = ImGui::GetIO();
    io.ClearInputKeys();
    io.ClearInputMouse();
    if (failed) {
        fail(message.empty() ? std::string("The game stopped because of an error") : message);
    } else if (!message.empty()) {
        notice(message);
    }
    m_testGame = false;
    m_frame = 0;
    m_startedAt = nowSeconds();
    if (m_me) {
        refreshSocial();
        if (m_page == Page::Game) {
            refreshGamePage(); // a new best score shows at once
            refreshServers();
        }
    }
}

// --- Jobs ------------------------------------------------------------------------------------------------

online::PlatformClient Launcher::client() const {
    online::PlatformClient c(m_me ? m_platformUrl : trim(m_url));
    c.setToken(m_token);
    c.setTimeoutSeconds(kRequestTimeoutSeconds);
    return c;
}

void Launcher::run(std::function<Apply(online::PlatformClient&)> work, bool blocking) {
    Job job;
    job.session = m_session;
    job.blocking = blocking;
    job.result = std::async(std::launch::async, [c = client(), work = std::move(work)]() mutable -> Apply {
        try {
            return work(c);
        } catch (const std::exception& e) {
            std::string message = e.what();
            return [message](Launcher& l) { l.fail(message); };
        }
    });
    m_jobs.push_back(std::move(job));
}

void Launcher::applyFinishedJobs() {
    std::vector<Apply> ready;
    for (auto it = m_jobs.begin(); it != m_jobs.end();) {
        if (it->result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            ++it;
            continue;
        }
        Apply apply = it->result.get();
        if (apply && it->session == m_session) ready.push_back(std::move(apply));
        it = m_jobs.erase(it);
    }
    for (auto& apply : ready) apply(*this);
}

bool Launcher::busy() const {
    return std::any_of(m_jobs.begin(), m_jobs.end(), [](const Job& j) { return j.blocking; });
}

void Launcher::fail(std::string message) {
    log::warn("Launcher: {}", message);
    m_error = std::move(message);
    m_notice.clear();
}

void Launcher::notice(std::string message) {
    log::info("Launcher: {}", message);
    m_notice = std::move(message);
    m_error.clear();
}

// --- Logging in --------------------------------------------------------------------------------------------

void Launcher::tryLogin(bool registerAccount) {
    m_error.clear();
    const std::string url = trim(m_url);
    const std::string user = trim(m_username);
    const std::string password = m_password;
    if (url.empty()) return fail("Enter the platform's address");
    if (user.empty() || password.empty()) return fail("Enter your name and password");
    if (registerAccount && !online::isValidUsername(user)) {
        return fail(std::format("Names have {} to {} letters, digits or _", online::kMinUsernameLength,
                                online::kMaxUsernameLength));
    }
    if (registerAccount && password.size() < online::kMinPasswordLength) {
        return fail(std::format("Passwords have at least {} characters", online::kMinPasswordLength));
    }
    const bool remember = m_remember;
    run([url, user, password, registerAccount, remember](online::PlatformClient&) -> Apply {
        online::PlatformClient c(url);
        c.setTimeoutSeconds(kRequestTimeoutSeconds);
        auto auth = registerAccount ? c.registerAccount(user, password) : c.login(user, password);
        if (!auth) return [m = auth.error().message](Launcher& l) { l.fail(m); };
        auto look = c.avatar(); // games on this computer wear it (docs/avatars.md)
        return [auth = *auth, base = c.baseUrl(), remember, look = look ? *look : std::string()](Launcher& l) {
            if (!look.empty()) online::saveAvatar(l.m_dataDir, look);
            l.loggedIn(auth.user, auth.token, base, remember);
        };
    });
}

void Launcher::restoreLogin(const online::SavedLogin& saved) {
    m_username = saved.username;
    run([saved](online::PlatformClient&) -> Apply {
        online::PlatformClient c(saved.platformUrl);
        c.setTimeoutSeconds(kRequestTimeoutSeconds);
        c.setToken(saved.token);
        auto me = c.me();
        if (!me) {
            const bool expired = me.error().code == ErrorCode::AccessDenied;
            return [expired, m = me.error().message](Launcher& l) {
                if (expired) {
                    online::forgetLogin(l.m_dataDir);
                    l.fail("Your login has expired: log in again");
                } else {
                    l.fail(std::format("Could not reach the platform: {}", m));
                }
                l.m_pendingOpen.clear();
            };
        }
        auto look = c.avatar();
        return [user = *me, saved, base = c.baseUrl(), look = look ? *look : std::string()](Launcher& l) {
            if (!look.empty()) online::saveAvatar(l.m_dataDir, look);
            l.loggedIn(user, saved.token, base, false);
        };
    });
}

void Launcher::loggedIn(const online::UserInfo& user, const std::string& token, const std::string& url, bool remember) {
    ++m_session;
    m_me = user;
    m_token = token;
    m_platformUrl = url;
    m_url = url;
    m_username = user.username;
    m_password.clear();
    if (remember) {
        if (auto saved = online::saveLogin(m_dataDir, {url, user.username, token}); !saved) {
            log::warn("{}", saved.error().message);
        }
    }
    log::info("Launcher: logged in to {} as {}", url, user.username);
    m_error.clear();
    m_notice.clear();
    m_games.clear();
    m_gamesLoaded = false;
    m_social = {};
    m_profile.reset();
    clearPictures();
    refreshSocial();
    refreshProfile();
    openStartPage();
}

// --open (tests and links): the first page after logging in.
void Launcher::openStartPage() {
    const std::string open = std::exchange(m_pendingOpen, {});
    const auto number = [&open](std::size_t from) { return std::atoll(open.c_str() + from); };
    if (open.starts_with("game:")) {
        openGame(number(5));
    } else if (open.starts_with("play:")) {
        openPage(Page::Games);
        m_testGame = m_test;
        play(number(5), {});
    } else if (open.starts_with("join:")) {
        openPage(Page::Friends);
        m_testGame = m_test;
        joinFriend(open.substr(5), {});
    } else if (open.starts_with("server:")) {
        // server:ID:N, server N of game ID's list.
        const std::int64_t id = number(7);
        const auto colon = open.find(':', 7);
        const int server = colon == std::string::npos ? 0 : std::atoi(open.c_str() + colon + 1);
        if (id <= 0 || server <= 0) return fail(std::format("--open {}: give server:GAME:NUMBER", open));
        openGame(id);
        m_testGame = m_test;
        joinServer(id, server, {});
    } else if (open == "friends") {
        openPage(Page::Friends);
    } else if (open == "you") {
        openPage(Page::You);
    } else if (open == "account") {
        openPage(Page::You);
        m_scrollToAccount = 3;
    } else if (open.starts_with("person:")) {
        openPage(Page::Friends); // with that friend's menu open (tests: docs/launcher.md#on-a-phone)
        m_openPersonMenu = open.substr(7);
    } else if (open.starts_with("report:")) {
        openPage(Page::Friends);
        m_reportName = open.substr(7);
    } else if (open == "delete") {
        openPage(Page::You);
        m_deleting = true;
    } else {
        if (!open.empty()) {
            fail(std::format("--open {}: not a page (game:ID, play:ID, join:NAME, server:ID:N, lan:N, local:N, friends, "
                             "you, account, person:NAME, report:NAME, delete, forgot)", open));
        }
        openPage(Page::Games);
    }
}

void Launcher::logOut() {
    run([](online::PlatformClient& c) -> Apply {
        (void)c.logout();
        return {};
    }, false);
    endLogin();
    notice("Logged out");
}

void Launcher::endLogin() {
    online::forgetLogin(m_dataDir);
    ++m_session;
    log::info("Launcher: logged out");
    m_me.reset();
    m_token.clear();
    m_platformUrl.clear();
    m_profile.reset();
    m_social = {};
    m_games.clear();
    m_suggestions.clear();
    m_account.reset();
    m_emailPassword.clear();
    m_currentPassword.clear();
    m_newPassword.clear();
    m_deletePassword.clear();
    m_deleting = false;
    m_forgot = false;
    m_page = Page::Login;
}

// --- Pages and requests ----------------------------------------------------------------------------------

void Launcher::openPage(Page page) {
    m_page = page;
    m_error.clear();
    m_notice.clear();
    m_scrollTop = true;
    if (!m_me) return;
    if (page == Page::Games && (!m_gamesLoaded || nowSeconds() - m_gamesAt > kGamesRefreshSeconds)) refreshGames();
    if (page == Page::Friends) refreshSocial();
    if (page == Page::You) refreshProfile();
}

void Launcher::openGame(std::int64_t id) {
    m_gameId = id;
    m_game.reset();
    for (const auto& g : m_games) {
        if (g.id == id) m_game = g;
    }
    m_boards.clear();
    m_boardsLoaded = false;
    m_servers.clear();
    m_serversLoaded = false;
    openPage(Page::Game);
    refreshGamePage();
    refreshServers();
}

void Launcher::refreshGames() {
    online::GameQuery query;
    query.search = trim(m_search);
    query.sort = kSorts[std::clamp(m_sort, 0, 2)];
    query.limit = 60;
    m_gamesAt = nowSeconds();
    m_gamesLoading = true;
    run([query](online::PlatformClient& c) -> Apply {
        auto games = c.games(query);
        if (!games) {
            return [m = games.error().message](Launcher& l) {
                l.m_gamesLoading = false;
                l.fail(m);
            };
        }
        return [games = std::move(*games)](Launcher& l) {
            l.m_games = games;
            l.m_gamesLoading = false;
            l.m_gamesLoaded = true;
        };
    }, false);
}

void Launcher::refreshSocial() {
    m_socialAt = nowSeconds();
    if (m_socialLoading) return;
    m_socialLoading = true;
    run([](online::PlatformClient& c) -> Apply {
        auto social = c.social();
        if (!social) {
            return [m = social.error().message](Launcher& l) {
                l.m_socialLoading = false;
                log::debug("Launcher: friends: {}", m);
            };
        }
        std::stable_sort(social->friends.begin(), social->friends.end(), [](const auto& a, const auto& b) {
            return presenceRank(a.presence) < presenceRank(b.presence);
        });
        return [social = std::move(*social)](Launcher& l) {
            l.m_social = social;
            l.m_socialLoading = false;
        };
    }, false);
}

void Launcher::refreshGamePage() {
    const std::int64_t id = m_gameId;
    run([id](online::PlatformClient& c) -> Apply {
        auto game = c.game(id);
        if (!game) return [m = game.error().message](Launcher& l) { l.fail(m); };
        auto boards = c.leaderboards(id, kBoardRows);
        if (!boards) {
            return [game = *game, m = boards.error().message](Launcher& l) {
                l.m_game = game;
                l.fail(m);
            };
        }
        return [id, game = *game, boards = std::move(*boards)](Launcher& l) {
            if (l.m_gameId != id) return;
            l.m_game = game;
            l.m_boards = boards;
            l.m_boardsLoaded = true;
        };
    }, false);
}

void Launcher::refreshServers() {
    m_serversAt = nowSeconds();
    if (m_serversLoading || m_gameId == 0) return;
    m_serversLoading = true;
    const std::int64_t id = m_gameId;
    run([id](online::PlatformClient& c) -> Apply {
        auto servers = c.gameServers(id);
        return [id, servers](Launcher& l) {
            l.m_serversLoading = false;
            if (l.m_gameId != id) return;
            if (!servers) {
                log::debug("Launcher: servers: {}", servers.error().message);
                return;
            }
            l.m_servers = *servers;
            l.m_serversLoaded = true;
        };
    }, false);
}

void Launcher::refreshProfile() {
    if (!m_me) return;
    const std::string name = m_me->username;
    run([name](online::PlatformClient& c) -> Apply {
        auto profile = c.profile(name);
        if (!profile) return [m = profile.error().message](Launcher& l) { l.fail(m); };
        auto blocked = c.blocked();
        auto groups = c.groupsOf(name); // an older platform has none: the list stays empty
        return [profile = *profile, blocked = blocked ? *blocked : std::vector<online::PersonInfo>{},
                groups = groups ? *groups : std::vector<online::GroupSummary>{}](Launcher& l) {
            l.m_profile = profile;
            l.m_groups = groups;
            l.m_bio = profile.bio;
            l.m_avatar = profile.avatar;
            l.m_joinPolicy = profile.joinPolicy == online::JoinPolicy::Nobody ? 1 : 0;
            l.m_blocked = blocked;
        };
    }, false);
    refreshAccount();
}

// --- Your account (docs/accounts.md) ----------------------------------------------------------

void Launcher::refreshAccount() {
    run([](online::PlatformClient& c) -> Apply {
        auto account = c.account();
        if (!account) return {}; // an older platform: no account settings
        return [account = *account](Launcher& l) {
            l.m_account = account;
            l.m_email = account.email;
        };
    }, false);
}

void Launcher::saveEmail() {
    const std::string email = trim(m_email);
    const std::string password = std::exchange(m_emailPassword, {});
    run([email, password](online::PlatformClient& c) -> Apply {
        if (auto saved = c.setEmail(email, password); !saved) return [m = saved.error().message](Launcher& l) { l.fail(m); };
        return [email](Launcher& l) {
            l.notice(email.empty() ? std::string("Your email address is removed")
                                   : std::format("A link is on its way to {}: open it to confirm the address", email));
            l.refreshAccount();
        };
    });
}

void Launcher::changePassword() {
    if (m_newPassword.size() < online::kMinPasswordLength) {
        return fail(std::format("Passwords have at least {} characters", online::kMinPasswordLength));
    }
    const std::string current = std::exchange(m_currentPassword, {});
    const std::string password = std::exchange(m_newPassword, {});
    run([current, password](online::PlatformClient& c) -> Apply {
        if (auto changed = c.changePassword(current, password); !changed) {
            return [m = changed.error().message](Launcher& l) { l.fail(m); };
        }
        return [](Launcher& l) { l.notice("Your password is changed. Everywhere else, you are logged out."); };
    });
}

void Launcher::requestPasswordReset() {
    const std::string url = trim(m_url);
    const std::string name = trim(m_forgotName);
    if (url.empty()) return fail("Enter the platform's address");
    if (name.empty()) return fail("Enter your name or email address");
    run([url, name](online::PlatformClient&) -> Apply {
        online::PlatformClient c(url);
        c.setTimeoutSeconds(kRequestTimeoutSeconds);
        if (auto sent = c.requestPasswordReset(name); !sent) return [m = sent.error().message](Launcher& l) { l.fail(m); };
        return [](Launcher& l) {
            l.m_forgot = false;
            l.notice("If an account with a confirmed email address matches, a link to choose a new password is on its way.");
        };
    });
}

void Launcher::deleteAccount() {
    const std::string password = std::exchange(m_deletePassword, {});
    m_deleting = false;
    run([password](online::PlatformClient& c) -> Apply {
        if (auto deleted = c.deleteAccount(password); !deleted) return [m = deleted.error().message](Launcher& l) { l.fail(m); };
        return [](Launcher& l) {
            l.endLogin();
            l.m_username.clear();
            l.notice("Your account is deleted");
        };
    });
}

void Launcher::saveProfile() {
    online::ProfileUpdate update;
    update.bio = m_bio;
    update.avatar = m_avatar;
    update.joinPolicy = m_joinPolicy == 1 ? online::JoinPolicy::Nobody : online::JoinPolicy::Friends;
    run([update](online::PlatformClient& c) -> Apply {
        auto profile = c.updateProfile(update);
        if (!profile) return [m = profile.error().message](Launcher& l) { l.fail(m); };
        return [profile = *profile](Launcher& l) {
            l.m_profile = profile;
            l.notice("Saved");
        };
    });
}

void Launcher::searchPeople() {
    const std::string prefix = trim(m_addFriend);
    m_searched = m_addFriend;
    if (prefix.size() < 2) {
        m_suggestions.clear();
        return;
    }
    run([prefix](online::PlatformClient& c) -> Apply {
        auto people = c.searchUsers(prefix);
        if (!people) return {};
        return [prefix, people = std::move(*people)](Launcher& l) {
            if (trim(l.m_addFriend) == prefix) l.m_suggestions = people;
        };
    }, false);
}

void Launcher::requestFriend(const std::string& name) {
    run([name](online::PlatformClient& c) -> Apply {
        auto result = c.requestFriend(name);
        if (!result) return [m = result.error().message](Launcher& l) { l.fail(m); };
        return [name, friends = *result == "friends"](Launcher& l) {
            l.m_addFriend.clear();
            l.m_suggestions.clear();
            l.notice(friends ? std::format("You and {} are friends now", name)
                             : std::format("Friend request sent to {}", name));
            l.refreshSocial();
        };
    });
}

// --- Playing -------------------------------------------------------------------------------------------------

PlayerOptions Launcher::gameOptions(const std::string& title) {
    PlayerOptions o;
    o.fromLauncher = true;
    o.gameTitle = title;
    o.verbose = m_base.verbose;
    o.debugOverlay = m_base.debugOverlay;
    o.touch = m_base.touch;
    o.performance = m_base.performance;   // the phone test (tools/android/perf_check.sh)
    o.batteryLevel = m_base.batteryLevel;
    o.renderer = m_base.renderer;
    o.renderDriver = m_base.renderDriver;
    o.movement = m_base.movement;
    o.inputScriptPath = m_base.inputScriptPath;
    // The same screen as the launcher's (a phone on a computer); the game holds it its own way.
    o.device = m_base.device;
    o.windowSize = m_base.windowSize;
    o.safeArea = m_base.safeArea;
    if (m_testGame) o.frames = m_base.frames;
    if (m_me) {
        o.playerName = m_me->username;
        o.platformUrl = m_platformUrl; // with the token: inviting friends from the game's menu
        o.platformToken = m_token;
    }
    return o;
}

void Launcher::play(std::int64_t gameId, const std::string& title) {
    run([gameId, options = gameOptions(title), dir = m_dataDir](online::PlatformClient& c) mutable -> Apply {
        auto ticket = c.join(gameId);
        if (!ticket) return [m = ticket.error().message](Launcher& l) { l.fail(m); };
        if (options.gameTitle.empty()) {
            if (auto game = c.game(gameId)) options.gameTitle = game->title;
        }
        online::PackageCache cache(dir / "packages");
        auto bytes = cache.get(c, ticket->packageHash);
        if (!bytes) return [m = bytes.error().message](Launcher& l) { l.fail(m); };
        const auto file = cache.pathFor(ticket->packageHash);
        std::error_code ec;
        if (!std::filesystem::is_regular_file(file, ec)) {
            return [m = std::format("Could not keep the game in {}", toUtf8(file))](Launcher& l) { l.fail(m); };
        }
        options.packagePath = toUtf8(file);
        options.connectAddress = net::udpSupported() ? std::format("{}:{}", ticket->host, ticket->port) : ticket->webSocket;
        options.token = ticket->token;
        options.serverKey = ticket->serverKey;
        return [options](Launcher& l) {
            log::info("Launcher: playing {} on {}", options.gameTitle, options.connectAddress);
            l.m_launch = options;
        };
    });
}

void Launcher::joinFriend(const std::string& name, const std::string& title) {
    run([name, options = gameOptions(title), dir = m_dataDir](online::PlatformClient& c) mutable -> Apply {
        auto ticket = c.joinFriend(name);
        if (!ticket) return [m = ticket.error().message](Launcher& l) { l.fail(m); };
        online::PackageCache cache(dir / "packages");
        auto bytes = cache.get(c, ticket->packageHash);
        if (!bytes) return [m = bytes.error().message](Launcher& l) { l.fail(m); };
        const auto file = cache.pathFor(ticket->packageHash);
        std::error_code ec;
        if (!std::filesystem::is_regular_file(file, ec)) {
            return [m = std::format("Could not keep the game in {}", toUtf8(file))](Launcher& l) { l.fail(m); };
        }
        if (options.gameTitle.empty()) options.gameTitle = std::format("{}'s game", name);
        options.packagePath = toUtf8(file);
        options.connectAddress = net::udpSupported() ? std::format("{}:{}", ticket->host, ticket->port) : ticket->webSocket;
        options.token = ticket->token;
        options.serverKey = ticket->serverKey;
        return [name, options](Launcher& l) {
            log::info("Launcher: joining {} in {}", name, options.gameTitle);
            l.m_launch = options;
        };
    });
}

void Launcher::joinServer(std::int64_t gameId, int number, const std::string& title) {
    run([gameId, number, options = gameOptions(title), dir = m_dataDir](online::PlatformClient& c) mutable -> Apply {
        auto ticket = c.joinServer(gameId, number);
        if (!ticket) return [m = ticket.error().message](Launcher& l) { l.fail(m); };
        if (options.gameTitle.empty()) {
            if (auto game = c.game(gameId)) options.gameTitle = game->title;
        }
        online::PackageCache cache(dir / "packages");
        auto bytes = cache.get(c, ticket->packageHash);
        if (!bytes) return [m = bytes.error().message](Launcher& l) { l.fail(m); };
        const auto file = cache.pathFor(ticket->packageHash);
        std::error_code ec;
        if (!std::filesystem::is_regular_file(file, ec)) {
            return [m = std::format("Could not keep the game in {}", toUtf8(file))](Launcher& l) { l.fail(m); };
        }
        options.packagePath = toUtf8(file);
        options.connectAddress = net::udpSupported() ? std::format("{}:{}", ticket->host, ticket->port) : ticket->webSocket;
        options.token = ticket->token;
        options.serverKey = ticket->serverKey;
        return [number, options](Launcher& l) {
            log::info("Launcher: playing {} on server {} ({})", options.gameTitle, number, options.connectAddress);
            l.m_launch = options;
        };
    });
}

void Launcher::saveLanName() {
    std::error_code ec;
    std::filesystem::create_directories(m_dataDir, ec);
    std::ofstream out(m_dataDir / "network-name.txt", std::ios::trunc);
    out << trim(m_lanName) << '\n';
}

void Launcher::joinNetworkGame(const std::string& address, const std::string& serverKey, const std::string& title) {
    PlayerOptions o = gameOptions(title);
    // Not a platform game: no tickets, and invitations from its menu would lead nowhere.
    o.platformUrl.clear();
    o.platformToken.clear();
    o.playerName = m_me ? m_me->username : trim(m_lanName);
    if (!m_me && !trim(m_lanName).empty()) saveLanName();
    o.connectAddress = address;
    o.serverKey = serverKey;
    m_progress = std::make_shared<std::atomic<std::uint64_t>>(0);
    m_fetching = title.empty() ? address : title;
    log::info("Launcher: joining {} at {}", m_fetching, address);
    run([o, progress = m_progress, dir = m_dataDir / "network-games"](online::PlatformClient&) mutable -> Apply {
        auto file = fetchNetworkGame(o.connectAddress, o.serverKey, dir, [&progress](std::uint32_t received, std::uint32_t total) {
            progress->store(static_cast<std::uint64_t>(received) << 32 | total);
            return true;
        });
        if (!file) {
            return [m = file.error().message](Launcher& l) {
                l.m_progress.reset();
                l.fail(m);
            };
        }
        o.packagePath = toUtf8(*file);
        return [o](Launcher& l) {
            l.m_progress.reset();
            log::info("Launcher: playing {} on {}", o.gameTitle.empty() ? o.connectAddress : o.gameTitle, o.connectAddress);
            l.m_launch = o;
        };
    });
}

void Launcher::pollLan() {
    const bool wanted = m_lanShown || m_pendingLan >= 0;
    m_lanShown = false;
    m_lanActive = wanted && !m_lanUnavailable;
    if (!m_lanActive) return;
    const double now = nowSeconds();
    if (!m_lan) {
        auto search = net::LanSearch::create();
        if (!search) {
            log::info("Launcher: {}", search.error().message);
            m_lanUnavailable = true;
            return;
        }
        m_lan = std::move(search.value());
        m_lanSince = now;
    }
    if (now - m_lanAt > kLanRoundSeconds) {
        m_lanAt = now;
        // Asking every address of the network is busier: every third round (and the first).
        m_lan->start(now, m_lan->rounds() % 3 == 0);
    } else {
        m_lan->poll(now);
    }
    // --open lan:N waits a moment, so every address of a server can answer
    // (an emulated phone's unjoinable 10.0.2.3 may answer before 10.0.2.2).
    if (m_pendingLan >= 0 && !busy() && now - m_lanSince >= 1.5) {
        std::vector<const net::LanGame*> joinable;
        for (const auto& g : m_lan->games()) {
            if (g.compatible()) joinable.push_back(&g);
        }
        if (static_cast<int>(joinable.size()) > m_pendingLan) {
            const net::LanGame& g = *joinable[static_cast<std::size_t>(m_pendingLan)];
            m_pendingLan = -1;
            joinNetworkGame(g.address(), g.info.serverKey, g.info.gameTitle);
        }
    }
}

void Launcher::playLocal(std::size_t index) {
    if (index >= m_local.size()) return;
    PlayerOptions o = gameOptions({});
    o.platformUrl.clear();
    o.platformToken.clear();
    o.playerName.clear();
    o.projectDir = m_local[index].projectDir;
    o.packagePath = m_local[index].packagePath;
    log::info("Launcher: playing {} on this device", m_local[index].title);
    m_launch = o;
}

// --- Pictures --------------------------------------------------------------------------------------------------

void Launcher::requestPicture(std::int64_t gameId, const std::string& hash) {
    if (hash.empty()) return;
    Picture& p = m_pictures[gameId];
    if (p.hash == hash || p.loading) return;
    p.loading = true;
    run([gameId, hash](online::PlatformClient& c) -> Apply {
        std::optional<assets::Image> image;
        if (auto png = c.thumbnail(gameId); png && !png->empty()) {
            if (auto decoded = assets::decodeImage(*png, "thumbnail", {640, 360})) image = std::move(*decoded);
        }
        return [gameId, hash, image](Launcher& l) {
            Picture& picture = l.m_pictures[gameId];
            picture.loading = false;
            picture.hash = hash;
            if (picture.texture != 0) l.m_window->sdlRenderer2D().destroyTexture(picture.texture);
            picture.texture = image ? l.m_window->sdlRenderer2D().createTexture(*image, assets::TextureFilter::Linear) : 0;
        };
    }, false);
}

void Launcher::clearPictures() {
    if (m_window) {
        for (auto& [id, p] : m_pictures) {
            if (p.texture != 0) m_window->sdlRenderer2D().destroyTexture(p.texture);
        }
    }
    m_pictures.clear();
}

// --- Frames and events -----------------------------------------------------------------------------------------

Launcher::Status Launcher::handleEvent(const SDL_Event& event) {
    if (!m_window) return Status::Continue;
    ImGui_ImplSDL3_ProcessEvent(&event);
    if ((event.type >= SDL_EVENT_KEY_DOWN && event.type < SDL_EVENT_CLIPBOARD_UPDATE) ||
        event.type == SDL_EVENT_WINDOW_EXPOSED || event.type == SDL_EVENT_WINDOW_RESIZED ||
        event.type == SDL_EVENT_DID_ENTER_FOREGROUND) {
        m_lastInput = nowSeconds(); // keys, text, mouse, pads, fingers, pens
    }
    if (m_window->processEvent(event)) {
        m_quit = true;
        return Status::Quit;
    }
    if (event.type == SDL_EVENT_WILL_ENTER_BACKGROUND || event.type == SDL_EVENT_DID_ENTER_BACKGROUND) {
        m_inBackground = true;
    } else if (event.type == SDL_EVENT_WILL_ENTER_FOREGROUND || event.type == SDL_EVENT_DID_ENTER_FOREGROUND) {
        m_inBackground = false;
    }
    if (event.type == SDL_EVENT_DID_ENTER_FOREGROUND && m_me) refreshSocial();
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        const bool back = event.key.scancode == SDL_SCANCODE_AC_BACK;
        if (back || (event.key.scancode == SDL_SCANCODE_ESCAPE && !ImGui::GetIO().WantTextInput)) {
            if (!m_reportName.empty()) {
                m_reportName.clear();
            } else if (m_me && m_page != Page::Games) {
                openPage(Page::Games);
            } else if (back) {
                m_quit = true; // Android's back button on the first page leaves the app
                return Status::Quit;
            }
        }
    }
    return Status::Continue;
}

Launcher::Status Launcher::iterate() {
    const double now = nowSeconds();
    m_frameStart = now;
    applyFinishedJobs();
    if (m_quit) return Status::Quit;
    if (m_launch) return Status::Play;
    if (m_turnAfterFrames > 0 && --m_turnAfterFrames == 0) m_window->setOrientation(platform::Orientation::Any);
    if (m_me && !m_test && now - m_socialAt > kSocialPollSeconds) refreshSocial();
    if (m_page == Page::Friends && m_addFriend != m_searched && now - m_searchAt > kSearchDelaySeconds) searchPeople();
    if (m_me && !m_test && m_page == Page::Game && now - m_serversAt > kServersRefreshSeconds) refreshServers();
    pollLan();

    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    m_field = Field::None;
    if (m_test && m_base.checkLayout) startLayoutCheck();
    drawFrame();
    if (m_test && m_base.checkLayout) ImGui::LogFinish();
    ImGui::Render();

    SDL_Renderer* r = m_window->sdlRenderer();
    const ImGuiIO& io = ImGui::GetIO();
    if (m_inBackground && !m_test) {
        // Nothing reaches the screen, and phones do not allow drawing in the
        // background (iOS stops graphics work there).
        SDL_Delay(100);
        return Status::Continue;
    }
    SDL_SetRenderTarget(r, nullptr);
    SDL_SetRenderScale(r, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
    SDL_SetRenderDrawColorFloat(r, kBackground.x, kBackground.y, kBackground.z, 1.0f);
    SDL_RenderClear(r);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), r);

    if (m_test) {
        // A frame counts once nothing is loading: the result does not depend
        // on how fast the platform answers.
        // (and the network search has had a moment to hear from games on this computer).
        const bool lanSettled = !m_lanActive || !m_lan || (!m_lan->sending() && now - m_lanSince > 0.5);
        // A turning phone tells its new size and its notch's new place separately: on the
        // iOS simulator the page was once checked upright with the sideways safe area.
        // Frames count again once the screen has kept its shape for a second.
        const Rect safe = m_window->safeWindowArea();
        const std::array<float, 6> shape{io.DisplaySize.x, io.DisplaySize.y, safe.x, safe.y, safe.w, safe.h};
        if (m_testShape != std::array<float, 6>{} && shape != m_testShape) { // not the first frame's shape
            m_testShapeChangedAt = now;
            if (++m_testShapeChanges <= 8) {
                log::info("Launcher: the screen is now {} x {} (safe area {},{} {} x {}); the check waits for it to "
                          "settle",
                          shape[0], shape[1], shape[2], shape[3], shape[4], shape[5]);
            }
        }
        m_testShape = shape;
        const bool screenSettled = now - m_testShapeChangedAt > 1.0;
        if (m_jobs.empty() && !m_launch && m_pendingLan < 0 && lanSettled && screenSettled) ++m_frame;
        if (m_frame >= m_base.frames) {
            Status status = Status::Quit;
            if (!m_base.screenshotPath.empty()) {
                if (auto saved = m_window->saveWindowScreenshot(m_base.screenshotPath); !saved) {
                    log::error("{}", saved.error().message);
                    status = Status::Failed;
                } else {
                    log::info("Saved screenshot {}", toUtf8(m_base.screenshotPath));
                }
            }
            SDL_RenderPresent(r);
            m_window->frameShown();
            if (m_base.checkLayout && finishLayoutCheck() > 0) status = Status::Failed;
            if (!m_error.empty()) {
                log::error("Launcher: {}", m_error);
                status = Status::Failed;
            }
            log::info("Launcher finished {} frames on the {} page", m_frame,
                      m_page == Page::Login     ? "login"
                      : m_page == Page::Games   ? "games"
                      : m_page == Page::Game    ? "game"
                      : m_page == Page::Friends ? "friends"
                                                : "you");
            return status;
        }
        if (now - m_startedAt > kTestTimeoutSeconds) {
            log::error("Launcher: still waiting for the platform after {} seconds", kTestTimeoutSeconds);
            return Status::Failed;
        }
    }
    SDL_RenderPresent(r);
    m_window->frameShown();
    if (!m_test) {
        // No faster than 60 frames a second, slowly when hidden, and 20 frames
        // a second once nobody has touched it for 2 s and nothing is loading
        // (docs/performance.md#nothing-moves).
        const bool hidden = (SDL_GetWindowFlags(m_window->sdlWindow()) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN)) != 0;
        const bool idle = now - m_lastInput > 2.0 && m_jobs.empty();
        const double frame = hidden ? 0.1 : idle ? 1.0 / 20.0 : 1.0 / 60.0;
        const double spent = nowSeconds() - now;
        if (spent < frame) SDL_DelayPrecise(static_cast<Uint64>((frame - spent) * 1.0e9));
    }
    return Status::Continue;
}

bool Launcher::tapped() const { return !m_dragged; }

// --- The layout check (--check-layout; docs/launcher.md#on-a-phone) ---------------------------------------

void Launcher::startLayoutCheck() {
    // Dear ImGui reports each item it adds (px_imgui_hooks.h); this frame's are kept.
    m_layoutItems.clear();
    m_layoutLabels.clear();
    m_layoutWords.clear();
    ImGui::GetCurrentContext()->TestEngineHookItems = true;
    // While Dear ImGui logs, it lays out (and reports) items scrolled out of
    // view too, with their labels: the whole page is checked, not only what shows.
    ImGui::LogToBuffer();
    imgui_hooks::setItemHooks(
        [this](ImGuiID id, const ImRect& bb, const ImGuiLastItemData* item) {
            // Windows themselves, child windows (their scrolling areas) and
            // scrollbars are not something a finger taps.
            if (item == nullptr || id == 0 || ImGui::FindWindowByID(id) != nullptr) return;
            if ((item->ItemFlags & ImGuiItemFlags_NoNav) != 0) return;
            const ImGuiWindow* window = ImGui::GetCurrentWindow();
            // What shows of its window: inside each window around it (a page's scrollbar too).
            ImRect shows = window->InnerClipRect;
            for (const ImGuiWindow* w = window; (w->Flags & ImGuiWindowFlags_ChildWindow) != 0 && w->ParentWindow != nullptr;
                 w = w->ParentWindow) {
                shows.ClipWithFull(w->ParentWindow->InnerClipRect);
            }
            LayoutItem entry;
            entry.id = id;
            entry.x0 = bb.Min.x;
            entry.y0 = bb.Min.y;
            entry.x1 = bb.Max.x;
            entry.y1 = bb.Max.y;
            entry.cx0 = shows.Min.x;
            entry.cy0 = shows.Min.y;
            entry.cx1 = shows.Max.x;
            entry.cy1 = shows.Max.y;
            entry.scrollsSideways = window->ScrollbarX; // a row a finger can scroll (not one that is merely too wide)
            entry.popup = (window->RootWindow->Flags & ImGuiWindowFlags_Popup) != 0;
            m_layoutItems.push_back(entry);
        },
        [this](ImGuiID id, const char* label, ImGuiItemStatusFlags flags) {
            if (label == nullptr) return;
            std::string text = label;
            if (const auto hidden = text.find("##"); hidden != std::string::npos) text.resize(hidden);
            m_layoutLabels[id] = trim(text);
            // A button's words are drawn inside it (a field's label is its hint, a
            // checkbox's sits beside the box, in its rectangle).
            const ImGuiContext& g = *ImGui::GetCurrentContext();
            if ((flags & (ImGuiItemStatusFlags_Inputable | ImGuiItemStatusFlags_Checkable | ImGuiItemStatusFlags_Openable)) == 0 &&
                g.LastItemData.ID == id && !trim(text).empty()) {
                // In the font the button uses; Dear ImGui cuts words off at its padding.
                m_layoutWords[id] = ImGui::CalcTextSize(trim(text).c_str()).x + ImGui::GetStyle().FramePadding.x;
            }
        });
}

int Launcher::finishLayoutCheck() {
    ImGui::GetCurrentContext()->TestEngineHookItems = false;
    imgui_hooks::setItemHooks({}, {});
    // Fingers need about 44 points (Apple's guide; Android asks 48 dp) on
    // phones and tablets; a mouse is happy with less.
    const bool finger = m_window->handheld() || m_base.touch;
    const float least = kFingerPoints * m_pointScale - 0.5f; // a mouse is happy with less: only fingers are checked
    const Rect safe = m_window->safeWindowArea();
    std::vector<std::string> problems;
    std::set<unsigned int> seen;
    for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows) {
        seen.insert(w->ChildId); // a page's scrolling area is not something to tap
    }
    int checked = 0;
    for (const LayoutItem& item : m_layoutItems) {
        if (!seen.insert(item.id).second) continue;
        ++checked;
        const auto label = m_layoutLabels.find(item.id);
        const std::string name = label == m_layoutLabels.end()
                                     ? std::format("the item {:.0f} points down the page", (item.y0 - item.cy0) / m_pointScale)
                                 : label->second.empty()
                                     ? std::format("the text field {:.0f} points down the page", (item.y0 - item.cy0) / m_pointScale)
                                     : std::format("\"{}\"", label->second);
        const float w = item.x1 - item.x0;
        const float h = item.y1 - item.y0;
        // Items scrolled away up or down count too: a finger scrolls to them.
        if (finger && (w < least || h < least)) {
            problems.push_back(std::format("{} is {:.0f} x {:.0f} points: smaller than a finger ({:.0f})", name,
                                           w / m_pointScale, h / m_pointScale, (least + 0.5f) / m_pointScale));
        }
        if (const auto words_ = m_layoutWords.find(item.id); words_ != m_layoutWords.end()) {
            const float words = words_->second;
            if (words > w + 0.5f) {
                problems.push_back(std::format("the words on {} do not fit ({:.0f} points of words on a {:.0f} point button)",
                                               name, words / m_pointScale, w / m_pointScale));
            }
        }
        if (!item.scrollsSideways && (item.x0 < item.cx0 - 1.0f || item.x1 > item.cx1 + 1.0f)) {
            problems.push_back(std::format("{} is cut off at the side ({:.0f} to {:.0f}, its area {:.0f} to {:.0f})",
                                           name, item.x0 / m_pointScale, item.x1 / m_pointScale,
                                           item.cx0 / m_pointScale, item.cx1 / m_pointScale));
        }
        // What shows of it (inside its window) keeps clear of the notch, the corners and the home bar.
        const float vx0 = std::max(item.x0, item.cx0);
        const float vy0 = std::max(item.y0, item.cy0);
        const float vx1 = std::min(item.x1, item.cx1);
        const float vy1 = std::min(item.y1, item.cy1);
        if (vx1 > vx0 && vy1 > vy0 &&
            (vx0 < safe.x - 1.0f || vy0 < safe.y - 1.0f || vx1 > safe.x + safe.w + 1.0f || vy1 > safe.y + safe.h + 1.0f)) {
            problems.push_back(std::format("{} is under the notch, a rounded corner or the home bar", name));
        }
    }
    const char* page = m_me ? (m_page == Page::Games  ? "games"
                               : m_page == Page::Game ? "game"
                               : m_page == Page::Friends ? "friends"
                                                         : "you")
                            : "login";
    for (const std::string& p : problems) log::error("Launcher layout on the {} page: {}", page, p);
    log::info("Launcher layout on the {} page: {} items checked on a {:.0f} x {:.0f} point screen ({}), {}", page,
              checked, ImGui::GetIO().DisplaySize.x / m_pointScale, ImGui::GetIO().DisplaySize.y / m_pointScale,
              finger ? "fingers: 44 points" : "a mouse", problems.empty() ? std::string("no problems")
                                                                          : countText(static_cast<std::int64_t>(problems.size()), "problem", "problems"));
    return static_cast<int>(problems.size());
}

void Launcher::touchScroll() {
    // Fingers scroll by dragging (the mouse has its wheel); a flick keeps the
    // page going for a moment, slowing down, as phones do.
    const ImGuiIO& io = ImGui::GetIO();
    const float dt = std::max(io.DeltaTime, 1.0f / 240.0f);
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        m_dragged = false;
        m_fling = 0.0f; // a touch stops a flicked page
        m_dragSpeed = 0.0f;
    }
    if (io.MouseSource != ImGuiMouseSource_TouchScreen && !m_base.touch) return;
    if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, px(8.0f)) &&
        ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
        m_dragged = true;
        ImGui::SetScrollY(ImGui::GetScrollY() - io.MouseDelta.y);
        m_dragSpeed = m_dragSpeed * 0.6f + 0.4f * (io.MouseDelta.y / dt); // smoothed
    } else if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && m_dragged) {
        m_fling = std::abs(m_dragSpeed) > px(150.0f) ? m_dragSpeed : 0.0f;
    } else if (m_fling != 0.0f) {
        const float before = ImGui::GetScrollY();
        ImGui::SetScrollY(std::clamp(before - m_fling * dt, 0.0f, ImGui::GetScrollMaxY()));
        m_fling *= std::exp(-3.0f * dt);
        const bool atEnd = (m_fling > 0.0f && before <= 0.0f) || (m_fling < 0.0f && before >= ImGui::GetScrollMaxY());
        if (std::abs(m_fling) < px(30.0f) || atEnd) m_fling = 0.0f;
        m_lastInput = nowSeconds(); // smooth frames while it moves
    }
}

bool Launcher::narrow() const {
    // Narrower than 600 points (a phone held upright; small windows too).
    return m_window && m_window->safeWindowArea().w / m_pointScale < 600.0f;
}

float Launcher::tabBarHeight() const {
    return std::max(ImGui::GetFrameHeight(), std::round(52.0f * m_pointScale)) + ImGui::GetStyle().ItemSpacing.y;
}

void Launcher::alignRightWrap(float width) {
    // Buttons that do not fit after what is on the line go on the next line
    // (narrow phones) instead of past the edge.
    ImGui::SameLine();
    if (ImGui::GetContentRegionAvail().x < width) ImGui::NewLine();
    const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), right - width));
}

void Launcher::alignRightWrap(std::initializer_list<const char*> labels) {
    float width = 0.0f;
    for (const char* l : labels) width += buttonWidth(l) + ImGui::GetStyle().ItemSpacing.x;
    alignRightWrap(width - ImGui::GetStyle().ItemSpacing.x);
}

bool Launcher::menuItem(const char* label) {
    if (!m_touch) return ImGui::MenuItem(label);
    // Fingers: full-width buttons as tall as the others, without a frame.
    ImGui::PushStyleColor(ImGuiCol_Button, rgb(0, 0, 0, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, {0.0f, 0.5f});
    const bool pressed = ImGui::Button(label, {std::max(px(220.0f), ImGui::GetContentRegionAvail().x), 0.0f});
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    if (pressed) ImGui::CloseCurrentPopup();
    return pressed;
}

bool Launcher::linkButton(const char* label) {
    ImGui::PushStyleColor(ImGuiCol_Button, rgb(0, 0, 0, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    const bool pressed = m_touch ? ImGui::Button(label) : ImGui::SmallButton(label);
    ImGui::PopStyleColor(2);
    return pressed;
}

const char* Launcher::deviceName() const { return m_window && m_window->handheld() ? "device" : "computer"; }

void Launcher::centreInSafeArea(float width) {
    const Rect safe = m_window->safeWindowArea();
    const ImVec2 origin = ImGui::GetMainViewport()->Pos;
    ImGui::SetNextWindowPos({origin.x + safe.x + safe.w * 0.5f, origin.y + safe.y + safe.h * 0.5f}, ImGuiCond_Always,
                            {0.5f, 0.5f});
    ImGui::SetNextWindowSize({std::min(width, safe.w - px(20.0f)), 0.0f});
}

void Launcher::field(Field kind) {
    if (ImGui::IsItemActive()) m_field = kind;
}

void Launcher::keyboardFor(bool wanted) {
    // Opens the phone's keyboard for the field being typed in: names and
    // addresses without a capital letter or corrections, a password keyboard,
    // an email keyboard. Before Dear ImGui's SDL backend would open a plain one.
    SDL_Window* window = m_window->sdlWindow();
    if (!wanted || m_field == Field::None) {
        m_keyboardField = Field::None;
        return;
    }
    if (m_field == m_keyboardField && SDL_TextInputActive(window)) return;
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_TextInputType type = SDL_TEXTINPUT_TYPE_TEXT;
    SDL_Capitalization caps = SDL_CAPITALIZE_NONE;
    bool correct = false;
    switch (m_field) {
        case Field::Text:
            caps = SDL_CAPITALIZE_SENTENCES;
            correct = true;
            break;
        case Field::Name:
            type = SDL_TEXTINPUT_TYPE_TEXT_NAME;
            caps = SDL_CAPITALIZE_WORDS;
            break;
        case Field::Username: type = SDL_TEXTINPUT_TYPE_TEXT_USERNAME; break;
        case Field::Password: type = SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_HIDDEN; break;
        case Field::Email: type = SDL_TEXTINPUT_TYPE_TEXT_EMAIL; break;
        case Field::Plain:
        case Field::None: break;
    }
    SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_TYPE_NUMBER, type);
    SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_CAPITALIZATION_NUMBER, caps);
    SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, correct);
    SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_MULTILINE_BOOLEAN, m_field == Field::Text);
#if !defined(SDL_PLATFORM_IOS)
    // Android shows a new kind of keyboard only when it opens again (iOS changes it in place).
    if (SDL_TextInputActive(window) && m_keyboardField != Field::None) SDL_StopTextInput(window);
#endif
    SDL_StartTextInputWithProperties(window, props);
    SDL_DestroyProperties(props);
    m_keyboardField = m_field;
}

void Launcher::drawFrame() {
    // The whole window, inside the safe area of phones with notches.
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImVec2 pos = viewport->WorkPos;
    ImVec2 size = viewport->WorkSize;
    const Rect safe = m_window->safeWindowArea(); // the system's, or --safe-area / --device
    if (safe.w > 0.0f && safe.h > 0.0f) {
        pos = {pos.x + safe.x, pos.y + safe.y};
        size = {std::min(size.x, safe.w), std::min(size.y, safe.h)};
    }
    ImGui::SetNextWindowPos(pos);
    ImGui::SetNextWindowSize(size);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("##launcher", nullptr, flags);
    if (m_me) drawTopBar();
    const bool messages = busy() || !m_error.empty() || !m_notice.empty();
    // A phone held upright has the tabs at the bottom, under the thumb.
    const float tabs = m_me && narrow() ? tabBarHeight() : 0.0f;
    const float bottom = (messages ? messagesHeight() : 0.0f) + tabs;
    ImGui::BeginChild("##page", {0.0f, -bottom});
    if (std::exchange(m_scrollTop, false)) ImGui::SetScrollY(0.0f);
    touchScroll();
    ImGui::BeginDisabled(busy());
    switch (m_me ? m_page : Page::Login) {
        case Page::Login: drawLogin(); break;
        case Page::Games: drawGames(); break;
        case Page::Game: drawGamePage(); break;
        case Page::Friends: drawFriends(); break;
        case Page::You: drawYou(); break;
    }
    ImGui::EndDisabled();
    drawReportPopup();
    drawDeletePopup();
    ImGui::EndChild();
    if (messages) drawMessages();
    if (tabs > 0.0f) drawTabBar(tabs - ImGui::GetStyle().ItemSpacing.y);
    ImGui::End();
}

void Launcher::drawTabBar(float height) {
    // Games, Friends and You side by side across the bottom.
    // New friend requests and invitations: a number in a dot on the Friends tab.
    const std::size_t alerts = m_social.incoming.size() + m_social.invitations.size();
    const struct {
        const char* label;
        Page page;
        bool active;
    } tabs[] = {{"Games", Page::Games, m_page == Page::Games || m_page == Page::Game},
                {"Friends", Page::Friends, m_page == Page::Friends},
                {"You", Page::You, m_page == Page::You}};
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float width = std::floor((ImGui::GetContentRegionAvail().x - spacing * 2.0f) / 3.0f);
    ImGui::BeginDisabled(busy());
    for (std::size_t i = 0; i < std::size(tabs); ++i) {
        if (i > 0) ImGui::SameLine();
        if (tabs[i].active) {
            ImGui::PushStyleColor(ImGuiCol_Button, rgb(88, 76, 130));
            ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
        }
        const bool badge = tabs[i].page == Page::Friends && alerts > 0;
        if (!badge) {
            if (ImGui::Button(tabs[i].label, {width, height})) openPage(tabs[i].page);
        } else {
            // The word and the number side by side, in the middle of the tab.
            if (ImGui::Button("##friends-tab", {width, height})) openPage(tabs[i].page);
            const std::string count = std::to_string(std::min<std::size_t>(alerts, 99));
            ImFont* font = ImGui::GetFont();
            const float small = ImGui::GetFontSize() * 0.8f;
            const ImVec2 word = ImGui::CalcTextSize(tabs[i].label);
            const ImVec2 number = font->CalcTextSizeA(small, FLT_MAX, 0.0f, count.c_str());
            const float r = std::max(number.x, number.y) * 0.5f + px(2.0f);
            const float gap = px(5.0f);
            const ImVec2 a = ImGui::GetItemRectMin();
            const ImVec2 b = ImGui::GetItemRectMax();
            const float x = std::floor((a.x + b.x - (word.x + gap + r * 2.0f)) * 0.5f);
            const float y = std::floor((a.y + b.y - word.y) * 0.5f);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddText({x, y}, ImGui::GetColorU32(ImGuiCol_Text), tabs[i].label);
            const ImVec2 c{x + word.x + gap + r, (a.y + b.y) * 0.5f};
            dl->AddCircleFilled(c, r, ImGui::GetColorU32(kAccent));
            dl->AddText(font, small, {c.x - number.x * 0.5f, c.y - number.y * 0.5f}, IM_COL32(34, 26, 16, 255), count.c_str());
        }
        if (tabs[i].active) ImGui::PopStyleColor(2);
    }
    ImGui::EndDisabled();
}

void Launcher::drawTopBar() {
    const auto tab = [this](const std::string& label, Page page, bool active) {
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, rgb(88, 76, 130));
            ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
        }
        ImGui::BeginDisabled(busy());
        if (ImGui::Button(label.c_str())) openPage(page);
        ImGui::EndDisabled();
        if (active) ImGui::PopStyleColor(2);
        ImGui::SameLine();
    };
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
    ImGui::TextUnformatted("PIXEL");
    ImGui::PopStyleColor();
    ImGui::SameLine(0.0f, px(18.0f));
    if (!narrow()) { // else at the bottom (drawTabBar)
        tab("Games", Page::Games, m_page == Page::Games || m_page == Page::Game);
        const std::size_t alerts = m_social.incoming.size() + m_social.invitations.size();
        tab(alerts > 0 ? std::format("Friends ({})###friends", alerts) : std::string("Friends###friends"), Page::Friends,
            m_page == Page::Friends);
        tab("You", Page::You, m_page == Page::You);
    }

    const std::string& name = m_me->username;
    const float size = ImGui::GetFrameHeight();
    const float width = size + ImGui::GetStyle().ItemSpacing.x + ImGui::CalcTextSize(name.c_str()).x;
    const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), right - width));
    avatar(m_profile ? m_profile->avatar : 0, size);
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(name.c_str());
    ImGui::Separator();
}

float Launcher::messagesHeight() const {
    // One line, or more for a long message on a narrow screen (wrapped beside its OK button).
    const ImGuiStyle& style = ImGui::GetStyle();
    float text = ImGui::GetFrameHeight();
    if (!busy()) {
        const std::string& message = m_error.empty() ? m_notice : m_error;
        const float wrap = ImGui::GetContentRegionAvail().x - buttonWidth("OK") - style.ItemSpacing.x;
        text = std::max(text, ImGui::CalcTextSize(message.c_str(), nullptr, false, std::max(wrap, px(80.0f))).y +
                                  style.FramePadding.y);
    }
    return text + style.ItemSpacing.y * 2.0f + 1.0f;
}

void Launcher::drawMessages() {
    ImGui::Separator();
    if (busy()) {
        static const char* dots[] = {"", ".", "..", "..."};
        ImGui::AlignTextToFramePadding();
        const std::uint64_t progress = m_progress ? m_progress->load() : 0;
        const auto total = static_cast<std::uint32_t>(progress & 0xFFFFFFFFu);
        if (m_progress && total > 0) {
            const auto received = static_cast<std::uint32_t>(progress >> 32);
            ImGui::TextDisabled("Getting %s from the server: %d%% (%u of %u KiB)", m_fetching.c_str(),
                                static_cast<int>(100.0 * received / total), (received + 1023) / 1024, (total + 1023) / 1024);
        } else if (m_progress) {
            ImGui::TextDisabled("Joining %s%s", m_fetching.c_str(), dots[static_cast<int>(nowSeconds() * 3.0) % 4]);
        } else {
            ImGui::TextDisabled("Working%s", dots[static_cast<int>(nowSeconds() * 3.0) % 4]);
        }
        return;
    }
    const bool error = !m_error.empty();
    const float okWidth = buttonWidth("OK");
    const float wrap = ImGui::GetContentRegionAvail().x - okWidth - ImGui::GetStyle().ItemSpacing.x;
    const ImVec2 start = ImGui::GetCursorPos();
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, error ? kErrorColor : kGood);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::max(wrap, px(80.0f)));
    ImGui::TextUnformatted(error ? m_error.c_str() : m_notice.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::SetCursorPos({start.x + ImGui::GetContentRegionAvail().x - okWidth, start.y});
    if (ImGui::Button("OK")) {
        m_error.clear();
        m_notice.clear();
    }
}

namespace {
// Hard pixels for the pixel-art portraits (Dear ImGui's renderer smooths pictures otherwise).
void pixelSampling(bool on) {
    const ImGuiPlatformIO& io = ImGui::GetPlatformIO();
    const ImDrawCallback callback = on ? io.DrawCallback_SetSamplerNearest : io.DrawCallback_SetSamplerLinear;
    if (callback != nullptr) ImGui::GetWindowDrawList()->AddCallback(callback, nullptr);
}
} // namespace

void Launcher::avatar(int index, float size) {
    if (m_avatars == 0 || !m_window) {
        ImGui::Dummy({size, size});
        return;
    }
    const int i = std::clamp(index, 0, online::kAvatarCount - 1);
    const float u = static_cast<float>(i % 4) / 4.0f;
    const float v = static_cast<float>(i / 4) / 4.0f;
    pixelSampling(true);
    ImGui::Image(textureRef(*m_window, m_avatars), {size, size}, {u, v}, {u + 0.25f, v + 0.25f});
    pixelSampling(false);
}

void Launcher::picture(std::int64_t gameId, const std::string& hash, const std::string& label, float width) {
    requestPicture(gameId, hash);
    const ImVec2 size{width, std::floor(width * 9.0f / 16.0f)};
    const auto it = m_pictures.find(gameId);
    if (it != m_pictures.end() && it->second.texture != 0 && it->second.hash == hash) {
        ImGui::Image(textureRef(*m_window, it->second.texture), size);
        return;
    }
    const ImVec2 a = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, {a.x + size.x, a.y + size.y}, placeholderColor(gameId), ImGui::GetStyle().FrameRounding);
    const ImVec2 text = ImGui::CalcTextSize(label.c_str());
    dl->AddText({a.x + (size.x - text.x) * 0.5f, a.y + (size.y - text.y) * 0.5f}, IM_COL32(255, 255, 255, 150), label.c_str());
    ImGui::Dummy(size);
}

// --- Login -----------------------------------------------------------------------------------------------------

void Launcher::drawLogin() {
    ImGui::Dummy({0.0f, px(18.0f)});
    beginColumn("##login", px(440.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
    heading("Pixel Player", 30.0f);
    ImGui::PopStyleColor();
    // New players start with the games on this computer; online play needs a
    // platform (an address someone gave them) and an account.
    if (!m_forgot) {
        drawLocalGames(true);
        ImGui::Dummy({0.0f, px(10.0f)});
        drawNetworkGames();
        ImGui::Dummy({0.0f, px(10.0f)});
        ImGui::SeparatorText("Play online");
    }
    mutedText("Log in to a platform to play its games, see your friends and their best scores.");
    ImGui::Dummy({0.0f, px(6.0f)});

    ImGui::TextUnformatted("Platform");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##url", "https://example.com", &m_url);
    field(Field::Plain);
    if (m_forgot) {
        ImGui::Dummy({0.0f, px(4.0f)});
        heading("Forgot your password?", 20.0f);
        mutedText("Give your name or email address. If your account has a confirmed email address, a link to choose a "
                  "new password is sent there.");
        ImGui::TextUnformatted("Name or email address");
        ImGui::SetNextItemWidth(-FLT_MIN);
        const bool send = ImGui::InputText("##forgot", &m_forgotName, ImGuiInputTextFlags_EnterReturnsTrue);
        field(Field::Email);
        const float halfWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        if (accentButton("Send the link", {halfWidth, 0.0f}) || send) requestPasswordReset();
        ImGui::SameLine();
        if (ImGui::Button("Back", {halfWidth, 0.0f})) {
            m_forgot = false;
            m_error.clear();
        }
        endColumn();
        return;
    }
    ImGui::TextUnformatted("Name");
    ImGui::SetNextItemWidth(-FLT_MIN);
    bool submit = ImGui::InputText("##name", &m_username, ImGuiInputTextFlags_EnterReturnsTrue);
    field(Field::Username);
    if (submit && m_password.empty()) {
        submit = false; // Enter after the name moves on to the password
        m_focusPassword = true;
    }
    ImGui::TextUnformatted("Password");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (std::exchange(m_focusPassword, false)) ImGui::SetKeyboardFocusHere();
    submit |= ImGui::InputText("##password", &m_password, ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
    field(Field::Password);
    ImGui::Checkbox(narrow() ? "Stay logged in" : "Stay logged in on this device", &m_remember);
    ImGui::Dummy({0.0f, px(4.0f)});
    // Side by side, or one under the other when the words do not fit (phones).
    const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    const bool stacked = buttonWidth("Create an account") > half;
    const float width = stacked ? ImGui::GetContentRegionAvail().x : half;
    if (accentButton("Log in", {width, 0.0f}) || submit) tryLogin(false);
    if (!stacked) ImGui::SameLine();
    if (ImGui::Button("Create an account", {width, 0.0f})) tryLogin(true);
    if (linkButton("Forgot your password?")) {
        m_forgot = true;
        m_forgotName = trim(m_username);
        m_error.clear();
        m_notice.clear();
    }
    endColumn();
}

void Launcher::drawLocalGames(bool first) {
    if (m_local.empty()) return;
    ImGui::SeparatorText(first ? "Play now" : "On this device");
    mutedText(first ? std::format("Games on this {}. {} one to play; no account needed.", deviceName(),
                                  m_touch ? "Tap" : "Click")
                    : std::string("These games play without a platform."));
    // The kind of game beside the title, or under it (on every button) when one has no room (phones).
    bool twoLines = false;
    for (const auto& g : m_local) {
        twoLines = twoLines || ImGui::CalcTextSize(std::format("{}   ({})", g.title, g.gameType).c_str()).x +
                                       ImGui::GetStyle().FramePadding.x * 2.0f >
                                   ImGui::GetContentRegionAvail().x;
    }
    for (std::size_t i = 0; i < m_local.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        const auto& g = m_local[i];
        const std::string label =
            twoLines ? std::format("{}\n{}", g.title, g.gameType) : std::format("{}   ({})", g.title, g.gameType);
        const bool clicked = first ? accentButton(label.c_str(), {-FLT_MIN, twoLines ? 0.0f : px(40.0f)})
                                   : ImGui::Button(label.c_str(), {-FLT_MIN, 0.0f});
        if (clicked && tapped()) playLocal(i);
        ImGui::PopID();
    }
}

void Launcher::drawNetworkGames() {
    if (m_lanUnavailable) return;
    m_lanShown = true;
    ImGui::SeparatorText("On your network");
    mutedText("Games hosted on computers and phones on this Wi-Fi. The game comes with it.");
    if (!m_me) {
        ImGui::SetNextItemWidth(std::min(ImGui::GetContentRegionAvail().x, px(260.0f)));
        if (ImGui::InputTextWithHint("##lanname", "Your name", &m_lanName)) limitUtf8(m_lanName, 20);
        field(Field::Name);
    }
    const auto& games = m_lan ? m_lan->games() : std::vector<net::LanGame>{};
    if (games.empty()) {
        static const char* dots[] = {"", ".", "..", "..."};
        mutedText(!m_lan || m_lan->rounds() < 2 ? std::format("Looking{}", dots[static_cast<int>(nowSeconds() * 3.0) % 4])
                                                 : std::string("None found yet: games hosted on this Wi-Fi show up here."));
    }
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, {0.0f, 0.5f});
    for (std::size_t i = 0; i < games.size(); ++i) {
        const net::LanGame& g = games[i];
        ImGui::PushID(static_cast<int>(i));
        const std::string where = g.thisComputer ? std::string("this computer") : g.host;
        const std::string middle = g.compatible() ? std::format("{}/{} players", g.info.players, g.info.maxPlayers)
                                                  : std::format("needs Pixel Player {}", g.info.engineVersion);
        // The details on one line if they fit the button, else on more (narrow phones).
        const float room = ImGui::GetContentRegionAvail().x - ImGui::GetStyle().FramePadding.x * 2.0f;
        std::string label = g.info.gameTitle;
        std::string line;
        for (const std::string& part : {g.info.serverName, middle, where}) {
            const std::string longer = line.empty() ? part : line + " · " + part;
            if (!line.empty() && ImGui::CalcTextSize(longer.c_str()).x > room) {
                label += "\n" + line;
                line = part;
            } else {
                line = longer;
            }
        }
        label += "\n" + line;
        ImGui::BeginDisabled(!g.compatible());
        const bool clicked = ImGui::Button(label.c_str(), {-FLT_MIN, 0.0f});
        ImGui::EndDisabled();
        if (clicked && tapped()) joinNetworkGame(g.address(), g.info.serverKey, g.info.gameTitle);
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    // Joining by address: when the network keeps the search from finding it.
    const float join = buttonWidth("Join") + ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetNextItemWidth(std::max(px(120.0f), ImGui::GetContentRegionAvail().x - join));
    const char* hint = narrow() ? "Or type its address" : "Or type an address, like 192.168.1.20";
    const bool enter = ImGui::InputTextWithHint("##address", hint, &m_joinAddress,
                                                ImGuiInputTextFlags_EnterReturnsTrue);
    field(Field::Plain);
    ImGui::SameLine();
    if ((ImGui::Button("Join##address") || enter) && !trim(m_joinAddress).empty()) {
        joinNetworkGame(trim(m_joinAddress), {}, {});
    }
}

// --- Games -----------------------------------------------------------------------------------------------------

void Launcher::drawInvitations() {
    for (const auto& inv : m_social.invitations) {
        ImGui::PushID(static_cast<int>(inv.id));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, rgb(52, 44, 30));
        ImGui::BeginChild("##invitation", {0.0f, 0.0f}, ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
        avatar(inv.fromAvatar, ImGui::GetFrameHeight());
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%s invites you to play %s", inv.from.c_str(), inv.gameTitle.c_str());
        alignRightWrap({"Join", "Not now"});
        if (accentButton("Join")) joinFriend(inv.from, inv.gameTitle);
        ImGui::SameLine();
        if (ImGui::Button("Not now")) {
            const std::int64_t id = inv.id;
            std::erase_if(m_social.invitations, [id](const auto& i) { return i.id == id; });
            ImGui::EndChild();
            ImGui::PopStyleColor();
            ImGui::PopID();
            run([id](online::PlatformClient& c) -> Apply {
                (void)c.dismissInvitation(id);
                return {};
            }, false);
            return;
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::PopID();
    }
}

void Launcher::drawGames() {
    drawInvitations();
    const float spacingX = ImGui::GetStyle().ItemSpacing.x;
    bool searched = false;
    bool sorted = false;
    bool refresh = false;
    if (narrow() || m_touch) {
        // Phones: the search on its own line, then the order as three buttons
        // (a drop-down's choices are too small for a finger).
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - buttonWidth("Refresh") - spacingX);
        searched = ImGui::InputTextWithHint("##search", "Search games", &m_search, ImGuiInputTextFlags_EnterReturnsTrue);
        field(Field::Plain);
        ImGui::SameLine();
        refresh = ImGui::Button("Refresh");
        const float third = std::floor((ImGui::GetContentRegionAvail().x - spacingX * 2.0f) / 3.0f);
        for (int i = 0; i < 3; ++i) {
            if (i > 0) ImGui::SameLine();
            const bool active = m_sort == i;
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, rgb(88, 76, 130));
                ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
            }
            if (ImGui::Button(narrow() ? kShortSortNames[i] : kSortNames[i], {third, 0.0f}) && !active) {
                m_sort = i;
                sorted = true;
            }
            if (active) ImGui::PopStyleColor(2);
        }
    } else {
        const float sortWidth = px(150.0f);
        ImGui::SetNextItemWidth(std::max(px(120.0f), ImGui::GetContentRegionAvail().x - sortWidth - buttonWidth("Refresh") -
                                                         spacingX * 2.0f));
        searched = ImGui::InputTextWithHint("##search", "Search games", &m_search, ImGuiInputTextFlags_EnterReturnsTrue);
        field(Field::Plain);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(sortWidth);
        sorted = ImGui::Combo("##sort", &m_sort, kSortNames, 3);
        ImGui::SameLine();
        refresh = ImGui::Button("Refresh");
    }
    if (refresh || searched || sorted) refreshGames();
    ImGui::Dummy({0.0f, px(4.0f)});

    if (m_games.empty()) {
        mutedText(m_gamesLoading || !m_gamesLoaded ? "Loading games..."
                  : m_search.empty()               ? "Nobody has published a game here yet."
                                                   : "No games match your search.");
    }
    // A grid of cards, as many columns as fit.
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float avail = ImGui::GetContentRegionAvail().x;
    const int columns = std::max(1, static_cast<int>((avail + spacing) / (px(230.0f) + spacing)));
    const float width = std::floor((avail - spacing * static_cast<float>(columns - 1)) / static_cast<float>(columns));
    for (std::size_t i = 0; i < m_games.size(); ++i) {
        if (i % static_cast<std::size_t>(columns) != 0) ImGui::SameLine();
        if (gameCard(m_games[i], width) && tapped()) openGame(m_games[i].id);
    }
    ImGui::Dummy({0.0f, px(10.0f)});
    drawLocalGames();
    ImGui::Dummy({0.0f, px(10.0f)});
    drawNetworkGames();
}

bool Launcher::gameCard(const online::GameInfo& game, float width) {
    ImGui::PushID(static_cast<int>(game.id));
    const ImGuiStyle& style = ImGui::GetStyle();
    const float pad = px(8.0f);
    const float pictureHeight = std::floor((width - pad * 2.0f) * 9.0f / 16.0f);
    const float line = ImGui::GetTextLineHeight();
    const float height = pad + pictureHeight + pad + line + style.ItemSpacing.y * 0.5f + line + pad;
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton("##card", {width, height});
    const bool hovered = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, {a.x + width, a.y + height}, hovered ? IM_COL32(58, 52, 86, 255) : IM_COL32(36, 33, 52, 255),
                      style.ChildRounding);

    // The picture (or a coloured block with the game type).
    requestPicture(game.id, game.thumbnail);
    const ImVec2 p0{a.x + pad, a.y + pad};
    const ImVec2 p1{a.x + width - pad, a.y + pad + pictureHeight};
    const auto it = m_pictures.find(game.id);
    if (it != m_pictures.end() && it->second.texture != 0 && it->second.hash == game.thumbnail) {
        dl->AddImageRounded(textureRef(*m_window, it->second.texture), p0, p1, {0, 0}, {1, 1}, IM_COL32_WHITE,
                            style.FrameRounding);
    } else {
        dl->AddRectFilled(p0, p1, placeholderColor(game.id), style.FrameRounding);
        const std::string type = game.gameType.empty() ? std::string("game") : game.gameType;
        const ImVec2 t = ImGui::CalcTextSize(type.c_str());
        dl->AddText({(p0.x + p1.x - t.x) * 0.5f, (p0.y + p1.y - t.y) * 0.5f}, IM_COL32(255, 255, 255, 140), type.c_str());
    }
    if (game.playing > 0) {
        const std::string badge = std::format("{} playing", game.playing);
        const ImVec2 t = ImGui::CalcTextSize(badge.c_str());
        const ImVec2 b0{p1.x - t.x - pad * 1.5f, p0.y + pad * 0.5f};
        dl->AddRectFilled(b0, {p1.x - pad * 0.5f, b0.y + t.y + pad * 0.5f}, IM_COL32(20, 18, 30, 210), style.FrameRounding);
        dl->AddText({b0.x + pad * 0.5f, b0.y + pad * 0.25f}, ImGui::GetColorU32(kPlaying), badge.c_str());
    }

    // Title and owner, cut to the card.
    const ImVec4 clip{p0.x, p1.y, p1.x, a.y + height};
    float y = p1.y + pad;
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), {p0.x, y}, ImGui::GetColorU32(ImGuiCol_Text), game.title.c_str(),
                nullptr, 0.0f, &clip);
    y += line + style.ItemSpacing.y * 0.5f;
    const std::string by = std::format("by {} · {}", byName(game), countText(game.plays, "play", "plays"));
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), {p0.x, y}, ImGui::GetColorU32(kMuted), by.c_str(), nullptr, 0.0f,
                &clip);
    ImGui::PopID();
    return pressed;
}

void Launcher::drawGamePage() {
    if (ImGui::Button("< Games")) {
        openPage(Page::Games);
        return;
    }
    if (!m_game) {
        mutedText("Loading...");
        return;
    }
    const online::GameInfo& g = *m_game;
    const float avail = ImGui::GetContentRegionAvail().x;
    const bool wide = avail > px(640.0f);
    const float pictureWidth = wide ? std::min(avail * 0.5f, px(480.0f)) : avail;
    picture(g.id, g.thumbnail, g.gameType.empty() ? "game" : g.gameType, pictureWidth);
    if (wide) ImGui::SameLine(0.0f, px(18.0f));
    ImGui::BeginGroup();
    ImGui::PushTextWrapPos(0.0f);
    heading(g.title.c_str(), 26.0f);
    mutedText(std::format("by {}", byName(g)));
    if (!g.description.empty()) ImGui::TextWrapped("%s", g.description.c_str());
    mutedText(std::format("{} now · {} · version {}", countText(g.playing, "player", "players"),
                          countText(g.plays, "play", "plays"), g.latestVersion));
    ImGui::PopTextWrapPos();
    ImGui::Dummy({0.0f, px(4.0f)});
    if (g.latestVersion == 0) {
        mutedText("Nothing has been published yet.");
    } else if (accentButton("Play", {px(160.0f), ImGui::GetFrameHeight() * 1.3f})) {
        play(g.id, g.title);
    }
    // Friends in this game.
    for (const auto& f : m_social.friends) {
        if (f.presence.state != "playing" || f.presence.gameId != g.id) continue;
        ImGui::PushID(f.username.c_str());
        avatar(f.avatar, ImGui::GetFrameHeight());
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, kPlaying);
        ImGui::Text("%s is playing", f.username.c_str());
        ImGui::PopStyleColor();
        if (f.presence.joinable) {
            alignRightWrap({"Join"});
            if (ImGui::Button("Join")) joinFriend(f.username, g.title);
        }
        ImGui::PopID();
    }
    ImGui::EndGroup();

    ImGui::Dummy({0.0f, px(8.0f)});
    if (g.latestVersion > 0) drawServers();
    if (!m_boardsLoaded) return;
    if (m_boards.empty()) {
        mutedText("This game has no leaderboards.");
        return;
    }
    heading("Leaderboards", 21.0f);
    alignRightWrap(radioWidth("Everyone") + ImGui::GetStyle().ItemSpacing.x + radioWidth("Friends"));
    if (ImGui::RadioButton("Everyone", !m_friendsBoards)) m_friendsBoards = false;
    ImGui::SameLine();
    if (ImGui::RadioButton("Friends", m_friendsBoards)) m_friendsBoards = true;
    // Two boards side by side when there is room.
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const int columns = ImGui::GetContentRegionAvail().x > px(700.0f) && m_boards.size() > 1 ? 2 : 1;
    const float width = (ImGui::GetContentRegionAvail().x - spacing * static_cast<float>(columns - 1)) / static_cast<float>(columns);
    for (std::size_t i = 0; i < m_boards.size(); ++i) {
        if (i % static_cast<std::size_t>(columns) != 0) ImGui::SameLine();
        ImGui::PushID(static_cast<int>(i));
        ImGui::BeginChild("##board", {width, 0.0f}, ImGuiChildFlags_AutoResizeY);
        drawLeaderboard(m_boards[i]);
        ImGui::EndChild();
        ImGui::PopID();
    }
}

void Launcher::drawServers() {
    heading("Servers", 21.0f);
    alignRightWrap({"Refresh"});
    if (ImGui::Button("Refresh##servers")) refreshServers();
    if (!m_serversLoaded) {
        mutedText("Loading...");
    } else if (m_servers.empty()) {
        mutedText("No servers are running. Play starts one.");
    }
    for (const auto& server : m_servers) {
        ImGui::PushID(server.number);
        ImGui::AlignTextToFramePadding();
        ImGui::Text("Server %d", server.number);
        ImGui::SameLine(px(110.0f));
        ImGui::TextDisabled("%d/%d players", server.players, server.maxPlayers);
        if (!server.friends.empty()) {
            std::string names;
            for (const auto& f : server.friends) names += (names.empty() ? "" : ", ") + f.username;
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, kPlaying);
            ImGui::TextUnformatted(names.c_str());
            ImGui::PopStyleColor();
        }
        const char* action = server.you ? "You are here" : server.full ? "Full" : "Join";
        alignRightWrap({action});
        ImGui::BeginDisabled(server.you || server.full);
        if (ImGui::Button(action) && tapped() && m_game) joinServer(m_game->id, server.number, m_game->title);
        ImGui::EndDisabled();
        ImGui::PopID();
    }
    ImGui::Dummy({0.0f, px(8.0f)});
}

void Launcher::drawLeaderboard(const online::LeaderboardView& board) {
    ImGui::SeparatorText(board.title.c_str());
    const auto& rows = m_friendsBoards ? board.friends : board.top;
    if (rows.empty()) {
        mutedText(m_friendsBoards ? "None of your friends has a score yet." : "No scores yet: be the first!");
        return;
    }
    const std::string me = m_me ? m_me->username : std::string();
    const float size = ImGui::GetTextLineHeight() * 1.3f;
    if (!ImGui::BeginTable("##rows", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_PadOuterX)) return;
    ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("0000").x);
    ImGui::TableSetupColumn("Player", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Score", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("00:00.00").x * 1.3f);
    const auto row = [&](const online::LeaderboardEntry& e) {
        const bool mine = e.username == me;
        ImGui::TableNextRow();
        if (mine) ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%d", e.rank);
        ImGui::TableNextColumn();
        avatar(e.avatar, size);
        ImGui::SameLine();
        ImGui::TextUnformatted(e.username.c_str());
        ImGui::TableNextColumn();
        const std::string score = scoreText(e.value, board.format);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(score.c_str()).x);
        ImGui::TextUnformatted(score.c_str());
        if (mine) ImGui::PopStyleColor();
    };
    bool shownMe = false;
    for (const auto& e : rows) {
        row(e);
        shownMe = shownMe || e.username == me;
    }
    if (!m_friendsBoards && !shownMe && board.you) row(*board.you);
    ImGui::EndTable();
    if (board.order == "lowest") mutedText("Lowest is best.");
}

// --- Friends ---------------------------------------------------------------------------------------------------

void Launcher::drawPersonMenu(const std::string& name, bool isFriend) {
    if (ImGui::Button("...") || m_openPersonMenu == name) ImGui::OpenPopup("##person");
    if (m_openPersonMenu == name) m_openPersonMenu.clear();
    // The menu opens beside its button (below it, or above it in the lower half of
    // the screen), not where the finger was: clear of the notch and the home bar.
    const Rect safe = m_window->safeWindowArea();
    const bool lower = ImGui::GetItemRectMax().y > ImGui::GetMainViewport()->Pos.y + safe.y + safe.h * 0.5f;
    ImGui::SetNextWindowPos({ImGui::GetItemRectMax().x, lower ? ImGui::GetItemRectMin().y : ImGui::GetItemRectMax().y},
                            ImGuiCond_Appearing, {1.0f, lower ? 1.0f : 0.0f});
    if (!ImGui::BeginPopup("##person")) return;
    if (isFriend && menuItem("Remove from friends")) {
        run([name](online::PlatformClient& c) -> Apply {
            if (auto removed = c.removeFriend(name); !removed) return [m = removed.error().message](Launcher& l) { l.fail(m); };
            return [name](Launcher& l) {
                l.notice(std::format("{} is no longer your friend", name));
                l.refreshSocial();
            };
        });
    }
    if (menuItem("Block")) {
        run([name](online::PlatformClient& c) -> Apply {
            if (auto blocked = c.block(name); !blocked) return [m = blocked.error().message](Launcher& l) { l.fail(m); };
            return [name](Launcher& l) {
                l.notice(std::format("You blocked {}: you will not meet in games. Unblock them on your page.", name));
                l.refreshSocial();
            };
        });
    }
    if (menuItem("Report...")) {
        m_reportName = name;
        m_reportReason.clear();
    }
    ImGui::EndPopup();
}

void Launcher::drawReportPopup() {
    if (m_reportName.empty()) return;
    if (!ImGui::IsPopupOpen("Report")) ImGui::OpenPopup("Report");
    centreInSafeArea(px(460.0f));
    if (!ImGui::BeginPopupModal("Report", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoTitleBar)) return;
    ImGui::TextWrapped("Report %s to the moderators", m_reportName.c_str());
    mutedText("What did they do? A moderator reads every report.");
    ImGui::InputTextMultiline("##reason", &m_reportReason, {-FLT_MIN, px(90.0f)});
    field(Field::Text);
    limitUtf8(m_reportReason, online::kMaxReportLength);
    ImGui::BeginDisabled(trim(m_reportReason).empty());
    if (accentButton("Send")) {
        const std::string name = m_reportName;
        const std::string reason = trim(m_reportReason);
        run([name, reason](online::PlatformClient& c) -> Apply {
            if (auto sent = c.reportUser(name, reason); !sent) return [m = sent.error().message](Launcher& l) { l.fail(m); };
            return [](Launcher& l) { l.notice("Thank you: a moderator will look at it"); };
        });
        m_reportName.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        m_reportName.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void Launcher::drawFriends() {
    beginColumn("##friends", px(620.0f));
    const float size = ImGui::GetFrameHeight();
    drawInvitations();

    heading("Add a friend", 21.0f);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - buttonWidth("Send a request") - ImGui::GetStyle().ItemSpacing.x);
    if (ImGui::InputTextWithHint("##add", "Their name", &m_addFriend, ImGuiInputTextFlags_EnterReturnsTrue) &&
        !trim(m_addFriend).empty()) {
        requestFriend(trim(m_addFriend));
    }
    if (ImGui::IsItemEdited()) m_searchAt = nowSeconds();
    field(Field::Username);
    ImGui::SameLine();
    ImGui::BeginDisabled(trim(m_addFriend).empty());
    if (ImGui::Button("Send a request")) requestFriend(trim(m_addFriend));
    ImGui::EndDisabled();
    for (const auto& p : m_suggestions) {
        if (p.username == m_me->username || p.username == trim(m_addFriend)) continue;
        ImGui::PushID(p.username.c_str());
        avatar(p.avatar, size * 0.8f);
        ImGui::SameLine();
        // As tall as a button: fingers pick from this list.
        if (ImGui::Selectable(p.username.c_str(), false, ImGuiSelectableFlags_None, {0.0f, m_touch ? size : 0.0f})) {
            m_addFriend = p.username;
            m_searched = m_addFriend;
            m_suggestions.clear();
            ImGui::PopID();
            break;
        }
        ImGui::PopID();
    }

    if (!m_social.incoming.empty()) {
        ImGui::Dummy({0.0f, px(6.0f)});
        heading("Want to be your friend", 21.0f);
        for (const auto& r : m_social.incoming) {
            ImGui::PushID(r.username.c_str());
            avatar(r.avatar, size);
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(r.username.c_str());
            alignRightWrap({"Accept", "Decline", "..."});
            const std::string name = r.username;
            if (accentButton("Accept")) {
                run([name](online::PlatformClient& c) -> Apply {
                    if (auto ok = c.acceptFriend(name); !ok) return [m = ok.error().message](Launcher& l) { l.fail(m); };
                    return [name](Launcher& l) {
                        l.notice(std::format("You and {} are friends now", name));
                        l.refreshSocial();
                    };
                });
            }
            ImGui::SameLine();
            if (ImGui::Button("Decline")) {
                run([name](online::PlatformClient& c) -> Apply {
                    (void)c.removeFriendRequest(name);
                    return [](Launcher& l) { l.refreshSocial(); };
                });
            }
            ImGui::SameLine();
            drawPersonMenu(name, false);
            ImGui::PopID();
        }
    }

    ImGui::Dummy({0.0f, px(6.0f)});
    heading(m_social.friends.empty() ? "Friends" : std::format("Friends ({})", m_social.friends.size()).c_str(), 21.0f);
    if (m_social.friends.empty()) mutedText("Add friends by their name to see when they play and join them.");
    for (const auto& f : m_social.friends) {
        ImGui::PushID(f.username.c_str());
        avatar(f.avatar, size * 1.4f);
        ImGui::SameLine();
        ImGui::BeginGroup();
        ImGui::TextUnformatted(f.username.c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, presenceColor(f.presence));
        ImGui::TextUnformatted(presenceText(f.presence).c_str());
        ImGui::PopStyleColor();
        ImGui::EndGroup();
        const std::string name = f.username;
        if (f.presence.joinable) {
            alignRightWrap({"Join", "..."});
            if (accentButton("Join")) joinFriend(name, f.presence.gameTitle);
        } else if (f.presence.state == "playing" && f.presence.gameId != 0) {
            alignRightWrap({"See the game", "..."});
            if (ImGui::Button("See the game")) openGame(f.presence.gameId);
        } else {
            alignRightWrap({"..."});
        }
        ImGui::SameLine();
        drawPersonMenu(name, true);
        ImGui::PopID();
    }

    if (!m_social.outgoing.empty()) {
        ImGui::Dummy({0.0f, px(6.0f)});
        heading("Waiting for an answer", 21.0f);
        for (const auto& r : m_social.outgoing) {
            ImGui::PushID(r.username.c_str());
            avatar(r.avatar, size);
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(r.username.c_str());
            alignRightWrap({"Take back"});
            const std::string name = r.username;
            if (ImGui::Button("Take back")) {
                run([name](online::PlatformClient& c) -> Apply {
                    (void)c.removeFriendRequest(name);
                    return [](Launcher& l) { l.refreshSocial(); };
                });
            }
            ImGui::PopID();
        }
    }
    endColumn();
}

// --- You -------------------------------------------------------------------------------------------------------

// "by" on a game: its group when it has one (ADR 0078), else its owner.
std::string Launcher::byName(const online::GameInfo& game) {
    return game.groupId != 0 && !game.groupName.empty() ? game.groupName : game.ownerName;
}

// Your groups (docs/launcher.md#your-groups): made and run on the website;
// here you see them, your role and which one your page shows.
void Launcher::drawGroups() {
    ImGui::SeparatorText("Your groups");
    if (m_groups.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        mutedText("None yet. Groups are made and joined on the website (Groups).");
        ImGui::PopTextWrapPos();
        return;
    }
    for (const auto& g : m_groups) {
        ImGui::PushID(static_cast<int>(g.id));
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(g.main ? (g.name + "  (your main group)").c_str() : g.name.c_str());
        mutedText(std::format("{} · {}{}", g.role.empty() ? std::string("Member") : g.role,
                              countText(g.members, "member", "members"),
                              g.mayMakeGames ? " · you make its games" : ""));
        ImGui::PopTextWrapPos();
        ImGui::PopID();
    }
}

void Launcher::drawYou() {
    beginColumn("##you", px(560.0f));
    if (!m_profile) {
        mutedText("Loading...");
        endColumn();
        return;
    }
    const online::Profile& p = *m_profile;
    avatar(m_avatar, px(72.0f));
    ImGui::SameLine();
    ImGui::BeginGroup();
    heading(p.user.username.c_str(), 26.0f);
    mutedText(std::format("Joined {} · {}", dateText(p.user.created), countText(p.friends, "friend", "friends")));
    ImGui::EndGroup();

    ImGui::SeparatorText("Portrait");
    const float cell = px(40.0f);
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float framed = cell + px(4.0f) * 2.0f;
    const int perRow = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + spacing) / (framed + spacing)));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {px(4.0f), px(4.0f)});
    for (int i = 0; i < online::kAvatarCount; ++i) {
        if (i % perRow != 0) ImGui::SameLine();
        ImGui::PushID(i);
        const bool selected = i == m_avatar;
        if (selected) ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
        const float u = static_cast<float>(i % 4) / 4.0f;
        const float v = static_cast<float>(i / 4) / 4.0f;
        pixelSampling(true);
        const bool pressed = m_avatars != 0 && ImGui::ImageButton("##a", textureRef(*m_window, m_avatars), {cell, cell},
                                                                  {u, v}, {u + 0.25f, v + 0.25f});
        pixelSampling(false);
        if (pressed && tapped()) {
            m_avatar = i;
        }
        if (selected) ImGui::PopStyleColor();
        ImGui::PopID();
    }
    ImGui::PopStyleVar();

    ImGui::SeparatorText("About you");
    ImGui::InputTextMultiline("##bio", &m_bio, {-FLT_MIN, px(80.0f)});
    field(Field::Text);
    limitUtf8(m_bio, online::kMaxBioLength);
    mutedText(std::format("{} / {}", m_bio.size(), online::kMaxBioLength));

    ImGui::SeparatorText("Who can join you in games");
    ImGui::RadioButton("Friends", &m_joinPolicy, 0);
    ImGui::RadioButton("Only friends I invite", &m_joinPolicy, 1);
    const bool changed = m_bio != p.bio || m_avatar != p.avatar ||
                         m_joinPolicy != (p.joinPolicy == online::JoinPolicy::Nobody ? 1 : 0);
    ImGui::BeginDisabled(!changed);
    if (accentButton("Save")) saveProfile();
    ImGui::EndDisabled();

    drawGroups();

    ImGui::SeparatorText("Blocked");
    if (m_blocked.empty()) mutedText("Nobody. Blocked players cannot add you, invite you or play in the same game as you.");
    for (const auto& b : m_blocked) {
        ImGui::PushID(b.username.c_str());
        avatar(b.avatar, ImGui::GetFrameHeight());
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(b.username.c_str());
        alignRightWrap({"Unblock"});
        if (ImGui::Button("Unblock")) {
            const std::string name = b.username;
            run([name](online::PlatformClient& c) -> Apply {
                if (auto ok = c.unblock(name); !ok) return [m = ok.error().message](Launcher& l) { l.fail(m); };
                return [name](Launcher& l) {
                    l.notice(std::format("{} is no longer blocked", name));
                    l.refreshProfile();
                };
            });
        }
        ImGui::PopID();
    }

    drawAccount();
    ImGui::Dummy({0.0f, px(10.0f)});
    drawLocalGames();
    endColumn();
    // --open account: the page scrolls to the account settings once they are there.
    // (Again for a few frames: the page knows its new height a frame late.)
    if (m_scrollToAccount > 0 && m_accountTop >= 0.0f) {
        ImGui::SetScrollFromPosY(m_accountTop - ImGui::GetWindowPos().y - px(8.0f), 0.0f);
        --m_scrollToAccount;
    }
}

void Launcher::drawAccount() {
    m_accountTop = m_account ? ImGui::GetCursorScreenPos().y : -1.0f;
    ImGui::SeparatorText("Email address");
    if (!m_account) {
        mutedText("Loading...");
    } else {
        const online::AccountSettings& a = *m_account;
        if (a.email.empty()) {
            mutedText("No email address. With a confirmed one you can reset a forgotten password.");
        } else {
            ImGui::PushStyleColor(ImGuiCol_Text, a.emailVerified ? kGood : kAccent);
            ImGui::TextWrapped("%s", std::format("{} · {}", a.email, a.emailVerified ? "confirmed"
                                                                                      : "not confirmed yet: open the link sent there")
                                         .c_str());
            ImGui::PopStyleColor();
        }
        if (a.emailRequiredToPublish && !a.emailVerified) mutedText("Publishing games on this platform needs a confirmed address.");
        if (!a.mail) {
            mutedText("This platform does not send email, so addresses and password resets are not available here.");
        } else {
            if (!a.email.empty() && !a.emailVerified && ImGui::Button("Send the link again")) {
                run([](online::PlatformClient& c) -> Apply {
                    if (auto sent = c.resendVerification(); !sent) return [m = sent.error().message](Launcher& l) { l.fail(m); };
                    return [](Launcher& l) { l.notice("The link is sent again"); };
                });
            }
            ImGui::TextUnformatted("Email address");
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##email", "you@example.com", &m_email);
            field(Field::Email);
            limitUtf8(m_email, 254);
            ImGui::TextUnformatted("Your password");
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputText("##email-password", &m_emailPassword, ImGuiInputTextFlags_Password);
            field(Field::Password);
            ImGui::BeginDisabled(trim(m_email) == a.email || m_emailPassword.empty());
            if (accentButton("Save the address")) saveEmail();
            ImGui::EndDisabled();
        }
    }

    ImGui::SeparatorText("Password");
    ImGui::TextUnformatted("Current password");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##current-password", &m_currentPassword, ImGuiInputTextFlags_Password);
    field(Field::Password);
    ImGui::TextUnformatted("New password");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##new-password", &m_newPassword, ImGuiInputTextFlags_Password);
    field(Field::Password);
    ImGui::BeginDisabled(m_currentPassword.empty() || m_newPassword.empty());
    if (accentButton("Change the password")) changePassword();
    ImGui::EndDisabled();
    mutedText("You stay logged in here; everywhere else you are logged out.");

    ImGui::SeparatorText("Account");
    mutedText(std::format("Logged in to {}", m_platformUrl));
    if (ImGui::Button("Log out")) logOut();
    ImGui::Dummy({0.0f, px(6.0f)});
    mutedText(std::format("Download everything the platform keeps about you from your page in a browser: {}/play#you",
                          m_platformUrl));
    ImGui::PushStyleColor(ImGuiCol_Text, kErrorColor);
    if (ImGui::Button("Delete your account...")) {
        m_deleting = true;
        m_deletePassword.clear();
    }
    ImGui::PopStyleColor();
}

void Launcher::drawDeletePopup() {
    if (!m_deleting) return;
    if (!ImGui::IsPopupOpen("Delete")) ImGui::OpenPopup("Delete");
    centreInSafeArea(px(460.0f));
    if (!ImGui::BeginPopupModal("Delete", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoTitleBar)) return;
    heading("Delete your account?", 20.0f);
    mutedText("Your games, friends, scores and saved progress go for good. Nobody can undo this.");
    ImGui::TextUnformatted("Your password");
    ImGui::SetNextItemWidth(-FLT_MIN);
    const bool enter = ImGui::InputText("##delete-password", &m_deletePassword,
                                        ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
    field(Field::Password);
    ImGui::BeginDisabled(m_deletePassword.empty());
    ImGui::PushStyleColor(ImGuiCol_Button, kErrorColor);
    ImGui::PushStyleColor(ImGuiCol_Text, rgb(34, 12, 10));
    if (ImGui::Button("Delete for good") || (enter && !m_deletePassword.empty())) {
        deleteAccount();
        ImGui::CloseCurrentPopup();
    }
    ImGui::PopStyleColor(2);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::GetContentRegionAvail().x < buttonWidth("Keep my account")) ImGui::NewLine(); // narrow phones
    if (ImGui::Button("Keep my account")) {
        m_deleting = false;
        m_deletePassword.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace px::player
