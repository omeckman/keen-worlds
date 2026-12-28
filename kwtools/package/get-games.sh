#!/bin/sh
# Download the free games and put them into this folder. Nothing that is
# already here is overwritten, so this can be started again at any time.
cd "$(dirname "$(readlink -f "$0")")" || exit 1
exec python3 get-games/kwtools/kw_fetch_games.py . --cache get-games/downloads "$@"
