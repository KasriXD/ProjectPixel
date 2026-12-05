#include "px/net/Protocol.hpp"

#include "px/project/Project.hpp"

#include "px/net/ConnectToken.hpp"

#include "px/net/Transport.hpp"

#include <algorithm>
#include <cmath>
#include <bit>
#include <format>

namespace px::net {

namespace {

ByteWriter start(MessageType type) {
    ByteWriter w;
    w.u8(static_cast<std::uint8_t>(type));
    return w;
}

Error malformed(std::string_view what) {
    return Error{ErrorCode::InvalidData, std::format("Malformed {} message", what)};
}

// Checks the type byte and returns a reader positioned after it.
std::optional<ByteReader> open(std::span<const std::uint8_t> data, MessageType type) {
    if (data.empty() || data[0] != static_cast<std::uint8_t>(type)) return std::nullopt;
    ByteReader r(data);
    (void)r.u8();
    return r;
}

} // namespace

const char* describeReason(DisconnectReason reason) {
    switch (reason) {
        case DisconnectReason::None: return "disconnected";
        case DisconnectReason::VersionMismatch: return "the server runs a different version of the engine";
        case DisconnectReason::ContentMismatch: return "your copy of the game differs from the server's";
        case DisconnectReason::ServerFull: return "the server is full";
        case DisconnectReason::BadMessage: return "the connection sent data the other side could not read";
        case DisconnectReason::Kicked: return "removed from the game by the server";
        case DisconnectReason::ShuttingDown: return "the server shut down";
        case DisconnectReason::Timeout: return "the connection timed out";
        case DisconnectReason::Left: return "left the game";
        case DisconnectReason::NotAuthorized: return "the server did not accept the join ticket";
        case DisconnectReason::DataUnavailable: return "your saved data could not be loaded";
        case DisconnectReason::ServerUnverified:
            return "the server could not prove it is the one you were sent to (someone may be in between)";
        case DisconnectReason::NotShared: return "the server does not give its game to players who do not have it";
    }
    return "disconnected";
}

std::string describeDisconnect(std::uint32_t code) {
    if (code == kReasonRefused) return "could not connect (no server there, or it is full)";
    if (code == kReasonLost) return "the connection was lost";
    if (code <= static_cast<std::uint32_t>(DisconnectReason::NotShared)) {
        return describeReason(static_cast<DisconnectReason>(code));
    }
    return std::format("disconnected (code {})", code);
}

std::vector<std::uint8_t> encode(const HelloMessage& m) {
    ByteWriter w = start(MessageType::Hello);
    w.u32(kProtocolMagic);
    w.u16(m.protocol);
    w.string(m.engineVersion);
    w.u64(m.contentHash);
    w.string(m.playerName);
    if (m.protocol >= 2) w.string(m.token);
    if (m.protocol >= 5) w.string(m.avatar);
    if (m.protocol >= 10) w.string(m.resumeKey);
    return std::move(w.data());
}

std::vector<std::uint8_t> encode(const InputMessage& m) {
    ByteWriter w = start(MessageType::Input);
    w.varint(m.ackEpoch);
    w.varint(m.ackTick);
    w.varint(m.lastSequence);
    w.varint(m.frames.size());
    for (const runtime::InputFrame& f : m.frames) {
        w.varint(f.held);
        w.varint(f.pressed);
        w.u8(static_cast<std::uint8_t>(f.moveX));
        w.u8(static_cast<std::uint8_t>(f.moveY));
    }
    return std::move(w.data());
}

std::vector<std::uint8_t> encodeGoodbye() { return std::move(start(MessageType::Goodbye).data()); }

std::vector<std::uint8_t> encode(const WelcomeMessage& m) {
    ByteWriter w = start(MessageType::Welcome);
    w.u16(m.player);
    w.u16(m.tickRate);
    w.u16(m.snapshotInterval);
    w.string(m.serverName);
    w.string(m.resumeKey);
    w.boolean(m.resumed);
    return std::move(w.data());
}

std::vector<std::uint8_t> encode(const AwayMessage& m) {
    ByteWriter w = start(MessageType::Away);
    w.boolean(m.away);
    return std::move(w.data());
}

Result<AwayMessage> decodeAway(std::span<const std::uint8_t> data) {
    auto r = open(data, MessageType::Away);
    if (!r) return malformed("away message");
    AwayMessage m;
    m.away = r->boolean();
    if (!r->ok() || !r->atEnd()) return malformed("away message");
    return m;
}

std::vector<std::uint8_t> encode(const RejectMessage& m) {
    ByteWriter w = start(MessageType::Reject);
    w.u8(static_cast<std::uint8_t>(m.reason));
    w.string(m.text);
    return std::move(w.data());
}

std::vector<std::uint8_t> encode(const SoundsMessage& m) {
    ByteWriter w = start(MessageType::Sounds);
    w.varint(m.tick);
    const std::size_t n = std::min(m.sounds.size(), kMaxSoundsPerMessage);
    w.varint(n);
    for (std::size_t i = 0; i < n; ++i) {
        const NetSound& s = m.sounds[i];
        w.guid(s.sound.guid);
        w.f32(s.volume);
        w.f32(s.pitch);
        w.varint(s.entity);
        w.boolean(s.position.has_value());
        if (s.position) {
            w.f32(s.position->x);
            w.f32(s.position->y);
        }
    }
    return std::move(w.data());
}

void writeSnapshotHeader(ByteWriter& w, const SnapshotHeader& h) {
    w.u8(static_cast<std::uint8_t>(MessageType::Snapshot));
    w.varint(h.epoch);
    w.varint(h.tick);
    w.varint(h.baselineTick);
    w.varint(h.lastInputSequence);
}

std::optional<MessageType> messageType(std::span<const std::uint8_t> data) {
    if (data.empty()) return std::nullopt;
    switch (static_cast<MessageType>(data[0])) {
        case MessageType::Hello:
        case MessageType::Input:
        case MessageType::Goodbye:
        case MessageType::Welcome:
        case MessageType::Reject:
        case MessageType::Snapshot:
        case MessageType::Sounds:
        case MessageType::StoreAnswer:
        case MessageType::ToServer:
        case MessageType::ToPlayer:
        case MessageType::PackageRequest:
        case MessageType::Away:
        case MessageType::PackageData:
        case MessageType::ChatSay:
        case MessageType::ChatReport:
        case MessageType::ChatLine:
        case MessageType::StorePrompt:
        case MessageType::Vibrate:
        case MessageType::StoreResult: return static_cast<MessageType>(data[0]);
    }
    return std::nullopt;
}

Result<HelloMessage> decodeHello(std::span<const std::uint8_t> data) {
    auto r = open(data, MessageType::Hello);
    if (!r) return malformed("hello");
    HelloMessage m;
    const std::uint32_t magic = r->u32();
    m.protocol = r->u16();
    m.engineVersion = r->string(64);
    m.contentHash = r->u64();
    m.playerName = r->string(256);
    // Older clients have no token; the server then reports the version difference.
    if (m.protocol >= 2) m.token = r->string(kMaxConnectTokenLength);
    if (m.protocol >= 5) m.avatar = r->string(400);
    if (m.protocol >= 10) m.resumeKey = r->string(kMaxResumeKeyLength);
    if (!r->ok() || !r->atEnd() || magic != kProtocolMagic) return malformed("hello");
    return m;
}

Result<InputMessage> decodeInput(std::span<const std::uint8_t> data) {
    auto r = open(data, MessageType::Input);
    if (!r) return malformed("input");
    InputMessage m;
    const auto u32 = [&r](std::uint64_t v) {
        if (v > 0xFFFFFFFFULL) r->fail();
        return static_cast<std::uint32_t>(v);
    };
    m.ackEpoch = u32(r->varint());
    m.ackTick = u32(r->varint());
    m.lastSequence = u32(r->varint());
    const std::size_t n = r->count(kMaxInputFramesPerMessage, 4);
    m.frames.resize(n);
    for (runtime::InputFrame& f : m.frames) {
        f.held = u32(r->varint());
        f.pressed = u32(r->varint());
        f.moveX = static_cast<std::int8_t>(r->u8());
        f.moveY = static_cast<std::int8_t>(r->u8());
        f.clampMove(); // never faster than a full push
    }
    if (!r->ok() || !r->atEnd() || n > m.lastSequence) return malformed("input");
    return m;
}

Result<WelcomeMessage> decodeWelcome(std::span<const std::uint8_t> data) {
    auto r = open(data, MessageType::Welcome);
    if (!r) return malformed("welcome");
    WelcomeMessage m;
    m.player = r->u16();
    m.tickRate = r->u16();
    m.snapshotInterval = r->u16();
    m.serverName = r->string(256);
    m.resumeKey = r->string(kMaxResumeKeyLength);
    m.resumed = r->boolean();
    if (!r->ok() || !r->atEnd() || m.player == runtime::kNoPlayer || m.tickRate < 1 || m.tickRate > 240 ||
        m.snapshotInterval < 1 || m.snapshotInterval > 60) {
        return malformed("welcome");
    }
    return m;
}

std::vector<std::uint8_t> encode(const StorePromptMessage& m) {
    ByteWriter w = start(MessageType::StorePrompt);
    w.varint(m.prompt);
    w.string(m.product);
    w.string(m.name);
    w.string(m.description);
    w.varint(static_cast<std::uint64_t>(std::max<std::int64_t>(0, m.price)));
    w.boolean(m.consumable);
    w.boolean(m.test);
    return std::move(w.data());
}

std::vector<std::uint8_t> encode(const StoreAnswerMessage& m) {
    ByteWriter w = start(MessageType::StoreAnswer);
    w.varint(m.prompt);
    w.boolean(m.yes);
    return std::move(w.data());
}

std::vector<std::uint8_t> encode(const ChatSayMessage& m) {
    ByteWriter w = start(MessageType::ChatSay);
    w.string(m.text);
    return std::move(w.data());
}

std::vector<std::uint8_t> encode(const ChatReportMessage& m) {
    ByteWriter w = start(MessageType::ChatReport);
    w.u16(m.player);
    w.string(m.reason);
    return std::move(w.data());
}

std::vector<std::uint8_t> encode(const ChatLineMessage& m) {
    ByteWriter w = start(MessageType::ChatLine);
    w.u8(m.kind);
    w.u16(m.from);
    w.string(m.name);
    w.string(m.text);
    w.u8(m.color.r);
    w.u8(m.color.g);
    w.u8(m.color.b);
    return std::move(w.data());
}

std::vector<std::uint8_t> encode(const PackageRequestMessage& m) {
    ByteWriter w = start(MessageType::PackageRequest);
    w.u32(m.offset);
    w.u32(m.length);
    return std::move(w.data());
}

std::vector<std::uint8_t> encode(const PackageDataMessage& m) {
    ByteWriter w = start(MessageType::PackageData);
    w.u32(m.total);
    w.bytes(m.hash);
    w.u32(m.offset);
    w.u32(static_cast<std::uint32_t>(m.bytes.size()));
    w.bytes(m.bytes);
    return std::move(w.data());
}

Result<PackageRequestMessage> decodePackageRequest(std::span<const std::uint8_t> data) {
    auto r = open(data, MessageType::PackageRequest);
    if (!r) return malformed("game request");
    PackageRequestMessage m;
    m.offset = r->u32();
    m.length = r->u32();
    if (!r->ok() || !r->atEnd() || m.length > kPackagePieceBytes) return malformed("game request");
    return m;
}

Result<PackageDataMessage> decodePackageData(std::span<const std::uint8_t> data) {
    auto r = open(data, MessageType::PackageData);
    if (!r) return malformed("piece of the game");
    PackageDataMessage m;
    m.total = r->u32();
    const auto hash = r->bytes(m.hash.size());
    if (r->ok()) std::copy(hash.begin(), hash.end(), m.hash.begin());
    m.offset = r->u32();
    const std::uint32_t length = r->u32();
    if (!r->ok() || length > kPackagePieceBytes) return malformed("piece of the game");
    const auto bytes = r->bytes(length);
    if (!r->ok() || !r->atEnd() || static_cast<std::uint64_t>(m.offset) + length > m.total) {
        return malformed("piece of the game");
    }
    m.bytes.assign(bytes.begin(), bytes.end());
    return m;
}

Result<ChatSayMessage> decodeChatSay(std::span<const std::uint8_t> data) {
    auto r = open(data, MessageType::ChatSay);
    if (!r) return malformed("chat message");
    ChatSayMessage m;
    m.text = r->string(kMaxChatTypedBytes);
    if (!r->ok() || !r->atEnd()) return malformed("chat message");
    return m;
}

Result<ChatReportMessage> decodeChatReport(std::span<const std::uint8_t> data) {
    auto r = open(data, MessageType::ChatReport);
    if (!r) return malformed("chat report");
    ChatReportMessage m;
    m.player = r->u16();
    m.reason = r->string(kMaxChatReasonBytes);
    if (!r->ok() || !r->atEnd()) return malformed("chat report");
    return m;
}

Result<ChatLineMessage> decodeChatLine(std::span<const std::uint8_t> data) {
    auto r = open(data, MessageType::ChatLine);
    if (!r) return malformed("chat line");
    ChatLineMessage m;
    m.kind = r->u8();
    m.from = r->u16();
    m.name = r->string(64);
    m.text = r->string(kMaxChatTypedBytes);
    m.color.r = r->u8();
    m.color.g = r->u8();
    m.color.b = r->u8();
    if (!r->ok() || !r->atEnd() || m.kind > 2) return malformed("chat line");
    return m;
}

std::vector<std::uint8_t> encodeScriptMessage(MessageType type, const scripting::RemoteMessage& m) {
    ByteWriter w = start(type);
    w.string(m.name);
    if (!m.value) {
        w.u8(0);
    } else if (const auto* number = std::get_if<double>(&*m.value)) {
        w.u8(1);
        w.u64(std::bit_cast<std::uint64_t>(*number));
    } else if (const auto* flag = std::get_if<bool>(&*m.value)) {
        w.u8(2);
        w.boolean(*flag);
    } else if (const auto* text = std::get_if<std::string>(&*m.value)) {
        w.u8(3);
        w.string(*text);
    } else if (const auto* v = std::get_if<Vec2>(&*m.value)) {
        w.u8(4);
        w.f32(v->x);
        w.f32(v->y);
    }
    return std::move(w.data());
}

Result<scripting::RemoteMessage> decodeScriptMessage(std::span<const std::uint8_t> data, MessageType type) {
    auto r = open(data, type);
    if (!r) return malformed("script message");
    scripting::RemoteMessage m;
    m.name = r->string(scripting::kRemoteNameMax);
    switch (r->u8()) {
        case 0: break;
        case 1: m.value = std::bit_cast<double>(r->u64()); break;
        case 2: m.value = r->boolean(); break;
        case 3: m.value = r->string(scripting::kRemoteStringMax); break;
        case 4: {
            const float x = r->f32();
            const float y = r->f32();
            m.value = Vec2{x, y};
            break;
        }
        default: r->fail();
    }
    if (!r->ok() || !r->atEnd()) return malformed("script message");
    if (const std::string problem = scripting::checkRemoteMessage(m); !problem.empty()) {
        return makeError(ErrorCode::InvalidData, "Script message: {}", problem);
    }
    if (const auto* v = m.value ? std::get_if<Vec2>(&*m.value) : nullptr;
        v != nullptr && (!std::isfinite(v->x) || !std::isfinite(v->y))) {
        return makeError(ErrorCode::InvalidData, "Script message: a vector must be finite");
    }
    return m;
}

std::vector<std::uint8_t> encode(const StoreResultMessage& m) {
    ByteWriter w = start(MessageType::StoreResult);
    w.varint(m.prompt);
    w.boolean(m.ok);
    w.string(m.text);
    return std::move(w.data());
}

std::vector<std::uint8_t> encode(const VibrateMessage& m) {
    ByteWriter w = start(MessageType::Vibrate);
    w.u8(static_cast<std::uint8_t>(std::lround(std::clamp(m.strength, 0.0f, 1.0f) * 255.0f)));
    w.u16(static_cast<std::uint16_t>(std::lround(std::clamp(m.seconds, 0.001f, 2.0f) * 1000.0f)));
    return std::move(w.data());
}

Result<VibrateMessage> decodeVibrate(std::span<const std::uint8_t> data) {
    auto r = open(data, MessageType::Vibrate);
    if (!r) return malformed("vibrate");
    VibrateMessage m;
    m.strength = static_cast<float>(r->u8()) / 255.0f;
    const std::uint16_t ms = r->u16();
    if (!r->ok() || !r->atEnd() || ms == 0 || ms > 2000) return malformed("vibrate");
    m.seconds = static_cast<float>(ms) / 1000.0f;
    return m;
}

namespace {
std::uint32_t readPromptId(ByteReader& r) {
    const std::uint64_t v = r.varint();
    if (v == 0 || v > 0xFFFFFFFFULL) r.fail();
    return static_cast<std::uint32_t>(v);
}
} // namespace

Result<StorePromptMessage> decodeStorePrompt(std::span<const std::uint8_t> data) {
    auto r = open(data, MessageType::StorePrompt);
    if (!r) return malformed("store prompt");
    StorePromptMessage m;
    m.prompt = readPromptId(*r);
    m.product = r->string(32);
    m.name = r->string(project::kMaxProductName);
    m.description = r->string(project::kMaxProductDescription);
    const std::uint64_t price = r->varint();
    if (price < 1 || price > static_cast<std::uint64_t>(project::kMaxProductPrice)) r->fail();
    m.price = static_cast<std::int64_t>(price);
    m.consumable = r->boolean();
    m.test = r->boolean();
    if (!r->ok() || !r->atEnd()) return malformed("store prompt");
    return m;
}

Result<StoreAnswerMessage> decodeStoreAnswer(std::span<const std::uint8_t> data) {
    auto r = open(data, MessageType::StoreAnswer);
    if (!r) return malformed("store answer");
    StoreAnswerMessage m;
    m.prompt = readPromptId(*r);
    m.yes = r->boolean();
    if (!r->ok() || !r->atEnd()) return malformed("store answer");
    return m;
}

Result<StoreResultMessage> decodeStoreResult(std::span<const std::uint8_t> data) {
    auto r = open(data, MessageType::StoreResult);
    if (!r) return malformed("store result");
    StoreResultMessage m;
    m.prompt = readPromptId(*r);
    m.ok = r->boolean();
    m.text = r->string(300);
    if (!r->ok() || !r->atEnd()) return malformed("store result");
    return m;
}

Result<RejectMessage> decodeReject(std::span<const std::uint8_t> data) {
    auto r = open(data, MessageType::Reject);
    if (!r) return malformed("reject");
    RejectMessage m;
    m.reason = static_cast<DisconnectReason>(r->u8());
    m.text = r->string(1024);
    if (!r->ok() || !r->atEnd()) return malformed("reject");
    return m;
}

Result<SoundsMessage> decodeSounds(std::span<const std::uint8_t> data) {
    auto r = open(data, MessageType::Sounds);
    if (!r) return malformed("sounds");
    SoundsMessage m;
    const std::uint64_t tick = r->varint();
    if (tick > 0xFFFFFFFFULL) r->fail();
    m.tick = static_cast<std::uint32_t>(tick);
    const std::size_t n = r->count(kMaxSoundsPerMessage, 26);
    m.sounds.resize(n);
    for (NetSound& s : m.sounds) {
        s.sound.guid = r->guid();
        s.volume = std::clamp(r->f32(), 0.0f, 4.0f);
        s.pitch = std::clamp(r->f32(), 0.25f, 4.0f);
        const std::uint64_t entity = r->varint();
        if (entity > 0xFFFFFFFFULL) r->fail();
        s.entity = static_cast<std::uint32_t>(entity);
        if (r->boolean()) {
            const float x = r->f32();
            const float y = r->f32();
            s.position = Vec2{x, y};
        }
    }
    if (!r->ok() || !r->atEnd()) return malformed("sounds");
    return m;
}

Result<SnapshotHeader> readSnapshotHeader(ByteReader& r) {
    if (r.u8() != static_cast<std::uint8_t>(MessageType::Snapshot)) return malformed("snapshot");
    SnapshotHeader h;
    const auto u32 = [&r](std::uint64_t v) {
        if (v > 0xFFFFFFFFULL) r.fail();
        return static_cast<std::uint32_t>(v);
    };
    h.epoch = u32(r.varint());
    h.tick = u32(r.varint());
    h.baselineTick = u32(r.varint());
    h.lastInputSequence = u32(r.varint());
    if (!r.ok() || h.tick == 0 || h.baselineTick >= h.tick) return malformed("snapshot");
    return h;
}

std::string sanitizePlayerName(std::string_view name) {
    std::string out;
    for (const char c : name) {
        if (out.size() >= runtime::kMaxPlayerNameLength) break;
        const auto u = static_cast<unsigned char>(c);
        if (u >= 0x20 && u < 0x7f) out += c;
    }
    const auto first = out.find_first_not_of(' ');
    if (first == std::string::npos) return {};
    const auto last = out.find_last_not_of(' ');
    return out.substr(first, last - first + 1);
}

} // namespace px::net
