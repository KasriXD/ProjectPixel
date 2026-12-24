#pragma once

#include "px/core/Color.hpp"
#include "px/crypto/Crypto.hpp"
#include "px/scripting/ScriptHost.hpp"
#include "px/core/Result.hpp"
#include "px/net/Bytes.hpp"
#include "px/runtime/GameSession.hpp"
#include "px/runtime/Input.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The game protocol: the messages a client and a dedicated server exchange
// (docs/multiplayer.md#protocol). Clients send only who they are and their
// input; the server sends everything else. Every message starts with a type
// byte; decoders check every field and reject anything malformed.
namespace px::net {

inline constexpr std::uint32_t kProtocolMagic = 0x31584E50; // "PNX1" in memory order
// 2: Hello carries a connect token; 3: encrypted (Secure.hpp); 4: sounds and music; 5: avatars (Hello carries the look)
// 6: the store; 7: client scripts' messages (docs/client-scripts.md); 8: chat (docs/chat.md)
// 9: servers give their game to players who do not have it (docs/multiplayer.md#games-on-your-network)
// 10: players who lose their connection come back to their place (resume keys, Away;
// docs/multiplayer.md#staying-connected) 11: analog movement in inputs, vibration (docs/input-devices.md) 12: cameras
// replicated: zoom, turn, area, follow settings, shakes (docs/cameras.md) 13: layers replicated (docs/layers.md)
// 14: sprites' shaders, shader settings and blend modes (docs/shaders.md)
// 15: screen effects replicated (docs/screen-effects.md)
// 16: lights' shapes and shadows, shadow casters, layers the darkness does not cover (docs/lighting.md)
// 17: normal maps, light heights, light detail, coloured shadows (docs/lighting.md#normal-maps)
// 18: texts' size (outline fonts, docs/text.md#outline-fonts)
// 19: texts' direction (right to left, docs/text.md#right-to-left-and-joined-letters)
// 20: rich text (docs/text.md#rich-text)
// 21: texts typing out: speed, sound, when it started (docs/text.md#typing-out)
// 22: circle, capsule and polygon colliders, bodies that turn, floating bodies (docs/physics.md)
inline constexpr std::uint16_t kProtocolVersion = 22;
inline constexpr std::uint16_t kDefaultPort = 7777;

// Clients only ever send small messages; anything larger is refused.
inline constexpr std::size_t kMaxClientMessageBytes = 3072;
inline constexpr std::size_t kMaxServerMessageBytes = 8 * 1024 * 1024;
inline constexpr std::size_t kMaxInputFramesPerMessage = 32;

enum class MessageType : std::uint8_t {
    // client -> server
    Hello = 1,   // reliable: who I am, which game I have
    Input = 2,   // unreliable: my recent input frames, the newest snapshot I have
    Goodbye = 3, // reliable: I am leaving
    StoreAnswer = 4, // reliable: yes or no to a question about buying (docs/store.md)
    ToServer = 5,    // reliable: a message from my client scripts (Events.toServer)
    ChatSay = 6,     // reliable: something I typed in the chat
    ChatReport = 7,  // reliable: I report a player for what they said
    PackageRequest = 8, // reliable, before Hello: send me part of the game (servers that share it)
    Away = 9,           // reliable: my app went to the background (or came back)
    // server -> client
    Welcome = 16,  // reliable: you are player N
    Reject = 17,   // reliable, then disconnect: why you cannot play
    Snapshot = 18, // unreliable: the world, as a change from a state you have
    Sounds = 19,   // reliable: sounds the server's scripts started for you in one tick
    StorePrompt = 20, // reliable: do you want to buy this? (the player's program asks, not the game)
    StoreResult = 21, // reliable: how a purchase you answered yes to ended
    ToPlayer = 22,    // reliable: a message from the server's scripts (Events.toPlayer, Events.toAllPlayers)
    ChatLine = 23,    // reliable: a line in the chat (someone said it, the game, or a note for you)
    PackageData = 24, // reliable: part of the game you asked for
    Vibrate = 25,     // reliable: the server's scripts make your phone or gamepad vibrate (Input.vibrate)
};

// Why the server ended (or refused) a connection. Also the transport's
// disconnect reason code.
enum class DisconnectReason : std::uint8_t {
    None = 0,
    VersionMismatch = 1, // different engine or protocol version
    ContentMismatch = 2, // different copy of the game
    ServerFull = 3,
    BadMessage = 4,      // malformed or unexpected message
    Kicked = 5,
    ShuttingDown = 6,
    Timeout = 7,         // no Hello in time
    Left = 8,            // the client said goodbye
    NotAuthorized = 9,   // no valid connect token (platform servers)
    DataUnavailable = 10, // the player's saved data could not be loaded
    ServerUnverified = 11, // the server could not prove it is the one expected (Secure.hpp)
    NotShared = 12,        // the server does not give its game (or is giving it to enough players now)
};
[[nodiscard]] const char* describeReason(DisconnectReason reason);
// Text for a transport disconnect code (game reasons or kReasonRefused/kReasonLost).
[[nodiscard]] std::string describeDisconnect(std::uint32_t code);

struct HelloMessage {
    std::uint16_t protocol = kProtocolVersion;
    std::string engineVersion;
    std::uint64_t contentHash = 0; // see contentHash() in Replication.hpp
    std::string playerName; // ignored by platform servers, which use the token's name
    std::string token;      // connect token from the platform (protocol 2; empty elsewhere)
    std::string avatar{};   // the player's look (protocol 5; platform servers use the token's)
    // Coming back after a lost connection (protocol 10): the key the server's
    // Welcome gave. Platform servers know the player by the token's account.
    std::string resumeKey{};
};

// The client's newest input frames: frames[i] has sequence number
// lastSequence - frames.size() + 1 + i. Sent every tick; repeating the
// frames the server has not acknowledged makes single losses harmless.
struct InputMessage {
    std::uint32_t ackEpoch = 0;
    std::uint32_t ackTick = 0; // newest snapshot received (0: none yet)
    std::uint32_t lastSequence = 0;
    std::vector<runtime::InputFrame> frames;
};

struct WelcomeMessage {
    runtime::PlayerId player = runtime::kNoPlayer;
    std::uint16_t tickRate = 60;
    std::uint16_t snapshotInterval = 2; // ticks between snapshots
    std::string serverName;
    std::string resumeKey{};  // protocol 10: present it to come back after a lost connection
    bool resumed = false;     // this is the player's old place (character, score, data)
};

// The player's app went to the background (away) or came back (protocol 10).
struct AwayMessage {
    bool away = true;
};
inline constexpr std::size_t kMaxResumeKeyLength = 64;
[[nodiscard]] std::vector<std::uint8_t> encode(const AwayMessage& m);
[[nodiscard]] Result<AwayMessage> decodeAway(std::span<const std::uint8_t> data);

struct RejectMessage {
    DisconnectReason reason = DisconnectReason::None;
    std::string text;
};

// Sounds a tick started (docs/audio.md#multiplayer). Entities are network
// ids (Replication.hpp); a sound whose entity the client does not have yet
// is heard from `position`.
struct NetSound {
    assets::AssetId sound;
    float volume = 1.0f;
    float pitch = 1.0f;
    std::uint32_t entity = 0; // 0: none
    std::optional<Vec2> position;
};
inline constexpr std::size_t kMaxSoundsPerMessage = 64;
struct SoundsMessage {
    std::uint32_t tick = 0;
    std::vector<NetSound> sounds;
};

// The store (docs/store.md): the server asks a player about buying a product
// of the game; their program shows the question and sends the answer.
struct StorePromptMessage {
    std::uint32_t prompt = 0;
    std::string product;
    std::string name;
    std::string description;
    std::int64_t price = 0;
    bool consumable = false;
    bool test = false; // nothing is charged
};
struct StoreAnswerMessage {
    std::uint32_t prompt = 0;
    bool yes = false;
};
// Input.vibrate on the server (docs/input-devices.md#vibration): at most one
// per player per tick (the strongest, the longest).
struct VibrateMessage {
    float strength = 0.5f; // 0..1, sent as 0..255
    float seconds = 0.1f;  // more than 0, at most 2; sent in milliseconds
};
struct StoreResultMessage {
    std::uint32_t prompt = 0;
    bool ok = false;
    std::string text;
};

// Getting the game from the server (docs/multiplayer.md#games-on-your-network):
// a player without the game asks a server that shares it for the players'
// download (project::playerPackage), one piece at a time, before saying
// Hello. Length 0 asks only for the size and hash (to look in a cache).
inline constexpr std::uint32_t kPackagePieceBytes = 128 * 1024;
struct PackageRequestMessage {
    std::uint32_t offset = 0;
    std::uint32_t length = 0; // at most kPackagePieceBytes
};
struct PackageDataMessage {
    std::uint32_t total = 0;  // the whole download, bytes
    crypto::Hash256 hash{};   // of the whole download
    std::uint32_t offset = 0;
    std::vector<std::uint8_t> bytes;
};
[[nodiscard]] std::vector<std::uint8_t> encode(const PackageRequestMessage& m);
[[nodiscard]] std::vector<std::uint8_t> encode(const PackageDataMessage& m);
[[nodiscard]] Result<PackageRequestMessage> decodePackageRequest(std::span<const std::uint8_t> data);
[[nodiscard]] Result<PackageDataMessage> decodePackageData(std::span<const std::uint8_t> data);

// The snapshot body (the world change) is encoded by Replication.hpp.
struct SnapshotHeader {
    std::uint32_t epoch = 0;        // increases when the server restarts the level
    std::uint32_t tick = 0;         // server tick the state is from (>= 1)
    std::uint32_t baselineTick = 0; // the state this is a change from (0: the initial scene)
    std::uint32_t lastInputSequence = 0; // newest input of yours the server has used
};

[[nodiscard]] std::vector<std::uint8_t> encode(const HelloMessage& m);
[[nodiscard]] std::vector<std::uint8_t> encode(const InputMessage& m);
[[nodiscard]] std::vector<std::uint8_t> encodeGoodbye();
[[nodiscard]] std::vector<std::uint8_t> encode(const WelcomeMessage& m);
[[nodiscard]] std::vector<std::uint8_t> encode(const RejectMessage& m);
[[nodiscard]] std::vector<std::uint8_t> encode(const SoundsMessage& m);
[[nodiscard]] std::vector<std::uint8_t> encode(const StorePromptMessage& m);
[[nodiscard]] std::vector<std::uint8_t> encode(const StoreAnswerMessage& m);
// Chat (docs/chat.md).
struct ChatSayMessage {
    std::string text; // as typed; the server cleans it
};
struct ChatReportMessage {
    std::uint16_t player = 0; // whom
    std::string reason;
};
struct ChatLineMessage {
    std::uint8_t kind = 0;    // runtime::ChatKind
    std::uint16_t from = 0;   // the speaker's player id
    std::string name;
    std::string text;
    Color color{255, 255, 255, 255};
};
inline constexpr std::size_t kMaxChatTypedBytes = 600;
inline constexpr std::size_t kMaxChatReasonBytes = 200;
[[nodiscard]] std::vector<std::uint8_t> encode(const ChatSayMessage& m);
[[nodiscard]] std::vector<std::uint8_t> encode(const ChatReportMessage& m);
[[nodiscard]] std::vector<std::uint8_t> encode(const ChatLineMessage& m);
[[nodiscard]] Result<ChatSayMessage> decodeChatSay(std::span<const std::uint8_t> data);
[[nodiscard]] Result<ChatReportMessage> decodeChatReport(std::span<const std::uint8_t> data);
[[nodiscard]] Result<ChatLineMessage> decodeChatLine(std::span<const std::uint8_t> data);
// A script message (MessageType::ToServer or ToPlayer).
[[nodiscard]] std::vector<std::uint8_t> encodeScriptMessage(MessageType type, const scripting::RemoteMessage& m);
[[nodiscard]] std::vector<std::uint8_t> encode(const StoreResultMessage& m);
[[nodiscard]] std::vector<std::uint8_t> encode(const VibrateMessage& m);
// Writes the type byte and header; the caller appends the body.
void writeSnapshotHeader(ByteWriter& w, const SnapshotHeader& h);

// The type of a message, or nullopt for an empty or unknown one.
[[nodiscard]] std::optional<MessageType> messageType(std::span<const std::uint8_t> data);

[[nodiscard]] Result<HelloMessage> decodeHello(std::span<const std::uint8_t> data);
[[nodiscard]] Result<InputMessage> decodeInput(std::span<const std::uint8_t> data);
[[nodiscard]] Result<WelcomeMessage> decodeWelcome(std::span<const std::uint8_t> data);
[[nodiscard]] Result<RejectMessage> decodeReject(std::span<const std::uint8_t> data);
[[nodiscard]] Result<SoundsMessage> decodeSounds(std::span<const std::uint8_t> data);
[[nodiscard]] Result<StorePromptMessage> decodeStorePrompt(std::span<const std::uint8_t> data);
[[nodiscard]] Result<StoreAnswerMessage> decodeStoreAnswer(std::span<const std::uint8_t> data);
// Also checks the limits (scripting::checkRemoteMessage).
[[nodiscard]] Result<scripting::RemoteMessage> decodeScriptMessage(std::span<const std::uint8_t> data, MessageType type);
[[nodiscard]] Result<StoreResultMessage> decodeStoreResult(std::span<const std::uint8_t> data);
[[nodiscard]] Result<VibrateMessage> decodeVibrate(std::span<const std::uint8_t> data);
// Reads the type byte and header; `reader` is left at the body.
[[nodiscard]] Result<SnapshotHeader> readSnapshotHeader(ByteReader& reader);

// Player names: printable ASCII (the in-game font), trimmed, at most
// runtime::kMaxPlayerNameLength characters. Empty if nothing is left.
[[nodiscard]] std::string sanitizePlayerName(std::string_view name);

} // namespace px::net
