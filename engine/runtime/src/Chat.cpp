#include "px/runtime/Chat.hpp"

#include <algorithm>

namespace px::runtime {

std::string cleanChat(const TextFilter& filter, std::string_view text) {
    std::string out;
    out.reserve(std::min(text.size(), kChatMaxBytes));
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        const bool space = u < 0x20 || u == 0x7F || c == ' ';
        if (space) {
            if (!out.empty() && out.back() != ' ') out += ' ';
        } else {
            out += c;
        }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.size() > kChatMaxBytes) {
        std::size_t cut = kChatMaxBytes;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) --cut; // not inside a character
        out.resize(cut);
    }
    out = hideContactDetails(filter.censor(out));
    // A message that is nothing but hidden characters and spaces still goes: others see that something was hidden.
    return out;
}

bool ChatRateLimit::allow(double now) {
    while (!m_times.empty() && now - m_times.front() >= kChatWindowSeconds) m_times.pop_front();
    if (static_cast<int>(m_times.size()) >= kChatBurst) return false;
    m_times.push_back(now);
    return true;
}

std::string chatRefusal(const project::ChatSettings& settings, std::string_view text) {
    switch (settings.mode) {
        case project::ChatMode::Off: return "Chat is off in this game";
        case project::ChatMode::Phrases: {
            const auto& phrases = project::chatPhrases(settings);
            if (std::find(phrases.begin(), phrases.end(), text) == phrases.end()) {
                return "In this game you can only use the quick phrases";
            }
            return {};
        }
        case project::ChatMode::Free: return {};
    }
    return {};
}

} // namespace px::runtime
