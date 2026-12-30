#!/bin/zsh -f
# Offline tests using only generated text and ZIP files.
set -eu
umask 077
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
root=${0:A:h:h}
cd "$root"
if (( $# )) || [[ -L build || -L launcher || ! -d launcher/backend ]]; then
    print -u2 'Run ./tests/run.sh in a local checkout.'
    exit 2
fi
mkdir -p build
work=$(mktemp -d "$root/build/.tests.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
env -i PATH="$PATH" HOME="$work" TMPDIR="$work/" CLANG_MODULE_CACHE_PATH="$work/modules" \
    /usr/bin/clang++ -std=c++17 -arch arm64 -mmacosx-version-min=27.2 \
    -O2 -Wall -Wextra -Werror "-ffile-prefix-map=$root=." -Ilauncher/backend \
    tests/ImportTests.cpp -larchive -o "$work/check"
cd "$work"
mkdir -p input/notes
print -r 'hello' > input/title.txt
: > input/empty
/usr/bin/awk 'BEGIN { for (i=0; i<32768; ++i) print "12345678" }' > "input/notes/page 1.txt"
(
    cd input
    for level in 0 6; do
        env -i PATH="$PATH" /usr/bin/zip -X -q "-$level" "../level$level.zip" \
            title.txt empty notes/ "notes/page 1.txt"
    done
)
/usr/bin/head -c 48 level0.zip > incomplete.zip
./check
env -i PATH="$PATH" HOME="$work" TMPDIR="$work/" CLANG_MODULE_CACHE_PATH="$work/modules" \
    /usr/bin/clang++ -std=c++17 -arch arm64 -mmacosx-version-min=27.2 -fobjc-arc \
    -O2 -Wall -Wextra -Werror -Wno-unused-parameter "-ffile-prefix-map=$root=." \
    -I"$root/launcher/backend" "$root/tests/SessionTests.mm" -framework Foundation -o session-check
./session-check
