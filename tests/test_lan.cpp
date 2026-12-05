// Games on the network (docs/multiplayer.md#games-on-your-network): the
// LAN search's questions and answers, servers answering on their game port,
// and servers giving their game to players who do not have it.

#include <doctest.h>

#include "px/core/FileSystem.hpp"
#include "px/core/Version.hpp"
#include "px/net/GameClient.hpp"
#include "px/net/GameServer.hpp"
#include "px/net/GameShare.hpp"
#include "px/net/Lan.hpp"
#include "px/net/Loopback.hpp"
#include "px/net/Udp.hpp"
#include "px/project/Package.hpp"
#include "px/runtime/GameLoader.hpp"

#include <atomic>
#include <chrono>
#include <random>
#include <stdexcept>
#include <thread>

using namespace px;
using namespace px::net;

namespace {

std::uint16_t freeUdpPortGuess() {
    static std::uint16_t next = static_cast<std::uint16_t>(34000 + std::random_device{}() % 3000);
    return next++;
}

project::Package examplePackage(const std::string& name) {
    auto package = project::collectPackage(std::filesystem::path(PX_EXAMPLES_DIR) / name);
    if (!package) throw std::runtime_error(package.error().message);
    return std::move(package.value());
}

runtime::LoadedGame loadPackage(const project::Package& package) {
    auto files = package.toFileSystem();
    auto game = runtime::loadGame(*files);
    if (!game) throw std::runtime_error(game.error().message);
    return std::move(game.value());
}

double seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

} // namespace

TEST_CASE("LAN: questions are padded, answers never longer, and both are checked") {
    const auto query = encodeLanQuery(0x1234567890ABCDEFull);
    CHECK(query.size() == kLanQueryBytes);
    CHECK(isLanDatagram(query));
    REQUIRE(decodeLanQuery(query).has_value());
    CHECK(*decodeLanQuery(query) == 0x1234567890ABCDEFull);
    auto shortQuery = query;
    shortQuery.resize(40);
    CHECK_FALSE(decodeLanQuery(shortQuery).has_value()); // unpadded questions get no answer

    LanGameInfo info;
    info.serverId = 77;
    info.serverName = std::string(200, 'n');               // cut to the limit
    info.gameTitle = "Sk\xC3\xA5" + std::string(100, 'x'); // cut at a whole character
    info.engineVersion = version::string;
    info.port = 7790;
    info.players = 3;
    info.maxPlayers = 8;
    info.shared = true;
    info.packageBytes = 123456;
    info.packageHash[0] = 0xAB;
    info.serverKey = std::string(43, 'k');
    const auto answer = encodeLanAnswer(99, info);
    CHECK(answer.size() <= kMaxLanAnswerBytes);
    CHECK(isLanDatagram(answer));
    auto decoded = decodeLanAnswer(answer);
    REQUIRE(decoded.ok());
    CHECK(decoded->first == 99);
    CHECK(decoded->second.serverId == 77);
    CHECK(decoded->second.serverName.size() == kMaxLanNameLength);
    CHECK(decoded->second.gameTitle.size() <= kMaxLanTitleLength);
    CHECK(decoded->second.gameTitle.starts_with("Sk\xC3\xA5"));
    CHECK(decoded->second.port == 7790);
    CHECK(decoded->second.players == 3);
    CHECK(decoded->second.maxPlayers == 8);
    CHECK(decoded->second.shared);
    CHECK(decoded->second.packageBytes == 123456);
    CHECK(decoded->second.packageHash[0] == 0xAB);
    CHECK(decoded->second.serverKey == info.serverKey);

    // Broken answers are refused.
    auto cut = answer;
    cut.pop_back();
    CHECK_FALSE(decodeLanAnswer(cut).ok());
    auto longer = answer;
    longer.push_back(0);
    CHECK_FALSE(decodeLanAnswer(longer).ok());
    CHECK_FALSE(decodeLanAnswer(query).ok());
    CHECK_FALSE(isLanDatagram(std::vector<std::uint8_t>{1, 2, 3, 4, 5}));
}

TEST_CASE("LAN: local addresses, and which addresses a sweep asks") {
    CHECK(isLocalAddress(0x7F000001u));  // 127.0.0.1
    CHECK(isLocalAddress(0x0A00020Fu));  // 10.0.2.15 (an emulated phone)
    CHECK(isLocalAddress(0xC0A80114u));  // 192.168.1.20
    CHECK(isLocalAddress(0xAC1F0001u));  // 172.31.0.1
    CHECK_FALSE(isLocalAddress(0xAC200001u)); // 172.32.0.1
    CHECK(isLocalAddress(0xA9FE0101u));  // 169.254.1.1
    CHECK(isLocalAddress(0x64400001u));  // 100.64.0.1
    CHECK_FALSE(isLocalAddress(0x08080808u)); // 8.8.8.8
    CHECK(ipv4Text(0xC0A80114u) == "192.168.1.20");

    const auto home = sweepAddresses({0xC0A80114u, 0xFFFFFF00u, 0xC0A801FFu});
    REQUIRE(home.size() == 254);
    CHECK(home.front() == 0xC0A80101u);
    CHECK(home.back() == 0xC0A801FEu);
    // A big network: only the /24 around this device.
    const auto office = sweepAddresses({0x0A01020Au, 0xFFFF0000u, 0x0A01FFFFu});
    REQUIRE(office.size() == 254);
    CHECK(office.front() == 0x0A010201u);
    // A small one: its hosts.
    CHECK(sweepAddresses({0xC0A80105u, 0xFFFFFFFCu, 0xC0A80107u}).size() == 2);
    // Not local, or a point-to-point link: nothing.
    CHECK(sweepAddresses({0x08080808u, 0xFFFFFF00u, 0x080808FFu}).empty());
    CHECK(sweepAddresses({0xC0A80105u, 0xFFFFFFFFu, 0xC0A80105u}).empty());
}

TEST_CASE("LAN: a beacon answers questions from local networks only, and not too many") {
    LanBeacon beacon;
    LanGameInfo info;
    info.gameTitle = "Platformer";
    info.maxPlayers = 8;
    beacon.set(info);
    const std::uint64_t id = beacon.info().serverId;
    CHECK(id != 0);
    beacon.set(info); // keeps its id
    CHECK(beacon.info().serverId == id);
    beacon.setPlayers(2);

    const auto query = encodeLanQuery(5);
    auto answer = beacon.answer(query, 0xC0A80114u, 100.0);
    REQUIRE(answer.has_value());
    auto decoded = decodeLanAnswer(*answer);
    REQUIRE(decoded.ok());
    CHECK(decoded->first == 5);
    CHECK(decoded->second.players == 2);
    CHECK(decoded->second.gameTitle == "Platformer");

    CHECK_FALSE(beacon.answer(query, 0x08080808u, 100.0).has_value()); // the internet
    CHECK_FALSE(beacon.answer(std::vector<std::uint8_t>(kLanQueryBytes, 0), 0x7F000001u, 100.0).has_value());

    int answered = 1;
    for (int i = 0; i < 100; ++i) answered += beacon.answer(query, 0x7F000001u, 100.5).has_value() ? 1 : 0;
    CHECK(answered == kLanAnswersPerSecond);
    CHECK(beacon.answer(query, 0x7F000001u, 101.6).has_value()); // a new second
}

TEST_CASE("LAN: a server answers on its game port; the search finds it, with its players") {
    if (!udpSupported()) return;
    auto full = examplePackage("platformer");
    auto game = loadPackage(full);
    auto shared = shareGame(full);
    REQUIRE(shared.ok());
    const std::uint16_t port = freeUdpPortGuess();
    auto beacon = std::make_shared<LanBeacon>();
    auto endpoint = listenUdp(port, 8, beacon);
    REQUIRE(endpoint.ok());
    ServerOptions options;
    options.name = "Ada's game";
    options.maxPlayers = 6;
    options.sharedGame = std::make_shared<const SharedGame>(*shared);
    options.lanBeacon = beacon;
    auto server = GameServer::create(game, std::move(endpoint.value()), options);
    REQUIRE(server.ok());

    LanSearchOptions searchOptions;
    searchOptions.broadcast = false;
    searchOptions.sweep = false;
    searchOptions.loopback = false;
    searchOptions.extraTargets = {{"127.0.0.1", port}, {"127.0.0.1", static_cast<std::uint16_t>(port + 1)}};
    auto search = LanSearch::create(searchOptions);
    REQUIRE(search.ok());
    (*search)->start(seconds());
    CHECK((*search)->targetCount() == 2);
    for (int i = 0; i < 300 && (*search)->games().empty(); ++i) {
        (*server)->tick();
        (*search)->poll(seconds());
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE((*search)->games().size() == 1);
    const LanGame& found = (*search)->games().front();
    CHECK(found.host == "127.0.0.1");
    CHECK(found.port == port);
    CHECK(found.address() == std::format("127.0.0.1:{}", port));
    CHECK(found.thisComputer);
    CHECK(found.compatible());
    CHECK(found.info.serverName == "Ada's game");
    CHECK(found.info.gameTitle == game.manifest.name);
    CHECK(found.info.maxPlayers == 6);
    CHECK(found.info.port == port); // listenUdp tells the beacon its port
    CHECK(found.info.players == 0);
    CHECK(found.info.shared);
    CHECK(found.info.packageBytes == shared->bytes.size());
    CHECK(found.info.packageHash == shared->hash);
    CHECK(found.pingMs >= 0.0);

    // A player joins over UDP; the next round says so.
    ClientOptions clientOptions;
    clientOptions.playerName = "Ada";
    auto clientEndpoint = connectUdp("127.0.0.1", port);
    REQUIRE(clientEndpoint.ok());
    auto client = GameClient::create(game, std::move(clientEndpoint.value()), clientOptions);
    REQUIRE(client.ok());
    for (int i = 0; i < 600 && (*client)->status() != GameClient::Status::Playing; ++i) {
        (*server)->tick();
        (*client)->receive(seconds());
        (*client)->tick({});
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    REQUIRE((*client)->status() == GameClient::Status::Playing);
    for (int i = 0; i < 61; ++i) (*server)->tick();
    (*search)->start(seconds());
    for (int i = 0; i < 300; ++i) {
        (*server)->tick();
        (*search)->poll(seconds());
        if (!(*search)->games().empty() && (*search)->games().front().info.players == 1) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE((*search)->games().size() == 1);
    CHECK((*search)->games().front().info.players == 1);
    // The game still runs: LAN questions never reach ENet.
    CHECK((*client)->status() == GameClient::Status::Playing);
}

TEST_CASE("LAN: a player without the game gets it from the server, checks it, and joins with it") {
    LoopbackNetwork net(3);
    auto full = examplePackage("topdown");
    auto game = loadPackage(full);
    auto shared = shareGame(full);
    REQUIRE(shared.ok());
    // The players' download is the player package (no server scripts).
    auto players = project::playerPackage(full);
    REQUIRE(players.ok());
    CHECK(shared->bytes == project::encodePackage(*players));
    CHECK(shared->hash == crypto::hash256(shared->bytes));

    auto endpoint = net.listen(7777);
    REQUIRE(endpoint.ok());
    ServerOptions options;
    options.sharedGame = std::make_shared<const SharedGame>(*shared);
    auto server = GameServer::create(game, std::move(endpoint.value()), options);
    REQUIRE(server.ok());

    double time = 0.0;
    const auto stepAll = [&](GameDownload& d) {
        for (int i = 0; i < 2000 && (d.status() == GameDownload::Status::Connecting ||
                                     d.status() == GameDownload::Status::Downloading);
             ++i) {
            time += 1.0 / 60.0;
            net.setTime(time);
            (*server)->tick();
            d.step(time);
        }
    };

    auto download = GameDownload::start(net.connect(7777));
    stepAll(*download);
    REQUIRE(download->status() == GameDownload::Status::Done);
    CHECK(download->total() == shared->bytes.size());
    CHECK(download->received() == shared->bytes.size());
    CHECK(download->hash() == shared->hash);
    CHECK_FALSE(download->alreadyHad());
    const auto bytes = download->takeBytes();
    CHECK(bytes == shared->bytes);
    // The download leaves; it never counted as a player.
    for (int i = 0; i < 10; ++i) {
        time += 1.0 / 60.0;
        net.setTime(time);
        (*server)->tick();
    }
    CHECK((*server)->playerCount() == 0);

    // A player with what arrived joins the server that runs the full game.
    auto received = project::decodePackage(bytes);
    REQUIRE(received.ok());
    auto playerGame = loadPackage(*received);
    ClientOptions clientOptions;
    clientOptions.playerName = "Phone";
    auto client = GameClient::create(playerGame, net.connect(7777), clientOptions);
    REQUIRE(client.ok());
    for (int i = 0; i < 600 && (*client)->status() != GameClient::Status::Playing; ++i) {
        time += 1.0 / 60.0;
        net.setTime(time);
        (*server)->tick();
        (*client)->receive(time);
        (*client)->tick({});
    }
    CHECK((*client)->status() == GameClient::Status::Playing);

    // A player who has it already stops after the size and hash.
    DownloadOptions known;
    crypto::Hash256 asked{};
    known.alreadyHave = [&](const crypto::Hash256& h) {
        asked = h;
        return true;
    };
    auto again = GameDownload::start(net.connect(7777), known);
    stepAll(*again);
    REQUIRE(again->status() == GameDownload::Status::Done);
    CHECK(again->alreadyHad());
    CHECK(asked == shared->hash);
    CHECK(again->received() == 0);
    CHECK(again->takeBytes().empty());

    // The server's identity: a download that expects another key is refused.
    DownloadOptions wrongKey;
    wrongKey.serverKey = crypto::PublicKey{};
    wrongKey.serverKey->fill(7);
    auto suspicious = GameDownload::start(net.connect(7777), wrongKey);
    stepAll(*suspicious);
    CHECK(suspicious->status() == GameDownload::Status::Failed);
}

TEST_CASE("LAN: servers that do not share refuse; one server gives the game to four players at a time") {
    LoopbackNetwork net(4);
    auto full = examplePackage("platformer");
    auto game = loadPackage(full);
    double time = 0.0;
    const auto tickAll = [&](GameServer& s, std::vector<std::unique_ptr<GameDownload>>& downloads, int ticks) {
        for (int i = 0; i < ticks; ++i) {
            time += 1.0 / 60.0;
            net.setTime(time);
            s.tick();
            for (auto& d : downloads) d->step(time);
        }
    };
    {
        auto endpoint = net.listen(7000);
        REQUIRE(endpoint.ok());
        auto server = GameServer::create(game, std::move(endpoint.value()));
        REQUIRE(server.ok());
        std::vector<std::unique_ptr<GameDownload>> downloads;
        downloads.push_back(GameDownload::start(net.connect(7000)));
        tickAll(**server, downloads, 120);
        CHECK(downloads[0]->status() == GameDownload::Status::Failed);
        CHECK(downloads[0]->error().find("does not give its game") != std::string::npos);
    }
    {
        auto shared = shareGame(full);
        REQUIRE(shared.ok());
        auto endpoint = net.listen(7001);
        REQUIRE(endpoint.ok());
        ServerOptions options;
        options.sharedGame = std::make_shared<const SharedGame>(*shared);
        auto server = GameServer::create(game, std::move(endpoint.value()), options);
        REQUIRE(server.ok());
        // Five players ask at once: the fifth is told to come back later.
        std::vector<std::unique_ptr<GameDownload>> downloads;
        for (int i = 0; i < 5; ++i) downloads.push_back(GameDownload::start(net.connect(7001)));
        tickAll(**server, downloads, 20);
        int refused = 0;
        int going = 0;
        for (const auto& d : downloads) {
            if (d->status() == GameDownload::Status::Failed && d->error().find("other players") != std::string::npos) ++refused;
            if (d->status() == GameDownload::Status::Downloading || d->status() == GameDownload::Status::Done) ++going;
        }
        CHECK(refused == 1);
        CHECK(going == 4);
        tickAll(**server, downloads, 600);
        int done = 0;
        for (const auto& d : downloads) done += d->status() == GameDownload::Status::Done ? 1 : 0;
        CHECK(done == 4);
        // Once they are done, the fifth gets it too.
        std::vector<std::unique_ptr<GameDownload>> later;
        later.push_back(GameDownload::start(net.connect(7001)));
        tickAll(**server, later, 600);
        CHECK(later[0]->status() == GameDownload::Status::Done);
    }
}

TEST_CASE("LAN: downloadGame over real UDP, with progress") {
    if (!udpSupported()) return;
    auto full = examplePackage("platformer");
    auto game = loadPackage(full);
    auto shared = shareGame(full);
    REQUIRE(shared.ok());
    const std::uint16_t port = freeUdpPortGuess();
    auto endpoint = listenUdp(port, 8);
    REQUIRE(endpoint.ok());
    ServerOptions options;
    options.sharedGame = std::make_shared<const SharedGame>(*shared);
    auto server = GameServer::create(game, std::move(endpoint.value()), options);
    REQUIRE(server.ok());
    std::atomic<bool> stop{false};
    std::thread ticking([&] {
        while (!stop) {
            (*server)->tick();
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
    });
    std::uint32_t lastReceived = 0;
    std::uint32_t lastTotal = 0;
    int calls = 0;
    auto got = downloadGame(std::format("127.0.0.1:{}", port), {}, [&](std::uint32_t received, std::uint32_t total) {
        CHECK(received >= lastReceived);
        lastReceived = received;
        lastTotal = total;
        ++calls;
        return true;
    });
    // Stopping from the progress callback.
    auto stopped = downloadGame(std::format("127.0.0.1:{}", port), {}, [](std::uint32_t, std::uint32_t) { return false; });
    // Nobody there.
    DownloadOptions quick;
    quick.stallSeconds = 1.0;
    auto nobody = downloadGame(std::format("127.0.0.1:{}", freeUdpPortGuess()), quick);
    stop = true;
    ticking.join();
    REQUIRE(got.ok());
    CHECK(got->bytes == shared->bytes);
    CHECK(got->hash == shared->hash);
    CHECK(lastTotal == shared->bytes.size());
    CHECK(lastReceived == shared->bytes.size());
    CHECK(calls >= 2);
    CHECK_FALSE(stopped.ok());
    CHECK_FALSE(nobody.ok());
}
