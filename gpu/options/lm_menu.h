// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
union SDL_Event;

namespace LmMenu {
/// The PC options, over the game: one ImGui window. Returns false when the player closes it.
/// `appearing`: the first frame after opening.
bool Draw(float scale, float fps, bool appearing);
/// The menu waits for a key or button to bind: true when it took the event.
bool TakeBinding(const SDL_Event& event);
/// Escape, or Circle on a gamepad: false when there is something in the menu to go back from first.
bool WantsBack();
void ApplyStyle();
} // namespace LmMenu
