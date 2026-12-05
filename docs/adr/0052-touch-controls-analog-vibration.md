# ADR 0052: Touch controls sized in millimetres, analog movement in every input frame, vibration from scripts

- Status: Accepted
- Date: 2026-12-05

## Context

Milestone 27 asks for touch controls "built in: a virtual joystick, bigger
and clearer buttons, vibration, game controllers on phones". Most players
are on phones. Until now the touch controls were a direction pad and
square buttons sized as 15 % of the game's height: on a game with a small
virtual resolution shown on a tablet they were huge, on a phone with a tall
resolution small, and a pad gives only eight directions at full speed.
Input frames carried only which actions were held, so neither the touch
screen nor a gamepad's stick could ask for "walk slowly". Games had no way
to make a phone vibrate, and nothing used a gamepad's rumble.

## Decision

1. **Analog movement is part of the input frame.** `InputFrame` carries
   `moveX`/`moveY`, signed bytes (−127..127) for a vector at most 1 long;
   zero means "no stick: use the actions". Protocol 11 sends them with
   every frame (two bytes a frame) and the server shortens any vector
   longer than 1 (`clampMove`), so a changed client cannot run faster.
   The built-in controllers use it (speed is the push's share of the top
   speed; top-down moves at any angle); scripts read
   `Input.moveVector(player?)`, which gives the actions as a vector
   (diagonals 1 long) when there is no stick. Bytes, not floats: precision
   of 1/127 is finer than a thumb, and the frames stay small.
2. **A floating joystick is the default.** It starts wherever the left
   thumb lands in the lower left of the screen and follows a thumb that
   slides past its edge, so players never have to look for it; fixed and
   D-pad remain settings. Pushed past half way it also holds the `move_`
   actions in eight 45° sectors, so games that read actions in scripts keep
   working. The joystick only takes a finger as it lands (not one sliding
   in from a button) and never one landing on a game's own button.
3. **Sizes are physical.** The player estimates virtual pixels per
   millimetre from SDL's display scale (each system's base density: 160
   dpi Android, 163 iPhone points, 96 Windows/Linux, about 110 macOS
   points) and the game's presentation scale; buttons are 12 mm, the first
   15 mm, the joystick 24 mm, scaled by the **Button size** setting. Each
   is kept within a share of the game's height (the size setting applies
   after that, so "large" is always larger), because the density is an
   estimate and some screens report nonsense. Round buttons are drawn with
   smooth circle textures, labels with the built-in font, shrunk to fit.
4. **Vibration is a script call, routed like sounds.**
   `Input.vibrate(strength, seconds?, player?)`: server scripts reach the
   player given (or everyone) through a new reliable Vibrate message, at
   most one per player per tick (the strongest, the longest); client
   scripts vibrate their own device. The device side is one call,
   `SdlPlatform::vibrate`: Android's vibrator through SDL's haptic
   `VIBRATOR_SERVICE` device, iPhones through Core Haptics in a small
   Objective-C++ file (SDL has no iOS haptic driver), every rumbling
   gamepad through `SDL_RumbleGamepad`. A **Vibration** setting turns it
   off; the player's app never restarts the motor more than once per 50 ms
   unless the new vibration is stronger.
5. **Gamepads on phones are first-class.** In **Auto**, touch controls
   step aside while a gamepad is the last device used and come back on the
   next touch; a notice shows when one connects or goes.

## Consequences

- Protocol version 11: players and servers of 0.26 and 0.27 do not play
  together (the game hash includes the protocol, as before).
- Recorded input scripts (`--input-script`) stay digital: they hold
  actions, not stick positions.
- The density estimate can be off on unusual displays; the limits keep
  controls usable and the size setting lets players correct it.
- The iPhone's vibration cannot be tested in the simulator (it has no
  motor); the Android emulator check reads Android's vibrator log.
