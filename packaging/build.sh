#!/usr/bin/env bash
# SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
# SPDX-License-Identifier: GPL-2.0-or-later
# Builds the downloads into dist/:
#   packaging/build.sh linux     LuminesRecomp-<version>-x86_64.AppImage (in a container with an old
#                                glibc, so that it starts on older systems too; needs podman or docker)
#   packaging/build.sh windows   LuminesRecomp-<version>-windows-x64.zip, the program and its setup file
#                                for RecompLauncher, cross-built on Linux (needs CMake, Ninja, Python 3,
#                                glslang, nasm, pkg-config and zip)
set -euo pipefail
cd -- "$(dirname -- "$0")/.."
version=$(head -1 VERSION)
mkdir -p dist out
packaging/sources.sh
# licenses TARGET: the texts of everything linked into the download, in one file
licenses() {
    local file=dist/THIRD-PARTY-LICENSES.txt text
    { cat NOTICE; echo; echo "The libraries in the downloads, with their licenses (sources: packaging/deps.sh):"
      for text in out/deps/"$1"/licenses/*/* gpu/third_party/*/LICENSE* gpu/third_party/fonts/LICENSE* third_party/*/LICENSE*; do
          [[ -f $text ]] || continue
          printf '\n\n======== %s ========\n\n' "$(sed 's#^out/deps/[a-z]*/licenses/##; s#^gpu/third_party/##; s#^third_party/##' <<< "$text")"
          cat "$text"
      done; } > "$file"
}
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
    file=dist/LuminesRecomp-$version-windows-x64.zip
    app=out/windows/package
    rm -rf $app
    mkdir -p $app
    llvm-strip -o $app/LuminesRecomp.exe out/windows/LuminesRecomp.exe
    licenses windows
    cp recomplauncher.json LICENSE NOTICE dist/THIRD-PARTY-LICENSES.txt $app/
    # Nothing but Windows' own libraries may be missing from it.
    missing=$(llvm-objdump -p $app/LuminesRecomp.exe | sed -n 's/^ *DLL Name: //p' | grep -iE '^lib|zlib|avcodec|SDL|fmt' || true)
    [[ -z $missing ]] || { echo "The program needs $missing" >&2; exit 1; }
    rm -f "$file"
    (cd $app && zip -q -9 -r "$OLDPWD/$file" .)
    ;;
linux)
    if [[ -z ${LM_IN_CONTAINER:-} ]]; then
        # AlmaLinux 8 (glibc 2.28) with GCC 14.
        image=quay.io/pypa/manylinux_2_28_x86_64@sha256:277f0f39fe27975b3e40beaab66f459089f574bd0429b84baa319052a9fada8a
        engine=$(command -v podman || command -v docker)
        exec "$engine" run --rm --security-opt label=disable -v "$PWD:/work" -w /work -e LM_IN_CONTAINER=1 -e LM_KEEP="${LM_KEEP:-1}" -e LM_CHECK="${LM_CHECK:-}" \
            -e BB_LTO="${BB_LTO:-OFF}" "$image" packaging/build.sh linux
    fi
    dnf -q -y install --enablerepo=powertools epel-release > /dev/null
    dnf -q -y install --enablerepo=powertools libX11-devel libXext-devel libXrandr-devel libXcursor-devel \
        libXfixes-devel libXi-devel libXScrnSaver-devel libXtst-devel wayland-devel libxkbcommon-devel \
        alsa-lib-devel pulseaudio-libs-devel dbus-devel systemd-devel mesa-libEGL-devel mesa-libGLES-devel \
        libdrm-devel mesa-libgbm-devel vulkan-loader-devel nasm squashfs-tools ninja-build git perl-core > /dev/null
    git config --global --add safe.directory '*'
    packaging/deps.sh linux
    export PATH=$PWD/out/deps/linux/bin:$PATH PKG_CONFIG_PATH=$PWD/out/deps/linux/lib/pkgconfig
    [[ -f out/linux/gpu/build.ninja ]] || cmake -S gpu -B out/linux/gpu -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
        -DBB_LTO="${BB_LTO:-OFF}" -DCMAKE_PREFIX_PATH="$PWD/out/deps/linux" -DVulkan_INCLUDE_DIR="$PWD/out/deps/linux/include" \
        -DCMAKE_SHARED_LINKER_FLAGS=-Wl,-Bsymbolic,--as-needed -DCMAKE_EXE_LINKER_FLAGS=-Wl,--as-needed -DCMAKE_DISABLE_FIND_PACKAGE_OpenSSL=ON
    ninja -k "${LM_KEEP:-1}" -C out/linux/gpu lumines
    [[ -z ${LM_CHECK:-} ]] || ninja -C out/linux/gpu check
    app=out/linux/AppDir
    rm -rf $app
    mkdir -p $app/usr/bin/gpu $app/usr/share/doc/luminesrecomp
    strip -o $app/usr/bin/LuminesRecomp out/linux/LuminesRecomp
    strip -o $app/usr/bin/gpu/libbbgpu.so out/linux/gpu/libbbgpu.so
    chmod 755 $app/usr/bin/LuminesRecomp
    ln -s usr/bin/LuminesRecomp $app/AppRun
    cp recomplauncher.json $app/ # (RecompLauncher reads it at the top of the AppImage)
    cp packaging/icon/icon.png $app/luminesrecomp.png
    ln -s luminesrecomp.png $app/.DirIcon
    licenses linux
    cp LICENSE NOTICE dist/THIRD-PARTY-LICENSES.txt $app/usr/share/doc/luminesrecomp/
    cat > $app/luminesrecomp.desktop <<'D'
[Desktop Entry]
Type=Application
Name=Lumines Remastered Recompiled
Exec=LuminesRecomp
Icon=luminesrecomp
Categories=Game;
Terminal=false
D
    # Everything it needs beyond itself has to be on any desktop.
    needs=$(readelf -d $app/usr/bin/LuminesRecomp $app/usr/bin/gpu/libbbgpu.so | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | sort -u)
    others=$(grep -vE '^(lib(c|m|dl|rt|pthread|stdc\+\+|gcc_s|X11|vulkan|bbgpu)\.so.*|ld-linux-x86-64\.so\.2)$' <<< "$needs" || true)
    [[ -z $others ]] || { echo "The program needs" $others >&2; exit 1; }
    runtime=out/deps/downloads/runtime-x86_64
    sum=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d
    echo "$sum  $runtime" | sha256sum -c --quiet 2>/dev/null || curl -fsSL --retry 5 -o $runtime \
        https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64
    echo "$sum  $runtime" | sha256sum -c --quiet
    rm -f out/linux/app.squashfs
    mksquashfs $app out/linux/app.squashfs -root-owned -noappend -comp gzip -no-progress > /dev/null
    file=dist/LuminesRecomp-$version-x86_64.AppImage
    rm -f "$file" # (it may be running)
    cat $runtime out/linux/app.squashfs > "$file"
    chmod 755 "$file"
    ;;
*)
    sed -n '4,9s/^# \{0,1\}//p' "$0"; exit 2 ;;
esac
ls -lh "$file"
