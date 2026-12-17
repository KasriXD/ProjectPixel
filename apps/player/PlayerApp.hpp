#pragma once

#include "PlayerSettings.hpp"
#include "px/audio/GameAudio.hpp"
#include "px/audio/Mixer.hpp"
#include "px/core/FileSystem.hpp"
#include "px/core/Result.hpp"
#include "px/core/Time.hpp"
#include "px/net/GameClient.hpp"
#include "px/net/GameServer.hpp"
#include "px/platform_sdl/SdlAudio.hpp"
#include "px/platform_sdl/SdlPlatform.hpp"
#include "px/project/Project.hpp"
#include "px/render/AvatarTextures.hpp"
#include "px/render/Camera2D.hpp"
#include "px/render/FrameRecorder.hpp"
#include "px/render/Particles.hpp"
#include "px/render/Presentation.hpp"
#include "px/render/ScaledRenderer.hpp"
#include "px/render/SceneRenderer.hpp"
#include "px/render/ShapeTextures.hpp"
#include "px/render/Text.hpp"
#include "px/render/TextureCache.hpp"
#include "px/runtime/GameLoader.hpp"
#include "px/runtime/GameSession.hpp"
#include "px/runtime/InputScript.hpp"
#include "px/runtime/TextTyping.hpp"
#include "px/runtime/TickBlend.hpp"
#include "px/runtime/TouchControls.hpp"
#include "px/scene/Scene.hpp"

#include <atomic>
#include <filesystem>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

union SDL_Event;

namespace px::player {

struct PlayerOptions {
    std::filesystem::path projectDir;
    int frames = 0;                        // > 0: exit after this many frames (deterministic: 1 tick/frame)
    std::filesystem::path screenshotPath;  // saved after the last frame when frames > 0
    std::filesystem::path inputScriptPath; // play scripted input instead of the keyboard
    // Scripted runs (an input script): how to answer the game's questions about buying
    // (docs/store.md). Without a script, the player answers.
    bool answerPurchasesYes = false;
    // --say TEXT: say this in the chat once the game is going (docs/chat.md).
    std::string say;
    bool debugOverlay = false;
    int windowScale = 0;                   // 0: use the project's setting
    bool verbose = false;
    // Multiplayer (docs/multiplayer.md).
    std::string connectAddress;            // join this server ("host" or "host:port")
    bool host = false;                     // run a server in this window and join it
    int port = 0;                          // with --host: UDP port (0: the default)
    std::string playerName;                // shown to the other players
    std::string avatar;                    // --avatar LOOK (else the one saved when logging in; docs/avatars.md)
    std::optional<Vec2i> windowPosition;   // --window-pos X,Y (Studio tiles multiplayer test windows)
    std::optional<Vec2i> windowSize;       // --window-size WxH: a phone's shape on a computer
    std::optional<platform::SafeInsets> safeArea; // --safe-area L,T,R,B: a notch and a home bar
    std::string device;                    // --device NAME: a phone or tablet's screen (render::deviceScreens)
    std::string held;                      // --held upright|sideways: how the launcher's --device is held
    bool checkLayout = false;              // --check-layout: the launcher's test run checks sizes and edges
    // The platform (docs/platform.md#playing): join a published game.
    std::string platformUrl;               // --platform URL
    long long playGame = 0;                // --play ID
    std::string user;                      // --user NAME (else the login saved by Studio or the player)
    std::string password;                  // --password TEXT
    bool registerAccount = false;          // --register: create the account first
    bool touch = false;                    // --touch: show touch controls; the mouse acts as a finger
    bool testTools = false;                // --test-tools (Studio's multiplayer test): F4 away, F6 lose the connection
    bool performance = false;              // --performance: a performance line every 5 s (docs/performance.md)
    bool effectsOnLastFrame =
        false; // --effects-on-last-frame: with --frames, effects and normal shading on the last only
    int batteryLevel = -1;                 // --battery-level N: as if on the battery with N% left (tests)
    std::optional<platform::RendererChoice> renderer; // --renderer auto|gpu|classic (else the setting)
    std::string renderDriver;                         // --render-driver NAME: SDL's classic renderer by name
    std::optional<project::Movement> movement;        // --movement pixel|smooth (else the game's setting)
    std::string packagePath;               // --package FILE: play a game package (the browser page uses it)
    std::string token;                     // --token TEXT: connect token for --connect (from a ticket)
    std::string serverKey;                 // --server-key KEY: the identity the server must prove (from a ticket)
    // Started from the launcher: leaving the game returns to it. With a
    // platform login, the menu can invite friends (platformUrl + platformToken).
    bool fromLauncher = false;
    std::string platformToken;
    std::string gameTitle;                 // as the platform lists it (window title)
    bool launcher = false;                 // --launcher: open the launcher (also: no game given)
    std::string open;                      // --open game:ID|friends|you: the launcher's first page (tests)
    std::vector<std::string> invite;       // --invite NAME: invite these friends once in a platform game
};

// Whether these options start the launcher rather than a game: nothing to
// play was given (no project, package, server, platform game or --frames).
[[nodiscard]] bool wantsLauncher(const PlayerOptions& options);

// The renderer asked for: --renderer, else the player's setting (docs/gpu-renderer.md).
[[nodiscard]] platform::RendererChoice rendererFor(const PlayerOptions& options, const PlayerSettings& settings);
// The GPU renderer's start file in the player's settings folder (none with
// --renderer, or without a settings folder: tests).
[[nodiscard]] std::filesystem::path gpuStartFile(const PlayerOptions& options, const std::filesystem::path& settingsFolder);

// --window-size, --safe-area and --device (a phone's screen on a computer)
// applied to a window held this way; logs the device shown.
void applyScreenOptions(platform::WindowSettings& window, const PlayerOptions& options, bool sideways,
                        std::string_view what);

// Games that come with this player and play without a platform: the
// bundled examples (desktop), or the game in the app (phones and tablets).
struct DeviceGame {
    std::string title;
    std::string gameType;
    std::filesystem::path projectDir; // or
    std::string packagePath;
};
[[nodiscard]] std::vector<DeviceGame> gamesOnThisDevice();

// Parses command-line arguments. Returns nullopt and sets `error` on failure.
[[nodiscard]] std::optional<PlayerOptions> parsePlayerArgs(int argc, char** argv, std::string& error);
[[nodiscard]] const char* playerUsage();

// The client application: owns the window, the running game session and the
// presentation (HUD, debug overlay). Driven by SDL's main callbacks.
class PlayerApp {
public:
    enum class Status { Continue, Success, Failure };

    // `window`: an open window to play in (the launcher's); taken only on success.
    [[nodiscard]] static Result<std::unique_ptr<PlayerApp>> create(
        PlayerOptions options, std::unique_ptr<platform::SdlPlatform>* window = nullptr);

    [[nodiscard]] Status iterate();
    [[nodiscard]] Status handleEvent(const SDL_Event& event);
    // Ends the game and gives the window back (to the launcher).
    [[nodiscard]] std::unique_ptr<platform::SdlPlatform> releaseWindow();
    // Why the game ended, for the launcher ("Disconnected: ..."), or empty.
    [[nodiscard]] std::string endMessage() const;

private:
    PlayerApp(PlayerOptions options, std::filesystem::path projectDir);

    // What the HUD shows, from a local session or from the server.
    struct HudState {
        std::string objective;
        bool levelComplete = false;
        std::string completionMessage;
        int scriptErrors = 0;
        std::string lastScriptError;
        int restartTicks = -1;
    };

    [[nodiscard]] px::Status restart();
    [[nodiscard]] px::Status startNetwork();
    // Logs in, asks the platform for a seat, downloads the game. Fills
    // m_files and the ticket fields.
    [[nodiscard]] px::Status preparePlatformGame();
    void reload();
    [[nodiscard]] runtime::InputFrame nextInput();
    void runTick();
    void drawFrame();
    void drawHud();
    void drawNameTags(const render::Camera2D& camera);
    void drawConnectionStatus();
    // Staying connected (docs/multiplayer.md#staying-connected): the app going
    // to the background and coming back, a server that stops answering, and
    // reconnecting to the kept place.
    void processLifecycle(double now);
    void updateReconnect(double now);
    void startReconnectAttempt(double now);
    [[nodiscard]] bool platformConnection() const;
    void drawDebugInfo();
    void drawTouchControls();
    // Changing where the touch controls are (docs/input-devices.md#your-layout),
    // kept per game in the preferences folder (PlayerTouchLayout.cpp).
    void loadTouchLayout(const std::filesystem::path& prefs);
    void saveTouchLayout();
    void startLayoutEdit();
    void finishLayoutEdit();
    void handleLayoutEdit();
    void drawLayoutEdit();
    struct LayoutTool {
        std::string label;
        Rect area;
        bool enabled = true;
    };
    [[nodiscard]] std::vector<LayoutTool> layoutTools() const;
    void moveControl(const std::string& id, Vec2 centre);
    void resizeControl(const std::string& id, float mm);
    [[nodiscard]] float controlMm(const std::string& id) const;
    [[nodiscard]] bool canEditLayout() const;
    // Touch controls laid out for the screen (again when its density or the settings change).
    void layoutTouchControls();
    // Gamepads coming and going, and vibrations the game asked for.
    void collectDevices(double now);
    void vibrate(float strength, float seconds);
    void showNotice(const std::string& text, double seconds = 4.0);
    void drawMenu();
    void drawInviteMenu();
    // The store (docs/store.md): questions about buying, drawn by the player (not the game).
    void collectStore(double now);
    void handleStoreInput();
    void answerStore(bool yes);
    void drawStore();
    [[nodiscard]] std::pair<Rect, Rect> storeButtons() const; // BUY, NOT NOW

    // --- Chat (docs/chat.md; PlayerChat.cpp) ---
    [[nodiscard]] bool chatAllowed() const;            // the game's chat is not off
    [[nodiscard]] bool freeChat() const;               // anything may be typed
    void openChat(bool phrases);
    void closeChat();
    void collectChat(double now);
    // The chat's clock (how long a line shows): the wall clock, or 60 frames
    // a second in test runs (--frames), so their pictures do not depend on
    // how fast the computer is.
    [[nodiscard]] double chatClock() const {
        return m_deterministic ? m_frame / 60.0 : m_platform->secondsSinceStart();
    }
    void addChatLine(runtime::ChatLine line, double now);
    void chatNote(std::string text, double now);
    void handleChatInput(double now);
    bool handleChatKey(int scancode); // an SDL_Scancode; true when the chat took it
    void submitChat(const std::string& text, double now);
    void runChatCommand(const std::string& text, double now);
    [[nodiscard]] std::optional<runtime::PlayerId> playerNamed(std::string_view name) const;
    void drawChat();
    [[nodiscard]] Rect chatButton() const;
    [[nodiscard]] Rect chatInputBox() const;
    // Typing on a phone: the box goes to the top of the screen (the keyboard
    // covers the bottom), with a Send button (docs/chat.md#on-phones).
    [[nodiscard]] bool chatOnTop() const;
    [[nodiscard]] Rect chatSendButton() const;
    void handleMenuInput();
    void menuMove(int delta);
    void menuChange(int delta); // left/right or activate (0)
    enum class MenuItem {
        Resume,
        Volume,
        Music,
        Effects,
        Vsync,
        FrameLimit,
        BatterySaver,
        Scaling,
        TextSize,
        ScreenShake,
        ScreenEffects,
        ShowFps,
        Renderer,
        Touch,
        Stick,
        ControlSize,
        Vibration,
        EditLayout,
        Invite,
        Quit
    };
    [[nodiscard]] int menuShownRows() const; // rows that fit on the screen (the menu scrolls)
    [[nodiscard]] int firstMenuRow() const;
    [[nodiscard]] std::vector<MenuItem> menuItems() const;
    // How strongly games' camera shakes are shown (the Screen shake setting).
    [[nodiscard]] float shakeFactor() const;
    [[nodiscard]] std::string rendererMenuText() const;
    [[nodiscard]] int menuRows() const;   // rows shown now (the menu or the friends to invite)
    [[nodiscard]] int firstInvite() const; // the first friend shown (the list scrolls)
    // Invitations (docs/social.md#invitations): platform games with a login.
    [[nodiscard]] bool canInvite() const;
    void openInvites();
    void invite(const std::string& name);
    void updateInvites();
    void applySettings();
    // Sound and fonts follow the loaded game (made again on reload).
    void makeGameMedia();
    void applyVolumes();
    void playSounds();
    [[nodiscard]] bool touchVisible() const;
    [[nodiscard]] bool networked() const { return m_net != nullptr; }
    [[nodiscard]] scene::Scene& currentScene();
    [[nodiscard]] HudState hudState() const;
    [[nodiscard]] double gameSeconds() const;
    // The game's time the picture shows, for texts typing out (online: the
    // server's ticks shown; nothing before the first).
    [[nodiscard]] std::optional<double> pictureGameTime() const;
    // Smooth movement (docs/smooth-movement.md): --movement, else the game's setting.
    [[nodiscard]] bool smoothMovement() const;
    void saveScreenshot(const std::filesystem::path& path);

    PlayerOptions m_options;
    std::unique_ptr<IFileSystem> m_files; // the project folder, or a downloaded package
    std::string m_ticketToken;
    std::string m_ticketServerKey;            // platform: connect token for the game server
    std::string m_ticketAddress;          // platform: "host:port" of the game server
    std::string m_platformName;           // platform: the account name
    runtime::LoadedGame m_game; // manifest, start scene and compiled scripts
    std::string m_loadError;    // shown on screen when F5 reload fails
    std::unique_ptr<runtime::GameSession> m_session; // playing alone
    std::unique_ptr<net::GameServer> m_hostServer;   // --host
    std::unique_ptr<net::GameClient> m_net;          // multiplayer
    runtime::ActionSet m_actions;
    std::unique_ptr<platform::SdlPlatform> m_platform;
    std::unique_ptr<render::TextureCache> m_textures;
    std::unique_ptr<render::FontCache> m_fonts;      // uses m_textures
    std::unique_ptr<render::AvatarTextures> m_avatars; // players' avatars (docs/avatars.md)
    render::ParticleSystem m_particles; // ParticleEmitter particles (only drawn)
    double m_effectsDt = 0.0;          // seconds the effects move this frame (0 while paused)
    double m_effectsTime = 0.0;        // for flickering lights
    // Game UI buttons (docs/game-ui.md): the actions held through them, from fingers and the mouse.
    [[nodiscard]] std::uint32_t buttonActions(const std::vector<Vec2>& points);
    [[nodiscard]] render::SceneRenderOptions uiOptions();
    [[nodiscard]] std::string avatarLook() const;
    [[nodiscard]] runtime::SessionOptions sessionOptions() const;
    std::unique_ptr<audio::Mixer> m_mixer;
    std::unique_ptr<platform::SdlAudio> m_audioDevice; // plays m_mixer (nullptr: no sound)
    std::unique_ptr<audio::SoundLibrary> m_sounds;
    std::unique_ptr<audio::GameAudio> m_gameAudio;   // uses m_mixer and m_sounds
    runtime::KeyBindings m_bindings;
    std::optional<runtime::InputScript> m_script;
    std::optional<runtime::InputScriptPlayer> m_scriptPlayer;
    FixedStepClock m_clock{1.0 / 60.0};
    // Smooth movement: pictures drawn between ticks (playing alone; online the
    // client blends its own character, net::GameClient::updateView).
    runtime::TickBlend m_tickBlend;
    runtime::TypingSounds m_typingSounds; // texts typing out (docs/text.md#typing-out)
    bool m_typingLogged = false;
    float m_tickProgress = 1.0f; // how far from the last tick to the next the picture is (1: at the last)
    std::uint32_t m_previousHeld = 0;
    double m_lastTime = 0.0;
    double m_fpsTimer = 0.0;
    int m_fpsFrames = 0;
    double m_fps = 0.0;
    int m_frame = 0;
    int m_netTicks = 0;              // ticks played online (with --frames, online runs count these)
    std::size_t m_netMostPlayers = 0;
    bool m_netLevelComplete = false; // as last received
    bool m_netCompletedOnce = false;
    int m_netStatus = -1;            // last logged net::GameClient::Status
    int m_screenshotCounter = 0;
    std::filesystem::path m_pendingScreenshot;
    bool m_showDebug = false;
    bool m_deterministic = false;
    std::string m_connectTarget; // "host:port", for the connection screen
    // Lifecycle events can arrive on another thread (Android's): they only set
    // these bits, handled on the game's thread. 1: went to the background, 2: came back.
    std::atomic<int> m_lifecycle{0};
    bool m_inBackground = false;
    bool m_testAway = false; // F4 with --test-tools
    double m_backgroundSince = 0.0;
    struct Reconnect {
        bool active = false;   // the connection was lost; trying to get back
        bool gaveUp = false;   // tried for long enough
        double since = 0.0;
        double nextAt = 0.0;
        int attempts = 0;
        std::string why;
        struct Ticket {
            std::string address;
            std::string token;
            std::string serverKey;
        };
        std::future<Result<Ticket>> ticket; // platform: a fresh ticket back to the same server
    };
    Reconnect m_reconnect;
    PlayerSettings m_settings;
    std::filesystem::path m_settingsFile;
    platform::RendererChoice m_rendererAtStart = platform::RendererChoice::Automatic; // what the window was made with
    runtime::TouchControls m_touch;
    float m_touchDensity = -1.0f;  // virtual pixels per mm the controls were laid out for
    std::uint32_t m_touchHeld = 0; // for drawing pressed buttons
    // Declared before what draws on it (destroyed after).
    std::unique_ptr<render::FrameRecorder> m_recorder;
    std::unique_ptr<render::ShapeTextures> m_shapes; // circles for the touch controls
    // Frames are recorded, and drawn on the screen only when they differ from
    // the last one shown (docs/performance.md#nothing-moves). gfx() is what
    // everything draws on; textures go straight to the window's renderer.
    [[nodiscard]] render::IRenderer2D& gfx();
    // Ends a recorded frame: shows it if it changed (or must be shown); true when shown.
    bool showFrame(double now, bool mustShow);
    // How long to wait before the next frame (the frame limit, the battery
    // saver, a skipped frame that did not wait for the screen).
    void waitForNextFrame(double frameStart);
    void updateBatterySaver(double now);
    void reportPerformance(double now, bool final);
    static constexpr double kBatterySaverRate = 30.0; // frames a second while the battery saver is on
    static constexpr int kBatteryLowPercent = 20;     // Auto: on at this much battery left, or less
    static constexpr double kIdleAfter = 2.0;         // seconds without a change before ...
    static constexpr double kIdleRate = 30.0;         // ... the loop slows to this many frames a second
    bool m_skipSame = true;      // not in the browser, which paces and keeps frames itself
    bool m_redraw = true;        // the window was uncovered, resized, back from the background...
    bool m_shownLast = false;    // the last frame was drawn on the screen
    double m_lastShown = -10.0;  // when a frame was last drawn on the screen
    double m_sameSince = 0.0;    // since when the frames have not changed
    double m_workDone = 0.0;     // when this frame's work ended (before waiting for the screen)
    FramePacer m_pacer;
    FrameLimiter m_limiter;
    FrameStats m_stats;
    double m_statsSince = 0.0;
    int m_framesShown = 0;       // in this run, for the final report
    int m_framesSkipped = 0;
    bool m_batterySaving = false;
    double m_batteryChecked = -100.0;
    std::string m_batteryLogged;
    double m_lastVibration = -1.0;
    bool m_stickLogged = false;
    bool m_tapLogged = false;
    bool m_touchPlaceLogged = false;
    int m_screenSeen = -1; // SdlPlatform::screenChanges() the touch controls were laid out for
    // The game's screen now (game pixels): the resolution, or larger with fit: expand.
    [[nodiscard]] Vec2i screenSize() const {
        return m_platform ? m_platform->screenSize() : m_game.manifest.settings.display.virtualResolution;
    }
    // The player's own text and menus (the HUD, the menu, chat, notices) are
    // laid out in UI pixels, as large as the screen needs
    // (docs/input-devices.md#text-size): ui() draws them in game pixels.
    render::ScaledRenderer& ui();
    void updateUiScale();
    [[nodiscard]] Vec2 uiSize() const { return m_uiScale.size; }
    [[nodiscard]] Vec2i uiScreen() const {
        return {static_cast<int>(std::floor(m_uiScale.size.x)), static_cast<int>(std::floor(m_uiScale.size.y))};
    }
    [[nodiscard]] float uiFactor() const { return m_uiScale.factor; }
    [[nodiscard]] Vec2 toUi(Vec2 p) const { return {p.x / m_uiScale.factor, p.y / m_uiScale.factor}; }
    // The menu's rows: taller with touch controls, so a thumb hits the right one.
    [[nodiscard]] float menuPitch() const { return touchVisible() ? 18.0f : 12.0f; }
    [[nodiscard]] float menuRowLift() const { return (menuPitch() - render::IRenderer2D::kDebugGlyphSize) * 0.5f; }
    // The game's screen items larger on phones and tablets (docs/game-ui.md#phones-and-tablets).
    void applyScreenItemScale(render::SceneRenderOptions& options) const;
    std::unique_ptr<render::ScaledRenderer> m_ui;
    render::UiScale m_uiScale;
    float m_screenItemScale = 1.0f;
    // Zoom per screen size (docs/cameras.md#phones): the world this many times
    // closer on this screen (the game's phone or tablet zoom; 1 on computers).
    float m_worldZoom = 1.0f;
    std::string m_zoomLogged;
    render::ScreenKind m_screenKind = render::ScreenKind::Computer;
    std::string m_uiLogged; // the last "Player text" line, logged when it changes
    project::TouchSettings m_touchMine;      // this player's layout for this game
    std::filesystem::path m_touchLayoutFile; // empty: not kept (runs with --frames)
    bool m_layoutEditing = false;
    std::string m_layoutSelected;            // a control's id (TouchControls::controlAt)
    struct LayoutDrag {
        std::uint64_t finger = 0;
        Vec2 grab; // from the finger to the control's centre
    };
    std::optional<LayoutDrag> m_layoutDrag;
    std::optional<std::pair<float, float>> m_layoutPinch; // fingers' distance and the size when it began
    std::vector<std::uint64_t> m_layoutSeen;
    float m_lastVibrationStrength = 0.0f;
    bool m_menuOpen = false;
    int m_menuItem = 0;
    bool m_quitRequested = false;
    TouchMode m_savedTouch = TouchMode::Auto; // --touch is for this run only, unless changed in the menu
    bool m_inviteOpen = false; // the menu shows friends to invite
    int m_inviteItem = 0;
    struct InviteFriend {
        std::string name;
        std::string state; // "PLAYING", "ONLINE", "OFFLINE"
    };
    std::vector<InviteFriend> m_inviteFriends;
    std::string m_inviteStatus;
    std::future<std::function<void(PlayerApp&)>> m_inviteJob; // a platform request
    std::vector<std::string> m_pendingInvites;                 // --invite, once playing
    struct StoreAsk {
        std::uint32_t prompt = 0;
        std::string name;
        std::string description;
        std::int64_t price = 0;
        bool consumable = false;
        bool test = false;
    };
    std::deque<StoreAsk> m_storeQueue;
    std::optional<StoreAsk> m_storeAsk; // the question shown now
    int m_storeChoice = 0;              // 0: BUY, 1: NOT NOW
    std::string m_storeNotice;          // how the last purchase ended
    double m_storeNoticeUntil = 0.0;

    // Chat (docs/chat.md).
    struct ShownChatLine {
        runtime::ChatLine line;
        double at = 0.0; // when it arrived (seconds since start)
    };
    std::deque<ShownChatLine> m_chatLines; // newest last
    bool m_chatOpen = false;
    bool m_chatPhrases = false; // the quick phrases list is open
    int m_chatPhrase = 0;
    std::string m_chatDraft;
    std::vector<runtime::PlayerId> m_muted;
    // A name clicked in the open chat: what to do about that player.
    std::optional<runtime::PlayerId> m_chatPick;
    std::string m_chatPickName;
    int m_chatPickChoice = 0; // MUTE, REPORT, CANCEL
    struct ChatNameSpot {
        Rect area;
        runtime::PlayerId player = 0;
        std::string name;
    };
    std::vector<ChatNameSpot> m_chatNameSpots; // where names were drawn this frame
    bool m_saidOnJoin = false;
};

} // namespace px::player
