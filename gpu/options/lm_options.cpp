// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#include "options/lm_options.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <utility>
#include <vector>
#include "bbgpu.h"
#include "options/lm_controls.h"
#include "shim/bb_env.h"

namespace LmOptions {
namespace {
using Clock = std::chrono::steady_clock;
using Lines = std::vector<std::pair<std::string, std::string>>;
constexpr const char* VsyncNames[] = {"fast", "on", "off"};
constexpr const char* VsyncLabels[] = {"Fast", "On", "Off"};
constexpr const char* SidesNames[] = {"glow", "black"};
constexpr const char* SidesLabels[] = {"Glow", "Black"};

std::mutex window_mutex;
Size window{1920, 1080}, settled{1920, 1080};
Clock::time_point window_changed{};

const char* Path() {
    const char* path = bb_env("BB_CONFIG");
    return path && *path ? path : "lumines.ini";
}

template <std::size_t N>
void Pick(std::atomic<int>& target, const char* const (&names)[N], const std::string& value) {
    for (std::size_t i = 0; i < N; ++i) {
        if (value == names[i]) target = int(i);
    }
}

void Set(const std::string& key, const std::string& value) {
    auto& v = Get();
    const auto on = [&] { return value == "on" || value == "1"; };
    if (key == "resolution") {
        for (int i = 0; i < ResolutionCount; ++i) {
            if (value == Resolutions[i].key) v.resolution = i;
        }
    } else if (key == "fullscreen") {
        v.fullscreen = on();
    } else if (key == "vsync") {
        Pick(v.vsync, VsyncNames, value);
    } else if (key == "sides") {
        Pick(v.sides, SidesNames, value);
    } else if (key == "show_fps") {
        v.show_fps = on();
    } else if (key == "volume") {
        v.volume = std::clamp(std::atoi(value.c_str()), 0, 100);
    } else if (key == "rumble") {
        v.rumble = on();
    } else if (key == "player2") {
        v.keyboard_second = value == "keyboard";
    } else if (key == "start_window") {
        v.start_window = on();
    }
}

std::string Trim(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    return first == std::string::npos ? "" : text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

/// "key", "value" of an ini line, or an empty key.
std::pair<std::string, std::string> Parse(const std::string& line) {
    const auto equals = line.find('=');
    if (equals == std::string::npos || line[0] == '#' || line[0] == ';') return {};
    return {Trim(line.substr(0, equals)), Trim(line.substr(equals + 1))};
}

std::vector<std::string> ReadLines() {
    std::vector<std::string> lines;
    if (FILE* file = std::fopen(Path(), "r")) {
        char text[512];
        while (std::fgets(text, sizeof(text), file)) lines.push_back(Trim(text));
        std::fclose(file);
    }
    return lines;
}

Size Fit(Size area) {
    const int height = std::min({area.height, area.width * 9 / 16, 2160});
    const int even = std::max(360, height) & ~1;
    return {(even * 16 / 9 + 1) & ~1, even};
}
} // namespace

Values& Get() {
    static Values values;
    return values;
}
const char* VsyncName(int mode) { return VsyncNames[std::clamp(mode, 0, VsyncCount - 1)]; }
const char* VsyncLabel(int mode) { return VsyncLabels[std::clamp(mode, 0, VsyncCount - 1)]; }
const char* SidesName(int mode) { return SidesNames[std::clamp(mode, 0, SidesCount - 1)]; }
const char* SidesLabel(int mode) { return SidesLabels[std::clamp(mode, 0, SidesCount - 1)]; }

void Load() {
    for (const auto& line : ReadLines()) {
        if (const auto [key, value] = Parse(line); !key.empty()) Set(key, value);
    }
    if (const char* fullscreen = bb_env("BB_FULLSCREEN")) Get().fullscreen = fullscreen[0] == '1';
}

void Save(bool controls) {
    const auto& v = Get();
    const auto on = [](bool value) { return std::string(value ? "on" : "off"); };
    Lines keys{
        {"resolution", Resolutions[std::clamp(v.resolution.load(), 0, ResolutionCount - 1)].key},
        {"fullscreen", on(v.fullscreen)},
        {"vsync", VsyncName(v.vsync)},
        {"sides", SidesName(v.sides)},
        {"show_fps", on(v.show_fps)},
        {"volume", std::to_string(v.volume.load())},
        {"rumble", on(v.rumble)},
        {"player2", v.keyboard_second ? "keyboard" : "controller"},
        {"start_window", on(v.start_window)},
    };
    if (controls && runtime_pad_input_name) {
        for (int input = 0; runtime_pad_input_name(input); ++input) {
            for (const int pad : {0, 1}) {
                char names[256];
                runtime_pad_binding(input, pad, names, sizeof(names));
                keys.emplace_back((pad ? "pad." : "key.") + std::string(runtime_pad_input_name(input)), names);
            }
        }
    }
    std::string out;
    std::vector<bool> written(keys.size());
    for (const auto& line : ReadLines()) {
        const std::string key = Parse(line).first;
        const auto it = std::ranges::find_if(keys, [&](const auto& k) { return k.first == key; });
        if (it == keys.end()) {
            out += line + "\n";
        } else if (!written[std::size_t(it - keys.begin())]) {
            out += it->first + "=" + it->second + "\n";
            written[std::size_t(it - keys.begin())] = true;
        }
    }
    for (std::size_t i = 0; i < keys.size(); ++i) {
        if (!written[i]) out += keys[i].first + "=" + keys[i].second + "\n";
    }
    // Replaced whole, so that a crash while writing leaves the old file.
    const std::string temporary = std::string(Path()) + ".tmp";
    FILE* file = std::fopen(temporary.c_str(), "w");
    bool ok = file && std::fwrite(out.data(), 1, out.size(), file) == out.size();
    ok = file && std::fclose(file) == 0 && ok;
    std::error_code error;
    if (ok) std::filesystem::rename(temporary, Path(), error);
    if (!ok || error) std::printf("Options: cannot write %s\n", Path());
}

void SetWindow(int width, int height) {
    if (width <= 0 || height <= 0) return; // minimized
    std::scoped_lock lock{window_mutex};
    if (window == Size{width, height}) return;
    // The first size counts at once: the game has not started yet.
    if (window_changed == Clock::time_point{}) settled = {width, height};
    window = {width, height};
    window_changed = Clock::now();
}

Size GameSize() {
    if (const char* text = bb_env("BB_GAME_SIZE")) {
        Size size;
        if (std::sscanf(text, "%dx%d", &size.width, &size.height) == 2 && size.width >= 640 &&
            size.height >= 360 && size.width <= 3840 && size.height <= 2160) {
            return {size.width & ~1, size.height & ~1};
        }
    }
    const int height = Resolutions[std::clamp(Get().resolution.load(), 0, ResolutionCount - 1)].height;
    if (height) return {height * 16 / 9, height};
    std::scoped_lock lock{window_mutex};
    if (settled != window && Clock::now() - window_changed > std::chrono::milliseconds(500)) settled = window;
    return Fit(settled);
}
} // namespace LmOptions

extern "C" float bbgpu_volume(void) {
    return float(LmOptions::Get().volume.load(std::memory_order_relaxed)) / 100.0f;
}
extern "C" int bbgpu_keyboard_player(void) { return LmOptions::Get().keyboard_second ? 2 : 1; }
extern "C" int bbgpu_rumble(void) {
    return LmOptions::Get().rumble.load(std::memory_order_relaxed);
}
