/* The hidden Music Test runs a WORLD list menu from OPEN and can open a text
 * description for the selected track while the title controller waits. */

#include "fft/front/controller_stack.h"
#include "fft/front/title.h"
#include "fft/gfx/fade.h"
#include "fft/gfx/gfx.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_cursor.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_screen.h"
#include "fft/menu/menu_text.h"
#include "fft/script/script.h"
#include "fft/sys/file.h"
#include "fft/sys/input.h"
#include "fft/sys/music.h"
#include "fft/sys/sound.h"
#include "fft/sys/suzuki.h"
#include "fft/sys/system.h"
#include "fft/sys/thread.h"
#include "fft/text/message.h"
#include "fft/text/text.h"
#include "psx/pad.h"
#include "psx/types.h"

extern menu_entry_t g_music_test_list_params;
extern menu_text_layout_t g_music_test_list_state;
static s16 s_music_test_list_entries[96];
extern s16 g_music_test_list_entry_flags[96];
extern s16 g_music_test_selected_option;
extern struct suzuki_music* g_music_test_sound_handle; /* handle of the playing music test track */

static s16 s_music_test_row_actions[16] = { MENU_ROW_ACTION_NONE, MENU_ROW_ACTION_NONE, MENU_ROW_ACTION_NONE,
    MENU_ROW_ACTION_NONE, MENU_ROW_ACTION_NONE, MENU_ROW_ACTION_NONE, MENU_ROW_ACTION_NONE, MENU_ROW_ACTION_NONE,
    MENU_ROW_ACTION_NONE, MENU_ROW_ACTION_NONE, MENU_ROW_ACTION_NONE, MENU_ROW_ACTION_NONE, MENU_ROW_ACTION_NONE,
    MENU_ROW_ACTION_NONE, MENU_ROW_ACTION_NONE, MENU_ROW_ACTION_NONE };

/* The 96 music-test rows select scenario music IDs 1 through 96. */
#define MUSIC_TEST_TRACK_IDS_16(first)                                                                                 \
    first, first + 1, first + 2, first + 3, first + 4, first + 5, first + 6, first + 7, first + 8, first + 9,          \
        first + 10, first + 11, first + 12, first + 13, first + 14, first + 15
static u8 s_music_test_music_ids[96]
    = { MUSIC_TEST_TRACK_IDS_16(1), MUSIC_TEST_TRACK_IDS_16(17), MUSIC_TEST_TRACK_IDS_16(33),
          MUSIC_TEST_TRACK_IDS_16(49), MUSIC_TEST_TRACK_IDS_16(65), MUSIC_TEST_TRACK_IDS_16(81) };
#undef MUSIC_TEST_TRACK_IDS_16

/* The music test's sections of OPEN's text, by list row: the track titles and the composers' comments. */
enum { TEXT_ID_MUSIC_TEST_TRACK_NAME_BASE = 0xc000, TEXT_ID_MUSIC_TEST_COMMENT_BASE = 0xc800 };

static void start_text_message(s32 text_id, s32 use_world_text);

/* Fills the music-test list's column layout and menu entry, then starts the
 * AT list thread on them. The window is the extent's width plus a 24-pixel
 * margin, rounded down to a multiple of four; its height fields start at 0. */
static void start_list_thread(s32 thread_id, s32 limit, point32_t* extent, point32_t* origin) {
    s32 width = (extent->x + 24) & 0xfffc;

    g_music_test_list_state.row_count = extent->y;
    g_music_test_list_state.hidden_rows = limit - extent->y;
    g_music_test_list_state.x[1] = 4;
    g_music_test_list_state.x[0] = 4;
    g_music_test_list_state.mode[1] = MENU_TEXT_COLUMN_HIDDEN;
    g_music_test_list_state.mode[2] = MENU_TEXT_COLUMN_HIDDEN;
    g_music_test_list_state.text_ids[0] = s_music_test_list_entries;
    g_music_test_list_state.text_colors[0] = g_music_test_list_entry_flags;
    g_music_test_list_state.mode[0] = MENU_TEXT_COLUMN_TEXT;
    g_music_test_list_params.vram_origin.x = 512;
    g_music_test_list_params.vram_origin.y = 256;
    g_music_test_list_params.inner_width = width;
    g_music_test_list_params.inner_height = 0;
    g_music_test_list_params.window.x = origin->x - 128;
    g_music_test_list_params.window.y = origin->y - 120;
    g_music_test_list_params.window.w = width;
    g_music_test_list_params.window.h = 0;
    g_music_test_list_params.text_image.source.x = 0;
    g_music_test_list_params.text_image.source.y = 0;
    g_music_test_list_params.text_image.source.w = width;
    g_music_test_list_params.text_image.source.h = 0;
    g_music_test_list_params.text_image.x_screen_offset = 0;
    g_music_test_list_params.text_image.y_screen_offset = 0;
    g_music_test_list_params.text_id = 0;
    g_music_test_list_params.max_row_index = extent->y;
    g_music_test_list_params.thread_count = 0;
    g_music_test_list_params.row_actions = s_music_test_row_actions;
    g_music_test_list_params.header_id = 1;
    g_music_test_list_params.context = &g_music_test_list_state;
    g_music_test_list_params.value = &g_music_test_selected_option;
    g_music_test_list_params.selected_index = 0;
    g_music_test_list_params.select_text_table = 0;

    thread_start(thread_id, menu_screen_text_list_thread);
    thread_set_parameters(thread_id, (s32)&g_music_test_list_params, 0, 0);
}

/* Open the music test: read OPNBK image 1 as the background, fill the 96-entry
 * track list (TEXT_ID_MUSIC_TEST_TRACK_NAME_BASE + entry, flags clear) and push the music test
 * controller (handler 7) at MUSIC_TEST_STEP_OPEN as the screen is revealed.
 *
 * The list is drawn by the WORLD menu frame, which this turns on with Circle,
 * Cross and Select withheld from it and ordering-table entry 4 as its base. The
 * only caller is update_new_game's NEW_GAME_STEP_MUSIC_TEST. */
void music_test_open_menu(void) {
    s32 i;
    s32 four;
    s32 controller;

    file_request_opnbk_image(1, g_file_destination);
    file_wait_pending();

    for (i = 0; i < 96; i++) {
        s_music_test_list_entries[i] = i + TEXT_ID_MUSIC_TEST_TRACK_NAME_BASE;
        g_music_test_list_entry_flags[i] = 0;
    }

    script_set_event_speed(1);
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
    /* The same 4 is stored twice, as the WORLD menu frame's OT index and as MUSIC_TEST_STEP_OPEN; the local
     * keeps it in a saved register across the fade-out call instead of being rematerialized. */
    four = 4;
    g_music_test_menu_otag_index = four;
    g_system_runtime_flags |= SYSTEM_RUNTIME_FLAG_WORLD_MENU_FRAME;
    fade_tile_start_in(32);

    controller = g_controller_depth;
    g_controller_records[controller].music_test.music_id = 0;
    g_controller_records[controller].music_test.delay = 0;
    g_controller_records[controller].music_test.music_slot = 0;
    g_controller_records[controller].music_test.step = four;
    g_controller_records[controller].music_test.blink_frames = 0;
    g_controller_handler_indices[controller] = CONTROLLER_MUSIC_TEST;
    g_controller_depth = controller + 1;
}

/* Runs the hidden Music Test menu.
 *
 * Circle fades out any current track and queues the selected entry's music.
 * Cross stops playback or, when idle, closes the menu, reloads OPNBK image 0
 * and returns to the title menu. Select opens the thread-2 text window on
 * TEXT_ID_MUSIC_TEST_COMMENT_BASE + entry: the list shows
 * TEXT_ID_MUSIC_TEST_TRACK_NAME_BASE + entry, section 24 of OPEN.LZW (the 96
 * track titles), and Select the same entry of section 25 (the composers'
 * comments); both are still the Japanese text in this release. Up and Down are withheld from the list for ten frames
 * after each selection.
 */
void music_test_update_menu(controller_record_t* record) {
    music_test_state_t* state = &record->music_test;
    point32_t extent;
    point32_t origin;
    s32 buttons;

    if (state->blink_frames != 0 && ++state->blink_frames >= 10) {
        state->blink_frames = 0;
        menu_set_cursor_bob_hold(0);
        g_menu_blocked_buttons ^= PSX_PAD_UP | PSX_PAD_DOWN;
    }

    if (state->step == MUSIC_TEST_STEP_OPEN) {
        if (!(g_fade_tile.flags & FADE_TILE_ACTIVE)) {
            extent.x = 21;
            extent.y = 11;
            origin.x = 140;
            origin.y = 20;
            start_list_thread(MUSIC_TEST_THREAD_SLOT_LIST, 96, &extent, &origin);
            state->step = MUSIC_TEST_STEP_IDLE;
        }
    } else if (state->step == MUSIC_TEST_STEP_START_TRACK) {
        if (!music_is_loading()) {
            g_music_test_sound_handle = music_play_slot(state->music_slot, 127, 16);
            state->step = MUSIC_TEST_STEP_IDLE;
        }
    } else if (state->step == MUSIC_TEST_STEP_FADE_OUT) {
        if (!(g_fade_tile.flags & FADE_TILE_ACTIVE)) {
            g_system_runtime_flags ^= SYSTEM_RUNTIME_FLAG_INPUT_DISABLED | SYSTEM_RUNTIME_FLAG_WORLD_MENU_FRAME;
            file_request_opnbk_image(0, g_file_destination);
            file_wait_pending();
            g_controller_depth--;
            title_push_menu(0);
        }
    } else if (state->step == MUSIC_TEST_STEP_CLOSE) {
        if (!thread_is_running(MUSIC_TEST_THREAD_SLOT_LIST)) {
            state->step = MUSIC_TEST_STEP_FADE_OUT;
            fade_tile_start_out(32);
        }
    } else if (state->delay != 0) {
        /* A queued change: once the old track has faded, release its slot and
         * open the new one, which starts on a later frame. */
        if (--state->delay == 0) {
            if (state->music_id != 0) {
                if (state->music_slot != 0) {
                    music_unload_scenario_slot(state->music_slot);
                }
                state->music_slot = music_load_into_free_slot(state->music_id);
                state->step = MUSIC_TEST_STEP_START_TRACK;
            } else {
                if (state->music_slot != 0) {
                    music_unload_scenario_slot(state->music_slot);
                }
                state->music_slot = 0;
            }
        }
    } else {
        /* Idle: release a track that has finished on its own, then take input. */
        if (state->music_slot != 0 && !suzuki_smd_is_music_playing(g_music_test_sound_handle)) {
            music_unload_scenario_slot(state->music_slot);
            state->music_slot = 0;
            state->music_id = 0;
        }
        buttons = g_input_new_button_presses;
        if (buttons & PSX_PAD_CIRCLE) {
            menu_set_cursor_bob_hold(1);
            state->blink_frames = 1;
            g_menu_blocked_buttons |= PSX_PAD_UP | PSX_PAD_DOWN;
            if (state->music_id != 0) {
                state->delay = 32;
                music_set_target_volume(0, 120);
            } else {
                state->delay = 1;
            }
            state->music_id = s_music_test_music_ids[g_music_test_list_params.selected_index];
        } else if (buttons & PSX_PAD_CROSS) {
            if (state->music_id != 0) {
                music_set_target_volume(0, 120);
                state->music_id = 0;
                state->delay = 32;
            } else {
                state->step = MUSIC_TEST_STEP_CLOSE;
                thread_set_parameters(MUSIC_TEST_THREAD_SLOT_LIST, 0, 0, 1);
                g_system_runtime_flags |= SYSTEM_RUNTIME_FLAG_INPUT_DISABLED;
            }
        } else if (buttons & PSX_PAD_SELECT) {
            start_text_message(g_music_test_list_params.selected_index + TEXT_ID_MUSIC_TEST_COMMENT_BASE, 0);
        }
    }
}

/* Start the text message thread and push the controller that waits for it. */
static void start_text_message(s32 text_id, s32 use_world_text) {
    {
        s32 controller = g_controller_depth;

        g_controller_records[controller].text_message.use_world_text = use_world_text;
    }
    if (use_world_text != 0) {
        text_save_section_pointers();
        text_bind_section_pointers(&g_menu_screen_text_bank);
    }

    thread_start(THREAD_SCREEN_SLOT_MESSAGE, message_dialog_thread);
    thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_BOX_TYPE_HELP | DIALOG_POSITION_CENTER, text_id, 0);

    {
        s32 controller = g_controller_depth;
        s32 saved_blocked_buttons = g_menu_blocked_buttons;

        g_menu_blocked_buttons = -1;
        g_controller_records[controller].text_message.saved_blocked_buttons = saved_blocked_buttons;
    }
    sound_play_sfx(SOUND_SFX_WINDOW_OPEN);

    {
        s32 controller = g_controller_depth;

        g_controller_handler_indices[controller] = CONTROLLER_TEXT_MESSAGE;
        g_controller_depth = controller + 1;
    }
}

/* Handler 8: once the message thread has ended, give back the blocked buttons,
 * pop the controller and, with use_world_text, restore the text section pointers
 * start_text_message replaced. */
void controller_stack_update_text_message(controller_record_t* record) {
    if (thread_is_running(THREAD_SCREEN_SLOT_MESSAGE)) {
        return;
    }
    g_menu_blocked_buttons = record->text_message.saved_blocked_buttons;
    g_controller_depth--;
    if (record->text_message.use_world_text != 0) {
        text_restore_section_pointers();
    }
}
