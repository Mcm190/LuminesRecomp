// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#define _GNU_SOURCE
#include <assert.h>
#include <unistd.h>
#include "../src/runtime_pad.c"

static int capture;
int bbgpu_overlay_captures_input(void) { return capture; }
void bbgpu_mouse_take(double *dx, double *dy, int *up, int *down) { *dx=*dy=0; *up=*down=0; }
void bbgpu_filter_pad(uint32_t *buttons, const uint8_t *sticks) { (void)buttons; (void)sticks; }
int bbgpu_pointer_wanted(void) { return 0; }
int runtime_memory_low_info(uintptr_t address, int *prot, uintptr_t *end) { (void)address; (void)prot; (void)end; return 0; }
int bbgpu_video_active(void) { return 0; }
int bbgpu_world_active(void) { return 1; }
unsigned long long bbgpu_world_us(void) { return 0; }
int bbgpu_video_skip(void) { return 0; }
static int keyboard_player=1;
int bbgpu_keyboard_player(void) { return keyboard_player; }
void runtime_re_watch_tick(const void *pad_buffer, uint64_t reads) { (void)pad_buffer; (void)reads; }
uintptr_t runtime_libc_base;
uintptr_t runtime_lookup(const RuntimeExport *table, size_t count, const char *name) {
    (void)table; (void)count; (void)name;
    return 0;
}

static void inject(const char *path, const char *tokens) {
    FILE *f=fopen(path,"w");
    assert(f);
    fputs(tokens,f);
    fclose(f);
    usleep(25000);
}

static void update(PadData *data) {
    SDL_UpdateJoysticks(); SDL_UpdateGamepads();
    assert(pad_read_state(1,data)==0);
}
static void release(SDL_Joystick *joystick) {
    for (int i=0;i<SDL_GAMEPAD_BUTTON_COUNT;++i) assert(SDL_SetJoystickVirtualButton(joystick,i,false));
    for (int i=0;i<SDL_GAMEPAD_AXIS_COUNT;++i) assert(SDL_SetJoystickVirtualAxis(joystick,i,i<SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? 0 : -32768));
}
/* Each control of a controller, one at a time, with the default bindings; then a changed one. */
static void every_control(SDL_Joystick *joystick) {
    static const struct { int button; uint32_t game; } map[]={
        {SDL_GAMEPAD_BUTTON_SOUTH,BTN_CROSS}, {SDL_GAMEPAD_BUTTON_EAST,BTN_CIRCLE},
        {SDL_GAMEPAD_BUTTON_WEST,BTN_SQUARE}, {SDL_GAMEPAD_BUTTON_NORTH,BTN_TRIANGLE},
        {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,BTN_L1}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,BTN_R1},
        {SDL_GAMEPAD_BUTTON_LEFT_STICK,BTN_L3}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK,BTN_R3},
        {SDL_GAMEPAD_BUTTON_START,BTN_OPTIONS}, {SDL_GAMEPAD_BUTTON_BACK,BTN_TOUCHPAD},
        {SDL_GAMEPAD_BUTTON_DPAD_UP,BTN_UP}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN,BTN_DOWN},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT,BTN_LEFT}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT,BTN_RIGHT},
    };
    PadData data;
    runtime_pad_bind_defaults();
    release(joystick); update(&data);
    assert(data.buttons==0 && data.connected);
    for (size_t i=0;i<sizeof(map)/sizeof(*map);++i) {
        assert(SDL_SetJoystickVirtualButton(joystick,map[i].button,true)); update(&data);
        assert(data.buttons==map[i].game);
        assert(SDL_SetJoystickVirtualButton(joystick,map[i].button,false)); update(&data);
        assert(data.buttons==0);
    }
    assert(SDL_SetJoystickVirtualAxis(joystick,SDL_GAMEPAD_AXIS_LEFT_TRIGGER,32767)); update(&data);
    assert(data.buttons==BTN_L2 && data.l2==255 && data.r2==0);
    release(joystick);
    assert(SDL_SetJoystickVirtualAxis(joystick,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,32767)); update(&data);
    assert(data.buttons==BTN_R2 && data.r2==255 && data.l2==0);
    release(joystick);
    assert(SDL_SetJoystickVirtualAxis(joystick,SDL_GAMEPAD_AXIS_LEFTX,-32768)); update(&data);
    assert(data.left_x<=2 && data.left_y>=126 && data.left_y<=130);
    assert(SDL_SetJoystickVirtualAxis(joystick,SDL_GAMEPAD_AXIS_LEFTX,32767)); update(&data);
    assert(data.left_x>=253);
    release(joystick);
    assert(SDL_SetJoystickVirtualAxis(joystick,SDL_GAMEPAD_AXIS_LEFTY,32767)); update(&data);
    assert(data.left_y>=253);
    release(joystick); update(&data);
    /* From the menu: cross on the left shoulder. The button's old use is gone, and no other changes. */
    int cross=0; char names[64];
    while (strcmp(runtime_pad_input_name(cross),"cross")) ++cross;
    runtime_pad_bind(cross,1,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    runtime_pad_binding(cross,1,names,sizeof names);
    assert(!strcmp(names,"leftshoulder"));
    assert(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,true)); update(&data);
    assert(data.buttons==BTN_CROSS);
    release(joystick);
    assert(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_EAST,true)); update(&data);
    assert(data.buttons==BTN_CIRCLE);
    release(joystick);
    runtime_pad_bind_defaults(); update(&data);
}

int main(void) {
    char path[]="/tmp/lumines-pad-test-XXXXXX";
    int fd=mkstemp(path);
    assert(fd>=0);
    close(fd);
    setenv("BB_PAD_FILE",path,1);
    /* lumines.ini controls: buttons moved, a trigger as a button and a button as a trigger. */
    char config[]="/tmp/lumines-pad-config-XXXXXX";
    int config_fd=mkstemp(config);
    assert(config_fd>=0);
    const char controls[]="upscaler=fsr3\npad.cross=b\npad.circle=a\npad.r2=rightshoulder\n"
                          "pad.r1=righttrigger\nkey.cross=X, Space\npad.bogus=a\n"
                          "key.l3=Left Ctrl+C, Keypad +\nkey.r3=C\nkey.square=\n";
    assert(write(config_fd,controls,sizeof(controls)-1)==(ssize_t)(sizeof(controls)-1));
    close(config_fd);
    setenv("BB_CONFIG",config,1);
    setenv("SDL_VIDEODRIVER","dummy",1);
    /* Only the virtual test controller is a gamepad, whatever is plugged in. */
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT,"0x1d50/0x6189");
    assert(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMEPAD));
    /* The keyboard defaults: the arrows and WASD move, Escape is the port's menu, not the game's. */
    bind_defaults();
    assert(bindings[IN_LEFT].keys[0]==SDL_SCANCODE_LEFT && bindings[IN_LEFT].keys[1]==SDL_SCANCODE_A);
    assert(bindings[IN_OPTIONS].keys[0]==SDL_SCANCODE_P);
    for (int i=0;i<IN_COUNT;++i) for (int j=0;j<bindings[i].key_count;++j) assert(bindings[i].keys[j]!=SDL_SCANCODE_ESCAPE);
    /* A chord on the keyboard: C alone (bound above) is R3, Ctrl+C is L3 and not R3 too. */
    load_bindings();
    assert(bindings[IN_L3].key_count==2 && bindings[IN_L3].keys[0]==SDL_SCANCODE_C &&
           bindings[IN_L3].mods[0]==SDL_SCANCODE_LCTRL && bindings[IN_L3].keys[1]==SDL_SCANCODE_KP_PLUS &&
           bindings[IN_L3].mods[1]<0);
    {
        bool keys[SDL_SCANCODE_COUNT]={0};
        keys[SDL_SCANCODE_C]=true;
        assert(key_down(keys,IN_R3) && !key_down(keys,IN_L3));
        keys[SDL_SCANCODE_LCTRL]=true;
        assert(key_down(keys,IN_L3) && !key_down(keys,IN_R3));
    }
    assert(pad_init()==0 && pad_open(1,0,0,NULL)==1);
    PadData data;
    inject(path,"cross l3 touchpad_left");
    assert(pad_read_state(1,&data)==0);
    assert((data.buttons & (BTN_CROSS|BTN_L3|BTN_TOUCHPAD))==(BTN_CROSS|BTN_L3|BTN_TOUCHPAD));
    /* A new touch gets a new id (1..127), as from a DualShock 4: the game ignores id 0. */
    assert(data.touch_count==1 && data.touches[0].x==480 && data.touches[0].y==471 && data.touches[0].id==1);
    inject(path,"touchpad_right");
    assert(pad_read_state(1,&data)==0 && data.touch_count==1 && data.touches[0].x==1440);
    inject(path,"");
    assert(pad_read_state(1,&data)==0 && data.buttons==0 && data.touch_count==0);

    SDL_VirtualJoystickTouchpadDesc touch={.nfingers=2};
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type=SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes=SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;
    desc.button_mask=(1u<<SDL_GAMEPAD_BUTTON_COUNT)-1;
    desc.axis_mask=(1u<<SDL_GAMEPAD_AXIS_COUNT)-1;
    desc.name="bbport test controller";
    desc.vendor_id=0x1d50;
    desc.product_id=0x6189;
    desc.ntouchpads=1;
    desc.touchpads=&touch;
    SDL_JoystickID id=SDL_AttachVirtualJoystick(&desc);
    assert(id!=0);
    SDL_Joystick *joystick=SDL_OpenJoystick(id);
    assert(joystick);
    assert(SDL_SetJoystickVirtualTouchpad(joystick,0,0,true,0.75f,0.5f,1.0f));
    assert(SDL_SetJoystickVirtualTouchpad(joystick,0,1,true,0.25f,1.0f,1.0f));
    assert(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_TOUCHPAD,true));
    SDL_UpdateJoysticks();
    SDL_UpdateGamepads();
    assert(pad_read_state(1,&data)==0);
    assert(gamepad && data.touch_count==2 && (data.buttons & BTN_TOUCHPAD));
    assert(data.touches[0].x==1439 && data.touches[0].y==471 && data.touches[0].id==2);
    assert(data.touches[1].x==480 && data.touches[1].y==942 && data.touches[1].id==3);
    capture=1;
    assert(pad_read_state(1,&data)==0 && data.touch_count==0 && data.buttons==0);
    capture=0;
    assert(SDL_SetJoystickVirtualTouchpad(joystick,0,0,false,0,0,0));
    assert(SDL_SetJoystickVirtualTouchpad(joystick,0,1,false,0,0,0));
    SDL_UpdateJoysticks();
    SDL_UpdateGamepads();
    assert(pad_read_state(1,&data)==0 && data.touch_count==1 && data.touches[0].x==480);
    assert(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_TOUCHPAD,false));
    assert(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_EAST,true));
    assert(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,true));
    assert(SDL_SetJoystickVirtualAxis(joystick,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,32767));
    SDL_UpdateJoysticks();
    SDL_UpdateGamepads();
    assert(pad_read_state(1,&data)==0);
    assert(data.buttons==(BTN_CROSS|BTN_R2|BTN_R1) && data.r2==255);
    assert(bindings[IN_CROSS].key_count==2 && bindings[IN_CROSS].keys[0]==SDL_SCANCODE_X &&
           bindings[IN_CROSS].keys[1]==SDL_SCANCODE_SPACE);
    release(joystick);
    every_control(joystick);
    SDL_CloseJoystick(joystick);
    /* Unplugged while playing, and plugged in again: the same controller goes on. */
    assert(SDL_DetachVirtualJoystick(id));
    SDL_UpdateJoysticks(); SDL_UpdateGamepads();
    assert(pad_read_state(1,&data)==0 && data.buttons==0);
    id=SDL_AttachVirtualJoystick(&desc);
    joystick=SDL_OpenJoystick(id);
    assert(joystick);
    for (int i=0;i<200 && !gamepad;++i) { SDL_UpdateGamepads(); assert(pad_read_state(1,&data)==0); usleep(20000); }
    assert(gamepad);
    every_control(joystick);
    SDL_CloseJoystick(joystick);
    if (gamepad) SDL_CloseGamepad(gamepad);
    gamepad=NULL;
    assert(SDL_DetachVirtualJoystick(id));
    SDL_Quit();
    unlink(path);
    unlink(config);
    puts("PASS: pad ABI, chords, touch, overlay capture, every button and stick, rebinding, unplugging");
}
