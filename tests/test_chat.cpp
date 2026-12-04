#include <doctest.h>

#include "px/core/Log.hpp"
#include "px/project/Project.hpp"
#include "px/runtime/Chat.hpp"
#include "px/runtime/GameSession.hpp"
#include "px/runtime/TextFilter.hpp"
#include "px/scene/Services.hpp"
#include "px/scripting/ScriptLibrary.hpp"

#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

// Text chat (docs/chat.md): the word list hides words, contact details are
// hidden, limits, the creator's settings, and chat in a session.

using namespace px;
using namespace px::runtime;
using namespace px::scene;

TEST_CASE("Chat: listed words become #, look-alikes and spelled-out words too") {
    TextFilter filter;
    filter.add("bad\nworst*\ngo away\n");
    CHECK(filter.censor("you are bad") == "you are ###");
    CHECK(filter.censor("B4D!") == "###!");
    CHECK(filter.censor("so b a d") == "so # # #");
    CHECK(filter.censor("the worstest") == "the ########");
    CHECK(filter.censor("please go  away now") == "please ##  #### now");
    CHECK(filter.censor("badge is fine") == "badge is fine");
    CHECK(filter.censor("bad and bad") == "### and ###");
    // A word with letters of more than one byte becomes one # per letter.
    filter.add("bäd\n");
    CHECK(filter.censor("du bäd") == "du ###");
    CHECK(filter.find("so b a d") == "bad");
    // The built-in list is the one the website uses.
    const TextFilter builtIn = builtInTextFilter();
    CHECK(builtIn.size() > 30);
    CHECK(builtIn.censor("what the fuck") == "what the ####");
    CHECK(builtIn.censor("good game everyone") == "good game everyone");
}

TEST_CASE("Chat: links, email addresses and phone numbers are hidden") {
    CHECK(hideContactDetails("visit www.example.com now") == "visit ############### now");
    CHECK(hideContactDetails("see https://x.io/a?b=c.") == "see ##################.");
    CHECK(hideContactDetails("go to mysite.gg") == "go to #########");
    CHECK(hideContactDetails("mail me at ada@mail.se") == "mail me at ###########");
    CHECK(hideContactDetails("call 070-123 45 67 ok") == "call ###-### ## ## ok");
    CHECK(hideContactDetails("+46701234567") == "+###########");
    // Ordinary text and short numbers stay.
    CHECK(hideContactDetails("I got 123456 points at level 12.") == "I got 123456 points at level 12.");
    CHECK(hideContactDetails("ok... see you") == "ok... see you");
    CHECK(hideContactDetails("e.g. this") == "e.g. this");
}

TEST_CASE("Chat: what players type is cleaned, limited and checked against the game's settings") {
    TextFilter filter;
    filter.add("bad");
    CHECK(cleanChat(filter, "  hi \t there\n ") == "hi there");
    CHECK(cleanChat(filter, " \n ").empty());
    CHECK(cleanChat(filter, "bad call 0701234567") == "### call ##########");
    const std::string longText(250, 'a');
    CHECK(cleanChat(filter, longText).size() == kChatMaxBytes);
    std::string accents;
    for (int i = 0; i < 120; ++i) accents += "ö"; // 2 bytes each
    const std::string cut = cleanChat(filter, accents);
    CHECK(cut.size() == kChatMaxBytes);
    CHECK(cut.substr(cut.size() - 2) == "ö"); // not cut inside a letter

    ChatRateLimit limit;
    CHECK(limit.allow(0.0));
    CHECK(limit.allow(0.5));
    CHECK(limit.allow(1.0));
    CHECK_FALSE(limit.allow(1.5));
    CHECK(limit.allow(5.0)); // the first left the 5-second window

    project::ChatSettings settings;
    CHECK(chatRefusal(settings, "anything").empty());
    settings.mode = project::ChatMode::Phrases;
    CHECK(chatRefusal(settings, "Good game!").empty()); // a default phrase
    CHECK(chatRefusal(settings, "hello there") == "In this game you can only use the quick phrases");
    settings.phrases = {"Red team rocks"};
    CHECK(chatRefusal(settings, "Red team rocks").empty());
    CHECK_FALSE(chatRefusal(settings, "Good game!").empty());
    settings.mode = project::ChatMode::Off;
    CHECK(chatRefusal(settings, "Hi!") == "Chat is off in this game");
}

TEST_CASE("Chat: the creator's settings are kept in project.json, and left out when unchanged") {
    std::ifstream in(std::string(PX_EXAMPLES_DIR) + "/platformer/project.json");
    const std::string example((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto parsed = project::parseProjectManifest(example, "project.json");
    REQUIRE(parsed.ok());
    project::ProjectManifest m = parsed.value();
    const std::string plain = project::serializeProjectManifest(m);
    CHECK(plain.find("\"chat\"") == std::string::npos);
    m.settings.chat.mode = project::ChatMode::Phrases;
    m.settings.chat.phrases = {"Hi!", "Run!"};
    const std::string saved = project::serializeProjectManifest(m);
    auto back = project::parseProjectManifest(saved, "project.json");
    REQUIRE_MESSAGE(back.ok(), (back.ok() ? "" : back.error().message));
    CHECK(back->settings.chat == m.settings.chat);
    std::string wrong = saved;
    wrong.replace(wrong.find("\"phrases\""), 9, "\"mode2\"");
    CHECK_FALSE(project::parseProjectManifest(wrong, "project.json").ok());
}

namespace {

class LogLines {
public:
    LogLines() {
        m_level = log::minLevel();
        log::setMinLevel(log::Level::Info);
        log::setConsoleOutput(false);
        m_sink = log::addSink([this](log::Level, std::string_view line) { lines.emplace_back(line); });
    }
    ~LogLines() {
        log::removeSink(m_sink);
        log::setConsoleOutput(true);
        log::setMinLevel(m_level);
    }
    LogLines(const LogLines&) = delete;
    LogLines& operator=(const LogLines&) = delete;
    [[nodiscard]] bool has(std::string_view part) const {
        for (const auto& l : lines) {
            if (l.find(part) != std::string::npos) return true;
        }
        return false;
    }
    std::vector<std::string> lines;

private:
    int m_sink = 0;
    log::Level m_level = log::Level::Info;
};

std::unique_ptr<GameSession> chatSession(project::ChatSettings chat, bool multiplayer, std::string_view rules) {
    project::ProjectManifest project;
    project.name = "Chat";
    project.settings.chat = std::move(chat);
    auto library = std::make_shared<scripting::ScriptLibrary>();
    Scene scene;
    ensureServices(scene);
    const Entity red = scene.createEntity("Red", findService(scene, ServiceKind::Teams));
    Team team;
    team.color = Color{230, 70, 70, 255};
    scene.set(red, team);
    const Entity hero = scene.createEntity("Hero");
    scene.set(hero, Transform{});
    scene.set(hero, Player{});
    if (!rules.empty()) {
        const assets::AssetId id{Guid(0xc4a7, 1)};
        if (!library->add(id, "scripts/rules.luau", rules).ok()) throw std::runtime_error("bad script");
        const Entity item = scene.createEntity("Rules", findService(scene, ServiceKind::ServerScripts));
        scene.set(item, Scripts{{AttachedScript{id, {}}}});
    }
    SessionOptions options;
    options.multiplayer = multiplayer;
    options.blockedWords = "sneaky\n";
    auto session = GameSession::create(project, scene, library, options);
    if (!session) throw std::runtime_error(session.error().message);
    return std::move(session.value());
}

} // namespace

TEST_CASE("Chat playing alone: lines with the team's colour, limits, scripts hear and speak") {
    LogLines log;
    auto session = chatSession({}, false, R"lua(
        local R = {}
        function R:Start()
            Chat.onMessage(function(player, text)
                print("heard " .. player.name .. ": " .. text)
                if text == "/help" then Chat.sendTo(player, "Collect the coins!") end
            end)
            Chat.send("Welcome! fuck")
        end
        return R
    )lua");
    session->tick({});
    REQUIRE(session->say(kNoPlayer, "/help").ok());
    const auto refused = session->say(kNoPlayer, "   ");
    REQUIRE_FALSE(refused.ok());
    CHECK(refused.error().message == "Type something to say");
    REQUIRE(session->say(kNoPlayer, "a sneaky word").ok()); // the extra list hides it too
    session->tick({});
    const auto lines = session->takeChat();
    REQUIRE(lines.size() == 4);
    CHECK(lines[0].line.kind == ChatKind::Game);
    CHECK(lines[0].line.text == "Welcome! ####");
    CHECK(lines[1].line.kind == ChatKind::Player);
    CHECK(lines[1].line.name == "You");
    CHECK(lines[1].line.text == "/help");
    CHECK(lines[1].line.color == Color{230, 70, 70, 255}); // the Red team's
    CHECK(lines[2].line.text == "a ###### word");
    CHECK(lines[3].line.text == "Collect the coins!");
    CHECK(log.has("heard Hero: /help"));
    CHECK(log.has("heard Hero: a ###### word"));
    // Three in five seconds, then a wait.
    const auto third = session->say(kNoPlayer, "one more");
    REQUIRE(third.ok());
    const auto fourth = session->say(kNoPlayer, "and another");
    REQUIRE_FALSE(fourth.ok());
    CHECK(fourth.error().message == "Wait a moment before you say more");
    CHECK(session->recentChat(kNoPlayer) == std::vector<std::string>{"/help", "a ###### word", "one more"});
}

TEST_CASE("Chat on a server: the creator's settings decide; lines go to everyone or one player") {
    project::ChatSettings phrases;
    phrases.mode = project::ChatMode::Phrases;
    auto session = chatSession(phrases, true, R"lua(
        local R = {}
        function R:Start()
            Chat.onMessage(function(player, text) Chat.sendTo(player, "You said " .. text) end)
        end
        return R
    )lua");
    REQUIRE(session->addPlayer(1, "Ada", {}).ok());
    REQUIRE(session->addPlayer(2, "Bo", {}).ok());
    session->tick({});
    CHECK_FALSE(session->say(2, "hello").ok());
    REQUIRE(session->say(2, "Good game!").ok());
    CHECK_FALSE(session->say(9, "Good game!").ok()); // no such player
    session->tick({});
    const auto lines = session->takeChat();
    REQUIRE(lines.size() == 2);
    CHECK(lines[0].to == kNoPlayer);
    CHECK(lines[0].line.from == 2);
    CHECK(lines[0].line.name == "Bo");
    CHECK(lines[1].to == 2);
    CHECK(lines[1].line.text == "You said Good game!");
    CHECK(session->recentChat(2) == std::vector<std::string>{"Good game!"});
    CHECK(session->recentChat(1).empty());

    project::ChatSettings off;
    off.mode = project::ChatMode::Off;
    auto quiet = chatSession(off, true, "");
    REQUIRE(quiet->addPlayer(1, "Ada", {}).ok());
    const auto refused = quiet->say(1, "Hi!");
    REQUIRE_FALSE(refused.ok());
    CHECK(refused.error().message == "Chat is off in this game");
}

TEST_CASE("Chat: the guide's chat command example runs (docs/chat.md)") {
    std::ifstream in(std::string(PX_DOCS_DIR) + "/chat.md");
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::size_t at = text.find("-- In Server Scripts: a chat command.");
    REQUIRE(at != std::string::npos);
    auto session = chatSession({}, false, text.substr(at, text.find("```", at) - at));
    session->tick({});
    REQUIRE(session->say(kNoPlayer, "/coins").ok());
    session->tick({});
    std::vector<std::string> lines;
    for (const auto& d : session->takeChat()) lines.push_back(d.line.text);
    CHECK(lines == std::vector<std::string>{"Welcome! Type /coins to count the coins.", "/coins", "Coins left: 0"});
    CHECK(session->state().scriptErrors == 0);
}
