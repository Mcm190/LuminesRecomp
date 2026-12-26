// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// bbport: what the overlay's files share (bbport_overlay.cpp: the window, input and drawing;
// bbport_overlay_sections.cpp: the menu's sections).
#pragma once

#include <atomic>

#include "common/types.h"

// render/pipeline_cache.cpp: the shader compiles (the "Compiling shaders" line, the Shaders section).
namespace Vulkan {
extern std::atomic<u32> g_bb_compiles_total, g_bb_background_pipelines_total,
    g_bb_background_pipelines_done;
extern std::atomic<bool> g_bb_shader_import_active;
} // namespace Vulkan
using Vulkan::g_bb_background_pipelines_done;
using Vulkan::g_bb_background_pipelines_total;
using Vulkan::g_bb_compiles_total;
using Vulkan::g_bb_shader_import_active;

namespace BbOverlay::detail {

inline float base_scale = 1.0f;

bool OverlayTrace();

// Marks the settings dirty when a widget changed them.
} // namespace BbOverlay::detail
