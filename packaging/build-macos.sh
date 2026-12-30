#!/bin/sh
# Builds dist/ProjectPortable-macos-universal.zip (Apple silicon and Intel) on a Mac and runs the tests.
# Needs the Xcode command line tools, CMake and Ninja. The first run compiles a static Qt, kept in $PP_MACOS_CACHE.
set -eu
cd "$(dirname "$0")/.."
MINIMUM=10.15
QT=6.4.3 # the last Qt that runs on macOS 10.15: version 6.5 needs macOS 11
QT_SHA256=5087c9e5b0165e7bc3c1a4ab176b35d0cd8f52636aea903fa377bdba00891a60
CACHE=${PP_MACOS_CACHE:-$HOME/Library/Caches/projectportable-build}
PREFIX=$CACHE/qt-$QT
ARCHS="x86_64;arm64"

if [ ! -x "$PREFIX/bin/qt-cmake" ]; then
    NAME=qtbase-everywhere-src-$QT
    mkdir -p "$CACHE"
    WORK=$(mktemp -d "$CACHE/work.XXXXXX") # left behind when the build fails, to look at
    curl -fsSL --retry 3 -o "$WORK/qt.tar.xz" "https://download.qt.io/archive/qt/${QT%.*}/$QT/submodules/$NAME.tar.xz"
    echo "$QT_SHA256  $WORK/qt.tar.xz" | shasum -a 256 -c
    tar xf "$WORK/qt.tar.xz" -C "$WORK"
    mkdir "$WORK/build"
    (
        cd "$WORK/build"
        "$WORK/$NAME/configure" -prefix "$PREFIX" -static -release -nomake examples -nomake tests \
            -no-opengl -no-feature-sql -no-feature-network -no-feature-vulkan -no-openssl -no-dbus -no-icu -no-glib -no-zstd \
            -qt-libpng -qt-libjpeg -qt-zlib -qt-pcre -qt-harfbuzz -qt-freetype -qt-doubleconversion \
            -- -DCMAKE_OSX_ARCHITECTURES="$ARCHS" -DCMAKE_OSX_DEPLOYMENT_TARGET=$MINIMUM
        cmake --build . --parallel
        cmake --install .
    )
    rm -rf "${WORK:?}"
fi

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
