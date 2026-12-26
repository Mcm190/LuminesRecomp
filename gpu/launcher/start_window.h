// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "launcher/converter.h"

namespace StartWindow {
enum class Result { Play, Closed, NoWindow };
/// The window before the game: choose the dump, convert it, Play. `game` comes with the game known
/// from last time (its folder is empty when there is none) and leaves with the chosen one.
Result Show(Converter::Game& game, const std::filesystem::path& converted, const std::string& message);
/// Remembers where the game is.
void Remember(const std::filesystem::path& data, const std::filesystem::path& game);
} // namespace StartWindow
