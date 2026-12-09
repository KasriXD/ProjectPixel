#pragma once

#include "px/editor/CodeText.hpp"
#include "px/scripting/ApiReference.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Luau for Studio's code editor: colours (tokens per line), block structure
// for indentation, and suggestions for autocomplete from the scripting API
// (px::scripting::apiReference), the components and the script itself.
namespace px::editor::code {

enum class TokenKind : std::uint8_t {
    Plain,    // names
    Keyword,  // local, function, if, then, end, ...
    Constant, // true, false, nil
    Builtin,  // self, API groups (Game, World, ...) and Luau globals (print, math, ...)
    Number,
    String,
    Comment,
    Operator, // + - * / = == ~= .. # and brackets
    Function, // a name being called or defined: name(
    Field,    // a name after . or :
};

struct Token {
    int start = 0;
    int length = 0;
    TokenKind kind = TokenKind::Plain;
};

// What is still open at the end of a line: a long string or comment ([[ ... ]]).
struct LineState {
    int longLevel = -1; // the number of = in [==[, -1 when nothing is open
    bool longComment = false;
    bool operator==(const LineState&) const = default;
};

// The tokens of one line; `state` is what the previous line left open, and is
// updated to what this one leaves open. Spaces are not tokens.
[[nodiscard]] std::vector<Token> tokenizeLine(std::string_view line, LineState& state);
// The indentation level each line should have, from the blocks it is in.
[[nodiscard]] std::vector<int> indentLevels(const std::vector<std::string>& lines);
[[nodiscard]] bool isIdentifierChar(char c);
// Does the line, without its indentation, close a block (end, until, else, elseif, }, ))?
[[nodiscard]] bool closesBlock(std::string_view trimmed);

// --- Autocomplete ---

enum class CompletionKind : std::uint8_t { Keyword, Global, Group, Function, Method, Property, Event, Component, Field, Variable };

struct Completion {
    std::string label;  // shown: "addScore"
    std::string insert; // put in place of the word being typed: "addScore()"
    int cursorBack = 0; // then the cursor moves back this many characters (into the brackets)
    std::string detail; // its signature: "Game.addScore(amount: number)"
    std::string doc;    // what it does
    CompletionKind kind = CompletionKind::Variable;
};

// What the script can use, beyond the API: component names and their fields.
struct CompletionSource {
    struct Field {
        std::string name;
        std::string doc;
    };
    struct Component {
        std::string name;
        std::string doc;
        std::vector<Field> fields;
    };
    std::vector<Component> components;
    std::vector<std::string> modules; // module scripts require can find (the open scene's)
    // Shaders (docs/shaders.md) look like Luau but have their own names:
    // suggestions and explanations come from the shader language instead.
    bool shader = false;
};
// The components of the engine (px::scene's descriptors), for CompletionSource.
[[nodiscard]] CompletionSource engineCompletionSource();

// Suggestions for the word the cursor is in or after, best first; `from` is set to
// where that word starts (what a chosen suggestion replaces). Empty when nothing fits
// or the cursor is in a comment.
[[nodiscard]] std::vector<Completion> complete(const CodeText& text, const CompletionSource& source, Position& from);
// The name of the script's table: X in "return X" (else the first "local X = {"),
// "Behaviour" when there is none. Event handlers are written function X:Name().
[[nodiscard]] std::string behaviourName(const CodeText& text);
// What Studio's API panel puts in the script for a member: Game.addScore(),
// self.entity:destroy(), or a whole handler (function X:Tick(dt) ... end).
[[nodiscard]] Completion apiSnippet(const scripting::ApiMember& member, std::string_view behaviour);
// The line (from 1) of an error about the script at `path`: "path:12: ..." -> 12; 0 when none.
[[nodiscard]] int errorLineFor(std::string_view message, std::string_view path);

// The API member named at a place in the text ("Game.addScore", "entity:destroy"),
// for the explanation shown when the mouse is over it. Empty label when none.
[[nodiscard]] Completion describeAt(const CodeText& text, Position at, bool shader = false);

} // namespace px::editor::code
