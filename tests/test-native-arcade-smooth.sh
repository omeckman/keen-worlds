#!/bin/sh
# Keen 1-3's smooth motion must redraw every level picture exactly as the game
# drew it (otherwise it steps aside), show pictures in between, and do nothing
# when it is off. Plays random input through the engine's demo mode.
# Usage: test-native-arcade-smooth.sh PLAY_FOLDER (with arcade/keen1..3 installed)
set -eu
play=$(realpath "${1:-$(dirname "$0")/../../play}")
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
sh kwtools/kw_arcade_build.sh "$work/keen-vorticons" > "$work/build.log" 2>&1 || { tail -30 "$work/build.log"; exit 1; }
python3 - "$work" <<'PY'
import random, sys
from pathlib import Path
for episode in (1, 2, 3):
 for motion in ('true', 'false'):
  saves = Path(sys.argv[1]) / f'keen{episode}-{motion}'
  saves.mkdir()
  for demo, level in enumerate(range(1, 9)):  # more than fit in, so that the title does not return
   rng = random.Random(100 * episode + level)
   actions = [level]  # then one byte a picture: direction << 2 | pogo << 1 | jump
   while len(actions) < 100:
    direction = rng.choices((2, 6, 8), (6, 2, 1))[0]
    buttons = rng.choices((0, 1, 2, 3), (4, 5, 1, 1))[0]
    actions += [direction << 2 | buttons] * (1 if buttons & 2 else rng.randint(3, 12))
   (saves / f'DEMO{demo}.CK{episode}').write_bytes(bytes(actions[:100]))
PY
for n in 1 2 3; do
 for motion in true false; do
  SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy KEEN_SMOOTH_STATS=1 timeout -k 2s 27s "$work/keen-vorticons" \
   "$play/arcade/keen$n" "$work/keen$n-$motion" "-startkeen$n" -fullscreen=false -compat_demomode=true \
   "-smoothmotion=$motion" > "$work/keen$n-$motion.log" 2>&1 &
 done
done
wait
python3 - "$work" <<'PY'
import re, sys
from pathlib import Path
def stats(episode, motion):
 log = (Path(sys.argv[1]) / f'keen{episode}-{motion}.log').read_text(errors='replace')
 found = re.search(r'Smooth motion: (\d+) game pictures, (\d+) as the original, (\d+) moving; (\d+) shown, (\d+) in between', log)
 assert found, log
 return map(int, found.groups())
INTRO = 296  # the logo and the title picture are not redrawn, but shown as they are
for episode in (1, 2, 3):
 pictures, same, moving, shown, between = stats(episode, 'true')
 print(f'Keen {episode}: {pictures} game pictures, {same} the same, {moving} moving, {between} in between')
 assert pictures > INTRO + 200, 'the demos did not run'
 assert pictures - same <= INTRO, 'level pictures differ from the game'
 assert moving > 100 and between > moving, 'no smooth motion'
 off = list(stats(episode, 'false'))
 assert abs(off[0] - pictures) <= 3 + pictures // 50, f'the game runs at another pace: {off[0]} pictures without smooth motion'
 assert not any(off[1:]), 'smooth motion runs although it is off'
print('PASS: Keen 1-3 smooth motion matches the game, keeps its pace and can be turned off')
PY
