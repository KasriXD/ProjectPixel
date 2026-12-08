#!/usr/bin/env bash
# Phones join online games on a simulated iPhone (docs/launcher.md#on-your-network):
#  1. px-server hosts the top-down example on this Mac with a desktop bot in
#     it; the app's launcher finds it (the simulator shares the Mac's
#     network), gets the game from the server and joins.
#  2. px-platform runs here with the example published and a desktop bot
#     playing; the app logs in and joins server 1 from the game's server list.
#  3. The test games (docs/test-games.md): the HD platformer, the rotating
#     shooter, the physics puzzle and the isometric game from the network,
#     held sideways, played to the end.
#  4. The launcher on an iPhone (docs/launcher.md#on-a-phone): its first page
#     and, logged in, its pages with --check-layout: buttons a finger can tap,
#     nothing cut off or under the Dynamic Island or the home bar.
# Screenshots: ios-lan-list.png, ios-lan-game.png, ios-test-hd-platformer.png,
# ios-test-shooter.png, ios-test-physics-puzzle.png, ios-test-isometric.png,
# ios-platform-game.png.
#   tools/ios/online_check.sh DEVICE HOST_BIN_DIR OUT_DIR
set -u
device=$1
bin=$(cd "$2" && pwd)
out=${3:-.}
root=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$out"
out=$(cd "$out" && pwd)
pids=()
cleanup() {
  xcrun simctl terminate "$device" dev.px.player > /dev/null 2>&1
  for p in "${pids[@]}"; do kill "$p" 2> /dev/null; done
  wait 2> /dev/null
}
trap cleanup EXIT
failed() {
  echo "FAILED: $1"
  for f in "$out"/*.log; do
    [ -f "$f" ] || continue
    echo "== $(basename "$f") (end):"
    tail -25 "$f"
  done
  exit 1
}
# run LOG ARGS...: starts the app with player options, its output in LOG.
run() {
  local log=$1
  shift
  xcrun simctl terminate "$device" dev.px.player > /dev/null 2>&1
  sleep 1
  xcrun simctl launch --console-pty "$device" dev.px.player "$@" > "$log" 2>&1 &
  pids+=($!)
}
wait_for() { # TEXT FILE SECONDS
  for _ in $(seq 1 "$3"); do
    grep -q "$1" "$2" && return 0
    sleep 1
  done
  return 1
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

run "$out/ios-launcher.log" --launcher
wait_for "Launcher open" "$out/ios-launcher.log" 60 || failed "the launcher did not open"
sleep 6
xcrun simctl io "$device" screenshot "$out/ios-lan-list.png" > /dev/null

run "$out/ios-lan.log" --launcher --open lan:0 --frames 900 --name Phone
wait_for "Joined" "$out/ios-lan.log" 120 || failed "the app did not join the game on the network"
sleep 4
xcrun simctl io "$device" screenshot "$out/ios-lan-game.png" > /dev/null
wait_for "Launcher finished" "$out/ios-lan.log" 120 || failed "the network game did not go back to the launcher"
grep -E "Got the game from|Already have the game of" "$out/ios-lan.log" || failed "the app did not get the game from the server"
grep -q "Phone joined" "$out/lan-server.log" || failed "the server did not see the app join"
wait "$desk" || failed "the desktop bot did not see two players"
echo "network: $(grep -m1 "Phone joined" "$out/lan-server.log" | sed 's/.*INFO  //')"

# Staying connected: another app in front for 15 s, then back.
run "$out/ios-stay.log" --launcher --open lan:0 --frames 7200 --name Keeper
wait_for "Joined" "$out/ios-stay.log" 120 || failed "the app did not join for the staying-connected check"
sleep 3
xcrun simctl launch "$device" com.apple.Preferences > /dev/null
sleep 15
grep -qE "Keeper is away|Keeper lost their connection" "$out/lan-server.log" || failed "the server did not see the app go away"
xcrun simctl launch "$device" dev.px.player > /dev/null 2>&1
for _ in $(seq 1 40); do grep -qE "Keeper came back|Keeper is back" "$out/lan-server.log" && break; sleep 1; done
xcrun simctl io "$device" screenshot "$out/ios-back.png" > /dev/null
grep -qE "Keeper came back|Keeper is back" "$out/lan-server.log" || failed "the app did not come back after the background"
echo "staying: $(grep -m1 -E "Keeper is away|Keeper lost" "$out/lan-server.log" | sed 's/.*INFO  //'); $(grep -m1 -E "Keeper came back|Keeper is back" "$out/lan-server.log" | sed 's/.*INFO  //')"
xcrun simctl terminate "$device" dev.px.player > /dev/null 2>&1

# Every screen shape (docs/input-devices.md#screen-shapes): a game held
# upright (180 x 320, portrait): the app turns upright for it.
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
run "$out/ios-tall.log" --launcher --open lan:0 --frames 3000 --name Upright
wait_for "Joined" "$out/ios-tall.log" 120 || failed "the app did not join the upright game"
# The turn takes a moment: up to 40 s for the screen to be upright (on a
# busy CI Mac the simulator once took longer than 15 s to report it).
for _ in $(seq 40); do
  sleep 1
  shape=$(grep "Screen [0-9]*x[0-9]*" "$out/ios-tall.log" | tail -1)
  read -r sw sh <<< "$(echo "$shape" | sed -E 's/.*Screen ([0-9]+)x([0-9]+).*/\1 \2/')"
  [ "${sh:-0}" -gt "${sw:-0}" ] && break
done
xcrun simctl io "$device" screenshot "$out/ios-portrait.png" > /dev/null
echo "screens: ${shape#*INFO  }"
grep -E "iOS did not turn|iOS screen|Screen [0-9]+x" "$out/ios-tall.log" || true
[ "${sh:-0}" -gt "${sw:-0}" ] || failed "the app did not turn upright for a portrait game"
# The player's text and menus size themselves for the screen (docs/input-devices.md#text-size).
grep -q "Player text at .* a phone screen" "$out/ios-tall.log" || failed "the player did not size its text for a phone's screen"
echo "text: $(grep "Player text at" "$out/ios-tall.log" | tail -1 | sed 's/.*Player text/Player text/')"
xcrun simctl terminate "$device" dev.px.player > /dev/null 2>&1

# --- The test games (docs/test-games.md) ----------------------------------------------------------
# The four test games, each hosted here:
# the app joins from the launcher, turns sideways for it and plays it.
kill "$tallserver" 2> /dev/null || true
wait "$tallserver" 2> /dev/null || true
for testgame in hd-platformer shooter physics-puzzle isometric; do
  "$bin/px-server" "$root/testgames/$testgame" --port 7777 --name Test-computer --verbose \
    > "$out/test-$testgame-server.log" 2>&1 &
  testserver=$!
  pids+=($testserver)
  sleep 2
  run "$out/ios-test-$testgame.log" --launcher --open lan:0 --frames 3000 --name Tester
  wait_for "Joined" "$out/ios-test-$testgame.log" 120 || failed "the app did not join the test game $testgame"
  # The turn takes a moment: up to 40 s for the screen to be sideways.
  for _ in $(seq 40); do
    sleep 1
    shape=$(grep "Screen [0-9]*x[0-9]*" "$out/ios-test-$testgame.log" | tail -1)
    read -r sw sh <<< "$(echo "$shape" | sed -E 's/.*Screen ([0-9]+)x([0-9]+).*/\1 \2/')"
    [ "${sw:-0}" -gt "${sh:-0}" ] && break
  done
  sleep 2
  xcrun simctl io "$device" screenshot "$out/ios-test-$testgame.png" > /dev/null
  [ "${sw:-0}" -gt "${sh:-0}" ] || failed "the app did not turn sideways for the test game $testgame"
  grep -E "iOS did not turn|Screen [0-9]+x" "$out/ios-test-$testgame.log" || true
  wait_for "Finished .* ticks online" "$out/ios-test-$testgame.log" 90 ||
    failed "the app did not play the test game $testgame to the end"
  ! grep -q "ERROR" "$out/test-$testgame-server.log" ||
    { grep "ERROR" "$out/test-$testgame-server.log" | head; failed "errors (script errors) in the test game $testgame"; }
  echo "test game $testgame: ${shape#*INFO  }"
  xcrun simctl terminate "$device" dev.px.player > /dev/null 2>&1
  kill "$testserver" 2> /dev/null || true
  wait "$testserver" 2> /dev/null || true
done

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
wait_for "Joined" "$out/platform-desk.log" 30 || failed "the desktop bot did not join the platform game"

run "$out/ios-platform.log" --launcher --platform http://127.0.0.1:8730 --user phone1 --password phone-pass-123 \
  --register --open "server:$game:1" --frames 900
wait_for "Joined" "$out/ios-platform.log" 120 || failed "the app did not join the platform game"
sleep 4
xcrun simctl io "$device" screenshot "$out/ios-platform-game.png" > /dev/null
wait_for "Launcher finished" "$out/ios-platform.log" 120 || failed "the platform game did not go back to the launcher"
grep -q "on server 1" "$out/ios-platform.log" || failed "the app did not join server 1"
wait "$desk" || failed "the desktop bot did not see two players on the platform"

# The launcher's pages on this iPhone's screen.
for page in first games "game:$game" friends you account; do
  name=${page%%:*}
  if [ "$page" = first ]; then
    run "$out/ios-launcher-$name.log" --launcher --frames 30 --check-layout
  else
    run "$out/ios-launcher-$name.log" --launcher --platform http://127.0.0.1:8730 --user phone1 \
      --password phone-pass-123 --open "$page" --frames 30 --check-layout
  fi
  wait_for "Launcher finished" "$out/ios-launcher-$name.log" 90 || failed "the launcher's $name page did not finish"
  grep -q "Launcher layout on the .* page: .*no problems" "$out/ios-launcher-$name.log" ||
    { grep -E "Launcher|ERROR" "$out/ios-launcher-$name.log" | tail -20; failed "the launcher's $name page on the iPhone"; }
  echo "launcher $name: $(grep "Launcher layout" "$out/ios-launcher-$name.log" | sed 's/.*INFO  //')"
done
echo "PASSED: the simulated iPhone found a game on the network, got it from the server and played with a computer; came back to its place after 15 s behind another app; it played all four test games from the network, held sideways; it joined server 1 of a platform game from its server list and played with a computer there; the launcher's pages suit fingers on its screen"
