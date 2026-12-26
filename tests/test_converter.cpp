// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// The converter's refusals: nothing there, another game, another version, a damaged description.
// (That its output is right is checked with the game, which is not in the repository.)
#include "launcher/converter.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>

namespace fs = std::filesystem;

static void Sfo(const fs::path& path, const std::map<std::string, std::string>& values) {
    std::string keys, texts, index;
    const auto put = [](std::string& to, std::uint64_t value, int bytes) {
        for (int i = 0; i < bytes; ++i) to += char(value >> (8 * i));
    };
    for (const auto& [key, value] : values) {
        put(index, keys.size(), 2);
        put(index, 0x204, 2);
        put(index, value.size() + 1, 4);
        put(index, value.size() + 1, 4);
        put(index, texts.size(), 4);
        keys += key + '\0';
        texts += value + '\0';
    }
    std::string file("\0PSF", 4);
    put(file, 0x101, 4);
    put(file, 20 + index.size(), 4);
    put(file, 20 + index.size() + keys.size(), 4);
    put(file, values.size(), 4);
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << file << index << keys << texts;
}

int main() {
    const fs::path root = fs::temp_directory_path() / "lumines-converter-test";
    fs::remove_all(root);
    fs::create_directories(root / "dump/inside");
    Converter::Game game;
    std::string error;
    using Converter::Found;
    assert(Converter::Find(root / "nowhere", game, error) == Found::NoGame && !error.empty());
    assert(Converter::Find(root, game, error) == Found::NoGame);

    const fs::path dump = root / "dump/inside";
    std::ofstream(dump / "eboot.bin") << "not a program";
    std::ofstream((fs::create_directories(dump / "sce_sys"), dump / "sce_sys/param.sfo")) << "broken";
    assert(Converter::Find(root, game, error) == Found::NoGame);
    Sfo(dump / "sce_sys/param.sfo", {{"TITLE", "Another"}, {"TITLE_ID", "CUSA00001"}, {"APP_VER", "01.05"}});
    assert(Converter::Find(root, game, error) == Found::OtherGame);
    assert(error.find("CUSA00001") != std::string::npos);
    Sfo(dump / "sce_sys/param.sfo", {{"TITLE", "Lumines"}, {"TITLE_ID", "CUSA11624"}, {"APP_VER", "01.00"}});
    assert(Converter::Find(dump / "eboot.bin", game, error) == Found::OtherGame);
    assert(error.find("01.00") != std::string::npos);

    // The right game with files missing, then with files that are no programs.
    Sfo(dump / "sce_sys/param.sfo", {{"TITLE", "Lumines"}, {"TITLE_ID", "CUSA11624"}, {"APP_VER", "01.05"}});
    assert(Converter::Find(root, game, error) == Found::NoGame);
    assert(error.find("libc.prx") != std::string::npos);
    for (const char* name : {"sce_module/libc.prx", "sce_module/libSceFios2.prx", "sce_module/libSceNpToolkit2.prx",
                             "Media/Modules/Il2CppUserAssemblies.prx", "Media/Modules/PS4Util.prx",
                             "Media/Plugins/SavedGames.prx", "Media/Plugins/UnityNpToolkit2.prx",
                             "Media/Plugins/PS4sceSystemServiceParamGetInt_plugin.prx"}) {
        fs::create_directories((dump / name).parent_path());
        std::ofstream(dump / name) << "";
    }
    assert(Converter::Find(root, game, error) == Found::Yes && game.folder == dump);
    assert(!Converter::Run(game, root / "out", {}, error) && error.find("eboot.bin") != std::string::npos);
    assert(!Converter::Ready(root / "out"));
    fs::remove_all(root);
    std::puts("converter: refusals pass");
}
