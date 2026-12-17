#pragma once

#include "PlayerApp.hpp"
#include "px/net/Lan.hpp"
#include "px/online/PlatformClient.hpp"
#include "px/platform_sdl/SdlPlatform.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

union SDL_Event;
struct ImGuiContext;
struct ImGuiViewport;
struct ImGuiPlatformImeData;

// The launcher (docs/launcher.md): what px-player shows when it is started
// without a game. Log in to a platform, browse its games and their
// leaderboards, see friends and invitations, play; leaving a game comes back
// here. Games on this device (the bundled examples, or the game that comes
// with a phone app) play without a platform. Dear ImGui draws it, in the
// window the games then use.
namespace px::player {

void launcherImeData(ImGuiContext* context, ImGuiViewport* viewport, ImGuiPlatformImeData* data);

class Launcher {
public:
    enum class Status { Continue, Quit, Failed, Play };

    // `base`: the command line (platform address, login, test options).
    [[nodiscard]] static Result<std::unique_ptr<Launcher>> create(const PlayerOptions& base);
    ~Launcher();
    Launcher(const Launcher&) = delete;
    Launcher& operator=(const Launcher&) = delete;

    [[nodiscard]] Status iterate();
    [[nodiscard]] Status handleEvent(const SDL_Event& event);

    // After Status::Play: what to play, and the window to play it in.
    [[nodiscard]] PlayerOptions takeGame();
    [[nodiscard]] std::unique_ptr<platform::SdlPlatform> takeWindow();
    // The game ended (or could not start): the window comes back. `failed`:
    // `message` is an error.
    void resume(std::unique_ptr<platform::SdlPlatform> window, const std::string& message, bool failed);

private:
    explicit Launcher(PlayerOptions base);
    [[nodiscard]] px::Status initialize();

    enum class Page { Login, Games, Game, Friends, You };
    using Apply = std::function<void(Launcher&)>;
    struct Job {
        std::future<Apply> result;
        int session = 0;       // results of an earlier login are dropped
        bool blocking = false; // "Working..." and actions wait
    };
    // A request on a worker thread with a copy of the logged-in client; the
    // function it returns runs on the UI thread.
    void run(std::function<Apply(online::PlatformClient&)> work, bool blocking = true);
    void applyFinishedJobs();
    [[nodiscard]] bool busy() const;
    [[nodiscard]] online::PlatformClient client() const;
    void fail(std::string message);
    void notice(std::string message);

    // --- actions ------------------------------------------------------------------------------
    void tryLogin(bool registerAccount);
    void restoreLogin(const online::SavedLogin& saved);
    void loggedIn(const online::UserInfo& user, const std::string& token, const std::string& url, bool remember);
    void logOut();
    void openStartPage();
    void openPage(Page page);
    void openGame(std::int64_t id);
    void refreshGames();
    void refreshSocial();
    void refreshGamePage();
    void refreshProfile();
    void saveProfile();
    void searchPeople();
    void refreshAccount();
    void saveEmail();
    void changePassword();
    void requestPasswordReset();
    void deleteAccount();
    void endLogin(); // logged out here: the saved login goes too
    void requestFriend(const std::string& name);
    void play(std::int64_t gameId, const std::string& title);
    void joinFriend(const std::string& name, const std::string& title);
    void playLocal(std::size_t index);
    // Games on the network (docs/launcher.md#on-your-network): the game comes
    // from the server unless it is here already.
    void pollLan();
    void joinNetworkGame(const std::string& address, const std::string& serverKey, const std::string& title);
    void saveLanName();
    // The open game's server list (docs/launcher.md#servers).
    void refreshServers();
    void joinServer(std::int64_t gameId, int number, const std::string& title);
    [[nodiscard]] PlayerOptions gameOptions(const std::string& title);
    void requestPicture(std::int64_t gameId, const std::string& hash);
    void clearPictures();

    // --- drawing ------------------------------------------------------------------------------
    void drawFrame();
    void drawTopBar();
    void drawLogin();
    // The games on this computer; `first`: the top of the login page, in big buttons.
    void drawLocalGames(bool first = false);
    void drawNetworkGames();
    void drawServers();
    void drawInvitations();
    void drawGames();
    void drawGamePage();
    void drawLeaderboard(const online::LeaderboardView& board);
    void drawFriends();
    void drawPersonMenu(const std::string& name, bool isFriend);
    void drawYou();
    void drawGroups();
    [[nodiscard]] static std::string byName(const online::GameInfo& game);
    void drawReportPopup();
    void drawAccount();
    void drawDeletePopup();
    void drawMessages();
    void avatar(int index, float size);
    [[nodiscard]] bool gameCard(const online::GameInfo& game, float width);
    void picture(std::int64_t gameId, const std::string& hash, const std::string& label, float width);
    void touchScroll();
    void drawTabBar(float height);
    [[nodiscard]] bool narrow() const; // a phone held upright: tabs at the bottom, fewer things side by side
    [[nodiscard]] float tabBarHeight() const;
    [[nodiscard]] float messagesHeight() const;
    // On the same line if they fit, else on the next line: buttons ending at the right edge.
    void alignRightWrap(float width);
    void alignRightWrap(std::initializer_list<const char*> labels);
    [[nodiscard]] bool menuItem(const char* label); // a finger-sized item in a popup menu
    [[nodiscard]] bool linkButton(const char* label);
    [[nodiscard]] const char* deviceName() const; // "computer" or "device"
    void centreInSafeArea(float width);           // the next popup
    // The phone's keyboard suits the field typed in (docs/launcher.md#on-a-phone).
    enum class Field { None, Text, Plain, Name, Username, Password, Email };
    void field(Field kind); // after each text field: notes the one being typed in
    void keyboardFor(bool wanted);
    friend void launcherImeData(ImGuiContext*, ImGuiViewport*, ImGuiPlatformImeData*);
    void startLayoutCheck();
    [[nodiscard]] int finishLayoutCheck(); // the problems found in the last frame
    [[nodiscard]] bool tapped() const; // the last click was not the end of a drag-scroll
    [[nodiscard]] float px(float logical) const { return logical * m_scale; }

    PlayerOptions m_base;
    bool m_test = false;          // --frames: draw that many settled frames, then quit
    bool m_testGame = false;      // --open play:/local:: the game also runs --frames
    std::unique_ptr<platform::SdlPlatform> m_window;
    std::filesystem::path m_dataDir; // login and package cache
    bool m_imgui = false;
    float m_scale = 1.0f;
    float m_pointScale = 1.0f; // window units per point (a phone's points: 44 make a finger's tap)
    int m_frame = 0;
    // Test runs: the screen's size and safe area last frame, and when they last changed
    // (a frame counts once the screen has kept its shape for a second).
    std::array<float, 6> m_testShape{};
    double m_testShapeChangedAt = -1.0e9;
    int m_testShapeChanges = 0;
    double m_startedAt = 0.0;
    double m_frameStart = 0.0;
    // In the background (phones): nothing is drawn. Set from the system's thread on iOS.
    std::atomic<bool> m_inBackground{false};
    double m_lastInput = 0.0; // a touch, click, key or pad: the launcher slows down 2 s after (docs/performance.md)
    bool m_quit = false;
    bool m_dragged = false;
    int m_turnAfterFrames = 0;     // then the launcher turns either way (initialize)
    bool m_touch = false;          // fingers: buttons at least 44 points (phones, tablets, --touch)
    float m_fling = 0.0f;          // a finger-flicked page keeps scrolling (window units a second)
    float m_dragSpeed = 0.0f;
    Field m_field = Field::None;        // being typed in, this frame
    Field m_keyboardField = Field::None; // the keyboard was opened for
    bool m_focusPassword = false;  // Enter in the name moves to the password
    std::string m_openPersonMenu;  // --open person:NAME (tests)
    bool m_scrollTop = false;
    std::optional<PlayerOptions> m_launch;
    std::string m_pendingOpen; // --open, once logged in

    // Login
    std::string m_url;         // as typed
    std::string m_platformUrl; // of the current login
    std::string m_username;
    std::string m_password;
    bool m_remember = true;
    std::string m_token;
    std::optional<online::UserInfo> m_me;
    int m_session = 0;

    Page m_page = Page::Login;
    std::vector<Job> m_jobs;
    std::string m_error;
    std::string m_notice;

    // Games
    std::vector<online::GameInfo> m_games;
    std::string m_search;
    int m_sort = 0;
    bool m_gamesLoading = false;
    bool m_gamesLoaded = false;
    double m_gamesAt = -1.0e9;
    std::int64_t m_gameId = 0;
    std::optional<online::GameInfo> m_game;
    std::vector<online::LeaderboardView> m_boards;
    bool m_boardsLoaded = false;
    bool m_friendsBoards = false; // leaderboards: friends only

    // People
    online::SocialSummary m_social;
    bool m_socialLoading = false;
    double m_socialAt = -1.0e9;
    std::string m_addFriend;
    std::string m_searched;
    double m_searchAt = 0.0;
    std::vector<online::PersonInfo> m_suggestions;
    std::optional<online::Profile> m_profile;
    std::vector<online::GroupSummary> m_groups; // your groups (You page; ADR 0078)
    std::string m_bio;
    int m_avatar = 0;
    int m_joinPolicy = 0; // 0 friends, 1 nobody (online::JoinPolicy)
    std::vector<online::PersonInfo> m_blocked;
    std::string m_reportName; // the report popup is open for this account
    std::string m_reportReason;

    // Your account (docs/accounts.md)
    std::optional<online::AccountSettings> m_account;
    std::string m_email;
    std::string m_emailPassword;   // confirms a new address
    std::string m_currentPassword; // changing the password
    std::string m_newPassword;
    bool m_forgot = false;         // the login page shows "forgot your password?"
    std::string m_forgotName;
    bool m_deleting = false;       // the delete popup is open
    int m_scrollToAccount = 0;      // --open account: frames left to scroll there
    float m_accountTop = -1.0f;     // where the account settings start (screen y), this frame
    std::string m_deletePassword;

    std::vector<DeviceGame> m_local;

    // Games on the network.
    std::unique_ptr<net::LanSearch> m_lan;
    bool m_lanUnavailable = false;
    bool m_lanShown = false;      // the list was drawn in the last frame
    bool m_lanActive = false;     // the search runs (the list is on screen, or --open lan:N waits)
    double m_lanAt = -1.0e9;      // the last round of questions
    double m_lanSince = -1.0;     // when the search started (tests wait for its first answers)
    std::string m_joinAddress;
    std::string m_lanName;        // your name in network games when not logged in
    int m_pendingLan = -1;        // --open lan:N
    // Getting a game from a server: bytes received and total, for the progress line.
    std::shared_ptr<std::atomic<std::uint64_t>> m_progress;
    std::string m_fetching;       // the game's title

    // The open game's servers.
    std::vector<online::ServerListing> m_servers;
    bool m_serversLoaded = false;
    bool m_serversLoading = false;
    double m_serversAt = -1.0e9;

    // Game pictures by game id, in the window's renderer.
    struct Picture {
        std::string hash;
        unsigned int texture = 0; // 0: none
        bool loading = false;
    };
    std::map<std::int64_t, Picture> m_pictures;
    unsigned int m_avatars = 0; // the 4x4 sheet of portraits

    // --check-layout: the items of the frame being drawn (docs/launcher.md#on-a-phone).
    struct LayoutItem {
        unsigned int id = 0;
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;     // the item (window units)
        float cx0 = 0, cy0 = 0, cx1 = 0, cy1 = 0; // what its window shows
        bool scrollsSideways = false;             // its window scrolls sideways
        bool popup = false;
    };
    std::vector<LayoutItem> m_layoutItems;
    std::map<unsigned int, std::string> m_layoutLabels;
    std::map<unsigned int, float> m_layoutWords; // buttons and tabs: the width of their words, which must fit
};

} // namespace px::player
