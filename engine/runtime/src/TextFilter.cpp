#include "px/runtime/TextFilter.hpp"

#include "RuntimeFiles.hpp"

#include <algorithm>
#include <array>
#include <cctype>

namespace px::runtime {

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

struct Word {
    std::string text;
    bool spelled = false;             // joined from single letters: a word may start anywhere in it ("a b a d" has "bad")
    std::size_t begin = 0;            // byte offsets in the text
    std::size_t end = 0;
    std::vector<std::size_t> letters; // spelled: where each letter is
};

std::vector<Word> splitWords(std::string_view text) {
    std::vector<Word> raw;
    Word current;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        const auto next = i + 1 < text.size() ? static_cast<unsigned char>(text[i + 1]) : static_cast<unsigned char>(0);
        if (const char w = wordByte(c, next); w != 0) {
            if (current.text.empty()) current.begin = i;
            current.text += w;
            current.end = i + 1;
        } else if (!current.text.empty()) {
            raw.push_back(std::move(current));
            current = {};
        }
    }
    if (!current.text.empty()) raw.push_back(std::move(current));

    // Runs of single letters become one word: "b a d" -> "bad".
    std::vector<Word> out;
    for (std::size_t i = 0; i < raw.size();) {
        if (raw[i].text.size() == 1) {
            std::size_t j = i;
            Word joined;
            joined.begin = raw[i].begin;
            while (j < raw.size() && raw[j].text.size() == 1) {
                joined.text += raw[j].text;
                joined.letters.push_back(raw[j].begin);
                joined.end = raw[j].end;
                ++j;
            }
            joined.spelled = j - i > 1;
            out.push_back(std::move(joined));
            i = j;
        } else {
            out.push_back(std::move(raw[i++]));
        }
    }
    return out;
}

} // namespace

std::vector<std::string> TextFilter::words(std::string_view text) {
    std::vector<std::string> out;
    for (auto& w : splitWords(text)) out.push_back(std::move(w.text));
    return out;
}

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

std::vector<std::pair<TextFilter::Span, const TextFilter::Entry*>> TextFilter::matches(std::string_view text,
                                                                                         bool first) const {
    std::vector<std::pair<Span, const Entry*>> out;
    if (m_entries.empty()) return out;
    const auto found = splitWords(text);
    const auto same = [](std::string_view have, const std::string& want, bool prefix) {
        return prefix ? have.starts_with(want) : have == want;
    };
    for (const auto& entry : m_entries) {
        const std::size_t n = entry.words.size();
        if (found.size() < n) continue;
        for (std::size_t i = 0; i + n <= found.size(); ++i) {
            bool match = true;
            std::size_t begin = found[i].begin;
            for (std::size_t k = 0; k < n && match; ++k) {
                const bool prefix = k + 1 == n && entry.prefix;
                const Word& have = found[i + k];
                match = same(have.text, entry.words[k], prefix);
                // A spelled-out first word may start after other single letters.
                if (!match && k == 0 && have.spelled) {
                    for (std::size_t from = 1; from < have.text.size() && !match; ++from) {
                        match = same(std::string_view(have.text).substr(from), entry.words[k], prefix);
                        if (match) begin = have.letters[from];
                    }
                }
            }
            if (!match) continue;
            out.push_back({{begin, found[i + n - 1].end}, &entry});
            if (first) return out;
        }
    }
    return out;
}

std::optional<std::string> TextFilter::find(std::string_view text) const {
    const auto found = matches(text, true);
    if (found.empty()) return std::nullopt;
    return found.front().second->original;
}

std::string TextFilter::censor(std::string_view text) const {
    std::vector<bool> hidden(text.size(), false);
    for (const auto& [span, entry] : matches(text, false)) {
        for (std::size_t i = span.begin; i < span.end; ++i) hidden[i] = true;
    }
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (!hidden[i] || c == ' ') {
            out += static_cast<char>(c);
        } else if ((c & 0xC0) != 0x80) {
            out += '#'; // one '#' for each character, not each byte of it
        }
    }
    return out;
}

std::string_view builtInBlockedWords() {
    const auto file = embedded::findRuntimeFile("blocked-words.txt");
    return file ? file->content : std::string_view{};
}

TextFilter builtInTextFilter() {
    TextFilter filter;
    filter.add(builtInBlockedWords());
    return filter;
}

namespace {

bool isDigit(char c) { return c >= '0' && c <= '9'; }

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// Whether a word (without the punctuation around it) is a link or an email address.
bool isContact(std::string_view word) {
    const std::string w = lower(word);
    if (w.find("://") != std::string::npos || w.starts_with("www.")) return true;
    const auto at = w.find('@');
    if (at != std::string::npos && at > 0 && w.find('.', at) != std::string::npos) return true;
    // name.com, name.gg ...: a dot followed by a common ending.
    static constexpr std::array<std::string_view, 22> kEndings = {
        "com", "net", "org", "io",  "gg", "co",   "me",  "tv",  "se",  "uk",  "de",
        "xyz", "app", "dev", "ly", "link", "info", "biz", "ru", "fr", "nl", "us"};
    const auto dot = w.find('.');
    if (dot == std::string::npos || dot < 2) return false;
    std::string_view rest = std::string_view(w).substr(w.rfind('.') + 1);
    if (const auto slash = rest.find('/'); slash != std::string_view::npos) rest = rest.substr(0, slash);
    return std::find(kEndings.begin(), kEndings.end(), rest) != kEndings.end();
}

} // namespace

std::string hideContactDetails(std::string_view text) {
    std::string out(text);
    // Links and email addresses: words separated by spaces.
    std::size_t i = 0;
    while (i < out.size()) {
        while (i < out.size() && out[i] == ' ') ++i;
        std::size_t end = i;
        while (end < out.size() && out[end] != ' ') ++end;
        std::size_t a = i;
        std::size_t b = end;
        // Punctuation around a word is not part of it ("(see www.x.com)").
        while (a < b && std::string_view("([{<\"'").find(out[a]) != std::string_view::npos) ++a;
        while (b > a && std::string_view(")]}>\"',.!?:;").find(out[b - 1]) != std::string_view::npos) --b;
        if (b > a && isContact(std::string_view(out).substr(a, b - a))) {
            for (std::size_t k = a; k < b; ++k) out[k] = '#';
        }
        i = end;
    }
    // Numbers of 7 digits or more, even split by spaces, dashes, dots or brackets.
    for (std::size_t start = 0; start < out.size();) {
        if (!isDigit(out[start]) && out[start] != '+') {
            ++start;
            continue;
        }
        std::size_t end = start;
        std::size_t lastDigit = start;
        int digits = 0;
        while (end < out.size()) {
            const char c = out[end];
            if (isDigit(c)) {
                ++digits;
                lastDigit = end;
            } else if (!(c == ' ' || c == '-' || c == '.' || c == '(' || c == ')' || c == '+')) {
                break;
            }
            ++end;
        }
        if (digits >= 7) {
            for (std::size_t k = start; k <= lastDigit; ++k) {
                if (isDigit(out[k])) out[k] = '#';
            }
        }
        start = std::max(end, start + 1);
    }
    return out;
}

} // namespace px::runtime
