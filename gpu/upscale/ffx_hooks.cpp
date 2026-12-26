// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// Two hooks bbport's code sets in the FFX Vulkan backend; the backend change that reads them is not
// among its published patches (gpu/patches/fsr-vulkan). Defined here so the library links: nothing
// reads them, and FSR runs its stock shaders.
#include <cstddef>
#include <cstdint>

extern "C" {
bool (*ffxVkShaderOverride)(uint32_t effect, uint32_t pass, uint32_t permutationOptions,
                            const uint32_t** words, size_t* size) = nullptr;
void (*ffxVkJobMark)(uint32_t x, uint32_t y, uint32_t z) = nullptr;
}
