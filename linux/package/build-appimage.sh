#!/bin/bash
# Packs the built Linux game (./linux/build.sh first) as an AppImage in release/.
#
#   linux/package/build-appimage.sh                     Pirates64-<build>-x86_64.AppImage: asks for the player's own
#                                                       Pirates! folder on the first run
#   linux/package/build-appimage.sh --bundle-game DIR   also packs DIR's Assets and custom in: one self-contained
#                                                       file for your own machines. Not for sharing: the game data
#                                                       is Firaxis's and 2K's.
# Needs docker (the build image: for its libraries and tools), curl once (the AppImage runtime), python3 + Pillow.
set -euo pipefail
ROOT="$(dirname "$(dirname "$(dirname "$(readlink -f "$0")")")")"
cd "$ROOT"
RUNTIME_URL="https://github.com/AppImage/type2-runtime/releases/download/continuous/runtime-x86_64"

bundle=
if [ "${1:-}" = --bundle-game ]; then
    bundle="$(readlink -f "$2")"
    [ -f "$bundle/Assets/Pak0.FPK" ] || { echo "no Assets/Pak0.FPK in $bundle" >&2; exit 1; }
fi
[ -x build/linux/pirates64 ] || { echo "build/linux/pirates64 is not built: run linux/build.sh" >&2; exit 1; }

mkdir -p build/appimage release
[ -f build/appimage/runtime-x86_64 ] || curl -fsSL -o build/appimage/runtime-x86_64 "$RUNTIME_URL"

app=build/appimage/AppDir
rm -rf "$app"
mkdir -p "$app/bin" "$app/lib" "$app/share/pirates64" "$app/share/doc/pirates64"

# The program without its debug information (kept beside the AppImage as .debug), and the two libraries it loads.
docker run --rm -u "$(id -u):$(id -g)" -v "$ROOT":"$ROOT" -w "$ROOT" pirates64-linux-build sh -c "
    llvm-objcopy-20 --only-keep-debug build/linux/pirates64 build/appimage/pirates64.debug &&
    llvm-objcopy-20 --strip-debug --add-gnu-debuglink=build/appimage/pirates64.debug build/linux/pirates64 $app/bin/pirates64 &&
    cp -L /opt/deps/lib/libSDL3.so.0 /opt/deps/lib/libdxvk_d3d9.so.0 $app/lib/ &&
    llvm-strip-20 --strip-unneeded $app/lib/*.so.0"

cp -r dist/pirates64_assets "$app/share/pirates64/"
cp dist/KeyMap_WASD.ini "$app/share/pirates64/"
cp dist/README.txt "$app/share/doc/pirates64/pirates64_readme.txt"
cp changelog.txt "$app/share/doc/pirates64/pirates64_changelog.txt"
cp linux/README.md "$app/share/doc/pirates64/linux.md"
cp linux/README-steamdeck.md "$app/share/doc/pirates64/steamdeck.md"
cp linux/THIRD_PARTY_LINUX.txt "$app/share/doc/pirates64/"
cp linux/d3dx/wine/COPYING.LIB "$app/share/doc/pirates64/COPYING.LGPL-2.1.txt"

install -m 755 linux/package/AppRun "$app/AppRun"
cp linux/package/pirates64.desktop "$app/"
python3 -I linux/package/mkicon.py "$app/pirates64.png"
ln -s pirates64.png "$app/.DirIcon"

id="$(sed -n 's/^#define PIRATES_BUILD_ID "\(.*\)"/\1/p' build/linux/generated/build_version.h)"
out="release/Pirates64-$id-x86_64.AppImage"
if [ -n "$bundle" ]; then
    mkdir "$app/game-data"
    cp -r "$bundle/Assets" "$app/game-data/"
    [ -d "$bundle/custom" ] && cp -r "$bundle/custom" "$app/game-data/"
    out="release/Pirates64-$id-with-game-x86_64.AppImage"
fi

rm -f build/appimage/app.squashfs
mksquashfs "$app" build/appimage/app.squashfs -root-owned -noappend -comp zstd -Xcompression-level 15 -b 1M -no-progress >/dev/null
cat build/appimage/runtime-x86_64 build/appimage/app.squashfs > "$out"
chmod +x "$out"
rm build/appimage/app.squashfs
ls -lh "$out"
