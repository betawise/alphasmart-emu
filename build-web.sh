#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
project=$PWD
command -v emcmake >/dev/null || { echo 'Activate Emscripten 6.0.13 first.' >&2; exit 1; }
revision=a029fe02f748ada12db04375f336a6c195825e0f
build="$project/native/build/web"
mkdir -p "$build"
if [[ -n ${MOIRA_SOURCE:-} ]]; then
    core=$(realpath "$MOIRA_SOURCE")
else
    source="$build/moira-source"
    if [[ ! -d "$source/.git" ]]; then
        git init -q "$source"
        git -C "$source" remote add origin https://github.com/dirkwhoffmann/Moira.git
        git -C "$source" sparse-checkout set --no-cone /Moira/ /LICENSE
    fi
    git -C "$source" fetch --depth=1 --filter=blob:none origin "$revision"
    git -C "$source" checkout --detach "$revision"
    core="$source/Moira"
fi
emcmake cmake -S native -B "$build" -DMOIRA_SOURCE="$core" \
    -DALPHA_DESKTOP=OFF -DALPHA_LUA=OFF -DALPHA_TCP=OFF \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG"
cmake --build "$build" --target alphasmartweb --parallel "${JOBS:-1}"
mkdir -p site/dist
cp web/{index.html,style.css,launcher.js,manager-import.js,lzx.js,firmware-cache.js,browser-runtime.js,models.js} site/
cp "$build"/alphasmartweb.{js,wasm} site/dist/
cp "$build"/{LICENSE-GPL-3.0,LICENSE-Moira,LICENSING.md} site/
if [[ -z ${BETAWISE_APPLETS_ZIP:-} ]]; then
    download=$(mktemp "$build/applets-XXXXXX.zip")
    trap 'rm -f -- "$download"' EXIT
    curl --fail --location --retry 2 --output "$download" \
        https://github.com/betawise/betawise/releases/download/v0.3/betawise-applets-0.3.zip
    BETAWISE_APPLETS_ZIP=$download
fi
python3 pack-applets.py "$BETAWISE_APPLETS_ZIP" site/dist
asset_revision=$(sha256sum site/style.css site/*.js site/dist/alphasmartweb.* | sha256sum | cut -c1-16)
sed -i "s/speed-2/$asset_revision/g" site/index.html
source_revision=$(git rev-parse HEAD)
sed -i "s|/alphasmart-emu/tree/HEAD|/alphasmart-emu/tree/$source_revision|" site/index.html
for file in "$build"/alphasmartweb.{js,wasm}; do
    printf '%s: %s bytes raw, %s bytes gzip -9\n' \
        "$(basename "$file")" "$(wc -c < "$file")" "$(gzip -9c "$file" | wc -c)"
done
