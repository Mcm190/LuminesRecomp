#!/usr/bin/env bash
# SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
# SPDX-License-Identifier: GPL-2.0-or-later
# The libraries the downloads are built with, from their own releases (checked by SHA-256), static,
# into out/deps/<target>. packaging/build.sh calls it; once built it does nothing.
#   packaging/deps.sh linux|windows
set -euo pipefail
cd -- "$(dirname -- "$0")/.."
target=$1
root=$PWD
prefix=$root/out/deps/$target
downloads=$root/out/deps/downloads
work=$root/out/deps/build-$target
jobs=$(nproc)
stamp=$prefix/$(sha256sum packaging/deps.sh | cut -c1-16)
[[ -f $stamp ]] && exit 0
rm -rf "$prefix" "$work"
mkdir -p "$prefix" "$work" "$downloads"

# fetch NAME SHA256 URL: the archive unpacked in $work/NAME
fetch() {
    local file=$downloads/$1-${3##*/}
    [[ -f $file ]] && echo "$2  $file" | sha256sum -c --quiet 2>/dev/null ||
        curl -fL --retry 5 -sS -o "$file" "$3"
    echo "$2  $file" | sha256sum -c --quiet
    mkdir -p "$work/$1"
    tar xf "$file" -C "$work/$1" --strip-components=1
    # Its license, for the downloads.
    local text
    for text in "$work/$1"/{LICENSE,COPYING,COPYRIGHT,LICENCE}*; do
        if [[ -f $text ]]; then mkdir -p "$prefix/licenses/$1"; cp "$text" "$prefix/licenses/$1/"; fi
    done
}
# build NAME[/FOLDER] [cmake options]: configured, built and installed into the prefix
build() {
    local source=$work/$1 name=${1%%/*}; shift
    cmake -S "$source" -B "$work/$name-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_PREFIX_PATH="$prefix" \
        -DBUILD_SHARED_LIBS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON "${toolchain[@]}" "$@" > "$work/$name.log" 2>&1 &&
        ninja -C "$work/$name-build" install >> "$work/$name.log" 2>&1 || { tail -40 "$work/$name.log"; exit 1; }
    echo "  $name"
}
toolchain=()
echo "Libraries for $target:"
if [[ $target == windows ]]; then
    toolchain=(-DCMAKE_TOOLCHAIN_FILE="$root/packaging/windows.cmake")
    if [[ ! -x $root/out/deps/llvm-mingw/bin/x86_64-w64-mingw32-clang ]]; then
        fetch llvm-mingw 7f4e94c4c3a22644d55d161c15c3c0cb4aae2373a83af87e460bb8c0af7058be \
            https://github.com/mstorsjo/llvm-mingw/releases/download/20261215/llvm-mingw-20261215-ucrt-ubuntu-22.04-x86_64.tar.xz
        rm -rf "$root/out/deps/llvm-mingw"; mv "$work/llvm-mingw" "$root/out/deps/llvm-mingw"
    fi
    export PATH=$root/out/deps/llvm-mingw/bin:$PATH
fi

fetch sdl3 60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427 \
    https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz
build sdl3 -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST_LIBRARY=OFF -DSDL_EXAMPLES=OFF -DSDL_TESTS=OFF
fetch fmt 449374d74f31b67796dece454d59b93e6f1538efcce0e9ac78000c98142c139e https://github.com/fmtlib/fmt/archive/refs/tags/12.2.1.tar.gz
build fmt -DFMT_TEST=OFF -DFMT_DOC=OFF
fetch xxhash 5738270935e7c3d38a79b3adf7c9692566ce7895a25f67de43ad52ab504acd32 https://github.com/Cyan4973/xxHash/archive/refs/tags/v0.8.4.tar.gz
build xxhash/build/cmake -DXXHASH_BUILD_XXHSUM=OFF
fetch vulkan-headers 4a078be12bef21cfebc09d878b77a63cff9d68f899254a0b00d0e37ef73e7f7e https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/vulkan-sdk-1.4.363.0.tar.gz
build vulkan-headers
fetch vma c5f3db848fca9cb9726b41f256cc3007773321fa92a86d1e0902e66474e8a9e3 https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator/archive/refs/tags/v3.5.0.tar.gz
build vma -DVMA_BUILD_SAMPLES=OFF -DVMA_BUILD_DOCUMENTATION=OFF
fetch robin-map 0e3f53a377fdcdc5f9fed7a4c0d4f99e82bbb64175233bd13427fef9a771f4a1 https://github.com/Tessil/robin-map/archive/refs/tags/v1.4.1.tar.gz
build robin-map
fetch magic_enum b403d3dad4ef542fdc3024fa37d3a6cedb4ad33c72e31b6d9bab89dcaf69edf7 https://github.com/Neargye/magic_enum/archive/refs/tags/v0.9.7.tar.gz
build magic_enum -DMAGIC_ENUM_OPT_BUILD_EXAMPLES=OFF -DMAGIC_ENUM_OPT_BUILD_TESTS=OFF
fetch xbyak 5afccb2961576cd42c3d1e5370cb566838ee80140d3d43bdec0e31dcbd6510a9 https://github.com/herumi/xbyak/archive/refs/tags/v7.24.2.tar.gz
build xbyak
# Boost: only headers (containers, intervals).
fetch boost cf649f7bb8113fcafbe5741727e70b39101c231247d20155a180de6c8f4ddb1d \
    https://github.com/boostorg/boost/releases/download/boost-1.93.0/boost-1.93.0-b2-nodocs.tar.gz
mkdir -p "$prefix/lib/cmake/Boost"
if [[ -d $work/boost/boost ]]; then cp -r "$work/boost/boost" "$prefix/include/"
else for d in "$work"/boost/libs/*/include "$work"/boost/libs/*/*/include; do cp -r "$d/." "$prefix/include/"; done; fi
cat > "$prefix/lib/cmake/Boost/BoostConfig.cmake" <<'C'
set(Boost_FOUND TRUE)
if (NOT TARGET Boost::headers)
    add_library(Boost::headers INTERFACE IMPORTED)
    target_include_directories(Boost::headers INTERFACE "${CMAKE_CURRENT_LIST_DIR}/../../../include")
endif()
C
echo '  boost (headers)'
fetch miniz 98468f8924934b723276680f85238b6c78bf1f8b49b4459cc9b7214a20e2e9fb https://github.com/richgel999/miniz/archive/refs/tags/3.1.2.tar.gz
build miniz -DBUILD_EXAMPLES=OFF -DBUILD_TESTS=OFF
if [[ $target == linux ]]; then
    # The system of the container has an old one.
    fetch glslang 68b6beb0d4575fdac61b0530a46a427993543124f751fd08954048b4bf6ec04e https://github.com/KhronosGroup/glslang/archive/refs/tags/16.7.0.tar.gz
    # Its optimizer (the commits known_good.json of this version names).
    fetch spirv-tools a8dc95612d2d8f75b3b5a71030043f3bfb72e5038c446d6ca49a997b50482521 https://github.com/KhronosGroup/SPIRV-Tools/archive/bae21b0eccf2959ae63addd37723403a30eb1070.tar.gz
    fetch spirv-headers 392a1bdee677e72186fa1bebca50231bc66a3c266ea3288a8aec5f2ff61e0074 https://github.com/KhronosGroup/SPIRV-Headers/archive/fb1379425b16e58dcbdda7be0f8604a7f5cdce78.tar.gz
    mv "$work/spirv-headers" "$work/spirv-tools/external/spirv-headers"
    mv "$work/spirv-tools" "$work/glslang/External/spirv-tools"
    build glslang -DENABLE_OPT=ON -DGLSLANG_TESTS=OFF -DSPIRV_SKIP_TESTS=ON -DSPIRV_WERROR=OFF
else
    # Windows' own Vulkan loader comes with the graphics driver: only what the linker needs of it.
    fetch vulkan-loader 941eff558fc74f248745fb7df367640cf89a8457f216dae498a74ae14b6ba6f7 https://github.com/KhronosGroup/Vulkan-Loader/archive/refs/tags/vulkan-sdk-1.4.363.0.tar.gz
    llvm-dlltool -m i386:x86-64 -d "$work/vulkan-loader/loader/vulkan-1.def" -D vulkan-1.dll -l "$prefix/lib/libvulkan-1.a"
    echo '  vulkan-1 (import library)'
fi

# FFmpeg: only what the game's movies need (H.264 and AAC in MP4).
fetch ffmpeg ca9648b3add91f598ae8fecdddc18d8e58adc210efff22fd14a3ed39664aa7da https://ffmpeg.org/releases/ffmpeg-9.0.3.tar.xz
cross=()
[[ $target == windows ]] && cross=(--enable-cross-compile --target-os=mingw32 --arch=x86_64
    --cross-prefix=x86_64-w64-mingw32- --cc=x86_64-w64-mingw32-clang --cxx=x86_64-w64-mingw32-clang++
    --enable-w32threads --disable-pthreads --pkg-config=false)
(cd "$work/ffmpeg" && ./configure --prefix="$prefix" --enable-static --disable-shared --enable-pic \
    --disable-programs --disable-doc --disable-autodetect --disable-everything --disable-avdevice \
    --disable-avfilter --disable-network --enable-swscale --enable-swresample \
    --enable-demuxer=mov,h264,aac --enable-decoder=h264,hevc,aac --enable-parser=h264,hevc,aac \
    --enable-bsf=h264_mp4toannexb,hevc_mp4toannexb,aac_adtstoasc --enable-protocol=file \
    "${cross[@]}" > ../ffmpeg.log 2>&1 && make -j"$jobs" >> ../ffmpeg.log 2>&1 && make install >> ../ffmpeg.log 2>&1) ||
    { tail -40 "$work/ffmpeg.log"; exit 1; }
echo '  ffmpeg'
rm -rf "$work"
touch "$stamp"
