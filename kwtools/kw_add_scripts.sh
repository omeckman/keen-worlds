#!/bin/sh
# Complete a folder that src/Makefile built: Keen Worlds' own files (voices,
# ship, world folders) and the start and download scripts of its system.
#
#   kwtools/kw_add_scripts.sh FOLDER linux|windows
#
# Windows gets Python and 7-Zip for GetGames.cmd along with it (needs curl,
# unzip and bsdtar), so that players have nothing to install.
set -eu
[ $# = 2 ] || { sed -n '2,8s/^# \{0,1\}//p' "$0"; exit 2; }
repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
package=$repo/kwtools/package
mkdir -p "$1"
out=$(CDPATH= cd -- "$1" && pwd)

mkdir -p "$out/keen6-v1.5" "$out/get-games/kwtools" "$out/get-games/data"
cp "$repo"/data/keen4/*.CK4 "$repo"/data/keen5/*.CK5 "$repo"/data/keen6e14/*.CK6 "$out/"
cp "$repo"/data/keen6e15/*.CK6 "$out/keen6-v1.5/"
cp -r "$repo/data/voice" "$repo/data/megarocket" "$repo/data/mods" "$repo/data/arcade" "$out/"
find "$out/mods" "$out/arcade" -name .keep -delete
cp "$package/MODS.txt" "$out/mods/README.txt"
cp "$package/ARCADE.txt" "$out/arcade/README.txt"
cp "$package/GETGAMES.txt" "$out/README.txt"
cp "$repo/LICENSE" "$out/LICENSE.txt"
cp "$repo"/kwtools/*.py "$out/get-games/kwtools/"
cp -r "$repo/data/keen4" "$repo/data/keen5" "$out/get-games/data/"

if [ "$2" = linux ]; then
	cp "$package/keenworlds.sh" "$package/get-games.sh" "$out/"
	chmod +x "$out/keenworlds.sh" "$out/get-games.sh"
	exit
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
fetch() { # FILE SHA256 ADDRESS
	curl -fsSL --retry 3 -o "$work/$1" "$3"
	echo "$2  $work/$1" | sha256sum -c --quiet
}
fetch python.zip 91d828c2da3a029b41699e918674a0cb379c02cf20dab9c501306885f837402a \
	https://www.python.org/ftp/python/3.13.9/python-3.13.9-embed-amd64.zip
fetch 7zip.exe 9b697f65ecc2d9b0152f5ee96d72dde522a7827690349d9307935dacf40f42ec \
	https://github.com/ip7z/7zip/releases/download/26.06/7z2606-x64.exe
rm -rf "$out/get-games/python" "$out/get-games/7zip"
mkdir "$out/get-games/python" "$out/get-games/7zip"
unzip -q "$work/python.zip" -d "$out/get-games/python"
bsdtar -xf "$work/7zip.exe" -C "$out/get-games/7zip" 7z.exe 7z.dll License.txt
# This Python looks for modules only where its ._pth file says.
printf '..\\kwtools\r\n' >> "$out/get-games/python/python313._pth"
cp "$package/KeenWorlds.cmd" "$package/GetGames.cmd" "$out/"
sed -i 's/\r$//; s/$/\r/' "$out"/*.cmd "$out/README.txt" "$out/LICENSE.txt" "$out/mods/README.txt" "$out/arcade/README.txt"
