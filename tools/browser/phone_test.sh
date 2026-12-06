#!/usr/bin/env bash
# The website on phones (docs/website.md#on-a-phone): a new platform as
# "Start website" runs it (--first-account-admin, --examples), then
# phone_test.js: every page on four phones, upright and sideways.
#
#   tools/browser/phone_test.sh NATIVE_BUILD_DIR OUT_DIR
#
# NATIVE_BUILD_DIR has px-platform. Needs Node.js with playwright.
set -u
root=$(cd "$(dirname "$0")/../.." && pwd)
native=$(cd "$1" && pwd)
out=$2
mkdir -p "$out"
out=$(cd "$out" && pwd)
data="$out/platform-phones"
rm -rf "$data"
mkdir -p "$data/no-player"
port=8792
url="http://127.0.0.1:$port"
"$native/services/platform/px-platform" --data "$data/data" --port "$port" --no-rate-limits --first-account-admin \
  --examples "$root/examples" --web-player "$data/no-player" --server-ports 28720:10 > "$out/platform-phones.log" 2>&1 &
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
for _ in $(seq 1 300); do
  [ "$(curl -sf "$url/api/v1/games" | grep -o '"latestVersion":1' | wc -l)" -ge 2 ] && break
  sleep 0.2
done
node "$root/tools/browser/phone_test.js" "$url" "$out"
status=$?
if [ $status -ne 0 ]; then
  echo "== platform log"
  tail -20 "$out/platform-phones.log"
fi
exit $status
