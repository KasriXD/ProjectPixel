#include "TextFilter.hpp"

namespace px::platform {

namespace {

bool isAlnum(unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c >= 0x80; }

// A byte as part of a word, or 0 for a separator. `next` is the byte after it (0 at the end).
char wordByte(unsigned char c, unsigned char next) {
    if (c >= 'A' && c <= 'Z') return static_cast<char>(c - 'A' + 'a');
    if ((c >= 'a' && c <= 'z') || c >= 0x80) return static_cast<char>(c);
    switch (c) {
        case '0': return 'o';
        case '1': return 'i';
        case '3': return 'e';
        case '4': return 'a';
        case '5': return 's';
        case '7': return 't';
        default: break;
    }
    if (c >= '0' && c <= '9') return static_cast<char>(c);
    // Signs used for letters, when a letter follows ("b!t", "@ss"; not "wow!").
    if (isAlnum(next)) {
        if (c == '@') return 'a';
        if (c == '$') return 's';
        if (c == '!') return 'i';
    }
    return 0;
}

} // namespace

namespace {

struct Word {
    std::string text;
    bool spelled = false; // joined from single letters: a word may start anywhere in it ("a b a d" has "bad")
};

std::vector<Word> splitWords(std::string_view text);

} // namespace

std::vector<std::string> TextFilter::words(std::string_view text) {
    std::vector<std::string> out;
    for (auto& w : splitWords(text)) out.push_back(std::move(w.text));
    return out;
}

namespace {

std::vector<Word> splitWords(std::string_view text) {
    std::vector<std::string> raw;
    std::string current;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        const auto next = i + 1 < text.size() ? static_cast<unsigned char>(text[i + 1]) : static_cast<unsigned char>(0);
        if (const char w = wordByte(c, next); w != 0) {
            current += w;
        } else if (!current.empty()) {
            raw.push_back(std::move(current));
            current.clear();
        }
    }
    if (!current.empty()) raw.push_back(std::move(current));

    // Runs of single letters become one word: "b a d" -> "bad".
    std::vector<Word> out;
    for (std::size_t i = 0; i < raw.size();) {
        if (raw[i].size() == 1) {
            std::size_t j = i;
            std::string joined;
            while (j < raw.size() && raw[j].size() == 1) joined += raw[j++];
            out.push_back({std::move(joined), j - i > 1});
            i = j;
        } else {
            out.push_back({std::move(raw[i++]), false});
        }
    }
    return out;
}

} // namespace

void TextFilter::add(std::string_view list) {
    std::size_t start = 0;
    while (start <= list.size()) {
        auto end = list.find('\n', start);
        if (end == std::string_view::npos) end = list.size();
        std::string_view line = list.substr(start, end - start);
        start = end + 1;
        if (const auto hash = line.find('#'); hash != std::string_view::npos) line = line.substr(0, hash);
        while (!line.empty() && (line.back() == ' ' || line.back() == '\t' || line.back() == '\r')) line.remove_suffix(1);
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.remove_prefix(1);
        if (line.empty()) continue;
        Entry entry;
        entry.original = std::string(line);
        if (line.back() == '*') {
            entry.prefix = true;
            line.remove_suffix(1);
        }
        entry.words = words(line);
        if (entry.words.empty()) continue;
        m_entries.push_back(std::move(entry));
        if (start > list.size()) break;
    }
}

std::optional<std::string> TextFilter::find(std::string_view text) const {
    if (m_entries.empty()) return std::nullopt;
    const auto found = splitWords(text);
    const auto same = [](std::string_view have, const std::string& want, bool prefix) {
        return prefix ? have.starts_with(want) : have == want;
    };
    for (const auto& entry : m_entries) {
        const std::size_t n = entry.words.size();
        if (found.size() < n) continue;
        for (std::size_t i = 0; i + n <= found.size(); ++i) {
            bool match = true;
            for (std::size_t k = 0; k < n && match; ++k) {
                const bool prefix = k + 1 == n && entry.prefix;
                const Word& have = found[i + k];
                match = same(have.text, entry.words[k], prefix);
                // A spelled-out first word may start after other single letters.
                if (!match && k == 0 && have.spelled) {
                    for (std::size_t from = 1; from < have.text.size() && !match; ++from) {
                        match = same(std::string_view(have.text).substr(from), entry.words[k], prefix);
                    }
                }
            }
            if (match) return entry.original;
        }
    }
    return std::nullopt;
}

} // namespace px::platform
