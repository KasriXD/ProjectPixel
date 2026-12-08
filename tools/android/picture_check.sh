#!/usr/bin/env bash
# The GPU renderer's picture checks on an emulated Android phone
# (docs/gpu-renderer.md#picture-checks): both examples and the four test
# games are played on the phone to the same frame along their recorded
# routes, once with the GPU renderer and once with SDL's classic renderer on
# the same graphics interface (Vulkan), and the two pictures are compared
# with px-headless --compare-pictures on this computer. Pixel games must be
# the same, every pixel; smooth art at the phone's in-between scale may differ
# by one colour step in at most 30 pixels (ADR 0061).
# Also: the classic renderer the phone falls back to (OpenGL ES) still plays.
# Pictures and logs in OUT_DIR (pictures.txt: one line a game).
#   tools/android/picture_check.sh pixel-player.apk HOST_BIN_DIR OUT_DIR
set -u
apk=$1
bin=$(cd "$2" && pwd)
out=${3:-.}
root=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$out"
out=$(cd "$out" && pwd)
adb wait-for-device
adb install -r "$apk" > /dev/null || exit 1

# The app's own folder on the phone's storage: the player reads games and
# input scripts there and writes screenshots there (PlayerActivity.getArguments).
phone=/sdcard/Android/data/dev.px.player/files
adb shell mkdir -p "$phone"

failed() {
  echo "FAILED: $1"
  exit 1
}

# play NAME LOG ARGS...: a test run of the app with player options; waits until it is done.
play() {
  local name=$1 log=$2
  shift 2
  adb shell am force-stop dev.px.player
  adb logcat -c
  adb shell am start -W -n dev.px.player/.PlayerActivity --es args "\"$*\"" > /dev/null
  for _ in $(seq 1 180); do
    adb logcat -d -s SDL/APP:V | grep -qE "Finished [0-9]+ frames|ERROR" && break
    sleep 1
  done
  sleep 1
  adb logcat -d -s SDL:V SDL/APP:V > "$log"
  grep -qE "Finished [0-9]+ frames" "$log" || { tail -30 "$log"; failed "$name did not finish its run"; }
}

games=("platformer:examples/platformer:0" "topdown:examples/topdown:0"
  "hd-platformer:testgames/hd-platformer:1" "shooter:testgames/shooter:1"
  "physics-puzzle:testgames/physics-puzzle:1" "isometric:testgames/isometric:1")
: > "$out/pictures.txt"
nearly=0
for entry in "${games[@]}"; do
  IFS=: read -r name dir smooth <<< "$entry"
  "$bin/px-headless" "$root/$dir" --pack "$out/$name.pxpkg" > /dev/null || failed "could not pack $name"
  adb push "$out/$name.pxpkg" "$phone/$name.pxpkg" > /dev/null || failed "could not put $name on the phone"
  adb push "$root/$dir/tests/full_run.input" "$phone/$name.input" > /dev/null || failed "no route for $name"
  common="--package $name.pxpkg --input-script $name.input --frames 300 --verbose"

  # The GPU renderer first: it says which graphics interface it found.
  play "$name (GPU)" "$out/$name-gpu.log" $common --renderer gpu --screenshot "${name}_gpu.png"
  line=$(grep -m1 "Renderer:" "$out/$name-gpu.log" | sed 's/.*Renderer:/Renderer:/')
  echo "$name: $line"
  driver=$(echo "$line" | sed -nE 's/^Renderer: GPU \(([a-z0-9]+).*/\1/p')
  [ -n "$driver" ] || failed "the GPU renderer did not draw $name on the phone ($line)"
  adb pull "$phone/${name}_gpu.png" "$out/${name}_gpu.png" > /dev/null || failed "no picture of $name from the GPU renderer"

  # SDL's classic renderer on the same interface.
  play "$name (classic)" "$out/$name-classic.log" $common --renderer classic --render-driver "$driver" \
    --screenshot "${name}_classic.png"
  grep -q "Renderer: classic ($driver)" "$out/$name-classic.log" ||
    failed "SDL's classic renderer on $driver did not draw $name ($(grep -m1 "Renderer:" "$out/$name-classic.log"))"
  adb pull "$phone/${name}_classic.png" "$out/${name}_classic.png" > /dev/null || failed "no picture of $name from the classic renderer"

  allowance=(--max-difference 0)
  [ "$smooth" = 1 ] && allowance=(--max-difference 1 --max-differing 30)
  said=$("$bin/px-headless" --compare-pictures "$out/${name}_classic.png" "$out/${name}_gpu.png" "${allowance[@]}" \
    --output "$out/${name}_where.png" 2>&1)
  same=$?
  echo "$name ($driver): $said" | tee -a "$out/pictures.txt"
  [ "$same" -eq 0 ] || failed "the GPU renderer drew $name differently on the phone (pictures in $out)"
  echo "$said" | grep -q "are the same" || nearly=$((nearly + 1))
done

# The classic renderer older phones get (SDL's choice: OpenGL ES) still plays a game to the end.
play "the platformer (classic, OpenGL ES)" "$out/fallback.log" --package platformer.pxpkg --frames 300 --verbose \
  --renderer classic
echo "fallback: $(grep -m1 "Renderer:" "$out/fallback.log" | sed 's/.*Renderer:/Renderer:/')"
grep -q "Renderer: classic" "$out/fallback.log" || failed "the classic renderer did not draw on the phone"
adb shell rm -f "$phone/*.png" "$phone/*.pxpkg" "$phone/*.input" > /dev/null 2>&1

if [ "$nearly" -eq 0 ]; then
  echo "PASSED: on the phone, the GPU renderer ($driver) drew both examples and the four test games exactly like SDL's classic renderer on $driver, every pixel; the classic renderer still plays"
else
  echo "PASSED: on the phone, the GPU renderer ($driver) drew both examples and the four test games like SDL's classic renderer on $driver ($nearly within the smooth-scaling allowance); the classic renderer still plays"
fi
