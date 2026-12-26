// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/start_window.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <fstream>
#include <mutex>
#include <thread>

#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlrenderer3.h"
#include "imgui.h"
#include "options/lm_menu.h"
#include "options/lm_options.h"

extern "C" const unsigned char bb_font_ttf[];
extern "C" const unsigned char bb_font_ttf_end[];

namespace StartWindow {
namespace {
namespace fs = std::filesystem;
constexpr ImVec4 SoftText{0.75f, 0.77f, 0.81f, 1.0f};
constexpr ImVec4 Warning{1.0f, 0.55f, 0.45f, 1.0f};

std::string Text(const fs::path& path) {
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

/// The folder dialog answers later, on any thread.
struct Chosen {
    std::mutex mutex;
    std::string folder, error;
    bool there = false;
} chosen;

void SDLCALL OnFolder(void*, const char* const* files, int) {
    std::scoped_lock lock{chosen.mutex};
    if (!files) {
        chosen.error = std::string("The folder dialog cannot be shown (") + SDL_GetError() +
                       "). Drop the folder on this window instead.";
    } else if (files[0]) {
        chosen.folder = files[0];
        chosen.there = true;
    }
}

/// Falling squares in two colours and the line that sweeps over them: drawn here, nothing from the
/// game.
void Background(ImDrawList* list, ImVec2 area, double seconds) {
    list->AddRectFilledMultiColor({0, 0}, area, IM_COL32(16, 18, 34, 255), IM_COL32(32, 16, 38, 255),
                                  IM_COL32(12, 12, 20, 255), IM_COL32(10, 14, 28, 255));
    const float cell = area.x / 26.0f;
    const int columns = 26, rows = int(area.y / cell) + 1;
    const float beat = float(std::fmod(seconds / 6.0, 1.0)) * area.x;
    for (int x = 0; x < columns; ++x) {
        const unsigned seed = unsigned(x) * 2654435761u;
        const int height = 1 + int(seed >> 13) % 4;
        for (int y = 0; y < height; ++y) {
            const bool warm = (seed >> (y * 3 + 4)) & 1;
            const float left = float(x) * cell, top = area.y - float(y + 1) * cell;
            const float behind = beat - left;
            const float lit = behind > 0 ? std::exp(-behind / (cell * 5.0f)) : 0.0f;
            const int alpha = int(46.0f + 150.0f * lit);
            list->AddRectFilled({left + 1, top + 1}, {left + cell - 1, top + cell - 1},
                                warm ? IM_COL32(255, 153, 0, alpha) : IM_COL32(225, 228, 235, alpha), cell * 0.08f);
        }
    }
    for (int piece = 0; piece < 3; ++piece) {
        const double fall = std::fmod(seconds * 0.09 + piece * 0.37, 1.0);
        const int step = int(seconds * 0.09 + piece * 0.37);
        const float left = float(((step * 7 + piece * 9) % (columns - 2))) * cell;
        const float top = float(int(fall * (rows + 2)) - 2) * cell;
        for (int part = 0; part < 4; ++part) {
            const bool warm = (unsigned(step * 5 + piece * 3 + 6) >> part) & 1;
            const float px = left + float(part & 1) * cell, py = top + float(part >> 1) * cell;
            list->AddRectFilled({px + 1, py + 1}, {px + cell - 1, py + cell - 1},
                                warm ? IM_COL32(255, 153, 0, 70) : IM_COL32(225, 228, 235, 70), cell * 0.08f);
        }
    }
    list->AddRectFilledMultiColor({beat - cell * 3.0f, 0}, {beat, area.y}, IM_COL32(255, 170, 40, 0),
                                  IM_COL32(255, 170, 40, 60), IM_COL32(255, 170, 40, 60), IM_COL32(255, 170, 40, 0));
    list->AddLine({beat, 0}, {beat, area.y}, IM_COL32(255, 214, 120, 160), 2.0f);
}

void Row(const char* label) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.42f);
    ImGui::SetNextItemWidth(-1.0f);
}
} // namespace

void Remember(const fs::path& data, const fs::path& game) {
    const std::string now = Text(game);
    std::string before;
    std::getline(std::ifstream(data / "game.txt", std::ios::binary), before);
    if (before != now) {
        std::ofstream(data / "game.txt", std::ios::binary) << now << "\n";
    }
}

Result Show(Converter::Game& game, const fs::path& converted, const std::string& first_message) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        return Result::NoWindow;
    }
    float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    scale = std::clamp(scale > 0 ? scale : 1.0f, 1.0f, 3.0f);
    SDL_Rect usable{0, 0, 1280, 800};
    SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable);
    // A Steam Deck's screen, or a small laptop's, is filled rather than overrun.
    const int width = std::min(int(920 * scale), usable.w), height = std::min(int(580 * scale), usable.h);
    SDL_Window* window = SDL_CreateWindow("Lumines Remastered Recompiled", width, height,
                                          SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, nullptr) : nullptr;
    if (!renderer) {
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
        return Result::NoWindow;
    }
    SDL_SetRenderVSync(renderer, 1);
    ImGuiContext* const context = ImGui::CreateContext();
    ImGui::SetCurrentContext(context);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    LmMenu::ApplyStyle();
    ImGui::GetStyle().ScaleAllSizes(scale);
    ImFontConfig font;
    font.FontDataOwnedByAtlas = false;
    io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(bb_font_ttf), int(bb_font_ttf_end - bb_font_ttf),
                                   19.0f * scale, &font);
    ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer3_Init(renderer);

    std::string message = first_message;
    std::atomic<float> progress{0.0f};
    std::atomic<int> state{0}; // 0 nothing, 1 converting, 2 done, 3 failed
    std::string convert_error;
    std::thread converter;
    bool known = !game.folder.empty(), focus = true;
    Result result = Result::Closed;

    const auto choose = [&](const std::string& folder) {
        Converter::Game next;
        message.clear();
        if (Converter::Find(fs::path(reinterpret_cast<const char8_t*>(folder.c_str())), next, message) ==
            Converter::Found::Yes) {
            game = next;
            known = focus = true;
        }
    };
    const auto convert = [&] {
        if (converter.joinable()) converter.join();
        progress = 0.0f;
        state = 1;
        converter = std::thread([&] {
            const bool good = Converter::Run(game, converted, [&](float done) { progress = done; }, convert_error);
            state = good ? 2 : 3;
        });
    };

    const char* const shot = SDL_getenv("LM_WINDOW_SHOT"); // a picture of the window, for the README
    bool ready = Converter::Ready(converted);
    for (bool open = true; open;) {
        for (SDL_Event event; SDL_PollEvent(&event);) {
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) open = false;
            if (event.type == SDL_EVENT_DROP_FILE && event.drop.data && state != 1) choose(event.drop.data);
        }
        {
            std::scoped_lock lock{chosen.mutex};
            if (!chosen.error.empty()) message = std::move(chosen.error), chosen.error.clear();
            if (chosen.there && state != 1) {
                chosen.there = false;
                choose(chosen.folder);
            }
        }
        if (state >= 2) {
            converter.join();
            if (state == 2) {
                result = Result::Play;
                open = false;
            } else {
                message = "The game could not be converted. " + convert_error;
            }
            state = 0;
        }

        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        const ImVec2 area = io.DisplaySize;
        Background(ImGui::GetBackgroundDrawList(), area, double(SDL_GetTicks()) / 1000.0);
        ImGui::SetNextWindowPos({area.x * 0.5f, area.y * 0.5f}, ImGuiCond_Always, {0.5f, 0.5f});
        ImGui::SetNextWindowSize({std::min(620.0f * scale, area.x * 0.94f), 0.0f});
        ImGui::Begin("##start", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::PushFont(nullptr, 30.0f * scale);
        ImGui::TextUnformatted("Lumines Remastered");
        ImGui::PopFont();
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{1.0f, 0.6f, 0.0f, 1.0f});
        ImGui::TextUnformatted("RECOMPILED");
        ImGui::PopStyleColor();
        ImGui::Spacing();

        const bool busy = state == 1;
        ImGui::BeginDisabled(busy);
        ImGui::PushStyleColor(ImGuiCol_Text, SoftText);
        if (known) {
            ImGui::TextWrapped("%s", Text(game.folder).c_str());
        } else {
            ImGui::TextWrapped("Choose the folder of your own Lumines Remastered dump (CUSA11624, version 1.05). It "
                               "holds eboot.bin and sce_sys. You can also drop the folder here.");
        }
        ImGui::PopStyleColor();
        if (!message.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, Warning);
            ImGui::TextWrapped("%s", message.c_str());
            ImGui::PopStyleColor();
        }
        ImGui::Spacing();
        const ImVec2 wide{-1.0f, 44.0f * scale};
        if (busy) {
            ImGui::ProgressBar(progress, wide, "Getting the game ready...");
        } else if (known) {
            if (focus) ImGui::SetKeyboardFocusHere();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{0.92f, 0.52f, 0.0f, 1.0f});
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{1.0f, 0.62f, 0.1f, 1.0f});
            if (ImGui::Button("Play", wide)) {
                if (ready) {
                    result = Result::Play;
                    open = false;
                } else {
                    convert();
                }
            }
            ImGui::PopStyleColor(2);
        }
        if (!known && focus) ImGui::SetKeyboardFocusHere();
        focus = false;
        if (ImGui::Button(known ? "Choose another folder" : "Choose the game's folder",
                          known ? ImVec2{0.0f, 0.0f} : wide)) {
            SDL_ShowOpenFolderDialog(OnFolder, nullptr, window, nullptr, false);
        }
        if (known) {
            ImGui::Spacing();
            auto& v = LmOptions::Get();
            bool changed = false;
            Row("Resolution");
            if (ImGui::BeginCombo("##resolution", LmOptions::Resolutions[v.resolution].label, ImGuiComboFlags_HeightLargest)) {
                for (int i = 0; i < LmOptions::ResolutionCount; ++i) {
                    if (ImGui::Selectable(LmOptions::Resolutions[i].label, i == v.resolution)) {
                        v.resolution = i;
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
            Row("Full screen");
            bool on = v.fullscreen;
            if (ImGui::Checkbox("##fullscreen", &on)) v.fullscreen = on, changed = true;
            Row("Skip this window");
            on = !v.start_window;
            if (ImGui::Checkbox("##skip", &on)) v.start_window = !on, changed = true;
            if (changed) LmOptions::Save(false);
            ImGui::PushStyleColor(ImGuiCol_Text, SoftText);
            ImGui::TextWrapped("In the game, F1, Escape or both stick buttons open all the options.");
            ImGui::PopStyleColor();
        }
        ImGui::EndDisabled();
        ImGui::End();
        ImGui::Render();
        int pixels_w = 0, pixels_h = 0;
        SDL_GetRenderOutputSize(renderer, &pixels_w, &pixels_h);
        SDL_SetRenderScale(renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
        SDL_SetRenderDrawColor(renderer, 12, 12, 20, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
        if (shot && SDL_GetTicks() > 3000) {
            if (SDL_Surface* picture = SDL_RenderReadPixels(renderer, nullptr)) {
                SDL_SaveBMP(picture, shot);
                SDL_DestroySurface(picture);
            }
            open = false;
        }
        SDL_RenderPresent(renderer);
    }
    if (converter.joinable()) converter.join();
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext(context);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}
} // namespace StartWindow
