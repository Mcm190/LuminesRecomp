// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// gettid for glibc before 2.30 (the AppImage is built with 2.28, so that it runs on older
// distributions too). CMake includes it in every file then, before anything else: no headers here.
#pragma once
static inline __attribute__((unused)) int gettid(void) {
    long id;
    __asm__ volatile("syscall" : "=a"(id) : "a"(186L) : "rcx", "r11", "memory");
    return (int)id;
}
