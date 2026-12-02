# ADR 0043: Studio 2.0: templates as data built from the Toolbox, UI-only start page, toolbar and explanations

- Status: Accepted
- Date: 2026-12-02

## Context

The founder's next milestone was "Studio 2.0: a start page, templates, a
tabbed toolbar, explanations", inspired by Roblox Studio. Studio's welcome
screen made a project from one of two examples or an empty scene; its
commands lived in menus, a few buttons in the menu bar and the Scene view's
own toolbar; explanations were tooltips that disappeared with the mouse.
Studio's design keeps editing logic in `engine/editor` (tested without UI)
and UI state only in `apps/studio` (ADR 0013, ADR 0015). The Toolbox's
library is content with stable GUIDs (ADR 0017).

## Decision

1. **Templates are data, built from the Toolbox.** A level template
   (`templates/<id>.template.json`) names library objects and draws its tile
   maps as rows of characters with a legend; `editor::createFromTemplate`
   makes an empty project of the template's kind and inserts the objects the
   same way as the Toolbox (files copied with the library's GUIDs), then sets
   tiles, component fields and script properties. Whole projects (the
   examples) are templates that `copy` a folder. Templates therefore follow
   the library automatically and are small enough to review. Each has a
   committed picture made with `px-player --screenshot`.
2. **The format is checked like scene files**: unknown objects, components,
   game types and malformed legends are errors that leave the template out
   and are shown. Every template is made, saved, reloaded and played by the
   tests; a bot finishes Crate Climb.
3. **The start page, the toolbar and the Help panel are UI only.** They call
   the same commands as the menus (`StudioApp`'s public functions), so no
   editing logic moved. The start page keeps a picture of each recent
   project in Studio's settings folder (never in the project), taken with the
   same code as the catalog picture when the project is saved or closed; a
   project's own `thumbnail.png` comes first.
4. **Icons are pixel art drawn as text** by `tools/studio_icons.py` into one
   picture compiled into Studio (`cmake/EmbedFiles.cmake`), so there are no
   loose files to lose and no icon font licence.
5. **Explanations have one source.** Every tooltip (`ui::tooltip`, or
   `ui::explain` with a title and shortcut) also records what the mouse is
   over; the help line and the Help panel show it. Component and field
   explanations are the descriptors' descriptions (already used by the
   component reference), so one text serves Properties, the Help panel and
   the docs.

## Consequences

- New templates need no code, only JSON and a picture; a Toolbox object
  renamed or removed is reported by the template tests.
- Templates cannot carry their own art or scripts unless they copy a folder.
- The toolbar is wider than small windows (below about 1,300 pixels some
  groups are cut off; the menus still have every command).
- Explanations are only as good as the texts written for them; buttons
  without an explanation show nothing in the Help panel.
