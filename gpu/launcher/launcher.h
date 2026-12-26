// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/// What a player starts: finds the game, converts it once, shows the first window, and runs the
/// game as a process of its own (this program again, with the runtime's arguments). Returns the
/// exit code: 0; 1 the game stopped with an error; 2 no game there; 3 another game or version;
/// 4 cancelled; 5 the conversion failed; 64 wrong arguments.
int lm_launcher(int argc, char** argv);
#ifdef __cplusplus
}
#endif
