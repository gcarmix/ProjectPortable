#!/bin/sh
# Compiles the static Qt for build-macos.sh, unless it is there already, and prints its folder in the last line.
set -eu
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
    # With a recent Xcode this header finds <memory_resource>, may not use it before macOS 14 and forgets its alternative.
    perl -pi -e 'print "#include <qset.h>\n" if /^#if __has_include\(<memory_resource>\)/' \
        "$WORK/$NAME/src/corelib/tools/qduplicatetracker_p.h"
    # libpng takes a recent SDK for classic Mac OS and wants its <fp.h>: use <math.h> as everywhere else.
    perl -pi -e 's/^#\s*include <fp\.h>/#include <math.h>/' "$WORK/$NAME/src/3rdparty/libpng/pngpriv.h"
    mkdir "$WORK/build"
    (
        cd "$WORK/build"
        "$WORK/$NAME/configure" -prefix "$PREFIX" -static -release -nomake examples -nomake tests \
            -no-opengl -no-feature-sql -no-feature-network -no-feature-vulkan -no-openssl -no-dbus -no-icu -no-glib -no-zstd \
            -qt-libpng -qt-libjpeg -qt-zlib -qt-pcre -qt-harfbuzz -qt-freetype -qt-doubleconversion \
            -- -DCMAKE_OSX_ARCHITECTURES="$ARCHS" -DCMAKE_OSX_DEPLOYMENT_TARGET=$MINIMUM
        cmake --build . --parallel -- -k 0
        cmake --install .
    )
    rm -rf "${WORK:?}"
fi
echo "$PREFIX"
