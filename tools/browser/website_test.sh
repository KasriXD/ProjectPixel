#!/usr/bin/env bash
# The website (docs/website.md) as "Start website" runs it: a new platform
# with --first-account-admin and --examples, without a browser player, then
# website_test.js: a visitor, the first account as the administrator, likes,
# a person's page, a community with posts, a report and moderation.
#
#   tools/browser/website_test.sh NATIVE_BUILD_DIR OUT_DIR [desktop|phone]
#
# NATIVE_BUILD_DIR has px-platform, px-server and px-headless.
# Needs Node.js with playwright (tools/browser: npm install playwright).
set -u
root=$(cd "$(dirname "$0")/../.." && pwd)
native=$(cd "$1" && pwd)
out=$2
screen=${3:-desktop}
mkdir -p "$out"
out=$(cd "$out" && pwd)
data="$out/platform-website-$screen"
rm -rf "$data"
mkdir -p "$data/no-player"
platform="$native/services/platform/px-platform"
if [ "$screen" = phone ]; then port=8791; else port=8790; fi
url="http://127.0.0.1:$port"

"$platform" --data "$data/data" --port "$port" --no-rate-limits --first-account-admin --examples "$root/examples" \
  --web-player "$data/no-player" --server-ports 28700:10 > "$out/platform-website-$screen.log" 2>&1 &
platform_pid=$!
cleanup() {
  kill "$platform_pid" 2> /dev/null
  wait 2> /dev/null
}
trap cleanup EXIT
for _ in $(seq 1 50); do
  curl -sf "$url/api/v1/platform" > /dev/null && break
  sleep 0.2
done
# The examples are published in the background: wait for both.
for _ in $(seq 1 300); do
  [ "$(curl -sf "$url/api/v1/games" | grep -o '"latestVersion":1' | wc -l)" -ge 2 ] && break
  sleep 0.2
done
echo "== $(curl -sf "$url/api/v1/games" | grep -o '"title":"[^"]*"' | tr '\n' ' ')"

args=()
[ "$screen" = phone ] && args+=(--phone)
node "$root/tools/browser/website_test.js" "$url" "$out" "${args[@]}"
status=$?
if [ $status -ne 0 ]; then
  echo "== platform log"
  tail -40 "$out/platform-website-$screen.log"
fi
exit $status
