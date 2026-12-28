#!/bin/sh
# Without an audio device Keen 1-3 must run silently instead of refusing to
# start, and must not save that as the player's sound setting.
# Usage: test-native-arcade-silent.sh PLAY_FOLDER (with arcade/keen1..3 installed)
set -eu
play=$(realpath "${1:-$(dirname "$0")/../../play}")
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
sh kwtools/kw_arcade_build.sh "$work/keen-vorticons" > "$work/build.log" 2>&1 || { tail -30 "$work/build.log"; exit 1; }
for n in 1 2 3; do
 mkdir "$work/keen$n"
 status=0
 # still running after 4 seconds (124) is what is wanted
 SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=no-such-device timeout -k 2s 4s "$work/keen-vorticons" \
  "$play/arcade/keen$n" "$work/keen$n" "-startkeen$n" -fullscreen=false > "$work/keen$n.log" 2>&1 || status=$?
 if [ $status -ne 124 ]; then cat "$work/keen$n.log"; exit 1; fi
 grep -q 'playing without sound' "$work/keen$n.log"
 ! grep -rqi 'disablesndsystem *= *true' "$work/keen$n"
 echo "PASS: Keen $n runs without an audio device"
done
