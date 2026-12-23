#!/bin/sh
# Builds the portable single-file executables into dist/ using Docker.
# Usage: packaging/build.sh [linux] [windows]      (default: both)
# The first run compiles a static Qt and takes a while; later runs are quick.
set -eu
cd "$(dirname "$0")/.."
mkdir -p dist
for target in ${*:-linux windows}; do
    case $target in
        linux) file=ProjectPortable-linux-x86_64 ;;
        windows) file=ProjectPortable-windows-x64.exe ;;
        *) echo "unknown target: $target" >&2; exit 1 ;;
    esac
    docker build -t "projectportable-$target" - < "packaging/Dockerfile.$target"
    docker run --rm -v "$PWD:/work:ro" -v "$PWD/dist:/dist" -e OWNER="$(id -u):$(id -g)" "projectportable-$target" sh -ec "
        /opt/qt/bin/qt-cmake -S /work -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPP_TESTS=OFF -DPP_PORTABLE=ON
        cmake --build /build
        for f in /build/ProjectPortable /build/ProjectPortable.exe; do
            [ -f \$f ] || continue
            case $target in linux) strip \$f ;; windows) x86_64-w64-mingw32-strip \$f ;; esac
            cp \$f /dist/$file.new
        done
        chown \$OWNER /dist/$file.new
        mv -f /dist/$file.new /dist/$file" # works even while the old version is running
    ls -lh "dist/$file"
done
