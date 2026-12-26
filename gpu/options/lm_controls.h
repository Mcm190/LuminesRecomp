/* SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 * The controls, for the options menu (src/runtime_pad/bindings.c). Weak: tools link the GPU library
 * without the runtime. */
#ifndef LM_CONTROLS_H
#define LM_CONTROLS_H
#ifdef __cplusplus
extern "C" {
#endif
#ifdef _WIN32
#define LM_WEAK
#else
#define LM_WEAK __attribute__((weak))
#endif
/* The inputs that can be bound, in the menu's order: "cross", ...; NULL past the last. */
const char *runtime_pad_input_name(int input) LM_WEAK;
/* What it is bound to, comma-separated: keys (pad 0) or gamepad buttons (pad 1), as in lumines.ini. */
void runtime_pad_binding(int input, int pad, char *out, int size) LM_WEAK;
/* Binds it to one SDL scancode, or SDL gamepad button (+ the two triggers, the next numbers). An
 * input that had it loses it. */
void runtime_pad_bind(int input, int pad, int code) LM_WEAK;
void runtime_pad_bind_defaults(void) LM_WEAK;
/* The name of the gamepad in use, or NULL. */
const char *runtime_pad_gamepad_name(void) LM_WEAK;
#ifdef __cplusplus
}
#endif
#endif
