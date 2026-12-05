#!/usr/bin/env bash
# Phones join online games on a simulated iPhone (docs/launcher.md#on-your-network):
#  1. px-server hosts the top-down example on this Mac with a desktop bot in
#     it; the app's launcher finds it (the simulator shares the Mac's
#     network), gets the game from the server and joins.
#  2. px-platform runs here with the example published and a desktop bot
#     playing; the app logs in and joins server 1 from the game's server list.
# Screenshots: ios-lan-list.png, ios-lan-game.png, ios-platform-game.png.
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
pids+=($!)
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
echo "PASSED: the simulated iPhone found a game on the network, got it from the server and played with a computer; came back to its place after 15 s behind another app; it joined server 1 of a platform game from its server list and played with a computer there"
