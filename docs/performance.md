# Fast on cheap phones

Most people who play Project Pixel games play on phones, and many of those
phones are cheap: a slow processor, 2 GB of memory, a small battery and
mobile data that costs money. This guide explains what the player does to
run well on them, and the budgets a game should stay within.

You do not have to do anything for most of this: it is built in. Read
[Budgets](#budgets) before you publish a big game.

## Smooth frames

A phone's screen shows a new picture at fixed moments, usually 60 times a
second (some phones 90 or 120). The game moves in fixed steps too (ticks,
60 a second by default). If a frame comes a little early or a little late,
the game could take two steps in one frame and none in the next, and
movement looks jerky ("judder").

The player knows the screen's refresh rate and rounds the time between
frames to whole refreshes when it is very close (within half a
millisecond). The time it rounds away is not lost: it is given back once it
adds up. So the game moves the same amount every frame and stays on time.

## Nothing moves

When nothing on the screen changes (the game is paused behind the menu, a
puzzle waits for the player, a card game waits for a choice), drawing the
same picture again only wastes the battery. The player records each frame
first and compares it with the last one it showed. If it is exactly the
same, it is not drawn again: the screen keeps showing the last picture.

- The game itself keeps running at its normal pace: ticks, scripts,
  multiplayer and sound are not slowed down.
- Anything that moves, animates, flickers or fades counts as a change, so
  games look exactly as before.
- Once a second a frame is drawn anyway, in case the phone lost what was on
  the screen. A frame is also drawn at once after the window is uncovered,
  resized or turned, or when the app comes back from the background.
- After 2 seconds without any change, the player also checks for input
  less often (30 times a second instead of at every screen refresh). The
  first touch or key after that is noticed in at most a thirtieth of a
  second.

The FPS counter in the menu (**Show FPS**) shows the frames actually drawn,
so it drops to about 1 behind the menu. In browsers every frame is drawn,
because the browser asks for each frame itself.

## Battery saver

The player's menu has **Battery saver**:

| Value | |
|---|---|
| Auto (the default) | on when the phone runs on its battery with 20% or less left |
| On | always on |
| Off | never on |

While it is on, the game draws at most **30 frames a second**. The game
still moves at its normal speed (it takes two ticks per frame), so it looks
a little less smooth but plays the same. The player checks the battery
every 20 seconds.

## Memory

Cheap phones give an app about 256 MiB of memory before the system closes
it. Most of a game's memory is its pictures: every picture takes 4 bytes a
pixel in memory, whatever its file size. A 2048 x 2048 picture takes 16 MiB
even if the PNG file is small.

Tips:

- Pack small pictures into sprite sheets and tilesets.
- Make pictures only as large as they are shown. A pixel game's 16 x 16
  sprites cost almost nothing.
- Smooth pictures keep smaller copies of themselves (mipmaps), a third more
  memory; 2x detail takes 4 times the memory of 1x
  ([high-resolution games](high-resolution.md)). The budget counts both.
- Cheap phones' graphics chips cannot show pictures larger than 4096 pixels
  on a side.

## Budgets

The budgets for cheap phones:

| Budget | Limit | Why |
|---|---|---|
| Download for players | 50 MiB | what players download before they can play, often on mobile data |
| Textures in memory | 96 MiB | all the game's pictures, 4 bytes a pixel (a third more for smooth pictures' smaller copies) |
| Largest texture side | 4096 pixels | cheap phones' graphics chips go no larger |

Check your game:

- In Studio: **File > Project Settings...**, **Budgets for cheap phones**,
  **Check budgets**. It checks the project as saved, and lists the largest
  files players download.

  ![Budgets for cheap phones in Studio's Project Settings](images/studio-budgets.png)

- On the command line: `px-headless my-game --budgets` (exit code 3 when a
  budget is over).

When a budget is over: make large pictures smaller, compress music as OGG
instead of WAV, and remove assets the game no longer uses. What only the
server needs (Server Scripts, Server Vault, the scripts of the world's
entities) is not sent to players, so it is not counted in the download.

The apps themselves have budgets too, checked in CI: the Android app at
most 30 MiB, the browser player at most 6 MiB (without a game).

## Measuring

`px-player --performance` writes a line every 5 seconds:

```
Performance: 60 frames a second, 12 drawn (60 drawn, 240 the same and not drawn in 5.0 s);
frame work 0.51 ms on average, 0.89 ms for 95%, 5.85 ms at worst;
memory 122 MiB (most 122 MiB), textures 0.04 MiB; battery saver off
```

- **frames a second**: how often the player went round its loop;
  **drawn**: how many of those frames were drawn on the screen.
- **frame work**: the time each frame took to run the game and prepare the
  picture, without the wait for the screen. To stay at 60 frames a second
  a frame must take less than 16.7 ms; at 30, less than 33 ms.
- **memory**: the app's memory as the system counts it, now and at most.
- **textures**: the game's pictures in memory.

`--battery-level N` makes the player act as if the phone were on its
battery with N% left, to try the battery saver on a computer.

## The phone test

Every change is tested in CI on a small, slow emulated phone: Android 11,
2 processor cores, 2 GB of memory, a 640 x 320 screen
(`tools/android/perf_check.sh`, the "Android app (low-end phone)" job). The
app must:

1. while playing (a thumb on the joystick), take at most 33 ms of work for
   95% of frames, and use at most 256 MiB of memory (Android's count or
   the app's own, whichever is larger);
2. behind the menu, where nothing moves, draw at most 5 frames a second;
3. on the battery with 15% left, hold the game to 30 frames a second with
   the battery saver.

The CI job's notes show the numbers it measured. A real cheap phone has not
been tried yet.
