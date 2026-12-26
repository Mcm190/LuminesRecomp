// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "common/types.h"
#include "vulkan/vk_common.h"
#include <vk_mem_alloc.h>

namespace Vulkan {
class Instance;

/// The light beside the picture on a screen of another shape: the picture made very small, step by
/// step, and stretched over the whole window. The overlay darkens it (BbOverlay::SetPicture).
class SideGlow {
public:
    explicit SideGlow(const Instance& instance) : instance{instance} {}
    ~SideGlow();
    /// `source` in eGeneral, `target` in eTransferDstOptimal; both in a transfer stage. False when
    /// there is no image for it.
    bool Record(vk::CommandBuffer cmdbuf, vk::Image source, vk::Extent2D source_size, vk::Image target,
                vk::Extent2D target_size);

private:
    bool Create();
    static constexpr u32 Levels = 7, Width = 1024, Height = 576; // the last level: 16x9
    static constexpr u32 Shown = 3;                              // the level stretched: 128x72
    const Instance& instance;
    vk::Image image{};
    VmaAllocation allocation{};
    bool ready = false, failed = false;
};
} // namespace Vulkan
