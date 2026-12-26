// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#include "options/lm_menu.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstring>
#include <iterator>
#include "imgui.h"
#include "options/lm_controls.h"
#include "options/lm_options.h"

namespace LmMenu {
namespace {
constexpr ImVec4 Orange{1.0f, 0.60f, 0.0f, 1.0f};
constexpr ImVec4 SoftText{0.72f, 0.74f, 0.78f, 1.0f};

struct Waiting {
    int input = -1;
    int pad = 0;
} waiting;
bool dirty = false;
bool quit_asked = false;
int tab = 0, wanted_tab = -1;
constexpr const char* Tabs[] = {"Graphics", "Sound", "Controls", "Game"};

/// What each button does in Lumines.
constexpr struct {
    const char *name, *label;
} Labels[] = {
    {"left", "Move left"},         {"right", "Move right"},
    {"down", "Drop"},              {"up", "Up (menus)"},
    {"cross", "Turn right / OK"},  {"circle", "Turn right / Back"},
    {"square", "Turn left (1)"},    {"triangle", "Turn left (2)"},
    {"l1", "Turn left (L1)"},       {"r1", "Turn right (R1)"},
    {"l2", "L2"},                  {"r2", "R2"},
    {"options", "Pause"},          {"touchpad", "Touchpad"},
};

const char* LabelOf(const char* name) {
    for (const auto& entry : Labels) {
        if (!std::strcmp(entry.name, name)) return entry.label;
    }
    return name;
}

void Changed(bool changed) { dirty = dirty || changed; }

/// The label on the left, the widget from the middle on.
void Row(const char* label) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.42f);
    ImGui::SetNextItemWidth(-1.0f);
}

void Note(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, SoftText);
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
    ImGui::Spacing();
}

void Toggle(const char* label, const char* id, std::atomic<bool>& value) {
    Row(label);
    bool on = value;
    if (ImGui::Checkbox(id, &on)) {
        value = on;
        dirty = true;
    }
}

template <typename Label>
void Choice(const char* label, const char* id, std::atomic<int>& value, int count, Label&& name) {
    Row(label);
    if (ImGui::BeginCombo(id, name(value.load()), ImGuiComboFlags_HeightLargest)) {
        for (int i = 0; i < count; ++i) {
            const bool chosen = i == value;
            if (ImGui::Selectable(name(i), chosen)) {
                value = i;
                dirty = true;
            }
            if (chosen) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
}

void Graphics(float fps) {
    auto& v = LmOptions::Get();
    Choice("Resolution", "##resolution", v.resolution, LmOptions::ResolutionCount,
           [](int i) { return LmOptions::Resolutions[i].label; });
    Toggle("Full screen", "##fullscreen", v.fullscreen);
    Choice("VSync", "##vsync", v.vsync, LmOptions::VsyncCount, LmOptions::VsyncLabel);
    Choice("Beside the picture", "##sides", v.sides, LmOptions::SidesCount, LmOptions::SidesLabel);
    Toggle("Frame rate counter", "##fps", v.show_fps);
    ImGui::Spacing();
    const LmOptions::Size size = LmOptions::GameSize();
    ImGui::PushStyleColor(ImGuiCol_Text, SoftText);
    ImGui::Text("Now %d x %d, %.0f frames a second.", size.width, size.height, fps);
    ImGui::PopStyleColor();
    Note("The game runs at 60 frames a second: its blocks fall by the frame. Its picture is 16:9; wider "
         "and taller screens show the glow or black beside it.");
}

void Sound() {
    auto& v = LmOptions::Get();
    Row("Volume");
    int volume = v.volume;
    if (ImGui::SliderInt("##volume", &volume, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp)) {
        v.volume = volume;
        dirty = true;
    }
    Note("The game's own options set music and sound effects separately.");
}

void Controls(float scale) {
    auto& v = LmOptions::Get();
    const char* name = runtime_pad_gamepad_name ? runtime_pad_gamepad_name() : nullptr;
    ImGui::PushStyleColor(ImGuiCol_Text, SoftText);
    ImGui::Text("Controller: %s", name ? name : "none connected");
    ImGui::PopStyleColor();
    Toggle("Vibration", "##rumble", v.rumble);
    Row("Player 2");
    int second = v.keyboard_second ? 1 : 0;
    if (ImGui::Combo("##player2", &second, "Second controller\0Keyboard\0")) {
        v.keyboard_second = second == 1;
        dirty = true;
    }
    if (!runtime_pad_input_name) return;
    if (ImGui::BeginTable("##bindings", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Button", ImGuiTableColumnFlags_WidthStretch, 1.1f);
        ImGui::TableSetupColumn("Keyboard", ImGuiTableColumnFlags_WidthStretch, 1.3f);
        ImGui::TableSetupColumn("Controller", ImGuiTableColumnFlags_WidthStretch, 1.3f);
        ImGui::TableHeadersRow();
        for (int input = 0; runtime_pad_input_name(input); ++input) {
            ImGui::PushID(input);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(LabelOf(runtime_pad_input_name(input)));
            for (const int pad : {0, 1}) {
                ImGui::TableNextColumn();
                char names[256];
                runtime_pad_binding(input, pad, names, sizeof(names));
                const bool here = waiting.input == input && waiting.pad == pad;
                char text[300];
                SDL_snprintf(text, sizeof(text), "%s##%d", here ? "Press..." : names[0] ? names : "-", pad);
                if (here) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{Orange.x, Orange.y, Orange.z, 0.7f});
                if (ImGui::Button(text, ImVec2(-1.0f, 0.0f)) && !here) waiting = {input, pad};
                if (here) ImGui::PopStyleColor();
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::Dummy(ImVec2(0.0f, 4.0f * scale));
    if (ImGui::Button("Defaults") && runtime_pad_bind_defaults) {
        runtime_pad_bind_defaults();
        dirty = true;
    }
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, SoftText);
    ImGui::TextUnformatted("The left stick moves blocks too.");
    ImGui::PopStyleColor();
}

void GameTab() {
    Note("F1, Escape or both stick buttons open and close these options. F11 switches full screen, "
         "F12 saves a screenshot.");
    Toggle("Start window with Play", "##start_window", LmOptions::Get().start_window);
    ImGui::Spacing();
    if (!quit_asked) {
        if (ImGui::Button("Quit the game")) quit_asked = true;
        return;
    }
    Note("Quit now? The run in progress is lost; scores and unlocks are saved.");
    if (ImGui::Button("Quit")) {
        SDL_Event quit{};
        quit.type = SDL_EVENT_QUIT;
        SDL_PushEvent(&quit);
    }
    ImGui::SameLine();
    if (ImGui::Button("Keep playing")) quit_asked = false;
}
} // namespace

void ApplyStyle() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 4.0f;
    style.FrameRounding = 2.0f;
    style.GrabRounding = 2.0f;
    style.PopupRounding = 2.0f;
    style.TabRounding = 2.0f;
    style.WindowPadding = ImVec2(20.0f, 16.0f);
    style.FramePadding = ImVec2(10.0f, 6.0f);
    style.ItemSpacing = ImVec2(10.0f, 9.0f);
    style.WindowBorderSize = 0.0f;
    ImVec4* c = style.Colors;
    const auto orange = [](float alpha) { return ImVec4{Orange.x, Orange.y, Orange.z, alpha}; };
    c[ImGuiCol_WindowBg] = {0.05f, 0.05f, 0.06f, 0.94f};
    c[ImGuiCol_PopupBg] = {0.08f, 0.08f, 0.09f, 0.98f};
    c[ImGuiCol_FrameBg] = {0.17f, 0.17f, 0.19f, 1.0f};
    c[ImGuiCol_FrameBgHovered] = {0.24f, 0.24f, 0.27f, 1.0f};
    c[ImGuiCol_FrameBgActive] = {0.30f, 0.30f, 0.33f, 1.0f};
    c[ImGuiCol_Button] = c[ImGuiCol_FrameBg];
    c[ImGuiCol_ButtonHovered] = c[ImGuiCol_FrameBgHovered];
    c[ImGuiCol_ButtonActive] = orange(0.8f);
    c[ImGuiCol_Header] = orange(0.35f);
    c[ImGuiCol_HeaderHovered] = orange(0.45f);
    c[ImGuiCol_HeaderActive] = orange(0.7f);
    c[ImGuiCol_CheckMark] = Orange;
    c[ImGuiCol_SliderGrab] = Orange;
    c[ImGuiCol_SliderGrabActive] = Orange;
    c[ImGuiCol_NavCursor] = Orange;
    c[ImGuiCol_Tab] = {0.12f, 0.12f, 0.13f, 1.0f};
    c[ImGuiCol_TabHovered] = orange(0.5f);
    c[ImGuiCol_TabSelected] = orange(0.75f);
    c[ImGuiCol_TabSelectedOverline] = Orange;
    c[ImGuiCol_TableHeaderBg] = {0.12f, 0.12f, 0.13f, 1.0f};
}

bool Draw(float scale, float fps, bool appearing) {
    if (appearing) {
        waiting = {};
        quit_asked = false;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 area = viewport->WorkSize;
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + area.x * 0.5f, viewport->WorkPos.y + area.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(760.0f * scale, area.x * 0.94f), std::min(720.0f * scale, area.y * 0.94f)));
    ImGui::GetBackgroundDrawList()->AddRectFilled(
        viewport->WorkPos, ImVec2(viewport->WorkPos.x + area.x, viewport->WorkPos.y + area.y), IM_COL32(0, 0, 0, 110));
    bool open = true;
    ImGui::Begin("##options", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    if (appearing) ImGui::SetWindowFocus();
    ImGui::PushStyleColor(ImGuiCol_Text, Orange);
    ImGui::TextUnformatted("PC OPTIONS");
    ImGui::PopStyleColor();
    const float close = ImGui::CalcTextSize("Close").x + ImGui::GetStyle().FramePadding.x * 2.0f;
    ImGui::SameLine(ImGui::GetContentRegionMax().x - close);
    if (ImGui::Button("Close")) open = false;
    if (waiting.input < 0 && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup)) {
        const int step = int(ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) - int(ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false));
        if (step) wanted_tab = (tab + step + int(std::size(Tabs))) % int(std::size(Tabs));
    }
    if (ImGui::BeginTabBar("##tabs")) {
        for (int i = 0; i < int(std::size(Tabs)); ++i) {
            if (!ImGui::BeginTabItem(Tabs[i], nullptr, wanted_tab == i ? ImGuiTabItemFlags_SetSelected : 0)) continue;
            tab = i;
            ImGui::BeginChild("##page", ImVec2(0.0f, 0.0f), ImGuiChildFlags_NavFlattened);
            // Opened, or another page: the first setting is the chosen one.
            if (appearing || wanted_tab == i) ImGui::SetKeyboardFocusHere();
            ImGui::Spacing();
            switch (i) {
            case 0: Graphics(fps); break;
            case 1: Sound(); break;
            case 2: Controls(scale); break;
            default: GameTab(); break;
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    if (wanted_tab == tab) wanted_tab = -1;
    ImGui::End();
    if (dirty && !ImGui::IsAnyItemActive()) {
        dirty = false;
        LmOptions::Save();
    }
    return open;
}

bool WantsBack() {
    if (waiting.input >= 0) {
        waiting = {};
        return false;
    }
    return !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
}

bool TakeBinding(const SDL_Event& event) {
    if (waiting.input < 0 || !runtime_pad_bind) return false;
    int code = -1;
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        if (event.key.key == SDLK_ESCAPE) {
            waiting = {};
            return true;
        }
        if (event.key.repeat) return true;
        if (!waiting.pad) code = int(event.key.scancode);
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (waiting.pad) code = event.gbutton.button;
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (waiting.pad && event.gaxis.value > 20000 &&
            (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) {
            code = SDL_GAMEPAD_BUTTON_COUNT + (event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
        }
        break;
    default:
        return false;
    }
    if (code >= 0) {
        runtime_pad_bind(waiting.input, waiting.pad, code);
        waiting = {};
        Changed(true);
    }
    return true;
}
} // namespace LmMenu
