# Chocolate Keen native arcade runtime

Source: https://github.com/jamesfmackenzie/chocolatekeen
Commit: `5a7665e80b19d7f0dedbc3806bfc20f0925ae38f`
License: GPL-2.0 (see COPYING; individual files retain their notices).
Authors: NY00123, QuantumG, Lemm, James Mackenzie and contributors.

Only engine source and resources are vendored. No original game data is included.
The DOS executables are read as data for the native engine, never executed.

Local integration changes:
- app/chocolate-keen.c accepts explicit game-data and per-game save directories.
- platform/input_stub.c resolves those directories and case-insensitive data names.
- The build includes string.h for strict C99 compilers.
- The build uses SDL2 software rendering and all three episodes.
- Arcade exit goes straight back to the cabin without the DOS order/info
  screen. The native player's graphics fade out before shutdown.
- Without an audio device the games run silently instead of refusing to start.
- Smooth motion (`render/smooth.c`, setting `smoothmotion`, on by default). The
  games draw about 24 pictures a second; in between, the camera and everything
  that moves are shown on their way from one picture to the next, one game
  picture late. The simulation is not touched. Each list is first redrawn at
  the original positions and compared with the game's page: where they differ
  (menus, texts, the title) the page is shown as it is. The idea follows
  [Megarocket](https://github.com/CrossplayGaming/megarocket) by CrossplayGaming
  (GPL v2 or later). `KEEN_SMOOTH_STATS=1` prints what it did at the end;
  `tests/test-native-arcade-smooth.sh` checks it in all three games.

Keen Worlds launches the native companion with an argument vector (screen mode
and smooth motion follow its own settings), suspends
its own simulation, and restores the cabin when the child exits. The runtime
has no access to Keen Worlds' game state or world completion records.
