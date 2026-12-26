// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// bbport: SDL3 window for the Vulkan swapchain (X11 or Wayland).
#include <array>
#include "render/screenshot.h"
#include "shim/bb_env.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "bbgpu.h"
#include <SDL3/SDL.h>
#include "common/assert.h"
#include "common/logging/log.h"
#include "sdl_window.h"
#include "bbport_cursor.h"
#include "bbport_frame_rate.h"
#include "bbport_overlay.h"
#include "bbport_settings.h"
#include "options/lm_options.h"


namespace {
std::array<std::atomic<BbGpuEventFilter>, 4> event_filters{};

/// runtime_pad.c: a Steam Deck's or Steam Controller's own controls are the gamepad, which Steam's
/// desktop layout also sends as keys and the mouse. Weak: tools linking the GPU library alone.
extern "C" int runtime_pad_steam_only(void) __attribute__((weak));

/// A keyboard or mouse event the game must not take (runtime_pad_steam_only): the gamepad's own
/// presses again. The port's menu (the overlay) keeps them, the trackpad as its pointer.
bool SteamPadEcho(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL:
        return runtime_pad_steam_only && runtime_pad_steam_only() && !BbOverlay::MenuOpen();
    default:
        return false;
    }
}

bool FilteredByModule(const SDL_Event* event, SDL_Window* window) {
    for (const auto& slot : event_filters) {
        const BbGpuEventFilter filter = slot.load(std::memory_order_acquire);
        if (filter && filter(event, window)) {
            return true;
        }
    }
    return false;
}
} // namespace

extern "C" void bbgpu_add_event_filter(BbGpuEventFilter filter) {
    for (auto& slot : event_filters) {
        BbGpuEventFilter expected = nullptr;
        if (slot.compare_exchange_strong(expected, filter)) {
            return;
        }
    }
}

namespace {
std::array<std::atomic<BbGpuPointerQuery>, 4> pointer_queries{};
std::array<std::atomic<BbGpuPadFilter>, 4> pad_filters{};

template <typename T>
void AddTo(std::array<std::atomic<T>, 4>& slots, T value) {
    for (auto& slot : slots) {
        T expected = nullptr;
        if (slot.compare_exchange_strong(expected, value)) {
            return;
        }
    }
}
} // namespace

extern "C" void bbgpu_add_pointer_query(BbGpuPointerQuery query) {
    AddTo(pointer_queries, query);
}

extern "C" int bbgpu_pointer_wanted(void) {
    for (const auto& slot : pointer_queries) {
        const BbGpuPointerQuery query = slot.load(std::memory_order_acquire);
        if (query && query()) {
            return 1;
        }
    }
    return 0;
}

extern "C" void bbgpu_add_pad_filter(BbGpuPadFilter filter) {
    AddTo(pad_filters, filter);
}

extern "C" void bbgpu_filter_pad(uint32_t* buttons, const uint8_t* sticks) {
    for (const auto& slot : pad_filters) {
        if (const BbGpuPadFilter filter = slot.load(std::memory_order_acquire)) {
            filter(buttons, sticks);
        }
    }
}

namespace Frontend {

namespace {

// Issue #69: the monitor the window (and fullscreen) goes to. BB_DISPLAY: its number in SDL's
// order (1, 2, ...; bb-gpu-capabilities --displays lists them) or a part of its name; without it
// SDL's primary display. The monitors are logged so a report says which one was taken.
SDL_DisplayID ChooseDisplay() {
    const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    const char* wanted = bb_env("BB_DISPLAY");
    int count = 0;
    SDL_DisplayID* ids = SDL_GetDisplays(&count);
    SDL_DisplayID chosen = 0;
    if (wanted && *wanted) {
        char* end = nullptr;
        const long number = std::strtol(wanted, &end, 10);
        if (end && *end == '\0') {
            if (number >= 1 && number <= count) {
                chosen = ids[number - 1];
            }
        } else {
            for (int i = 0; i < count && !chosen; ++i) {
                const char* name = SDL_GetDisplayName(ids[i]);
                if (name && strcasestr(name, wanted)) {
                    chosen = ids[i];
                }
            }
        }
    }
    const SDL_DisplayID display = chosen ? chosen : primary;
    for (int i = 0; i < count; ++i) {
        const char* name = SDL_GetDisplayName(ids[i]);
        const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(ids[i]);
        std::printf("Display %d: %s %dx%d%s%s\n", i + 1, name ? name : "?", mode ? mode->w : 0,
                    mode ? mode->h : 0, ids[i] == primary ? " (primary)" : "",
                    ids[i] == display ? " <- the game's (BB_DISPLAY)" : "");
    }
    if (wanted && *wanted && !chosen) {
        std::printf("Display: BB_DISPLAY=%s matches none, the primary one is used\n", wanted);
    }
    SDL_free(ids);
    return display;
}

// The monitor the window is on, in pixels: the output's aspect ratio "Auto" follows it.
void TellMonitor(SDL_Window* window) {
    if (const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(window))) {
        const float density = mode->pixel_density > 0.0f ? mode->pixel_density : 1.0f;
        BbSettings::SetMonitor(int(mode->w * density + 0.5f), int(mode->h * density + 0.5f));
    }
}

} // namespace

WindowSDL::WindowSDL(s32 width_, s32 height_, const char* title) : width{width_}, height{height_} {
    // Wayland with display scaling (KDE at 200%, #328/#234): the window in the monitor's pixels,
    // as SDL_VIDEO_WAYLAND_SCALE_TO_DISPLAY=1 does; text was soft, drawn at the logical size and
    // scaled up by the compositor. The variable, when set, wins.
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_WAYLAND_SCALE_TO_DISPLAY, "1", SDL_HINT_DEFAULT);
    // Gamepads are sampled by runtime_pad.c; their events are pumped here with the window's.
    // DualShock 4 / DualSense in their full reports (over Bluetooth the touchpad comes only so),
    // and the gamepad kept while another window has the focus (a second monitor, an overlay).
    // From the SrShadowy fork; the variables, when set, win.
    SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_ENHANCED_REPORTS, "1", SDL_HINT_DEFAULT);
    SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1", SDL_HINT_DEFAULT);
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        UNREACHABLE_MSG("Failed to initialize SDL video: {}", SDL_GetError());
    }
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title);
    const SDL_DisplayID display = ChooseDisplay();
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(display));
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(display));
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, width_);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, height_);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_VULKAN_BOOLEAN, true);
    // Issue #291: under gamescope (the Steam Deck's Game Mode) a window is shown letterboxed on
    // all four sides; there it is always fullscreen.
    const char* desktop = std::getenv("XDG_CURRENT_DESKTOP");
    const bool gamescope = std::getenv("GAMESCOPE_WAYLAND_DISPLAY") != nullptr ||
                           (desktop && std::strcmp(desktop, "gamescope") == 0);
    always_fullscreen = gamescope;
    is_fullscreen = gamescope || LmOptions::Get().fullscreen;
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN,
                           is_fullscreen);
    // Issue #234: the swapchain at the display's pixels on a scaled desktop (Wayland 200%), not at
    // the logical size stretched by the compositor. Sizes below are read in pixels already.
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_HIGH_PIXEL_DENSITY_BOOLEAN, true);
    base_title = title;
    window = SDL_CreateWindowWithProperties(props);
    SDL_DestroyProperties(props);
    ASSERT_MSG(window, "Failed to create window: {}", SDL_GetError());
    // The cursor over the game: the port's own (BB_CURSOR=0: the system's).
    if (SDL_Cursor* cursor = BbCursor::Create()) {
        SDL_SetCursor(cursor);
    }

    const char* driver = SDL_GetCurrentVideoDriver();
    const SDL_PropertiesID wp = SDL_GetWindowProperties(window);
    if (driver && !std::strcmp(driver, "windows")) {
        window_info.type = WindowSystemType::Windows;
        window_info.display_connection = SDL_GetPointerProperty(wp, SDL_PROP_WINDOW_WIN32_INSTANCE_POINTER, nullptr);
        window_info.render_surface = SDL_GetPointerProperty(wp, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
    } else if (driver && !std::strcmp(driver, "x11")) {
        window_info.type = WindowSystemType::X11;
        window_info.display_connection = SDL_GetPointerProperty(wp, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
        window_info.render_surface = reinterpret_cast<void*>(SDL_GetNumberProperty(wp, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
    } else if (driver && !std::strcmp(driver, "wayland")) {
        window_info.type = WindowSystemType::Wayland;
        window_info.display_connection = SDL_GetPointerProperty(wp, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr);
        window_info.render_surface = SDL_GetPointerProperty(wp, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr);
    } else {
        UNREACHABLE_MSG("Unsupported SDL video driver {}", driver ? driver : "(none)");
    }
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    width = w;
    height = h;
    LmOptions::SetWindow(w, h);
    LOG_INFO(Frontend, "Window {}x{} on {}", w, h, driver);
    TellMonitor(window);
}

WindowSDL::~WindowSDL() {
    SDL_DestroyWindow(window);
}

void WindowSDL::BeginTextInput(const std::string& initial, const std::string& prompt) {
    std::scoped_lock lock{text_mutex};
    text = initial;
    text_prompt = prompt;
    text_state = 0;
    text_requested = true;
}

int WindowSDL::PollTextInput(std::string& out) {
    std::scoped_lock lock{text_mutex};
    out = text;
    return text_state;
}

void WindowSDL::TakeMouse(double& dx, double& dy, int& up, int& down) {
    std::scoped_lock lock{mouse_mutex};
    dx = mouse_dx;
    dy = mouse_dy;
    up = wheel_up;
    down = wheel_down;
    mouse_dx = mouse_dy = 0;
    wheel_up = wheel_down = 0;
}

void WindowSDL::UpdateTextTitle() {
    const std::string title = text_active ? base_title + " \u2014 " + text_prompt + ": " + text + "_  (Enter = OK, Esc = cancel)"
                                          : base_title;
    SDL_SetWindowTitle(window, title.c_str());
    BbOverlay::SetTextPrompt(text_active, text_prompt, text);
}

bool WindowSDL::PollEvents() {
    {
        std::scoped_lock lock{text_mutex};
        if (text_requested) { // SDL text input must be toggled from the window thread
            text_requested = false;
            text_active = true;
            SDL_StartTextInput(window);
            UpdateTextTitle();
        }
    }
    if (!text_active) {
        BbOverlay::UpdateTextInput(window);
    }
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (SteamPadEcho(event) || FilteredByModule(&event, window)) {
            continue;
        }
        if (event.type == SDL_EVENT_MOUSE_MOTION) {
            last_mouse_motion_ms = SDL_GetTicks();
        }
        if (text_active && (event.type == SDL_EVENT_TEXT_INPUT || event.type == SDL_EVENT_KEY_DOWN)) {
            std::scoped_lock lock{text_mutex};
            if (event.type == SDL_EVENT_TEXT_INPUT) {
                text += event.text.text;
            } else if (event.key.key == SDLK_BACKSPACE && !text.empty()) {
                size_t cut = text.size() - 1; // drop one UTF-8 code point
                while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;
                text.erase(cut);
            } else if (event.key.key == SDLK_RETURN || event.key.key == SDLK_KP_ENTER || event.key.key == SDLK_ESCAPE) {
                text_state = event.key.key == SDLK_ESCAPE ? 2 : 1;
                text_active = false;
                SDL_StopTextInput(window);
            }
            UpdateTextTitle();
            continue;
        }
        if (BbOverlay::HandleEvent(event)) {
            continue;
        }
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.key == SDLK_F12) {
            BbScreenshot::Request();
            continue;
        }
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
            (event.key.key == SDLK_F11 || (event.key.key == SDLK_RETURN && (event.key.mod & SDL_KMOD_ALT)))) {
            auto& fullscreen = LmOptions::Get().fullscreen;
            fullscreen = !fullscreen;
            LmOptions::Save();
            continue;
        }
        switch (event.type) {
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_RESIZED: {
            int w = 0, h = 0;
            SDL_GetWindowSizeInPixels(window, &w, &h);
            width = w;
            height = h;
            LmOptions::SetWindow(w, h);
            break;
        }
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
            TellMonitor(window);
            break;
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            // In the log: a session that ends here was closed, not lost to a crash.
            if (is_open) {
                std::printf("Window: closed (%s): the game ends\n",
                            event.type == SDL_EVENT_QUIT ? "quit" : "close button");
            }
            is_open = false;
            break;
        default:
            break;
        }
    }
    if (const bool wanted = LmOptions::Get().fullscreen || always_fullscreen; wanted != is_fullscreen) {
        is_fullscreen = wanted;
        SDL_SetWindowFullscreen(window, wanted);
    }
    UpdateCursor();
    return is_open;
}

// Issue #3: the OS cursor over the game. Hidden in fullscreen, and in a window after 3 s without
// moving the mouse; always shown while the settings menu or a game's pointer menu is open.
void WindowSDL::UpdateCursor() {
    const bool fullscreen = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
    const u64 idle = SDL_GetTicks() - last_mouse_motion_ms;
    const bool hide = !BbOverlay::MenuOpen() && (fullscreen || idle > 3000);
    if (hide != cursor_hidden) {
        cursor_hidden = hide;
        hide ? SDL_HideCursor() : SDL_ShowCursor();
    }
}

} // namespace Frontend
