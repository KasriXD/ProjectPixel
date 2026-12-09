# Input devices and player settings

Games use **actions** (`move_left`, `jump`, …) and give each one keyboard keys
in `project.json` (see [project-format.md](project-format.md)). The player
turns every input device into those same actions, so a game made for the
keyboard is also playable with a gamepad and on a touch screen, with no work by
its creator. All devices can be used at the same time.

## Keyboard

The keys given in the project. In addition, outside the game:

| Key | Does |
|---|---|
| Esc | the menu (settings, quit) |
| R | restart the level (alone) |
| F5 | reload scripts and scenes from disk |
| F1 | debug overlay |
| F2 | screenshot |

## Gamepads

Any gamepad SDL knows (Xbox, PlayStation, Switch Pro, most others) works as
soon as it is connected. Each button stands for the keys a player would expect
it to:

| Gamepad | Keys it stands for |
|---|---|
| D-pad and left stick | arrows and W A S D |
| South (A / cross) | Space, Z, J |
| West (X / square) | X, K |
| East (B / circle) | C, E, L |
| North (Y / triangle) | V, Q, I |
| Start | Enter (and opens the menu) |
| Back / Select | Tab, Backspace |
| Left shoulder | Shift |
| Right shoulder | Ctrl |

A button presses every action bound to any of its keys
(`runtime::padButtonForKey`). The left stick works in eight 45° sectors past
43 % of its travel, so running right with the stick a little high does not
also press up (which jumps in many side-view games). It is also
[analog](#analog-movement): pushed part of the way, the player walks slower.

Gamepads work on phones and tablets too (Bluetooth or USB: Android, and
iPhones and iPads with a controller Apple supports). While one is used, the
touch controls step aside, and they come back when the screen is touched
(setting **Touch controls: Auto**). "Controller connected" shows for a moment
when one is connected (and "disconnected" when it goes). Gamepads that
rumble do so when the game [vibrates](#vibration).

An action bound only to other keys (F keys, digits, P, …) is not reachable
with a gamepad. Creators who want pad support use keys from the table.

In the menu: the D-pad moves and changes values, South chooses, East or Back
closes it. The launcher's lists and buttons work with a gamepad too.

## Touch controls

![The floating joystick where the thumb landed, pushed right, and the round JUMP button](images/touch-joystick.png)

On touch laptops the player draws on-screen controls when the screen is
first touched, on phones and tablets from the start (setting **Touch
controls: Auto**):

- a **joystick**, bottom left, for games with `move_` actions. Floating (the
  default): it appears wherever the left thumb lands in the lower left of
  the screen (the border beside the game included, on phones wider than
  the game), and follows a thumb that slides past its edge, so turning back
  responds at once. Fixed: it stays in its place. Or a **direction pad**
  instead (setting **Joystick: D-pad**): a cross when the game has `move_up`
  or `move_down`, two arrows otherwise; a thumb between two arrows presses
  both (diagonals), because the pad goes by the direction from its centre;
- one round button for each other action, bottom right, at most four; the
  first (usually jump) is the largest. Labels are the first five letters of
  the action's name, made smaller when they would not fit. A pressed button
  lights up and shrinks a little, and (with **Vibration** on) the phone gives
  a short tap;
- a pause button, top right, which opens the menu. Tap a row of the menu to
  choose it (a row at the edge of a menu that scrolls is chosen first, then
  changed with a second tap).

The joystick is [analog](#analog-movement): a thumb half way out walks, all
the way out runs; there is a small dead zone in the middle and full speed a
little before the edge. Pushed past half way it also holds the `move_`
actions of its direction (in eight 45° sectors, like a gamepad's stick), for
scripts that read actions.

Sizes are physical: buttons are about 12 mm across, the first one 15 mm and
the joystick 24 mm, about the size of a thumb, on any phone or tablet
(**Button size**: small, medium, large scales them). The player works out
millimetres from the screen's density (`SdlPlatform::virtualPixelsPerMm`),
and keeps every control within a share of the screen's height, so they fit
on very small screens and stay easy to hit on large ones. The layout comes
from `runtime::TouchControls`.

Several fingers work at once (a thumb on the joystick and one on a button).
Touches slightly outside a button still count. A thumb that lands on one of
the game's own on-screen buttons presses that button, not the joystick.

To try the touch controls with a mouse: `px-player --touch` (the mouse acts
as one finger).

## Your layout

**Players** move and resize the controls for themselves: **Move touch
controls...** in the menu (shown when touch controls are). Drag a control to
move it (the joystick too: put it on the right to steer with the right
thumb, and the floating joystick then starts on the right half); pinch it
with two fingers, or choose it and press **SMALLER** or **BIGGER**, to
resize it. The size shows in millimetres under it. **RESET** goes back to
the game's own layout, **DONE** (or the back button, Escape, or a gamepad's
East) keeps it. The game is paused meanwhile, playing alone; online it goes
on and the player stands still. A player's layout is kept per game, in
the player's preferences folder (`touch-layouts/<game id>.json`), on top of
the creator's: a game update that moves a button the player never touched
moves it for them too.

![Moving the touch controls: the joystick chosen (35 mm), the jump button moved and made bigger](images/touch-layout-edit.png)

**Creators** place the controls in Studio: **File > Touch Controls...** (or
*Touch* in the Project group of the Home and Publish tabs). The preview is the game's screen as
on a phone (or a tablet) held sideways, laid out by the same code the
player uses. Drag the joystick and the buttons to place them; choose one
to set its width in millimetres or put it back in its automatic place.
Under **Buttons**, choose which buttons there are (up to 8, each for an
action), and their labels (up to 8 letters); the first is the largest.
**Show touch controls on phones and tablets** off means the game draws its
own on-screen buttons (UI buttons that press actions, [game-ui.md](game-ui.md));
phones then show only the pause button. **Apply and Save** writes
`settings.touchControls` in project.json ([project-format.md](project-format.md)).

![Studio's Touch Controls: the game's screen as on a phone, the jump button dragged to the middle](images/studio-touch-controls.png)

Controls always stay on the screen, however near its edge they are put, and
sizes stay within a share of the screen's height (as automatic ones do).

## Screen shapes

Phones and tablets come in many shapes: tall and wide phones (19.5:9,
20:9), tablets (4:3), notches and camera holes, rounded corners and home
bars. Every game is drawn inside the screen's **safe area** (what the
system says is clear of those), as large as fits: at whole-number scales for
crisp pixels, or any scale with *Fit window* (Project Settings > Scaling, or
the player's **Scaling** setting). Outside it the screen is black, like the
borders around a game on a computer.

**Other screen shapes** (Project Settings, `settings.display.fit`):

- **Borders around the game** (the default): the game keeps its exact
  size; a screen longer than the game has black borders at its sides (or
  top and bottom).
- **Show more of the world** (`"expand"`): the game's own screen grows on the
  longer side instead, up to twice as long: a 320 x 180 game is 400 x 180 on
  a 20:9 phone and 320 x 240 on a 4:3 tablet. Cameras show more of the
  level, screen items placed from a corner (their anchor) stay in their
  corners, and the touch controls are laid out for the screen. The
  top-down example does this.

**Phones held** (`settings.display.orientation`): **sideways** (landscape),
**upright** (portrait), **either way** (turns with the phone; best with
*Show more of the world*), or **as the resolution is shaped** (the default:
a 320 x 180 game sideways, a 180 x 320 game upright). The launcher turns
either way; a game turns the phone its way when it starts, and the launcher
is free to turn again when it ends. On a computer the window simply has the game's shape. Turning a
phone or resizing a window lays everything out again.

To see a phone's shape on a computer: `px-player PROJECT --window-size
844x390 --safe-area 47,0,47,21` (an iPhone held sideways: its notch on the
left and right, its home bar at the bottom; add `--touch` for the touch
controls). Insets are left, top, right, bottom in window points.

Or name a device: `px-player PROJECT --device iphone-14-pro` (also
`iphone-se`, `android-phone`, `android-small`, `ipad`, `android-tablet`, `computer`,
`laptop`) gives the window that device's shape in points, held the way the
game is, with its safe area, its density (so the touch controls have their
real size in millimetres) and its text size, and counts it as a phone or
tablet (touch controls on, screen items at the game's phone or tablet size).
Studio previews the same devices while you test
([studio.md](studio.md#phone-and-tablet-previews)).

![A 20:9 phone shape with a notch: the top-down example shows 375 x 180 of its world inside the safe area](images/screen-shapes-expand.png)

## Text size

The player's own text and menus (the objective line, hints, the menu,
chat, notices, the connection box, the touch layout editor's words) size
themselves for the screen:

- Letters are at least **16 points** tall, in the system's own points:
  about 2.5 mm on a phone, about 4 mm on a computer screen (which is seen
  from further away). A pixel game drawn large already has big letters, so
  it looks exactly as before; a high-resolution game (1280 x 720, say) gets
  its menu drawn two or three times larger instead of tiny.
- The size is always a whole number of screen pixels per letter pixel, so
  the pixel font stays crisp.
- It never grows so large that the menu stops fitting: at least about 25
  letters across and four rows of the menu (it scrolls).
- With touch controls on, the menu's rows are half again as tall, so a thumb
  hits the right one.

The **Text size** setting (normal, large, largest) makes it 1.5 or 2 times
larger, as far as the screen allows. The player logs the size it chose
("Player text at 6 screen pixels a letter pixel (menus 320x180); a phone
screen, ...").

A game's own screen items (its HUD made of texts, panels, bars and buttons)
are the creator's: they are drawn in game pixels as designed, and the
creator can make them larger on phones and tablets
([game-ui.md](game-ui.md#phones-and-tablets)).

## Analog movement

Input frames carry how far the stick is pushed, as well as the actions held:
a vector at most 1 long (right and down positive), from the touch joystick or
a gamepad's left stick. The keyboard and the direction pad give full speed in
eight directions (a diagonal is 1 long too).

The built-in controllers use it: the side-view controller runs at the push's
share of its top speed, the top-down one moves in any direction (not only
eight) at its share of its speed and faces that way. Scripts read it with
`Input.moveVector(player?)` (see [scripting-api.md](scripting-api.md)).

Online it is part of each input frame (protocol version 11,
[multiplayer.md](multiplayer.md#protocol)); the server shortens anything
longer than 1, so a changed client cannot run faster.

## Vibration

`Input.vibrate(strength, seconds?, player?)` makes a phone or gamepad
vibrate: `strength` from 0 to 1, for up to 2 seconds (default 0.1).

- On the server (and playing alone): the player given, or everyone without
  one. Online, several in one tick for the same player become one (the
  strongest, the longest), and the player's app starts a new one within
  50 ms only if it is stronger.
- In [client scripts](client-scripts.md): this device.

What vibrates: on Android the phone's motor (the app asks for the `VIBRATE`
permission; SDL's `VIBRATOR_SERVICE`), on iPhones the Taptic Engine (Core
Haptics, `engine/platform_sdl/src/IosHaptics.mm`), and every connected
gamepad that rumbles. iPads, most computers and the browser have nothing to
vibrate, and ignore it. Players who turn **Vibration** off feel nothing, from
games or from the touch buttons.

## Settings

The menu (Esc, Start, the pause button or Android's back button) holds the
settings. They belong to
the device, not the game, and are saved at once, in the player's preferences
folder (`settings.txt`, for example `%APPDATA%\ProjectPixel\player` on
Windows and `~/.local/share/ProjectPixel/player` on Linux):

| Setting | Values | |
|---|---|---|
| Volume | 0-100% (80%) | all sound; "no sound" when the device has none ([audio.md](audio.md)) |
| Music | 0-100% | the games' music |
| Effects | 0-100% | everything else |
| VSync | on, off | off can tear but has less delay |
| Frame limit | none, 30, 60, 120 | saves battery; not in browsers, which pace frames themselves |
| Battery saver | auto, on, off | at most 30 frames a second; auto: on when on the battery with 20% or less left ([battery saver](performance.md#battery-saver)) |
| Scaling | game default, pixel perfect, fit screen | pixel perfect keeps every pixel the same size, with borders; fit screen fills more of it |
| Text size | normal, large, largest | the player's text and menus ([text size](#text-size)) |
| Screen shake | on, less, off | how much games may shake the view: less is half as far, off never ([cameras](cameras.md#shake)) |
| Screen effects | on, off | glow, blur, waves and old-screen looks over the whole picture; off: never (some players find blur or wobbling hard to look at; slow phones run faster) ([screen effects](screen-effects.md#for-players)) |
| Show FPS | on, off | frames drawn per second, top right (about 1 when nothing moves: [why](performance.md#nothing-moves)) |
| Touch controls | auto, on, off | auto: shown once the screen is touched (and always on phones and tablets), hidden while a gamepad is used |
| Joystick | floating, fixed, D-pad | how the touch controls move the player |
| Button size | small, medium, large | the touch controls' size (medium: about 12 mm buttons) |
| Vibration | on, off | games' vibrations and the touch buttons' taps |
| Move touch controls... | | [your layout](#your-layout) for this game |

When the settings do not fit on the screen, the menu scrolls (arrows show
there are more). The game keeps running at its fixed tick rate whatever the frame rate. Playing
alone, the menu pauses the game; in multiplayer the game goes on.

Runs with `--frames` (tests and screenshots) ignore saved settings, so their
results do not depend on the computer. `--touch` turns the touch controls on
for that run only.

In the browser the settings last until the tab is closed.
