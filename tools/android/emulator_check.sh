#!/usr/bin/env bash
# Installs the APK on a running Android emulator (or device) and checks it:
#  1. started three times from the home screen (each start may turn the
#     screen to landscape, which can make Android create the activity
#     again), the app opens the launcher and keeps running;
#  2. started with the game on this device (--open local:0), the game loads
#     and the back button opens its menu, not close the app;
#  3. a test run (--launcher --open local:0 --frames N) plays the game, goes
#     back to the launcher in the same window and ends by itself.
#  5. the launcher's first page with --check-layout (docs/launcher.md#on-a-phone).
#  4. touch controls: a thumb on the left pushes the joystick, the jump button
#     is pressed and (with a vibrator) vibrates; the jump button moved in the
#     menu's "Move touch controls..." is there again after a new start.
# Screenshots: android-launcher.png, android-game.png, android-menu.png,
# android-joystick.png, android-layout.png; logs in OUT_DIR.
#   tools/android/emulator_check.sh pixel-player.apk OUT_DIR
set -u
apk=$1
out=${2:-.}
mkdir -p "$out"
adb wait-for-device
adb install -r "$apk" || exit 1

system_log() {
  adb logcat -d -s ActivityTaskManager:I ActivityManager:I WindowManager:W AndroidRuntime:E DEBUG:I \
    > "$out/android-system.txt" 2> /dev/null || true
  echo "== Android's activity log:"
  grep -iE "px.player|dev\.px|config|relaunch" "$out/android-system.txt" | tail -40
  adb logcat -d -b crash 2> /dev/null | tail -40
}

# start [ARGS]: a fresh start of the app (with player options as the intent's "args").
start() {
  adb shell am force-stop dev.px.player
  adb shell input keyevent KEYCODE_HOME
  sleep 2
  adb logcat -c
  if [ $# -gt 0 ]; then
    adb shell am start -W -n dev.px.player/.PlayerActivity --es args "\"$*\"" > /dev/null
  else
    adb shell am start -W -n dev.px.player/.PlayerActivity > /dev/null
  fi
}

# wait_for TEXT SECONDS: until the app's log has TEXT.
wait_for() {
  for _ in $(seq 1 "$2"); do
    adb logcat -d -s SDL/APP:I | grep -q "$1" && return 0
    sleep 1
  done
  return 1
}

recreated=0
for run in 1 2 3; do
  start
  wait_for "Launcher open" 60
  sleep 5
  adb logcat -d -s SDL:V SDL/APP:V > "$out/android-log-$run.txt"
  alive=$(adb shell pidof dev.px.player | tr -d '\r')
  grep -q "activity re-created" "$out/android-log-$run.txt" && recreated=$((recreated + 1))
  if ! grep -q "Launcher open" "$out/android-log-$run.txt" || [ -z "$alive" ]; then
    tail -40 "$out/android-log-$run.txt"
    echo "FAILED: start $run: the app did not open the launcher or stopped (pid: ${alive:-none})"
    system_log
    exit 1
  fi
  echo "start $run: launcher open, running (pid $alive)"
done
adb exec-out screencap -p > "$out/android-launcher.png"

start --open local:0
wait_for "Loaded project" 60
sleep 5
alive=$(adb shell pidof dev.px.player | tr -d '\r')
adb logcat -d -s SDL:V SDL/APP:V > "$out/android-log-game.txt"
if ! grep -q "Loaded project" "$out/android-log-game.txt" || [ -z "$alive" ]; then
  tail -40 "$out/android-log-game.txt"
  echo "FAILED: the launcher did not start the game on this device (pid: ${alive:-none})"
  system_log
  exit 1
fi
echo "the launcher started the game on this device (pid $alive)"
# The player's text and menus size themselves for the screen (docs/input-devices.md#text-size).
if ! grep -q "Player text at .* a phone screen" "$out/android-log-game.txt"; then
  grep "Player text" "$out/android-log-game.txt" | tail -2
  echo "FAILED: the player did not size its text for a phone's screen"
  exit 1
fi
echo "text: $(grep "Player text at" "$out/android-log-game.txt" | tail -1 | sed 's/.*Player text/Player text/')"
# The renderer the phone chose by itself: the GPU renderer where Vulkan runs
# (docs/gpu-renderer.md#which-one-is-used).
renderer=$(grep -m1 "Renderer:" "$out/android-log-game.txt" | sed 's/.*Renderer: //')
echo "renderer: $renderer"
if ! echo "$renderer" | grep -q "^GPU (vulkan"; then
  echo "FAILED: the phone did not choose the GPU renderer by itself"
  exit 1
fi
adb exec-out screencap -p > "$out/android-game.png"
adb shell input keyevent KEYCODE_BACK
sleep 2
adb exec-out screencap -p > "$out/android-menu.png"
alive=$(adb shell pidof dev.px.player | tr -d '\r')
adb logcat -d -s SDL:V SDL/APP:V > "$out/android-log.txt"
tail -25 "$out/android-log.txt"
if [ -z "$alive" ] || ! grep -q "Menu opened" "$out/android-log.txt"; then
  echo "FAILED: the back button did not open the menu (app pid: ${alive:-none})"
  system_log
  exit 1
fi

# Touch controls (docs/input-devices.md#touch-controls): a thumb lands on the
# left of the screen and pushes right: the floating joystick appears there
# and the player walks; a tap on the jump button gives a tap of vibration
# (Android's vibrator, if the phone has one).
start --open local:0
wait_for "Loaded project" 60
sleep 4
# The player says where its controls are on the screen (in the screen's pixels).
wait_for "Touch controls on the screen" 20
place=$(adb logcat -d -s SDL/APP:I | grep "Touch controls on the screen" | tail -1)
echo "${place#*: }"
stick=$(echo "$place" | sed -E 's/.*joystick at (-?[0-9]+),(-?[0-9]+).*/\1 \2/')
button=$(echo "$place" | sed -E 's/.*first button at (-?[0-9]+),(-?[0-9]+).*/\1 \2/')
read -r sx sy <<< "$stick"
read -r bx by <<< "$button"
size=$(adb shell wm size | grep -oE '[0-9]+x[0-9]+' | tail -1)
w=${size%x*}
h=${size#*x}
if [ "$h" -gt "$w" ]; then t=$w; w=$h; h=$t; fi # the game is landscape
# A thumb lands where the joystick rests and slides a fifth of the screen right.
adb shell input swipe "$sx" "$sy" $((sx + w / 5)) "$sy" 2500 &
sleep 1.6
adb exec-out screencap -p > "$out/android-joystick.png"
wait
sleep 0.5
adb shell input tap "$bx" "$by"
sleep 1.5
adb logcat -d -s SDL:V SDL/APP:V > "$out/android-log-touch.txt"
adb shell dumpsys vibrator_manager > "$out/android-vibrator.txt" 2> /dev/null || true
grep -E "Touch controls|Touch joystick|Touch button|Vibration" "$out/android-log-touch.txt" | tail -6
if ! grep -q "Touch joystick pushed" "$out/android-log-touch.txt"; then
  tail -30 "$out/android-log-touch.txt"
  echo "FAILED: a thumb pushing right on the left of the screen did not move the joystick"
  system_log
  exit 1
fi
if ! grep -q "Touch button pressed" "$out/android-log-touch.txt"; then
  echo "FAILED: a tap on the jump button did not press it"
  exit 1
fi
if grep -q "Vibration: the phone's motor" "$out/android-log-touch.txt"; then
  if grep -q "dev.px.player" "$out/android-vibrator.txt"; then
    vibrated="the phone's vibrator ran for the app"
  else
    echo "FAILED: the app found the vibrator but Android shows no vibration from it"
    grep -iE "vibration|vibrator" "$out/android-vibrator.txt" | head -20
    exit 1
  fi
else
  vibrated="this phone has no vibrator (nothing to feel)"
fi
echo "touch controls: the joystick moved the player, the jump button was pressed, $vibrated"

# Your layout (docs/input-devices.md#your-layout): the menu's "Move touch
# controls...", the jump button dragged up and left, back to keep it; the
# next start puts it there again.
adb shell input keyevent KEYCODE_BACK # the menu
sleep 1
adb shell input keyevent KEYCODE_DPAD_UP # from Resume up to Quit,
sleep 0.5
adb shell input keyevent KEYCODE_DPAD_UP # then "Move touch controls..."
sleep 0.5
adb shell input keyevent KEYCODE_ENTER
sleep 1
adb shell input swipe "$bx" "$by" $((bx - w / 5)) $((by - h / 4)) 1200
sleep 1
adb exec-out screencap -p > "$out/android-layout.png"
adb shell input keyevent KEYCODE_BACK # done: kept
sleep 1.5
adb logcat -d -s SDL:V SDL/APP:V > "$out/android-log-layout.txt"
if ! grep -q "Touch layout kept for this game (1 changed)" "$out/android-log-layout.txt"; then
  grep -E "Menu|Moving touch|Touch layout" "$out/android-log-layout.txt" | tail -8
  echo "FAILED: moving the jump button in the menu's \"Move touch controls...\" was not kept"
  exit 1
fi
start --open local:0
wait_for "Touch controls on the screen" 60
again=$(adb logcat -d -s SDL/APP:I | grep "Touch controls on the screen" | tail -1)
moved=$(echo "$again" | sed -E 's/.*first button at (-?[0-9]+),(-?[0-9]+).*/\1 \2/')
read -r mx my <<< "$moved"
echo "jump button: at $bx,$by, moved to $mx,$my; after a new start"
if ! adb logcat -d -s SDL/APP:I | grep -q "your layout for this game" || [ $((bx - mx)) -lt $((w / 8)) ]; then
  echo "FAILED: the moved jump button was not where it was put after a new start"
  exit 1
fi

# The launcher's first page on this phone's screen, checked (docs/launcher.md#on-a-phone):
# buttons at least 44 points, nothing cut off or under the system bars.
start --launcher --frames 30 --check-layout
wait_for "Launcher finished" 90
adb logcat -d -s SDL:V SDL/APP:V > "$out/android-log-layout.txt"
if ! grep -q "Launcher layout on the login page: .*no problems" "$out/android-log-layout.txt" ||
  ! grep -q "Launcher for fingers" "$out/android-log-layout.txt"; then
  grep -E "Launcher|ERROR" "$out/android-log-layout.txt" | tail -20
  echo "FAILED: the launcher's first page does not suit fingers on this phone"
  exit 1
fi
echo "launcher on the phone: $(grep "Launcher layout" "$out/android-log-layout.txt" | sed 's/.*INFO  //')"

# The round trip, in one window: launcher -> game (300 ticks) -> launcher -> quit.
start --launcher --open local:0 --frames 300
wait_for "Launcher finished" 90
adb logcat -d -s SDL:V SDL/APP:V > "$out/android-log-roundtrip.txt"
if ! grep -q "Launcher finished" "$out/android-log-roundtrip.txt" || ! grep -q "Loaded project" "$out/android-log-roundtrip.txt"; then
  tail -40 "$out/android-log-roundtrip.txt"
  echo "FAILED: the game did not go back to the launcher"
  system_log
  exit 1
fi
echo "PASSED: the GPU renderer drew (${renderer%%;*}); three starts opened the launcher (the activity was created again in $recreated of them); it started the game on this device, whose back button opened the menu; touch: the joystick and jump button worked, $vibrated, a moved button stayed moved; a game went back to the launcher in the same window"
