#include "px/core/Utf8.hpp"
#include "px/editor/RichTextEditing.hpp"
#include "px/project/Project.hpp"
#include "px/runtime/GameSession.hpp"
#include "px/scene/Components.hpp"
#include "px/scene/Scene.hpp"
#include "px/scripting/ScriptLibrary.hpp"
#include "px/text/RichText.hpp"

#include <doctest.h>

#include <memory>
#include <string>

using namespace px;
using namespace px::text;

namespace {

std::string utf8Of(const std::u32string& s) {
    std::string out;
    for (const char32_t c : s)
        utf8::append(out, c);
    return out;
}

const TextStyle& styleAt(const RichText& r, std::size_t paragraph, std::size_t i) {
    return r.styles[r.paragraphs[paragraph].styles[i]];
}

} // namespace

TEST_CASE("Rich text: tags change the look of the words between them") {
    const RichText r = parseRichText("a [b]bold[/b] [i]slant[/i] [u]under[/u] [s]gone[/s] z");
    REQUIRE(r.paragraphs.size() == 1);
    CHECK(utf8Of(r.paragraphs[0].text) == "a bold slant under gone z");
    CHECK_FALSE(r.plain());
    CHECK(styleAt(r, 0, 0) == TextStyle{});
    CHECK(styleAt(r, 0, 2).bold);
    CHECK_FALSE(styleAt(r, 0, 2).italic);
    CHECK(styleAt(r, 0, 7).italic);
    CHECK(styleAt(r, 0, 13).underline);
    CHECK(styleAt(r, 0, 19).strike);
    CHECK(styleAt(r, 0, 24) == TextStyle{});
    // Tag names in any case; tags may overlap.
    const RichText o = parseRichText("[B]a[I]b[/b]c[/I]");
    CHECK(utf8Of(o.paragraphs[0].text) == "abc");
    CHECK(styleAt(o, 0, 0).bold);
    CHECK((styleAt(o, 0, 1).bold && styleAt(o, 0, 1).italic));
    CHECK((!styleAt(o, 0, 2).bold && styleAt(o, 0, 2).italic));
}

TEST_CASE("Rich text: colours by name or number, nested") {
    const RichText r =
        parseRichText("[color=red]r[color=#00ff00]g[/color]r[/color]w[colour=#0af]b[/colour][color=#11223344]a");
    CHECK(utf8Of(r.paragraphs[0].text) == "rgrwba");
    CHECK(styleAt(r, 0, 0).hasColor);
    CHECK(styleAt(r, 0, 0).color == *parseTextColor("red"));
    CHECK(styleAt(r, 0, 1).color == Color{0, 255, 0, 255});
    CHECK(styleAt(r, 0, 2).color == *parseTextColor("red"));
    CHECK_FALSE(styleAt(r, 0, 3).hasColor);
    CHECK(styleAt(r, 0, 4).color == Color{0, 0xaa, 0xff, 255});
    CHECK(styleAt(r, 0, 5).color == Color{0x11, 0x22, 0x33, 0x44});
    CHECK(parseTextColor("GOLD").has_value());
    CHECK_FALSE(parseTextColor("#12345").has_value());
    CHECK_FALSE(parseTextColor("nothing").has_value());
    CHECK(namedTextColors().size() >= 12);
}

TEST_CASE("Rich text: what is not a tag is shown as written") {
    CHECK(stripRichText("[1] [ok] [color=nope]x[/color] [/b] [b=1] [b x=1] [icon] [ [") ==
          "[1] [ok] [color=nope]x[/color] [/b] [b=1] [b x=1] [icon] [ [");
    CHECK(parseRichText("[1] [ok]").plain());
    // "[[" is a "[" where a tag would start; "]" is always itself.
    CHECK(stripRichText("[[b]not bold[[/b]] ]") == "[b]not bold[/b]] ]");
    CHECK(parseRichText("[[b]x").plain());
    CHECK(escapeRichText("[b]Kim[/b]") == "[[b]Kim[[/b]");
    CHECK(stripRichText(escapeRichText("a[b]c[[d")) == "a[b]c[[d");
    CHECK(parseRichText(escapeRichText("[color=red]x")).plain());
    // A tag left open runs to the end, also across lines.
    const RichText r = parseRichText("[b]one\ntwo");
    REQUIRE(r.paragraphs.size() == 2);
    CHECK(styleAt(r, 1, 0).bold);
    // Control characters are left out as in plain texts.
    CHECK(utf8Of(parseRichText("a\r\x01"
                               "b\tc")
                     .paragraphs[0]
                     .text) == "ab\tc");
}

TEST_CASE("Rich text: icons are characters of their own with their settings") {
    const RichText r = parseRichText("[icon=coin] x3 [icon=\"Gold Bar\" size=12] [icon=items tile=7] "
                                     "[icon=sheet rect=16,0,8,8] [b][icon=gem][/b]");
    REQUIRE(r.icons.size() == 5);
    CHECK(r.icons[0] == IconRef{"coin", 0.0f, -1, {}});
    CHECK(r.icons[1].name == "Gold Bar");
    CHECK(r.icons[1].size == 12.0f);
    CHECK(r.icons[2].tile == 7);
    CHECK(r.icons[3].rect.x == 16.0f);
    CHECK(r.icons[3].rect.w == 8.0f);
    const RichParagraph& p = r.paragraphs[0];
    CHECK(p.text[0] == kIconCharacter);
    CHECK(styleAt(r, 0, 0).icon == 0);
    const std::size_t last = p.text.size() - 1;
    CHECK(p.text[last] == kIconCharacter);
    CHECK(styleAt(r, 0, last).icon == 4);
    CHECK(styleAt(r, 0, last).bold);
    CHECK(stripRichText("[icon=coin] x3") == " x3");
    // Bad settings: shown as written.
    for (const char* bad :
         {"[icon=]", "[icon=a size=0]", "[icon=a size=999]", "[icon=a tile=-1]", "[icon=a rect=1,2,3]",
          "[icon=a rect=0,0,0,4]", "[icon=a what=1]", "[/icon]", "[icon=\"open]"}) {
        CAPTURE(bad);
        CHECK(parseRichText(bad).icons.empty());
        CHECK(stripRichText(bad) == bad);
    }
    // At most kMaxRichIcons; more are shown as written.
    std::string many;
    for (std::size_t i = 0; i < kMaxRichIcons + 2; ++i)
        many += "[icon=a]";
    const RichText m = parseRichText(many);
    CHECK(m.icons.size() == kMaxRichIcons);
    CHECK(stripRichText(many) == "[icon=a][icon=a]");
}

TEST_CASE("Rich text: plain texts keep every character and one look") {
    const RichText p = plainRichText("[b]x[/b]\nline two");
    CHECK(p.plain());
    REQUIRE(p.paragraphs.size() == 2);
    CHECK(utf8Of(p.paragraphs[0].text) == "[b]x[/b]");
    CHECK(p.paragraphs[0].styles.size() == p.paragraphs[0].text.size());
    // Broken UTF-8 and a very long would-be tag do not stop the reading.
    std::string longTag = "[icon=\"" + std::string(400, 'a') + "\"]";
    CHECK(parseRichText(longTag).icons.empty());
    CHECK(parseRichText("\xff[b]x").styles.size() == 2);
}

TEST_CASE("Rich text: scripts escape players' words and read a text's words without tags") {
    scene::Scene scene;
    const scene::Entity title = scene.createEntity("Title");
    scene.set(title, scene::Transform{});
    scene::Text text;
    text.richText = true;
    scene.set(title, text);
    const scene::Entity words = scene.createEntity("Words");
    scene.set(words, scene::Transform{});
    scene.set(words, scene::Text{});
    auto library = std::make_shared<scripting::ScriptLibrary>();
    const assets::AssetId script{Guid(0x41C4, 1)};
    REQUIRE(library
                ->add(script, "scripts/rules.luau", R"(
local Rules = {}
function Rules:Start()
    local name = "[b]Kim[/b]"
    World.find("Title").text = "[b]" .. RichText.escape(name) .. "[/b] joined [icon=coin]"
    World.find("Words").text = RichText.plain(World.find("Title").text)
    print(pcall(function() RichText.escape(42) end))
    print(pcall(function() RichText.plain(string.rep("[", 9000)) end))
end
return Rules
)")
                .ok());
    const scene::Entity rules = scene.createEntity("Rules");
    scene.set(rules, scene::Scripts{{scene::AttachedScript{script, {}}}});
    project::ProjectManifest m;
    m.name = "Rich text";
    auto session = runtime::GameSession::create(m, std::move(scene), library);
    REQUIRE(session.ok());
    auto& s = *session.value();
    s.tick();
    CHECK(s.state().scriptErrors == 0);
    const scene::Scene& w = s.scene();
    const std::string shown = w.get<scene::Text>(w.findByName("Title")).text;
    CHECK(shown == "[b][[b]Kim[[/b][/b] joined [icon=coin]");
    // Read back, the player's name is shown as typed, in bold.
    const RichText r = parseRichText(shown);
    CHECK(utf8Of(r.paragraphs[0].text) == "[b]Kim[/b] joined \xEF\xBF\xBC");
    CHECK(styleAt(r, 0, 0).bold);
    CHECK(styleAt(r, 0, 9).bold);
    CHECK_FALSE(styleAt(r, 0, 10).bold);
    CHECK(w.get<scene::Text>(w.findByName("Words")).text == "[b]Kim[/b] joined ");
}

TEST_CASE("Rich text in Studio: buttons put tags around the selection, pictures at the cursor") {
    using editor::TextSelection;
    // Selected words get the tags around them and stay selected.
    editor::EditedText e = editor::wrapInTags("Hello world", TextSelection{6, 11}, "[b]", "[/b]");
    CHECK(e.text == "Hello [b]world[/b]");
    CHECK(e.selection.start == 9);
    CHECK(e.selection.end == 14);
    // Selected from right to left: the same.
    CHECK(editor::wrapInTags("Hello world", TextSelection{11, 6}, "[i]", "[/i]").text == "Hello [i]world[/i]");
    // Nothing selected: both tags at the cursor, the cursor between them.
    e = editor::wrapInTags("Hi", TextSelection{2, 2}, "[color=gold]", "[/color]");
    CHECK(e.text == "Hi[color=gold][/color]");
    CHECK(e.selection.start == 14);
    CHECK(e.selection.end == 14);
    // A selection past the end or inside a letter (Å is two bytes) moves to a whole letter.
    CHECK(editor::wrapInTags("Åsa", TextSelection{1, 99}, "[u]", "[/u]").text == "[u]Åsa[/u]");
    // A picture replaces the selection, the cursor after it.
    e = editor::insertTag("Coins: x", TextSelection{7, 8}, "[icon=coin]");
    CHECK(e.text == "Coins: [icon=coin]");
    CHECK(e.selection.start == e.text.size());

    assets::AssetRegistry registry;
    assets::AssetEntry coin;
    coin.id = assets::AssetId{Guid(0xC01, 1)};
    coin.type = assets::AssetType::Texture;
    coin.name = "coin";
    coin.path = "assets/coin.png";
    REQUIRE(registry.add(coin));
    assets::AssetEntry sheet;
    sheet.id = assets::AssetId{Guid(0xC01, 2)};
    sheet.type = assets::AssetType::Tileset;
    sheet.name = "Item Sheet";
    sheet.path = "tilesets/items.tileset.json";
    REQUIRE(registry.add(sheet));
    assets::AssetEntry quoted;
    quoted.id = assets::AssetId{Guid(0xC01, 3)};
    quoted.type = assets::AssetType::Texture;
    quoted.name = "the \"best\" gem";
    quoted.path = "assets/gem.png";
    REQUIRE(registry.add(quoted));
    assets::AssetEntry sound;
    sound.id = assets::AssetId{Guid(0xC01, 4)};
    sound.type = assets::AssetType::Sound;
    sound.name = "jump";
    sound.path = "sounds/jump.wav";
    REQUIRE(registry.add(sound));

    CHECK(editor::iconTag(coin) == "[icon=coin]");
    CHECK(editor::iconTag(sheet, 3) == "[icon=\"Item Sheet\" tile=3]");
    CHECK(editor::iconTag(quoted) == "[icon=" + quoted.id.toString() + "]");
    // Each tag reads back as the same picture.
    for (const std::string& tag : {editor::iconTag(coin), editor::iconTag(sheet, 3), editor::iconTag(quoted)}) {
        const RichText r = parseRichText(tag);
        REQUIRE(r.icons.size() == 1);
        CHECK(editor::missingIcons(registry, tag).empty());
    }
    CHECK(parseRichText(editor::iconTag(sheet, 3)).icons[0].tile == 3);

    // Pictures the game lacks (a sound is no picture), each once.
    const auto missing = editor::missingIcons(registry, "[icon=gem] [icon=coin] [icon=jump] [icon=gem]");
    REQUIRE(missing.size() == 2);
    CHECK(missing[0] == "gem");
    CHECK(missing[1] == "jump");

    // Plain texts with tags in them: Studio offers to read them.
    CHECK(editor::hasRichTags("[b]Hi[/b]"));
    CHECK(editor::hasRichTags("A [[ bracket"));
    CHECK(editor::hasRichTags("[icon=coin]"));
    CHECK_FALSE(editor::hasRichTags("Score [10] and ] and [/b]"));
    CHECK_FALSE(editor::hasRichTags("No tags at all"));
}
