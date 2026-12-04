#pragma once

#include "px/core/Color.hpp"
#include "px/project/Project.hpp"
#include "px/runtime/TextFilter.hpp"

#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

// Text chat in games (docs/chat.md): what players and scripts say, cleaned
// and limited where the game is decided (the session or the server).
namespace px::runtime {

using PlayerId = std::uint16_t; // as in GameSession.hpp

// A message is at most 200 bytes; a player says at most 3 in any 5 seconds.
inline constexpr std::size_t kChatMaxBytes = 200;
inline constexpr int kChatBurst = 3;
inline constexpr double kChatWindowSeconds = 5.0;
// What the server keeps of each player's chat for reports.
inline constexpr std::size_t kChatTranscriptLines = 20;

enum class ChatKind : std::uint8_t {
    Player, // a player said it
    Game,   // a script said it (Chat.send)
    Notice, // only for one player: why their message was not sent, a report sent...
};

struct ChatLine {
    ChatKind kind = ChatKind::Player;
    PlayerId from = 0;        // ChatKind::Player: who (0 playing alone)
    std::string name;         // their name; empty for the game
    std::string text;         // cleaned
    Color color{255, 255, 255, 255}; // the name's colour: their team's
};

// A line and who gets it.
struct ChatDelivery {
    PlayerId to = 0; // 0: everyone
    ChatLine line;
};

// What a player typed, made fit to show: control characters and runs of
// spaces go, it is cut to kChatMaxBytes (at a whole character), listed words
// and contact details become '#'. Empty when nothing is left.
[[nodiscard]] std::string cleanChat(const TextFilter& filter, std::string_view text);

// "Wait a moment": at most kChatBurst messages in any kChatWindowSeconds.
class ChatRateLimit {
public:
    // Whether a message at `now` (seconds) may be sent; counts it if so.
    [[nodiscard]] bool allow(double now);

private:
    std::deque<double> m_times;
};

// A player's report about another for what they said (docs/chat.md). The
// server fills in what the reported player really said.
struct ChatReport {
    std::string reporterAccount; // platform account ids
    std::string reporterName;
    std::string reportedAccount;
    std::string reportedName;
    std::string reason;
    std::vector<std::string> said; // the reported player's last lines, oldest first
};

// Where reports go: the platform's moderators (online::PlatformChatReports).
class IChatReports {
public:
    virtual ~IChatReports() = default;
    // Must not block: queue and send in the background.
    virtual void report(ChatReport report) = 0;
};

// Why a player's message is refused under the game's settings, or "" when
// it may be sent. `text` is what they typed (before cleaning).
[[nodiscard]] std::string chatRefusal(const project::ChatSettings& settings, std::string_view text);

} // namespace px::runtime
