// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <filesystem>
#include <functional>
#include <string>

/// Turns the game's own executable and modules into the one image the runtime starts. Nothing is
/// decrypted: the dump has to hold plain (already decrypted) files. The game is only read.
namespace Converter {

struct Game {
    std::filesystem::path folder; ///< holds eboot.bin and sce_sys
    std::string title, title_id, version;
};

/// The game's folder from what the player chose: that folder, its eboot.bin, or a folder up to two
/// levels above. Otherwise what is wrong, with a sentence for the player in `error`.
enum class Found { Yes, NoGame, OtherGame };
Found Find(const std::filesystem::path& chosen, Game& game, std::string& error);

/// Whether `out` holds this game converted by this version of the converter.
bool Ready(const std::filesystem::path& out);

/// Converts into `out` (boot-linked.bin, modules.txt, content.bin). `progress`: 0 to 1.
bool Run(const Game& game, const std::filesystem::path& out, const std::function<void(float)>& progress,
         std::string& error);

} // namespace Converter
