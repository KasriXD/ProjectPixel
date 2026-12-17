# ADR 0077: Text effects: waving and shaking letters, typing out with pauses, speeds and a sound

- Status: Accepted
- Date: 2026-12-17

## Context

Milestone 48b is the second part of "rich text and text effects" (ADR
0076 split it in two). Dialogue in Undertale, Celeste and Stardew Valley
types out letter by letter with a little sound, waits at a comma, slows
down for "...", and makes a scary word shake or a happy one wave. 48a gave
texts tags and one style per letter; the effects must use the same tags,
keep the layout of 48a (whole paragraphs shaped, so joined letters and
right-to-left stay right), look the same in both renderers and on every
device, and stay in step between the server and its players.

## Decision

- **More tags, read only when `Text.richText` is on.** `[wave]` and
  `[shake]` (each with an optional height, `[wave=6]`, and `speed=`, up to
  64 pixels and 10 times), `[speed=N]` (typing N times as fast, 0.05 to
  20) and `[pause]` / `[pause=N]` (wait N seconds, up to 10, before the
  next letter). Wave and shake are part of a letter's style, so they mix
  with colours, bold and pictures; the innermost wave or shake counts.
  A pause is not a letter: `RichText::pauses` keeps where it is in
  reading order. Wrong tags are shown as written, as in 48a.
- **The text is laid out whole first, and the effects move letters where
  they are drawn.** Each placed letter keeps its place in reading order
  (`PlacedGlyph::order`; a shaped cluster takes its first character's)
  and its effect. `drawTextLayout` gets a `TextMotion` (the time and how
  many characters are shown) and moves or hides letters, underlines and
  pictures. So a typing text never jumps to the next line half-way
  through a word, a right-to-left text types from the right, and the words
  of a waving text stay where line breaking put them.
- **Moves are exact and the same everywhere.** A wave is a sine of the
  effects clock and the letter's x (one wave every 4 ems, 1.5 a second),
  a shake comes from a hash of the letter's order and the step of time (15
  steps a second), not a random number generator, so every frame, both
  renderers and every device agree. Pixel art moves by whole texels (the
  game's pixels times the font's detail); smooth outline fonts move
  smoothly. Underlines and lines through words are cut per word in a
  moving run, so they move with their letters.
- **Typing is a time, not a count.** `Text.typingSpeed` (letters a second,
  0 = off, written only when set) and `Text.typingStart`, a game time
  (runtime only, replicated with the rest of the Text: protocol 21). A
  new or spawned text starts at the end of the tick it appears in;
  changing a text's words from a script restarts it (the same words do
  not). `typingTimeline` works out when each character appears (spaces and
  line breaks take a letter's time too, pauses add their seconds, speeds
  multiply), and `typingProgress` how far it is at the time the picture
  shows. Nothing is sent per letter: a player who joins late, or whose
  picture is a little behind, sees the same letters for the same time.
- **Scripts**: `entity:skipTyping()` shows a text whole (start =
  `kTypingSkipped`), `entity:restartTyping()`, `entity:isTyping()` (pure,
  true until the last letter and the pauses after it). Client scripts may
  skip and restart their own texts, so "tap to skip" needs no server.
- **The typing sound is made on each device.** `Text.typingSound` (a
  sound asset) plays as letters appear, from what that device shows, by
  `runtime::TypingSounds` in the player and Studio: at most once a frame
  and 20 times a second per text, none for spaces, none when skipped, and
  none for a text first seen already finished. Sounds are never sent over
  the network (one blip per letter per player would be most of the
  traffic).
- **Moving texts redraw every frame.** The FrameRecorder skips frames that
  did not change; waving, shaking and typing texts change every frame, so
  they are recorded as different and drawn. Log line (once): "Text effects:
  letters that wave, shake or type out, moved where they are drawn (...)",
  read by both phone picture checks in the rich-text and top-down scenes.
- **Studio**: buttons Wave, Shake, Pause and Slow under a rich Text (the
  48a tag logic), "Preview Typing" / "Type Again" and "Show Whole" for a
  text that types, which play it in the Scene view without starting the
  game (`SceneRenderOptions::typingPreview`); while playing, the game's
  own time. The smoke test waves a picture and previews typing.
- **Checks**: the rich-text test scene gets a waving and shaking line in
  the built-in and Inter fonts and a typing box (`gpu_pictures_rich-text`
  compares both renderers at frames that catch them mid-move and
  mid-type); the top-down example's Garden Sign types out with a sound, a
  pause, a slow "..." and waving words.

## Consequences

- Dialogue can type out with a voice-like blip, wait, slow down, and make
  words wave or shake, in the world and on the screen, in every writing
  system the engine shapes, on every device, in step online.
- Old projects and texts without the new tags are unchanged (the same
  layout and pictures; only `Text.typingSpeed` turns typing on).
- A text that waves, shakes or types is drawn every frame, which costs a
  little battery on phones while it moves (typing stops costing when it
  ends).
- Letters move only up, down and sideways: no turning, growing or colour
  cycling per letter (later milestones may add them as tags). The typing
  sound is one sound per text, not one per letter or a voice pitch.
- The chat, the objective line and Buttons still do not read tags.
