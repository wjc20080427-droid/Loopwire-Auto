#!/bin/zsh -f
# No network access. Only the two explicit runtime options can include binaries.
set -eu
umask 077
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
root=${0:A:h:h}
runtime=''
destination=''
usage() {
    print 'Usage: ./scripts/build.sh [--with-runtime | --runtime-dir DIR] [--output-dir DIR]'
    print 'Default: build the interface without runtime binaries.'
    print -r -- '--with-runtime: use the matching installed Loopwire Auto app.'
    print -r -- '--runtime-dir: use a matching Contents directory with Helpers and Resources.'
}
while (( $# )); do
    case "$1" in
        --with-runtime)
            [[ -z "$runtime" ]] || { usage >&2; exit 2; }
            runtime='/Applications/Loopwire Auto.app/Contents'
            shift ;;
        --runtime-dir)
            [[ -z "$runtime" && $# -ge 2 && -n "$2" ]] || { usage >&2; exit 2; }
            runtime="$2"
            shift 2 ;;
        --output-dir)
            [[ -z "$destination" && $# -ge 2 && -n "$2" ]] || { usage >&2; exit 2; }
            destination="$2"
            shift 2 ;;
        --help) usage; exit 0 ;;
        *) usage >&2; exit 2 ;;
    esac
done

if [[ -n "$runtime" ]]; then
    [[ -d "$runtime" && ! -L "$runtime" ]] || { print -u2 'Missing local runtime directory.'; exit 1; }
    runtime=$(cd -P -- "$runtime" && pwd -P)
fi
if [[ -n "$destination" ]]; then
    [[ ! -L "$destination" && -d "$destination" && -O "$destination" && -w "$destination" ]] ||
        { print -u2 'Select a writable directory owned by your account.'; exit 2; }
    destination=$(cd -P -- "$destination" && pwd -P)
fi
cd "$root"
[[ ! -L launcher && ! -L launcher/Main.mm && -f launcher/Main.mm ]] || exit 1
if [[ -z "$destination" ]]; then
    [[ ! -L build ]] || { print -u2 'Refusing a linked build directory.'; exit 1; }
    mkdir -p build
    destination="$root/build"
fi
app="$destination/Loopwire Auto.app"
if [[ -e "$app" || -L "$app" ]]; then
    print -u2 'Loopwire Auto.app already exists. Select a new output directory.'
    exit 1
fi
if [[ -n "$runtime" && ("$destination" == "$runtime" || "$destination" == "$runtime"/*) ]]; then
    print -u2 'Keep build output outside the runtime input.'
    exit 1
fi
temp=$(/usr/bin/getconf DARWIN_USER_TEMP_DIR)
temp=$(cd -P -- "$temp" && pwd -P)
stage=$(mktemp -d "${temp%/}/loopwire.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT
bundle="$stage/Loopwire Auto.app"
mkdir -p "$bundle/Contents/MacOS"
chmod 755 "$bundle" "$bundle/Contents" "$bundle/Contents/MacOS"
exe="$bundle/Contents/MacOS/LoopwireAuto"
compile() {
    env -i PATH="$PATH" HOME="$stage" TMPDIR="$stage/" CLANG_MODULE_CACHE_PATH="$stage/modules" \
        /usr/bin/clang++ -std=c++17 -arch arm64 -fobjc-arc -mmacosx-version-min=27.2 \
        -O2 -Wall -Wextra -Werror -Wno-unused-parameter "-ffile-prefix-map=$root=." "$@"
}
if [[ -n "$runtime" ]]; then
    compile -Ilauncher/backend scripts/RuntimeKit.mm -framework Foundation -o "$stage/runtime-kit"
    "$stage/runtime-kit" "$runtime" "$bundle/Contents"
    for component in "$bundle/Contents/Helpers/"*; do
        /usr/bin/lipo -verify_arch arm64 "$component"
        /usr/bin/codesign --verify --strict "$component"
    done
fi
resources="$bundle/Contents/Resources"
banner=watch-dogs-banner.jpg
[[ -d assets && ! -L assets && -f "assets/$banner" && ! -L "assets/$banner" ]] ||
    { print -u2 'Missing launcher artwork.'; exit 1; }
mkdir -p "$resources"
chmod 755 "$resources"
cp -X "assets/$banner" "$resources/$banner"
chmod 644 "$resources/$banner"
(
    cd "$resources"
    print -r -- "4b4810953e3c5b84f8dee011aac9b65fcde26220abb60e4b7f8f983d6818b516  $banner" | /usr/bin/shasum -a 256 -c -
)
(
    cd "$root/launcher"
    compile "-ffile-prefix-map=$PWD=." Main.mm -framework AppKit -framework Foundation \
        -framework QuartzCore -framework Metal -framework MetalFX -framework IOKit \
        -framework CoreGraphics -larchive -o "$exe"
)
chmod 755 "$exe"
/usr/bin/lipo -verify_arch arm64 "$exe"
plist="$bundle/Contents/Info.plist"
cp scripts/Info.plist "$plist"
if [[ -z "$runtime" ]]; then
    /usr/bin/plutil -remove CFBundleIconFile "$plist"
    /usr/bin/plutil -replace CFBundleIdentifier -string app.loopwire.auto.source "$plist"
fi
chmod 644 "$plist"
/usr/bin/plutil -lint -s "$plist"
/usr/bin/codesign --force -s - --timestamp=none "$bundle"
chmod 755 "$bundle/Contents/_CodeSignature"
chmod 644 "$bundle/Contents/_CodeSignature/CodeResources"
/usr/bin/codesign --verify --strict --deep "$bundle"
mkdir "$app"
chmod 755 "$app"
mv "$bundle/Contents" "$app/Contents"
/usr/bin/codesign --verify --deep "$app"
if [[ -n "$runtime" ]]; then
    print 'Built Loopwire Auto with the verified runtime. No game images, saves or caches were included.'
else
    print 'Built the launcher UI only. Import and play require matching runtime components.'
fi
print "Output: $app"
