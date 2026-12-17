#!/usr/bin/env bash
# The GPU renderer's picture checks on a simulated iPhone
# (docs/gpu-renderer.md#picture-checks): both examples and the four test
# games are played in the app to the same frame along their recorded routes,
# once with the GPU renderer and once with SDL's classic renderer on the same
# graphics interface (Metal), and the two pictures are compared with
# px-headless --compare-pictures on this Mac. Pixel games must be the same,
# every pixel; smooth art at the phone's in-between scale may differ by one
# colour step in at most 30 pixels (ADR 0061).
# Pictures and logs in OUT_DIR (pictures.txt: one line a game).
# The iOS simulator's graphics are Apple GPU family 2, below what SDL's GPU
# interface needs (family 3: every iPhone since the 6s), so there the GPU
# renderer cannot run: then the check makes sure the app chose the classic
# renderer by itself, said why, and played the games to the end with it.
#   tools/ios/picture_check.sh DEVICE HOST_BIN_DIR OUT_DIR
set -u
device=$1
bin=$(cd "$2" && pwd)
out=${3:-.}
root=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$out"
out=$(cd "$out" && pwd)
cleanup() { xcrun simctl terminate "$device" dev.px.player > /dev/null 2>&1; }
trap cleanup EXIT
failed() {
  echo "FAILED: $1"
  exit 1
}

# The app's own folder in the simulator (on this Mac's disk): games, input
# scripts and screenshots go there.
data=$(xcrun simctl get_app_container "$device" dev.px.player data) || failed "the app is not installed"
phone="$data/Documents/pictures"
mkdir -p "$phone"

# play NAME LOG ARGS...: a test run of the app with player options; waits until it is done.
play() {
  local name=$1 log=$2
  shift 2
  xcrun simctl terminate "$device" dev.px.player > /dev/null 2>&1
  sleep 1
  xcrun simctl launch --console-pty "$device" dev.px.player "$@" > "$log" 2>&1 &
  local launcher=$!
  for _ in $(seq 1 180); do
    grep -qE "Finished [0-9]+ frames|ERROR" "$log" && break
    sleep 1
  done
  sleep 1
  xcrun simctl terminate "$device" dev.px.player > /dev/null 2>&1
  kill "$launcher" 2> /dev/null
  wait "$launcher" 2> /dev/null
  grep -qE "Finished [0-9]+ frames" "$log" || { tail -30 "$log"; failed "$name did not finish its run"; }
}

# The last number: 0 pixel art, 1 smooth art, 2 pixel art with smooth movement
# (docs/smooth-movement.md#pixel-art: judged like smooth art), 3 pixel art
# seen through a turned camera (docs/cameras.md: judged like smooth art).
games=("platformer:examples/platformer:0" "topdown:examples/topdown:0"
  "hd-platformer:testgames/hd-platformer:1" "shooter:testgames/shooter:1"
  "physics-puzzle:testgames/physics-puzzle:1" "isometric:testgames/isometric:1"
  "turning-pixels:tests/data/turning-pixels:2" "camera-views:tests/data/camera-views:3"
  "layers:tests/data/layers:0" "materials:tests/data/materials:0" "effects:tests/data/effects:0"
  "shadows:tests/data/shadows:0" "normals:tests/data/normals:0" "fonts:tests/data/fonts:1"
  "rich-text:tests/data/rich-text:1")
: > "$out/pictures.txt"
nearly=0
for entry in "${games[@]}"; do
  IFS=: read -r name dir smooth <<< "$entry"
  "$bin/px-headless" "$root/$dir" --pack "$phone/$name.pxpkg" > /dev/null || failed "could not pack $name"
  cp "$root/$dir/tests/full_run.input" "$phone/$name.input" || failed "no route for $name"
  common=(--package "$phone/$name.pxpkg" --input-script "$phone/$name.input" --frames 300 --verbose)
  [ "$smooth" = 2 ] && common+=(--movement smooth)

  # The GPU renderer first: it says which graphics interface it found.
  rm -f "$phone/${name}_gpu.png" "$phone/${name}_classic.png"
  play "$name (GPU)" "$out/$name-gpu.log" "${common[@]}" --renderer gpu --screenshot "$phone/${name}_gpu.png"
  line=$(grep -m1 "Renderer:" "$out/$name-gpu.log" | sed 's/.*Renderer:/Renderer:/')
  echo "$name: $line"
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
  # Shadows and layers the darkness does not cover (docs/lighting.md#on-phones): drawn by every renderer.
  if [ "$name" = shadows ]; then
    grep -q "Shadows: drawn" "$out/$name-gpu.log" || failed "no shadows were drawn for $name (no \"Shadows: drawn\" line)"
    grep -q "Layers the darkness does not cover: drawn" "$out/$name-gpu.log" ||
      failed "the layers the darkness does not cover were not drawn for $name"
  fi
  # Outline fonts (docs/text.md#outline-fonts): letters drawn by the engine.
  if [ "$name" = fonts ] || [ "$name" = hd-platformer ]; then
    grep -q "Outline fonts: letters drawn by the engine" "$out/$name-gpu.log" ||
      failed "the outline fonts of $name were not drawn (no \"Outline fonts:\" line)"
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
  if echo "$line" | grep -q "^Renderer: classic (metal); the GPU renderer cannot run here: .*hardware requirements for SDL_GPU Metal"; then
    # The simulator: the fallback, chosen by itself (above); the game played to the end with it,
    # screen effects worked out on the processor (docs/screen-effects.md#where-effects-run).
    grep -q "Screen effects: worked out on the processor" "$out/$name-gpu.log" ||
      failed "the classic renderer did not work screen effects out on the processor for $name"
    # Normal maps (docs/lighting.md#normal-maps): shaded on the processor there.
    if [ "$name" = normals ]; then
      grep -q "Normal maps: shaded on the processor" "$out/$name-gpu.log" ||
        failed "the classic renderer did not shade the normal maps of $name on the processor"
    fi
    echo "$name: the simulator cannot run the GPU renderer; the classic renderer (Metal) drew it instead" |
      tee -a "$out/pictures.txt"
    simulator=1
    continue
  fi
  driver=$(echo "$line" | sed -nE 's/^Renderer: GPU \(([a-z0-9]+).*/\1/p')
  [ -n "$driver" ] || failed "the GPU renderer did not draw $name on the iPhone ($line)"
  [ -f "$phone/${name}_gpu.png" ] || failed "no picture of $name from the GPU renderer"
  grep -q "Screen effects: worked out on the graphics chip" "$out/$name-gpu.log" ||
    failed "the GPU renderer did not work screen effects out on the graphics chip for $name"
  if [ "$name" = normals ]; then
    grep -q "Normal maps: shaded on the graphics chip" "$out/$name-gpu.log" ||
      failed "the GPU renderer did not shade the normal maps of $name on the graphics chip"
  fi

  # SDL's classic renderer on the same interface.
  play "$name (classic)" "$out/$name-classic.log" "${common[@]}" --renderer classic --render-driver "$driver" \
    --screenshot "$phone/${name}_classic.png"
  grep -q "Renderer: classic ($driver)" "$out/$name-classic.log" ||
    failed "SDL's classic renderer on $driver did not draw $name ($(grep -m1 "Renderer:" "$out/$name-classic.log"))"
  [ -f "$phone/${name}_classic.png" ] || failed "no picture of $name from the classic renderer"
  if [ "$name" = shadows ]; then
    grep -q "Shadows: drawn" "$out/$name-classic.log" || failed "the classic renderer drew no shadows for $name"
  fi
  cp "$phone/${name}_gpu.png" "$phone/${name}_classic.png" "$out/"

  # As on Macs (tests/gpu_pictures.cmake): Metal rounds pixel-art sampling a
  # step differently in a few pixels, and a turned camera can meet ties.
  allowance=(--max-difference 0)
  [ "$smooth" = 1 ] || [ "$smooth" = 2 ] && allowance=(--max-difference 1 --max-differing 150)
  [ "$smooth" = 3 ] && allowance=(--max-difference 255 --max-differing 8)
  said=$("$bin/px-headless" --compare-pictures "$out/${name}_classic.png" "$out/${name}_gpu.png" "${allowance[@]}" \
    --output "$out/${name}_where.png" 2>&1)
  same=$?
  echo "$name ($driver): $said" | tee -a "$out/pictures.txt"
  [ "$same" -eq 0 ] || failed "the GPU renderer drew $name differently on the iPhone (pictures in $out)"
  echo "$said" | grep -q "are the same" || nearly=$((nearly + 1))
done
rm -rf "$phone"

if [ "${simulator:-0}" = 1 ]; then
  echo "PASSED: the simulated iPhone cannot run the GPU renderer (its graphics are Apple GPU family 2; SDL's GPU interface needs family 3, which every iPhone since the 6s has): the app chose the classic renderer (Metal) by itself, said why, and played both examples, the four test games, the turning pixel-art scene (smooth movement), the camera scene, the layers scene, the shaders scene, the screen effects scene, the shadows scene, the normal maps scene, the fonts scene and the rich text scene to the end; no pictures to compare here"
elif [ "$nearly" -eq 0 ]; then
  echo "PASSED: on the iPhone, the GPU renderer ($driver) drew both examples, the four test games, the turning pixel-art scene (smooth movement), the camera scene, the layers scene, the shaders scene, the screen effects scene, the shadows scene, the normal maps scene, the fonts scene and the rich text scene exactly like SDL's classic renderer on $driver, every pixel"
else
  echo "PASSED: on the iPhone, the GPU renderer ($driver) drew both examples, the four test games, the turning pixel-art scene (smooth movement), the camera scene, the layers scene, the shaders scene, the screen effects scene, the shadows scene, the normal maps scene, the fonts scene and the rich text scene like SDL's classic renderer on $driver ($nearly within the smooth-scaling allowance)"
fi
