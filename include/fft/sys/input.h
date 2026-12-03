#ifndef INPUT_H
#define INPUT_H

/* Pad input state that no screen owns: the overlays' per-frame event input and key repeat, MAIN's repeat timing and
 * button edges, and OPEN's directional repeat. */

#include "psx/pad.h"
#include "psx/types.h"

/* event input */
extern u32* g_input_controller;
extern u32 g_input_current;
extern u32 g_input_current_buttons;
extern u32 g_input_event;
extern u32 g_input_polled_buttons;
extern u8 g_input_activation_timer;
extern u8 g_input_lock_timer;
extern u32 g_input_initial_repeat_counter;
extern u32 g_input_repeat_counter;
extern u32 g_input_secondary_repeat_counter;
extern s32 g_input_repeat_counters[16];
extern u8 g_input_page_scroll_disabled;
extern u16 g_input_page_scroll_hold_frames;

/* Defined by OPEN, WLDCORE and MAIN rather than by the menu library. */
extern u32 g_input_previous_buttons;

void input_wait_frames_or_skip(s32 frames);

/* repeat timing and button edges */
/* L1 + R1 + Select + Start restarts the game. */
enum { INPUT_RESET_BUTTONS = PSX_PAD_L1 | PSX_PAD_R1 | PSX_PAD_SELECT | PSX_PAD_START };

extern u8 g_input_repeat_initial_delay;
extern u8 g_input_repeat_period;
extern u8 g_input_secondary_repeat_period;
extern s32 g_input_pressed_buttons;
extern u32 g_input_released_buttons;
/* Last frame's pressed and held buttons. battle_update_input stores the same value in all
 * four entries each frame, so no entry holds an older frame. */
extern u32 g_input_previous_history[4];
extern u32 g_input_pressed_history[4];
extern u32 g_input_stable_frames;

/* Volatile: update_sound_menu reloads it (lui/lw) for every
 * test; readers that test it twice from one load take a local copy. */
extern volatile u32 g_input_new_button_presses;

void input_init_repeat(void);
u32 input_update_repeat(u32 buttons);

#endif
