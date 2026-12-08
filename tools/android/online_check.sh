#!/usr/bin/env bash
# Phones join online games (docs/launcher.md#on-your-network, ADR 0050):
# an emulated phone and this computer play together, twice.
#  1. On the network: px-server hosts the top-down example here, a desktop
#     bot joins it; the phone's launcher finds the game (the emulator reaches
#     this computer at 10.0.2.2), gets the game from the server, and joins.
#  2. On a platform: px-platform runs here with the example published; a
#     desktop bot plays it; the phone logs in at http://10.0.2.2:PORT, opens
#     the game's server list and joins server 1, where the bot is.
#  3. Staying connected (docs/multiplayer.md#staying-connected): in the game
#     on the network, the phone types in the chat with its keyboard, goes to
#     the background for 15 s and comes back, and loses its network for 12 s
#     (airplane mode); each time it must be back in its place.
#  4. Every screen shape (docs/input-devices.md#screen-shapes): a game made
#     to be held upright (180 x 320, portrait) from the network: the phone
#     turns upright and the game fills the screen's height.
#  5. The test games (docs/test-games.md): the HD platformer, the rotating
#     shooter, the physics puzzle and the isometric game from the network,
#     held sideways, played to the end.
#  6. The launcher on a phone (docs/launcher.md#on-a-phone): logged in, its
#     pages with --check-layout (buttons a finger can tap, nothing cut off).
# Screenshots: android-lan-list.png, android-lan-game.png, android-chat-keyboard.png,
# android-reconnected.png, android-portrait.png, android-test-hd-platformer.png,
# android-test-shooter.png, android-test-physics-puzzle.png, android-test-isometric.png,
# android-platform-game.png.
#   tools/android/online_check.sh pixel-player.apk HOST_BIN_DIR OUT_DIR
# HOST_BIN_DIR has px-server, px-platform and px-headless built for this computer.
set -u
apk=$1
bin=$(cd "$2" && pwd)
out=${3:-.}
root=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$out"
out=$(cd "$out" && pwd)
adb wait-for-device
adb install -r "$apk" > /dev/null || exit 1
pids=()
cleanup() {
  for p in "${pids[@]}"; do kill "$p" 2> /dev/null; done
  wait 2> /dev/null
}
trap cleanup EXIT

# start ARGS...: a fresh start of the app with player options.
start() {
  adb shell am force-stop dev.px.player
  sleep 1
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
app_log() { adb logcat -d -s SDL:V SDL/APP:V > "$1"; }
failed() {
  echo "FAILED: $1"
  for f in "$out"/*.txt "$out"/*.log; do
    [ -f "$f" ] || continue
    echo "== $(basename "$f") (end):"
    tail -25 "$f"
  done
  exit 1
}

# --- 1. A game on the network ---------------------------------------------------------------------
"$bin/px-server" "$root/examples/topdown" --port 7777 --name CI-computer --verbose > "$out/lan-server.log" 2>&1 &
lanserver=$!
pids+=($lanserver)
sleep 1
"$bin/px-headless" "$root/examples/topdown" --connect 127.0.0.1:7777 --name Desk --ticks 3000 \
  --expect-players 2 > "$out/lan-desk.log" 2>&1 &
desk=$!
pids+=($desk)

# The launcher lists it (On your network).
start
wait_for "Launcher open" 60 || failed "the launcher did not open"
sleep 8
adb exec-out screencap -p > "$out/android-lan-list.png"

# Joining it from the list: the phone gets the game from the server.
start --launcher --open lan:0 --frames 900 --name Phone
wait_for "Joined" 120 || { app_log "$out/android-lan.txt"; failed "the phone did not join the game on the network"; }
sleep 4
adb exec-out screencap -p > "$out/android-lan-game.png"
wait_for "Launcher finished" 120
app_log "$out/android-lan.txt"
grep -E "Got the game from|Already have the game of" "$out/android-lan.txt" || failed "the phone did not get the game from the server"
grep -q "Launcher finished" "$out/android-lan.txt" || failed "the network game did not go back to the launcher"
grep -q "Phone joined" "$out/lan-server.log" || failed "the server did not see the phone join"
wait "$desk"
desk_status=$?
[ "$desk_status" -eq 0 ] || failed "the desktop bot did not see two players (exit $desk_status)"
echo "network: $(grep -m1 -E "Got the game|Already have" "$out/android-lan.txt" | sed 's/.*INFO  //')"
echo "network: $(grep -m1 "Phone joined" "$out/lan-server.log" | sed 's/.*INFO  //')"

# --- 3. Staying connected ---------------------------------------------------------------------------
count() { adb logcat -d -s SDL/APP:I | grep -c "$1"; }
start --launcher --open lan:0 --frames 7200 --name Keeper
wait_for "Joined" 120 || { app_log "$out/android-stay.txt"; failed "the phone did not join for the staying-connected check"; }
sleep 3
# The chat with the phone's keyboard: Enter opens it, the keyboard types, Enter sends.
adb shell input keyevent KEYCODE_ENTER
sleep 2
adb shell input text "hello%sfrom%sandroid"
sleep 1
adb exec-out screencap -p > "$out/android-chat-keyboard.png"
adb shell input keyevent KEYCODE_ENTER
for _ in $(seq 1 20); do grep -q "Chat: Keeper: hello from android" "$out/lan-server.log" && break; sleep 1; done
grep -q "Chat: Keeper: hello from android" "$out/lan-server.log" || { app_log "$out/android-stay.txt"; failed "the server did not get the chat typed on the phone"; }
echo "staying: the server heard \"$(grep -m1 "Chat: Keeper" "$out/lan-server.log" | sed 's/.*Chat: //')\""
# Background: the home button, 15 s, back.
adb shell input keyevent KEYCODE_HOME
sleep 15
grep -qE "Keeper is away|Keeper lost their connection" "$out/lan-server.log" || failed "the server did not see the phone go away"
adb shell am start -n dev.px.player/.PlayerActivity > /dev/null
for _ in $(seq 1 40); do [ "$(count "Back in")" -ge 1 ] || grep -q "Keeper is back" "$out/lan-server.log" && break; sleep 1; done
sleep 3
grep -qE "Keeper came back|Keeper is back" "$out/lan-server.log" || { app_log "$out/android-stay.txt"; failed "the phone did not come back after the background"; }
echo "staying: $(grep -m1 -E "Keeper came back|Keeper is back" "$out/lan-server.log" | sed 's/.*INFO  //')"
# No network for 12 s.
before=$(grep -c "Keeper came back" "$out/lan-server.log")
adb shell cmd connectivity airplane-mode enable
sleep 12
adb shell cmd connectivity airplane-mode disable
for _ in $(seq 1 60); do [ "$(grep -c "Keeper came back" "$out/lan-server.log")" -gt "$before" ] && break; sleep 1; done
adb exec-out screencap -p > "$out/android-reconnected.png"
app_log "$out/android-stay.txt"
[ "$(grep -c "Keeper came back" "$out/lan-server.log")" -gt "$before" ] || failed "the phone did not come back after losing its network"
grep -q "Reconnected after" "$out/android-stay.txt" || failed "the phone did not say it reconnected"
echo "staying: $(grep "Reconnected after" "$out/android-stay.txt" | tail -1 | sed 's/.*INFO  //')"
adb shell am force-stop dev.px.player

# --- 4. Every screen shape (docs/input-devices.md#screen-shapes) ------------------------------------
# A game held upright: the top-down example at 180 x 320, portrait. The
# phone turns for it (the launcher is sideways), and the game fills the
# screen's safe area, showing more of the world on the longer side (Expand).
kill "$lanserver" 2> /dev/null || true
wait "$lanserver" 2> /dev/null || true
tall="$out/tall-game"
rm -rf "$tall"
cp -r "$root/examples/topdown" "$tall"
python3 - "$tall/project.json" << 'PY'
import json, sys
path = sys.argv[1]
project = json.load(open(path))
display = project["settings"]["display"]
display["virtualResolution"] = [180, 320]
display["orientation"] = "portrait"
project["name"] = "Tall Test"
json.dump(project, open(path, "w"), indent=2)
PY
"$bin/px-server" "$tall" --port 7777 --name Tall-computer --verbose > "$out/tall-server.log" 2>&1 &
tallserver=$!
pids+=($tallserver)
sleep 2
start --launcher --open lan:0 --frames 900 --name Upright
wait_for "Joined" 120 || { app_log "$out/android-tall.txt"; failed "the phone did not join the upright game"; }
sleep 5
adb exec-out screencap -p > "$out/android-portrait.png"
app_log "$out/android-tall.txt"
shape=$(grep "Screen [0-9]*x[0-9]*" "$out/android-tall.txt" | tail -1)
echo "screens: ${shape#*INFO  }"
read -r sw sh <<< "$(echo "$shape" | sed -E 's/.*Screen ([0-9]+)x([0-9]+).*/\1 \2/')"
read -r gw gh <<< "$(echo "$shape" | sed -E 's/.*the game ([0-9]+)x([0-9]+).*/\1 \2/')"
[ "${sh:-0}" -gt "${sw:-0}" ] || failed "the phone did not turn upright for a portrait game"
[ "${gw:-0}" -eq 180 ] && [ "${gh:-0}" -ge 320 ] || failed "the upright game was not 180 wide and at least 320 tall (${gw}x${gh})"
wait_for "Launcher finished" 120 || true
app_log "$out/android-tall.txt"
held=$(grep -E "Held (sideways|upright|either way)" "$out/android-tall.txt" | tail -1)
echo "screens: back in the launcher: ${held#*INFO  }"
# The launcher turns either way again (docs/launcher.md#on-a-phone).
echo "$held" | grep -q "Held either way" || failed "the launcher was not free to turn again after the upright game"
adb shell am force-stop dev.px.player

# --- 5. The test games (docs/test-games.md) --------------------------------------------------------
# The four test games, each hosted here:
# the phone joins from the launcher, holds the game sideways and plays it.
kill "$tallserver" 2> /dev/null || true
wait "$tallserver" 2> /dev/null || true
for testgame in hd-platformer shooter physics-puzzle isometric; do
  "$bin/px-server" "$root/testgames/$testgame" --port 7777 --name Test-computer --verbose \
    > "$out/test-$testgame-server.log" 2>&1 &
  testserver=$!
  pids+=($testserver)
  sleep 2
  start --launcher --open lan:0 --frames 600 --name Tester
  wait_for "Joined" 120 || { app_log "$out/android-test-$testgame.txt"; failed "the phone did not join the test game $testgame"; }
  sleep 6
  adb exec-out screencap -p > "$out/android-test-$testgame.png"
  wait_for "Finished .* ticks online" 60 || true
  app_log "$out/android-test-$testgame.txt"
  grep -q "Finished .* ticks online" "$out/android-test-$testgame.txt" || failed "the phone did not play the test game $testgame to the end"
  shape=$(grep "Screen [0-9]*x[0-9]*" "$out/android-test-$testgame.txt" | tail -1)
  read -r sw sh <<< "$(echo "$shape" | sed -E 's/.*Screen ([0-9]+)x([0-9]+).*/\1 \2/')"
  [ "${sw:-0}" -gt "${sh:-0}" ] || failed "the phone did not hold the test game $testgame sideways"
  ! grep -q "ERROR" "$out/test-$testgame-server.log" || { grep "ERROR" "$out/test-$testgame-server.log" | head; failed "errors (script errors) in the test game $testgame"; }
  echo "test game $testgame: ${shape#*INFO  }"
  kill "$testserver" 2> /dev/null || true
  wait "$testserver" 2> /dev/null || true
done
adb shell am force-stop dev.px.player

# --- 2. A platform game, from its server list ------------------------------------------------------
data="$out/platform-data"
rm -rf "$data"
"$bin/px-platform" --data "$data" --port 8730 --no-rate-limits --server-ports 28400:10 \
  --headless "$bin/px-headless" --server "$bin/px-server" > "$out/platform.log" 2>&1 &
pids+=($!)
for _ in $(seq 1 50); do
  curl -sf http://127.0.0.1:8730/api/v1/platform > /dev/null && break
  sleep 0.2
done
published=$("$bin/px-headless" "$root/examples/topdown" --platform http://127.0.0.1:8730 --user maker \
  --password maker-pass-123 --register --publish --title "Gem Garden" 2>&1)
game=$(echo "$published" | sed -n 's/^published game=\([0-9]*\).*/\1/p')
[ -n "$game" ] || { echo "$published"; failed "could not publish the game"; }
"$bin/px-headless" --platform http://127.0.0.1:8730 --user deskbot --password desk-pass-123 --register \
  --play "$game" --ticks 3000 --expect-players 2 > "$out/platform-desk.log" 2>&1 &
desk=$!
pids+=($desk)
for _ in $(seq 1 100); do
  grep -q "Joined" "$out/platform-desk.log" && break
  sleep 0.2
done
grep -q "Joined" "$out/platform-desk.log" || failed "the desktop bot did not join the platform game"

start --launcher --platform http://10.0.2.2:8730 --user phone1 --password phone-pass-123 --register \
  --open "server:$game:1" --frames 900
wait_for "Joined" 120 || { app_log "$out/android-platform.txt"; failed "the phone did not join the platform game"; }
sleep 4
adb exec-out screencap -p > "$out/android-platform-game.png"
wait_for "Launcher finished" 120
app_log "$out/android-platform.txt"
grep -q "on server 1 (10.0.2.2:" "$out/android-platform.txt" || failed "the phone did not join server 1 at 10.0.2.2"
grep -q "Launcher finished" "$out/android-platform.txt" || failed "the platform game did not go back to the launcher"
wait "$desk"
desk_status=$?
[ "$desk_status" -eq 0 ] || failed "the desktop bot did not see two players on the platform (exit $desk_status)"
echo "platform: $(grep -m1 "on server 1" "$out/android-platform.txt" | sed 's/.*INFO  //')"

# --- 3. The launcher's pages, logged in, on this phone (docs/launcher.md#on-a-phone) ---------------
# Every button and field at least 44 points, nothing cut off or under the system bars.
for page in games "game:$game" friends you account; do
  name=${page%%:*}
  start --launcher --platform http://10.0.2.2:8730 --user phone1 --password phone-pass-123 --open "$page" \
    --frames 30 --check-layout
  wait_for "Launcher finished" 90 || true
  app_log "$out/android-launcher-$name.txt"
  grep -q "Launcher layout on the .* page: .*no problems" "$out/android-launcher-$name.txt" ||
    { grep -E "Launcher|ERROR" "$out/android-launcher-$name.txt" | tail -20; failed "the launcher's $name page on the phone"; }
  echo "launcher $name: $(grep "Launcher layout" "$out/android-launcher-$name.txt" | sed 's/.*INFO  //')"
done
echo "PASSED: the phone found a game on the network, got it from the server and played with a computer; typed in the chat with its keyboard; came back to its place after 15 s in the background and after 12 s without a network; turned upright for a portrait game; played all four test games from the network; joined server 1 of a platform game from its server list and played with a computer there; the launcher's pages suit fingers on its screen"
