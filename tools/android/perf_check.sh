#!/usr/bin/env bash
# Fast on cheap phones (docs/performance.md#the-phone-test): the app on a
# small, slow emulated phone (2 cores, 2 GB of memory, Android 11) must keep
# within the budgets for cheap phones:
#  1. playing (a thumb on the joystick), 95% of frames take at most 33 ms of
#     work (30 frames a second at the very least) and the app uses at most
#     256 MiB of memory (Android's count, PSS, or the app's own, resident,
#     whichever is larger);
#  2. behind the menu, where nothing moves, it draws at most 5 frames a
#     second (frames like the last one are not drawn again);
#  3. on the battery with 15% left, the battery saver holds it to 30 frames
#     a second.
# The player's --performance lines are the measurements. Screenshots:
# perf-game.png, perf-menu.png, perf-battery.png; logs in OUT_DIR.
#   tools/android/perf_check.sh pixel-player.apk OUT_DIR
set -u
apk=$1
out=${2:-.}
mkdir -p "$out"
max_work_ms=33
max_memory_mib=256
max_idle_drawn=5
max_saver_fps=32 # 30, and a frame of rounding

adb wait-for-device
adb install -r "$apk" || exit 1
adb shell dumpsys battery reset > /dev/null 2>&1 || true

failed() {
  echo "FAILED: $1"
  # Every adb call here has a time limit: a phone (or emulator) that stops
  # answering fails the check with what it last said, instead of hanging it.
  timeout 30 adb logcat -d -s SDL:V SDL/APP:V > "$out/perf-log-failed.txt" 2> /dev/null
  tail -30 "$out/perf-log-failed.txt"
  echo "--- the phone's own log, last lines:"
  timeout 30 adb logcat -d -t 40 2> /dev/null | cut -c1-200
  echo "--- the app's processes:"
  timeout 15 adb shell ps -A 2> /dev/null | grep -E "dev.px.player|PID" || echo "(none, or the phone did not answer)"
  timeout 15 adb exec-out screencap -p > "$out/perf-failed.png" 2> /dev/null
  timeout 15 adb shell dumpsys battery reset > /dev/null 2>&1 || true
  exit 1
}

# start [ARGS]: a fresh start of the app with player options. The app goes
# to the background first and is stopped there, as a phone stops apps.
start() {
  timeout 20 adb shell input keyevent KEYCODE_HOME
  sleep 2
  timeout 20 adb shell am force-stop dev.px.player || failed "the phone did not stop the app"
  sleep 1
  timeout 20 adb logcat -c
  timeout 60 adb shell am start -W -n dev.px.player/.PlayerActivity --es args "\"$*\"" > /dev/null ||
    failed "the app did not start within a minute"
}

wait_for() { # TEXT SECONDS
  for _ in $(seq 1 "$2"); do
    timeout 20 adb logcat -d -s SDL/APP:I | grep -q "$1" && return 0
    sleep 1
  done
  return 1
}

# The newest performance line, as numbers: frames-a-second drawn-a-second
# average-ms p95-ms worst-ms memory-MiB battery-saver.
measure() {
  timeout 20 adb logcat -d -s SDL/APP:I | grep "Performance:" | tail -1 |
    sed -E 's/.*Performance: ([0-9]+) frames a second, ([0-9]+) drawn.*frame work ([0-9.]+) ms on average, ([0-9.]+) ms for 95%, ([0-9.]+) ms at worst; memory ([0-9]+) MiB.*battery saver (on|off).*/\1 \2 \3 \4 \5 \6 \7/'
}
above() { awk -v a="$1" -v b="$2" 'BEGIN { exit !(a > b) }'; } # A > B (decimals)

echo "phone: $(adb shell getprop ro.build.version.release | tr -d '\r'), $(adb shell nproc | tr -d '\r') cores, $(adb shell cat /proc/meminfo | grep MemTotal | tr -s ' ' | cut -d' ' -f2-3 | tr -d '\r') of memory, screen $(adb shell wm size | grep -oE '[0-9]+x[0-9]+' | tail -1)"

# --- 1. Playing -----------------------------------------------------------------------------------
start --open local:0 --performance
wait_for "Loaded project" 90 || failed "the game did not load"
wait_for "Touch controls on the screen" 30 || failed "the touch controls were not placed"
place=$(timeout 20 adb logcat -d -s SDL/APP:I | grep "Touch controls on the screen" | tail -1)
read -r sx sy <<< "$(echo "$place" | sed -E 's/.*joystick at (-?[0-9]+),(-?[0-9]+).*/\1 \2/')"
size=$(adb shell wm size | grep -oE '[0-9]+x[0-9]+' | tail -1)
w=${size%x*}
h=${size#*x}
if [ "$h" -gt "$w" ]; then w=$h; fi # the game is landscape
# A thumb holds the joystick to the right for 14 s: the level scrolls, every frame changes.
timeout 40 adb shell input swipe "$sx" "$sy" $((sx + w / 6)) "$sy" 14000 &
thumb=$!
sleep 12
timeout 20 adb exec-out screencap -p > "$out/perf-game.png"
read -r fps drawn avg p95 worst mem saver <<< "$(measure)"
pss=$(timeout 30 adb shell dumpsys meminfo dev.px.player | grep -E "TOTAL PSS:|^ *TOTAL " | head -1 | grep -oE '[0-9]+' | head -1)
wait "$thumb"
timeout 30 adb logcat -d -s SDL:V SDL/APP:V > "$out/perf-log-game.txt"
[ -n "${fps:-}" ] || failed "the app wrote no performance line"
# The renderer the phone chose by itself (docs/gpu-renderer.md#which-one-is-used): the budgets hold for it.
renderer=$(grep -m1 "Renderer:" "$out/perf-log-game.txt" | sed 's/.*Renderer: //')
echo "renderer: $renderer"
pss_mib=$(( ${pss:-0} / 1024 ))
echo "playing: $fps frames a second, $drawn drawn; frame work $avg ms on average, $p95 ms for 95%, $worst ms at worst; memory $pss_mib MiB (Android's count), $mem MiB (the app's)"
above "$p95" "$max_work_ms" && failed "95% of frames took up to $p95 ms of work, over the budget of $max_work_ms ms"
[ "${pss:-0}" -gt 0 ] || failed "Android did not say how much memory the app uses"
# Android's count (PSS) leaves out graphics memory on an emulator; the app's
# own (resident, shared libraries in full) is larger: the larger must fit.
used=$pss_mib
[ "${mem:-0}" -gt "$used" ] && used=$mem
[ "$used" -le "$max_memory_mib" ] || failed "the app uses $used MiB of memory, over the budget of $max_memory_mib MiB"
[ "$drawn" -ge 10 ] || failed "only $drawn frames a second were drawn while the player moved"

# --- 2. Nothing moves behind the menu ---------------------------------------------------------------
timeout 20 adb shell input keyevent KEYCODE_BACK
wait_for "Menu opened" 10 || failed "the back button did not open the menu"
sleep 13 # two whole performance lines in the menu
timeout 20 adb exec-out screencap -p > "$out/perf-menu.png"
read -r fps drawn avg p95 worst mem saver <<< "$(measure)"
timeout 30 adb logcat -d -s SDL:V SDL/APP:V > "$out/perf-log-menu.txt"
echo "menu: $fps frames a second, $drawn drawn (the rest the same as the last one shown)"
[ "$drawn" -le "$max_idle_drawn" ] || failed "the menu, where nothing moves, drew $drawn frames a second (at most $max_idle_drawn)"

# --- 3. The battery saver -------------------------------------------------------------------------
timeout 20 adb shell dumpsys battery unplug || failed "the phone did not answer"
timeout 20 adb shell dumpsys battery set level 15
start --open local:0 --performance
wait_for "Loaded project" 90 || failed "the game did not load (on the battery)"
wait_for "Battery saver on" 30 || failed "on the battery with 15% left, the battery saver did not turn on"
timeout 40 adb shell input swipe "$sx" "$sy" $((sx + w / 6)) "$sy" 12000 &
thumb=$!
sleep 11
timeout 20 adb exec-out screencap -p > "$out/perf-battery.png"
read -r fps drawn avg p95 worst mem saver <<< "$(measure)"
wait "$thumb"
timeout 30 adb logcat -d -s SDL:V SDL/APP:V > "$out/perf-log-battery.txt"
timeout 20 adb shell dumpsys battery reset
echo "battery saver: $(grep "Battery saver on" "$out/perf-log-battery.txt" | tail -1 | sed 's/.*Battery saver/Battery saver/'); $fps frames a second, $drawn drawn"
[ "$saver" = on ] || failed "the performance line says the battery saver is off"
[ "$fps" -le "$max_saver_fps" ] || failed "with the battery saver on, the app ran $fps frames a second (at most 30)"

echo "PASSED: on a small, slow phone (renderer: ${renderer%%;*}): frame work within $max_work_ms ms for 95% of frames, memory within $max_memory_mib MiB; behind the menu at most $max_idle_drawn frames a second drawn; the battery saver held the game to 30 frames a second"
