# Effects: particles and lighting

(Effects on the whole picture, such as glow, colour grading, blur and an old
screen, are [screen effects](screen-effects.md).)

Two components make a game look alive: **ParticleEmitter** for smoke, sparks,
dust, rain and magic, and **Lighting** with **Light** for dark places lit by
torches and lamps. Both are only drawn: they never change how the game plays,
so each screen makes its own and they cost the network nothing.
Design: [ADR 0042](adr/0042-engine-power.md).

**Status:** implemented. Unit tests cover the particle flow, bursts, limits and
lifetimes, and how lights are placed, sized and repeated for strong lights;
px-player draws both (checked in a screenshot on Linux); Studio shows them
while editing and playing.

The quickest start is the Toolbox's **Effects**: **Torch** (a flickering light
with flame particles), **Darkness** (makes the level dark) and **Sparkles**.

## Particles

Add a **ParticleEmitter** to an entity. While **emitting** is on it sends out
**rate** particles every second from the entity (anywhere in **area** around
it). Each lives **lifetime** seconds, starts at **speed** in **direction**
(degrees clockwise from right: -90 is up, 90 down) give or take half of
**spread**, is pulled by **gravity**, slows with **drag**, and changes from
**startSize** and **startColor** to **endSize** and **endColor** (a
transparent end colour fades it out). **additive** makes colours add up and
glow, for fire and magic. A **texture** (and **source**) draws each particle
as that picture; without one they are little squares, crisp like pixel art.

| Look | Try |
|---|---|
| Flame | rate 28, lifetime 0.7, speed 20, direction -90, spread 36, start #ffd24a, end #ff3c1400, additive |
| Smoke | rate 6, lifetime 2.5, speed 12, spread 40, sizes 3 to 9, start #77777799, end #44444400 |
| Rain | rate 120, area 400 x 0, direction 100, speed 260, lifetime 1.2, sizes 1 to 1, start #9cc8ff |
| Dust puff | emitting off; bursts of 12 with speed 30, spread 180, direction -90, gravity 0, 120 |

**Bursts.** Scripts that have authority (alone, or on the server) call
`entity:emit(count)` for a burst of up to 500 particles, even when the emitter
is not emitting:

```lua
function Coin:TriggerEnter(other)
    if other:hasComponent("Player") then
        self.entity:emit(15)       -- a sparkle where the coin was
        self.entity:set("Sprite", "visible", false)
    end
end
```

In multiplayer the burst reaches every player (it is a running count on the
emitter that each screen catches up with); the particles themselves are made
on each screen.

Limits: **maxParticles** alive per emitter (up to 2000); bursts make at most
500 particles a frame on each screen.

## Lighting

Turn on the **darkness** of the level's **Atmosphere** (click Atmosphere in
the Explorer and tick *Darkness*, or Insert > Darkness, or the Toolbox's
Darkness) and the level gets dark: everything in the world is drawn in its
**ambient** colour except where **Light** components shine. It is a
**Lighting** component on the Atmosphere service
([game-structure.md](game-structure.md)); in scenes made before version 0.22
it can also be on any entity in the World (the first counts). White ambient means no
darkness; a deep blue (#26264a) is night; an orange-grey (#806050) is dusk.

A **Light** is a soft circle: **color**, **radius** (world units),
**intensity** (1 shows things in their own colours at its middle; more lights
up a bigger middle), **offset** from the entity, and **flicker** (0 steady, up
to 1 like a flame). Put a Light on the player (or a child of it) to carry a
lantern. Lights can also be spotlights, a sun, hard-edged or in bands, and
things with a **ShadowCaster** cast soft shadows in them; layers can stay
bright in the dark: see [lighting.md](lighting.md).

- The screen (HUD texts, panels, bars, buttons) is never darkened, and nor are
  panels and bars in the world (health bars stay readable).
- Scripts change the darkness through `World.atmosphere()`:
  `World.atmosphere():set("Lighting", "ambient", "#202040")`, or smoothly with
  a tween: `Tween.to(World.atmosphere(), {["Lighting.ambient"] = "#ffffff"}, 10)`
  for a sunrise. (A Lighting on an entity is changed through that entity.)
- Studio shows the darkness while editing too; **Lights** next to the grid
  options (or View > Lighting) turns that off so you can see everything while
  you build.

Lights make the world darker, never brighter than its own colours. Lighting
needs a renderer that can draw into a picture (render targets); where that is
missing the scene is simply not darkened. Lighting looks the same with the
[GPU renderer](gpu-renderer.md) and the classic one: the isometric test game
at dusk is compared picture by picture in every test run. It was checked on
Linux; the browser and phone builds use the same code but have not been
looked at yet.

## Limitations

- Particles do not collide or light things up.
- Shadows are black (no coloured shadows through coloured glass) and flat
  ([lighting.md](lighting.md#limits)).
- Particles are not saved: a screen that joins later does not see bursts that
  already ended.
