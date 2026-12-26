// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/side_glow.h"
#include <algorithm>
#include <array>
#include "vulkan/instance.h"

namespace Vulkan {
namespace {
vk::Extent2D LevelSize(u32 width, u32 height, u32 level) {
    return {std::max(width >> level, 1u), std::max(height >> level, 1u)};
}

void Blit(vk::CommandBuffer cmdbuf, vk::Image from, vk::ImageLayout from_layout, u32 from_level, vk::Extent2D from_size,
          vk::Image to, vk::ImageLayout to_layout, u32 to_level, vk::Extent2D to_size) {
    const auto corners = [](vk::Extent2D size) {
        return std::array{vk::Offset3D{0, 0, 0}, vk::Offset3D{s32(size.width), s32(size.height), 1}};
    };
    const vk::ImageBlit region{
        .srcSubresource = {vk::ImageAspectFlagBits::eColor, from_level, 0, 1},
        .srcOffsets = corners(from_size),
        .dstSubresource = {vk::ImageAspectFlagBits::eColor, to_level, 0, 1},
        .dstOffsets = corners(to_size),
    };
    cmdbuf.blitImage(from, from_layout, to, to_layout, region, vk::Filter::eLinear);
}

void Wait(vk::CommandBuffer cmdbuf) {
    const vk::MemoryBarrier2 written{
        .srcStageMask = vk::PipelineStageFlagBits2::eAllTransfer,
        .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
        .dstStageMask = vk::PipelineStageFlagBits2::eAllTransfer,
        .dstAccessMask = vk::AccessFlagBits2::eTransferRead | vk::AccessFlagBits2::eTransferWrite,
    };
    cmdbuf.pipelineBarrier2({.memoryBarrierCount = 1, .pMemoryBarriers = &written});
}
} // namespace

SideGlow::~SideGlow() {
    if (image) {
        vmaDestroyImage(instance.GetAllocator(), image, allocation);
    }
}

bool SideGlow::Create() {
    const VkImageCreateInfo info = vk::ImageCreateInfo{
        .imageType = vk::ImageType::e2D,
        .format = vk::Format::eR8G8B8A8Unorm,
        .extent = {Width, Height, 1},
        .mipLevels = Levels,
        .arrayLayers = 1,
        .samples = vk::SampleCountFlagBits::e1,
        .tiling = vk::ImageTiling::eOptimal,
        .usage = vk::ImageUsageFlagBits::eTransferSrc | vk::ImageUsageFlagBits::eTransferDst,
    };
    const VmaAllocationCreateInfo where{.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE};
    VkImage created{};
    failed = vmaCreateImage(instance.GetAllocator(), &info, &where, &created, &allocation, nullptr) != VK_SUCCESS;
    image = created;
    return !failed;
}

bool SideGlow::Record(vk::CommandBuffer cmdbuf, vk::Image source, vk::Extent2D source_size, vk::Image target,
                      vk::Extent2D target_size) {
    if (failed || (!image && !Create())) {
        return false;
    }
    constexpr auto General = vk::ImageLayout::eGeneral;
    if (!ready) {
        ready = true;
        const vk::ImageMemoryBarrier2 first{
            .srcStageMask = vk::PipelineStageFlagBits2::eNone,
            .dstStageMask = vk::PipelineStageFlagBits2::eAllTransfer,
            .dstAccessMask = vk::AccessFlagBits2::eTransferWrite,
            .oldLayout = vk::ImageLayout::eUndefined,
            .newLayout = General,
            .image = image,
            .subresourceRange = {vk::ImageAspectFlagBits::eColor, 0, Levels, 0, 1},
        };
        cmdbuf.pipelineBarrier2({.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &first});
    }
    const auto size = [](u32 level) { return LevelSize(Width, Height, level); };
    Wait(cmdbuf); // the last frame's
    Blit(cmdbuf, source, General, 0, source_size, image, General, 0, size(0));
    for (u32 level = 1; level < Levels; ++level) {
        Wait(cmdbuf);
        Blit(cmdbuf, image, General, level - 1, size(level - 1), image, General, level, size(level));
    }
    // Back up in the same steps: one stretch from 16x9 would show its texels.
    for (u32 level = Levels - 1; level > Shown; --level) {
        Wait(cmdbuf);
        Blit(cmdbuf, image, General, level, size(level), image, General, level - 1, size(level - 1));
    }
    Wait(cmdbuf);
    Blit(cmdbuf, image, General, Shown, size(Shown), target, vk::ImageLayout::eTransferDstOptimal, 0, target_size);
    return true;
}
} // namespace Vulkan
