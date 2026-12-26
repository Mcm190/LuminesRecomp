#!/usr/bin/env bash
# SPDX-FileCopyrightText: Copyright 2026 bbport contributors
# SPDX-License-Identifier: GPL-2.0-or-later
# The submodules, with this port's changes to FSR-Vulkan (gpu/patches/fsr-vulkan) applied once.
set -euo pipefail
cd -- "$(dirname -- "$0")/.."
[[ -f gpu/third_party/fsr-vulkan/CMakeLists.txt && -f gpu/third_party/imgui/imgui.h && -f third_party/LibAtrac9/C/src/libatrac9.h ]] ||
    git submodule update --init --recursive --depth 1
fsr=gpu/third_party/fsr-vulkan
for patch in gpu/patches/fsr-vulkan/*.patch; do
    git -C $fsr apply --reverse --check "$PWD/$patch" 2>/dev/null || git -C $fsr apply "$PWD/$patch"
done
