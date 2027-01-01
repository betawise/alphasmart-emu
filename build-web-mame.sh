#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"
project=$PWD
if [[ -z ${EMSDK:-} ]] || ! command -v emmake >/dev/null || ! command -v emcc >/dev/null; then
    echo 'Activate Emscripten 6.0.2 or later with emsdk_env.sh first.' >&2
    exit 1
fi

if [[ -n ${BETAWISE_APPLETS_ZIP:-} ]]; then
    BETAWISE_APPLETS_ZIP=$(realpath "$BETAWISE_APPLETS_ZIP")
fi

# Historical comparison build. Always build its committed branch.
repository=${MAME_REPOSITORY:-https://github.com/betawise/mame.git}
mkdir -p "$project/native/build"
work=$(mktemp -d "$project/native/build/mame-web.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
git clone --depth=1 --branch alphasmart --single-branch --no-tags --no-local "$repository" "$work/mame"
cd "$work/mame"
revision=$(git rev-parse HEAD)
if [[ -n ${MAME_EXPECTED_SHA:-} && "$revision" != "$MAME_EXPECTED_SHA" ]]; then
    printf 'The alphasmart branch moved from %s to %s. Rerun the build.\n' \
        "$MAME_EXPECTED_SHA" "$revision" >&2
    exit 1
fi
printf 'MAME alphasmart revision: %s\n' "$revision"
# The frozen browser patch predates the Neo machine renaming.
sed 's/INPUT_PORTS_START( asneo )/INPUT_PORTS_START( asmaneo2 )/' \
    "$project/patches/mame-web.patch" > "$work/browser.patch"
git apply --check "$work/browser.patch"
git apply "$work/browser.patch"

mkdir -p "$work/site/dist"
if [[ -n ${BETAWISE_APPLETS_ZIP:-} ]]; then
    python3 "$project/pack-applets.py" "$BETAWISE_APPLETS_ZIP" "$work/site/dist"
    mv "$work/site/dist/Neo2.os3kbundle" "$work/site/dist/asneo.os3kbundle"
    mv "$work/site/dist/3000.os3kbundle" "$work/site/dist/asma3k.os3kbundle"
fi

embuilder build sdl3 sdl3_ttf
emmake make -j"${JOBS:-2}" SUBTARGET=alphasmartweb WEBASSEMBLY=1 \
    BUILDDIR=build/alphasmartweb OPTIMIZE=2 SYMBOLS=0 \
    SOURCES=src/mame/skeleton/alphasneo.cpp,src/mame/skeleton/alphasma3k.cpp

# Publish only explicit build outputs and launcher sources.
for name in index.html style.css launcher.js manager-import.js lzx.js firmware-cache.js; do
    git -C "$project" show "a6e4395:web/$name" > "$work/site/$name"
done
# Use the current MAME machine name without changing the Moira launcher.
sed -i 's/\basneo\b/asmaneo2/g' "$work/site/launcher.js" "$work/site/index.html"
sed -i 's/asma3k: \["nvram", "flash"\]/asma3k: ["nvram", "flash_micron"]/' \
    "$work/site/launcher.js"
if [[ -f "$work/site/dist/asneo.os3kbundle" ]]; then
    mv "$work/site/dist/asneo.os3kbundle" "$work/site/dist/asmaneo2.os3kbundle"
fi
cp alphasmartweb.js alphasmartweb.wasm "$work/site/dist/"
if [[ -f alphasmartweb.data ]]; then
    cp alphasmartweb.data "$work/site/dist/"
fi
asset_revision=$(sha256sum "$work/site/style.css" "$work/site/"*.js "$work/site"/dist/* | awk '{print $1}' | sha256sum | cut -c1-16)
sed -i "s/speed-2/$asset_revision/" "$work/site/index.html"

out="$project/native/build/mame-comparison-site"
mkdir -p "$out/dist"
cp "$work/site/dist/"* "$out/dist/"
cp "$work/site/"*.js "$work/site/index.html" "$work/site/style.css" "$out/"
for file in "$work/site/dist/"*; do
    printf '%s: %s bytes raw, %s bytes gzip -9\n' \
        "$(basename "$file")" "$(wc -c < "$file")" "$(gzip -9c "$file" | wc -c)"
done
