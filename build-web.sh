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

# A local repository is also accepted. Always build its committed branch.
repository=${MAME_REPOSITORY:-https://github.com/betawise/mame.git}
work=$(mktemp -d "${TMPDIR:-/tmp}/alphasmart-web.XXXXXX")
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
git apply --check "$project/patches/mame-web.patch"
git apply "$project/patches/mame-web.patch"

mkdir -p "$work/site/dist"
if [[ -n ${BETAWISE_APPLETS_ZIP:-} ]]; then
    python3 "$project/pack-applets.py" "$BETAWISE_APPLETS_ZIP" "$work/site/dist"
fi

embuilder build sdl3 sdl3_ttf
emmake make -j"${JOBS:-2}" SUBTARGET=alphasmartweb WEBASSEMBLY=1 \
    BUILDDIR=build/alphasmartweb OPTIMIZE=2 SYMBOLS=0 \
    SOURCES=src/mame/skeleton/alphasneo.cpp,src/mame/skeleton/alphasma3k.cpp

# Publish only explicit build outputs and launcher sources.
cp "$project/web/"{index.html,style.css,launcher.js,manager-import.js,lzx.js,firmware-cache.js} "$work/site/"
cp alphasmartweb.js alphasmartweb.wasm "$work/site/dist/"
if [[ -f alphasmartweb.data ]]; then
    cp alphasmartweb.data "$work/site/dist/"
fi
asset_revision=$(sha256sum "$work/site/style.css" "$work/site/"*.js "$work/site"/dist/* | awk '{print $1}' | sha256sum | cut -c1-16)
sed -i "s/speed-2/$asset_revision/" "$work/site/index.html"

out="$project/site"
mkdir -p "$out/dist"
cp "$work/site/dist/"* "$out/dist/"
cp "$work/site/"*.js "$work/site/index.html" "$work/site/style.css" "$out/"
for file in "$work/site/dist/"*; do
    printf '%s: %s bytes raw, %s bytes gzip -9\n' \
        "$(basename "$file")" "$(wc -c < "$file")" "$(gzip -9c "$file" | wc -c)"
done
