// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/screenshot.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include <SDL3/SDL_surface.h>
#include <vk_mem_alloc.h>

#include "render/scheduler.h"
#include "shim/bb_env.h"
#include <chrono>
#include <mutex>
#include <vector>

namespace BbScreenshot {
namespace {
std::atomic<bool> requested{false};
bool burst_frame = false, burst_last = false; // the picture being taken (the presenting thread's)

/// The path in the trigger file; "burst:N:path" takes N frames in a row (path-000.png, ...): what
/// moves wrongly between two frames is not to be seen in one.
std::string TriggeredPath() {
    static const char* trigger = bb_env("BB_SHOT_TRIGGER");
    static std::string burst_path;
    static int burst_left = 0, burst_index = 0;
    burst_frame = burst_last = false;
    if (!trigger) return {};
    if (burst_left > 0) {
        burst_frame = true;
        burst_last = --burst_left == 0;
        char number[16];
        std::snprintf(number, sizeof(number), "-%03d.png", burst_index++);
        return burst_path + number;
    }
    FILE* f = std::fopen(trigger, "r");
    if (!f) return {};
    char line[1024] = "";
    const bool read = std::fgets(line, sizeof(line), f) != nullptr;
    std::fclose(f);
    line[std::strcspn(line, "\r\n")] = 0;
    if (!read || !line[0]) return {}; // still being written
    std::remove(trigger);
    int count = 0, path_at = 0;
    if (std::sscanf(line, "burst:%d:%n", &count, &path_at) == 1 && path_at > 0) {
        burst_path = line + path_at;
        burst_left = std::clamp(count, 1, 400);
        burst_index = 0;
        return {};
    }
    return line;
}

std::string NewPath() {
    const char* user = std::getenv("BB_GPU_USER_DIR");
    const std::filesystem::path dir = std::filesystem::path{user && *user ? user : "user"} / "screenshots";
    std::error_code error;
    std::filesystem::create_directories(dir, error);
    const std::time_t now = std::time(nullptr);
    char name[64];
    std::strftime(name, sizeof(name), "lumines-%Y%m%d-%H%M%S", std::localtime(&now));
    std::filesystem::path path = dir / (std::string{name} + ".png");
    for (int n = 2; std::filesystem::exists(path, error); ++n) {
        path = dir / (std::string{name} + "-" + std::to_string(n) + ".png");
    }
    return path.string();
}

/// Tightly packed 8-bit RGB.
std::vector<unsigned char> ToRgb(const unsigned char* pixels, u32 count, vk::Format format) {
    std::vector<unsigned char> rgb(std::size_t(count) * 3);
    const bool bgra = format == vk::Format::eB8G8R8A8Unorm || format == vk::Format::eB8G8R8A8Srgb;
    const bool ten_rgb = format == vk::Format::eA2B10G10R10UnormPack32;
    const bool ten_bgr = format == vk::Format::eA2R10G10B10UnormPack32;
    for (u32 i = 0; i < count; ++i) {
        const unsigned char* in = pixels + std::size_t(i) * 4;
        unsigned char* out = &rgb[std::size_t(i) * 3];
        if (ten_rgb || ten_bgr) {
            u32 v;
            std::memcpy(&v, in, 4);
            const unsigned char low = (v >> 2) & 0xff, mid = (v >> 12) & 0xff, high = (v >> 22) & 0xff;
            out[0] = ten_rgb ? low : high;
            out[1] = mid;
            out[2] = ten_rgb ? high : low;
        } else {
            out[0] = in[bgra ? 2 : 0];
            out[1] = in[1];
            out[2] = in[bgra ? 0 : 2];
        }
    }
    return rgb;
}
void Write(std::vector<unsigned char> rgb, vk::Extent2D extent, const std::string& path) {
    SDL_Surface* surface = SDL_CreateSurfaceFrom(int(extent.width), int(extent.height), SDL_PIXELFORMAT_RGB24,
                                                 rgb.data(), int(extent.width) * 3);
    // Whole or not at all: written beside it first.
    const std::string part = path + ".part";
    const bool saved = surface && SDL_SavePNG(surface, part.c_str());
    SDL_DestroySurface(surface);
    std::error_code error;
    if (saved) std::filesystem::rename(part, path, error);
    std::printf("Screenshot: %s%s\n", path.c_str(), saved && !error ? "" : " could not be written");
}

/// The frames of a burst stay in memory until the last one, so that the game goes on at its speed:
/// what depends on timing does not show in a slow one.
struct Kept {
    std::vector<unsigned char> pixels;
    vk::Extent2D extent;
    vk::Format format;
    std::string path;
    std::chrono::steady_clock::time_point time;
};
std::mutex kept_mutex;
std::vector<Kept> kept;

void WriteKept() {
    std::vector<Kept> frames;
    {
        std::scoped_lock lock{kept_mutex};
        frames.swap(kept);
    }
    std::string gaps;
    for (std::size_t i = 1; i < frames.size(); ++i) {
        gaps += " " + std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(frames[i].time - frames[i - 1].time).count());
    }
    std::printf("Screenshot: a burst of %zu, milliseconds between them:%s\n", frames.size(), gaps.c_str());
    for (Kept& f : frames) {
        Write(ToRgb(f.pixels.data(), f.extent.width * f.extent.height, f.format), f.extent, f.path);
        f.pixels = {};
    }
}
} // namespace

void Request() {
    requested = true;
}

void RecordIfDue(const Vulkan::Instance& instance, Vulkan::Scheduler& scheduler,
                 vk::CommandBuffer cmdbuf, vk::Image image, vk::Extent2D extent, vk::Format format) {
    std::string path = TriggeredPath();
    if (path.empty()) {
        if (!requested.exchange(false)) return;
        path = NewPath();
    }
    const VkBufferCreateInfo buffer_info{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = VkDeviceSize(extent.width) * extent.height * 4,
        .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT,
    };
    const VmaAllocationCreateInfo allocation_info{
        .flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT,
        .usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
    };
    VkBuffer buffer{};
    VmaAllocation allocation{};
    VmaAllocationInfo info{};
    if (vmaCreateBuffer(instance.GetAllocator(), &buffer_info, &allocation_info, &buffer, &allocation,
                        &info) != VK_SUCCESS) {
        std::printf("Screenshot: no memory for it\n");
        return;
    }
    const auto barrier = [&](vk::ImageLayout from, vk::ImageLayout to, vk::AccessFlags2 before,
                             vk::AccessFlags2 after) {
        const vk::ImageMemoryBarrier2 b{
            .srcStageMask = vk::PipelineStageFlagBits2::eAllCommands,
            .srcAccessMask = before,
            .dstStageMask = vk::PipelineStageFlagBits2::eAllCommands,
            .dstAccessMask = after,
            .oldLayout = from,
            .newLayout = to,
            .image = image,
            .subresourceRange = {vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1},
        };
        cmdbuf.pipelineBarrier2({.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &b});
    };
    barrier(vk::ImageLayout::ePresentSrcKHR, vk::ImageLayout::eTransferSrcOptimal,
            vk::AccessFlagBits2::eMemoryWrite, vk::AccessFlagBits2::eTransferRead);
    const vk::BufferImageCopy region{
        .imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
        .imageExtent = {extent.width, extent.height, 1},
    };
    cmdbuf.copyImageToBuffer(image, vk::ImageLayout::eTransferSrcOptimal, buffer, region);
    barrier(vk::ImageLayout::eTransferSrcOptimal, vk::ImageLayout::ePresentSrcKHR,
            vk::AccessFlagBits2::eTransferRead, vk::AccessFlagBits2::eNone);
    scheduler.DeferPriorityOperation([allocator = instance.GetAllocator(), buffer, allocation,
                                      pixels = info.pMappedData, extent, format, path, burst = burst_frame, last = burst_last] {
        vmaInvalidateAllocation(allocator, allocation, 0, VK_WHOLE_SIZE);
        const auto* data = static_cast<const unsigned char*>(pixels);
        const std::size_t count = std::size_t(extent.width) * extent.height;
        if (burst) {
            std::scoped_lock lock{kept_mutex};
            kept.push_back({{data, data + count * 4}, extent, format, path, std::chrono::steady_clock::now()});
            if (last) std::thread(WriteKept).detach();
        } else {
            std::thread([rgb = ToRgb(data, u32(count), format), extent, path]() mutable {
                Write(std::move(rgb), extent, path);
            }).detach();
        }
        vmaDestroyBuffer(allocator, buffer, allocation);
    });
}
} // namespace BbScreenshot
