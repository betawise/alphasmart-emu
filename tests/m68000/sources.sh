# Sourced by both audit drivers before any instrumentation.
# Use working files so uncommitted changes can be tested without staging.
copy_checkout() {
    local checkout destination revision state
    checkout=$(realpath "$1")
    destination=$2
    if [[ $(git -C "$checkout" rev-parse --show-toplevel) != "$checkout" ]]; then
        echo "Expected a Git checkout at $checkout" >&2
        return 1
    fi
    revision=$(git -C "$checkout" rev-parse HEAD)
    state=$(git -C "$checkout" status --porcelain --ignore-submodules=all)
    printf 'Local source: %s %s%s\n' "$checkout" "$revision" "${state:+ (modified)}"
    mkdir "$destination"
    # No recursion into gitlinks, no ignored builds and no sharing of inodes.
    git -C "$checkout" ls-files --cached --others --exclude-standard -z |
        rsync -lpt --ignore-missing-args --from0 --files-from=- "$checkout/" "$destination/"
}

unpack() {
    local name=$1 repo=$2 revision=$3 destination=$4
    local archive="$scratch/$name.tgz"
    if [[ -n ${CORE_ARCHIVES:-} ]]; then
        archive="$CORE_ARCHIVES/$name.tgz"
    else
        curl -fsSL "https://codeload.github.com/$repo/tar.gz/$revision" -o "$archive"
    fi
    mkdir -p "$destination"
    tar xzf "$archive" --strip-components=1 -C "$destination"
}

unpack mus kstenerud/Musashi 313ebf1bd9f4d0d93341eb5ce21fd8a119e9dbdd "$scratch/mus"
if [[ ${1:-} == --local ]]; then
    shift
    copy_checkout "${UNICORN_SOURCE:-$PWD/unicorn}" "$scratch/uc"
    copy_checkout "${QEMU_SOURCE:-$PWD/qemu}" "$scratch/qemu"
else
    unpack uc unicorn-engine/unicorn 8317c393ba318e424240c63a6f845f3002e79334 "$scratch/uc"
    unpack qemu qemu/qemu a8576ec53c3204c6335270e7b71270da272bf56a "$scratch/qemu"
fi
projects="$scratch/qemu/subprojects"
for name in keycodemapdb berkeley-softfloat-3 berkeley-testfloat-3; do
    revision=$(sed -n 's/^revision = //p' "$projects/$name.wrap")
    unpack "$name" "qemu/$name" "$revision" "$projects/$name"
    if [[ -d "$projects/packagefiles/$name" ]]; then
        cp -r "$projects/packagefiles/$name/." "$projects/$name/"
    fi
done
