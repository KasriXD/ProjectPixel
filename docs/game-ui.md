# Game UI: panels, bars and buttons

Besides Text ([text.md](text.md)), games can show **Panels** (boxes and
pictures), **Bars** (health, energy, progress) and **Buttons**, on the screen
or in the world. Design: [ADR 0042](adr/0042-engine-power.md).

**Status:** implemented. Unit tests cover where panels, bars and buttons go,
how full bars are drawn, finding the button under a point, buttons only one
player sees, and disabled buttons; a px-player screenshot shows a HUD panel,
bars and a button. px-player (mouse, fingers, taps) and Studio's game view
(mouse) turn presses into the button's action; that part has not been tried
by hand yet.

The Toolbox's **UI** has a **Health Bar** and a **Button** to start from.

## Where things go

Panels, bars and buttons are placed like texts:

- **On the screen** (`screen` on; buttons always are): the entity's position
  is in screen pixels, measured from the **anchor** point of the screen:
  anchor `top-left` with position (8, 8) is 8 pixels in from the top-left
  corner; `bottom-right` with (-8, -8) is 8 pixels in from the bottom-right
  corner. They stay put when the camera moves, and are never darkened by
  Lighting.
- **In Player Screen** (the service in the Explorer): every player gets their
  own copy, drawn over the level, and [client scripts](client-scripts.md) on
  their computer change it. This is the place for a player's own screen.
  Texts, panels, bars and buttons in **Loads First** are the loading screen.
- **Inside a player's character** (as a child of the Player entity), screen
  things are that player's own: only they see them (and only they can press
  those buttons) in multiplayer; the server's scripts change them.
- **In the world** (`screen` off): the thing sits at the entity with its
  anchor point there, moving with it. A Bar's **offset** puts it above a head:
  (0, -14).

## Panel

A box: **size**, **color**, a **borderColor** line **borderWidth** thick, and
an optional **texture** (with **source**) stretched over it. Use panels as a
backdrop behind HUD texts, a window, or a picture on the screen.

## Bar

**value** out of **max**, filling in **direction** (right, left, up or down)
with **fillColor** over **backColor**. Scripts change it:

```lua
function Health:hurt(amount)
    self.hp = math.max(0, self.hp - amount)
    World.find("Health Bar"):set("Bar", "value", self.hp)
    -- or smoothly: Tween.to(World.find("Health Bar"), {["Bar.value"] = self.hp}, 0.3)
end
```

## Button

A **label** in a box of **size**, with **color**, **hoverColor** (mouse over
it), **pressedColor** (held down), **textColor**, **borderColor** and
**textScale**. Clicking or tapping it presses its **action**, an input action
of the project, exactly as a key bound to that action would. So scripts read
buttons with `Input`:

```lua
function Shop:Tick()
    if Input.wasPressed("shop") then   -- the SHOP button, or a key bound to "shop"
        Game.setObjective("The shop is open")
    end
end
```

Add your own actions in Studio's Project Settings (Input actions), for example
`shop` with no keys at all, and set the button's action to it. Turn
**enabled** off to grey a button out; hidden buttons (visible off) cannot be
pressed.

Because a button is an input action, it works in multiplayer without anything
special: each player's presses travel with the rest of their input, and
`Input.wasPressed("shop", player)` tells you who pressed it.

## Phones and tablets

Screen items are drawn in game pixels, so they grow and shrink with the
game: on a phone, whose screen is small, they are small too. A pixel game
shown at 6x on an iPhone has readable text; a high-resolution game's 20-pixel
text is only about 1 mm tall there.

**Project Settings > Screen items on phones** (and **on tablets**) draws
every screen item larger on those screens: 100% (as designed) to 300%.
Items keep their anchors: one in the top-right corner stays in that corner,
just larger, and its position (measured from the corner) grows with it, so
leave room between items. Buttons are pressed where they are drawn.
For games drawn at whole-number scales (crisp pixels) the size is rounded
to whole screen pixels, so 125% at 6x becomes 8 screen pixels a game pixel
(133%). Computers always show screen items as designed. In project.json:
`"display": {"screenScale": {"phones": 1.5, "tablets": 1.25}}`.

A phone is a phone or tablet whose screen's shorter side is under 100 mm;
anything larger is a tablet. The top-down example shows its score at 150% on
phones:

![The top-down example on an iPhone 14 Pro (px-player --device iphone-14-pro): the score at 150%, top centre, clear of the pause button](images/phone-screen-items.png)

To see how your screen items look, test the game in Studio and pick a
phone or tablet next to *Game camera* ([studio.md](studio.md#phone-and-tablet-previews)),
or run `px-player --device iphone-14-pro`.

## Limitations

- No text boxes, sliders, lists or layouts that arrange things by
  themselves; place each thing yourself.
- Buttons respond to the mouse, fingers and taps, not to the keyboard focus
  or a gamepad (bind a key to the same action for those).
- In a phone's web browser the game cannot tell a phone from a computer
  yet, so screen items are shown as designed there.
- The touch controls' pause button sits in the top-right corner and can
  cover a screen item placed there (the phone previews show it); keep
  top-right items a little lower or to the left for phones.
