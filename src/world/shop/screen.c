/* The item shop runs the shared shop screen and its buying and selling menus. */

#include "fft/game/ability.h"
#include "fft/game/battle_unit.h"
#include "fft/game/item.h"
#include "fft/gfx/fade.h"
#include "fft/gfx/gfx_image.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/menu/help.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_gfx.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_list.h"
#include "fft/menu/menu_screen.h"
#include "fft/menu/menu_script.h"
#include "fft/menu/menu_selection.h"
#include "fft/menu/menu_window.h"
#include "fft/party/equipment.h"
#include "fft/party/formation.h"
#include "fft/party/formation_ability.h"
#include "fft/party/formation_item.h"
#include "fft/party/item_list.h"
#include "fft/party/shop.h"
#include "fft/party/unit_grid.h"
#include "fft/party/unit_panel.h"
#include "fft/script/script_variable.h"
#include "fft/sys/memory.h"
#include "fft/sys/music.h"
#include "fft/sys/sound.h"
#include "fft/sys/thread.h"
#include "fft/text/message.h"
#include "fft/text/text.h"
#include "psx/libc.h"
#include "psx/libgpu.h"
#include "psx/pad.h"
#include "psx/types.h"

extern u8 g_menu_screen_text_shop_menu_labels_data[240];
extern menu_entry_t g_shop_main_menu_thread_data;

extern u8 g_shop_quantity_menu_running;
extern s8 g_shop_buy_list_initialized;
static s8 s_shop_buy_equip_check_pending;
extern s16 g_shop_buy_message_wait;
extern s16 g_shop_buy_item;
extern s32 g_shop_buy_unit_price;
extern u8 g_shop_buy_total_shown;
extern u8 g_shop_buy_equip_initialized;
extern u8 g_shop_buy_equip_preview_visible;
extern s16 g_shop_buy_equip_item;
extern s16 g_shop_buy_equip_last_unit;
extern u8 g_shop_buy_equip_saved_browse;
extern s8 g_shop_sell_list_initialized;
extern s16 g_shop_sell_message_wait;
extern u8 g_shop_sell_menu_running; /* the sell quantity menu is open */

extern u16 g_shop_sell_item; /* item being sold */

extern u8 g_shop_sell_confirm_shown; /* confirmation prompt shown */

/* Byte-aligned display streams; each extent includes the terminating opcode. */
extern u8 g_shop_war_funds_script[34];
extern u8 g_shop_buy_menu_script[227];
extern u8 g_shop_sell_list_menu_script[235];

static void update_shop_menu(void);
static void update_exit_fade(void);
static void update_buy_list(void);
static void update_buy_confirm(void);
static s32 update_buy_quantity(void);

static s32 update_sell_quantity(void);

/* Indexed by shop_step_e. */
static void (*s_shop_step_handlers[])(void) = {
    update_shop_menu,
    update_buy_list,
    update_buy_confirm,
    shop_buy_update_unit_preview,
    shop_sell_update_list,
    shop_sell_update_confirm,
    shop_fitting_update_menu,
    shop_fitting_update_equipment_menu,
    shop_fitting_update_best_fit,
    shop_fitting_update_remove_menu,
    shop_fitting_update_equipped_sale,
    shop_fitting_update_inventory_sale,
    shop_fitting_update_checkout,
    update_exit_fade,
    shop_fur_update_menu,
    shop_fur_buy_update_list,
    shop_fur_buy_update_confirm,
    shop_fur_buy_update_unit_preview,
    shop_fur_sell_update_list,
    shop_fur_sell_update_confirm,
    shop_soldier_update_menu,
    shop_soldier_hire_update_preview,
    shop_soldier_hire_update_confirm,
    shop_soldier_hire_update_name,
    shop_soldier_hire_update_fee,
    shop_soldier_reopen_menu,
    shop_soldier_rename_update_unit,
    shop_soldier_rename_update_name,
};

/* Backdrop and VRAM rectangles, followed by the main menu and exit gates. */
static RECT s_shop_background_rect = { 0, 64, 255, 128 };

static RECT s_shop_backdrop_tile_rect = { 0, 0, 256, 240 };

static RECT s_shop_edge_tile_rect = { 255, 0, 1, 240 };

static RECT s_shop_background_vram_rect = { 768, 0, 256, 128 };

static RECT s_shop_vram_backup_rect = { 0, 0, 256, 128 };

static u8 s_shop_main_menu_running = 0;

static u8 s_shop_exit_fade_started = 0;

static u8 s_shop_exit_step_initialized = 0;

/* Run a shop screen (item shop, Fur Shop or Soldier Office): set the primitive budgets,
 * load the town's backdrop and the shop music, then run frames through the step handlers
 * until the exit step, saving the party records and restoring VRAM on the way out. */
void shop_run_screen(s32 shop_type) {
    POLY_FT4 textured_quads[2 * 500];
    POLY_G4 gradient_quads[2 * 90];
    POLY_GT4 textured_gradient_quads[2 * 60];
    TILE tiles[2 * 30];
    LINE_F2 flat_lines[2 * 10];
    DR_MOVE draw_moves[2 * 30];
    DR_MODE draw_modes[2 * 30];
    DR_AREA draw_areas[2 * 10];
    u32 otags[2 * 64];
    menu_gfx_context_t buffers[2];
    u32* tim;
    s32 buttons;
    s32 ot_index;
    s32 disabled;
    s32 tim_index;
    s16 last_step;

    g_menu_screen_ot_length = 64;
    g_menu_screen_textured_quad_capacity = 500;
    g_gfx_poly_f3_capacity = 0;
    g_gfx_poly_ft3_capacity = 0;
    g_gfx_poly_f4_capacity = 0;
    g_gfx_poly_g3_capacity = 0;
    g_gfx_poly_gt3_capacity = 0;
    g_menu_screen_gradient_quad_capacity = 90;
    g_menu_screen_textured_gradient_quad_capacity = 60;
    g_menu_screen_flat_line_capacity = 10;
    g_gfx_line_f3_capacity = 0;
    g_gfx_line_f4_capacity = 0;
    g_menu_screen_gradient_line_capacity = 0;
    g_menu_screen_line_g3_capacity = 0;
    g_gfx_line_g4_capacity = 0;
    g_gfx_tile_capacity = 30;
    g_gfx_tile_1_capacity = 0;
    g_gfx_tile_8_capacity = 0;
    g_gfx_tile_16_capacity = 0;
    g_gfx_sprite_capacity = 0;
    g_gfx_sprite_8_capacity = 0;
    g_gfx_sprite_16_capacity = 0;
    g_menu_screen_draw_move_capacity = 30;
    g_menu_screen_draw_area_capacity = 10;
    g_gfx_draw_mode_capacity = 30;

    /* Until the loop, buttons holds the town background, ot_index the music and disabled the
     * shopkeeper's first line. */
    g_menu_screen_context_id = shop_type;
    buttons = script_variable_get(SCRIPT_VAR_TOWN_BACKGROUND);
    if (shop_type == MENU_SCREEN_CONTEXT_FUR_SHOP) {
        ot_index = MUSIC_FUR_SHOP;
        g_shop_menu_step = SHOP_STEP_FUR_MENU;
        disabled = TEXT_ID_SHOP_FUR_WELCOME;
        tim_index = 3;
    } else if (shop_type == MENU_SCREEN_CONTEXT_SOLDIER_OFFICE) {
        ot_index = MUSIC_SOLDIER_OFFICE;
        g_shop_menu_step = SHOP_STEP_SOLDIER_MENU;
        disabled = TEXT_ID_SHOP_SOLDIER_WELCOME;
        tim_index = 6;
    } else {
        g_menu_screen_context_id = script_variable_get(SCRIPT_VAR_LOCATION);
        ot_index = MUSIC_SHOP;
        disabled = TEXT_ID_SHOP_WELCOME;
        tim_index = 0;
        g_shop_menu_step = SHOP_STEP_MAIN_MENU;
    }

    /* After the backdrop is in VRAM, the TIM buffer is reused for a VRAM backup that the exit loads back. */
    SetDispMask(0);
    while (DrawSync(1) != 0) { }
    gfx_move_image_and_wait(&s_shop_background_vram_rect, 0, 0);
    tim = shop_load_background(tim_index + buttons);
    gfx_load_image_and_wait(&s_shop_background_vram_rect, tim + 5);
    gfx_store_image_and_wait(&s_shop_vram_backup_rect, tim);

    menu_gfx_init_contexts(buffers, otags, 0, 0, 0, textured_quads, 0, 0, gradient_quads, textured_gradient_quads,
        flat_lines, 0, 0, 0, 0, 0, tiles, 0, 0, 0, 0, 0, 0, draw_moves, draw_areas, draw_modes);
    last_step = -1;
    formation_init_menu_state();
    g_shop_main_menu_thread_data.selected_index = 0;
    g_shop_fur_menu_thread_data.selected_index = 0;
    g_shop_soldier_hire_menu_thread_data.selected_index = 0;

    menu_screen_text_bind_section(MENU_SCREEN_TEXT_DATA_SHOP_DIALOGUE);
    g_text_section_pointers[MENU_SCREEN_TEXT_SECTION_SHOP_MENU_LABELS] = g_menu_screen_text_shop_menu_labels_data;
    thread_start(THREAD_SCREEN_SLOT_MESSAGE, message_box_thread);
    thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, disabled, 0);
    g_menu_screen_music_slot = music_load_into_free_slot(ot_index);
    music_play_slot(g_menu_screen_music_slot, 0x7F, 0);
    g_shop_background_visible = 1;
    g_formation_unit_banner_enabled = 0;

    while (g_shop_menu_step != SHOP_STEP_EXIT) {
        menu_gfx_present_frame(0, 0);
        menu_input_update();
        menu_screen_update_input_lockout();
        fade_menu_update_in();
        if (g_menu_input_primary_repeat & PSX_PAD_SELECT) {
            help_start_text(DIALOG_POSITION_CENTER);
        }
        if (g_menu_screen_grid_id != HELP_GRID_NONE) {
            menu_screen_update_help_grid(
                g_formation_unit_pointers[g_unit_selected_index]->detail.uses_monster_skillset);
        }
        menu_palette_set_mode(g_menu_input_lock_mode);

        if (g_shop_background_visible != 0) {
            /* 0x14C: the 15-bit texture page at the backdrop's VRAM (768, 0). */
            menu_gfx_enqueue_textured_quad(&s_shop_background_rect, 0, 0, 0, 0, 0x14C, 0, 1);
            gfx_enqueue_tile(&s_shop_backdrop_tile_rect, &g_menu_screen_black_tile_color, 0, 0);
            gfx_enqueue_tile(&s_shop_edge_tile_rect, &g_menu_screen_black_tile_color, 0, g_menu_screen_ot_length - 1);
        }

        /* L1/R1 cycle units on the item and Fur Shop steps (those before the Soldier Office's). */
        if ((g_formation_unit_cycle_mode != FORMATION_UNIT_CYCLE_HIDDEN || g_formation_unit_browse_enabled != 0)
            && g_shop_menu_step < SHOP_STEP_SOLDIER_MENU) {
            disabled = 0;
            if (g_menu_input_lock_mode != 0 || g_menu_screen_grid_id != HELP_GRID_NONE
                || g_formation_unit_cycle_mode == FORMATION_UNIT_CYCLE_DISABLED) {
                disabled = 1;
            }
            buttons = 0;
            if (disabled == 0) {
                buttons = g_menu_input_secondary_repeat;
            }
            if (thread_is_running(THREAD_SCREEN_SLOT_COMPARISON_STATUS) == 0) {
                if (buttons & PSX_PAD_L1) {
                    g_unit_selected_index
                        = g_unit_selected_index == 0 ? g_formation_unit_count - 1 : g_unit_selected_index - 1;
                    buttons &= ~PSX_PAD_R1;
                } else if (buttons & PSX_PAD_R1) {
                    g_unit_selected_index
                        = g_unit_selected_index == g_formation_unit_count - 1 ? 0 : g_unit_selected_index + 1;
                }
            } else {
                buttons = 0;
            }
            menu_draw_pressable_button(
                MENU_PRESSABLE_BUTTON_L1, 12, 12, buttons & PSX_PAD_L1, disabled, SOUND_SFX_PAGE_SWITCH);
            menu_draw_pressable_button(
                MENU_PRESSABLE_BUTTON_R1, 224, 12, buttons & PSX_PAD_R1, disabled, SOUND_SFX_PAGE_SWITCH);
        }

        s_shop_step_handlers[g_shop_menu_step]();
        if (g_shop_menu_step != SHOP_STEP_SOLDIER_RENAME_NAME_ENTRY
            && g_shop_menu_step != SHOP_STEP_SOLDIER_HIRE_NAME_ENTRY
            && g_shop_menu_step != SHOP_STEP_FITTING_ROOM_REMOVE) {
            shop_update_unit_selection();
        }

        /* The event layer goes to OT entry 60 over the confirm prompts, the cost window and the Soldier Office. */
        g_gfx_current_otag_entry = g_menu_gfx_context->otag + 63;
        menu_draw_active_window_frames();
        if (g_shop_menu_step == SHOP_STEP_FUR_BUY_CONFIRM || g_shop_menu_step == SHOP_STEP_FUR_SELL_CONFIRM
            || g_shop_menu_step == SHOP_STEP_FITTING_ROOM_SELL || g_shop_menu_step == SHOP_STEP_BUY_CONFIRM
            || g_shop_menu_step == SHOP_STEP_SELL_CONFIRM || g_shop_fitting_cost_visible != 0
            || shop_type == MENU_SCREEN_CONTEXT_SOLDIER_OFFICE) {
            ot_index = 60;
        } else {
            ot_index = 9;
        }
        menu_input_update_event_state(g_menu_gfx_context->otag + ot_index, menu_screen_filter_buttons(),
            g_menu_screen_draw_buffer_clip_y == 0 ? 240 : 0);

        /* Entering a new step resets the per-step menu state. */
        if (g_shop_menu_step != last_step) {
            g_formation_unit_cycle_mode = FORMATION_UNIT_CYCLE_HIDDEN;
            menu_set_event_speed(0);
            g_help_message_text_id = 0;
            menu_screen_reset_selection_results();
            last_step = g_shop_menu_step;
        }
        menu_screen_play_sound_effect();
    }

    music_unload_scenario_slot(g_menu_screen_music_slot);
    formation_save_records();
    menu_set_event_speed(0);
    menu_screen_reset_context();
    gfx_load_image_and_wait(&s_shop_background_vram_rect, tim);
    heap_free(tim);
}

/* The on_confirm callback of the shop's quantity range: nothing to do. */
void shop_quantity_confirm_noop(void) {
}

/* Shop main menu step: runs the Buy / Sell / Fitting Room menu and, when it
 * closes, moves to the chosen step (rows 0..2; the fitting room also sets its
 * message), or to the exit fade with its message for anything else. */
static void update_shop_menu(void) {
    u8 running;

    if (s_shop_main_menu_running == 0) {
        g_formation_unit_cycle_mode = FORMATION_UNIT_CYCLE_HIDDEN;
        g_menu_list_selected_index = 0;
    }
    running = menu_managed_thread_start_or_poll(THREAD_SCREEN_SLOT_MENU, &g_shop_main_menu_thread_data);
    s_shop_main_menu_running = running;
    if (running == 0) {
        menu_selection_clear_records();
        if (g_menu_screen_selection_results[0] == SHOP_MENU_ROW_BUY) {
            g_shop_menu_step = SHOP_STEP_BUY_LIST;
            g_shop_item_category = menu_selection_set_value(MENU_SCREEN_CURSOR_SHOP_ITEM_TAB, 0);
        } else if (g_menu_screen_selection_results[0] == SHOP_MENU_ROW_SELL) {
            g_shop_menu_step = SHOP_STEP_SELL_LIST;
        } else if (g_menu_screen_selection_results[0] == SHOP_MENU_ROW_FITTING_ROOM) {
            g_shop_menu_step = SHOP_STEP_FITTING_ROOM;
            g_unit_selected_index = 0;
            formation_stage_selected_unit();
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_FITTING_WHO, 0);
        } else {
            g_shop_menu_step = SHOP_STEP_EXIT_FADE;
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_GOODBYE, 0);
        }
    }
    shop_draw_gil();
}

/* Exit step: once a face button dismisses the shopkeeper's goodbye, fade the screen and the
 * music out, then end the shop loop. */
static void update_exit_fade(void) {
    if (s_shop_exit_step_initialized == 0) {
        s_shop_exit_fade_started = 0;
        s_shop_exit_step_initialized = 1;
    }
    if (s_shop_exit_fade_started != 0) {
        if (fade_menu_update_out() == 0) {
            g_shop_menu_step = SHOP_STEP_EXIT;
            s_shop_exit_step_initialized = 0;
        }
    } else if (g_menu_input_newly_pressed & (PSX_PAD_TRIANGLE | PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SQUARE)) {
        fade_menu_start_out();
        music_set_target_volume(0, 0xF0);
        thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, -1, 0);
        s_shop_exit_fade_started = 1;
    }
    shop_draw_gil();
    if (g_menu_screen_context_id == MENU_SCREEN_CONTEXT_SOLDIER_OFFICE) {
        shop_soldier_draw_fee();
        shop_soldier_draw_unit_count();
    }
}

/* Draw the war funds: run the shop's war-funds menu script with shop_adjust_gil installed as
 * value callback 0, then put the previous callback back. */
void shop_draw_gil(void) {
    s32 (*previous_callback)(s32) = g_menu_row_callbacks[0].value;

    g_menu_row_callbacks[0].value = shop_adjust_gil;
    menu_script_run_with_palette_mode(g_shop_war_funds_script, 0, 0);
    g_menu_row_callbacks[0].value = previous_callback;
}

/* Returns the owned-and-equipped count for the selected item. */
s32 shop_buy_get_owned_count(s32 unused_row) {
    s32 result;

    if (g_menu_list_entry_count != 0) {
        result = item_get_total_count(g_item_list_entries[g_menu_list_selected_index] & ITEM_ENTRY_ID_MASK);
    } else {
        result = 0;
    }
    return result;
}

/* Returns the party-equipped count for the selected item. */
s32 shop_buy_get_equipped_count(s32 unused_row) {
    s32 result;

    if (g_menu_list_entry_count != 0) {
        result = item_get_equipped_count(g_item_list_entries[g_menu_list_selected_index] & ITEM_ENTRY_ID_MASK);
    } else {
        result = 0;
    }
    return result;
}

/* Price column of the buy list: the entry's item price, drawn disabled when the entry is
 * flagged unequippable (the Fur Shop's get_poached_price halves it). */
s32 shop_buy_get_price(s32 entry_index) {
    s32 display_value = shop_get_item_price(g_item_list_entries[entry_index]);

    if (g_item_list_entries[entry_index] & ITEM_ENTRY_UNEQUIPPABLE) {
        display_value |= MENU_NUMBER_VALUE_DISABLED;
    }
    return display_value;
}

/* Switch the active item category and restore its saved list cursor. */
void shop_update_item_tabs(s32 input) {
    s16 selected_index;
    s16 scroll_base_index;
    s32 category;
    s32 cursor_slot;
    s16 item;
    s32 description;

    category
        = menu_selection_step_horizontal_with_sound(5, MENU_SCREEN_CURSOR_SHOP_ITEM_TAB, input, SOUND_SFX_PAGE_SWITCH);
    cursor_slot = g_shop_item_category;
    if (cursor_slot != category) {
        if (g_shop_menu_step != SHOP_STEP_BUY_LIST && g_shop_menu_step != SHOP_STEP_FUR_BUY_LIST) {
            cursor_slot += 5;
        }
        menu_selection_set_record(
            cursor_slot, g_menu_list_selected_index, g_menu_scroll_base_index, g_item_list_entries);
        g_shop_item_category = category;
        if (g_shop_menu_step == SHOP_STEP_BUY_LIST || g_shop_menu_step == SHOP_STEP_FUR_BUY_LIST) {
            shop_build_stock_list(-1, g_menu_screen_context_id,
                category != ITEM_MENU_TAB_OTHER ? (category + 1) : ITEM_LIST_FILTER_OTHER, g_item_list_entries,
                ITEM_LIST_MODE_ALL);
            cursor_slot = g_shop_item_category;
        } else {
            equipment_build_item_list(-1, g_shop_item_category + 1,
                category != ITEM_MENU_TAB_OTHER ? category + 1 : ITEM_LIST_FILTER_OTHER, g_item_list_entries,
                ITEM_LIST_MODE_ALL);
            cursor_slot = g_shop_item_category + 5;
        }
        menu_selection_restore_record(cursor_slot, &selected_index, &scroll_base_index, g_item_list_entries);
        menu_scrollable_list_init(
            g_item_list_entries, selected_index, scroll_base_index, g_text_section_pointers[TEXT_SECTION_ITEM_NAMES]);
        menu_window_set_scale_step(10);
    }
    item_list_draw_tabs(1, g_shop_item_category, g_menu_input_lock_mode);
    item = g_item_list_entries[g_menu_list_selected_index];
    if (item != -1) {
        description = (item & ITEM_ENTRY_ID_MASK) + HELP_TEXT_ID_ITEM_BASE;
    } else {
        description = 0;
    }
    g_help_message_text_id = description;
}

/* Shop buy list step: list the shop's items for the current tab; Cross returns to the main menu,
 * Triangle (except on the other-items tab) opens the "who can equip" view of the highlighted
 * item once the message box has closed, and Circle starts buying it.
 */
static void update_buy_list(void) {
    s16 selected_index;
    s16 scroll_base_index;
    s32 input;
    s32 disabled;
    s8 result;

    if (g_shop_buy_list_initialized == 0) {
        if (thread_is_running(THREAD_SCREEN_SLOT_MESSAGE) == 0) {
            thread_start(THREAD_SCREEN_SLOT_MESSAGE, message_box_thread);
        }
        thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_BUY_PROMPT, 0);
        g_shop_buy_list_initialized = 1;
        shop_build_stock_list(-1, g_menu_screen_context_id,
            g_shop_item_category != ITEM_MENU_TAB_OTHER ? g_shop_item_category + 1 : ITEM_LIST_FILTER_OTHER,
            g_item_list_entries, ITEM_LIST_MODE_ALL);
        menu_selection_restore_record(g_shop_item_category, &selected_index, &scroll_base_index, g_item_list_entries);
        menu_scrollable_list_init(
            g_item_list_entries, selected_index, scroll_base_index, g_text_section_pointers[TEXT_SECTION_ITEM_NAMES]);
        g_menu_row_callbacks[0].value = equipment_row_get_equipped_count;
        g_menu_row_callbacks[1].value = equipment_row_get_item_count;
        g_menu_row_callbacks[2].icon = equipment_row_get_type_icon_source;
        g_menu_row_callbacks[3].icon = equipment_row_get_icon_source;
        g_menu_row_callbacks[4].value = shop_buy_get_price;
        g_menu_row_callbacks[5].value = shop_buy_get_equipped_count;
        g_menu_row_callbacks[6].value = shop_buy_get_owned_count;
        s_shop_buy_equip_check_pending = 0;
    }
    menu_set_event_speed(2);
    if (s_shop_buy_equip_check_pending != 0) {
        thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, -1, 0);
        result = thread_is_running(THREAD_SCREEN_SLOT_MESSAGE);
        s_shop_buy_equip_check_pending = result;
        if (result == 0) {
            g_shop_buy_list_initialized = 0;
            menu_selection_set_record(
                g_shop_item_category, g_menu_list_selected_index, g_menu_scroll_base_index, g_item_list_entries);
            g_shop_menu_step = SHOP_STEP_BUY_EQUIP;
        }
        menu_input_clear_state();
    } else {
        input = g_menu_input_primary_repeat;
        if (input & PSX_PAD_CROSS) {
            g_sound_queued_effect_id = SOUND_SFX_CANCEL;
            g_shop_buy_list_initialized = 0;
            g_shop_menu_step = SHOP_STEP_MAIN_MENU;
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_ANYTHING_ELSE, 0);
        } else if ((input & PSX_PAD_TRIANGLE) && g_menu_list_entry_count != 0
            && g_shop_item_category != ITEM_MENU_TAB_OTHER) {
            s_shop_buy_equip_check_pending = 1;
        } else if (g_menu_input_primary_repeat & PSX_PAD_CIRCLE) {
            if (g_menu_list_entry_count == 0) {
                g_sound_queued_effect_id = SOUND_SFX_INVALID;
            } else {
                g_shop_menu_step = SHOP_STEP_BUY_CONFIRM;
                g_shop_quantity_menu_data[1].selected_index = 0;
                g_sound_queued_effect_id = SOUND_SFX_CONFIRM;
            }
        }
    }
    disabled = 0;
    shop_update_item_tabs(g_menu_input_secondary_repeat);
    menu_script_run_with_palette_mode(g_shop_buy_menu_script, g_menu_input_primary_repeat, g_menu_input_lock_mode);
    if (menu_screen_check_busy() != 0 || g_menu_list_entry_count == 0 || g_shop_item_category == ITEM_MENU_TAB_OTHER) {
        disabled = 1;
    }
    menu_draw_pressable_button(MENU_PRESSABLE_BUTTON_SHOP_LIST_TRIANGLE, 186, 76,
        g_menu_input_primary_repeat & PSX_PAD_TRIANGLE, disabled, SOUND_SFX_CONFIRM);
    shop_draw_gil();
}

/*
 * Shop buy step: runs the purchase-quantity prompt for the highlighted item
 * and completes the purchase.
 *
 * On acceptance the gil is deducted (price times quantity), the items are added to
 * the inventory and TEXT_ID_SHOP_THANKS is shown, otherwise TEXT_ID_SHOP_DECLINED. That
 * message, or the prompt's refusal (stack full or not affordable), stays
 * until any face button or d-pad press, which returns to the buy list. The
 * list, the Triangle button and the gil display are drawn every frame.
 */
static void update_buy_confirm(void) {
    s32 result = 1;

    if (g_shop_buy_message_wait != 0) {
        if (g_menu_input_primary_repeat
            & (PSX_PAD_TRIANGLE | PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SQUARE | PSX_PAD_DPAD_MASK)) {
            g_shop_buy_message_wait = 0;
            thread_set_parameters(
                THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_BUY_ANYTHING_ELSE, 0);
            g_menu_screen_prompt_active = 0;
            g_shop_menu_step = SHOP_STEP_BUY_LIST;
        }
    } else {
        result = update_buy_quantity();
    }
    if (result == 0) {
        if (g_menu_screen_selection_results[MENU_SCREEN_SELECTION_PROMPT_RESULT] == 0) {
            shop_adjust_gil(-shop_get_item_price(g_item_list_entries[g_menu_list_selected_index])
                * g_menu_screen_selection_results[MENU_SCREEN_SELECTION_SHOP_QUANTITY]);
            item_adjust_inventory_count(g_item_list_entries[g_menu_list_selected_index],
                g_menu_screen_selection_results[MENU_SCREEN_SELECTION_SHOP_QUANTITY]);
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_THANKS, 0);
            item_list_rebuild_category(g_shop_item_category);
        } else {
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_DECLINED, 0);
        }
    }
    if (result <= 0) {
        g_shop_buy_message_wait = 1;
    }
    shop_update_item_tabs(0);
    menu_script_run_with_palette_mode(g_shop_buy_menu_script, 0, g_menu_input_lock_mode);
    menu_draw_pressable_button(MENU_PRESSABLE_BUTTON_SHOP_LIST_TRIANGLE, 186, 76, 0, 1, SOUND_SFX_CONFIRM);
    shop_draw_gil();
}

/* Runs the shop purchase-quantity menu for the highlighted item.
 *
 * On entry, caps the selectable quantity at min(gil / price, 99 - owned) and
 * returns -2 when the stack is already full or -1 when no unit is
 * affordable. Afterwards it returns the quantity menu thread state, updating
 * the total-price prompt while the confirmation sub-thread is running. */
static s32 update_buy_quantity(void) {
    s32 owned;
    s32 count;
    s32 limit;

    if (g_shop_quantity_menu_running == 0) {
        g_shop_buy_total_shown = 0;
        g_menu_screen_prompt_active = 1;
        g_shop_buy_item = g_item_list_entries[g_menu_list_selected_index];
        owned = item_get_total_count(g_shop_buy_item);
        if (owned >= ITEM_QUANTITY_MAX) {
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_BUY_HOLDING_MAX, 0);
            return SHOP_QUANTITY_HOLDING_MAX;
        }
        count = shop_adjust_gil(0);
        g_shop_buy_unit_price = shop_get_item_price(g_shop_buy_item);
        count /= g_shop_buy_unit_price;
        limit = ITEM_QUANTITY_MAX - owned;
        if (limit < count) {
            count = limit;
        }
        if (count == 0) {
            thread_set_parameters(
                THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_BUY_SHORT_OF_GIL, 0);
            return SHOP_QUANTITY_CANNOT_AFFORD;
        }
        thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_BUY_HOW_MANY, 0);
        g_shop_quantity_range.bounds.max = count;
        g_shop_buy_total_shown = 0;
        g_sound_suppressed = 1;
    }
    g_shop_quantity_menu_running
        = menu_managed_thread_start_or_poll(MENU_SCREEN_THREAD_SLOT_UPPER_MENU, g_shop_quantity_menu_data);
    if (thread_is_running(MENU_SCREEN_THREAD_SLOT_UPPER_MENU_CHILD) != 0 && g_shop_buy_total_shown == 0) {
        g_text_substitution_values[0]
            = g_menu_screen_selection_results[MENU_SCREEN_SELECTION_SHOP_QUANTITY] * g_shop_buy_unit_price;
        thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_BUY_PRICE, 0);
        g_shop_buy_total_shown = 1;
        g_sound_queued_effect_id = SOUND_SFX_CONFIRM;
    }
    if (thread_is_running(MENU_SCREEN_THREAD_SLOT_UPPER_MENU_CHILD) == 0 && g_shop_buy_total_shown != 0) {
        g_shop_buy_total_shown = 0;
        thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_BUY_HOW_MANY, 0);
    }
    if (g_shop_quantity_menu_running == 0) {
        if (g_menu_screen_selection_results[MENU_SCREEN_SELECTION_PROMPT_RESULT] == 0) {
            g_sound_queued_effect_id = SOUND_SFX_SHOP_TRANSACTION;
        }
        if (g_menu_screen_selection_results[MENU_SCREEN_SELECTION_PROMPT_RESULT] == 1) {
            g_sound_queued_effect_id = SOUND_SFX_CONFIRM;
        }
        g_sound_suppressed = 0;
    }
    return g_shop_quantity_menu_running;
}

/* Unit grid marker for the candidate item: the Equip label when the unit already wears it or
 * cannot equip it, none (-1) when it can. */
static s32 get_equip_marker(s32 unit_index) {
    formation_unit_t* unit = g_formation_unit_pointers[unit_index];
    s32 i;

    for (i = 0; i < MENU_EQUIPMENT_SLOT_COUNT; i++) {
        if (unit->detail.equipment[i] == g_shop_buy_equip_item) {
            return MENU_UNIT_READOUT_EQUIP_LABEL;
        }
    }
    if (equipment_check_item_compatibility(unit_index, g_shop_buy_equip_item) != 1) {
        return MENU_UNIT_READOUT_EQUIP_LABEL;
    }
    return -1;
}

/* Menu callback: sprite brightness for a unit on the shop's "who can equip"
 * view: 0x80 when the unit can equip the candidate item, 0x40 when not. */
static s32 get_equip_brightness(s32 unit_index) {
    return equipment_check_item_compatibility(unit_index, g_shop_buy_equip_item) == 1 ? 0x80 : 0x40;
}

/*
 * Run one frame of the shop's "who can equip" unit browser for the item
 * under the list cursor.
 *
 * Moving onto a unit that can equip the item stages it in the temporary
 * formation preview record and shows the stat preview; slots
 * already holding the item are flagged in g_formation_selected_unit_stat_detail.state.equipment. Cancel returns to the
 * buy list.
 */
void shop_buy_update_unit_preview(void) {
    s32 unused[16]; /* unreferenced; measured: keeps the target's stack frame */
    s32 input;
    u8 equipped;
    s32 i;
    s32 slot;
    s32 text_id;

    input = g_menu_input_secondary_repeat;
    if (g_shop_buy_equip_initialized == 0) {
        menu_set_event_speed(0);
        g_formation_unit_browse_enabled = 0;
        g_shop_background_visible = 0;
        g_shop_buy_equip_item = g_item_list_entries[g_menu_list_selected_index];
        formation_grid_init(0);
        g_shop_buy_equip_preview_visible = 0;
        g_shop_buy_equip_initialized = 1;
    }
    g_shop_buy_equip_saved_browse = g_formation_unit_browse_enabled;
    unit_grid_update(0, g_formation_unit_browse_enabled == 0, 1, input, g_menu_input_lock_mode, get_equip_marker,
        get_equip_brightness);
    if (g_shop_buy_equip_saved_browse == 0) {
        if (g_formation_unit_browse_enabled != 0) {
            g_shop_buy_equip_last_unit = -1;
            return;
        }
    } else if (g_formation_unit_browse_enabled == 0) {
        g_unit_panel_status_display_thread_params.redraw_request = 1;
    }
    if (g_formation_unit_banner_enabled != 0 && g_formation_unit_browse_enabled == 0) {
        text_id = HELP_GRID_BANNER_TOP;
        if (g_formation_unit_banner_at_bottom != 0) {
            text_id = HELP_GRID_BANNER_BOTTOM;
        }
        g_help_message_text_id = text_id;
    } else {
        g_help_message_text_id = 0;
    }
    if (g_formation_unit_browse_enabled != 0) {
        if (g_unit_selected_index != g_shop_buy_equip_last_unit) {
            formation_stage_selected_unit();
            /* The counter is set before the flag and the latch, as the original orders the stores. */
            i = 0;
            equipped = 0;
            g_shop_buy_equip_last_unit = g_unit_selected_index;
            /* Highlight the slots that already hold the candidate. */
            for (; i < MENU_EQUIPMENT_SLOT_COUNT; i++) {
                if (g_formation_unit_pointers[g_unit_selected_index]->detail.equipment[i] == g_shop_buy_equip_item) {
                    equipped = 1;
                    g_formation_selected_unit_stat_detail.state.equipment[i] |= FORMATION_HIGHLIGHT;
                }
            }
            if (equipped != 0
                || equipment_check_item_compatibility(g_unit_selected_index, g_shop_buy_equip_item) != 1) {
                g_shop_buy_equip_preview_visible = 0;
            } else {
                slot = formation_item_select_slot(FORMATION_PREVIEW_UNIT_INDEX, g_shop_buy_equip_item);
                equipment_set_slot_item(FORMATION_PREVIEW_UNIT_INDEX, slot, g_shop_buy_equip_item);
                bcopy(g_formation_unit_pointers[FORMATION_PREVIEW_UNIT_INDEX]->detail.equipment,
                    g_item_preview_stat_detail.state.equipment, sizeof(g_item_preview_stat_detail.state.equipment));
                equipment_calculate_loadout_delta(&g_item_preview_stat_detail, &g_unit_panel_selected_unit_stat_summary,
                    g_formation_unit_pointers[g_unit_selected_index]->detail.equipment,
                    g_formation_unit_pointers[FORMATION_PREVIEW_UNIT_INDEX]->detail.equipment);
                g_item_preview_stat_detail.state.two_hands = equipment_is_two_handing_weapon(
                    g_item_preview_stat_detail.state.equipment, ability_has_two_hands(g_unit_selected_index));
                g_shop_buy_equip_preview_visible = 1;
                g_item_preview_stat_detail.state.equipment[slot] = g_shop_buy_equip_item | FORMATION_HIGHLIGHT;
            }
        }
    } else {
        g_shop_buy_equip_preview_visible = 0;
        if (g_shop_buy_equip_saved_browse == 0 && (input & PSX_PAD_CROSS)) {
            g_sound_queued_effect_id = SOUND_SFX_CANCEL;
            g_formation_unit_banner_enabled = 0;
            g_shop_menu_step = SHOP_STEP_BUY_LIST;
            menu_set_event_speed(2);
            g_shop_background_visible = 1;
            g_shop_buy_equip_initialized = 0;
        }
    }
    unit_panel_toggle_preview_stats_thread(g_shop_buy_equip_preview_visible);
    formation_toggle_preview_equipment_panel(g_shop_buy_equip_preview_visible);
}

/* Menu callback: half price of the highlighted item, or 0 for an empty list.
 * The row argument is not read. */
s32 shop_sell_get_price(s32 unused_row) {
    s32 result;

    if (g_menu_list_entry_count == 0) {
        result = 0;
    } else {
        result = shop_get_item_half_price(g_item_list_entries[g_menu_list_selected_index]);
    }
    return result;
}

/* Shop sell list step: on first entry prompts TEXT_ID_SHOP_SELL_NOTHING (TEXT_ID_SHOP_SELL_PROMPT when the
 * player already holds items), rebuilds the item list and installs the seven
 * column callbacks, then handles Cross (back to the main menu) and Circle
 * (sell the highlighted item).
 */
void shop_sell_update_list(void) {
    if (g_shop_sell_list_initialized == 0) {
        thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX,
            formation_has_items(0) != 0 ? TEXT_ID_SHOP_SELL_PROMPT : TEXT_ID_SHOP_SELL_NOTHING, 0);
        g_shop_item_category = menu_selection_set_value(MENU_SCREEN_CURSOR_SHOP_ITEM_TAB, 0);
        equipment_build_item_list(-1, g_shop_item_category + 1,
            g_shop_item_category != ITEM_MENU_TAB_OTHER ? g_shop_item_category + 1 : ITEM_LIST_FILTER_OTHER,
            g_item_list_entries, ITEM_LIST_MODE_ALL);
        menu_scrollable_list_init_core(
            g_item_list_entries, g_menu_list_selected_index, g_text_section_pointers[TEXT_SECTION_ITEM_NAMES]);
        g_menu_row_callbacks[0].value = equipment_row_get_equipped_count;
        g_menu_row_callbacks[1].value = equipment_row_get_item_count;
        g_menu_row_callbacks[2].icon = equipment_row_get_type_icon_source;
        g_menu_row_callbacks[3].icon = equipment_row_get_icon_source;
        g_menu_row_callbacks[4].value = shop_sell_get_price;
        g_menu_row_callbacks[5].value = equipment_row_get_equipped_count;
        g_menu_row_callbacks[6].value = equipment_row_get_item_count;
        g_shop_sell_list_initialized = 1;
    }
    menu_set_event_speed(2);
    if (g_menu_input_primary_repeat & PSX_PAD_CROSS) {
        g_shop_sell_list_initialized = 0;
        g_sound_queued_effect_id = SOUND_SFX_CANCEL;
        thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_ANYTHING_ELSE, 0);
        g_shop_menu_step = SHOP_STEP_MAIN_MENU;
    } else if (g_menu_input_primary_repeat & PSX_PAD_CIRCLE) {
        if (g_menu_list_entry_count == 0) {
            g_sound_queued_effect_id = SOUND_SFX_INVALID;
        } else {
            g_sound_queued_effect_id = SOUND_SFX_CONFIRM;
            g_shop_quantity_menu_data[1].selected_index = 0;
            g_shop_menu_step = SHOP_STEP_SELL_CONFIRM;
        }
    }
    shop_update_item_tabs(g_menu_input_secondary_repeat);
    menu_script_run_with_palette_mode(
        g_shop_sell_list_menu_script, g_menu_input_primary_repeat, g_menu_input_lock_mode);
    shop_draw_gil();
}

/* Item sell confirmation step: on acceptance pays half price times the quantity, removes the
 * items, says TEXT_ID_SHOP_THANKS and rebuilds the list, otherwise says TEXT_ID_SHOP_DECLINED. */
void shop_sell_update_confirm(void) {
    s32 result = 1;

    if (g_shop_sell_message_wait != 0) {
        if (g_menu_input_primary_repeat
            & (PSX_PAD_TRIANGLE | PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SQUARE | PSX_PAD_DPAD_MASK)) {
            g_shop_sell_message_wait = 0;
            thread_set_parameters(
                THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SELL_ANYTHING_ELSE, 0);
            g_shop_menu_step = SHOP_STEP_SELL_LIST;
            g_menu_screen_prompt_active = 0;
        }
    } else {
        result = update_sell_quantity();
    }
    if (result == 0) {
        if (g_menu_screen_selection_results[MENU_SCREEN_SELECTION_PROMPT_RESULT] == 0) {
            shop_adjust_gil(shop_get_item_half_price(g_item_list_entries[g_menu_list_selected_index])
                * g_menu_screen_selection_results[MENU_SCREEN_SELECTION_SHOP_QUANTITY]);
            item_adjust_inventory_count(g_item_list_entries[g_menu_list_selected_index],
                -g_menu_screen_selection_results[MENU_SCREEN_SELECTION_SHOP_QUANTITY]);
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_THANKS, 0);
            item_list_rebuild_category(g_shop_item_category);
            equipment_build_item_list(0, g_shop_item_category + 1,
                g_shop_item_category != ITEM_MENU_TAB_OTHER ? g_shop_item_category + 1 : ITEM_LIST_FILTER_OTHER,
                g_item_list_entries, ITEM_LIST_MODE_ALL);
            menu_scrollable_list_open(g_item_list_entries, g_menu_list_selected_index,
                g_text_section_pointers[TEXT_SECTION_ITEM_NAMES], (menu_instruction_t*)g_shop_sell_list_menu_script);
            menu_window_set_scale_step(10);
        } else {
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_DECLINED, 0);
        }
    }
    if (result <= 0) {
        g_shop_sell_message_wait = 1;
    }
    shop_update_item_tabs(0);
    menu_script_run_with_palette_mode(g_shop_sell_list_menu_script, 0, thread_is_running(THREAD_SCREEN_SLOT_TEXT));
    shop_draw_gil();
}

/* Shop: the quantity prompt of a sale, capped by the inventory count.
 *
 * The first call returns -1 with message TEXT_ID_SHOP_SELL_ALL_EQUIPPED when none of the highlighted
 * item is in the inventory. Otherwise it returns the quantity menu's thread
 * state, showing the total (half price times quantity, message TEXT_ID_SHOP_SELL_OFFER) while
 * the confirmation child runs and the plain prompt (TEXT_ID_SHOP_SELL_HOW_MANY) otherwise. The
 * final frame queues the transaction sound for an accepted sale and the confirm sound
 * for a declined one. */
static s32 update_sell_quantity(void) {
    s32 count;

    if (g_shop_sell_menu_running == 0) {
        g_shop_sell_confirm_shown = 0;
        g_shop_sell_item = g_item_list_entries[g_menu_list_selected_index];
        g_menu_screen_prompt_active = 1;
        count = item_adjust_inventory_count(g_shop_sell_item, 0);
        if (count == 0) {
            thread_set_parameters(
                THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SELL_ALL_EQUIPPED, 0);
            return -1;
        }
        thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SELL_HOW_MANY, 0);
        g_shop_quantity_range.bounds.max = count;
        g_shop_sell_confirm_shown = 0;
        g_sound_suppressed = 1;
    }
    g_shop_sell_menu_running
        = menu_managed_thread_start_or_poll(MENU_SCREEN_THREAD_SLOT_UPPER_MENU, g_shop_quantity_menu_data);
    if (thread_is_running(MENU_SCREEN_THREAD_SLOT_UPPER_MENU_CHILD) != 0 && g_shop_sell_confirm_shown == 0) {
        g_text_substitution_values[0] = shop_get_item_half_price(g_shop_sell_item)
            * g_menu_screen_selection_results[MENU_SCREEN_SELECTION_SHOP_QUANTITY];
        thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SELL_OFFER, 0);
        g_shop_sell_confirm_shown = 1;
        g_sound_queued_effect_id = SOUND_SFX_CONFIRM;
    }
    if (thread_is_running(MENU_SCREEN_THREAD_SLOT_UPPER_MENU_CHILD) == 0 && g_shop_sell_confirm_shown != 0) {
        g_shop_sell_confirm_shown = 0;
        thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SELL_HOW_MANY, 0);
    }
    if (g_shop_sell_menu_running == 0) {
        if (g_menu_screen_selection_results[MENU_SCREEN_SELECTION_PROMPT_RESULT] == 0) {
            g_sound_queued_effect_id = SOUND_SFX_SHOP_TRANSACTION;
        }
        if (g_menu_screen_selection_results[MENU_SCREEN_SELECTION_PROMPT_RESULT] == 1) {
            g_sound_queued_effect_id = SOUND_SFX_CONFIRM;
        }
        g_sound_suppressed = 0;
    }
    return g_shop_sell_menu_running;
}
