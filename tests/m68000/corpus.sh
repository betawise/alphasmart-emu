# Both drivers start in the workspace root. Export the pinned tree so
# edits or branch changes in the local checkout cannot change the oracle.
prepare_corpus() {
    local destination=$1
    local revision=64b253116a3de04aaac4346c43680960dc9b67e5
    local checkout=${SST_SOURCE:-$PWD/SingleStepTests/m68000}
    local archive="$scratch/sst.tgz"

    mkdir -p "$destination"
    if [[ -n ${CORE_ARCHIVES:-} ]]; then
        archive="$CORE_ARCHIVES/sst.tgz"
    elif [[ -n ${SST_SOURCE:-} || -e $checkout/.git ]]; then
        git -C "$checkout" archive "$revision" | tar xf - -C "$destination"
        return
    else
        curl -fsSL "https://codeload.github.com/SingleStepTests/m68000/tar.gz/$revision" \
            -o "$archive"
    fi
    tar xzf "$archive" --strip-components=1 -C "$destination"
}
