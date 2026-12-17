#pragma once

#include "Mail.hpp"
#include "Operations.hpp"

#include "Fleet.hpp"
#include "RateLimiter.hpp"
#include "TextFilter.hpp"
#include "px/core/Result.hpp"
#include "px/crypto/Crypto.hpp"
#include "px/online/PlatformTypes.hpp"

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace httplib {
class Server;
}

// The platform service (px-platform): accounts, the game catalog,
// publishing, joining game servers, saved player data and moderation,
// over an HTTP API (docs/platform.md).
namespace px::platform {

class Database;

struct ServiceConfig {
    std::filesystem::path dataDir;          // database, packages, logs, the platform key
    std::string bindAddress = "127.0.0.1";
    int port = online::kDefaultPlatformPort; // 0: any free port (tests)
    std::string name = "Project Pixel (local)";
    std::string publicHost;                 // how players reach game servers (empty: the address they reached the platform at)
    std::string platformUrl;                // how game servers reach the platform; default from the port
    std::filesystem::path headlessExe;      // px-headless: checks uploaded games
    std::filesystem::path serverExe;        // px-server: runs games
    std::uint16_t firstServerPort = 27960;
    std::uint16_t serverPortCount = 100;
    std::size_t maxServers = 20;
    std::size_t serverMemoryMiB = 1024;
    int serverCpuPercent = 100;             // a server using more than this for 30 s is stopped (0: no limit)
    bool sandbox = true;                    // game servers and checks lock themselves down (Linux)
    std::size_t checkMemoryMiB = 2048;
    double checkTimeoutSeconds = 60.0;
    int checkTicks = 120;
    crypto::PasswordHashing passwordHashing;
    bool rateLimits = true;
    int sessionDays = 30;
    std::size_t maxGamesPerUser = 50;
    // HTTPS (docs/platform.md#https): a second listener with the same API.
    // Game servers keep using the plain HTTP port on this computer.
    int httpsPort = 0;                      // 0: no HTTPS
    std::string httpsBindAddress;           // default: bindAddress
    std::filesystem::path tlsCert;          // PEM certificate (chain)
    std::filesystem::path tlsKey;           // PEM private key
    // The browser player (docs/platform.md#browsers): a folder with
    // px-player.js, px-player.wasm and px-player.data from the WebAssembly
    // build, served at /play/player/. Empty: no browser play.
    std::filesystem::path webPlayerDir;
    std::size_t threads = 32; // joins wait for new game servers, which call back on other threads
    // Accounts (docs/accounts.md): email for address checks and password
    // resets, and where the links in it point.
    MailConfig mail;
    std::string publicUrl;             // what people open; default: the HTTPS address, else the HTTP one
    bool requireVerifiedEmail = false; // publishing needs a confirmed email address
    // Running on the internet (docs/deployment.md).
    std::vector<std::string> trustedProxies; // reverse proxies whose X-Forwarded-For is believed ("127.0.0.1", "10.0.0.0/8")
    std::string metricsToken;                // /metrics wants "Authorization: Bearer <token>"; empty: this computer only
    std::filesystem::path backupDir;         // default: dataDir/backups
    double backupHours = 24.0;               // a backup this often (0: only when asked)
    int backupKeep = 7;                      // the newest ones stay (0: all)
    // A website on one computer (docs/website.md).
    bool firstAccountAdmin = false;          // the first account made becomes an administrator
    std::filesystem::path examplesDir;       // published as example games when the platform has no games yet
    // Pixels (docs/website.md#pixels): what a new account gets, and the daily reward (0: none).
    std::int64_t welcomePixels = 0; // none by default: Pixels come from the daily reward
    std::int64_t dailyPixels = 50;
    // Pixel packs and Pixels+ without money (docs/avatars.md#pixels-and-pixels): free, for
    // trying things out. Off: the website shows them as coming at the launch.
    bool testStore = true;
    // The share of a game's sales (the game, its passes and products) its creator gets,
    // in percent (docs/store.md); the rest is the platform's.
    int creatorShare = 70;
};

class PlatformService {
public:
    [[nodiscard]] static Result<std::unique_ptr<PlatformService>> create(ServiceConfig config);
    ~PlatformService();
    PlatformService(const PlatformService&) = delete;
    PlatformService& operator=(const PlatformService&) = delete;

    // Starts listening (in background threads); returns once it accepts connections.
    [[nodiscard]] Status start();
    void stop();
    [[nodiscard]] int port() const { return m_port; }
    [[nodiscard]] std::string url() const;
    // "https://host:port" when HTTPS is on, else empty.
    [[nodiscard]] std::string httpsUrl() const;
    [[nodiscard]] int httpsPort() const { return m_httpsPort; }

    // Makes an account an administrator or a normal user again (command line).
    [[nodiscard]] Status setRole(std::string_view username, online::Role role);
    [[nodiscard]] const crypto::PublicKey& publicKey() const { return m_key.publicKey; }
    [[nodiscard]] Fleet& fleet() { return *m_fleet; }
    [[nodiscard]] Mailer& mailer() { return *m_mailer; }
    // A password reset link for an account (operators: px-platform --reset-link NAME), valid for an hour.
    [[nodiscard]] Result<std::string> passwordResetLink(std::string_view username);
    // The address people open: links in emails point there.
    [[nodiscard]] std::string publicUrl() const;

    // A backup of the database, the platform key and the files the database
    // refers to, while the platform runs (docs/deployment.md#backups).
    [[nodiscard]] Result<BackupInfo> backup();
    [[nodiscard]] std::filesystem::path backupDir() const;
    // The word list (TextFilter.hpp): the built-in one and the data folder's
    // blocked-words.txt. Read at the start and again when the file changes.
    void reloadWords(bool force = false);
    // Publishing the examples (examplesDir) runs in the background after
    // start(); tests wait for it.
    void waitForExamples();

    // HTTPS: takes a renewed certificate into use (checked every minute, so
    // only tests and impatient operators call this).
    [[nodiscard]] Status reloadCertificates(bool force = false);
    [[nodiscard]] const ServiceMetrics& metrics() const { return *m_metrics; }

    // Internal: shared by the service's handler groups (ServiceContext.hpp).
    struct Context;

private:
    explicit PlatformService(ServiceConfig config);
    [[nodiscard]] Status initialize();
    void registerRoutes(httplib::Server& http);
    void migrate();
    void migrateTo1();
    void migrateTo2();
    void migrateTo3();
    void migrateTo4();
    void migrateTo5();
    void migrateTo6();
    void migrateTo7();
    void migrateTo8();
    void migrateTo9();
    void migrateTo10();
    void migrateTo11();
    void migrateTo12();
    void publishExamples();
    void publishExampleCommunity(std::int64_t owner, std::int64_t game, const std::vector<std::uint8_t>& picture);

    struct Impl;
    ServiceConfig m_config;
    std::unique_ptr<Database> m_db;
    std::mutex m_dbMutex;
    crypto::SigningKey m_key;
    std::unique_ptr<Fleet> m_fleet;
    std::unique_ptr<Mailer> m_mailer;
    std::unique_ptr<ServiceMetrics> m_metrics = std::make_unique<ServiceMetrics>();
    AddressRanges m_trustedProxies;
    std::mutex m_fileRemovalMutex; // backups and removing packages or pictures take turns (then the database)
    std::mutex m_backupMutex;      // one backup at a time
    std::thread m_backupThread;
    std::atomic<bool> m_backupRunning{false};
    std::filesystem::file_time_type m_certTime{};
    std::filesystem::file_time_type m_keyTime{};
    std::unique_ptr<httplib::Server> m_http;
    std::unique_ptr<httplib::Server> m_https; // an httplib::SSLServer
    std::thread m_httpsListener;
    int m_httpsPort = 0;
    RateLimiter m_limits;
    TextFilter m_words;
    std::mutex m_wordsMutex;
    std::filesystem::file_time_type m_wordsTime{};
    std::thread m_examplesThread;
    std::thread m_listener;
    std::thread m_maintenance;
    std::atomic<bool> m_running{false};
    int m_port = 0;
    std::unique_ptr<Impl> m_impl;
    friend struct Impl;
    friend struct Context;
};

} // namespace px::platform
