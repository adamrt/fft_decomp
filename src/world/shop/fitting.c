/* The fitting room previews equipment, tracks the bill and commits or undoes the chosen loadout. */

#include "fft/game/ability.h"
#include "fft/game/battle_unit.h"
#include "fft/game/item.h"
#include "fft/gfx/gfx.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/menu/help.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_cursor.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_list.h"
#include "fft/menu/menu_screen.h"
#include "fft/menu/menu_script.h"
#include "fft/menu/menu_selection.h"
#include "fft/party/equipment.h"
#include "fft/party/formation.h"
#include "fft/party/formation_ability.h"
#include "fft/party/item_list.h"
#include "fft/party/shop.h"
#include "fft/party/unit_grid.h"
#include "fft/party/unit_list.h"
#include "fft/party/unit_panel.h"
#include "fft/sys/sound.h"
#include "fft/sys/thread.h"
#include "fft/text/message.h"
#include "fft/text/text.h"
#include "psx/libc.h"
#include "psx/pad.h"
#include "psx/types.h"

/* Rows of the fitting room's menu; any other row, or a cancel, returns to the unit grid. */
typedef enum shop_fitting_menu_row {
    SHOP_FITTING_MENU_ROW_EQUIP = 0,
    SHOP_FITTING_MENU_ROW_BEST_FIT = 1,
    SHOP_FITTING_MENU_ROW_REMOVE = 2,
    SHOP_FITTING_MENU_ROW_SELL = 3,    /* its submenu's row 0 sells equipped items, the other the stock */
    SHOP_FITTING_MENU_ROW_CHECKOUT = 4 /* ends the fitting and pays */
} shop_fitting_menu_row_e;

/* Result of update_checkout_prompt. */
typedef enum checkout_result {
    SHOP_FITTING_CHECKOUT_DONE = -1,    /* bought, or left without buying: back to the shop's main menu */
    SHOP_FITTING_CHECKOUT_CANCELED = 0, /* back to the fitting room */
    SHOP_FITTING_CHECKOUT_PROMPT_OPEN = 1
} checkout_result_e;

extern u8 g_shop_fitting_initialized;
extern s32 g_shop_fitting_cost;
extern u8 g_shop_fitting_unit_chosen;
extern s8 g_shop_fitting_item_list_open;
extern s16 g_shop_fitting_previewed_cursor;
extern s8 g_shop_fitting_item_list_close;
extern s8 g_shop_fitting_equip_menu_initialized;
extern s8 g_shop_fitting_equip_slot;
extern u16 g_shop_fitting_slot_cursor_anim;
extern point16_t g_shop_fitting_slot_cursor_point;
extern s8 g_shop_fitting_remove_preview_initialized;
extern u16 g_shop_fitting_remove_cursor_anim;
extern point16_t g_shop_fitting_remove_cursor_point;
extern menu_entry_t g_shop_fitting_sell_equipped_menu;
extern u8 g_shop_fitting_sell_equipped_menu_open;
extern u16 g_shop_fitting_sell_equipped_cursor_anim;
extern point16_t g_shop_fitting_sell_equipped_cursor_point;
extern u8 g_shop_fitting_sell_equipped_prompt_active;
extern u8 g_shop_fitting_sell_equipped_slot;
extern u8 g_shop_fitting_sell_equipped_result_shown;
extern u8 g_shop_fitting_sell_initialized;
extern s16 g_shop_fitting_sell_step; /* shop_step_e: SELL_LIST or SELL_CONFIRM */

extern menu_entry_t g_shop_fitting_checkout_confirm_menu;
extern menu_entry_t g_shop_fitting_checkout_short_gil_menu;
extern u8 g_shop_fitting_checkout_prompt_initialized;
extern menu_entry_t* g_shop_fitting_checkout_prompt_menu;
extern u8 g_shop_fitting_checkout_prompt_active;
extern u8 g_shop_fitting_checkout_prompt_result;
static u8 s_shop_fitting_checkout_complete;
extern u8 g_shop_fitting_checkout_insufficient_gil;

/* Two-entry menu chain: row 3 of [0] opens [1] through [0]'s parent-index table. */
extern menu_entry_t g_shop_fitting_menu_thread_data[2];

/* Last equipment slot whose stat preview was built, -1 when none. The
 * ATTACK overlay has an unrelated 16-bit value at this same address. */
extern s8 g_shop_fitting_remove_previewed_equip_slot;
extern s16 g_shop_fitting_remove_previewed_unit_index;

/* The best-fit confirmation menu entry, followed directly by its open/closed
 * gate byte, as g_shop_fitting_sell_equipped_menu / _open are paired. */
extern menu_entry_t g_shop_fitting_best_fit_menu;
static s8 s_shop_fitting_best_fit_menu_open = 0; /* s8, not u8: the target loads it with lb */
extern u8 g_shop_fitting_item_list_menu_script[213];
extern u8 g_shop_fitting_cost_menu_script[103];

static void draw_fitting_cost(void);
static s32 update_checkout_prompt(void);
static void undo_fitting(void);
static void return_equipped_item(s16 unit_index, s16 equipment_index);
static void remove_trial_item(s16 formation_index, s16 equipment_index);
static void commit_fitting_purchase(void);

/* Menu callback: add `delta` to the fitting room's running cost and return
 * the new total. */
static s32 add_fitting_cost(s32 delta) {
    return g_shop_fitting_cost += delta;
}

/* Menu callback: no marker (-1) for any unit. */
static s32 get_fitting_unit_marker(s32 unused_unit_index) {
    return -1;
}

/* Fitting-room menu step: on entry (after a button press) clear the trial equipment and its cost;
 * then either browse the formation (Circle or Triangle opens the fitting menu for the unit, Cross
 * goes to the checkout) or run the fitting menu thread and dispatch its selection to the next
 * shop step. */
void shop_fitting_update_menu(void) {
    s32 busy;

    if (g_shop_fitting_initialized == 0) {
        if (g_menu_input_newly_pressed == 0) {
            shop_draw_gil();
            return;
        }
        formation_grid_init(0);
        memset(g_shop_fitting_items, 0, sizeof(g_shop_fitting_items));
        /* Subtract the running cost from itself: back to 0. */
        add_fitting_cost(-add_fitting_cost(0));
        g_shop_fitting_unit_chosen = 0;
        g_shop_fitting_cost_visible = 0;
        thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, -1, 0);
        g_shop_fitting_initialized = 1;
        return;
    }
    if (g_shop_fitting_unit_chosen == 0) {
        g_shop_background_visible = 0;
        if (g_formation_unit_banner_enabled != 0) {
            g_help_message_text_id
                = (g_formation_unit_banner_at_bottom != 0) ? HELP_GRID_BANNER_BOTTOM : HELP_GRID_BANNER_TOP;
        } else {
            g_help_message_text_id = 0;
        }
        busy = menu_screen_get_input_lockout();
        busy += unit_grid_check_scroll();
        if ((g_menu_input_primary_repeat & PSX_PAD_CROSS) && busy == 0) {
            g_sound_queued_effect_id = SOUND_SFX_CANCEL;
            g_formation_unit_banner_enabled = 0;
            g_shop_menu_step = SHOP_STEP_FITTING_ROOM_CHECKOUT;
        } else if ((g_menu_input_primary_repeat & (PSX_PAD_TRIANGLE | PSX_PAD_CIRCLE)) && busy == 0) {
            g_formation_unit_cycle_mode = FORMATION_UNIT_CYCLE_ENABLED;
            g_sound_queued_effect_id = SOUND_SFX_CONFIRM;
            g_shop_fitting_unit_chosen = 1;
            g_formation_unit_browse_enabled = 1;
            g_formation_unit_banner_at_bottom = 0;
            g_shop_fitting_cost_visible = 1;
            g_shop_fitting_menu_thread_data[0].selected_index = 0;
            g_shop_fitting_menu_thread_data[1].selected_index = 0;
            menu_selection_clear_records();
        } else {
            unit_grid_update(
                1, 1, 0, g_menu_input_secondary_repeat, g_menu_input_lock_mode, get_fitting_unit_marker, 0);
        }
    } else {
        g_shop_background_visible = 1;
        g_help_message_text_id = 0;
        if (menu_managed_thread_start_or_poll(THREAD_SCREEN_SLOT_MENU, g_shop_fitting_menu_thread_data) == 0) {
            if (g_menu_screen_selection_results[1] == SHOP_FITTING_MENU_ROW_EQUIP) {
                g_shop_menu_step = SHOP_STEP_FITTING_ROOM_EQUIP;
            } else if (g_menu_screen_selection_results[1] == SHOP_FITTING_MENU_ROW_BEST_FIT) {
                g_shop_menu_step = SHOP_STEP_FITTING_ROOM_BEST_FIT;
            } else if (g_menu_screen_selection_results[1] == SHOP_FITTING_MENU_ROW_REMOVE) {
                g_shop_menu_step = SHOP_STEP_FITTING_ROOM_REMOVE;
            } else if (g_menu_screen_selection_results[1] == SHOP_FITTING_MENU_ROW_SELL) {
                if (g_menu_screen_selection_results[2] == 0) {
                    g_shop_menu_step = SHOP_STEP_FITTING_ROOM_SELL_EQUIPPED;
                } else {
                    g_shop_menu_step = SHOP_STEP_FITTING_ROOM_SELL;
                }
            } else {
                g_shop_fitting_unit_chosen = 0;
                formation_grid_select_unit(g_unit_selected_index);
                g_formation_unit_cycle_mode = FORMATION_UNIT_CYCLE_HIDDEN;
                g_formation_unit_browse_enabled = 0;
                g_shop_fitting_cost_visible = 0;
                if (g_menu_screen_selection_results[1] == SHOP_FITTING_MENU_ROW_CHECKOUT) {
                    g_formation_unit_banner_enabled = 0;
                    g_shop_menu_step = SHOP_STEP_FITTING_ROOM_CHECKOUT;
                }
            }
            menu_selection_init_value(MENU_SCREEN_CURSOR_REMOVE_SLOT, 0);
            menu_selection_init_value(MENU_SCREEN_CURSOR_EQUIP_SLOT, 0);
        }
    }
    if (g_shop_fitting_cost_visible != 0) {
        draw_fitting_cost();
    }
}

/* Fitting room Equip step, the shop's counterpart of formation's update_equip_menu.
 *
 * With the slot list active, steps the equipment-slot cursor and shows the
 * equipped item's description; confirming opens the shop item list for the
 * slot. In the item list, confirming an equippable item returns the unit's
 * current item to the fitting room, equips the shop item (marked
 * SHOP_FITTING_ITEM, unpaid), adds its price to the fitting-room cost and recalculates stats,
 * while moving the cursor previews the stat change. Cancel leaves the list,
 * or from the slot list goes back to the fitting room's menu. */
void shop_fitting_update_equipment_menu(void) {
    s16 selected_index;
    s16 scroll_base_index;
    s32 prev;
    s32 slot;
    s32 value;
    u16 item;
    s16 equip;
    s32 result;

    if (g_shop_fitting_equip_menu_initialized == 0) {
        g_shop_fitting_equip_menu_initialized = 1;
        g_shop_fitting_previewed_cursor = -1;
        g_shop_fitting_item_list_open = 0;
        g_menu_list_selected_index = 0;
    }

    /* Cross closes the open list below, or leaves for the fitting room's menu. */
    if (g_menu_input_primary_repeat & PSX_PAD_CROSS) {
        g_sound_queued_effect_id = SOUND_SFX_CANCEL;
        if (g_shop_fitting_item_list_open != 0) {
            g_shop_fitting_item_list_close = 1;
        } else {
            g_shop_fitting_equip_menu_initialized = 0;
            g_shop_menu_step = SHOP_STEP_FITTING_ROOM;
        }
    } else if (g_shop_fitting_item_list_open == 0) {
        prev = g_shop_fitting_equip_slot;
        g_shop_fitting_equip_slot = menu_selection_step_vertical_with_sound(MENU_EQUIPMENT_SLOT_COUNT,
            MENU_SCREEN_CURSOR_EQUIP_SLOT, g_menu_input_primary_repeat, SOUND_SFX_PAGE_SWITCH);
        if (prev != g_shop_fitting_equip_slot) {
            g_menu_list_selected_index = 0;
        }

        if (g_formation_unit_pointers[g_unit_selected_index]->detail.equipment[g_shop_fitting_equip_slot]
            != ITEM_ID_NOTHING) {
            value = (g_formation_unit_pointers[g_unit_selected_index]->detail.equipment[g_shop_fitting_equip_slot]
                        & ITEM_ENTRY_ID_MASK)
                + HELP_TEXT_ID_ITEM_BASE;
        } else {
            value = -1;
        }
        g_help_message_text_id = value;

        if (g_menu_input_primary_repeat & PSX_PAD_CIRCLE) {
            g_sound_queued_effect_id = SOUND_SFX_CONFIRM;
            g_formation_unit_cycle_mode = FORMATION_UNIT_CYCLE_DISABLED;
            g_shop_fitting_item_list_open = 1;
            g_shop_fitting_previewed_cursor = -1;
            g_shop_fitting_cost_visible = 0;
            g_formation_change_banner_thread_params.style = 1;
            shop_build_stock_list(g_unit_selected_index, g_menu_screen_context_id, g_shop_fitting_equip_slot,
                g_item_list_entries, ITEM_LIST_MODE_MARK_UNEQUIPPABLE);

            /* Both hand slots share selection record 0, so the record is the slot less one. */
            slot = 0;
            if (g_shop_fitting_equip_slot != 0) {
                slot = g_shop_fitting_equip_slot - 1;
            }
            menu_selection_restore_record(slot, &selected_index, &scroll_base_index, g_item_list_entries);
            menu_scrollable_list_init(g_item_list_entries, selected_index, scroll_base_index,
                g_text_section_pointers[TEXT_SECTION_ITEM_NAMES]);
            g_menu_row_callbacks[0].value = equipment_row_get_equipped_count;
            g_menu_row_callbacks[1].value = equipment_row_get_item_count;
            g_menu_row_callbacks[2].icon = equipment_row_get_type_icon_source;
            g_menu_row_callbacks[3].icon = equipment_row_get_icon_source;
            g_menu_row_callbacks[4].value = shop_buy_get_price;
            menu_set_event_speed(2);
        }
    } else {
        item = g_item_list_entries[g_menu_list_selected_index];

        if (g_menu_input_primary_repeat & PSX_PAD_CIRCLE) {
            if (g_menu_list_entry_count == 0 || (item & ITEM_ENTRY_UNEQUIPPABLE)) {
                g_sound_queued_effect_id = SOUND_SFX_INVALID;
            } else {
                equip = item;
                result = equipment_check_slot_item(g_unit_selected_index, g_shop_fitting_equip_slot, equip);
                if (result < 0) {
                    g_sound_queued_effect_id = SOUND_SFX_INVALID;
                } else {
                    return_equipped_item(g_unit_selected_index, g_shop_fitting_equip_slot);
                    g_formation_unit_pointers[g_unit_selected_index]->detail.equipment[g_shop_fitting_equip_slot]
                        = item | SHOP_FITTING_ITEM;
                    add_fitting_cost(shop_get_item_price(equip));
                    /* 0: the item clashes with the other hand, which goes back to the fitting room too. */
                    if (result != 1) {
                        return_equipped_item(g_unit_selected_index, g_shop_fitting_equip_slot == 0);
                    }
                    g_shop_fitting_item_list_close = 1;
                    g_sound_queued_effect_id = SOUND_SFX_EQUIP;
                    formation_refresh_selected_stats();
                }
            }
        }

        /* Try the item on the preview unit, take the stat delta, then restore the preview unit's equipment. */
        if (g_menu_list_entry_count != 0 && g_shop_fitting_previewed_cursor != g_menu_list_selected_index) {
            g_shop_fitting_previewed_cursor = g_menu_list_selected_index;
            result = equipment_set_slot_item(FORMATION_PREVIEW_UNIT_INDEX, g_shop_fitting_equip_slot, item);
            if (result == 1) {
                unit_panel_toggle_preview_stats_thread(1);
                g_unit_panel_preview_stats_thread_params.redraw_request = result;
                equipment_calculate_loadout_delta(&g_item_preview_stat_detail, &g_unit_panel_selected_unit_stat_summary,
                    g_formation_unit_pointers[g_unit_selected_index]->detail.equipment,
                    g_formation_preview_unit->detail.equipment);
                bcopy(g_formation_unit_pointers[g_unit_selected_index]->detail.equipment,
                    g_formation_preview_unit->detail.equipment, sizeof(g_formation_preview_unit->detail.equipment));
            } else {
                unit_panel_toggle_preview_stats_thread(0);
            }
            g_unit_panel_status_display_thread_params.redraw_request = 1;
        }

        menu_script_run_with_palette_mode(
            g_shop_fitting_item_list_menu_script, g_menu_input_primary_repeat, menu_screen_check_busy());
        g_help_message_text_id = g_menu_list_entry_count != 0
            ? (g_item_list_entries[g_menu_list_selected_index] & ITEM_ENTRY_ID_MASK) + HELP_TEXT_ID_ITEM_BASE
            : -1;
    }

    if (g_shop_fitting_item_list_close != 0) {
        g_shop_fitting_cost_visible = 1;
        g_shop_fitting_item_list_close = 0;
        g_formation_change_banner_thread_params.style = 0;
        g_shop_fitting_item_list_open = 0;
        g_formation_unit_cycle_mode = FORMATION_UNIT_CYCLE_ENABLED;
        menu_set_event_speed(0);
        unit_panel_toggle_preview_stats_thread(0);
        g_unit_panel_status_display_thread_params.redraw_request = 1;
        slot = 0;
        if (g_shop_fitting_equip_slot != 0) {
            slot = g_shop_fitting_equip_slot - 1;
        }
        menu_selection_set_record(slot, g_menu_list_selected_index, g_menu_scroll_base_index, g_item_list_entries);
    }

    g_shop_fitting_slot_cursor_point.y = g_shop_fitting_equip_slot * 16 + 144;
    gfx_set_otag_index(61);
    menu_draw_sliding_cursor(&g_shop_fitting_slot_cursor_point, &g_shop_fitting_slot_cursor_anim,
        g_shop_fitting_item_list_open != 0 || g_menu_input_lock_mode != 0);
    if (g_shop_fitting_cost_visible != 0) {
        draw_fitting_cost();
    }
}

/* Row callback: the war funds left after paying for the items being tried on; the row is ignored. */
static s32 get_remaining_gil(s32 unused_row) {
    s32 gil = shop_adjust_gil(0);

    return gil - add_fitting_cost(0);
}

/* Report whether menu input is locked or the screen menu slot's thread still runs. The
 * argument is never read; the only caller passes 0. */
static s32 check_fitting_menu_busy(s32 unused) {
    s32 result = 0;

    if (g_menu_input_lock_mode != 0) {
        result = 1;
    } else if (thread_is_running(THREAD_SCREEN_SLOT_MENU) != 0) {
        result = 1;
    }
    return result;
}

/* Run the fitting room's cost display script with its three menu value
 * callbacks installed (gil, fitting cost, gil minus cost); the script gets
 * no input while a menu is busy. */
static void draw_fitting_cost(void) {
    g_menu_row_callbacks[0].value = shop_adjust_gil;
    g_menu_row_callbacks[1].value = add_fitting_cost;
    g_menu_row_callbacks[2].value = get_remaining_gil;
    menu_script_run_with_palette_mode(
        g_shop_fitting_cost_menu_script, g_menu_input_primary_repeat, check_fitting_menu_busy(0));
}

/* Fitting room Remove step, the counterpart of formation's update_remove_menu: takes a
 * tried-on item off the selected unit, refunding its price from the fitting room cost, and
 * previews the stat change of the slot under the cursor against the unit's own item held in
 * the fitting room.
 *
 * shop_update_unit_selection takes no arguments; with a one-argument prototype the
 * selected-unit copy leaves the target's delay slot. */
void shop_fitting_update_remove_menu(void) {
    s32 unused[16]; /* unreferenced; keeps the target's 0x78-byte frame */
    s8 slot;
    s32 index;
    s32 value;
    s32 equipped_item;
    s16 unit;

    if (g_shop_fitting_remove_previewed_unit_index != g_unit_selected_index) {
        unit = g_unit_selected_index;
        g_shop_fitting_remove_previewed_unit_index = unit;
        g_shop_fitting_remove_preview_initialized = 0;
        shop_update_unit_selection();
        menu_input_clear_state();
    }
    if (g_shop_fitting_remove_preview_initialized == 0) {
        g_shop_fitting_remove_previewed_equip_slot = -1;
        g_shop_fitting_remove_preview_initialized = 1;
    }
    if (g_menu_input_primary_repeat & PSX_PAD_CROSS) {
        unit_panel_toggle_preview_stats_thread(0);
        g_unit_panel_status_display_thread_params.redraw_request = 1;
        g_shop_menu_step = SHOP_STEP_FITTING_ROOM;
        g_shop_fitting_remove_preview_initialized = 0;
        g_sound_queued_effect_id = SOUND_SFX_CANCEL;
    }
    slot = menu_selection_step_vertical_with_sound(
        MENU_EQUIPMENT_SLOT_COUNT, MENU_SCREEN_CURSOR_REMOVE_SLOT, g_menu_input_primary_repeat, SOUND_SFX_PAGE_SWITCH);
    if (g_formation_unit_pointers[g_unit_selected_index]->detail.equipment[(u8)slot] != ITEM_ID_NOTHING) {
        value = (g_formation_unit_pointers[g_unit_selected_index]->detail.equipment[(u8)slot] & ITEM_ENTRY_ID_MASK)
            + HELP_TEXT_ID_ITEM_BASE;
    } else {
        value = -1;
    }
    g_help_message_text_id = value;
    g_shop_fitting_remove_cursor_point.y = (u8)slot * 16 + 144;
    gfx_set_otag_index(61);
    menu_draw_sliding_cursor(
        &g_shop_fitting_remove_cursor_point, &g_shop_fitting_remove_cursor_anim, menu_input_get_lock_mode(0));
    /* Only a tried-on shop item (SHOP_FITTING_ITEM) can be taken off here; its price comes off the cost. */
    if (g_menu_input_primary_repeat & PSX_PAD_CIRCLE) {
        equipped_item = g_formation_unit_pointers[g_unit_selected_index]->detail.equipment[(u8)slot];
        if ((equipped_item >> 15) == 0) {
            g_sound_queued_effect_id = SOUND_SFX_INVALID;
        } else {
            add_fitting_cost(-shop_get_item_price(equipped_item & ITEM_ENTRY_ID_MASK));
            remove_trial_item(g_unit_selected_index, slot & 0xFF);
            formation_refresh_selected_stats();
            g_sound_queued_effect_id = SOUND_SFX_UNEQUIP;
            g_shop_fitting_remove_previewed_equip_slot = -1;
        }
    }
    index = (u8)slot;
    if (g_shop_fitting_remove_previewed_equip_slot != index) {
        equipped_item = g_formation_unit_pointers[g_unit_selected_index]->detail.equipment[index];
        g_shop_fitting_remove_previewed_equip_slot = slot;
        if ((equipped_item >> 15) != 0) {
            unit_panel_toggle_preview_stats_thread(1);
            equipment_calculate_swap_delta(&g_item_preview_stat_detail, &g_unit_panel_selected_unit_stat_summary,
                equipped_item, g_shop_fitting_items[g_unit_selected_index][index], index);
            g_unit_panel_preview_stats_thread_params.redraw_request = 1;
        } else {
            unit_panel_toggle_preview_stats_thread(0);
        }
        g_unit_panel_status_display_thread_params.redraw_request = 1;
    }
    if (g_shop_fitting_cost_visible != 0) {
        draw_fitting_cost();
    }
}

/*
 * Fitting room step that prices the tried-on equipment.
 *
 * Runs the checkout prompt: done returns to the shop's main menu (message
 * TEXT_ID_SHOP_ANYTHING_ELSE); canceled shows message TEXT_ID_SHOP_FITTING_WHO until any face button, which
 * returns to the fitting room with the unit's stats recalculated.
 */
void shop_fitting_update_checkout(void) {
    s32 result;

    g_shop_background_visible = 1;
    if (s_shop_fitting_checkout_complete != 0) {
        if (g_menu_input_primary_repeat & (PSX_PAD_TRIANGLE | PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SQUARE)) {
            g_shop_menu_step = SHOP_STEP_FITTING_ROOM;
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, -1, 0);
            s_shop_fitting_checkout_complete = 0;
            g_formation_unit_banner_enabled = 1;
            formation_refresh_selected_stats();
        }
    } else {
        result = update_checkout_prompt();
        if (result == SHOP_FITTING_CHECKOUT_DONE) {
            g_shop_menu_step = SHOP_STEP_MAIN_MENU;
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_ANYTHING_ELSE, 0);
            g_shop_fitting_initialized = 0;
        } else if (result == SHOP_FITTING_CHECKOUT_CANCELED) {
            s_shop_fitting_checkout_complete = 1;
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_FITTING_WHO, 0);
        }
    }
    shop_draw_gil();
}

/*
 * Run one frame of the fitting-room checkout prompt.
 *
 * Opens the pay prompt when the party can afford the fitting-room cost and
 * the "not enough gil" prompt otherwise; an empty cart is bought
 * immediately.
 */
static s32 update_checkout_prompt(void) {
    s32 balance;
    s32 cost;

    if (g_shop_fitting_checkout_prompt_initialized == 0) {
        if (thread_is_running(THREAD_SCREEN_SLOT_MESSAGE) != 0) {
            return SHOP_FITTING_CHECKOUT_PROMPT_OPEN;
        }
        g_shop_fitting_checkout_confirm_menu.selected_index = 0;
        g_shop_fitting_checkout_short_gil_menu.selected_index = 0;
        thread_start(THREAD_SCREEN_SLOT_MESSAGE, message_box_thread);
        balance = shop_adjust_gil(0) - (cost = add_fitting_cost(0));
        if (cost == 0) {
            commit_fitting_purchase();
            return SHOP_FITTING_CHECKOUT_DONE;
        }
        if (balance >= 0) {
            g_sound_suppressed = 1;
            g_shop_fitting_checkout_prompt_menu = &g_shop_fitting_checkout_confirm_menu;
            g_text_substitution_values[0] = cost;
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_FITTING_PRICE, 0);
            g_shop_fitting_checkout_insufficient_gil = 0;
        } else {
            g_shop_fitting_checkout_prompt_menu = &g_shop_fitting_checkout_short_gil_menu;
            thread_set_parameters(
                THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_FITTING_SHORT_OF_GIL, 0);
            g_shop_fitting_checkout_insufficient_gil = 1;
        }
        g_shop_fitting_checkout_prompt_initialized = 1;
        g_shop_fitting_checkout_prompt_active = 1;
    }
    if (g_shop_fitting_checkout_prompt_active != 0) {
        g_shop_fitting_checkout_prompt_active = menu_managed_thread_start_or_poll(
            MENU_SCREEN_THREAD_SLOT_UPPER_MENU, g_shop_fitting_checkout_prompt_menu);
        if (g_shop_fitting_checkout_prompt_active != 0) {
            return SHOP_FITTING_CHECKOUT_PROMPT_OPEN;
        }
        g_shop_fitting_checkout_prompt_result = g_menu_screen_selection_results[MENU_SCREEN_SELECTION_PROMPT_RESULT];
        if (g_shop_fitting_checkout_insufficient_gil == 0) {
            g_sound_suppressed = 0;
            if (g_shop_fitting_checkout_prompt_result == 0) {
                balance = -add_fitting_cost(0);
                shop_adjust_gil(balance);
                add_fitting_cost(balance);
                commit_fitting_purchase();
                formation_save_records();
                g_sound_queued_effect_id = SOUND_SFX_SHOP_TRANSACTION;
                item_list_rebuild_category(0);
                item_list_rebuild_category(1);
                item_list_rebuild_category(2);
                item_list_rebuild_category(3);
                item_list_rebuild_category(4);
                g_shop_fitting_checkout_prompt_initialized = 0;
                return SHOP_FITTING_CHECKOUT_DONE;
            }
            if (g_shop_fitting_checkout_prompt_result == 1) {
                g_sound_queued_effect_id = SOUND_SFX_CONFIRM;
            }
            thread_set_parameters(
                THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_FITTING_NOTHING_MORE, 0);
            return SHOP_FITTING_CHECKOUT_PROMPT_OPEN;
        }
        if (g_shop_fitting_checkout_prompt_result != 1) {
            undo_fitting();
            g_shop_fitting_checkout_prompt_initialized = 0;
            return SHOP_FITTING_CHECKOUT_DONE;
        }
        thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, -1, 0);
        g_shop_fitting_checkout_prompt_initialized = 0;
        return SHOP_FITTING_CHECKOUT_CANCELED;
    }
    if (menu_managed_thread_start_or_poll(MENU_SCREEN_THREAD_SLOT_UPPER_MENU, &g_shop_fitting_checkout_short_gil_menu)
        != 0) {
        return SHOP_FITTING_CHECKOUT_PROMPT_OPEN;
    }
    g_shop_fitting_checkout_prompt_initialized = 0;
    if (g_menu_screen_selection_results[MENU_SCREEN_SELECTION_PROMPT_RESULT] != 1) {
        if (g_shop_fitting_checkout_prompt_result != 0) {
            undo_fitting();
        }
        return SHOP_FITTING_CHECKOUT_DONE;
    }
    thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, -1, 0);
    return SHOP_FITTING_CHECKOUT_CANCELED;
}

/* Undo the fitting room: give every unit back the items it set aside there and clear the
 * reservations. A slot holding a flagged item (bit 14 or 15) is restored even when
 * nothing was set aside, which empties it. */
static void undo_fitting(void) {
    s32 i;
    s32 j;

    for (i = 0; i < g_formation_unit_count; i++) {
        for (j = 0; j < MENU_EQUIPMENT_SLOT_COUNT; j++) {
            if ((g_formation_unit_pointers[i]->detail.equipment[j] >> 14) != 0
                || g_shop_fitting_items[i][j] != ITEM_ID_NOTHING) {
                g_formation_unit_pointers[i]->detail.equipment[j] = g_shop_fitting_items[i][j];
            }
            g_shop_fitting_items[i][j] = ITEM_ID_NOTHING;
        }
    }
}

/*
 * Fitting room Best Fit step. On entry it puts the unit's own items, set aside in the fitting
 * room, back into the weapon and armor slots holding tried-on items, asks
 * shop_fitting_build_best_fit for a suggested set, restores the slots and previews the stat
 * change. Confirming commits the suggestion slot by slot: a suggested shop item sets the
 * slot's item aside (or refunds it) and adds its price, and a slot losing a tried-on item has
 * its price refunded. Either way the step returns to the fitting room's menu.
 *
 * Shapes the bytes need: the unused arrays keep `staged` at the target's sp+80 in a 128-byte
 * frame (a single unused[18] puts it at sp+88); the menu result goes to `i` because the target
 * reuses its register as the commit loop's counter; `unit_slot` and `room_base` take their own
 * statements so the preheader computes the two addresses in the target's order (no respelling
 * of the address sum does); the commit loop loads both slots at its head, as loading either in
 * an arm duplicates the load; and g_menu_screen_selection_results[5] is reread each time rather
 * than kept in a local.
 */
void shop_fitting_update_best_fit(void) {
    s32 unused[16];
    u16 staged[4];
    s32 unused_tail[2];
    s32 i;
    s32 item;

    if (s_shop_fitting_best_fit_menu_open == 0) {
        formation_unit_t** unit_slot;
        s16* room_base;
        s16* reserved;

        g_shop_fitting_best_fit_menu.selected_index = 0;
        bcopy(g_formation_unit_pointers[g_unit_selected_index]->detail.equipment, staged, sizeof(staged));
        unit_slot = &g_formation_unit_pointers[g_unit_selected_index];
        room_base = &g_shop_fitting_items[0][0];
        reserved = room_base + g_unit_selected_index * MENU_EQUIPMENT_SLOT_COUNT;
        for (i = 0; i < MENU_EQUIPMENT_SLOT_ACCESSORY; i++, reserved++) {
            if (((*unit_slot)->detail.equipment[i] >> 15) != 0) {
                (*unit_slot)->detail.equipment[i] = *reserved;
            }
        }
        shop_fitting_build_best_fit(
            g_unit_selected_index, g_menu_screen_context_id, g_item_preview_stat_detail.state.equipment);
        g_item_preview_stat_detail.state.equipment[MENU_EQUIPMENT_SLOT_ACCESSORY]
            = g_formation_unit_pointers[g_unit_selected_index]->detail.equipment[MENU_EQUIPMENT_SLOT_ACCESSORY];
        bcopy(staged, g_formation_unit_pointers[g_unit_selected_index]->detail.equipment, sizeof(staged));
        equipment_calculate_loadout_delta(&g_item_preview_stat_detail, &g_unit_panel_selected_unit_stat_summary,
            g_formation_unit_pointers[g_unit_selected_index]->detail.equipment,
            (u16*)g_item_preview_stat_detail.state.equipment);
        g_item_preview_stat_detail.state.two_hands = equipment_is_two_handing_weapon(
            g_item_preview_stat_detail.state.equipment, ability_has_two_hands(g_unit_selected_index));
        formation_toggle_preview_equipment_panel(1);
        unit_panel_toggle_preview_stats_thread(1);
        g_unit_panel_status_display_thread_params.redraw_request = 1;
        g_unit_panel_preview_stats_thread_params.redraw_request = 1;
        s_shop_fitting_best_fit_menu_open = 1;
        g_formation_unit_cycle_mode = FORMATION_UNIT_CYCLE_DISABLED;
        g_sound_suppressed = 1;
    }
    i = menu_managed_thread_start_or_poll(THREAD_SCREEN_SLOT_MENU, &g_shop_fitting_best_fit_menu);
    if (i == 0) {
        if (g_menu_screen_selection_results[5] == 0) {
            g_sound_queued_effect_id = SOUND_SFX_EQUIP;
        }
        if (g_menu_screen_selection_results[5] == 1) {
            g_sound_queued_effect_id = SOUND_SFX_CONFIRM;
        }
        formation_toggle_preview_equipment_panel(0);
        unit_panel_toggle_preview_stats_thread(0);
        g_unit_panel_status_display_thread_params.redraw_request = 1;
        s_shop_fitting_best_fit_menu_open = 0;
        g_formation_unit_cycle_mode = FORMATION_UNIT_CYCLE_ENABLED;
        if (g_menu_screen_selection_results[5] == 0) {
            for (; i < MENU_EQUIPMENT_SLOT_ACCESSORY; i++) {
                u16 suggested;
                s32 shifted;
                s32 current;

                /* Widened by hand from the unsigned slot so the shift also serves the sign
                 * (SHOP_FITTING_ITEM) test; an s16 `item` costs a truncation copy and a
                 * seventh saved register. */
                suggested = g_item_preview_stat_detail.state.equipment[i];
                shifted = suggested << 16;
                item = shifted >> 16;
                current = g_formation_unit_pointers[g_unit_selected_index]->detail.equipment[i];
                if (item == 0 || shifted < 0) {
                    return_equipped_item(g_unit_selected_index, i);
                    add_fitting_cost(shop_get_item_price(item));
                } else if ((current >> 15) != 0) {
                    add_fitting_cost(-shop_get_item_price(current));
                    g_shop_fitting_items[g_unit_selected_index][i] = ITEM_ID_NOTHING;
                }
                g_formation_unit_pointers[g_unit_selected_index]->detail.equipment[i] = item;
            }
            formation_refresh_selected_stats();
        }
        g_shop_menu_step = SHOP_STEP_FITTING_ROOM;
        g_sound_suppressed = 0;
        thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, -1, 0);
    }
    if (g_shop_fitting_cost_visible != 0) {
        draw_fitting_cost();
    }
}

/*
 * Run one frame of the shop's sell-equipped-item menu.
 *
 * The cursor walks the selected unit's five equipment slots; confirming a
 * slot the unit owns (non-empty, not taken from the shop) opens a sale prompt
 * for half the item's price and, on acceptance, credits the gil and clears
 * the slot. Cross returns to the fitting room's menu.
 */
void shop_fitting_update_equipped_sale(void) {
    s32 close = 0;
    u32 item;
    s32 text_id;
    u32 input;

    if (g_shop_fitting_sell_equipped_menu_open == 0) {
        if (thread_is_running(THREAD_SCREEN_SLOT_MESSAGE) == 0) {
            thread_start(THREAD_SCREEN_SLOT_MESSAGE, message_box_thread);
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SELL_PROMPT, 0);
            g_shop_fitting_sell_equipped_prompt_active = 0;
            g_formation_unit_cycle_mode = FORMATION_UNIT_CYCLE_DISABLED;
            g_shop_fitting_sell_equipped_menu_open = 1;
            g_shop_fitting_sell_equipped_result_shown = 0;
        }
    } else {
        if (g_shop_fitting_sell_equipped_result_shown != 0) {
            if (g_menu_input_primary_repeat
                & (PSX_PAD_TRIANGLE | PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SQUARE | PSX_PAD_DPAD_MASK)) {
                thread_set_parameters(
                    THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SELL_ANYTHING_ELSE, 0);
                g_shop_fitting_sell_equipped_result_shown = 0;
            }
        } else if (g_shop_fitting_sell_equipped_prompt_active == 0) {
            g_shop_fitting_sell_equipped_slot = menu_selection_step_vertical_with_sound(MENU_EQUIPMENT_SLOT_COUNT,
                MENU_SCREEN_CURSOR_REMOVE_SLOT, g_menu_input_primary_repeat, SOUND_SFX_PAGE_SWITCH);
            if (g_formation_unit_pointers[g_unit_selected_index]->detail.equipment[g_shop_fitting_sell_equipped_slot]
                != ITEM_ID_NOTHING) {
                text_id = (g_formation_unit_pointers[g_unit_selected_index]
                                  ->detail.equipment[g_shop_fitting_sell_equipped_slot]
                              & ITEM_ENTRY_ID_MASK)
                    + HELP_TEXT_ID_ITEM_BASE;
            } else {
                text_id = -1;
            }
            input = g_menu_input_primary_repeat;
            g_help_message_text_id = text_id;
            if (input & PSX_PAD_CIRCLE) {
                item = g_formation_unit_pointers[g_unit_selected_index]
                           ->detail.equipment[g_shop_fitting_sell_equipped_slot];
                if (item == ITEM_ID_NOTHING || (item >> 15) != 0) {
                    g_sound_queued_effect_id = SOUND_SFX_INVALID;
                } else {
                    g_sound_queued_effect_id = SOUND_SFX_CONFIRM;
                    g_shop_fitting_sell_equipped_prompt_active = 1;
                    g_shop_fitting_sell_equipped_menu.selected_index = 0;
                    g_text_substitution_values[0] = shop_get_item_half_price(item);
                    thread_set_parameters(
                        THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SELL_OFFER, 0);
                }
            } else if (input & PSX_PAD_CROSS) {
                close = 1;
            }
        } else {
            g_help_message_text_id = 0;
            g_sound_suppressed = g_shop_fitting_sell_equipped_prompt_active
                = menu_managed_thread_start_or_poll(THREAD_SCREEN_SLOT_MENU, &g_shop_fitting_sell_equipped_menu);
            if (g_shop_fitting_sell_equipped_prompt_active == 0) {
                if (g_menu_screen_selection_results[MENU_SCREEN_SELECTION_PROMPT_RESULT] == 0) {
                    thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_THANKS, 0);
                    shop_adjust_gil(g_text_substitution_values[0]);
                    g_formation_unit_pointers[g_unit_selected_index]
                        ->detail.equipment[g_shop_fitting_sell_equipped_slot] = ITEM_ID_NOTHING;
                    formation_refresh_selected_stats();
                    g_sound_queued_effect_id = SOUND_SFX_SHOP_TRANSACTION;
                } else {
                    if (g_menu_screen_selection_results[MENU_SCREEN_SELECTION_PROMPT_RESULT] == 1) {
                        g_sound_queued_effect_id = SOUND_SFX_CONFIRM;
                    }
                    thread_set_parameters(
                        THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_DECLINED, 0);
                }
                g_shop_fitting_sell_equipped_result_shown = 1;
            }
        }
        if (close != 0) {
            g_sound_queued_effect_id = SOUND_SFX_CANCEL;
            g_formation_unit_cycle_mode = FORMATION_UNIT_CYCLE_ENABLED;
            g_shop_fitting_sell_equipped_menu_open = 0;
            g_shop_menu_step = SHOP_STEP_FITTING_ROOM;
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, -1, 0);
        }
        g_shop_fitting_sell_equipped_cursor_point.y = g_shop_fitting_sell_equipped_slot * 16 + 144;
        gfx_set_otag_index(61);
        menu_draw_sliding_cursor(&g_shop_fitting_sell_equipped_cursor_point, &g_shop_fitting_sell_equipped_cursor_anim,
            menu_input_get_lock_mode(0));
    }
    draw_fitting_cost();
}

/*
 * The fitting room's Sell option (SHOP_STEP_FITTING_ROOM_SELL): run the
 * shop's sell list and sell confirm steps inside the fitting room, after
 * restarting the message box and stopping the unit panels.
 *
 * Those steps set g_shop_menu_step themselves; their result is kept as
 * the sub-step and the shop step put back to FITTING_ROOM_SELL, except that
 * leaving for the main menu returns to the fitting room's menu instead.
 */
void shop_fitting_update_inventory_sale(void) {
    if (g_shop_fitting_sell_initialized == 0) {
        if (thread_is_running(THREAD_SCREEN_SLOT_MESSAGE) != 0) {
            return;
        }
        thread_start(THREAD_SCREEN_SLOT_MESSAGE, message_box_thread);
        g_formation_unit_browse_enabled = 0;
        g_formation_unit_banner_enabled = 0;
        unit_panel_stop_all();
        g_formation_unit_cycle_mode = FORMATION_UNIT_CYCLE_HIDDEN;
        g_shop_fitting_sell_step = SHOP_STEP_SELL_LIST;
        menu_selection_clear_record(5);
        menu_selection_clear_record(6);
        menu_selection_clear_record(7);
        menu_selection_clear_record(8);
        menu_selection_clear_record(9);
        g_shop_fitting_sell_initialized = 1;
    }
    g_shop_menu_step = g_shop_fitting_sell_step;
    if (g_shop_fitting_sell_step == SHOP_STEP_SELL_LIST) {
        shop_sell_update_list();
        if (g_shop_fitting_sell_step != g_shop_menu_step) {
            menu_screen_reset_selection_results();
        }
    } else if (g_shop_fitting_sell_step == SHOP_STEP_SELL_CONFIRM) {
        shop_sell_update_confirm();
    }
    if (g_shop_menu_step == SHOP_STEP_MAIN_MENU) {
        g_shop_menu_step = SHOP_STEP_FITTING_ROOM;
        g_formation_unit_cycle_mode = FORMATION_UNIT_CYCLE_ENABLED;
        g_shop_fitting_sell_initialized = 0;
        g_formation_unit_browse_enabled = 1;
        menu_set_event_speed(2);
        thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, -1, 0);
        return;
    }
    g_shop_fitting_sell_step = g_shop_menu_step;
    g_shop_menu_step = SHOP_STEP_FITTING_ROOM_SELL;
}

/* Clears one equipment slot of a formation unit. An item the unit owned goes
 * back to the fitting room reserve; a tried-on shop item is refunded from the fitting room cost instead. */
static void return_equipped_item(s16 unit_index, s16 equipment_index) {
    s32 equipped_item = g_formation_unit_pointers[unit_index]->detail.equipment[equipment_index];

    if (equipped_item != ITEM_ID_NOTHING) {
        if ((equipped_item >> 15) == 0) {
            g_shop_fitting_items[unit_index][equipment_index] = equipped_item;
        } else {
            add_fitting_cost(-shop_get_item_price(equipped_item & ITEM_ENTRY_ID_MASK));
        }
        g_formation_unit_pointers[unit_index]->detail.equipment[equipment_index] = ITEM_ID_NOTHING;
    }
}

/* Take the tried-on item off one slot and put back what the unit set aside in the fitting room:
 * for a hand slot, both hands' reserved items when both hands are now empty, else the slot's
 * own reserved item if it fits beside the other hand; any other slot always gets its reserved
 * item (possibly nothing) back. The fit check uses g_unit_selected_index, which is what every
 * caller passes as formation_index. */
static void remove_trial_item(s16 formation_index, s16 equipment_index) {
    u16 reserved_item;

    g_formation_unit_pointers[formation_index]->detail.equipment[equipment_index] = ITEM_ID_NOTHING;
    reserved_item = g_shop_fitting_items[formation_index][equipment_index];
    if (equipment_index < MENU_EQUIPMENT_SLOT_HEAD) {
        u16 right_hand = g_formation_unit_pointers[formation_index]->detail.equipment[MENU_EQUIPMENT_SLOT_RIGHT_HAND];
        u16 left_hand = g_formation_unit_pointers[formation_index]->detail.equipment[MENU_EQUIPMENT_SLOT_LEFT_HAND];

        if (right_hand == ITEM_ID_NOTHING && left_hand == ITEM_ID_NOTHING) {
            g_formation_unit_pointers[formation_index]->detail.equipment[MENU_EQUIPMENT_SLOT_RIGHT_HAND]
                = g_shop_fitting_items[formation_index][MENU_EQUIPMENT_SLOT_RIGHT_HAND];
            g_formation_unit_pointers[formation_index]->detail.equipment[MENU_EQUIPMENT_SLOT_LEFT_HAND]
                = g_shop_fitting_items[formation_index][MENU_EQUIPMENT_SLOT_LEFT_HAND];
            g_shop_fitting_items[formation_index][MENU_EQUIPMENT_SLOT_RIGHT_HAND] = ITEM_ID_NOTHING;
            g_shop_fitting_items[formation_index][MENU_EQUIPMENT_SLOT_LEFT_HAND] = ITEM_ID_NOTHING;
            return;
        }
        if (reserved_item != ITEM_ID_NOTHING
            && equipment_check_slot_item(g_unit_selected_index, equipment_index, reserved_item) == 1) {
            g_formation_unit_pointers[formation_index]->detail.equipment[equipment_index] = reserved_item;
            g_shop_fitting_items[formation_index][equipment_index] = ITEM_ID_NOTHING;
        }
    } else {
        g_formation_unit_pointers[formation_index]->detail.equipment[equipment_index] = reserved_item;
        g_shop_fitting_items[formation_index][equipment_index] = ITEM_ID_NOTHING;
    }
}

/* Complete a fitting-room purchase: every tried-on item (entry bits 14-15
 * set) becomes the unit's own, and the equipment it displaced, kept in
 * g_shop_fitting_items, goes back to the inventory. */
static void commit_fitting_purchase(void) {
    s32 i;
    s32 j;

    for (i = 0; i < g_formation_unit_count; i++) {
        for (j = 0; j < MENU_EQUIPMENT_SLOT_COUNT; j++) {
            s32 equipped_item = g_formation_unit_pointers[i]->detail.equipment[j];
            if ((equipped_item >> 14) != 0) {
                g_formation_unit_pointers[i]->detail.equipment[j] &= ITEM_ENTRY_ID_MASK;
            }
            item_adjust_inventory_count(g_shop_fitting_items[i][j], 1);
            g_shop_fitting_items[i][j] = ITEM_ID_NOTHING;
        }
    }
}
