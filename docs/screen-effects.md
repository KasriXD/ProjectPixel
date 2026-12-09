# Screen effects

A **screen effect** changes the whole picture of the game, not one
sprite: bright things that **glow**, colours **graded** to a warm sunset
or a cold night, a soft **blur**, the picture **bent** by waves, a shock
wave or heat, or an **old screen** with scan lines and a curved glass.
You can use several at once; each works on what the one before made.
Since version 0.44.0.

![Four pictures. Top: the HD platformer as it is, and with a Glow (the sun, the clouds and the gems shine softly). Bottom: the shooter as it is, and with an Arcade Monitor look (curved glass, dark corners, scan lines and colour fringes)](images/screen-effects.png)

Effects work the same on every computer and phone: the GPU renderer
works them out on the graphics chip, the classic renderer and the
browser on the processor, and both make the same picture
([where effects run](#where-effects-run)).

## Adding an effect

Screen effects live in the **Screen Effects** service, in the Explorer
next to World, Atmosphere and Layers. Each item in it holds one effect.
There are three ways to add one:

- **The Toolbox**: open **Screen Effects (the whole picture)** and click a
  ready-made look (or drag it onto the scene). There are twelve: Glow,
  Sunset, Night, Black and White, Faded Memory, Under Water, Heat Haze,
  Shock Wave, Out of Focus, Old TV, Arcade Monitor and Handheld.
- **The Explorer**: right-click Screen Effects and pick **Create** > Glow,
  ColorGrade, Blur, Distortion, RetroScreen or Screen Shader.
- **The Inspector**: select the Screen Effects service and press
  **Add Effect**. The Inspector also lists the effects in the order they
  run, and which are off.

Then select the new item and change its settings in the Inspector. The
scene view shows the effects while you edit ([in Studio](#in-studio)).

## The effects

Sizes are in **game pixels**, so an effect looks the same at every
window size and on every phone. Each effect also has **enabled** (off:
it does nothing) and **coversScreen** ([screen items](#screen-items)).

### Glow

Bright parts shine softly onto what is around them: gems, the sun,
lamps, lasers, magic.

| Field | | Default |
|---|---|---|
| `threshold` | 0 to 1: how bright a colour must be to glow | 0.6 |
| `strength` | how much glow is added (0: none) | 1 |
| `radius` | how far the glow spreads, in game pixels | 6 |
| `tint` | the glow's colour is multiplied by this | white |

A colour glows when its brightest part (red, green or blue) is above the
threshold, and the more above it, the more it glows. A light background
glows too when it is above the threshold: keep the threshold above your
background's brightest colour. In the HD platformer the peach sky is 246
of 255 (0.965), so its Glow uses 0.97: only the sun, the clouds and the
gems shine.

### ColorGrade

Changes every colour of the picture at once.

| Field | | Default |
|---|---|---|
| `brightness` | -1 to 1: darker or lighter | 0 |
| `contrast` | 0 to 3: 0 grey, 1 as it is, more: stronger | 1 |
| `saturation` | 0 to 3: 0 black and white, 1 as it is, more: stronger colours | 1 |
| `hue` | degrees every colour turns round the colour wheel | 0 |
| `warmth` | -1 (colder, bluer) to 1 (warmer, more orange) | 0 |
| `tint` | multiplies every colour | white |
| `lookup` | a look-up picture ([look-up pictures](#look-up-pictures)) | none |
| `amount` | 0 to 1: how much of the graded picture is used | 1 |

They are worked out in this order: contrast and brightness, then
saturation, hue, warmth and tint, then the look-up picture, then
`amount` mixes the result with the picture as it was. Saturation and hue
work as the web's colour filters do (CSS `saturate` and `hue-rotate`).

### Blur

The whole picture softly blurred: out of focus, a dream, behind a menu.

| Field | | Default |
|---|---|---|
| `radius` | how far each pixel spreads, in game pixels | 2 |

### Distortion

The picture bent: things are drawn from a little further along.

| Field | | Default |
|---|---|---|
| `kind` | `"wave"`: under water; `"ripple"`: rings spread from the centre (a shock wave); `"heat"`: shimmering air; `"lens"`: a bulge (negative amounts pinch) | `"wave"` |
| `amount` | game pixels the picture moves (lens: how strongly it bulges) | 2 |
| `size` | game pixels from one wave or ripple to the next (heat: the size of its bubbles; lens: its radius) | 32 |
| `speed` | waves a second (heat: how fast it shimmers) | 1 |
| `centre` | ripple and lens: where, as parts of the screen across and down (0.5, 0.5: the middle) | 0.5, 0.5 |

An amount of 0 costs nothing: the top-down example keeps its ripple at
0 and only raises it for a moment when a gem is collected
([from a script](#from-a-script)).

### RetroScreen

An old TV, arcade monitor or handheld.

| Field | | Default |
|---|---|---|
| `scanlines` | 0 to 1: how dark the lines between rows are | 0.35 |
| `lineSize` | game pixels from one line to the next | 1 |
| `curve` | 0 to 1: how curved the glass is | 0.15 |
| `vignette` | 0 to 1: how much darker the corners are | 0.3 |
| `fringe` | game pixels red and blue are pushed apart at the edges | 0.5 |
| `grille` | 0 to 1: the red, green and blue stripes of an old monitor | 0 |
| `noise` | 0 to 1: the picture's grain | 0.04 |
| `flicker` | 0 to 1: the brightness wavers | 0 |
| `colors` | shades of each of red, green and blue, 2 to 64 (0: all) | 0 |

A RetroScreen covers the screen items by default (the glass is in front
of everything).

### Screen Shader

Your own effect, written in the shader language ([shaders.md](shaders.md)).
Give it a `shader` and set its params in the Inspector (`shaderParams`,
as a sprite's). In a screen shader, `sample(uv)` reads the screen as
drawn so far (smoothly between its pixels) and `color` starts as the
screen's colour at this pixel. Use `uv` (0 to 1 across the screen) rather
than `pixel` and `size`: the processor may work on a smaller copy of a
large screen ([where effects run](#where-effects-run)). A `margin` means
nothing on the whole screen and is ignored.

```lua
-- Sepia: an old photograph.
param amount = 1 from 0 to 1
local grey = dot(color.rgb, vec3(0.299, 0.587, 0.114))
color.rgb = mix(color.rgb, vec3(grey * 1.07, grey * 0.74, grey * 0.43), amount)
```

## Several at once

The effects run **in the order of the Explorer**, top to bottom, each on
the picture the one before made: a Glow and then a RetroScreen gives a
glowing picture on an old screen; the other way round, the scan lines
would glow too. To change the order, right-click an effect in the
Explorer and use **Order** (Run First, Run Earlier, Run Later, Run Last;
or Ctrl+[ and Ctrl+]), or drag it with Shift held onto the effect it
should come before. Up to 16 effects are worked out; more are left out.

### Screen items

The game's **screen items** (texts, panels, bars and buttons in Player
Screen: the score, the health bar) are drawn after the world. An effect
with `coversScreen` off (the default, except RetroScreen) works on the
world only, so the score stays sharp over a blurred level. Effects with
`coversScreen` on run after the screen items are drawn, over everything,
after all of those that are off. The engine's own menu, chat and touch
controls are never covered.

## Look-up pictures

A **look-up picture** is a colour table: for every colour, the colour to
show instead. Make one in any paint program, from a plain table, and
give it to a ColorGrade's `lookup`. It must be **N*N pixels across and N
down**, N from 2 to 64 (for example 64 x 8, 256 x 16 or 1024 x 32): N
squares of N x N side by side. In each square red grows from left to
right and green from top to bottom; blue grows from one square to the
next. Colours in between are mixed from the nearest cells, so even 8
steps are smooth. A picture of another size is not used (the log says
"Colour grading: the look-up picture ... is not N*N x N pixels").

To make a table: take a screenshot of your game, put the plain table
next to it, change the colours of both together in your paint program
(curves, levels, colour balance), then cut out the table and import it.
`tools/generate_test_games.py`'s `night_table` makes one in Python.

## In Studio

- The **scene view shows the effects while you edit**, so you see the
  look you are building. Turn this off with **Effects** in the scene
  view's toolbar, **View > Screen Effects**, or **Effects** on the
  ribbon's View tab (handy for placing things in a dark or blurred
  scene). While the game plays in Studio, effects are always on.
- Sizes in the scene view follow its zoom: a Glow of 6 game pixels
  spreads 12 screen pixels at 200%.
- The Toolbox's looks are each one undo step: Ctrl+Z takes one back out.
- The Inspector of the Screen Effects service lists the effects in order
  (and which are off); an effect's **Order** menu in the Explorer moves
  it ([several at once](#several-at-once)).

## From a script

`ScreenEffects.get(name)` finds an effect by its name in the Screen
Effects service (nil when there is none); `ScreenEffects.getAll()` gives
them all in order. Change a field with `set`, or smoothly with a tween:

```lua
-- A night falls slowly.
local night = ScreenEffects.get("Night")
night:set("ColorGrade", "enabled", true)
Tween.to(night, { ["ColorGrade.amount"] = 1 }, 3)

-- A shock wave when a gem is collected (the top-down example's Gem Ripple).
local ripple = ScreenEffects.get("Gem Ripple")
ripple:set("Distortion", "amount", 3)
Tween.to(ripple, { ["Distortion.amount"] = 0 }, 0.8)
```

In multiplayer, a server script's change reaches every player; a client
script may change effects for its own player only (an "I am hit" flash,
a blur behind its own menu).

## For players

The player's menu has **SCREEN EFFECTS: ON/OFF**
([settings](input-devices.md#settings)). Off, no game shows its effects
on that device: some people find blur, waves or flicker hard to look at,
and slow phones run faster without them. A game should never need its
effects to be playable.

## Where effects run

- **The GPU renderer** (computers, Android 10 and later, iPhones) works
  each effect out on the graphics chip, every frame, at the screen's own
  size. The log says "Screen effects: worked out on the graphics chip".
- **The classic renderer and browsers** work them out on the processor.
  It is slower, so a large screen is worked out on a smaller copy: at
  most half a million pixels on phones and in browsers (960 x 540) and 4
  million on computers (2560 x 1440). A pixel game is worked out at the
  largest whole number of its pixels that fits, so it stays sharp; then
  the copy is scaled up. Creators' Screen Shaders may take at most 24
  million shader machine steps a frame there; more, and they are skipped
  (with a warning in the log). The log says "Screen effects: worked out
  on the processor, on at most N pixels".
- A frame where nothing changed is not drawn again, even with effects,
  unless an effect moves by itself (waves, ripples, heat, grain,
  flicker, a shader that uses `time`): then every frame is drawn.

Both renderers make **the same picture** from the same screen: the
arithmetic is written twice (`engine/render/src/EffectsMachine.cpp` and
`engine/platform_sdl/shaders/effects.frag.glsl`), step by step in the
same order, with a sine of its own instead of the chip's. The picture
checks (`gpu_pictures_effects` and the test games) compare them: exact on
Vulkan and Direct3D 12; on Metal (Macs, iPhones) up to 150 pixels may be
one colour step apart, because Apple's shader compiler rounds some of the
arithmetic its own way.

## Examples

- The **top-down example** has a warm "Garden Light" ColorGrade, and a
  "Gem Ripple" Distortion that its "Ripple On Gems" script sets off
  each time a gem is collected (`scripts/gem_ripple.luau`).
- The **HD platformer** test game has a "Gem Glow"; the **shooter** an
  "Arcade Monitor"; the **isometric** game a warm "Dusk" grade.
- `tests/data/effects` (a test scene for the picture checks) uses six
  at once: a Glow, a look-up picture, a ripple, a Screen Shader, a Blur a
  script turns on and off every 2 seconds, and an old screen.

## Limits

- Effects are proven equal in both renderers on the computers that run
  our tests (lavapipe, the Windows test machine) and the Android
  emulator, and within one colour step in a few dozen pixels on the macOS
  test machine; never on a real phone's graphics chip.
- Their speed on real phones is unmeasured. On the processor (old
  Android phones, browsers) a Blur or Glow over a large screen costs
  milliseconds a frame; moving effects make every frame be drawn.
- Effects cover the whole game picture: there is no effect for one
  layer or one camera's view only yet. Studio's game view and scene view
  show them; its other previews (the shader editor's) do not.
- Distortion moves what is drawn, not where things are: clicks and
  touches still go to where things really are.
