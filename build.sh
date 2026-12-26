#!/usr/bin/env bash
# SPDX-FileCopyrightText: Copyright 2026 bbport contributors
# SPDX-License-Identifier: GPL-2.0-or-later
# Builds out/LuminesRecomp for this computer (Linux). Needs a C++23 compiler, CMake, Ninja, Python 3,
# glslang, and the headers of Vulkan, SDL3, FFmpeg, fmt, Boost, xxHash, robin-map and X11.
#   ./build.sh          the program
#   ./build.sh --test   also builds and runs the tests
# The downloads (AppImage, Windows .exe) are made by packaging/build.sh.
set -euo pipefail
cd -- "$(dirname -- "$0")"
packaging/sources.sh
mkdir -p out
[[ -f out/gpu/build.ninja ]] ||
    cmake -S gpu -B out/gpu -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DBB_LTO="${BB_LTO:-OFF}"
ninja -C out/gpu lumines
[[ ${1:-} == --test ]] && ninja -C out/gpu check
echo "Built $PWD/out/LuminesRecomp"
