# Shaders

A **shader** changes how a sprite's picture looks while the game runs:
an outline around a key, a white flash when an enemy is hit, a band of
light sweeping over a gem, a second player's clothes in another colour,
a sprite that dissolves. You write it once, in a few lines, and give it
to as many sprites as you like; each sprite can set the shader's
**params** (its own outline colour, its own speed). Since version 0.43.0.

A sprite also has a **blend mode**: how its picture is laid over what is
behind it (covering it, adding light, or darkening it).

![The shader editor in Studio: the outline shader's code on the left; on the right the key as it is and with the shader (a light yellow line around it), the edge colour for the preview, and the words of the language](images/shaders.png)

Shaders work the same on every computer and phone: the GPU renderer
works them out on the graphics chip (Vulkan, Direct3D 12, Metal), the
classic renderer and the browser on the processor, and both make the
same picture ([where shaders run](#where-shaders-run)).

## A first shader

A shader is a text file ending in `.shader` (usually in the project's
`shaders/` folder). This one turns the sprite towards a colour:

```lua
-- Flash: the sprite turns towards a colour for a moment (hit, pick-up).
param amount = 0 from 0 to 1
param tint = #ffffff
color.rgb = mix(color.rgb, tint.rgb, amount)
```

The lines run **once for every pixel of the sprite's picture** (its
frame, when the picture is a sprite sheet). `color` starts as that
pixel's colour; whatever is in `color` at the end is drawn. Here the
colour is moved `amount` of the way towards `tint`: nothing at 0, all
white at 1.

To use it: give a sprite the shader (its **shader** field), then set
`amount` for that sprite in the Inspector, or from a script when the
player is hit ([from a script](#from-a-script)).

## The language

It looks like the scripts' language (Luau), made small:

| Write | What it does |
|---|---|
| `-- words` | A comment: ignored. |
| `local glow = 0.5` | A value of your own, from here to the end of the block it is in. |
| `glow = glow * 2` | Changes a value. `color` is the only given value you can change. |
| `color.rgb = ...`, `color.a = 0` | Changes some parts of a value (see below). |
| `if a > b then ... elseif ... else ... end` | Runs lines only when something is true. |
| `for i = 0, 3 do ... end` | Runs lines for i = 0, 1, 2, 3 (`for i = 10, 0, -2` counts down by 2). The numbers must be fixed: at most 64 rounds. |
| `param name = value` | A value each sprite can set ([params](#params)). |
| `margin 2` | Room around the frame, in picture pixels, for outlines and glows that reach outside it (at most 32). |

**Numbers and vectors.** A value is one number or a group of 2, 3 or 4
numbers: `vec2(x, y)`, `vec3(r, g, b)`, `vec4(r, g, b, a)`, or a colour
written `#ff8800` (`#ff880080` with see-through-ness). Colours are 0 to
1 in a shader (`#ff8800` is 1, 0.53, 0, 1). Pick parts with letters:
`.x .y .z .w` or `.r .g .b .a`, several at once (`color.rgb`,
`uv.yx`). Sums work on every part: `color.rgb * 0.5` halves the three
colours; `vec2(1, 2) + 1` is `vec2(2, 3)`.

**Sums and tests:** `+ - * /`, `%` (what is left after dividing), `^`
(to the power of), `< <= > >= ==`, `~=` (not equal), `and`, `or`,
`not`, `true`, `false`.

**Given values:**

| Name | What it is |
|---|---|
| `color` | The colour of this pixel (red, green, blue, see-through-ness, each 0 to 1). It starts as the picture's colour. |
| `uv` | Where this pixel is in the frame: 0 to 1 across (`uv.x`) and down (`uv.y`). In the margin it is below 0 or above 1. |
| `pixel` | Where this pixel is in picture pixels, from the frame's top left (the middle of the first pixel is 0.5, 0.5). |
| `size` | The frame's size in picture pixels. |
| `texel` | One picture pixel in uv units (1 / size): `uv + vec2(1, 0) * texel` is the pixel to the right. |
| `time` | Seconds the game has been running on this screen, for effects that move ([how fast](#how-fast)). |
| `pi` | 3.14159..., half a turn in radians. |

**Functions:**

| Function | What it gives |
|---|---|
| `sample(uv)` | The picture's colour at uv; transparent outside the frame (a shader can never read another sprite's picture). |
| `mix(a, b, amount)` | Between a and b: a at 0, b at 1. |
| `clamp(x, low, high)`, `min(a, b)`, `max(a, b)` | Keeping values in a range. |
| `step(edge, x)`, `smoothstep(low, high, x)` | 0 or 1, or a smooth change from 0 to 1. |
| `abs floor ceil fract round sign sqrt exp log` | The usual sums on one value. |
| `pow(x, y)`, `mod(x, y)` | The same as `x ^ y` and `x % y`. |
| `sin cos tan asin acos atan` | Angles, in radians. `atan(y, x)` is the angle of a direction. |
| `length(v)`, `distance(a, b)`, `dot(a, b)`, `normalize(v)` | Vector sums. |
| `luminance(c)` | How bright a colour looks, 0 to 1. |
| `random(p)` | A random number from 0 to 1, always the same for the same whole numbers in p (`random(floor(pixel))`). |
| `noise(p)` | Smooth random hills from 0 to 1 (clouds, dissolving). |

Studio's shader editor lists all of these with a line about each
([in Studio](#in-studio)). A shader cannot make functions of its own
and has no `while` loops: that is what keeps it safe ([limits](#limits)).

## Params

A `param` line makes a value each sprite can set:

```lua
param strength = 0.5 from 0 to 1   -- a number; Studio shows a slider from 0 to 1
param speed = 2                    -- a number without a range: Studio lets you drag it
param offset = vec2(1, 0)          -- two numbers
param tint = #ffd040               -- a colour; Studio shows a colour picker
```

The value after `=` is the **starting value**: what a sprite gets when
it does not set the param. A sprite sets params in its **shaderParams**
list, one `name=value` each: `strength=0.8`, `offset=1,0.5`,
`tint=#ff0000`. In Studio you never type those: the Inspector shows a
row for each param of the sprite's shader, and the row's name turns blue
when the sprite sets it (right-click it for "Back to the Shader's
Value"). A shader has at most 16 params (32 numbers in all).

## From a script

```lua
-- A white flash when hit (the sprite has the Flash shader) ...
function Drone:hit()
    self.flash = 0.08
    self.entity:setShaderParam("amount", 0.8)
end

-- ... gone after a moment.
function Drone:Tick(dt)
    if self.flash > 0 then
        self.flash -= dt
        if self.flash <= 0 then self.entity:setShaderParam("amount", 0) end
    end
end

print(self.entity:getShaderParam("amount"))   -- 0, or nil when not set

lamp:setShaderParam("tint", "#ff8800")          -- a colour as text
boat:setShaderParam("offset", "1, 0.5")         -- several numbers as text

enemy:set("Sprite", "shader", "Grey")           -- another shader, by its name
enemy:set("Sprite", "shader", nil)              -- no shader
glow:set("Sprite", "blend", "add")
```

A script on a client may change the shader settings of sprites it owns,
like other sprite fields ([client scripts](client-scripts.md)). In
multiplayer games the shader, the params and the blend mode reach every
player (protocol 14).

Every different set of param values is a different picture to work out
(see [how fast](#how-fast)): a script that moves a param smoothly every
tick makes a new picture every tick. Moving it in steps (the `Pulse`
script in `tests/data/materials` rounds to 1/32) lets the same few
pictures be used again.

## Blend modes

The sprite's **blend** field says how its picture is laid over what is
already drawn behind it:

| Blend | What it does | Good for |
|---|---|---|
| `normal` | Covers what is behind, by the picture's see-through-ness. | Almost everything. |
| `add` | Adds its colours to what is behind: only ever brighter; black does nothing. | Glows, fire, sparks, light beams, magic. |
| `multiply` | Multiplies what is behind by its colours: only ever darker; white does nothing. | Shadows, tinted glass, a dark vignette. |

Blend modes work with or without a shader, in both renderers. A sprite's
`tint` is part of its colour, so a multiply sprite with a grey tint
darkens less.

## In Studio

- **Make a shader:** Assets panel, **+ New > Shader...**, give it a name.
  It opens in the shader editor with a small example to change.
- **Ready-made shaders:** the Toolbox has a **Shaders** section (Outline,
  Flash, Shimmer, Grey, Colour Swap, Dissolve, Scan Lines). Select a
  sprite and click one, or drag it onto a sprite in the Scene or the
  Explorer: it is copied into your project and the sprite uses it.
- **Give a sprite a shader:** in the Inspector, the Sprite's **Shader**
  field (or drag a shader from the Assets panel onto the sprite). Under
  it come the shader's params and the **Blend** field. Changing the
  shader clears the old shader's params. Undo works for all of it.
- **The shader editor** (double-click a shader in the Assets panel, or
  **Edit Shader** in the Inspector): the code on the left, and on the
  right a live preview of a picture **as it is** and **with the
  shader**. Pick the picture in the list above it, or press **Selected**
  for the selected sprite's. Under the preview you can try param values
  (only for the preview; **Starting values** puts them back), and for
  shaders that use `time`, a time slider and a **Time runs** box. **Words
  of the language** lists every value and function: double-click one to
  put it in the code. Typing suggests words too (Ctrl+Space).
- **Mistakes** are marked on their line, with what is wrong in plain
  words and a **Go to line** button. **Until the mistake is fixed, sprites
  keep the last version that worked**, in the Scene and in play mode.
  The line under the code tells how many of the 256 steps the shader
  uses, its params and its margin.
- **Save** saves the shader; **File > Save All** saves every changed
  shader and script. Unsaved changes are already shown in the Scene.

## How fast

A shader does not run every time a sprite is drawn. The picture it makes
is worked out **once** for each picture frame, shader and set of param
values, kept, and then drawn like any picture: a hundred coins with the
same shader cost one picture. Sprite sheet frames are each worked out
when first shown.

- A shader that uses `time` is worked out again whenever the time
  changes, that is, every frame it is on the screen. Keep those for a
  few sprites (the gem's shimmer, a boss).
- On the processor (the classic renderer, browsers), pictures that
  change with the time share a budget of 8 million steps a frame; a
  picture over it waits a frame (it moves a little less smoothly, but the
  game does not slow down).
- Shaded pictures may use up to 64 MiB; ones not drawn for a while are
  let go and worked out again when needed.
- Studio's shader editor shows the steps a shader takes for each pixel:
  fewer is faster, most effects need 5 to 50.

## Where shaders run

| Where | Who works the pictures out |
|---|---|
| GPU renderer: Windows, Mac, Linux, Android phones (Android 10 and newer), iPhones | The graphics chip, with one shader of the engine's own that runs any creator's shader. |
| Classic renderer (older phones, computers whose graphics the GPU renderer cannot use), the browser player | The processor, step by step, exactly as the graphics chip does. |

Both make the same picture (the checks compare them pixel by pixel),
so a creator never has to write a second version. The player's log says
which it is: "Shaders: worked out on the graphics chip" or "Shaders:
worked out on the processor (the classic renderer draws their
pictures)".

## Limits

Shaders written by anyone run on players' phones, so they are checked
and limited. Publishing refuses a game with a broken shader (the
package check compiles every shader); players' engines compile them
again and draw a sprite with a broken shader as it is, without it, and
the log names the shader and the line.

| Limit | Why |
|---|---|
| At most **256 steps** (each sum or function is a step; loops count every round) | A shader always finishes quickly: there are no `while` loops and every `for` loop has fixed numbers. |
| At most **64 rounds** in a `for` loop | The same. |
| At most **16 params**, 64 different fixed numbers, names up to 32 letters, 64 KiB of text | What the graphics chip is given for each sprite. |
| `margin` at most **32**; the frame with its margin at most 4096 pixels a side | Bigger pictures are drawn without the shader (the log says so). |
| `sample()` reads only the sprite's own frame | A shader can never read other pictures or the screen. |
| Values stay between -10^18 and 10^18; dividing by 0 gives 0; `sqrt` and `log` of negative numbers give 0 | No step can make a "not a number" that draws differently on different chips. |

## Examples

- **The top-down example** (`examples/topdown`): the key has the
  Outline shader with a pale yellow edge, the gems the Shimmer shader.
- **The shooter test game:** drones flash white through the Flash shader
  when hit (`drone.luau`).
- **The HD platformer test game:** the gems shimmer (a smooth picture).
- **`tests/data/materials`:** every library shader, scripts moving a
  param (`pulse.luau`) and turning a sprite with an outline by quarter
  turns (`quarter_turn.luau`), a grown and mirrored outline, and multiply
  and add blend modes. It is one of the picture
  checks (`gpu_pictures_materials`, and both phone picture checks): the
  GPU renderer and the classic renderer must draw it the same.

See also: [components.md](components.md#sprite) (the Sprite fields),
[project-format.md](project-format.md) (shader assets),
[scripting-api.md](scripting-api.md) (`setShaderParam`,
`getShaderParam`), [ADR 0068](adr/0068-shaders.md).
