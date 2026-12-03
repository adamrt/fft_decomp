/* Poll companion overlay requests and dispatch command-menu and help threads. */

#include "fft/battle/camera.h"
#include "fft/battle/command.h"
#include "fft/battle/deploy.h"
#include "fft/game/battle_unit.h"
#include "fft/map/map_unit.h"
#include "fft/menu/help.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_list.h"
#include "fft/menu/menu_selection.h"
#include "fft/party/status_screen.h"
#include "fft/party/unit_panel.h"
#include "fft/script/script.h"
#include "fft/script/script_variable.h"
#include "fft/sys/file.h"
#include "fft/sys/memory.h"
#include "fft/sys/overlay.h"
#include "fft/sys/thread.h"
#include "fft/text/text.h"
#include "fft/world/tutorial.h"
#include "psx/libgte.h"
#include "psx/types.h"

/* Overlay load bookkeeping and disc tables. */
/* Each companion overlay's disc sector, byte size and load offset, by overlay_companion_e. */
static s32 s_overlay_companion_executable_lbas[COMPANION_OVERLAY_BUNIT_SECOND_HALF + 1]
    = { 0, 2128, 2832, 2256, 2960, 2064, 2192, 2384, 2000, 2640, 2704, 2512, 2576, 2448, 2768, 2896 };
static s32 s_overlay_companion_executable_sizes[COMPANION_OVERLAY_BUNIT_SECOND_HALF + 1] = { 0, 55296, 131072, 100352,
    2048, 2048, 129024, 131072, 8192, 131072, 131072, 65536, 8192, 131072, 131072, 131072 };
static s32 s_overlay_companion_executable_offsets[COMPANION_OVERLAY_BUNIT_SECOND_HALF + 1]
    = { 0, 0, 0, 131072, 0, 0, 0, 131072, 98304, 0, 131072, 0, 0, 0, 0, 131072 };
/* Each companion data file's disc sector and byte size, by overlay_companion_file_e. */
static s32 s_overlay_companion_data_file_lbas[16]
    = { 0, 0, 6292, 5824, 7000, 0, 0, 0, 6292, 6292, 6292, 6292, 6292, 6292, 6292, 6292 };
static s32 s_overlay_companion_data_file_sizes[16]
    = { 0, 0, 10240, 958464, 14336, 0, 0, 0, 10240, 10240, 10240, 10240, 10240, 10240, 10240, 10240 };
extern s32 g_overlay_companion_data_file_request_index;
static s32 s_overlay_companion_data_file_loading = 0;
static s32 s_overlay_companion_executable_loading = 0;
extern u8* g_overlay_companion_data_file_buffer;

/* Menu threads and panel rendering. */
extern s32 g_menu_building_thread_started;
extern u8 g_menu_idle_action_window_x[56 * 2]; /* two bytes per g_command_idle_action_entries entry */
extern u8 g_command_restore_unit_id;

/* Non-blocking two-step file load driven by g_thread_call_target:
 * issue the read for the pending request, then poll until it completes and
 * clear the request. */
void overlay_companion_poll_file(void) {
    s32 request = g_overlay_companion_data_file_request_index;

    if ((request != 0) && (s_overlay_companion_data_file_loading == 0)) {
        g_thread_call_target = (void (*)(void))file_request_read_bytes;
        if (thread_call_on_main_stack(s_overlay_companion_data_file_lbas[request],
                s_overlay_companion_data_file_sizes[request], g_overlay_companion_data_file_buffer)
            == 0) {
            s_overlay_companion_data_file_loading = 1;
        }
    } else if ((g_overlay_companion_data_file_request_index != 0) && (s_overlay_companion_data_file_loading != 0)) {
        g_thread_call_target = file_get_load_state;
        if (thread_call_on_main_stack() == 0) {
            s_overlay_companion_data_file_loading = 0;
            g_overlay_companion_data_file_request_index = 0;
        }
    }
}

/* Per-frame driver of overlay_companion_load: start the
 * disc read of the requested overlay on the main stack, at its offset from the
 * companion overlay load address, then poll until the read finishes and clear the
 * request. */
void overlay_companion_poll(void) {
    s32 idx = g_overlay_companion_executable_request_index;

    if ((idx != 0) && (s_overlay_companion_executable_loading == 0)) {
        g_thread_call_target = (void (*)(void))file_request_read_bytes;
        if (thread_call_on_main_stack(s_overlay_companion_executable_lbas[idx],
                s_overlay_companion_executable_sizes[idx],
                s_overlay_companion_executable_offsets[idx] + (s32)g_heap_companion_overlay_load_address)
            == 0) {
            s_overlay_companion_executable_loading = 1;
        }
    } else if ((g_overlay_companion_executable_request_index != 0) && (s_overlay_companion_executable_loading != 0)) {
        g_thread_call_target = file_get_load_state;
        if (thread_call_on_main_stack() == 0) {
            s_overlay_companion_executable_loading = 0;
            g_overlay_companion_executable_request_index = 0;
        }
    }
}

/* Call command_reset_unit_records; nothing in BATTLE or WORLD calls this wrapper. */
void command_reset_unit_records_unused(void) {
    command_reset_unit_records();
}

/* Empty: the overlay entry of COMPANION_OVERLAY_STATE_STUB. */
void overlay_companion_stub(void) {
}

/* Menu-building thread: once the previous menu, the camera and the target panel are done
 * (and a tutorial slot has started its next event), open menu parameter 1, the egg menu for
 * an egg, and reopen the skillset and ability lists when restoring the same unit's menu. */
static void build_menu_thread(void) {
    s32 menu_id = thread_current_get_parameter_1();
    s32 restore_depth;

    thread_wait_inactive(THREAD_SLOT_MENU);
    if (g_menu_overlay_state != 0) {
        thread_current_exit();
    }
    camera_wait_idle();
    while (thread_find_task(THREAD_TASK_ATTACK_TARGET_STATS) != 0) {
        thread_yield();
    }
    if (g_menu_input_mode == MENU_INPUT_PLAYER) {
        if (tutorial_is_current_event() != 0) {
            g_menu_input_mode = MENU_INPUT_TUTORIAL;
            script_variable_set(SCRIPT_VAR_CURRENT_EVENT, script_variable_get(SCRIPT_VAR_CURRENT_EVENT) + 1);
            script_start_current_event_thread();
            thread_wait_frames(30);
        }
        if (g_menu_input_mode != MENU_INPUT_PLAYER) {
            thread_wait_frames(2);
        }
    } else {
        thread_wait_frames(2);
    }
    tutorial_pulse_wait_value(SCRIPT_TUTORIAL_WAIT_MENU_ENTRY);
    if (menu_id == COMMAND_MENU_OTHER_UNIT || menu_id == COMMAND_MENU_OTHER_UNIT_INSPECT) {
        if (unit_panel_get_selected_battle_unit()->unit_flags & UNIT_FLAG_EGG) {
            menu_id = COMMAND_MENU_EGG;
        }
    }
    thread_start(THREAD_SLOT_MENU, g_menu_thread_menu_data[menu_id].thread_entry);
    thread_set_parameters(THREAD_SLOT_MENU, (s32)&g_menu_thread_menu_data[menu_id], 0, 0);
    restore_depth = g_menu_restore_depth;
    g_script_event_input = 0;
    if (g_menu_restore_pending != 0 && g_command_restore_unit_id == g_unit_panel_selected_unit.battle_unit_id) {
        g_help_open = 1;
        thread_wait_frames(2);
        if (restore_depth > 0) {
            thread_start(THREAD_SLOT_MENU_CHILD, command_act_menu_thread);
            thread_set_parameters(
                THREAD_SLOT_MENU_CHILD, (s32)&g_menu_thread_menu_data[COMMAND_MENU_SKILLSET_LIST], 0, 0);
        }
        thread_wait_frames(2);
        if (restore_depth >= 2) {
            thread_start(THREAD_SLOT_MENU_GRANDCHILD, command_ability_list_thread);
            thread_set_parameters(
                THREAD_SLOT_MENU_GRANDCHILD, (s32)&g_menu_thread_menu_data[COMMAND_MENU_ABILITY_LIST], 0, 0);
        }
        thread_wait_frames(2);
        g_menu_restore_pending = 0;
        g_help_open = 0;
    } else {
        g_menu_restore_depth = 0;
        g_command_restore_unit_id = g_unit_panel_selected_unit.battle_unit_id;
    }
    thread_current_exit();
}

enum { IDLE_ACTION_MENU_ENTRY_COUNT = 0x34 };

/* Open an idle action menu (command_menu_e) for the active-turn unit: place the
 * entry windows beside the unit, restore the row the unit last chose and start
 * the menu-building thread on build_menu_thread.
 *
 * Nothing happens while menu input is blocked. The menu is also skipped while the
 * menus are suspended, a help window is open,
 * g_menu_building_thread_started is set (it is cleared here either way) or
 * menu_id is COMMAND_MENU_NONE.
 *
 * g_menu_idle_action_window_x holds two window x bytes per entry, each
 * 0x80 less than the screen x; the second is used when the unit's projected x is
 * 0x101 or more, and a zero byte leaves the entry's x unchanged. WORLD only
 * clears the menu-building-started flag and does not read the menu id. */
void command_open_menu(s32 menu_id) {
#ifdef FFT_BATTLE
    SVECTOR screen_position;
    s32 i;
    s32 column;
    u8* window_x_table;
    menu_entry_t* entry;

    if (g_menu_input_mode != MENU_INPUT_BLOCKED) {
        if ((g_menu_overlay_state == 0) && (g_help_open == 0) && (g_menu_building_thread_started == 0)
            && (menu_id != COMMAND_MENU_NONE)) {
            g_command_current_id = menu_id;
            g_menu_thread_menu_data = g_command_idle_action_entries;
            map_unit_project_screen_position(
                map_unit_get_id_by_battle_unit_id(g_unit_panel_selected_unit.battle_unit_id), &screen_position);
            i = 0;
            entry = g_menu_thread_menu_data;
            window_x_table = g_menu_idle_action_window_x;
            /* Two window x bytes per entry; a projected x of 0x101 or more uses the second. */
            column = screen_position.vx >= 0x101;
            do {
                /* The offset-plus-base integer sum is byte-required (addu operand order). */
                u8* window_x = (u8*)(column + (u32)window_x_table);

                column += 2;
                if (*window_x != 0) {
                    entry->window.x = *window_x + 0x80;
                }
                i++;
                entry++;
            } while (i < IDLE_ACTION_MENU_ENTRY_COUNT);
            command_restore_unit_selection(menu_id);
            g_menu_thread_menu_data[COMMAND_MENU_STATUS_LIST].selected_index = 0;
            g_status_screen_status_list_layout.row_offset = 0;
            menu_clear_entry_selections();
            thread_start(THREAD_SLOT_MENU_BUILDING, build_menu_thread);
            thread_set_parameters(THREAD_SLOT_MENU_BUILDING, menu_id, 0, 0);
        }
        g_menu_building_thread_started = 0;
    }
#else
    g_menu_building_thread_started = 0;
#endif
}

/* Open the help menu on the menu-building thread slot unless input is held off, a modal overlay is
 * open, the camera moves, a companion overlay is busy or that slot runs. While a menu other than
 * the mini menu is up it also sets g_menu_building_thread_started, so the next idle action menu is
 * skipped. */
void help_menu_start_thread(void) {
    if (thread_is_running_asm(THREAD_SLOT_MENU) != 0 || thread_is_running_asm(THREAD_SLOT_MENU_BUILDING) != 0) {
        if (g_command_current_id != COMMAND_MENU_MINI_MENU) {
            g_menu_building_thread_started = 1;
        }
    }
    if (g_script_input_suppression_frames != 0) {
        return;
    }
    if (g_menu_modal_open != 0) {
        return;
    }
    if (camera_is_active() != 0) {
        return;
    }
    if (g_overlay_companion_overlay_state != COMPANION_OVERLAY_STATE_IDLE) {
        return;
    }
    if (thread_is_running_asm(THREAD_SLOT_MENU_BUILDING) != 0) {
        return;
    }
    g_help_open = 1;
    thread_start(THREAD_SLOT_MENU_BUILDING, help_menu_thread);
    thread_set_parameters(THREAD_SLOT_MENU_BUILDING, 0, 0, 0);
}

/* Request SMALL.OUT as the companion executable without waiting; overlay_small_poll drives the
 * load during map initialization. */
void overlay_small_request(void) {
    g_overlay_companion_executable_request_index = COMPANION_OVERLAY_SMALL;
}

/* Drive a pending companion overlay load during map initialization. Returns 1
 * while the request is still pending; once it completes the SMALL.OUT text
 * pointers are bound and it returns 0. With no request it returns 0 at once. */
s32 overlay_small_poll(void) {
    if (g_overlay_companion_executable_request_index == 0) {
        return 0;
    }
    overlay_companion_poll();
    if (g_overlay_companion_executable_request_index != 0) {
        return 1;
    }
    small_entrypoint();
    return 0;
}

/* Returns 0 in BATTLE and WORLD; in BATTLE it sits between
 * overlay_small_poll and deploy_skip_thread. Nothing on the disc
 * calls it or points at it; the name is a neutral placeholder until a
 * reference turns up. */
s32 script_return_zero_2(void) {
    return 0;
}

/* Release the map initializer's deployment gate after one yield, then exit after another.
 * Map loading proceeds independently in the battle loop. */
void deploy_skip_thread(void) {
    thread_yield();
    deploy_mark_finished();
    thread_yield();
    thread_current_exit();
}
