#include "px/editor/CodeText.hpp"
#include "px/editor/LuauSyntax.hpp"

#include <doctest.h>

#include <algorithm>
#include <string>

using namespace px::editor::code;

namespace {

// Types text a character at a time, as the keyboard does ("\n" is Enter).
void typeAll(CodeText& t, std::string_view text) {
    for (const char c : text) t.type(std::string(1, c));
}

std::vector<std::string> labels(const std::vector<Completion>& items) {
    std::vector<std::string> out;
    for (const auto& c : items) out.push_back(c.label);
    return out;
}

bool has(const std::vector<Completion>& items, std::string_view label) {
    return std::any_of(items.begin(), items.end(), [&](const Completion& c) { return c.label == label; });
}

} // namespace

TEST_CASE("Code editor: typing a behaviour indents and closes blocks as it goes") {
    CodeText t;
    typeAll(t, "function Coin:Start()\nif self.value > 0 then\nprint(\"hi\")\nend\nend\n");
    CHECK(t.text() == "function Coin:Start()\n"
                      "    if self.value > 0 then\n"
                      "        print(\"hi\")\n"
                      "    end\n"
                      "end\n");
    // Brackets and quotes were closed for us and stepped over when typed.
    CHECK(t.line(2) == "        print(\"hi\")");

    CodeText u;
    typeAll(u, "local t = {\n");
    CHECK(u.text() == "local t = {\n    \n}");
    CHECK(u.cursor() == Position{1, 4});
    typeAll(u, "a = 1,");
    CHECK(u.line(1) == "    a = 1,");

    // "else" goes back to the block's level; a word that only starts like a closer does not.
    CodeText v;
    typeAll(v, "if a then\nx()\nelse\ny()\nendless = 1");
    CHECK(v.line(2) == "else");
    CHECK(v.line(4) == "    endless = 1");

    // Events.on("x", function() ... end): one level for the two openers on one line.
    CodeText w;
    typeAll(w, "Events.on(\"x\", function()\nprint(1)\nend)\n");
    CHECK(w.text() == "Events.on(\"x\", function()\n    print(1)\nend)\n");
}

TEST_CASE("Code editor: backspace, selections, comments and indentation") {
    CodeText t("    local x = 1");
    t.setCursor({0, 4});
    t.backspace(); // in the indentation: back one level
    CHECK(t.line(0) == "local x = 1");
    t.moveEnd(false);
    t.type("(");
    CHECK(t.line(0) == "local x = 1()");
    t.backspace(); // an empty pair goes together
    CHECK(t.line(0) == "local x = 1");

    CodeText s("a\nb\nc");
    s.select({0, 0}, {2, 1});
    s.indent();
    CHECK(s.text() == "    a\n    b\n    c");
    s.outdent();
    CHECK(s.text() == "a\nb\nc");
    s.toggleComment();
    CHECK(s.text() == "-- a\n-- b\n-- c");
    s.toggleComment();
    CHECK(s.text() == "a\nb\nc");

    // A selection typed over with a quote is wrapped in it.
    CodeText q("hello");
    q.selectAll();
    q.type("\"");
    CHECK(q.text() == "\"hello\"");

    // Word moves and deletes.
    CodeText w("Game.addScore(self.value)");
    w.moveEnd(false);
    w.moveLeft(false, true);
    w.moveLeft(false, true);
    CHECK(w.cursor().column == 19);
    w.backspace(true); // the dot
    w.backspace(true); // the word before it
    CHECK(w.text() == "Game.addScore(value)");

    // Lines: duplicate and delete.
    CodeText d("one\ntwo");
    d.duplicateLines();
    CHECK(d.text() == "one\none\ntwo");
    d.deleteLines();
    CHECK(d.text() == "one\ntwo");

    // Tabs in loaded text become spaces; UTF-8 moves by whole characters.
    CodeText tabs("\tx = \"é\"");
    CHECK(tabs.line(0) == "    x = \"é\"");
    tabs.moveEnd(false);
    tabs.moveLeft(false);
    tabs.moveLeft(false);
    CHECK(tabs.cursor().column == 9);
}

TEST_CASE("Code editor: undo puts a typed word back in one step, redo again") {
    CodeText t("local a");
    t.moveEnd(false);
    typeAll(t, " = speed");
    CHECK(t.text() == "local a = speed");
    REQUIRE(t.undo()); // the word
    CHECK(t.text() == "local a = ");
    REQUIRE(t.undo()); // "= "
    CHECK(t.text() == "local a ");
    REQUIRE(t.undo()); // the space
    CHECK(t.text() == "local a");
    CHECK_FALSE(t.canUndo());
    while (t.redo()) {
    }
    CHECK(t.text() == "local a = speed");
}

TEST_CASE("Code editor: find, replace and format") {
    CodeText t("speed = 1\nlocal Speed = speed + speeds");
    FindOptions options;
    CHECK(t.findAll("speed", options).size() == 4);
    options.matchCase = true;
    options.wholeWord = true;
    CHECK(t.findAll("speed", options).size() == 2);
    REQUIRE(t.findNext("speed", options));
    CHECK(t.selection().first == Position{0, 0});
    REQUIRE(t.findNext("speed", options));
    CHECK(t.selection().first == Position{1, 14});
    REQUIRE(t.findNext("speed", options)); // round the end
    CHECK(t.selection().first == Position{0, 0});
    REQUIRE(t.findNext("speed", options, true)); // backwards, round the start
    CHECK(t.selection().first == Position{1, 14});
    CHECK(t.replaceAll("speed", "pace", options) == 2);
    CHECK(t.text() == "pace = 1\nlocal Speed = pace + speeds");
    REQUIRE(t.undo());
    CHECK(t.text() == "speed = 1\nlocal Speed = speed + speeds");

    CodeText f("function A:Tick(dt)\nif x then\n      y()\n  end\n     end");
    f.formatIndentation();
    CHECK(f.text() == "function A:Tick(dt)\n    if x then\n        y()\n    end\nend");
}

TEST_CASE("Code editor: Luau colours and brackets") {
    LineState state;
    const std::string line = "local n = Game.getScore() -- the score";
    const auto tokens = tokenizeLine(line, state);
    const auto kindOf = [&](std::string_view word) {
        for (const Token& t : tokens) {
            if (line.substr(static_cast<std::size_t>(t.start), static_cast<std::size_t>(t.length)) == word) return t.kind;
        }
        return TokenKind::Plain;
    };
    CHECK(kindOf("local") == TokenKind::Keyword);
    CHECK(kindOf("Game") == TokenKind::Builtin);
    CHECK(kindOf("getScore") == TokenKind::Function);
    CHECK(kindOf("-- the score") == TokenKind::Comment);

    // A long comment over lines.
    LineState s;
    (void)tokenizeLine("x = 1 --[[ starts", s);
    CHECK(s.longComment);
    const auto inside = tokenizeLine("still a comment ]] y = \"]]\"", s);
    CHECK(inside.front().kind == TokenKind::Comment);
    CHECK(s == LineState{});
    CHECK(inside.back().kind == TokenKind::String);

    CodeText b("f(a[1], {2})");
    b.setCursor({0, 1});
    auto pair = b.bracketPair();
    REQUIRE(pair);
    CHECK(pair->second == Position{0, 11});
    b.setCursor({0, 6});
    pair = b.bracketPair(); // just after ]
    REQUIRE(pair);
    CHECK(pair->second == Position{0, 3});
    CodeText inString("print(\")\")");
    inString.setCursor({0, 5});
    REQUIRE(inString.bracketPair());
    CHECK(inString.bracketPair()->second == Position{0, 9});
}

TEST_CASE("Code editor: suggestions from the API, the components and the script") {
    const CompletionSource source = engineCompletionSource();
    Position from;
    const auto at = [&](std::string text) {
        const auto bar = text.find('|');
        text.erase(bar, 1);
        CodeText t(text);
        int line = 0;
        int column = 0;
        for (std::size_t i = 0; i < bar; ++i) {
            if (text[i] == '\n') {
                ++line;
                column = 0;
            } else {
                ++column;
            }
        }
        t.setCursor({line, column});
        return complete(t, source, from);
    };

    auto items = at("Game.add|");
    REQUIRE_FALSE(items.empty());
    CHECK(items.front().label == "addScore");
    CHECK(items.front().insert == "addScore()");
    CHECK(items.front().cursorBack == 1);
    CHECK(items.front().detail.find("amount") != std::string::npos);
    CHECK(from == Position{0, 5});

    CHECK(has(at("self.entity:des|"), "destroy"));
    CHECK(has(at("other.pos|"), "position"));
    CHECK(has(at("local C = { properties = {\n    value = 1,\n} }\nprint(self.|)"), "value"));
    CHECK(has(at("function Coin:Trig|"), "TriggerEnter"));
    CHECK(at("function Coin:Trig|").front().insert == "TriggerEnter(other)");
    CHECK(has(at("if other:hasComponent(\"Pla|\")"), "Player"));
    CHECK(has(at("local v = e:get(\"KinematicBody\", \"|\")"), "velocity"));
    CHECK(has(at("loc|"), "local"));
    CHECK(has(at("local bestTime = 0\nbest|"), "bestTime"));
    CHECK(has(at("math.fl|"), "floor"));
    CHECK(at("-- Game.add|").empty());   // not in comments
    CHECK(at("print(\"Game.add|\")").empty()); // nor in ordinary strings
    CHECK(at("x = |").empty());          // nothing typed: no list

    // What the mouse is over.
    CodeText t("Game.addScore(1)\nself.entity:destroy()");
    CHECK(describeAt(t, {0, 7}).detail.find("Game.addScore") != std::string::npos);
    CHECK(describeAt(t, {1, 14}).label == "destroy");
    CHECK(describeAt(t, {0, 1}).kind == CompletionKind::Group);
    CHECK(describeAt(t, {0, 15}).label.empty());
    (void)labels;
}

TEST_CASE("Code editor: shaders get the shader language's words") {
    CompletionSource source;
    source.shader = true;
    Position from;
    const auto at = [&](std::string_view text) {
        const std::size_t bar = text.find('|');
        CodeText t(std::string(text.substr(0, bar)) + std::string(text.substr(bar + 1)));
        int line = 0;
        int column = 0;
        for (std::size_t i = 0; i < bar; ++i) {
            if (text[i] == '\n') {
                ++line;
                column = 0;
            } else {
                ++column;
            }
        }
        t.setCursor({line, column});
        return complete(t, source, from);
    };
    auto items = at("color.rgb = mi|");
    REQUIRE(has(items, "mix"));
    const auto mix = std::find_if(items.begin(), items.end(), [](const Completion& c) { return c.label == "mix"; });
    CHECK(mix->insert == "mix()");
    CHECK(mix->cursorBack == 1);
    CHECK(mix->detail == "mix(a, b, amount)");
    CHECK(has(at("local a = sam|"), "sample"));
    CHECK(has(at("local a = tex|"), "texel"));
    CHECK(has(at("param strength = 1\ncolor.a = stre|"), "strength"));
    CHECK(has(at("loc|"), "local"));
    CHECK(has(at("par|"), "param"));
    CHECK_FALSE(has(at("Gam|"), "Game")); // no scripting API
    CHECK(at("color.rg|").empty());       // a part of a vector: nothing to suggest
    CHECK(at("-- mi|").empty());

    CodeText t("param glow = 0.5\ncolor.rgb = mix(color.rgb, vec3(1, 1, 1), glow)");
    CHECK(describeAt(t, {1, 13}, true).detail == "mix(a, b, amount)");
    CHECK(describeAt(t, {1, 1}, true).label == "color");
    CHECK(describeAt(t, {1, 7}, true).label.empty()); // .rgb
    CHECK(describeAt(t, {1, 43}, true).detail == "param glow");
    CHECK(describeAt(t, {1, 13}).label.empty()); // as a script, mix means nothing
}

TEST_CASE("Code editor: API panel snippets and error lines") {
    CodeText script("local Coin = {\n    properties = { value = 1 },\n}\n\nreturn Coin\n");
    CHECK(behaviourName(script) == "Coin");
    CHECK(behaviourName(CodeText("local Door = { properties = {} }\n")) == "Door");
    CHECK(behaviourName(CodeText("print(1)\n")) == "Behaviour");

    const auto member = [](std::string_view group, std::string_view name) -> const px::scripting::ApiMember& {
        const auto api = px::scripting::apiReference();
        const auto it = std::find_if(api.begin(), api.end(), [&](const auto& m) { return m.group == group && m.name == name; });
        REQUIRE(it != api.end());
        return *it;
    };
    const Completion add = apiSnippet(member("Game", "addScore"), "Coin");
    CHECK(add.insert == "Game.addScore()");
    CHECK(add.cursorBack == 1);
    CHECK(apiSnippet(member("Entity", "destroy"), "Coin").insert == "self.entity:destroy()");
    const Completion tick = apiSnippet(member("Lifecycle", "Tick"), "Coin");
    CHECK(tick.insert == "function Coin:Tick(dt)\n    \nend\n");

    // Put at the end of the script, the cursor lands inside the handler.
    script.setCursor({4, 0});
    script.insert(tick.insert);
    for (int i = 0; i < tick.cursorBack; ++i) script.moveLeft(false);
    CHECK(script.cursor() == Position{5, 4});

    CHECK(errorLineFor("scripts/coin.luau:12: attempt to index nil", "scripts/coin.luau") == 12);
    CHECK(errorLineFor("Script error in scripts/coin.luau (entity 'Coin') during Tick: scripts/coin.luau:7: boom",
                       "scripts/coin.luau") == 7);
    CHECK(errorLineFor("scripts/other.luau:3: x", "scripts/coin.luau") == 0);
}

TEST_CASE("Code editor: require suggests the scene's module scripts") {
    CompletionSource source;
    source.modules = {"Utils", "Coin Rules", "Maths"};
    CodeText text("local U = require(\"Co\")\n");
    text.setCursor({0, 21});
    Position from;
    const auto list = complete(text, source, from);
    REQUIRE(list.size() == 1);
    CHECK(list.front().label == "Coin Rules");
    CHECK(from == Position{0, 19});
    text.setCursor({0, 19});
    CHECK(complete(text, source, from).size() == 3); // right after the quote: all of them
}
