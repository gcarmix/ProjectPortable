#!/bin/sh
# Builds dist/ProjectPortable-macos-universal.zip (Apple silicon and Intel) on a Mac and runs the tests.
# Needs the Xcode command line tools, CMake and Ninja. The first run compiles a static Qt.
set -eu
cd "$(dirname "$0")/.."
MINIMUM=10.15
ARCHS="x86_64;arm64"
packaging/build-macos-qt.sh # on its own first: a pipe would hide its output and its errors
PREFIX=$(packaging/build-macos-qt.sh | tail -n 1)

BUILD=build-macos
"$PREFIX/bin/qt-cmake" -S . -B $BUILD -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_ARCHITECTURES="$ARCHS" -DCMAKE_OSX_DEPLOYMENT_TARGET=$MINIMUM \
    -DCMAKE_CXX_FLAGS=-Werror=unguarded-availability-new # nothing newer than the oldest supported system
cmake --build $BUILD
ctest --test-dir $BUILD --output-on-failure

APP=$BUILD/ProjectPortable.app
BIN=$APP/Contents/MacOS/ProjectPortable
strip "$BIN"
codesign --force --sign - "$APP" # "ad hoc": Apple silicon refuses unsigned programs
codesign --verify --strict "$APP"

# The result must not depend on libraries of this Mac nor on a newer system.
if otool -L "$BIN" | grep '^	' | grep -vE '^	(/usr/lib/|/System/Library/)'; then
    echo "error: the program needs the libraries above" >&2
    exit 1
fi
for arch in x86_64 arm64; do
    found=$(vtool -arch $arch -show-build "$BIN" | awk '$1 == "minos" || $1 == "version" { print $2; exit }')
    case $arch:$found in
        x86_64:$MINIMUM | arm64:11.0) echo "$arch: macOS $found or later" ;; # Apple silicon starts with macOS 11
        *) echo "error: $arch needs macOS $found" >&2; exit 1 ;;
    esac
done

mkdir -p dist
rm -f dist/ProjectPortable-macos-universal.zip
ditto -c -k --keepParent "$APP" dist/ProjectPortable-macos-universal.zip
ls -lh dist/ProjectPortable-macos-universal.zip
