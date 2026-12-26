// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
/* runtime_pad.c part: the second player (2P Battle): the second gamepad, or the keyboard while the
 * first player has the gamepad (option "player2"). The game sees a second user who logs in when
 * that device is there and out when it goes (runtime_services.c).
 * #included by runtime_pad.c in order (one translation unit: it shares that file's
 * statics); not compiled on its own. */
static SDL_Gamepad *second;
/* The first gamepad that is not the first player's; looked for once a second; called under lock. */
static SDL_Gamepad *second_gamepad(void) {
    static uint64_t last_scan;
    SDL_Gamepad *first=current_gamepad();
    if (second && (!SDL_GamepadConnected(second) || !first ||
                   SDL_GetGamepadID(second)==SDL_GetGamepadID(first))) {
        SDL_CloseGamepad(second); second=NULL;
        puts("Runtime: second gamepad gone");
    }
    const uint64_t now=now_us();
    if (!second && first && now-last_scan>1000000) {
        last_scan=now;
        int count=0;
        SDL_JoystickID *ids=SDL_GetGamepads(&count);
        for (int i=0; ids && i<count && !second; ++i)
            if (ids[i]!=SDL_GetGamepadID(first)) second=SDL_OpenGamepad(ids[i]);
        SDL_free(ids);
        if (second) printf("Runtime: second gamepad connected: %s\n",SDL_GetGamepadName(second));
    }
    return second;
}
/* The keyboard is the second player's: only while the first has a gamepad to play with. */
static int keyboard_is_second(void) { return bbgpu_keyboard_player()==2 && current_gamepad()!=NULL; }
int runtime_pad_second_present(void) {
    pthread_mutex_lock(&lock);
    const int present=keyboard_is_second() || second_gamepad()!=NULL;
    pthread_mutex_unlock(&lock);
    return present;
}
/* Plain sticks (no per-controller neutral): a small dead zone. */
static uint8_t plain_axis(SDL_Gamepad *g, SDL_GamepadAxis axis) {
    const int v=SDL_GetGamepadAxis(g,axis)/256;
    return (uint8_t)(abs(v)<=12 ? 128 : v+128);
}
static void sample_second(PadData *d) {
    memset(d,0,sizeof(*d));
    d->left_x=d->left_y=d->right_x=d->right_y=128;
    d->orientation[3]=1.0f; d->acceleration[1]=1.0f;
    d->timestamp=now_us(); d->connected_count=1;
    if (!bindings_ready) { load_bindings(); bindings_ready=1; }
    const int keyboard=keyboard_is_second();
    SDL_Gamepad *g=second_gamepad();
    d->connected=keyboard || g;
    if (bbgpu_overlay_captures_input()) return;
    if (g) {
        for (int i=IN_CROSS;i<=IN_RIGHT;++i) {
            const int v=pad_value(g,i);
            if (i==IN_L2) d->l2=(uint8_t)v;
            if (i==IN_R2) d->r2=(uint8_t)v;
            if (v>30 && i!=IN_TOUCHPAD_RIGHT) d->buttons|=input_buttons[i];
        }
        d->left_x=plain_axis(g,SDL_GAMEPAD_AXIS_LEFTX); d->left_y=plain_axis(g,SDL_GAMEPAD_AXIS_LEFTY);
        d->right_x=plain_axis(g,SDL_GAMEPAD_AXIS_RIGHTX); d->right_y=plain_axis(g,SDL_GAMEPAD_AXIS_RIGHTY);
    }
    if (keyboard && SDL_WasInit(SDL_INIT_VIDEO)) apply_keyboard(d,SDL_GetKeyboardState(NULL));
    d->buttons|=injected_second;
}
