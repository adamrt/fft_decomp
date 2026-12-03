/* The Formation Items screen: its per-frame update and its browse state. */

#include "fft/party/item_list.h"
#include "fft/game/battle_unit.h"
#include "fft/game/item.h"
#include "fft/menu/help.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_list.h"
#include "fft/menu/menu_screen.h"
#include "fft/menu/menu_script.h"
#include "fft/menu/menu_selection.h"
#include "fft/menu/menu_window.h"
#include "fft/party/equipment.h"
#include "fft/party/formation.h"
#include "fft/party/formation_item.h"
#include "fft/party/unit_panel.h"
#include "fft/sys/sound.h"
#include "fft/sys/thread.h"
#include "fft/text/text.h"
#include "psx/pad.h"
#include "psx/types.h"

/* item menu state */
extern s8 g_formation_item_menu_mode; /* menu_item_list_state_e */
static s8 s_formation_item_category_previewed_cursor;

/* Byte-aligned display streams; each extent includes the terminating opcode. */
extern u8 g_formation_item_hp_mp_bonus_window_script[88];

/* Runs one frame of the formation Items screen (FORMATION_MENU_ITEM_LIST in formation_item_update_menu's
 * switch). The first call puts the tab cursor on its first tab, suspends the upper menu and
 * stops the side panels. Each frame then dispatches on g_formation_item_menu_mode to the browse,
 * rearrange, action, sort order or equipped-by sub-menus, and draws the Triangle (equipped-by)
 * button, the list window and the selected item's details. Returns 0 once the screen closes,
 * 1 otherwise. */
s32 item_list_update(void) {
    s32 input;
    s32 disabled;
    s32 busy;
    s32 unused[6]; /* never referenced; reproduces the 0x48 frame */

    if (!g_formation_item_submenu_initialized) {
        g_formation_item_submenu_initialized = 1;
        g_menu_selected_slot = menu_selection_set_value(MENU_SCREEN_CURSOR_ITEM_TAB, 0);
        thread_suspend(MENU_SCREEN_THREAD_SLOT_UPPER_MENU);
        menu_thread_request_stop(THREAD_SCREEN_SLOT_UNIT_STATUS);
        menu_thread_request_stop(THREAD_SCREEN_SLOT_NUMERIC_PANEL);
        menu_thread_request_stop(MENU_SCREEN_THREAD_SLOT_EQUIP_ABILITY_PANEL);
        g_formation_item_menu_mode = MENU_ITEM_LIST_STATE_BROWSE;
        g_formation_unit_banner_enabled = 0;
        g_unit_panel_preview_stats_thread_params.position.x = 0;
        g_unit_panel_preview_stats_thread_params.position.y = -73;
    }
    g_formation_cursor_ot_override = 9;
    if (g_formation_item_menu_mode == MENU_ITEM_LIST_STATE_CLOSE) {
        unit_panel_toggle_preview_stats_thread(0);
        menu_set_event_speed(0);
        g_formation_item_submenu_initialized = 0;
        g_formation_unit_banner_enabled = 1;
        thread_resume(MENU_SCREEN_THREAD_SLOT_UPPER_MENU);
        g_unit_panel_preview_stats_thread_params.position.x = 2;
        g_unit_panel_preview_stats_thread_params.position.y = 2;
        g_formation_unit_cycle_mode = FORMATION_UNIT_CYCLE_ENABLED;
        g_sound_queued_effect_id = SOUND_SFX_CANCEL;
        return 0;
    }
    if (g_formation_item_menu_mode == MENU_ITEM_LIST_STATE_BROWSE) {
        g_formation_item_menu_mode = item_list_update_browse_state();
    } else if (g_formation_item_menu_mode == MENU_ITEM_LIST_STATE_REARRANGE) {
        g_formation_item_menu_mode = item_list_update_rearrange_mode();
    } else if (g_formation_item_menu_mode == MENU_ITEM_LIST_STATE_ACTION) {
        g_formation_cursor_ot_override = 60;
        g_formation_item_menu_mode = item_list_update_action_menu();
    } else if (g_formation_item_menu_mode == MENU_ITEM_LIST_STATE_SORT_ORDER) {
        g_formation_item_menu_mode = item_list_update_sort_menu();
    } else if (g_formation_item_menu_mode == MENU_ITEM_LIST_STATE_EQUIPPED_BY) {
        g_formation_item_menu_mode = formation_item_update_equipped_units();
        return 1;
    }
    if (g_formation_item_menu_mode == MENU_ITEM_LIST_STATE_EQUIPPED_BY) {
        return 1;
    }
    /* Browse and rearrange read the list input; the other states run their own prompts. */
    input = 0;
    if (g_formation_item_menu_mode < MENU_ITEM_LIST_STATE_ACTION) {
        input = g_menu_input_primary_repeat;
        g_menu_screen_prompt_active = 0;
    } else {
        g_menu_screen_prompt_active = 1;
    }
    disabled = menu_screen_check_busy() || g_formation_item_menu_mode != MENU_ITEM_LIST_STATE_BROWSE
        || item_get_equipped_count(g_item_list_entries[g_menu_list_selected_index]) == 0;
    menu_draw_pressable_button(MENU_PRESSABLE_BUTTON_ITEM_LIST_TRIANGLE, 184, 60,
        g_menu_input_primary_repeat & PSX_PAD_TRIANGLE, disabled, SOUND_SFX_CONFIRM);
    busy = menu_input_get_lock_mode(0) || thread_is_running(THREAD_SCREEN_SLOT_MENU_CHILD);
    menu_script_run_with_palette_mode(g_formation_item_list_window_script, input, busy);
    item_list_draw_tabs(0, g_menu_selected_slot, busy);
    if (g_menu_list_entry_count != 0) {
        if (g_item_list_entries[g_menu_list_selected_index] < ITEM_ID_THROWABLE_FIRST) {
            item_list_draw_weapon_hand_icons(g_item_list_entries[g_menu_list_selected_index]);
        }
        if (g_item_list_entries[g_menu_list_selected_index] >= ITEM_ID_HEADGEAR_FIRST
            && g_item_list_entries[g_menu_list_selected_index] < ITEM_ID_ACCESSORY_FIRST) {
            menu_script_run_with_palette_mode(g_formation_item_hp_mp_bonus_window_script, 0, 0);
        }
        item_list_draw_status_list(g_item_list_entries[g_menu_list_selected_index]);
    }
    return 1;
}

/* The Items screen's browse state: builds the list for the selected tab on
 * entry, and each frame handles the tab switch (rebuilding the list), Circle
 * (rearrange), Triangle (the units equipping the item) and Cross (close),
 * saving the cursor for the tab on the way out. Refreshes the stat preview
 * when the cursor moves. Returns the next item-list state.
 */
s32 item_list_update_browse_state(void) {
    s16 selected;
    s16 scroll;
    s32 input;
    s32 slot;
    s32 description;

    if (!g_formation_item_category_menu_initialized) {
        g_formation_item_category_menu_initialized = 1;
        menu_set_event_speed(2);
        s_formation_item_category_previewed_cursor = -1;
        equipment_build_item_list(g_unit_selected_index, g_menu_selected_slot + 1,
            g_menu_selected_slot != ITEM_MENU_TAB_OTHER ? g_menu_selected_slot + 1 : ITEM_LIST_FILTER_OTHER,
            g_item_list_entries, ITEM_LIST_MODE_ALL);
        menu_selection_restore_record(g_menu_selected_slot, &selected, &scroll, g_item_list_entries);
        menu_scrollable_list_init(
            g_item_list_entries, selected, scroll, g_text_section_pointers[TEXT_SECTION_ITEM_NAMES]);
        g_menu_row_callbacks[0].value = equipment_row_get_equipped_count;
        g_menu_row_callbacks[1].value = equipment_row_get_item_count;
        g_menu_row_callbacks[2].icon = equipment_row_get_type_icon_source;
        g_menu_row_callbacks[3].icon = equipment_row_get_icon_source;
        g_menu_row_callbacks[4].value = equipment_preview_get_hp_bonus_display;
        g_menu_row_callbacks[5].value = equipment_preview_get_mp_bonus_display;
        g_menu_row_callbacks[6].value = equipment_get_preview_hp_bonus;
        g_menu_row_callbacks[7].value = equipment_get_preview_mp_bonus;
    }
    unit_panel_toggle_preview_stats_thread(1);
    if (g_menu_list_entry_count != 0) {
        description = g_item_list_entries[g_menu_list_selected_index] + HELP_TEXT_ID_ITEM_BASE;
    } else {
        description = -1;
    }
    input = g_menu_input_primary_repeat;
    g_help_message_text_id = description;
    if (input & PSX_PAD_CROSS) {
        menu_selection_set_record(
            g_menu_selected_slot, g_menu_list_selected_index, g_menu_scroll_base_index, g_item_list_entries);
        g_formation_item_category_menu_initialized = 0;
        return MENU_ITEM_LIST_STATE_CLOSE;
    }
    slot = menu_selection_step_horizontal_with_sound(5, MENU_SCREEN_CURSOR_ITEM_TAB, input, SOUND_SFX_PAGE_SWITCH);
    if (slot != g_menu_selected_slot) {
        menu_selection_set_record(
            g_menu_selected_slot, g_menu_list_selected_index, g_menu_scroll_base_index, g_item_list_entries);

        g_menu_selected_slot = slot;
        equipment_build_item_list(g_unit_selected_index, g_menu_selected_slot + 1,
            g_menu_selected_slot != ITEM_MENU_TAB_OTHER ? g_menu_selected_slot + 1 : ITEM_LIST_FILTER_OTHER,
            g_item_list_entries, ITEM_LIST_MODE_ALL);
        s_formation_item_category_previewed_cursor = -1;
        menu_selection_restore_record(g_menu_selected_slot, &selected, &scroll, g_item_list_entries);
        menu_scrollable_list_init(
            g_item_list_entries, selected, scroll, g_text_section_pointers[TEXT_SECTION_ITEM_NAMES]);
        menu_window_set_scale_step(10);
    } else if (g_menu_input_primary_repeat & PSX_PAD_CIRCLE) {
        if (g_menu_list_entry_count != 0) {
            g_sound_queued_effect_id = SOUND_SFX_CONFIRM;
            menu_selection_set_record(slot, g_menu_list_selected_index, g_menu_scroll_base_index, g_item_list_entries);
            return MENU_ITEM_LIST_STATE_REARRANGE;
        }
        g_sound_queued_effect_id = SOUND_SFX_INVALID;
    } else if (g_menu_input_primary_repeat & PSX_PAD_TRIANGLE) {
        g_sound_queued_effect_id = SOUND_SFX_CONFIRM;
        if (item_get_equipped_count(g_item_list_entries[g_menu_list_selected_index]) != 0) {
            g_formation_item_category_menu_initialized = 0;
            menu_selection_set_record(
                g_menu_selected_slot, g_menu_list_selected_index, g_menu_scroll_base_index, g_item_list_entries);
            return MENU_ITEM_LIST_STATE_EQUIPPED_BY;
        }
        g_sound_queued_effect_id = SOUND_SFX_INVALID;
    }
    if (g_menu_list_selected_index != s_formation_item_category_previewed_cursor) {
        if (g_menu_list_entry_count != 0) {
            slot = g_item_list_entries[g_menu_list_selected_index];
        } else {
            slot = 0;
        }
        s_formation_item_category_previewed_cursor = g_menu_list_selected_index;
        item_list_build_stat_preview(slot, &g_unit_panel_selected_unit_stat_summary, &g_item_preview_stat_detail, 0);
        g_unit_panel_status_display_thread_params.redraw_request = 1;
        g_unit_panel_preview_stats_thread_params.redraw_request = 1;
    }
    return MENU_ITEM_LIST_STATE_BROWSE;
}
