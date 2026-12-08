#!/usr/bin/env bash
# The GPU renderer's picture checks on an emulated Android phone
# (docs/gpu-renderer.md#on-phones): both examples and the four test games are
# played on the phone to the same frame along their recorded routes, once
# with the GPU renderer (Vulkan) and once with the classic renderer older
# phones fall back to (SDL's OpenGL ES renderer), and the two pictures are
# compared with px-headless --compare-pictures on this computer. Pixel games
# must be the same, every pixel; smooth art at the phone's in-between scale
# may differ by one colour step in at most 30 pixels (ADR 0061).
# (Not SDL's classic Vulkan renderer: on a phone held sideways it draws its
# picture turned with the screen and reads it back still turned.)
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
  echo "--- the phone's own log, last lines:"
  timeout 30 adb logcat -d -t 40 2> /dev/null | cut -c1-200
  exit 1
}

# play NAME LOG ARGS...: a test run of the app with player options; waits
# until it is done. Every adb call has a time limit: a phone that stops
# answering fails the check instead of hanging it.
play() {
  local name=$1 log=$2
  shift 2
  timeout 20 adb shell input keyevent KEYCODE_HOME
  sleep 1
  timeout 20 adb shell am force-stop dev.px.player || failed "the phone did not stop the app"
  timeout 20 adb logcat -c
  timeout 60 adb shell am start -W -n dev.px.player/.PlayerActivity --es args "\"$*\"" > /dev/null ||
    failed "the app did not start within a minute ($name)"
  for _ in $(seq 1 180); do
    timeout 20 adb logcat -d -s SDL/APP:V | grep -qE "Finished [0-9]+ frames|ERROR" && break
    sleep 1
  done
  sleep 1
  timeout 30 adb logcat -d -s SDL:V SDL/APP:V > "$log"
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
  timeout 60 adb push "$out/$name.pxpkg" "$phone/$name.pxpkg" > /dev/null || failed "could not put $name on the phone"
  timeout 60 adb push "$root/$dir/tests/full_run.input" "$phone/$name.input" > /dev/null || failed "no route for $name"
  common="--package $name.pxpkg --input-script $name.input --frames 300 --verbose"

  # The GPU renderer first: it says which graphics interface it found.
  play "$name (GPU)" "$out/$name-gpu.log" $common --renderer gpu --screenshot "${name}_gpu.png"
  line=$(grep -m1 "Renderer:" "$out/$name-gpu.log" | sed 's/.*Renderer:/Renderer:/')
  echo "$name: $line"
  driver=$(echo "$line" | sed -nE 's/^Renderer: GPU \(([a-z0-9]+).*/\1/p')
  [ -n "$driver" ] || failed "the GPU renderer did not draw $name on the phone ($line)"
  timeout 60 adb pull "$phone/${name}_gpu.png" "$out/${name}_gpu.png" > /dev/null || failed "no picture of $name from the GPU renderer"

  # The classic renderer older phones get.
  play "$name (classic)" "$out/$name-classic.log" $common --renderer classic --render-driver opengles2 \
    --screenshot "${name}_classic.png"
  grep -q "Renderer: classic (opengles2)" "$out/$name-classic.log" ||
    failed "the classic renderer (OpenGL ES) did not draw $name ($(grep -m1 "Renderer:" "$out/$name-classic.log"))"
  timeout 60 adb pull "$phone/${name}_classic.png" "$out/${name}_classic.png" > /dev/null || failed "no picture of $name from the classic renderer"

  allowance=(--max-difference 0)
  [ "$smooth" = 1 ] && allowance=(--max-difference 1 --max-differing 30)
  said=$("$bin/px-headless" --compare-pictures "$out/${name}_classic.png" "$out/${name}_gpu.png" "${allowance[@]}" \
    --output "$out/${name}_where.png" 2>&1)
  same=$?
  echo "$name ($driver and opengles2): $said" | tee -a "$out/pictures.txt"
  [ "$same" -eq 0 ] || failed "the GPU renderer drew $name differently on the phone (pictures in $out)"
  echo "$said" | grep -q "are the same" || nearly=$((nearly + 1))
done

adb shell rm -f "$phone/*.png" "$phone/*.pxpkg" "$phone/*.input" > /dev/null 2>&1

if [ "$nearly" -eq 0 ]; then
  echo "PASSED: on the phone, the GPU renderer ($driver) drew both examples and the four test games exactly like the classic renderer older phones get (OpenGL ES), every pixel"
else
  echo "PASSED: on the phone, the GPU renderer ($driver) drew both examples and the four test games like the classic renderer older phones get (OpenGL ES; $nearly within the smooth-scaling allowance)"
fi
