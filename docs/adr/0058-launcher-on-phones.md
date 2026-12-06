# ADR 0058: The launcher on phones: finger sizes, tabs at the bottom, keyboards for each field and a layout check through Dear ImGui's test hooks

- Status: Accepted
- Date: 2026-12-06

## Context

Milestone 33: "The launcher on phones: the launcher on small screens; an
Android test app the founder installs on his own phone." The launcher
(`apps/player/Launcher.cpp`, Dear ImGui in the player's window, ADR 0029)
was made for computers and only scaled up 15% on phones. On an iPhone held
upright (393 x 852 points) it started under the Dynamic Island when the
safe area came from `--safe-area`/`--device` (it read only SDL's own),
buttons and fields were 31 to 36 points tall (Apple asks 44), the top bar's
tabs, the search row and rows of buttons beside names ran past the right
edge, words were cut off on buttons, a friend's menu opened where the finger
was (under the notch), and the phone keyboard was the same plain one for
names, passwords and emails. Nothing could try the launcher on a phone's
screen on a computer, and nothing checked it.

The founder has an iPhone and no Mac; a test app on an iPhone needs a paid
Apple developer account, which waits until launch (no money before launch,
decided 2026-12-06).

## Decision

1. **Phones on a computer.** The launcher takes `--device NAME` (held
   upright unless `--held sideways`), `--window-size` and `--safe-area`,
   like the game (`applyScreenOptions`, shared). A game started from it gets
   the same screen. `SdlPlatform::safeWindowArea()` gives the safe area in
   window units, the system's or the one asked for.
2. **Finger sizes for fingers only.** On phones and tablets (or with
   `--touch`) every button and field is at least 44 points tall: the frame
   padding is worked out from the font size and the scale (rounded up to
   whole pixels); the scrollbar is a thin marker. Text is 15% larger on
   phones and tablets at least 360 points across; the narrowest phones (320
   points, `android-small`, like the CI emulator) keep it at its normal
   size so everything fits. Computers with a mouse keep the compact look.
3. **A phone layout when narrow** (safe width under 600 points): *Games*,
   *Friends* and *You* across the bottom with a number dot for new requests;
   the order of games as three buttons (a drop-down's choices are too small
   for fingers); the login buttons one under the other; rows of buttons
   beside a name go to the next line when they do not fit (`alignRightWrap`);
   messages wrap. Menus open beside their button, popups in the middle of
   the safe area.
4. **Turning.** The launcher allows either way (`setOrientation(Any)`) when
   it opens and when a game returns to it; games keep choosing their own.
5. **Scrolling** with a finger keeps going after a flick, slowing down.
6. **Keyboards.** The launcher replaces Dear ImGui's "set IME data"
   function: before the SDL backend opens a plain keyboard, it opens one
   with SDL's text input properties for the field typed in (user name,
   password, email, a person's name, plain text without capitals or
   corrections, sentences). On Android a change of field reopens the
   keyboard (iOS changes it in place). Enter in the name moves to the
   password. Keeping the field above the keyboard is left to the phone (SDL
   tells it where the field is).
7. **A layout check** (`--check-layout` with `--frames`): Dear ImGui's test
   engine hooks are compiled in (`IMGUI_ENABLE_TEST_ENGINE`, part of Dear
   ImGui) and received by our `third_party/imgui_hooks/px_imgui_hooks.cpp`
   (not the separately licensed test engine). In the last frame Dear ImGui
   reports every item it adds; with logging on, items scrolled out of view
   are laid out and named too. The launcher checks each against 44 points
   (fingers), its words against its width, its window (and the windows
   around it) at the sides, and the safe area, logs every problem with the
   item's label and fails the run. The hooks cost one flag test per item
   when off; only test runs turn them on.
8. **Tests.** `launcher_check.sh` runs every page and popup (with new
   `--open person:NAME`, `report:NAME`, `delete`, `forgot`) on an iPhone 14
   Pro, an iPhone SE, an Android phone and an iPad, upright and sideways (70
   runs); ctest runs the first page on two phones on every CI computer; the
   Android emulator and the iOS simulator check the launcher's pages on their
   own screens (`--check-layout` added to the Android app's allowed options).
9. **The test app.** The Android APK every CI run builds (the
   `android-apk` artifact, signed with the debug key) is the test app anyone
   with an Android phone can install; docs/launcher.md says how. The iPhone
   test app (TestFlight) waits for the launch.

## Consequences

- The launcher is comfortable with a thumb on phones and unchanged on
  computers.
- New launcher pages and popups are checked automatically: a small button,
  cut-off words or an item off the edge fail CI with the page and the item.
- The check sees Dear ImGui items only: text and pictures that are not
  items (and text inside a field) are not checked; their layout was looked
  at in screenshots.
- Nothing was tried on a real phone. The keyboard kinds and keeping the
  field above the keyboard depend on SDL and the phone and are untested.
- The founder (iPhone, no Mac) cannot install the app until the paid Apple
  account at launch.
