// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// The port's options: lumines.ini (BB_CONFIG), changed in the first window and in the game's PC
// options. The controls (key.* and pad.* lines of the same file) are src/runtime_pad/bindings.c's.
#pragma once
#include <atomic>
#include <string>

namespace LmOptions {

struct Size {
    int width = 0, height = 0;
    bool operator==(const Size&) const = default;
};
struct Resolution {
    const char* key;   ///< in lumines.ini
    const char* label; ///< in the menus
    int height;        ///< 0: the window's
};
/// The game draws a 16:9 picture; these are its sizes.
inline constexpr Resolution Resolutions[] = {
    {"window", "Match window", 0}, {"720p", "720p (1280 x 720)", 720},
    {"900p", "900p (1600 x 900)", 900}, {"1080p", "1080p (1920 x 1080)", 1080},
    {"1440p", "1440p (2560 x 1440)", 1440}, {"4k", "4K (3840 x 2160)", 2160},
};
inline constexpr int ResolutionCount = int(sizeof(Resolutions) / sizeof(Resolutions[0]));
/// Fast: no tearing, the newest frame. On: every frame in turn. Off: at once, may tear.
enum Vsync : int { VsyncFast, VsyncOn, VsyncOff, VsyncCount };
/// What is beside the picture on a screen of another shape.
enum Sides : int { SidesGlow, SidesBlack, SidesCount };

struct Values {
    std::atomic<int> resolution{0};
    std::atomic<bool> fullscreen{false};
    std::atomic<int> vsync{VsyncFast};
    std::atomic<int> sides{SidesGlow};
    std::atomic<bool> show_fps{false};
    std::atomic<int> volume{100}; ///< per cent
    std::atomic<bool> rumble{true};
    std::atomic<bool> keyboard_second{false}; ///< player 2 has the keyboard, not a second pad
    std::atomic<bool> start_window{true}; ///< the window with Play, before the game
};
Values& Get();
const char* VsyncName(int mode);
const char* VsyncLabel(int mode);
const char* SidesName(int mode);
const char* SidesLabel(int mode);

/// Read once at the start.
void Load();
/// Writes the options and the controls; lines it does not know stay.
/// `controls`: also the key.* and pad.* lines (the game only, which has read them).
void Save(bool controls = true);

/// The window's size in pixels, whenever it changes (any thread).
void SetWindow(int width, int height);
/// The 16:9 size the game should draw in now. While the window is being dragged to another size it
/// keeps the last one until the window has been still for a moment.
Size GameSize();
} // namespace LmOptions
