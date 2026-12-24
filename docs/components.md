# Component reference

Generated from the component descriptors in `engine/scene/src/ComponentInfo.cpp` with
`px-headless --print-component-reference`; do not edit by hand. The scene file
format, Studio's inspector and this page all come from the same table.

In scene files each component is an object of fields under the entity's
`components` (see [project-format.md](project-format.md)); fields that are left
out take their default. Runtime fields are simulation state: they are not
saved, and Studio shows them read-only while the game is playing.

## Transform

*General.* Position, rotation and scale.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `position` | vector | [0, 0] |  | Position relative to the parent, in world units (pixels at zoom 1). Y points down. |
| `rotation` | number | 0 |  | Rotation in degrees, clockwise, relative to the parent. |
| `scale` | vector | [1, 1] |  | Scale relative to the parent. Negative values mirror. |

## Sprite

*Rendering.* Draws an image (or part of one) at the entity's position.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `texture` | asset | required | a texture asset | The image to draw. |
| `source` | rectangle | [0, 0, 0, 0] |  | Part of the image to draw, in texels [x, y, w, h]. Empty = the whole image. |
| `size` | vector | [16, 16] | must be positive | Size in world units before scaling. |
| `pivot` | vector | [0.5, 0.5] |  | Point of the sprite placed at the entity's position: [0, 0] = top-left, [0.5, 0.5] = centre. |
| `tint` | colour | #ffffff |  | Colour multiplied with the image; alpha makes it transparent. |
| `layer` | integer | 0 |  | Draw order: lower layers are drawn first (further back). |
| `flipX` | boolean | false |  | Mirror horizontally. |
| `flipY` | boolean | false |  | Mirror vertically. |
| `visible` | boolean | true |  | Whether the sprite is drawn. |
| `shader` | asset | none | a shader asset | A shader that changes how the picture looks: outlines, flashes, waves, colour swaps (docs/shaders.md). None = drawn as it is. |
| `shaderParams` | list of text | 0 entries | 0 to 16 entries | The shader's params for this sprite, as name=value ("strength=0.5", "edge=#ffcc00"); params not listed keep the shader's starting values. |
| `blend` | text | "normal" |  | How the picture is laid over what is behind it: "normal" covers it, "add" adds its colours (glows, fire), "multiply" darkens by them (shadows, tinted glass). |
| `normalMap` | asset | none | a texture asset | A normal map: a picture laid out like the sprite's whose colours say which way each pixel faces, so lights follow its shape (docs/lighting.md#normal-maps). None = flat. |

## SpriteAnimation

*Rendering.* Plays frames on the entity's Sprite by changing its source rectangle.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `frames` | list of rectangles | required | 1 to 1024 entries | Frames as texel rectangles [x, y, w, h] of the sprite's image, in playing order. |
| `framesPerSecond` | number | 8 | must be greater than 0 and at most 240 | Playback speed. |
| `loop` | boolean | true |  | Start again after the last frame. |
| `playing` | boolean | true |  | Whether the animation plays when the game starts. |

Runtime: `time` (Seconds played so far.)

## Animator

*Rendering.* Plays animation clips on the Sprite: idle, run, jump and fall follow a controller's movement; scripts can play any clip.

Requires Sprite on the same entity.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `clip` | asset | none | a animation asset | Plays when no other clip applies (no controller, or its clip is not set). |
| `idle` | asset | none | a animation asset | With a controller: standing still. |
| `run` | asset | none | a animation asset | With a controller: moving (on the ground). |
| `jump` | asset | none | a animation asset | With a PlatformerController: going up in the air. |
| `fall` | asset | none | a animation asset | With a PlatformerController: coming down in the air. |
| `speed` | number | 1 | must be between 0 and 16 | Playback speed: 1 plays the clips at their own speed, 2 twice as fast. |
| `playing` | boolean | true |  | Whether clips advance (false holds the current frame). |

Runtime: `current` (The clip playing now.), `scripted` (The clip a script chose with entity:playAnimation (none: automatic).), `time` (Seconds into the current clip.)

## Tilemap

*Rendering.* A grid of tiles from a tileset image; can be solid ground.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `tileset` | asset | required | a texture asset | Image with the tiles, in cells of tileSize, numbered left to right, top to bottom from 0. |
| `tileSize` | vector | [16, 16] | must be positive | Size of one tile in world units and in tileset texels. |
| `tilesetColumns` | integer | 1 | must be at least 1 | Number of tile columns in the tileset image. |
| `solid` | boolean | true |  | Every non-empty tile blocks moving bodies. |
| `layer` | integer | 0 |  | Draw order: lower layers are drawn first (further back). |
| `tint` | colour | #ffffff |  | Colour multiplied with every tile. |
| `normalMap` | asset | none | a texture asset | A normal map laid out like the tileset, so lights follow the tiles' shapes (docs/lighting.md#normal-maps). None = flat. |
| `rows` | tile grid | required |  | The tiles, one string per row: tile numbers or '.' for empty, separated by spaces. The top-left tile is at the entity's position. |

## BoxCollider

*Physics.* A box that things collide with. Solid ones block what moves; triggers report overlaps. Like all colliders it turns with its entity (docs/physics.md).

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `size` | vector | [16, 16] | must be positive | Width and height of the box. |
| `offset` | vector | [0, 0] |  | Centre of the box relative to the entity's position. |
| `isTrigger` | boolean | false |  | Triggers do not block; they report overlaps to scripts (TriggerEnter/TriggerExit). |
| `oneWay` | boolean | false |  | A solid box that is only a floor: bodies jump up through it, walk through it sideways and land on top (platforms). |
| `upright` | boolean | false |  | Stays as it is however its entity turns (and keeps a physics body from turning). |

## CircleCollider

*Physics.* A circle that things collide with: balls, coins, wheels.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `radius` | number | 8 | must be positive | From its middle to its edge. |
| `offset` | vector | [0, 0] |  | Its middle relative to the entity's position. |
| `isTrigger` | boolean | false |  | Triggers do not block; they report overlaps to scripts (TriggerEnter/TriggerExit). |

## CapsuleCollider

*Physics.* A box with round ends that things collide with: characters that slip past corners, logs, pills.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `size` | vector | [12, 24] | must be positive | Width and height. The two shorter ends are round, so taller than wide stands and wider than tall lies down. |
| `offset` | vector | [0, 0] |  | Its middle relative to the entity's position. |
| `isTrigger` | boolean | false |  | Triggers do not block; they report overlaps to scripts (TriggerEnter/TriggerExit). |
| `upright` | boolean | false |  | Stays as it is however its entity turns (and keeps a physics body from turning). |

## PolygonCollider

*Physics.* Any outline that things collide with: hills, ramps, rocks, ships.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `points` | list of points | [[0, -8], [8, 8], [-8, 8]] | 3 to 64 points | The corners, one after the other around the shape, relative to the entity's position. The outline may bend inwards but not cross itself. |
| `offset` | vector | [0, 0] |  | Moves the whole shape. |
| `isTrigger` | boolean | false |  | Triggers do not block; they report overlaps to scripts (TriggerEnter/TriggerExit). |
| `oneWay` | boolean | false |  | A solid shape that is only a floor: bodies jump up through it, walk through it sideways and land on top (hills, bridges). |
| `upright` | boolean | false |  | Stays as it is however its entity turns (and keeps a physics body from turning). |

## KinematicBody

*Physics.* Moves by its velocity and stops at solid tiles and colliders (needs a collider and a Transform to move).

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `floating` | boolean | false |  | Seen from above: there are no floors or ceilings, and it slides along whatever it meets. Bodies with a TopDownController always do. |

Runtime: `velocity` (Units per second.), `onGround` (Standing on something.), `hitCeiling` (Bumped into something above this tick.), `hitWall` (Bumped into something sideways this tick.)

## PhysicsBody

*Physics.* Falls, slides, rolls, tumbles, bounces and stacks: crates, balls, rocks, planks. Characters stand on it and push it; scripts give it impulses. Its shape is its colliders and those of its children without a body of their own.

Requires Transform and a collider (BoxCollider, CircleCollider, CapsuleCollider or PolygonCollider) on the same entity.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `gravity` | number | 900 | must be between -10000 and 10000 | Pull downwards in units per second per second (0: top-down games, things that float). |
| `bounce` | number | 0 | must be between 0 and 1 | How much it bounces back when it hits something: 0 stops, 1 bounces back as fast as it came. |
| `friction` | number | 600 | must be between 0 and 1e+05 | How quickly it stops sliding on the ground, in units per second per second (without gravity: always). It is also what makes it roll instead of slide. |
| `rollingFriction` | number | 40 | must be between 0 and 1e+05 | How quickly it stops rolling on the ground, in units per second per second (0: it rolls on for ever). |
| `drag` | number | 0 | must be between 0 and 100 | Share of its speed lost per second in the air (0: none). |
| `mass` | number | 1 | must be greater than 0 and at most 1e+05 | Heavier things are harder to push and move less from impulses. |
| `maxSpeed` | number | 800 | must be between 0 and 1e+05 | Fastest speed on each axis, units per second. |
| `pushable` | boolean | true |  | Characters push it by walking into it. |
| `turns` | boolean | true |  | It rolls, tips over and spins. Off: however it is hit, it keeps the turn it has. |

Runtime: `velocity` (Units per second, of its middle.), `spin` (How fast it turns, degrees per second, clockwise.), `onGround` (Resting on something.)

## PlatformerController

*Gameplay.* Side-view running and jumping driven by the move_left, move_right and jump input actions.

Requires Transform, KinematicBody and a collider (BoxCollider, CircleCollider, CapsuleCollider or PolygonCollider) on the same entity.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `maxSpeed` | number | 110 | may not be negative | Top running speed, units per second. |
| `acceleration` | number | 1200 | may not be negative | Speed gained per second on the ground. |
| `deceleration` | number | 1600 | may not be negative | Speed lost per second on the ground with no input. |
| `airAcceleration` | number | 900 | may not be negative | Speed gained per second in the air. |
| `jumpSpeed` | number | 300 | may not be negative | Initial upward speed of a jump. |
| `gravity` | number | 900 | may not be negative | Downward acceleration, units per second squared. |
| `maxFallSpeed` | number | 420 | may not be negative | Falling speed limit. |
| `jumpCutMultiplier` | number | 0.44999998807907104 | must be between 0 and 1 | Fraction of upward speed kept when the jump button is released early. |
| `coyoteTime` | number | 0.07999999821186066 | may not be negative | Seconds after walking off a ledge during which jumping still works. |
| `jumpBufferTime` | number | 0.10000000149011612 | may not be negative | Seconds a jump press is remembered before landing. |

Runtime: `coyoteTimer` (Coyote time left.), `jumpBufferTimer` (Buffered jump time left.), `jumping` (Rising from a jump.)

## TopDownController

*Gameplay.* Top-down walking in all directions, driven by the move_left, move_right, move_up and move_down input actions.

Requires Transform, KinematicBody and a collider (BoxCollider, CircleCollider, CapsuleCollider or PolygonCollider) on the same entity.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `maxSpeed` | number | 80 | may not be negative | Top walking speed, units per second (also diagonally). |
| `acceleration` | number | 900 | may not be negative | Speed gained per second while a direction is held. |
| `deceleration` | number | 1200 | may not be negative | Speed lost per second with no input. |

Runtime: `facing` (Last direction moved in.)

## Player

*Gameplay.* Marks the player character; it respawns at its start position after falling below the kill plane. In multiplayer every player who joins gets a copy of it.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `team` | text | "" |  | The team this character is on (a team in Teams; empty: none). In multiplayer, players on that team spawn from this character; empty: anyone does. |

Runtime: `spawnPoint` (Where the player respawns (its position when the game started).), `owner` (In multiplayer, the id of the player controlling this character (0 when playing alone).), `name` (In multiplayer, the controlling player's name.), `away` (In multiplayer, the player's app is in the background or their connection was lost; the server keeps their place for a minute (PlayerAway, PlayerBack).)

## Camera

*Rendering.* A view of the game (docs/cameras.md). Every enabled camera is drawn in its area of the screen; the first enabled one is the main camera.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `follow` | entity | none |  | Entity to keep in the centre of the view (none: the camera's own position). |
| `zoom` | number | 1 | must be greater than 0 and at most 64 | Screen pixels per world unit. |
| `clampToBounds` | boolean | true |  | Keep the view inside `bounds`, or without bounds inside the level (the union of all tilemaps). |
| `rotation` | number | 0 | must be between -3600 and 3600 | Degrees the camera is turned clockwise: the world on the screen turns the other way. Pixel art stays sharp when turned with smooth movement. |
| `offset` | vector | [0, 0] |  | Added to the followed point, in world units: [0, -40] shows more of what is above the player. |
| `deadZone` | vector | [0, 0] | must be between 0 and 1e+05 | Width and height of a box around the centre of the view in which the followed entity moves without the camera moving (world units). |
| `smoothing` | number | 0 | must be between 0 and 10 | Seconds the camera takes to catch up most of the way (0: at once). 0.1 to 0.3 feels soft. |
| `lookAhead` | vector | [0, 0] | must be between 0 and 1e+05 | How far the view looks ahead of the followed entity, sideways and up or down, in the way it moves (world units). It keeps looking that way when the entity stops. |
| `bounds` | rectangle | [0, 0, 0, 0] |  | With clampToBounds, the view stays inside this world rectangle (x, y, width, height). Empty: inside the tilemaps. |
| `enabled` | boolean | true |  | Drawn. Turn cameras on and off to switch between them; the first enabled one is the main camera (sounds, the game's buttons). |
| `order` | integer | 0 | must be between -1000 and 1000 | With several cameras: higher ones are drawn on top of lower ones. |
| `area` | rectangle | [0, 0, 1, 1] | must be between 0 and 1 | Where on the screen the view is drawn, as parts of the screen (x, y, width, height): [0, 0, 1, 1] is all of it, [0.75, 0.05, 0.2, 0.2] a small map at the top right. |
| `background` | colour | #00000000 |  | Filled behind the view in its area (see-through: nothing, the cameras below show). |
| `border` | colour | #00000000 |  | A frame around the view, inside its area (see-through: none). For minimaps and split screens. |
| `borderWidth` | number | 1 | must be between 0 and 64 | How thick the frame is, in game pixels. |

Runtime: `shake` (How far a shake moves the view, world units (scripts: Camera.shake).), `shakeLength` (Seconds the shake lasts; it fades out over them.), `shakeStart` (The game's time when the shake started (seconds).), `position` (World point at the centre of the view.), `look` (How far it looks ahead now.), `lastTarget` (Where the followed entity was (for the way it moves).), `shakeOffset` (How far the shake moves the view now.), `shakeTurn` (How far the shake turns the view now (degrees).), `placed` (Placed once; it follows from there.)

## Tags

*Gameplay.* Labels for finding and classifying entities from scripts.

Written as a list of text directly: `"Tags": [...]`. Labels scripts can search for (World.findWithTag) and test (entity:hasTag).

## Scripts

*Scripting.* Luau behaviours that run on this entity.

Written as a list of scripts directly: `"Scripts": [...]`. Luau behaviours, each with its property values. They run in this order.

## AudioSource

*Audio.* Plays a sound from the entity while `playing` is true: a loop in the world (a waterfall, a machine) or the music of a place.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `sound` | asset | none | a sound asset | The sound to play. |
| `volume` | number | 1 | must be between 0 and 4 | 1 plays it as it is, 0.5 at half volume. |
| `pitch` | number | 1 | must be between 0.25 and 4 | Playback speed: 2 is an octave up and twice as fast. |
| `loop` | boolean | true |  | Starts again at the end (false: plays once each time it starts). |
| `playing` | boolean | true |  | Plays while true; scripts switch it (entity.soundPlaying). |
| `positional` | boolean | true |  | Heard from where the entity is: louder on screen, panned to its side. False: the same everywhere. |
| `range` | number | 0 | may not be negative | Positional: silent this far from the camera's centre, in world units (0: full volume on screen, fading over half a screen beyond it). |

## Text

*Rendering.* Text drawn with a font (an outline font at any size, or a bitmap font): in the world, or on the screen as part of the HUD.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `text` | text | "" |  | What it says (UTF-8; a new line starts a new line). |
| `font` | asset | none | a font asset | A font asset: an outline font or a bitmap font (none: the built-in 8-pixel font). |
| `size` | number | 0 | must be between 0 and 512 | Outline fonts: how tall the letters are, in game pixels (0: the font's own size). Drawn sharp at any size; bitmap fonts ignore it (use scale). |
| `scale` | number | 1 | must be greater than 0 and at most 64 | Size: 2 draws every pixel of the font as 2 by 2 (whole numbers stay crisp). |
| `color` | colour | #ffffff |  | The colour of the letters. |
| `anchor` | text | "top-left" | `top-left`, `top`, `top-right`, `left`, `center`, `right`, `bottom-left`, `bottom`, `bottom-right` | The point of the text placed at the entity's position. Screen texts: also the corner or edge of the screen the position is measured from. |
| `align` | text | "left" | `left`, `center`, `right` | How the lines of a text of several lines line up. |
| `direction` | text | "auto" | `auto`, `ltr`, `rtl` | Which way it reads: auto (from its first letter that has a direction: Arabic and Hebrew right to left), ltr or rtl. |
| `richText` | boolean | false |  | Rich text: tags in square brackets change words: [b]bold[/b], [i]slanted[/i], [u]underlined[/u], [s]struck through[/s], [color=gold]colours[/color], and put pictures in: [icon=coin] (docs/text.md#rich-text). "[[" shows a "[". |
| `typingSpeed` | number | 0 | must be between 0 and 1000 | Typing out: letters appear one after another, this many a second (0: all at once). Changing the text types it again; in rich text [pause=1] waits a second and [speed=2]...[/speed] types twice as fast (docs/text.md#typing-out). |
| `typingSound` | asset | none | a sound asset | A sound played as letters appear while it types out (on each player's device). |
| `wrapWidth` | number | 0 | may not be negative | Lines longer than this break between words, in font pixels (0: only where the text has new lines). |
| `lineSpacing` | number | 0 | must be between -64 and 256 | Extra space between lines, in font pixels. |
| `shadow` | colour | #00000000 |  | A drop shadow one pixel down and right (transparent: none). |
| `background` | colour | #00000000 |  | A box behind the text (transparent: none). |
| `padding` | number | 2 | must be between 0 and 256 | Space around the text inside the box, in font pixels. |
| `layer` | integer | 100 |  | Draw order: higher layers are drawn later (on top). Screen texts are above the world and ordered among themselves. |
| `screen` | boolean | false |  | Part of the screen (a HUD) instead of the world: the position is in screen pixels from the anchor. Inside a player's character only that player sees it. |
| `visible` | boolean | true |  | Whether it is drawn. |

Runtime: `typingStart` (The game's time typing out started, in seconds (-1: at the end of this tick, -2: skipped, shown whole).)

## Avatar

*Rendering.* Draws the entity as an avatar: in a player's character, that player's own; it walks, jumps and turns with the entity's movement.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `look` | text | "" |  | The avatar drawn, as text ("s2;face_smile;hair_short_brown;...", docs/avatars.md); empty: the default look. |
| `playerLook` | boolean | true |  | In a player's character: wear that player's own avatar (from their account) instead of `look`. |
| `offset` | vector | [0, 0] |  | Where the middle of the 24 x 32 figure is, from the entity's position. |
| `facing` | text | "right" | `right`, `left`, `down`, `up` | Which way it looks: right, left, down (towards the camera) or up. Moving turns it. |
| `layer` | integer | 0 |  | Draw order: lower layers are drawn first. |
| `visible` | boolean | true |  | Whether it is drawn. |

Runtime: `pose` (0 standing, 1 walking, 2 jumping, 3 falling.), `frame` (The frame of the pose being shown.), `time` (Seconds in the current pose.)

## ParticleEmitter

*Effects.* Sends out little particles: smoke, sparks, dust, rain, magic. Only drawn (each screen makes its own); scripts add bursts with entity:emit.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `texture` | asset | none | a texture asset | An image for each particle (none: little squares). |
| `source` | rectangle | [0, 0, 0, 0] |  | The part of the image to use (empty: all of it). |
| `emitting` | boolean | true |  | Sends out `rate` particles every second. Off: only bursts (entity:emit) make particles. |
| `rate` | number | 20 | must be between 0 and 2000 | Particles per second while emitting. |
| `lifetime` | number | 1 | must be between 0.01 and 60 | Seconds each particle lives. |
| `lifetimeVariance` | number | 0.30000001192092896 | must be between 0 and 1 | Each lives up to this share shorter or longer. |
| `speed` | number | 40 | must be between 0 and 10000 | Starting speed, units per second. |
| `speedVariance` | number | 0.5 | must be between 0 and 1 | Each starts up to this share slower or faster. |
| `direction` | number | -90 | must be between -360 and 360 | Where they fly, in degrees clockwise from right: -90 is up, 90 down. |
| `spread` | number | 60 | must be between 0 and 360 | How many degrees around the direction they may start in (360: every way). |
| `gravity` | vector | [0, 0] |  | Pull on them, units per second per second (0, 200: they fall). |
| `drag` | number | 0 | must be between 0 and 100 | Share of their speed lost every second. |
| `area` | vector | [0, 0] | must be between 0 and 1e+05 | They start anywhere in a box of this size around the entity (0, 0: from its middle). |
| `startSize` | number | 4 | must be between 0 and 1000 | Size when they start. |
| `endSize` | number | 1 | must be between 0 and 1000 | Size when they end. |
| `startColor` | colour | #ffffff |  | Colour when they start (multiplies the image). |
| `endColor` | colour | #ffffff00 |  | Colour when they end; transparent fades them out. |
| `maxParticles` | integer | 200 | must be between 1 and 2000 | Most alive at once. |
| `layer` | integer | 5 |  | Draw order: lower layers are drawn first. |
| `additive` | boolean | false |  | Colours add up and glow where particles overlap (fire, magic). |

Runtime: `emitted` (Particles asked for by entity:emit so far.)

## Panel

*UI.* A box on the screen or in the world: a backdrop for the HUD, a window, a picture.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `size` | vector | [80, 24] | must be between 0 and 1e+05 | Width and height. |
| `color` | colour | #101020c8 |  | The colour of the box (with a texture: multiplies it). |
| `borderColor` | colour | #00000000 |  | A line around it (transparent: none). |
| `borderWidth` | number | 1 | must be between 0 and 64 | How thick the line is. |
| `texture` | asset | none | a texture asset | A picture stretched over the box (none: just the colour). |
| `source` | rectangle | [0, 0, 0, 0] |  | The part of the picture to show (empty: all of it). |
| `anchor` | text | "top-left" | `top-left`, `top`, `top-right`, `left`, `center`, `right`, `bottom-left`, `bottom`, `bottom-right` | The point of the box placed at the position (on the screen: also the point of the screen the position is measured from). |
| `screen` | boolean | true |  | Part of the screen (the HUD) instead of the world. Inside a player's character only that player sees it. |
| `layer` | integer | 90 |  | Draw order: higher layers are drawn on top. |
| `visible` | boolean | true |  | Whether it is drawn. |

## Bar

*UI.* A bar that fills up: health, energy, progress. Above a character or on the screen.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `value` | number | 1 |  | How full it is, from 0 to max. |
| `max` | number | 1 | must be greater than 0 and at most 1e+09 | The value of a full bar. |
| `size` | vector | [24, 3] | must be between 0 and 1e+05 | Width and height. |
| `fillColor` | colour | #58d468 |  | The full part. |
| `backColor` | colour | #141420c8 |  | The empty part. |
| `borderColor` | colour | #00000000 |  | A line around it (transparent: none). |
| `direction` | text | "right" | `right`, `left`, `up`, `down` | Which way it fills up. |
| `offset` | vector | [0, 0] |  | Where it is from the entity's position (a bar above a head: 0, -14). |
| `anchor` | text | "center" | `top-left`, `top`, `top-right`, `left`, `center`, `right`, `bottom-left`, `bottom`, `bottom-right` | The point of the bar placed at the position (on the screen: also the point of the screen the position is measured from). |
| `screen` | boolean | false |  | Part of the screen (the HUD) instead of the world (health over an enemy). |
| `layer` | integer | 95 |  | Draw order: higher layers are drawn on top. |
| `visible` | boolean | true |  | Whether it is drawn. |

## Button

*UI.* A button on the screen. Clicking or tapping it presses an input action, which scripts read with Input.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `label` | text | "OK" |  | The text on it. |
| `action` | text | "" |  | The input action it presses (for example "jump" or one of your own, like "shop"); scripts read it with Input.wasPressed. |
| `size` | vector | [64, 18] | must be between 1 and 1e+05 | Width and height in screen pixels. |
| `color` | colour | #383870eb |  | The colour of the button. |
| `hoverColor` | colour | #545496f5 |  | Its colour while the mouse is over it. |
| `pressedColor` | colour | #242450 |  | Its colour while it is held down. |
| `textColor` | colour | #ffffff |  | The colour of the label. |
| `borderColor` | colour | #ffffff6e |  | A line around it (transparent: none). |
| `textScale` | number | 1 | must be between 0.25 and 16 | Size of the label: 2 doubles it. |
| `anchor` | text | "top-left" | `top-left`, `top`, `top-right`, `left`, `center`, `right`, `bottom-left`, `bottom`, `bottom-right` | The point of the button placed at the position, and the point of the screen the position is measured from. |
| `layer` | integer | 110 |  | Draw order among the screen's things: higher on top (and clicked first). |
| `visible` | boolean | true |  | Whether it is shown (hidden buttons cannot be clicked). |
| `enabled` | boolean | true |  | Off: greyed out and not clickable. |

## Lighting

*Effects.* Makes the scene dark: things are drawn in the ambient colour except where Lights shine. The screen (HUD) stays lit. The first one in the scene counts.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `ambient` | colour | #282848 |  | The light everywhere: the colour things are drawn in away from Lights (white: no darkness). |
| `enabled` | boolean | true |  | Whether the scene is dark. |
| `detail` | integer | 1 | must be between 1 and 4 | Light pixels a game pixel, 1 to 4: more makes light, shadows and normal maps sharper on big screens (at most the screen's pixels). |

## Light

*Effects.* A soft light, seen where a Lighting component makes the scene dark: torches, lamps, spotlights, the sun. Shadow casters block it (docs/lighting.md).

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `color` | colour | #ffecc8 |  | The colour of the light. |
| `radius` | number | 64 | must be between 0 and 1e+05 | How far it reaches, in world units. |
| `intensity` | number | 1 | must be between 0 and 8 | How strong: 1 shows things in their own colours at the middle; more lights up a bigger middle fully. |
| `offset` | vector | [0, 0] |  | Where the light is, from the entity's position. |
| `flicker` | number | 0 | must be between 0 and 1 | 0: steady; up to 1: it flickers like a flame. |
| `enabled` | boolean | true |  | Whether it shines. |
| `kind` | text | "point" | `point`, `sun` | "point": round, from a point (a torch, a lamp); "sun": from far away over everything, all one way (sunlight or moonlight with long shadows). |
| `cone` | number | 360 | must be between 1 and 360 | Degrees it shines across: 360 all round, less makes a spotlight (a torch beam, a street lamp). |
| `angle` | number | 0 | must be between -1e+05 and 1e+05 | Degrees: the way a spotlight points (0 right, 90 down), turning with the entity; for the sun, the way its light goes. |
| `coneSoftness` | number | 0.25 | must be between 0 and 1 | How soft a spotlight's sides are: 0 sharp, 1 fading all the way from its middle line. |
| `softness` | number | 1 | must be between 0 and 1 | How soft its round edge is: 1 fades from the middle to the edge, 0 a hard circle of light. |
| `steps` | integer | 0 | must be between 0 and 16 | 0: smooth; 1 to 16: the light falls off in that many bands, like light in pixel art. |
| `size` | number | 4 | must be between 0 and 1e+05 | How big the light itself is (world units; for the sun, degrees): bigger lights cast softer shadows, 0 sharp ones. |
| `shadows` | boolean | true |  | Whether shadow casters block it. |
| `shadowLength` | number | 0 | must be between 0 and 1e+05 | How far shadows reach behind things, in world units (times their height); 0: to the edge of the light. |
| `height` | number | 32 | must be between 0 and 1e+05 | How high a point light is above the ground, in world units: lower lights skim across normal maps (docs/lighting.md#normal-maps). |
| `elevation` | number | 45 | must be between 0 and 90 | How high the sun is, in degrees: 90 straight down, low suns skim across normal maps. |

## ShadowCaster

*Effects.* Stops light, so it casts a shadow behind it as seen from each Light: walls, crates, trees, a tilemap's solid tiles (docs/lighting.md#shadow-casters).

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `shape` | text | "box" | `box`, `circle`, `picture`, `tiles` | Its shape: a "box" (turned with the entity), a "circle", the outline of the sprite's "picture" (see-through parts let light through), or a tilemap's solid "tiles". |
| `size` | vector | [0, 0] | must be between 0 and 1e+05 | The box's width and height, or the circle's width (0: the sprite's size, else its colliders as they are). |
| `offset` | vector | [0, 0] |  | Where the shape is, from the entity's position. |
| `opacity` | number | 1 | must be between 0 and 1 | How much light it stops: 1 all of it, 0.5 half (glass, leaves). |
| `height` | number | 1 | must be between 0 and 1000 | Times a light's shadow length: taller things cast longer shadows (only for lights with a shadowLength). |
| `selfShadow` | boolean | false |  | Its own picture is darkened too, like a solid wall seen from the side; off, it is lit where the light reaches it. |
| `enabled` | boolean | true |  | Whether it casts shadows. |
| `color` | colour | #000000 |  | The colour of the light it lets through, like coloured glass: black lets none through (a plain shadow). |

## Glow

*Effects.* A screen effect, in the Screen Effects service: bright parts of the picture glow (docs/screen-effects.md).

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `threshold` | number | 0.6000000238418579 | must be between 0 and 0.99 | How bright a colour must be to glow: 0 everything, 0.6 bright things, 0.95 only the brightest. |
| `strength` | number | 1 | must be between 0 and 8 | How much glow is added (0: none, 1: as bright as the thing glowing). |
| `radius` | number | 6 | must be between 0 and 64 | How far the glow spreads, in game pixels. |
| `tint` | colour | #ffffff |  | The glow's colour is multiplied by this (white: the colours of the things glowing). |
| `coversScreen` | boolean | false |  | Also the game's screen items (texts, panels, bars, buttons). Off: the world only. |
| `enabled` | boolean | true |  | Whether the effect is on. |

## ColorGrade

*Effects.* A screen effect, in the Screen Effects service: the picture's colours changed as a whole (brightness, contrast, saturation, hue, warmth, a look-up picture).

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `brightness` | number | 0 | must be between -1 and 1 | Darker (down to -1) or lighter (up to 1). |
| `contrast` | number | 1 | must be between 0 and 3 | 0 makes everything grey, 1 leaves it, more makes darks darker and lights lighter. |
| `saturation` | number | 1 | must be between 0 and 3 | 0 black and white, 1 as it is, more: stronger colours. |
| `hue` | number | 0 | must be between -180 and 180 | Degrees every colour turns round the colour wheel (120: red becomes green). |
| `warmth` | number | 0 | must be between -1 and 1 | Colder and bluer (down to -1) or warmer and more orange (up to 1). |
| `tint` | colour | #ffffff |  | Multiplies every colour (white: none). |
| `lookup` | asset | none | a texture asset | A look-up picture: a colour table made in a paint program, N*N pixels wide and N high (16, 32 or 64); none: no table (docs/screen-effects.md#look-up-pictures). |
| `amount` | number | 1 | must be between 0 and 1 | How much of the graded picture is used: 0 none, 1 all of it. |
| `coversScreen` | boolean | false |  | Also the game's screen items (texts, panels, bars, buttons). Off: the world only. |
| `enabled` | boolean | true |  | Whether the effect is on. |

## Blur

*Effects.* A screen effect, in the Screen Effects service: the picture blurred.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `radius` | number | 2 | must be between 0 and 64 | How blurred, in game pixels (0: sharp). |
| `coversScreen` | boolean | false |  | Also the game's screen items (texts, panels, bars, buttons). Off: the world only. |
| `enabled` | boolean | true |  | Whether the effect is on. |

## Distortion

*Effects.* A screen effect, in the Screen Effects service: the picture bent by waves, ripples, heat or a lens.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `kind` | text | "wave" | `wave`, `ripple`, `heat`, `lens` | "wave": the picture sways sideways in waves (under water); "ripple": rings spread from the centre (a shock wave); "heat": it shimmers; "lens": it bulges at the centre (negative amounts pinch). |
| `amount` | number | 2 | must be between -64 and 64 | How far the picture moves, in game pixels (lens: how strongly it bulges, -1 to 1). |
| `size` | number | 32 | must be between 1 and 10000 | Game pixels from one wave or ripple to the next (heat: the size of its bubbles; lens: its radius). |
| `speed` | number | 1 | must be between -100 and 100 | Waves a second (heat: how fast it shimmers; 0: still). |
| `centre` | vector | [0.5, 0.5] | must be between -1 and 2 | Ripple and lens: where, as parts of the screen across and down (0.5, 0.5: the middle). |
| `coversScreen` | boolean | false |  | Also the game's screen items (texts, panels, bars, buttons). Off: the world only. |
| `enabled` | boolean | true |  | Whether the effect is on. |

## RetroScreen

*Effects.* A screen effect, in the Screen Effects service: an old screen (lines between rows, curved glass, dark corners, colour fringes, grain, fewer colours).

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `scanlines` | number | 0.3499999940395355 | must be between 0 and 1 | How dark the lines between rows are (0: none). |
| `lineSize` | number | 1 | must be between 0.25 and 64 | Game pixels from one line to the next. |
| `curve` | number | 0.15000000596046448 | must be between 0 and 1 | How curved the glass is (0: flat). |
| `vignette` | number | 0.30000001192092896 | must be between 0 and 1 | How much darker the corners are. |
| `fringe` | number | 0.5 | must be between 0 and 16 | Game pixels red and blue are pushed apart at the edges of the screen. |
| `grille` | number | 0 | must be between 0 and 1 | The red, green and blue stripes of an old monitor (0: none). |
| `noise` | number | 0.03999999910593033 | must be between 0 and 1 | The picture's grain, changing every frame. |
| `flicker` | number | 0 | must be between 0 and 1 | How much the brightness wavers (gently). |
| `colors` | integer | 0 | must be between 0 and 64 | Shades of each of red, green and blue (2 to 64; 0: all of them). |
| `coversScreen` | boolean | true |  | Also the game's screen items (texts, panels, bars, buttons). Off: the world only. |
| `enabled` | boolean | true |  | Whether the effect is on. |

## ScreenShader

*Effects.* A screen effect, in the Screen Effects service: a shader of your own run over the whole picture (docs/shaders.md).

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `shader` | asset | none | a shader asset | A shader run over the whole picture: sample(uv) reads the screen (docs/shaders.md). None: nothing happens. |
| `shaderParams` | list of text | 0 entries | 0 to 16 entries | The shader's params, as name=value; params not listed keep the shader's starting values. |
| `coversScreen` | boolean | false |  | Also the game's screen items (texts, panels, bars, buttons). Off: the world only. |
| `enabled` | boolean | true |  | Whether the effect is on. |

## PrefabInstance

*General.* Marks a copy of a prefab. Studio updates it when the prefab changes; removing it unlinks the copy.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `prefab` | asset | required | a prefab asset | The prefab this entity and its children were made from. |

## Service

*General.* Marks one of the scene's services: World, Atmosphere, Layers, Screen Effects, Loads First, Shared, Server Scripts, Server Vault, Player Screen, Player Setup, Audio, Teams and Chat (docs/game-structure.md). Studio keeps them; they cannot be added, moved or removed.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `kind` | text | required | `world`, `atmosphere`, `layers`, `screenEffects`, `loadsFirst`, `shared`, `serverScripts`, `serverVault`, `playerScreen`, `playerSetup`, `audio`, `teams`, `chat` | Which service this is. |

## ModuleScript

*Scripting.* Code that scripts share: require("Name") runs the module's script once and gives every script what it returned. Name is this entity's name.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `script` | asset | required | a script asset | The Luau file whose code this module runs. Other scripts get what it returns with require("<this entity's name>"). |

## Layer

*Rendering.* A drawing layer, in the Layers service: a name and settings for a layer number (parallax, repeating, drifting, hiding, tint, sorting by height; docs/layers.md). The entity's name is the layer's name.

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `number` | integer | 0 | must be between -1e+05 and 1e+05 | Which layer these settings are for: the `layer` number of the sprites, tilemaps, texts and effects on it. |
| `parallax` | vector | [1, 1] | must be between -10 and 10 | How far the layer moves with the camera, sideways and up or down: 1 with the world, 0.5 half as far (far away), 0 not at all (it stays on the screen, like a sky), 1.5 further (in front). |
| `anchor` | vector | [0, 0] |  | Where the camera's middle is when the layer looks exactly as placed (world units). |
| `zoomRate` | number | 1 | must be between 0 and 4 | How much a camera's zoom reaches the layer: 1 fully, 0.5 half as much (a camera at 4x shows it at 2x), 0 not at all. |
| `scroll` | vector | [0, 0] | must be between -1e+05 and 1e+05 | World units a second the layer drifts by itself, like clouds (with `repeat`, for ever). |
| `repeat` | vector | [0, 0] | must be between 0 and 1e+05 | Repeats the layer's pictures every this many world units, sideways and up or down, across the whole view (0: once). Put them between the anchor and one repeat from it. |
| `visible` | boolean | true |  | Drawn. Scripts can hide a layer, like a roof when the player walks in. |
| `tint` | colour | #ffffff |  | Multiplies the colours of everything on the layer: a blue-grey makes far layers look further away; see-through fades it. |
| `sortByY` | boolean | false |  | Things lower on the screen are drawn in front of things higher up (top-down games); tilemaps by rows of tiles. |
| `lit` | boolean | true |  | Darkened by the Atmosphere's darkness. Off: the layer keeps its own colours in the dark (a sky, lit windows). |

## Team

*Gameplay.* A team of players, in the Teams service; the entity's name is the team's name (docs/teams.md).

| Field | Type | Default | Allowed values | Description |
|---|---|---|---|---|
| `color` | colour | #e64646 |  | The team's colour: name tags and lists show it. |
| `autoAssign` | boolean | true |  | Players who join are put on the auto-assign team with the fewest players. |
