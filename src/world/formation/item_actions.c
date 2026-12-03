/* The item action and sort order menus, units equipping the selected item, and the row window and cursor. */

#include "fft/game/battle_unit.h"
#include "fft/game/item.h"
#include "fft/gfx/gfx.h"
#include "fft/menu/help.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_gfx.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_list.h"
#include "fft/menu/menu_screen.h"
#include "fft/menu/menu_script.h"
#include "fft/menu/menu_selection.h"
#include "fft/menu/menu_text.h"
#include "fft/menu/menu_window.h"
#include "fft/party/equipment.h"
#include "fft/party/formation.h"
#include "fft/party/formation_item.h"
#include "fft/party/item_list.h"
#include "fft/party/unit_panel.h"
#include "fft/sys/sound.h"
#include "fft/sys/thread.h"
#include "fft/text/text.h"
#include "psx/pad.h"
#include "psx/types.h"

/* item-action menus and category graphics */
extern menu_screen_number_range_t g_formation_item_action_quantity_range;
extern s16 g_formation_item_action_option_states[3];
extern menu_entry_t g_formation_item_quantity_change_menu;
extern menu_entry_t g_formation_item_unequip_all_menu;
extern oriented_quad_t g_formation_item_category_tab_sprites[MENU_EQUIPMENT_SLOT_COUNT]; /* one per tab */
extern u8 g_formation_item_category_tab_x[MENU_EQUIPMENT_SLOT_COUNT];                    /* per-tab base x */
extern oriented_quad_t g_formation_item_category_tab_cursor_sprite;

/* The two item-category icon strips; the active one is kept in s_formation_item_category_icon_strip. */
extern menu_entry_t g_formation_item_category_icon_strip_a;
extern menu_entry_t g_formation_item_category_icon_strip_b;
static s16 s_formation_item_category_strip_text_ids[8]; /* option text ids of the active strip, -1 terminated */
static menu_entry_t* s_formation_item_category_icon_strip;
static u16 s_formation_item_saved_selected_unit_index;

/* Byte-aligned display streams; each extent includes the terminating opcode. */
extern u8 g_formation_item_category_tabs_script[121];
extern u8 g_formation_item_category_tabs_wide_script[121];

/*
 * Run the Items screen's action strip (MENU_ITEM_LIST_STATE_ACTION) and
 * return the next state: ACTION while it stays open, BROWSE when it is
 * canceled, SORT_ORDER once the sort option is chosen.
 *
 * On entry the three option lines are enabled or grayed from the selected
 * item: ITEM_ACTION_ROW_DISCARD needs some in the inventory, UNEQUIP_ALL
 * needs it equipped somewhere, and SORT needs at least two list entries. With no option
 * chosen, Left/Right switch the category tab.
 *
 * `item` first holds the chosen option and `selected` copies it: the target
 * compares g_formation_item_action_menu_initialized against that copy after `item` is reused for the item
 * id.
 */
s8 item_list_update_action_menu(void) {
    s16 selected_index;
    s16 scroll_base_index;
    u8* text;
    s32 result;
    s32 selected;
    s32 item;
    s32 i;
    s32 slot;

    if (!g_formation_item_action_menu_initialized) {
        g_formation_item_category_input_lock = 0;
        g_help_message_text_id = 0;
        menu_screen_reset_selection_results();
        g_unit_panel_preview_stats_thread_params.style = 0;

        /* Each option line starts with a palette code (0xE3) whose operand 4 grays the line out;
         * a grayed option's row action is a silent CLEAR_SELECTION, and Circle on it plays the invalid sound. */
        /* The text seek returns a read-only view; this loaded menu table is mutable. */
        text = (u8*)menu_text_find_entry_by_index(g_formation_menu_text_table, 3, 2);
        if (g_menu_list_entry_count != 0
            && (result = item_adjust_inventory_count(g_item_list_entries[g_menu_list_selected_index], 0)) != 0) {
            text[1] = 0;
            g_formation_item_action_option_states[0] = 1;
            g_formation_item_action_quantity_range.bounds.max = result;
        } else {
            text[1] = 4;
            g_formation_item_action_option_states[0] = MENU_ROW_ACTION_SILENT | MENU_ROW_ACTION_CLEAR_SELECTION;
        }

        text++;
        while (*text != TEXT_SET_PALETTE) {
            text++;
        }
        if (g_menu_list_entry_count != 0
            && item_get_equipped_count(g_item_list_entries[g_menu_list_selected_index]) != 0) {
            text[1] = 0;
            g_formation_item_action_option_states[1] = 4;
        } else {
            text[1] = 4;
            g_formation_item_action_option_states[1] = MENU_ROW_ACTION_SILENT | MENU_ROW_ACTION_CLEAR_SELECTION;
        }

        text++;
        while (*text != TEXT_SET_PALETTE) {
            text++;
        }
        if (g_item_list_entries[0] != -1 && g_item_list_entries[1] != -1) {
            text[1] = 0;
            g_formation_item_action_option_states[2] = -1;
        } else {
            text[1] = 4;
            g_formation_item_action_option_states[2] = MENU_ROW_ACTION_SILENT | MENU_ROW_ACTION_CLEAR_SELECTION;
        }

        g_menu_screen_text_redraw_request = 1;
        g_formation_item_action_menu_initialized = 1;
    }

    result = menu_managed_thread_start_or_poll(THREAD_SCREEN_SLOT_MENU, &g_item_action_menu);
    if (result == 0) {
        g_formation_item_action_menu_initialized = 0;
        if (g_menu_screen_selection_results[3] == -1) {
            return MENU_ITEM_LIST_STATE_BROWSE;
        }
    }
    if (g_formation_item_action_option_states[g_item_action_menu.selected_index] >= MENU_ROW_ACTION_SILENT
        && (g_menu_input_primary_repeat & PSX_PAD_CIRCLE)) {
        g_sound_queued_effect_id = SOUND_SFX_INVALID;
    }

    item = g_menu_screen_selection_results[3];
    selected = item;
    if (selected != -1) {
        if (selected == ITEM_ACTION_ROW_DISCARD) {
            g_unit_panel_preview_stats_thread_params.style = 1;
            if (thread_is_running(THREAD_SCREEN_SLOT_MENU_CHILD)) {
                return MENU_ITEM_LIST_STATE_ACTION;
            }
            if (g_menu_screen_selection_results[5] == 0) {
                item_adjust_inventory_count(
                    g_item_list_entries[g_menu_list_selected_index], -g_menu_screen_selection_results[4]);
                /* With none left anywhere, drop the entry from the list and rebuild around it. */
                if (item_get_total_count(g_item_list_entries[g_menu_list_selected_index]) == 0) {
                    for (i = g_menu_list_selected_index; i < g_menu_list_entry_count; i++) {
                        g_item_list_entries[i] = g_item_list_entries[i + 1];
                    }
                    menu_scrollable_list_open(g_item_list_entries, g_menu_list_selected_index,
                        g_text_section_pointers[TEXT_SECTION_ITEM_NAMES],
                        (menu_instruction_t*)g_formation_item_list_window_script);
                    menu_window_set_scale_step(10);
                    item_list_rebuild_category(g_menu_selected_slot);
                    item_list_build_stat_preview(g_item_list_entries[g_menu_list_selected_index],
                        &g_unit_panel_selected_unit_stat_summary, &g_item_preview_stat_detail, 0);
                    g_unit_panel_preview_stats_thread_params.redraw_request = 1;
                }
            }
            g_formation_item_action_menu_initialized = 0;
            menu_screen_reset_selection_results();
            g_unit_panel_preview_stats_thread_params.style = 0;
            g_formation_item_quantity_change_menu.selected_index = 0;
            return MENU_ITEM_LIST_STATE_ACTION;
        } else if (selected == ITEM_ACTION_ROW_UNEQUIP_ALL) {
            g_unit_panel_preview_stats_thread_params.style = selected;
            item = g_item_list_entries[g_menu_list_selected_index];
            if (g_formation_item_action_menu_initialized == selected) {
                g_sound_suppressed = 1;
                if (g_menu_screen_selection_results[5] == 0) {
                    g_sound_queued_effect_id = SOUND_SFX_UNEQUIP;
                } else if (g_menu_screen_selection_results[5] == 1) {
                    g_sound_queued_effect_id = SOUND_SFX_CONFIRM;
                }
                /* Once a sound is queued, 100 keeps the menu initialized but stops this block running again. */
                g_formation_item_action_menu_initialized = g_sound_queued_effect_id != SOUND_SFX_NONE ? 100 : 1;
            }
            if (thread_is_running(THREAD_SCREEN_SLOT_MENU_CHILD)) {
                return MENU_ITEM_LIST_STATE_ACTION;
            }
            if (g_menu_screen_selection_results[5] == 0) {
                for (i = 0; i < g_formation_unit_count; i++) {
                    for (slot = 0; slot < MENU_EQUIPMENT_SLOT_COUNT; slot++) {
                        if (item == g_formation_unit_pointers[i]->detail.equipment[slot]) {
                            equipment_set_slot_item(i, slot, ITEM_ID_NOTHING);
                        }
                    }
                }
            }
            g_sound_suppressed = 0;
            menu_screen_reset_selection_results();
            g_unit_panel_preview_stats_thread_params.style = 0;
            g_formation_item_unequip_all_menu.selected_index = 0;
        } else {
            if (result == 0) {
                return MENU_ITEM_LIST_STATE_SORT_ORDER;
            }
            return MENU_ITEM_LIST_STATE_ACTION;
        }
    } else {
        /* No option chosen: Left/Right switch the category tab, saving the old list's cursor. */
        if (thread_is_running(THREAD_SCREEN_SLOT_MENU_CHILD)) {
            return MENU_ITEM_LIST_STATE_ACTION;
        }
        result = menu_selection_step_horizontal_with_sound(
            5, MENU_SCREEN_CURSOR_ITEM_TAB, g_menu_input_primary_repeat, SOUND_SFX_PAGE_SWITCH);
        if (result == g_menu_selected_slot) {
            return MENU_ITEM_LIST_STATE_ACTION;
        }

        g_formation_item_category_input_lock = 1;
        menu_selection_set_record(
            g_menu_selected_slot, g_menu_list_selected_index, g_menu_scroll_base_index, g_item_list_entries);
        g_menu_selected_slot = result;
        equipment_build_item_list(g_unit_selected_index, g_menu_selected_slot + 1,
            g_menu_selected_slot != ITEM_MENU_TAB_OTHER ? g_menu_selected_slot + 1 : ITEM_LIST_FILTER_OTHER,
            g_item_list_entries, ITEM_LIST_MODE_ALL);
        menu_selection_restore_record(g_menu_selected_slot, &selected_index, &scroll_base_index, g_item_list_entries);
        menu_scrollable_list_init(
            g_item_list_entries, selected_index, scroll_base_index, g_text_section_pointers[TEXT_SECTION_ITEM_NAMES]);
        menu_window_set_scale_step(10);
        if (g_menu_list_entry_count != 0) {
            result = g_item_list_entries[g_menu_list_selected_index];
        } else {
            result = 0;
        }
        item_list_build_stat_preview(result, &g_unit_panel_selected_unit_stat_summary, &g_item_preview_stat_detail, 0);
        g_unit_panel_status_display_thread_params.redraw_request = 1;
        g_unit_panel_preview_stats_thread_params.redraw_request = 1;
    }

    g_formation_item_action_menu_initialized = 0;
    return MENU_ITEM_LIST_STATE_ACTION;
}

/*
 * Run the sort order strip for the selected tab and return the next state:
 * SORT_ORDER while the strip thread runs, ACTION once it closes.
 *
 * On first entry the tab's sort key list is loaded and its text built. A
 * chosen key moves to the front of the list, the list is stored back and the
 * tab's item list is re-sorted and stored. `i` also carries the description
 * text id; a separate variable changes the target's register allocation.
 */
s8 item_list_update_sort_menu(void) {
    s16 text_ids[8];
    s32 i;
    s32 index;
    s32 selected;

    if (!g_formation_item_sort_order_initialized) {
        g_formation_item_category_icon_strip_a.selected_index = 0;
        g_formation_item_category_icon_strip_b.selected_index = 0;
        item_list_load_sort_order(g_menu_selected_slot + 1, s_formation_item_category_strip_text_ids);
        i = 0;
        while ((text_ids[i] = s_formation_item_category_strip_text_ids[i]) != -1) {
            text_ids[i] += FORMATION_MENU_TEXT_ITEM_SORT_KEY_FIRST;
            i++;
        }
        text_concatenate_entries(g_formation_menu_text_table, g_formation_menu_text_buffer, text_ids, 1);
        g_formation_item_sort_order_initialized = 1;
    }
    if (g_menu_selected_slot == 0 || g_menu_selected_slot == 3) {
        s_formation_item_category_icon_strip = &g_formation_item_category_icon_strip_a;
    } else {
        s_formation_item_category_icon_strip = &g_formation_item_category_icon_strip_b;
    }
    i = s_formation_item_category_strip_text_ids[s_formation_item_category_icon_strip->selected_index];
    if (i < 4) {
        i += 0x32;
    }
    if (i == 4) {
        i = 0x37;
    }
    if (i == 5) {
        i = 0x39;
    }
    g_help_message_text_id = i + HELP_TEXT_ID_MENU_COMMAND_BASE;
    index = g_menu_screen_selection_results[7];
    if (index != -1) {
        selected = s_formation_item_category_strip_text_ids[index];
        for (i = index - 1; i >= 0; i--) {
            s_formation_item_category_strip_text_ids[i + 1] = s_formation_item_category_strip_text_ids[i];
        }
        s_formation_item_category_strip_text_ids[0] = selected;
        menu_screen_reset_selection_results();
        item_list_store_sort_order(g_menu_selected_slot + 1, s_formation_item_category_strip_text_ids);
        i = 0;
        while ((text_ids[i] = s_formation_item_category_strip_text_ids[i]) != -1) {
            text_ids[i] += FORMATION_MENU_TEXT_ITEM_SORT_KEY_FIRST;
            i++;
        }
        text_concatenate_entries(g_formation_menu_text_table, g_formation_menu_text_buffer, text_ids, 1);
        g_menu_screen_text_redraw_request = 1;
        /* Sort mode bit 0x80 makes the builder sort afresh by the new key list instead of
         * keeping the tab's stored order. */
        equipment_build_item_list(g_unit_selected_index, g_menu_selected_slot + 0x81,
            g_menu_selected_slot != ITEM_MENU_TAB_OTHER ? g_menu_selected_slot + 1 : ITEM_LIST_FILTER_OTHER,
            g_item_list_entries, ITEM_LIST_MODE_ALL);
        item_list_store_category(g_menu_selected_slot, g_item_list_entries);
        menu_scrollable_list_init_core(
            g_item_list_entries, g_menu_list_selected_index, g_text_section_pointers[TEXT_SECTION_ITEM_NAMES]);
        menu_window_set_scale_step(10);
        item_list_build_stat_preview(g_item_list_entries[g_menu_list_selected_index],
            &g_unit_panel_selected_unit_stat_summary, &g_item_preview_stat_detail, 0);
        g_unit_panel_preview_stats_thread_params.redraw_request = 1;
    }
    if (menu_managed_thread_start_or_poll(THREAD_SCREEN_SLOT_MENU, s_formation_item_category_icon_strip) == 0) {
        g_formation_item_sort_order_initialized = 0;
        return MENU_ITEM_LIST_STATE_ACTION;
    }
    return MENU_ITEM_LIST_STATE_SORT_ORDER;
}

/*
 * Item menu "equipped by" view: browse the formation units that have the
 * highlighted item equipped.
 *
 * The first call rebuilds the formation list filtered by that item and turns
 * on unit browsing and the banner. Cross or Circle (once the comparison
 * banner thread is idle) restores the full list and the selected unit, stops
 * the three panel threads and returns MENU_ITEM_LIST_STATE_BROWSE; until then
 * the result is MENU_ITEM_LIST_STATE_EQUIPPED_BY.
 */
s32 formation_item_update_equipped_units(void) {
    if (!g_formation_item_equipping_units_initialized) {
        formation_save_records();
        g_formation_unit_count = formation_build_record_list(
            g_item_list_entries[g_menu_list_selected_index], g_formation_unit_pointers, FORMATION_RECORD_LIST_ALL);
        g_help_message_text_id = HELP_GRID_UNIT_BROWSE;
        g_formation_unit_browse_enabled = 1;
        g_formation_unit_banner_enabled = 1;
        unit_panel_toggle_preview_stats_thread(0);
        s_formation_item_saved_selected_unit_index = g_unit_selected_index;
        g_unit_selected_index = 0;
        formation_stage_selected_unit();
        g_formation_item_equipping_units_initialized = 1;
        menu_set_event_speed(0);
        g_formation_unit_cycle_mode = FORMATION_UNIT_CYCLE_ENABLED;
    }
    if (!thread_is_running(THREAD_SCREEN_SLOT_COMPARISON_STATUS)) {
        if ((g_menu_input_newly_pressed & PSX_PAD_CROSS) || (g_menu_input_newly_pressed & PSX_PAD_CIRCLE)) {
            g_formation_unit_browse_enabled = 0;
            g_formation_unit_banner_enabled = 0;
            g_formation_unit_count
                = formation_build_record_list(0, g_formation_unit_pointers, FORMATION_RECORD_LIST_ALL);
            g_unit_selected_index = s_formation_item_saved_selected_unit_index;
            formation_stage_selected_unit();
            menu_thread_request_stop(THREAD_SCREEN_SLOT_CHARACTER_STATUS);
            menu_thread_request_stop(THREAD_SCREEN_SLOT_NUMERIC_PANEL);
            menu_thread_request_stop(THREAD_SCREEN_SLOT_UNIT_STATUS);
            g_formation_item_equipping_units_initialized = 0;
            g_formation_unit_cycle_mode = FORMATION_UNIT_CYCLE_HIDDEN;
            g_sound_queued_effect_id = SOUND_SFX_CANCEL;
            return MENU_ITEM_LIST_STATE_BROWSE;
        }
    }
    return MENU_ITEM_LIST_STATE_EQUIPPED_BY;
}

/* Draw the Items screen's category tab row (the wide layout when `wide` is
 * set), with tab `row` selected and the tab cursor beside it; `mode` is the
 * script palette mode. The incoming mode stays in a2 until the first
 * drawing-helper call. */
void item_list_draw_tabs(s32 wide, s32 row, s32 mode) {
    s16 x;
    s16 y;
    /* One pointer serves the script then the quad; separate locals remove the argument copy. */
    void* drawing;
    s32 cursor_x;
    oriented_quad_t* cursor;

    x = g_formation_item_category_tab_x[row];
    /* The bytes test `wide` twice. */
    if (wide) {
        x -= 1;
    }
    if (!wide) {
        drawing = g_formation_item_category_tabs_script;
        y = 64;
    } else {
        y = 79;
        drawing = g_formation_item_category_tabs_wide_script;
    }
    menu_script_run_with_palette_mode(drawing, 0, mode);
    drawing = &g_formation_item_category_tab_sprites[row];
    ((oriented_quad_t*)drawing)->position.x = x;
    ((oriented_quad_t*)drawing)->position.y = y - (row == 0);
    menu_gfx_enqueue_oriented_textured_quad(drawing, menu_gfx_get_draw_color(), TEXTURE_UV_FLIP_NONE, 0, 44);
    cursor = &g_formation_item_category_tab_cursor_sprite;
    cursor_x = x + 9;
    if (row == 3) {
        cursor_x = x + 7;
    }
    cursor->position.x = cursor_x;
    cursor->position.y = y + 10;
    menu_gfx_enqueue_oriented_textured_quad(cursor, 0, TEXTURE_UV_FLIP_NONE, 0, 45);
}
