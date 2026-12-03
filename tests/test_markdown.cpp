#include "px/editor/Markdown.hpp"

#include <doctest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace px::editor::markdown;

namespace {

std::string spansToString(const std::vector<Span>& spans) {
    std::string s;
    for (const Span& span : spans) {
        std::string mark;
        if ((span.style & kBold) != 0) mark += "B";
        if ((span.style & kItalic) != 0) mark += "I";
        if ((span.style & kCode) != 0) mark += "C";
        s += "[" + mark + (span.link.empty() ? "" : "->" + span.link) + ":" + span.text + "]";
    }
    return s;
}

} // namespace

TEST_CASE("Markdown: inline styles, links and escapes") {
    CHECK(spansToString(parseInline("plain **bold** and *it* and `co*de*`")) ==
          "[:plain ][B:bold][: and ][I:it][: and ][C:co*de*]");
    CHECK(spansToString(parseInline("see [the guide](studio.md#saving) now")) ==
          "[:see ][->studio.md#saving:the guide][: now]");
    CHECK(spansToString(parseInline("[**bold link**](a.md)")) == "[B->a.md:bold link]");
    CHECK(spansToString(parseInline("snake_case_name stays, _this_ is italic")) ==
          "[:snake_case_name stays, ][I:this][: is italic]");
    CHECK(spansToString(parseInline("a \\*star\\* and a \\| bar")) == "[:a *star* and a | bar]");
    CHECK(spansToString(parseInline("unclosed **bold and [link")) == "[:unclosed **bold and [link]");
    CHECK(spansToString(parseInline("``code with ` tick``")) == "[C:code with ` tick]");
    CHECK(slug("The start page") == "the-start-page");
    CHECK(slug("Tutorial: your own art & behaviour") == "tutorial-your-own-art--behaviour");
    CHECK(slug("`Store.prompt` (scripts)") == "storeprompt-scripts");
}

TEST_CASE("Markdown: blocks as the guides write them") {
    const Document doc = parse("# Title\n"
                               "\n"
                               "A paragraph that goes\n"
                               "on over two lines.\n"
                               "\n"
                               "## Second part\n"
                               "1. First step, which\n"
                               "   wraps.\n"
                               "   - a bullet under it\n"
                               "2. Second step.\n"
                               "\n"
                               "   ![A picture](images/x.png)\n"
                               "\n"
                               "   More about the second step.\n"
                               "\n"
                               "| Key | What |\n"
                               "|---|---|\n"
                               "| `a|b` | one \\| two |\n"
                               "\n"
                               "```sh\n"
                               "px-studio --smoke-test\n"
                               "  indented\n"
                               "```\n"
                               "> A note\n"
                               "> on two lines\n"
                               "\n"
                               "---\n"
                               "Last.\n");
    CHECK(doc.title == "Title");
    REQUIRE(doc.blocks.size() == 13);
    CHECK(doc.blocks[0].kind == BlockKind::Heading);
    CHECK(doc.blocks[1].kind == BlockKind::Paragraph);
    CHECK(plainText(doc.blocks[1].spans) == "A paragraph that goes on over two lines.");
    CHECK(doc.blocks[2].anchor == "second-part");
    CHECK(doc.blocks[3].kind == BlockKind::ListItem);
    CHECK(doc.blocks[3].marker == "1.");
    CHECK(doc.blocks[3].level == 0);
    CHECK(plainText(doc.blocks[3].spans) == "First step, which wraps.");
    CHECK(doc.blocks[4].marker.empty());
    CHECK(doc.blocks[4].level == 1);
    CHECK(doc.blocks[5].marker == "2.");
    CHECK(doc.blocks[5].level == 0);
    CHECK(doc.blocks[6].kind == BlockKind::Image);
    CHECK(doc.blocks[6].text == "images/x.png");
    CHECK(doc.blocks[6].alt == "A picture");
    CHECK(doc.blocks[7].kind == BlockKind::ListItem);
    CHECK(doc.blocks[7].marker == " ");
    CHECK(doc.blocks[7].level == 0);
    REQUIRE(doc.blocks[8].kind == BlockKind::Table);
    REQUIRE(doc.blocks[8].rows.size() == 2);
    REQUIRE(doc.blocks[8].rows[1].size() == 2);
    CHECK(plainText(doc.blocks[8].rows[1][0]) == "a|b");
    CHECK(plainText(doc.blocks[8].rows[1][1]) == "one | two");
    CHECK(doc.blocks[9].kind == BlockKind::Code);
    CHECK(doc.blocks[9].text == "px-studio --smoke-test\n  indented");
    CHECK(doc.blocks[10].kind == BlockKind::Quote);
    CHECK(plainText(doc.blocks[10].spans) == "A note on two lines");
    CHECK(doc.blocks[11].kind == BlockKind::Rule);
    CHECK(doc.blocks[12].kind == BlockKind::Paragraph);
}

TEST_CASE("Markdown: every guide reads, with a title and its links' anchors") {
    const std::filesystem::path docs(PX_DOCS_DIR);
    int guides = 0;
    for (const auto& entry : std::filesystem::directory_iterator(docs)) {
        if (entry.path().extension() != ".md") continue;
        std::ifstream in(entry.path(), std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        const Document doc = parse(text.str());
        INFO(entry.path().filename().string());
        CHECK_FALSE(doc.title.empty());
        CHECK(doc.blocks.size() > 3);
        ++guides;
        // Links to other guides' sections name anchors those guides have.
        for (const Block& b : doc.blocks) {
            for (const Span& s : b.spans) {
                if (s.link.empty() || s.link.find("://") != std::string::npos) continue;
                const auto hash = s.link.find('#');
                const std::string file = s.link.substr(0, hash);
                if (hash == std::string::npos || file.find('/') != std::string::npos || !file.ends_with(".md")) continue;
                std::ifstream target(docs / file, std::ios::binary);
                if (!target) continue;
                std::stringstream targetText;
                targetText << target.rdbuf();
                const Document other = parse(targetText.str());
                const std::string anchor = s.link.substr(hash + 1);
                bool found = false;
                for (const Block& h : other.blocks) found = found || (h.kind == BlockKind::Heading && h.anchor == anchor);
                INFO(s.link);
                CHECK(found);
            }
        }
    }
    CHECK(guides > 20);
}
