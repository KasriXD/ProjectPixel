// The chat box in games (docs/chat.md): the last lines over the game, a box
// to type in (Enter), the quick phrases (Tab), and what to do about a player
// (click their name: mute or report). The server (or the session, playing
// alone) checks, cleans and limits what is said; this only shows it.
#include "PlayerApp.hpp"

#include "px/core/Log.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <format>

namespace px::player {

namespace {

constexpr double kChatShownSeconds = 10.0;  // a closed chat shows a line this long
constexpr std::size_t kChatKeptLines = 50;
constexpr std::size_t kChatDraftBytes = 200;
constexpr float kLine = 10.0f;               // the built-in font's line height
constexpr Color kChatBack{10, 8, 24, 160};
constexpr Color kChatPanel{20, 16, 40, 225};
constexpr Color kChatShadow{30, 24, 40, 200};
constexpr Color kChatAccent{255, 236, 140, 255};
constexpr Color kGameLine{255, 214, 102, 255};
constexpr Color kNoteLine{176, 176, 196, 255};

std::string lowered(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// Drops the last character (not byte) of UTF-8 text.
void dropLastCharacter(std::string& s) {
    if (s.empty()) return;
    std::size_t cut = s.size() - 1;
    while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) --cut;
    s.resize(cut);
}

bool inside(const Rect& r, Vec2 p) { return p.x >= r.x && p.y >= r.y && p.x < r.x + r.w && p.y < r.y + r.h; }

} // namespace

bool PlayerApp::chatAllowed() const { return m_game.manifest.settings.chat.mode != project::ChatMode::Off; }

bool PlayerApp::freeChat() const { return m_game.manifest.settings.chat.mode == project::ChatMode::Free; }

void PlayerApp::openChat(bool phrases) {
    if (!chatAllowed()) return;
    m_chatOpen = true;
    m_chatPhrases = phrases || !freeChat();
    m_chatPhrase = 0;
    if (!m_chatPhrases) m_platform->startTyping();
}

void PlayerApp::closeChat() {
    m_chatOpen = false;
    m_chatPhrases = false;
    m_chatDraft.clear();
    m_platform->stopTyping();
    // Nothing typed or clicked reaches the game.
    m_platform->clearPressedKeys();
    m_platform->clearTaps();
    m_platform->clearClicks();
}

void PlayerApp::addChatLine(runtime::ChatLine line, double now) {
    if (line.kind == runtime::ChatKind::Player && line.from != runtime::kNoPlayer &&
        std::find(m_muted.begin(), m_muted.end(), line.from) != m_muted.end()) {
        return; // muted: not shown, not kept
    }
    log::info("Chat: {}{}{}", line.name, line.name.empty() ? "" : ": ", line.text);
    m_chatLines.push_back({std::move(line), now});
    while (m_chatLines.size() > kChatKeptLines) m_chatLines.pop_front();
}

void PlayerApp::chatNote(std::string text, double now) {
    runtime::ChatLine line;
    line.kind = runtime::ChatKind::Notice;
    line.text = std::move(text);
    line.color = kNoteLine;
    addChatLine(std::move(line), now);
}

void PlayerApp::collectChat(double now) {
    if (networked()) {
        for (auto& line : m_net->takeChat()) addChatLine(std::move(line), now);
    } else if (m_session) {
        for (auto& d : m_session->takeChat()) addChatLine(std::move(d.line), now);
    }
    // --say: once the game is going.
    if (!m_options.say.empty() && !m_saidOnJoin &&
        (!networked() || (m_net->status() == net::GameClient::Status::Playing && m_net->loaded()))) {
        m_saidOnJoin = true;
        submitChat(m_options.say, now);
    }
}

std::optional<runtime::PlayerId> PlayerApp::playerNamed(std::string_view name) const {
    const std::string want = lowered(name);
    if (networked()) {
        for (const auto& p : m_net->game().players) {
            if (lowered(p.name) == want && p.id != m_net->player()) return p.id;
        }
    }
    for (auto it = m_chatLines.rbegin(); it != m_chatLines.rend(); ++it) {
        if (it->line.kind == runtime::ChatKind::Player && lowered(it->line.name) == want && it->line.from != 0) {
            return it->line.from;
        }
    }
    return std::nullopt;
}

void PlayerApp::submitChat(const std::string& text, double now) {
    if (text.empty()) return;
    if (text.front() == '/') {
        runChatCommand(text, now);
        return;
    }
    if (networked()) {
        m_net->say(text); // a refusal comes back as a note
    } else if (m_session) {
        if (const px::Status said = m_session->say(runtime::kNoPlayer, text); !said) chatNote(said.error().message, now);
    }
}

void PlayerApp::runChatCommand(const std::string& text, double now) {
    // "/mute Name", "/unmute Name", "/report Name why", "/help".
    std::string command = text.substr(1);
    std::string rest;
    if (const auto space = command.find(' '); space != std::string::npos) {
        rest = command.substr(space + 1);
        command.resize(space);
    }
    command = lowered(command);
    std::string name = rest;
    std::string why;
    if (const auto space = rest.find(' '); space != std::string::npos) {
        name = rest.substr(0, space);
        why = rest.substr(space + 1);
    }
    if (command == "mute" || command == "unmute" || command == "report") {
        const auto who = playerNamed(name);
        if (!who) {
            chatNote(name.empty() ? std::format("Say who: /{} Name", command)
                                  : std::format("Nobody here is called {}", name),
                     now);
            return;
        }
        if (command == "mute") {
            if (std::find(m_muted.begin(), m_muted.end(), *who) == m_muted.end()) m_muted.push_back(*who);
            std::erase_if(m_chatLines, [&](const ShownChatLine& l) {
                return l.line.kind == runtime::ChatKind::Player && l.line.from == *who;
            });
            chatNote(std::format("You muted {}: you will not see what they say in this game", name), now);
        } else if (command == "unmute") {
            std::erase(m_muted, *who);
            chatNote(std::format("You see what {} says again", name), now);
        } else if (networked()) {
            m_net->reportChat(*who, why.empty() ? std::string("Reported from the chat box") : why);
        }
        return;
    }
    if (command == "help") {
        chatNote("/mute Name, /unmute Name, /report Name why. Click a name for the same.", now);
        return;
    }
    // Anything else starting with "/" is for the game's scripts (Chat.onMessage).
    if (networked()) {
        m_net->say(text);
    } else if (m_session) {
        if (const px::Status said = m_session->say(runtime::kNoPlayer, text); !said) chatNote(said.error().message, now);
    }
}

Rect PlayerApp::chatButton() const {
    const bool objective = !hudState().objective.empty();
    return {4, objective ? 17.0f : 4.0f, 34, 11};
}

bool PlayerApp::chatOnTop() const {
    return m_chatOpen && !m_chatPhrases &&
           (platform::SdlPlatform::hasScreenKeyboard() || m_platform->screenKeyboardShown() || m_options.touch);
}

Rect PlayerApp::chatSendButton() const {
    const Vec2i res = uiScreen();
    return {static_cast<float>(res.x) - 4 - 40, 4, 40, 12};
}

Rect PlayerApp::chatInputBox() const {
    const Vec2i res = uiScreen();
    if (chatOnTop()) return {4, 4, static_cast<float>(res.x) - 8 - 44, 12};
    return {4, static_cast<float>(res.y) - 15, static_cast<float>(res.x) - 8, 12};
}

void PlayerApp::handleChatInput(double now) {
    if (m_menuOpen || m_storeAsk || !chatAllowed()) {
        if (m_chatOpen) closeChat();
        return;
    }
    // Typing.
    if (m_chatOpen && !m_chatPhrases) {
        auto typed = m_platform->takeTyped();
        if (typed.keyboardClosed) {
            // The phone's keyboard was put away: the chat closes (as Esc does).
            closeChat();
            return;
        }
        for (int i = 0; i < typed.backspaces; ++i) dropLastCharacter(m_chatDraft);
        for (const char c : typed.text) {
            if (static_cast<unsigned char>(c) >= 0x20 && m_chatDraft.size() < kChatDraftBytes) m_chatDraft += c;
        }
        while (m_chatDraft.size() > kChatDraftBytes) dropLastCharacter(m_chatDraft);
        const Rect box = chatInputBox();
        m_platform->setTypingArea(ui().toGame(box), ui().toGame(Vec2{box.x + 3, 0}).x);
    }
    // Pointing: a name, a phrase, the chat button.
    std::vector<Vec2> points = m_platform->taps();
    points.insert(points.end(), m_platform->clicks().begin(), m_platform->clicks().end());
    if (points.empty()) return;
    bool used = false;
    for (const Vec2 gamePoint : points) {
        const Vec2 p = toUi(gamePoint);
        if (chatOnTop() && inside(chatSendButton(), p)) {
            handleChatKey(SDL_SCANCODE_RETURN); // Send, as Enter
            used = true;
            break;
        }
        if (m_chatPick) {
            // The buttons of the MUTE / REPORT / CANCEL panel.
            const Vec2i res = uiScreen();
            const float cx = static_cast<float>(res.x) * 0.5f;
            const float y = static_cast<float>(res.y) * 0.5f + 4;
            for (int i = 0; i < 3; ++i) {
                const Rect b{cx - 87 + static_cast<float>(i) * 60, y, 54, 14};
                if (inside(b, p)) {
                    m_chatPickChoice = i;
                    handleChatKey(SDL_SCANCODE_RETURN);
                }
            }
            used = true;
            break;
        }
        if (m_chatOpen) {
            for (const auto& spot : m_chatNameSpots) {
                if (inside(spot.area, p)) {
                    m_chatPick = spot.player;
                    m_chatPickName = spot.name;
                    m_chatPickChoice = 0;
                    used = true;
                }
            }
            if (m_chatPhrases && !used) {
                const auto& phrases = project::chatPhrases(m_game.manifest.settings.chat);
                const Rect box = chatInputBox();
                const float top = box.y - 4 - static_cast<float>(phrases.size()) * kLine;
                const int row = static_cast<int>(std::floor((p.y - top) / kLine));
                if (p.x < box.x + 140 && row >= 0 && row < static_cast<int>(phrases.size())) {
                    submitChat(phrases[static_cast<std::size_t>(row)], now);
                    closeChat();
                }
            }
            used = true;
            break;
        }
        if (touchVisible() && inside(chatButton(), p)) {
            openChat(false);
            used = true;
            break;
        }
    }
    if (used) {
        m_platform->clearTaps();
        m_platform->clearClicks();
    }
}

bool PlayerApp::handleChatKey(int scancode) {
    const auto key = static_cast<SDL_Scancode>(scancode);
    if (m_chatPick) {
        switch (key) {
            case SDL_SCANCODE_LEFT: m_chatPickChoice = (m_chatPickChoice + 2) % 3; break;
            case SDL_SCANCODE_RIGHT:
            case SDL_SCANCODE_TAB: m_chatPickChoice = (m_chatPickChoice + 1) % 3; break;
            case SDL_SCANCODE_ESCAPE:
            case SDL_SCANCODE_AC_BACK: m_chatPick.reset(); break;
            case SDL_SCANCODE_RETURN:
            case SDL_SCANCODE_KP_ENTER:
            case SDL_SCANCODE_SPACE: {
                const double now = m_platform->secondsSinceStart();
                const bool muted = std::find(m_muted.begin(), m_muted.end(), *m_chatPick) != m_muted.end();
                if (m_chatPickChoice == 0) {
                    runChatCommand(std::format("/{} {}", muted ? "unmute" : "mute", m_chatPickName), now);
                } else if (m_chatPickChoice == 1) {
                    runChatCommand(std::format("/report {}", m_chatPickName), now);
                }
                m_chatPick.reset();
                break;
            }
            default: break;
        }
        return true;
    }
    if (!m_chatOpen) {
        if (m_menuOpen || m_storeAsk || !chatAllowed()) return false;
        if (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER) {
            openChat(false);
            return true;
        }
        if (key == SDL_SCANCODE_TAB) {
            openChat(true);
            return true;
        }
        return false;
    }
    const auto& phrases = project::chatPhrases(m_game.manifest.settings.chat);
    switch (key) {
        case SDL_SCANCODE_ESCAPE:
        case SDL_SCANCODE_AC_BACK: closeChat(); break;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER: {
            const double now = m_platform->secondsSinceStart();
            if (m_chatPhrases) {
                if (!phrases.empty()) submitChat(phrases[static_cast<std::size_t>(m_chatPhrase) % phrases.size()], now);
            } else {
                // What was typed this frame belongs to the message.
                auto typed = m_platform->takeTyped();
                for (int i = 0; i < typed.backspaces; ++i) dropLastCharacter(m_chatDraft);
                m_chatDraft += typed.text;
                m_chatDraft += m_platform->composing(); // a word the phone's keyboard was still putting together
                submitChat(m_chatDraft, now);
            }
            closeChat();
            break;
        }
        case SDL_SCANCODE_TAB:
            if (freeChat()) {
                m_chatPhrases = !m_chatPhrases;
                if (m_chatPhrases) {
                    m_platform->stopTyping();
                } else {
                    m_platform->startTyping();
                }
            }
            break;
        case SDL_SCANCODE_UP:
            if (m_chatPhrases && !phrases.empty()) {
                m_chatPhrase = (m_chatPhrase + static_cast<int>(phrases.size()) - 1) % static_cast<int>(phrases.size());
            }
            break;
        case SDL_SCANCODE_DOWN:
            if (m_chatPhrases && !phrases.empty()) m_chatPhrase = (m_chatPhrase + 1) % static_cast<int>(phrases.size());
            break;
        case SDL_SCANCODE_F1:
        case SDL_SCANCODE_F2:
        case SDL_SCANCODE_F5: return false; // still work while typing
        default: break;
    }
    return true; // typing keys do not move the character or restart the level
}

void PlayerApp::drawChat() {
    m_chatNameSpots.clear();
    auto& r = ui();
    const Vec2i res = uiScreen();
    const float width = static_cast<float>(res.x);
    const float height = static_cast<float>(res.y);
    // The built-in pixel font, with the game's fallback fonts for letters it
    // lacks (players write in their own languages, docs/text.md#fallback-fonts).
    const float screen = std::max(m_uiScale.screenPerPixel, 1.0f);
    const auto fontFor = [&](std::string_view text) { return m_fonts->get({}, 0.0f, screen, text); };
    const auto measure = [&](std::string_view text, const render::TextLayoutOptions& options) {
        return render::layoutText(*fontFor(text).data, text, options);
    };
    const double now = m_platform->secondsSinceStart();
    const float wrap = std::min(width - 16, 260.0f);

    const auto draw = [&](Vec2 at, std::string_view text, Color color, float wrapWidth) {
        render::TextLayoutOptions options;
        options.wrapWidth = wrapWidth;
        const render::LoadedFont loaded = fontFor(text);
        const render::TextLayout layout = render::layoutText(*loaded.data, text, options);
        scene::Text style;
        style.color = color;
        style.shadow = kChatShadow;
        render::drawTextLayout(r, loaded, layout, style, at, 1.0f);
        return layout;
    };

    // The touch screen's chat button.
    if (!m_chatOpen && touchVisible() && chatAllowed() && !m_menuOpen) {
        const Rect b = chatButton();
        r.fillRect(b, kChatBack);
        r.drawRect(b, kChatAccent);
        draw({b.x + 2, b.y + 2}, "Chat", colors::white, 0);
    }

    // Which lines show: closed, the recent ones; open, the last few whatever their age.
    const std::size_t maxLines = m_chatOpen ? 7 : 4;
    std::vector<const ShownChatLine*> shown;
    for (auto it = m_chatLines.rbegin(); it != m_chatLines.rend() && shown.size() < maxLines; ++it) {
        if (!m_chatOpen && now - it->at > kChatShownSeconds) break;
        shown.push_back(&*it);
    }
    std::reverse(shown.begin(), shown.end());
    const Rect box = chatInputBox();
    const bool onTop = chatOnTop();
    float bottom = m_chatOpen ? box.y - 3 : height - 26;
    if (m_chatOpen && m_chatPhrases) {
        bottom -= static_cast<float>(project::chatPhrases(m_game.manifest.settings.chat).size()) * kLine + 4;
    }
    // Laid out bottom-up so the newest is nearest the box.
    struct Placed {
        const ShownChatLine* line;
        std::string full;
        std::string prefix;
        float h;
    };
    std::vector<Placed> placed;
    float total = 0;
    for (const ShownChatLine* l : shown) {
        const std::string prefix = l->line.name.empty() ? std::string() : l->line.name + ": ";
        const std::string full = prefix + l->line.text;
        render::TextLayoutOptions options;
        options.wrapWidth = wrap;
        const float h = static_cast<float>(std::max(1, measure(full, options).lines)) * kLine;
        placed.push_back({l, full, prefix, h});
        total += h;
    }
    // Under the box when it is at the top of the screen, above it otherwise.
    float y = onTop ? box.y + box.h + 4 : bottom - total;
    if (m_chatOpen && !placed.empty()) r.fillRect({2, y - 2, wrap + 8, total + 3}, kChatBack);
    for (const Placed& p : placed) {
        if (!m_chatOpen) r.fillRect({2, y, wrap + 8, p.h}, kChatBack);
        const runtime::ChatLine& line = p.line->line;
        const Color textColor = line.kind == runtime::ChatKind::Game     ? kGameLine
                                : line.kind == runtime::ChatKind::Notice ? kNoteLine
                                                                         : colors::white;
        draw({6, y}, p.full, textColor, wrap);
        if (!p.prefix.empty()) {
            // The name again, in the speaker's colour, over the same letters.
            const auto nameLayout = draw({6, y}, p.prefix, line.color, 0);
            if (line.kind == runtime::ChatKind::Player && line.from != runtime::kNoPlayer &&
                (!networked() || line.from != m_net->player())) {
                m_chatNameSpots.push_back({{6, y, nameLayout.size.x, kLine}, line.from, line.name});
            }
        }
        y += p.h;
    }

    if (m_chatOpen) {
        if (m_chatPhrases) {
            const auto& phrases = project::chatPhrases(m_game.manifest.settings.chat);
            const float top = box.y - 4 - static_cast<float>(phrases.size()) * kLine;
            r.fillRect({box.x, top - 2, 140, static_cast<float>(phrases.size()) * kLine + 3}, kChatPanel);
            for (std::size_t i = 0; i < phrases.size(); ++i) {
                const bool chosen = static_cast<int>(i) == m_chatPhrase;
                const float rowY = top + static_cast<float>(i) * kLine;
                if (chosen) r.fillRect({box.x, rowY - 1, 140, kLine}, Color{80, 70, 30, 255});
                draw({box.x + 4, rowY}, phrases[i], chosen ? kChatAccent : colors::white, 0);
            }
        }
        // At the top it covers the game's own text there: solid.
        if (onTop) r.fillRect({0, 0, width, box.y + box.h + 2}, Color{16, 14, 26, 255});
        r.fillRect(box, kChatPanel);
        r.drawRect(box, kChatAccent);
        std::string shownDraft;
        if (m_chatPhrases) {
            shownDraft = freeChat() ? "Up/Down, Enter. Tab: type" : "Up/Down, then Enter";
        } else {
            shownDraft = m_chatDraft;
            // Only the end of a long draft fits.
            const std::size_t fits = static_cast<std::size_t>(std::max(4.0f, (box.w - 12) / 8.0f));
            std::size_t letters = 0;
            for (const char c : shownDraft) letters += (static_cast<unsigned char>(c) & 0xC0) != 0x80 ? 1 : 0;
            while (letters > fits) {
                std::size_t first = 1;
                while (first < shownDraft.size() && (static_cast<unsigned char>(shownDraft[first]) & 0xC0) == 0x80) ++first;
                shownDraft.erase(0, first);
                --letters;
            }
            // The word the keyboard is still putting together, underlined.
            const std::string& composing = m_platform->composing();
            const std::size_t composeAt = shownDraft.size();
            shownDraft += composing;
            if (static_cast<long long>(now * 2.0) % 2 == 0) shownDraft += "_";
            if (m_chatDraft.empty() && composing.empty() && shownDraft.size() <= 1) {
                shownDraft = onTop ? "Type, then Send" : freeChat() ? "Type, then Enter. Tab: phrases" : shownDraft;
            } else if (!composing.empty()) {
                render::TextLayoutOptions plain;
                const float before = measure(shownDraft.substr(0, composeAt), plain).size.x;
                const float word = measure(composing, plain).size.x;
                r.fillRect({box.x + 3 + before, box.y + box.h - 2, std::max(2.0f, word), 1}, kChatAccent);
            }
        }
        draw({box.x + 3, box.y + 2}, shownDraft,
             m_chatDraft.empty() && m_platform->composing().empty() && !m_chatPhrases ? kNoteLine : colors::white, 0);
        if (onTop) {
            const Rect send = chatSendButton();
            r.fillRect(send, kChatAccent);
            draw({send.x + 4, send.y + 2}, "Send", Color{27, 22, 6, 255}, 0);
        }
    }

    if (m_chatPick) {
        const float cx = width * 0.5f;
        const Rect panel{cx - 92, height * 0.5f - 20, 184, 44};
        r.fillRect(panel, kChatPanel);
        r.drawRect(panel, kChatAccent);
        draw({panel.x + 6, panel.y + 6}, m_chatPickName, colors::white, 0);
        const bool muted = std::find(m_muted.begin(), m_muted.end(), *m_chatPick) != m_muted.end();
        const char* labels[3] = {muted ? "Unmute" : "Mute", "Report", "Cancel"};
        for (int i = 0; i < 3; ++i) {
            const Rect b{cx - 87 + static_cast<float>(i) * 60, height * 0.5f + 4, 54, 14};
            const bool chosen = i == m_chatPickChoice;
            r.fillRect(b, chosen ? kChatAccent : Color{20, 20, 30, 220});
            r.drawRect(b, kChatAccent);
            draw({b.x + 4, b.y + 3}, labels[i], chosen ? Color{27, 22, 6, 255} : colors::white, 0);
        }
    }
}

} // namespace px::player
