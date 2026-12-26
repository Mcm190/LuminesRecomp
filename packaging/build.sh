#!/usr/bin/env bash
# SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
# SPDX-License-Identifier: GPL-2.0-or-later
# Builds the downloads into dist/:
#   packaging/build.sh linux     LuminesRecomp-<version>-x86_64.AppImage (in a container with an old
#                                glibc, so that it starts on older systems too; needs podman or docker)
#   packaging/build.sh windows   LuminesRecomp-<version>-windows.exe, one file, cross-built on Linux
#                                (needs CMake, Ninja, Python 3, glslang, nasm and pkg-config)
set -euo pipefail
cd -- "$(dirname -- "$0")/.."
version=$(head -1 VERSION)
mkdir -p dist out
packaging/sources.sh
case ${1:-} in
windows)
    packaging/deps.sh windows
    export PATH=$PWD/out/deps/llvm-mingw/bin:$PATH
    export PKG_CONFIG_LIBDIR=$PWD/out/deps/windows/lib/pkgconfig PKG_CONFIG_PATH=
    [[ -f out/windows/build.ninja ]] || cmake -S gpu -B out/windows -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
        -DBB_LTO="${BB_LTO:-OFF}" -DCMAKE_TOOLCHAIN_FILE="$PWD/packaging/windows.cmake" \
        -DVulkan_LIBRARY="$PWD/out/deps/windows/lib/libvulkan-1.a" \
        -DVulkan_INCLUDE_DIR="$PWD/out/deps/windows/include"
    ninja -C out/windows lumines
    file=dist/LuminesRecomp-$version-windows.exe
    llvm-strip -o "$file" out/windows/LuminesRecomp.exe
    # Nothing but Windows' own libraries may be missing from it.
    missing=$(llvm-objdump -p "$file" | sed -n 's/^ *DLL Name: //p' | grep -iE '^lib|zlib|avcodec|SDL|fmt' || true)
    [[ -z $missing ]] || { echo "The program needs $missing" >&2; exit 1; }
    ;;
*)
    sed -n '4,9s/^# \{0,1\}//p' "$0"; exit 2 ;;
esac
ls -lh "$file"
