#pragma once

// Words people may not use on the platform (docs/website.md#the-word-list):
// in account names, game titles and descriptions, bios, community names and
// posts. A first line of defence; reports and moderators do the rest.
//
// A list has one entry per line ('#' starts a comment):
//   word        the whole word, in any case ("Word", "WORD", "w0rd")
//   word*       any word that starts with it ("words", "wordy")
//   two words   those words one after the other
// Before matching, text is lower-cased, look-alike digits and signs become
// letters (0 o, 1 i, 3 e, 4 a, 5 s, 7 t, @ a, $ s, ! i), everything that is
// not a letter or digit separates words, and runs of single letters are
// joined ("b a d" matches "bad").
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace px::platform {

class TextFilter {
public:
    // Adds the entries of a list (the format above).
    void add(std::string_view list);
    void clear() { m_entries.clear(); }
    [[nodiscard]] std::size_t size() const { return m_entries.size(); }

    // The first entry `text` contains, as written in the list; nothing when the text is fine.
    [[nodiscard]] std::optional<std::string> find(std::string_view text) const;

    // The words of `text` as they are matched (exposed for tests).
    [[nodiscard]] static std::vector<std::string> words(std::string_view text);

private:
    struct Entry {
        std::vector<std::string> words; // normalized
        bool prefix = false;            // the last word may continue
        std::string original;
    };
    std::vector<Entry> m_entries;
};

} // namespace px::platform
