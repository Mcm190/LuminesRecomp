// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// Screenshots (F12): the image as it is shown, the port's menu included, as a PNG in the user
// folder's screenshots/. BB_SHOT_TRIGGER=<file> (automated runs): a file whose first line is the
// PNG to write; it is removed when the shot is taken.
#pragma once
#include "vulkan/instance.h"

namespace Vulkan {
class Scheduler;
}
namespace BbScreenshot {
/// The next image shown is saved.
void Request();
/// Records the copy when one is due. `image` is in ePresentSrcKHR before and after.
void RecordIfDue(const Vulkan::Instance& instance, Vulkan::Scheduler& scheduler,
                 vk::CommandBuffer cmdbuf, vk::Image image, vk::Extent2D extent, vk::Format format);
} // namespace BbScreenshot
