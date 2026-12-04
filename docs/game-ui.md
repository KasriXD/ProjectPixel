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

## Limitations

- No text boxes, sliders, lists or layouts that arrange things by
  themselves; place each thing yourself.
- Buttons respond to the mouse, fingers and taps, not to the keyboard focus
  or a gamepad (bind a key to the same action for those).
