# ADR 0046: Studio's own code editor: the text and Luau knowledge in engine/editor, a thin view in Studio

- Status: Accepted
- Date: 2026-12-03

## Context

The founder found scripting in Studio "looks bad": the Script panel was
Dear ImGui's multi-line text box, with no colours, no suggestions and errors
only as a line of text under the code. Milestone 21 asks for syntax colours,
autocomplete (the API, component fields, script properties), errors at their
line, find and replace, auto-indent, brackets and an API panel beside the
editor.

The options were:

1. **Keep `InputTextMultiline`** and draw over it. It owns the text, the
   cursor and the keys; colours, suggestions and indentation rules cannot be
   added from outside without fighting it.
2. **A third-party ImGui code editor** (ImGuiColorTextEdit and its forks).
   They bring colours and basic editing, but they are large, follow older
   Dear ImGui versions (we are on 1.92 with the new font system), know
   nothing about our API, and their logic is tied to drawing, so it cannot be
   unit tested without a window.
3. **Our own**, split in two: the text model and the Luau knowledge without
   any UI, and a view in Studio.

## Decision

Option 3.

1. `px::editor::code::CodeText` (engine/editor, no UI) holds the script as
   lines with a cursor and selection, and edits as code editors do: Enter
   keeps and adds indentation from the blocks (`then`, `do`, `function`,
   `{`, ...), typing `end`/`else`/`}` moves the line back, brackets and quotes
   close themselves (not inside strings or after a name), Backspace removes
   a level of indentation and empty pairs, comment toggling, indenting
   selections, formatting the whole script; undo with typing grouped by
   words; find (case, whole words) and replace. Unit tested.
2. `LuauSyntax` (engine/editor, no UI): a line-by-line Luau tokenizer for
   colours (long strings and comments carried between lines), the block
   structure for indentation, and suggestions from the cursor's context, read
   from the same sources as everything else: `scripting::apiReference()` (the
   API, its signatures and descriptions), the components' descriptors (names
   and fields) and the script itself (its `properties` and names). It also
   names the API member under the mouse, the script's table, and the line of
   an error about a script. Unit tested.
3. Studio's `CodeEditorView` only draws and turns keys and the mouse into
   those calls: colours from the theme, line numbers, error dots and wavy
   underlines, the bracket pair, the suggestion list (drawn in the editor's
   own area, so a click there never focuses another window), hover help, the
   find bar and the API panel. It asks SDL for text input for as long as the
   script window has focus, and keeps Escape and Alt while the code has
   focus, so Dear ImGui's keyboard navigation does not take them.

## Consequences

- Everything that decides what the editor does is tested without a window
  (`tests/test_code_editor.cpp`); the smoke test drives the view through the
  same calls as the keyboard (typing with suggestions, finding, undoing).
- The suggestions follow the API reference automatically: a new API member
  or component appears in the editor, the API panel and the docs at once.
- Suggestions know contexts, not types: after `local e = World.find(...)`,
  `e.` offers an entity's properties because any `x.` does, not because `e`
  is known to be an entity. Real type inference would need Luau's own
  analysis and is not planned for now.
- One script per tab, no find across scripts and no renaming everywhere yet.
- On X11, stopping and starting SDL text input while a key is released lost
  the typing that followed (found by driving Studio with real key presses);
  keeping text input on while the window has focus avoids it everywhere.
