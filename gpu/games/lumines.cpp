// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// Lumines Remastered (update 1.05): a Unity 2017.2 game. The translator's generic paths run it; the
// only change to its code is the size it draws in.
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include "game_profile.h"
#include "lumines.h"
#include "options/lm_options.h"

namespace Game {
namespace {
constexpr const char* Serials[] = {"CUSA11624"};

// The engine's display set-up takes 1920 or 3840 columns by the display's height and refuses
// anything but 16:9. In its place: r15d = width, r13d = height, on to what follows the check.
constexpr std::uint64_t SizeCheck = 0x111f6fd;
constexpr std::uint64_t ScreenManager = 0x15e4128; // its address, for UnityEngine.Screen::SetResolution
constexpr std::uint64_t MinimumWidth = 1280;         // below it the engine does nothing
constexpr unsigned char SizeCheckCode[] = {
    0x43, 0x8d, 0x04, 0xff,       // lea eax, [r15 + r15 * 8]
    0x89, 0xc1,                   // mov ecx, eax
    0xc1, 0xf9, 0x1f,             // sar ecx, 31
    0xc1, 0xe9, 0x1c,             // shr ecx, 28
    0x01, 0xc1,                   // add ecx, eax
    0xc1, 0xf9, 0x04,             // sar ecx, 4
    0x41, 0x39, 0xcd,             // cmp r13d, ecx
    0x0f, 0x85, 0x86, 0, 0, 0,    // jne: refused
};

unsigned char* patched_image = nullptr;
LmOptions::Size applied;

void WriteSize(unsigned char* at, LmOptions::Size size) {
    const std::uint32_t width = std::uint32_t(size.width), height = std::uint32_t(size.height);
    at[0] = 0x41, at[1] = 0xbf, std::memcpy(at + 2, &width, 4);  // mov r15d, width
    at[6] = 0x41, at[7] = 0xbd, std::memcpy(at + 8, &height, 4); // mov r13d, height
    std::memset(at + 12, 0x90, sizeof(SizeCheckCode) - 12);
    applied = size;
}

void PatchImage(unsigned char* image, std::uint64_t size) {
    unsigned char* at = image + SizeCheck;
    if (size < SizeCheck + sizeof(SizeCheckCode) || std::memcmp(at, SizeCheckCode, sizeof(SizeCheckCode))) {
        std::printf("Lumines: the display set-up is not the known one; it stays at 1920x1080\n");
        return;
    }
    WriteSize(at, LmOptions::GameSize());
    patched_image = image;
}
} // namespace

void LuminesFrame() {
    const LmOptions::Size size = LmOptions::GameSize();
    if (!patched_image || size == applied) {
        return;
    }
    unsigned char* at = patched_image + SizeCheck;
    auto* page = reinterpret_cast<void*>(reinterpret_cast<std::uintptr_t>(at) & ~std::uintptr_t{0x3fff});
    if (mprotect(page, 0x8000, PROT_READ | PROT_WRITE | PROT_EXEC)) {
        return;
    }
    WriteSize(at, size);
    mprotect(page, 0x8000, PROT_READ | PROT_EXEC);
    // The engine's own SetResolution(width, height, full screen, refresh rate): waits for the GPU,
    // then makes and registers new display buffers.
    void* manager;
    std::memcpy(&manager, patched_image + ScreenManager, sizeof(manager));
    using SetResolution = int(__attribute__((sysv_abi)) *)(void*, int, int, int, int);
    SetResolution set;
    std::memcpy(&set, *static_cast<unsigned char**>(manager) + 0x10, sizeof(set));
    set(manager, size.width < int(MinimumWidth) ? int(MinimumWidth) : size.width, size.height, 1, 0);
}

extern const Profile LuminesProfile = {
    .name = "Lumines Remastered",
    .serials = Serials,
    .patch_image = PatchImage,
};
} // namespace Game
