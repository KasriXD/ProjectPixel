# ADR 0056: Frames like the last one are not drawn again; pacing, a battery saver and budgets for cheap phones

- Status: Accepted
- Date: 2026-12-06

## Context

Milestone 31: "Fast on cheap phones: frame pacing, lower frame rates when
nothing moves, battery, memory and download-size budgets, a performance
test on an emulated low-end phone in CI." Most players are on phones, many
of them cheap. The player drew every frame at the screen's rate even when
nothing changed (behind the menu, in a waiting puzzle), which costs battery
and heat. Frame times were taken from the clock as they came, so a frame a
little late or early could give the fixed-step game two ticks in one frame
and none in the next (judder). There was no measurement of frame times or
memory, and no limits on what a game or the apps may weigh.

## Decision

1. **Recorded frames, drawn only when they change.** The player draws
   through `render::FrameRecorder`, an `IRenderer2D` that writes each draw
   call into a byte buffer (textures are still made by the real renderer at
   once). At the end of a frame, if the buffer equals the last one shown,
   nothing is drawn or presented; otherwise it is replayed on the real
   renderer and presented. A frame is drawn anyway once a second, after
   expose, resize, display, render-reset and foreground events, for
   screenshots, and always in the browser (which asks for each frame and
   manages the canvas). The simulation, scripts, network and sound are not
   slowed. Comparing draw calls is exact and cheap (no pixels are read
   back), and needs nothing from games or creators.
2. **Waiting when nothing was drawn.** A skipped frame does not wait for
   vsync, so the loop sleeps to the next refresh with `FrameLimiter` (fixed
   deadlines, no drift), and to 30 frames a second after 2 s without a
   change. Input is polled at least 30 times a second.
3. **Frame pacing.** `FramePacer` rounds the time between frames to a whole
   number of refreshes (the screen's rate from SDL, then common rates) when
   it is within 0.5 ms, and keeps the difference as a debt handed back once
   it passes 2 ms, so the game keeps real time. `FixedStepClock` also
   tolerates rounding (a step within a millionth of a tick counts).
4. **A battery saver** setting (auto, on, off; auto is on when SDL reports
   the device on its battery with 20% or less, checked every 20 s) caps the
   loop at 30 frames a second.
5. **Measuring.** `FrameStats` (average, 95th percentile and worst frame
   work, frames drawn and skipped), `processMemory()` (resident and peak
   from the OS: Windows, Apple, Linux and Android) and `TextureCache::bytes()`
   feed `px-player --performance`, a log line every 5 s that the phone test
   reads. `--battery-level N` pretends a battery for tests.
6. **Budgets.** `project::checkBudgets` measures what players download (the
   player package, encoded), the decoded size of its textures (4 bytes a
   pixel) and the largest texture side, against 50 MiB, 96 MiB and 4096
   pixels. `px-headless --budgets` and Studio's Project Settings show it;
   CI checks the examples, the APK (30 MiB) and the browser player
   (6 MiB without a game).
7. **The phone test.** A CI job runs the APK on an emulated Android 11 phone
   with 2 cores and 2 GB (`tools/android/perf_check.sh`): frame work at most
   33 ms for 95% of frames while playing, at most 256 MiB of memory (PSS or resident, the larger),
   at most 5 frames a second drawn behind the menu, and 30 frames a second
   with the battery saver at 15% battery.

## Alternatives considered

- **Games say when they are idle** (a script call): needs every creator to
  do it right; a forgotten call freezes the screen. Recording is automatic.
- **Comparing pixels** (read back the frame): reading back is slow on
  phones' graphics chips and costs more than it saves.
- **Lowering the tick rate when idle**: would change how games play and
  break determinism. Only drawing and input polling slow down.
- **Dirty rectangles** (redraw only changed parts): complex with cameras,
  lights and scaling; whole-frame skipping gets most of the gain for idle
  screens.

## Consequences

- Idle screens cost almost nothing; the FPS counter shows frames drawn.
- A draw call that differs only in something invisible (a value that
  changes every frame but draws the same) still counts as a change: such a
  game simply draws every frame, as before.
- After 2 s without change the first input can wait up to 33 ms.
- The memory budget is checked on an emulator, not a real cheap phone;
  real phones (and their graphics drivers) may use more. Nothing has been
  tried on a real phone yet.
- The browser draws every frame (its own pacing); skipping there is untried.
