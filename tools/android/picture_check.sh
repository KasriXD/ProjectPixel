#!/usr/bin/env bash
# The GPU renderer's picture checks on an emulated Android phone
# (docs/gpu-renderer.md#on-phones). Both examples and the four test games are
# played on the phone to the same frame along their recorded routes three
# times: with the GPU renderer (Vulkan), with SDL's classic renderer on the
# same interface (Vulkan), and with the classic renderer older phones fall
# back to (SDL's OpenGL ES renderer). The pictures are compared with
# px-headless --compare-pictures on this computer:
#  - the GPU renderer against SDL's Vulkan renderer: at most 2 colour steps
#    (of 255) apart, in at most 0.5% of the pixels. This decides whether the
#    GPU renderer draws right on the phone. (Wider than on computers, ADR
#    0061: on the emulator's software Vulkan, SwiftShader, SDL's own Vulkan
#    and OpenGL ES renderers differ by a step in the touch controls' soft
#    edges, and the GPU renderer matches one or the other; a drawing mistake
#    is many steps off.);
#  - the GPU renderer against OpenGL ES: pixel games must be the same, every
#    pixel. Smooth art is only reported: two graphics interfaces filter it
#    with their own texture sampling, and on the emulator SDL's own Vulkan
#    and OpenGL ES renderers differ there too (also reported).
# The phone is held upright for these runs (its display ignores the games'
# wish to turn sideways): turned, SDL's classic Vulkan renderer draws into a
# turned swap chain and reads its picture back still turned.
# Pictures and logs in OUT_DIR (pictures.txt: the comparisons, one a line).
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

upright() { # held upright, whatever the app asks for
  timeout 20 adb shell settings put system accelerometer_rotation 0
  timeout 20 adb shell settings put system user_rotation 0
  timeout 20 adb shell wm fixed-to-user-rotation enabled
}
as_before() {
  timeout 20 adb shell wm fixed-to-user-rotation default > /dev/null 2>&1
  timeout 20 adb shell settings put system accelerometer_rotation 1 > /dev/null 2>&1
}
trap as_before EXIT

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

# compare A B: "The pictures are the same ..." or "The pictures differ: D of P pixels, by up to L of 255 ...".
compare() {
  "$bin/px-headless" --compare-pictures "$out/$1.png" "$out/$2.png" --output "$out/${1}_where.png" \
    > "$out/${1}_vs_$2.txt" 2>&1
  # Which squares of the picture differ, in the job's log (the pictures stay on the runner).
  grep -m1 "^Where (16-pixel" "$out/${1}_vs_$2.txt" | sed "s/^/  $1 and $2: /" >&2 || true
  grep -m1 "The pictures" "$out/${1}_vs_$2.txt"
}
# within SAID MAX_STEP MAX_PER_THOUSAND: whether a comparison is inside an
# allowance (colour steps of 255; differing pixels per thousand).
within() {
  echo "$1" | grep -q "are the same" && return 0
  local differing pixels largest
  read -r differing pixels largest <<< "$(echo "$1" |
    sed -nE 's/.*differ: ([0-9]+) of ([0-9]+) pixels, by up to ([0-9]+) of 255.*/\1 \2 \3/p')"
  [ -n "${largest:-}" ] && [ "$largest" -le "$2" ] && [ $((differing * 1000)) -le $(($3 * pixels)) ]
}
# Are at most $2 pixels different (by any amount)? For ties under a turned camera.
ties() {
  echo "$1" | grep -q "are the same" && return 0
  local differing
  differing=$(echo "$1" | sed -nE 's/.*differ: ([0-9]+) of [0-9]+ pixels.*/\1/p')
  [ -n "$differing" ] && [ "$differing" -le "$2" ]
}

# The normals scene's normal maps were shaded (docs/lighting.md#normal-maps): $3 is where.
said_normals() {
  grep -q "Normal maps: shaded on the $3" "$2" || failed "the normal maps of $1 were not shaded on the $3"
}

# The shadows scene's lighting was drawn: its shadows, and the layers the darkness does not cover.
said_lighting() {
  grep -q "Shadows: drawn" "$2" || failed "no shadows were drawn for $1 (no \"Shadows: drawn\" line)"
  grep -q "Layers the darkness does not cover: drawn" "$2" ||
    failed "the layers the darkness does not cover were not drawn for $1"
}

upright
# The last number: 0 pixel art (exact everywhere), 1 smooth art, 2 pixel art
# with smooth movement (docs/smooth-movement.md#pixel-art: its sprites mix two
# pixels where they meet inside a screen pixel, so judged like smooth art),
# 3 pixel art seen through a turned camera (docs/cameras.md#limits): where a
# screen pixel's middle falls exactly on the edge of a turned picture pixel,
# a renderer may pick either one (SDL's own Vulkan renderer on this phone
# picked the other one in 1 pixel, where ours and OpenGL ES agreed), so up to
# 8 such pixels may differ against SDL's renderer on the same interface, and
# against OpenGL ES it is only reported; 4 pixel art with colours multiplied
# (a layer's tint, lights over darkness: docs/layers.md): each graphics
# interface rounds the multiplication its own way, so against OpenGL ES it
# may be one colour step apart (in any number of pixels; on this phone 67 of
# the layers scene's pixels, where SDL's own Vulkan renderer differs from
# OpenGL ES as ours does). A real drawing mistake is many steps off. The
# materials scene (docs/shaders.md) is judged the same way: its shaders run on
# the graphics chip for our renderer and on the processor for SDL's, and its
# multiply and add blend modes multiply colours. The effects scene
# (docs/screen-effects.md) too: our renderer works its effects out on the
# graphics chip, SDL's renderers on the processor. 5 lights added together
# in light cells (the shadows scene, docs/lighting.md): like 4, but each
# light's colour is rounded on its own before they are added, so where two
# lights meet OpenGL ES may be two steps apart (on this phone 285 of the
# shadows scene's pixels, where SDL's own Vulkan renderer differs from
# OpenGL ES exactly as ours does). The normals scene
# (docs/lighting.md#normal-maps) too: its lights are added the same way, and
# our renderer shades its normal maps on the graphics chip, SDL's on the
# processor. The top-down example has normal maps and lights with shadows
# too (since 0.46.0): judged like those scenes (on this phone 14 pixels two
# steps from OpenGL ES). The fonts scene (docs/text.md#outline-fonts) is
# judged like smooth art (1): its smooth letters are filtered pictures. So is
# the rich text scene (docs/text.md#rich-text).
games=("platformer:examples/platformer:0" "topdown:examples/topdown:5"
  "hd-platformer:testgames/hd-platformer:1" "shooter:testgames/shooter:1"
  "physics-puzzle:testgames/physics-puzzle:1" "isometric:testgames/isometric:1"
  "turning-pixels:tests/data/turning-pixels:2" "camera-views:tests/data/camera-views:3"
  "layers:tests/data/layers:4" "materials:tests/data/materials:4" "effects:tests/data/effects:4"
  "shadows:tests/data/shadows:5" "normals:tests/data/normals:5" "fonts:tests/data/fonts:1"
  "rich-text:tests/data/rich-text:1")
: > "$out/pictures.txt"
nearly=0
wrong=""
for entry in "${games[@]}"; do
  IFS=: read -r name dir smooth <<< "$entry"
  "$bin/px-headless" "$root/$dir" --pack "$out/$name.pxpkg" > /dev/null || failed "could not pack $name"
  timeout 60 adb push "$out/$name.pxpkg" "$phone/$name.pxpkg" > /dev/null || failed "could not put $name on the phone"
  timeout 60 adb push "$root/$dir/tests/full_run.input" "$phone/$name.input" > /dev/null || failed "no route for $name"
  common="--package $name.pxpkg --input-script $name.input --frames 300 --verbose"
  [ "$smooth" = 2 ] && common="$common --movement smooth"
  # The emulator's graphics chip is a program (SwiftShader): shading every
  # light of a whole normal-mapped room takes it over half a second a frame
  # (300 frames: past the time limit). The last frame, the one compared, is
  # shaded as always; the desktop picture checks do the same (docs/lighting.md).
  [ "$name" = normals ] && common="$common --effects-on-last-frame"

  # The GPU renderer first: it says which graphics interface it found.
  play "$name (GPU)" "$out/$name-gpu.log" $common --renderer gpu --screenshot "${name}_gpu.png"
  line=$(grep -m1 "Renderer:" "$out/$name-gpu.log" | sed 's/.*Renderer:/Renderer:/')
  screen=$(grep -m1 "Screen [0-9]*x[0-9]* (safe area" "$out/$name-gpu.log" | sed 's/.*Screen /Screen /')
  echo "$name: $line; $screen"
  # The look it starts in (docs/high-resolution.md): only the HD platformer is smooth.
  look=$(grep -m1 "Look:" "$out/$name-gpu.log" | sed 's/.*Look:/Look:/')
  want=pixel
  [ "$name" = hd-platformer ] && want=smooth
  echo "$look" | grep -q "^Look: $want" || failed "$name did not start in the $want look (${look:-no Look line})"
  # How it moves: smooth only where asked (and where the look says so).
  moves=pixel
  [ "$smooth" = 2 ] || [ "$name" = hd-platformer ] || [ "$name" = shooter ] && moves=smooth
  movement=$(grep -m1 "Movement:" "$out/$name-gpu.log" | sed 's/.*Movement:/Movement:/')
  echo "$movement" | grep -q "^Movement: $moves" ||
    failed "$name did not move the $moves way (${movement:-no Movement line})"
  # The world's zoom on a phone (docs/cameras.md#phones): only the HD platformer asks for one (1.5).
  zoom=1.00
  [ "$name" = hd-platformer ] && zoom=1.50
  cameras=$(grep "Cameras:" "$out/$name-gpu.log" | tail -1 | sed 's/.*Cameras:/Cameras:/')
  echo "$cameras" | grep -q "^Cameras: the world at $zoom" ||
    failed "$name did not show the world at ${zoom}x on the phone (${cameras:-no Cameras line})"
  # Shaders (docs/shaders.md): on the graphics chip with the GPU renderer.
  grep -q "Shaders: worked out on the graphics chip" "$out/$name-gpu.log" ||
    failed "the GPU renderer did not work shaders out on the graphics chip for $name"
  # Screen effects (docs/screen-effects.md#where-effects-run): there too.
  grep -q "Screen effects: worked out on the graphics chip" "$out/$name-gpu.log" ||
    failed "the GPU renderer did not work screen effects out on the graphics chip for $name"
  # Shadows and layers the darkness does not cover (docs/lighting.md#on-phones): drawn by every renderer.
  [ "$name" = shadows ] && said_lighting "$name (GPU)" "$out/$name-gpu.log"
  [ "$name" = normals ] && said_normals "$name (GPU)" "$out/$name-gpu.log" "graphics chip"
  # Outline fonts (docs/text.md#outline-fonts): letters drawn by the engine, at the phone's own pixels.
  if [ "$name" = fonts ] || [ "$name" = hd-platformer ]; then
    grep -q "Outline fonts: letters drawn by the engine" "$out/$name-gpu.log" ||
      failed "the outline fonts of $name were not drawn (no \"Outline fonts:\" line)"
    grep -m1 "Outline fonts:" "$out/$name-gpu.log" | sed 's/.*Outline fonts:/Outline fonts:/'
  fi
  # Fallback fonts (docs/text.md#fallback-fonts): Chinese, Japanese and Korean in an Inter text.
  if [ "$name" = fonts ]; then
    grep -q "Fallback fonts: letters the text's font lacks drawn from" "$out/$name-gpu.log" ||
      failed "the fonts scene's fallback fonts were not used (no \"Fallback fonts:\" line)"
  fi
  # Rich text (docs/text.md#rich-text): colours, bold, slanted, lines and pictures inside texts.
  if [ "$name" = rich-text ] || [ "$name" = topdown ]; then
    grep -q "Rich text: words in colours, bold, slanted" "$out/$name-gpu.log" ||
      failed "the rich text of $name was not drawn (no \"Rich text:\" line)"
    # Text effects (docs/text.md#text-effects): waving, shaking and typing out.
    grep -q "Text effects: letters that wave, shake or type out" "$out/$name-gpu.log" ||
      failed "the text effects of $name were not drawn (no \"Text effects:\" line)"
  fi
  driver=$(echo "$line" | sed -nE 's/^Renderer: GPU \(([a-z0-9]+).*/\1/p')
  [ -n "$driver" ] || failed "the GPU renderer did not draw $name on the phone ($line)"
  read -r sw sh <<< "$(echo "$screen" | sed -nE 's/^Screen ([0-9]+)x([0-9]+).*/\1 \2/p')"
  [ -n "${sh:-}" ] && [ "$sh" -gt "$sw" ] || failed "the phone was not held upright for $name ($screen)"
  timeout 60 adb pull "$phone/${name}_gpu.png" "$out/${name}_gpu.png" > /dev/null || failed "no picture of $name from the GPU renderer"

  # SDL's classic renderer on the same interface, then the one older phones get.
  for classic in "$driver" opengles2; do
    play "$name ($classic)" "$out/$name-$classic.log" $common --renderer classic --render-driver "$classic" \
      --screenshot "${name}_$classic.png"
    grep -q "Renderer: classic ($classic)" "$out/$name-$classic.log" ||
      failed "SDL's classic renderer on $classic did not draw $name ($(grep -m1 "Renderer:" "$out/$name-$classic.log"))"
    grep -q "Screen effects: worked out on the processor" "$out/$name-$classic.log" ||
      failed "the classic renderer did not work screen effects out on the processor for $name"
    [ "$name" = shadows ] && said_lighting "$name ($classic)" "$out/$name-$classic.log"
    [ "$name" = normals ] && said_normals "$name ($classic)" "$out/$name-$classic.log" "processor"
    timeout 60 adb pull "$phone/${name}_$classic.png" "$out/${name}_$classic.png" > /dev/null ||
      failed "no picture of $name from SDL's $classic renderer"
  done

  # Does the GPU renderer draw like SDL's renderer on the same interface?
  said=$(compare "${name}_$driver" "${name}_gpu")
  echo "$name, GPU renderer and SDL's $driver renderer: $said" | tee -a "$out/pictures.txt"
  within "$said" 2 5 || { [ "$smooth" = 3 ] && ties "$said" 8; } || wrong="$wrong $name"
  echo "$said" | grep -q "are the same" || nearly=$((nearly + 1))
  # And like the classic renderer older phones get?
  said=$(compare "${name}_opengles2" "${name}_gpu")
  echo "$name, GPU renderer and SDL's opengles2 renderer: $said" | tee -a "$out/pictures.txt"
  if [ "$smooth" = 4 ] || [ "$smooth" = 5 ]; then
    steps=$((smooth - 3))
    within "$said" $steps 1000 || wrong="$wrong $name(opengles2)"
    said=$(compare "${name}_opengles2" "${name}_$driver")
    echo "$name, SDL's $driver and opengles2 renderers: $said (colours multiplied: at most $steps step(s) from OpenGL ES)" |
      tee -a "$out/pictures.txt"
  elif [ "$smooth" != 0 ]; then
    said=$(compare "${name}_opengles2" "${name}_$driver")
    echo "$name, SDL's $driver and opengles2 renderers: $said (smooth art or movement: reported, not judged)" |
      tee -a "$out/pictures.txt"
  else
    within "$said" 0 0 || wrong="$wrong $name(opengles2)"
  fi
done

timeout 30 adb shell rm -f "$phone/*.png" "$phone/*.pxpkg" "$phone/*.input" > /dev/null 2>&1

[ -z "$wrong" ] || failed "the GPU renderer drew$wrong differently on the phone (pictures in $out)"
if [ "$nearly" -eq 0 ]; then
  echo "PASSED: on the phone, the GPU renderer ($driver) drew both examples, the four test games, the turning pixel-art scene (smooth movement), the camera scene, the layers scene, the shaders scene, the screen effects scene, the shadows scene, the normal maps scene, the fonts scene and the rich text scene exactly like SDL's $driver renderer, every pixel, and the pixel games exactly like the classic renderer older phones get (OpenGL ES; the top-down example's sunlight, the layers scene's tint and light, the shaders scene's blend modes, the effects within 1 colour step, the shadows and the normal maps within 2)"
else
  echo "PASSED: on the phone, the GPU renderer ($driver) drew both examples, the four test games, the turning pixel-art scene (smooth movement), the camera scene, the layers scene, the shaders scene, the screen effects scene, the shadows scene, the normal maps scene, the fonts scene and the rich text scene like SDL's $driver renderer ($nearly within 2 colour steps in at most 0.5% of the pixels), and the pixel games exactly like the classic renderer older phones get (OpenGL ES; the top-down example's sunlight, the layers scene's tint and light, the shaders scene's blend modes, the effects within 1 colour step, the shadows and the normal maps within 2)"
fi
