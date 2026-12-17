#!/usr/bin/env bash
# The launcher against a real platform (docs/launcher.md#testing). Starts a
# platform, publishes the platformer example with a picture, makes two
# accounts that are friends, lets one of them (a bot) play the level to the
# end (a best time on the leaderboard) and stay in the game, then opens each
# launcher page with screenshots and plays twice from the launcher: the game
# itself, and joining the friend. Every launcher run must end by itself
# ("Launcher finished") with exit code 0.
#
#   tools/launcher/launcher_check.sh BUILD_DIR OUT_DIR
#
# BUILD_DIR has px-platform, px-headless and px-player (with the launcher).
# Linux (or any Unix with curl); the player draws with SDL's dummy driver.
set -u
root=$(cd "$(dirname "$0")/../.." && pwd)
build=$(cd "$1" && pwd)
out=$2
mkdir -p "$out"
out=$(cd "$out" && pwd)
data="$out/platform"
rm -rf "$data" "$out/player-data"

platform="$build/services/platform/px-platform"
headless="$build/apps/headless/px-headless"
player="$build/apps/player/px-player"
port=8760
url="http://127.0.0.1:$port"
export SDL_VIDEO_DRIVER=dummy SDL_RENDER_DRIVER=software SDL_FRAMEBUFFER_ACCELERATION=0
export PX_PLATFORM_DIR="$out/player-data" # the launcher's login and downloads

"$platform" --data "$data" --port "$port" --no-rate-limits --server-ports 28400:20 --mail-dir "$data/outbox" \
  > "$out/platform.log" 2>&1 &
platform_pid=$!
bot_pid=
cleanup() {
  [ -n "$bot_pid" ] && kill "$bot_pid" 2> /dev/null
  kill "$platform_pid" 2> /dev/null
  wait 2> /dev/null
}
trap cleanup EXIT
for _ in $(seq 1 50); do
  curl -sf "$url/api/v1/platform" > /dev/null && break
  sleep 0.2
done

fail() {
  echo "FAILED: $*"
  exit 1
}

# api METHOD PATH TOKEN [JSON]
api() {
  curl -sf -X "$1" "$url/api/v1$2" -H "Authorization: Bearer $3" -H "Content-Type: application/json" ${4:+-d "$4"}
}
token_of() { sed -n 's/.*"token":"\([^"]*\)".*/\1/p'; }

# The game, with a picture of it (a frame of the level).
"$player" "$root/examples/platformer" --frames 40 --screenshot "$out/picture.png" > /dev/null 2>&1 ||
  fail "could not take a picture of the level"
published=$("$headless" "$root/examples/platformer" --platform "$url" --user maker --password maker-pass-123 \
  --register --publish --title "Coin Run" --thumbnail "$out/picture.png" 2>&1)
game=$(echo "$published" | sed -n 's/^published game=\([0-9]*\).*/\1/p')
[ -n "$game" ] || { echo "$published"; fail "could not publish the game"; }
echo "== published game $game"

ana=$(curl -sf "$url/api/v1/accounts" -H "Content-Type: application/json" \
  -d '{"username":"ana","password":"ana-pass-123"}' | token_of)
bob=$(curl -sf "$url/api/v1/accounts" -H "Content-Type: application/json" \
  -d '{"username":"bob","password":"bob-pass-123"}' | token_of)
[ -n "$ana" ] && [ -n "$bob" ] || fail "could not make the accounts"
api PATCH /me "$ana" '{"avatar":6,"bio":"Speedrunner in training."}' > /dev/null || fail "profile"
api PATCH /me "$bob" '{"avatar":11}' > /dev/null || fail "profile"
api POST /friends/requests "$ana" '{"username":"bob"}' > /dev/null || fail "friend request"
api POST /friends/requests/ana/accept "$bob" > /dev/null || fail "accepting the friend request"
curl -sf "$url/api/v1/accounts" -H "Content-Type: application/json" \
  -d '{"username":"cyd","password":"cyd-pass-123"}' | token_of > "$out/cyd.token"
api POST /friends/requests "$(cat "$out/cyd.token")" '{"username":"ana"}' > /dev/null || fail "friend request"
echo "== ana and bob are friends; cyd asked ana"

# Ana's group owns the game (docs/website.md#games-of-a-group): the maker,
# an Admin there, gives it to the group; the launcher says "by Hill Runners"
# and lists ana's groups on the You page.
maker=$(curl -sf "$url/api/v1/sessions" -H "Content-Type: application/json" \
  -d '{"username":"maker","password":"maker-pass-123"}' | token_of)
made=$(api POST /groups "$ana" '{"name":"Hill Runners","description":"We run the hills."}')
group=$(echo "$made" | python3 -c 'import json,sys; print(json.load(sys.stdin)["group"]["id"])')
admin=$(echo "$made" | python3 -c 'import json,sys; print([r["id"] for r in json.load(sys.stdin)["group"]["roles"] if r["name"] == "Admin"][0])')
[ -n "$maker" ] && [ -n "$group" ] && [ -n "$admin" ] || fail "could not start the group"
api POST "/groups/$group/members" "$maker" > /dev/null || fail "joining the group"
api PUT "/groups/$group/members/maker/role" "$ana" "{\"roleId\":$admin}" > /dev/null || fail "giving a role"
api PATCH "/games/$game" "$maker" "{\"group\":$group}" | grep -q '"name":"Hill Runners"' || fail "giving the game to the group"
api PATCH /me "$ana" "{\"mainGroup\":$group}" > /dev/null || fail "main group"
echo "== Coin Run is a game of ana's group $group"

# Bob plays the level to the end (a best time), then stays in the game.
"$headless" --platform "$url" --user bob --password bob-pass-123 --play "$game" \
  --input-script "$root/examples/platformer/tests/full_run.input" --ticks 100000 > "$out/bob.log" 2>&1 &
bot_pid=$!
for _ in $(seq 1 300); do
  api GET "/games/$game/leaderboards" "$ana" 2> /dev/null | grep -q '"username":"bob"' && break
  kill -0 "$bot_pid" 2> /dev/null || { cat "$out/bob.log"; fail "the bot stopped"; }
  sleep 0.2
done
api GET "/games/$game/leaderboards" "$ana" | grep -q '"username":"bob"' || fail "bob's time is not on the leaderboard"
echo "== bob finished the level and is still playing"

# launch NAME ARGS...: one launcher run, logged in as ana.
launch() {
  local name=$1
  shift
  "$player" --launcher --platform "$url" --user ana --password ana-pass-123 "$@" \
    --screenshot "$out/launcher-$name.png" > "$out/launcher-$name.log" 2>&1
  local status=$?
  if [ $status -ne 0 ] || ! grep -q "Launcher finished" "$out/launcher-$name.log"; then
    grep -E "ERROR" "$out/launcher-$name.log" | head -30
    tail -30 "$out/launcher-$name.log"
    fail "launcher run '$name' (exit $status)"
  fi
  echo "launcher $name: $(grep "Launcher finished" "$out/launcher-$name.log" | sed 's/.*INFO  //')"
}

launch games --frames 30
launch game --open "game:$game" --frames 30
launch friends --open friends --frames 30
launch you --open you --frames 30
launch account --open account --frames 30
grep -q "Saved screenshot" "$out/launcher-games.log" || fail "no screenshot"

# Phones and tablets (docs/launcher.md#on-a-phone): every page and popup on
# their screens, upright and sideways, with --check-layout: every button and
# field at least 44 points (a finger), nothing cut off at the side or under the
# notch, the rounded corners or the home bar. All runs go; then the problems.
phone_runs=0
phone_failed=0
# phone NAME ARGS...: one launcher run on a phone's screen.
phone() {
  local name=$1
  shift
  "$player" --launcher "$@" --frames 30 --check-layout --screenshot "$out/launcher-$name.png" \
    > "$out/launcher-$name.log" 2>&1
  local status=$?
  phone_runs=$((phone_runs + 1))
  if [ $status -ne 0 ] || ! grep -q "Launcher finished" "$out/launcher-$name.log"; then
    echo "PROBLEM: $name (exit $status):"
    grep -E "ERROR" "$out/launcher-$name.log" | sed 's/.*ERROR /    /' | head -20
    phone_failed=$((phone_failed + 1))
  fi
}
for phone in iphone-14-pro:upright iphone-14-pro:sideways iphone-se:upright android-phone:upright \
  android-phone:sideways android-small:upright ipad:upright ipad:sideways; do
  device=${phone%%:*}
  held=${phone##*:}
  for page in games "game:$game" friends person:bob report:bob you account delete; do
    phone "$device-$held-${page%%:*}" --device "$device" --held "$held" --platform "$url" --user ana \
      --password ana-pass-123 --open "$page"
  done
  # Not logged in: the first page (games on this device and on the network), and "forgot your password?".
  PX_PLATFORM_DIR="$out/no-login" phone "$device-$held-first" --device "$device" --held "$held"
  PX_PLATFORM_DIR="$out/no-login" phone "$device-$held-forgot" --device "$device" --held "$held" --open forgot
done
grep -h "Launcher layout" "$out"/launcher-iphone-14-pro-upright-*.log | sed 's/.*INFO  //'
[ $phone_failed -eq 0 ] || fail "the launcher on phones: $phone_failed of $phone_runs pages and popups had problems"
echo "launcher on phones: $phone_runs pages and popups on 5 phones and tablets, upright and sideways: no problems"
if [ -n "${LAUNCHER_PHONES_ONLY:-}" ]; then
  echo "PASSED: the launcher on phones (LAUNCHER_PHONES_ONLY)"
  exit 0
fi

# Playing from the launcher: the game, then back to the launcher.
launch play --open "play:$game" --frames 240
grep -q "Connected\|Joined" "$out/launcher-play.log" || { tail -30 "$out/launcher-play.log"; fail "the game did not join its server"; }
grep -qE "Finished (2[4-9]|[3-9][0-9])[0-9] ticks online" "$out/launcher-play.log" || fail "the game did not play online"

# Joining a friend: the same game server as bob.
launch join --open join:bob --frames 240
grep -q "joining bob" "$out/launcher-join.log" || fail "the launcher did not join bob"
grep -qE "Finished (2[4-9]|[3-9][0-9])[0-9] ticks online.*\(most at once [2-9]\)" "$out/launcher-join.log" ||
  { tail -20 "$out/launcher-join.log"; fail "ana did not play in bob's game"; }

# Picking a server from the game's server list: server 1, where bob is.
launch server --open "server:$game:1" --frames 240
grep -q "on server 1" "$out/launcher-server.log" || { tail -20 "$out/launcher-server.log"; fail "the launcher did not join server 1"; }
grep -qE "Finished (2[4-9]|[3-9][0-9])[0-9] ticks online.*\(most at once [2-9]\)" "$out/launcher-server.log" ||
  { tail -20 "$out/launcher-server.log"; fail "ana did not play with bob on server 1"; }

# A game on the network: px-server here; the launcher (not logged in) lists
# it, then joins it and gets the game from it.
"$build/apps/server/px-server" "$root/examples/topdown" --port 7785 --name Lan-test > "$out/lan-server.log" 2>&1 &
lan_pid=$!
sleep 1
"$player" --launcher --frames 60 --screenshot "$out/launcher-network.png" > "$out/launcher-network.log" 2>&1 ||
  { tail -20 "$out/launcher-network.log"; fail "the launcher's first page"; }
"$player" --launcher --open lan:0 --name Lina --frames 240 --screenshot "$out/launcher-lan.png" \
  > "$out/launcher-lan.log" 2>&1 || { tail -20 "$out/launcher-lan.log"; fail "joining the game on the network"; }
kill "$lan_pid" 2> /dev/null
grep -q "Got the game from 127.0.0.1:7785" "$out/launcher-lan.log" || { tail -20 "$out/launcher-lan.log"; fail "the game did not come from the server"; }
# At least 240 ticks: a slow runner can do a few more in 240 frames to catch
# up ("Finished 243 ticks online" failed this check in CI four times).
ticks=$(sed -nE 's/.*Finished ([0-9]+) ticks online.*/\1/p' "$out/launcher-lan.log" | head -1)
[ -n "$ticks" ] && [ "$ticks" -ge 240 ] ||
  { tail -30 "$out/launcher-lan.log"; tail -10 "$out/lan-server.log"; fail "the network game did not play"; }
grep -q "Lina joined" "$out/lan-server.log" || fail "the server did not see Lina"
echo "launcher lan: $(grep "Got the game" "$out/launcher-lan.log" | sed 's/.*INFO  //')"

# A saved login (here, the one px-player --play saves): the launcher logs
# in with it, without --platform or --user.
# That run also invites bob from the game (what the menu's INVITE A FRIEND
# does); bob sees the invitation while ana is in the game.
"$player" --platform "$url" --play "$game" --user ana --password ana-pass-123 --invite bob --frames 900 \
  > "$out/saved-login.log" 2>&1 &
ana_pid=$!
invited=
for _ in $(seq 1 100); do
  api GET /me/social "$bob" | grep -q '"from":"ana"' && { invited=yes; break; }
  sleep 0.2
done
wait "$ana_pid" || { tail -20 "$out/saved-login.log"; fail "px-player --play"; }
grep -q "Invited bob" "$out/saved-login.log" || { tail -20 "$out/saved-login.log"; fail "ana could not invite bob"; }
[ -n "$invited" ] || fail "bob did not see ana's invitation"
[ -f "$PX_PLATFORM_DIR/login.json" ] || fail "no saved login"
echo "== ana invited bob from the game"
"$player" --launcher --frames 30 > "$out/launcher-saved.log" 2>&1 || { tail -20 "$out/launcher-saved.log"; fail "launcher with the saved login"; }
grep -q "logged in to $url as ana" "$out/launcher-saved.log" || { tail -20 "$out/launcher-saved.log"; fail "the saved login was not used"; }
echo "launcher saved login: $(grep "logged in" "$out/launcher-saved.log" | sed 's/.*INFO  //')"
echo "PASSED: the launcher logged in, showed games, a game page with leaderboards and servers, friends and the profile, played the game, joined a friend and a server from the list, joined a game on the network (getting the game from it), invited a friend from a game and used a saved login"
