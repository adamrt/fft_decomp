/* The Soldier Office previews recruits, collects hire fees and renames existing party members. */

#include "fft/game/battle_unit.h"
#include "fft/game/character_identity.h"
#include "fft/game/party.h"
#include "fft/game/party_unit.h"
#include "fft/menu/help.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_list.h"
#include "fft/menu/menu_screen.h"
#include "fft/menu/menu_script.h"
#include "fft/party/formation.h"
#include "fft/party/name_entry.h"
#include "fft/party/shop.h"
#include "fft/party/unit_grid.h"
#include "fft/party/unit_list.h"
#include "fft/party/unit_panel.h"
#include "fft/sys/sound.h"
#include "fft/sys/thread.h"
#include "fft/text/message.h"
#include "fft/text/text.h"
#include "psx/pad.h"
#include "psx/types.h"

/* Rows of the Soldier Office's menu. The two hire rows are the unit types formation_unit_generate
 * takes. */
typedef enum shop_soldier_menu_row {
    SHOP_SOLDIER_MENU_ROW_HIRE_MALE = 0,
    SHOP_SOLDIER_MENU_ROW_HIRE_FEMALE = 1,
    SHOP_SOLDIER_MENU_ROW_RENAME = 2,
    SHOP_SOLDIER_MENU_ROW_LEAVE = 3
} shop_soldier_menu_row_e;

/* Rows of the prompt under a recruit's status. */
typedef enum shop_soldier_hire_row {
    SHOP_SOLDIER_HIRE_ROW_HIRE = 0,
    SHOP_SOLDIER_HIRE_ROW_CANCEL = 1, /* the recruit leaves the roster */
    SHOP_SOLDIER_HIRE_ROW_REVIEW = 2  /* back to the recruit's status */
} shop_soldier_hire_row_e;

/* Rows of the fee prompt after the recruit's name entry. */
typedef enum shop_soldier_fee_row {
    SHOP_SOLDIER_FEE_ROW_PAY = 0,
    SHOP_SOLDIER_FEE_ROW_CANCEL = 1, /* the recruit leaves the roster */
    SHOP_SOLDIER_FEE_ROW_RENAME = 2  /* back to the name entry */
} shop_soldier_fee_row_e;

/* The Soldier Office's party count and limit display stream, through its end opcode. */
typedef struct unit_count_script {
    menu_draw_state_command_t priority;                 /* 0x00 */
    menu_texture_page_command_t texture_page;           /* 0x04 */
    menu_fixed_clut_command_t clut;                     /* 0x09 */
    menu_sprite_command_t sprites[2];                   /* 0x0e */
    menu_draw_number_command_t unit_count;              /* 0x20 */
    menu_draw_number_command_t unit_limit;              /* 0x2a; direct value 16 */
    menu_texture_page_command_t separator_texture_page; /* 0x34 */
    menu_sprite_command_t separator;                    /* 0x39 */
    u8 end;                                             /* 0x42; MENU_SCREEN_SCRIPT_END */
} unit_count_script_t;
typedef char unit_count_script_size_must_be_67[(sizeof(unit_count_script_t) == 67) ? 1 : -1];

extern u8 g_shop_soldier_hire_menu_initialized;
extern u8 g_shop_soldier_hire_unread_flag_1; /* cleared when the Soldier Office hire menu opens; never read */

extern u8 g_shop_soldier_hire_unread_flag_2; /* as g_shop_soldier_hire_unread_flag_1 */

extern menu_entry_t g_shop_soldier_hire_confirm_menu;
extern u8 g_shop_soldier_hire_confirm_message_wait;
extern menu_entry_t g_shop_soldier_hire_fee_confirm_menu;
extern u8 g_shop_soldier_hire_fee_message_wait;
extern u8 g_shop_soldier_hire_name_entry_initialized;
extern u8 g_shop_soldier_hire_result_shown;
extern u8 g_shop_soldier_hire_preview_initialized;
extern u8 g_shop_soldier_rename_prompt_initialized;
extern u8 g_shop_soldier_rename_name_entry_initialized;
extern u8 g_shop_soldier_rename_error_shown;
static const u8* s_office_entered_name;
static u32 s_office_fee;
extern unit_count_script_t g_shop_soldier_unit_count_script;
extern u8 g_shop_soldier_unit_count;

extern u8 g_shop_soldier_fee_script[34];

/* Soldier Office main step: runs the hire menu. Rows 0-1 generate a recruit of the chosen
 * kind, whose fee is 1000 gil plus its starting equipment's price (when the party cannot pay,
 * the recruit is removed again); row 2 renames a monster; row 3 or a cancel leaves, after
 * cashing out inventory beyond 99 of an item. */
void shop_soldier_update_menu(void) {
    battle_unit_t unit;
    s32 i;
    s32 result;
    s32 slot;

    if (!g_shop_soldier_hire_menu_initialized) {
        g_shop_soldier_hire_confirm_menu.selected_index = 0;
        g_shop_soldier_hire_fee_confirm_menu.selected_index = 0;
        g_shop_soldier_hire_result_shown = 0;
        g_shop_soldier_hire_menu_initialized = 1;
        g_unit_panel_status_display_thread_params.position.y = 0;
        g_shop_soldier_hire_unread_flag_1 = 0;
        g_shop_soldier_hire_unread_flag_2 = 0;
        g_formation_unit_banner_enabled = 0;
        g_shop_soldier_unit_count = 0;
        for (i = 0; i < PARTY_ROSTER_SLOT_COUNT; i++) {
            result = battle_unit_init_from_party_slot(&unit, i, 1);
            if (result == 0 && unit.formation_index < PARTY_GUEST_SLOT_FIRST) {
                g_shop_soldier_unit_count++;
            }
        }
    }
    if (g_shop_soldier_hire_result_shown) {
        if (g_menu_input_primary_repeat & (PSX_PAD_TRIANGLE | PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SQUARE)) {
            g_shop_menu_step = SHOP_STEP_SOLDIER_REOPEN;
        }
    } else {
        i = menu_managed_thread_start_or_poll(
            MENU_SCREEN_THREAD_SLOT_UPPER_MENU, &g_shop_soldier_hire_menu_thread_data);
        if (i == 0) {
            if (g_menu_screen_selection_results[0] == SHOP_SOLDIER_MENU_ROW_LEAVE
                || g_menu_screen_selection_results[0] == -1) {
                g_shop_soldier_hire_menu_initialized = 0;
                g_shop_menu_step = SHOP_STEP_EXIT_FADE;
                thread_set_parameters(
                    THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SOLDIER_GOODBYE, 0);
                shop_cash_out_excess_items();
            } else if (g_menu_screen_selection_results[0] == SHOP_SOLDIER_MENU_ROW_RENAME) {
                g_formation_unit_count
                    = formation_build_record_list(0, g_formation_unit_pointers, FORMATION_RECORD_LIST_MONSTERS);
                if (g_formation_unit_count != 0) {
                    g_shop_menu_step = SHOP_STEP_SOLDIER_RENAME_SELECT_UNIT;
                    i = TEXT_ID_SHOP_SOLDIER_RENAME_WHICH;
                } else {
                    i = TEXT_ID_SHOP_SOLDIER_NO_MONSTERS;
                    g_shop_soldier_hire_result_shown = 1;
                }
                thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, i, 0);
            } else {
                slot = formation_unit_generate(g_menu_screen_selection_results[0]);
                if (slot >= 0) {
                    s_office_fee = 1000;
                    /* `i` is still 0, the menu thread's result. */
                    for (; i < MENU_EQUIPMENT_SLOT_COUNT; i++) {
                        s_office_fee += shop_get_item_price(g_formation_unit_pointers[slot]->detail.equipment[i]);
                    }
                    if (shop_adjust_gil(0) < s_office_fee) {
                        thread_set_parameters(
                            THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SOLDIER_SHORT_OF_GIL, 0);
                        party_unit_remove(g_formation_unit_pointers[slot]->identity.roster_slot);
                        g_shop_soldier_hire_result_shown = 1;
                    } else {
                        g_unit_selected_index = slot;
                        formation_stage_selected_unit();
                        g_formation_unit_banner_at_bottom = 0;
                        g_formation_unit_banner_at_bottom_latch = 0;
                        thread_set_parameters(
                            THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SOLDIER_HOW_ABOUT, 0);
                        g_shop_menu_step = SHOP_STEP_SOLDIER_HIRE_PREVIEW;
                    }
                } else {
                    thread_set_parameters(
                        THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SOLDIER_NO_SPACE, 0);
                    g_shop_soldier_hire_result_shown = 1;
                }
            }
        }
    }
    shop_draw_gil();
    shop_soldier_draw_fee();
    shop_soldier_draw_unit_count();
}

/*
 * Soldier office step that shows the generated recruit.
 *
 * Any face button dismisses the message box; once it has closed, unit
 * browsing and the status banner are turned on for the preview. A further
 * face button closes the panels and moves on to the hire confirmation
 * (message TEXT_ID_SHOP_SOLDIER_ADD_TO_PARTY).
 */
void shop_soldier_hire_update_preview(void) {
    if (!g_shop_soldier_hire_preview_initialized) {
        if (g_menu_input_primary_repeat & (PSX_PAD_TRIANGLE | PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SQUARE)) {
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, -1, 0);
        }
        if (!thread_is_running(THREAD_SCREEN_SLOT_MESSAGE)) {
            g_formation_unit_browse_enabled = 1;
            g_formation_unit_banner_enabled = 1;
            g_formation_unit_banner_at_bottom = 0;
            g_unit_panel_status_display_thread_params.position.y = 0;
            g_help_message_text_id = HELP_GRID_RECRUIT_PREVIEW;
            g_shop_soldier_hire_preview_initialized = 1;
        }
        shop_draw_gil();
        shop_soldier_draw_fee();
        shop_soldier_draw_unit_count();
    } else if (g_menu_input_primary_repeat & (PSX_PAD_TRIANGLE | PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SQUARE)) {
        g_shop_menu_step = SHOP_STEP_SOLDIER_HIRE_CONFIRM;
        g_formation_unit_browse_enabled = 0;
        g_formation_unit_banner_enabled = 0;
        unit_panel_toggle_numbers_thread(0);
        menu_thread_request_stop(THREAD_SCREEN_SLOT_CHARACTER_STATUS);
        thread_start(THREAD_SCREEN_SLOT_MESSAGE, message_box_thread);
        thread_set_parameters(
            THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SOLDIER_ADD_TO_PARTY, 0);
        g_sound_queued_effect_id = SOUND_SFX_CONFIRM;
        g_shop_soldier_hire_preview_initialized = 0;
    }
}

/*
 * Soldier office: confirm hiring the previewed recruit.
 *
 * Selection 1 or -1 declines and removes the recruit from the roster;
 * selection 2 returns to the preview. Any other result shows a message and
 * waits for its thread before going on to the name entry.
 */
void shop_soldier_hire_update_confirm(void) {
    s16 selection;

    if (g_shop_soldier_hire_confirm_message_wait) {
        if (g_menu_input_primary_repeat & (PSX_PAD_TRIANGLE | PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SQUARE)) {
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, -1, 0);
        }
        if (!thread_is_running(THREAD_SCREEN_SLOT_MESSAGE)) {
            g_shop_soldier_hire_confirm_message_wait = 0;
            g_shop_menu_step = SHOP_STEP_SOLDIER_HIRE_NAME_ENTRY;
        }
    } else if (menu_managed_thread_start_or_poll(MENU_SCREEN_THREAD_SLOT_UPPER_MENU, &g_shop_soldier_hire_confirm_menu)
        == 0) {
        selection = g_menu_screen_selection_results[2];
        if (selection == SHOP_SOLDIER_HIRE_ROW_CANCEL || selection == -1) {
            thread_set_parameters(
                THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SOLDIER_HIRE_SOMEONE_ELSE, 0);
            g_shop_soldier_hire_menu_initialized = 0;
            party_unit_remove(g_formation_unit_pointers[g_unit_selected_index]->identity.roster_slot);
            g_shop_menu_step = SHOP_STEP_SOLDIER_MENU;
        } else if (selection == SHOP_SOLDIER_HIRE_ROW_REVIEW) {
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, -1, 0);
            g_shop_menu_step = SHOP_STEP_SOLDIER_HIRE_PREVIEW;
        } else {
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SOLDIER_NAME, 0);
            g_shop_soldier_hire_confirm_message_wait = 1;
        }
    }
    shop_draw_gil();
    shop_soldier_draw_fee();
    shop_soldier_draw_unit_count();
}

/* Soldier office: the name entry keyboard for the recruit, then the fee prompt. */
void shop_soldier_hire_update_name(void) {
    if (!g_shop_soldier_hire_name_entry_initialized) {
        g_formation_unit_banner_enabled = 0;
        unit_panel_toggle_banner_thread(0);
        g_shop_soldier_hire_name_entry_initialized = 1;
    }
    s_office_entered_name = name_entry_update(g_formation_unit_pointers[g_unit_selected_index]->name, 0);
    if (s_office_entered_name) {
        g_shop_soldier_hire_name_entry_initialized = 0;
        g_text_substitution_values[0] = s_office_fee;
        thread_start(THREAD_SCREEN_SLOT_MESSAGE, message_box_thread);
        thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SOLDIER_FEE, 0);
        g_shop_menu_step = SHOP_STEP_SOLDIER_HIRE_FEE_CONFIRM;
    }
}

/*
 * Soldier office: confirm the hiring fee.
 *
 * Choice 0 pays the fee and stores the recruit's name; 1 or -1 removes the
 * recruit from the roster. Other choices return to the name entry.
 */
void shop_soldier_hire_update_fee(void) {
    s16 choice;

    g_help_message_text_id = 0;
    if (g_shop_soldier_hire_fee_message_wait) {
        if (g_menu_input_primary_repeat & (PSX_PAD_TRIANGLE | PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SQUARE)) {
            g_shop_menu_step = SHOP_STEP_SOLDIER_REOPEN;
            g_shop_soldier_hire_fee_message_wait = 0;
        }
    } else if (menu_managed_thread_start_or_poll(
                   MENU_SCREEN_THREAD_SLOT_UPPER_MENU, &g_shop_soldier_hire_fee_confirm_menu)
        == 0) {
        choice = g_menu_screen_selection_results[MENU_SCREEN_SELECTION_PROMPT_RESULT];
        if (choice == SHOP_SOLDIER_FEE_ROW_PAY) {
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SOLDIER_DEAL, 0);
            shop_adjust_gil(-s_office_fee);
            formation_unit_set_name(g_unit_selected_index, s_office_entered_name);
            g_shop_soldier_hire_fee_message_wait = 1;
        } else if (choice == SHOP_SOLDIER_FEE_ROW_CANCEL || choice == -1) {
            thread_set_parameters(
                THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SOLDIER_HIRE_SOMEONE_ELSE, 0);
            g_shop_menu_step = SHOP_STEP_SOLDIER_MENU;
            party_unit_remove(g_formation_unit_pointers[g_unit_selected_index]->identity.roster_slot);
            g_shop_soldier_hire_menu_initialized = 0;
        } else {
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, -1, 0);
            g_shop_soldier_hire_fee_confirm_menu.selected_index = 0;
            g_shop_menu_step = SHOP_STEP_SOLDIER_HIRE_NAME_ENTRY;
        }
    }
    shop_draw_gil();
    shop_soldier_draw_fee();
    shop_soldier_draw_unit_count();
}

/* Return to the soldier office menu with message TEXT_ID_SHOP_SOLDIER_ANYTHING_ELSE, redrawing the gil,
 * fee and roster-count displays for this frame. */
void shop_soldier_reopen_menu(void) {
    thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SOLDIER_ANYTHING_ELSE, 0);
    g_shop_menu_step = SHOP_STEP_SOLDIER_MENU;
    g_shop_soldier_hire_menu_initialized = 0;
    shop_draw_gil();
    shop_soldier_draw_fee();
    shop_soldier_draw_unit_count();
}

/* Menu callback: no marker (-1) for any unit. */
static s32 get_rename_unit_marker(s32 unused_unit_index) {
    return -1;
}

/*
 * Soldier Office rename step: waits for a face button to dismiss the
 * message, then shows the monster grid. Circle opens the name entry for the
 * selected unit, except that Reis in dragon form refuses (message TEXT_ID_SHOP_SOLDIER_RENAME_REIS, in
 * a box placed away from the unit banner); Cross returns to the Soldier
 * Office menu.
 */
void shop_soldier_rename_update_unit(void) {
    s32 mode;
    s32 input;
    s32 text_id;

    if (!g_shop_soldier_rename_prompt_initialized) {
        if (!(g_menu_input_primary_repeat & (PSX_PAD_TRIANGLE | PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SQUARE))) {
            shop_draw_gil();
            shop_soldier_draw_fee();
            shop_soldier_draw_unit_count();
            return;
        }
        thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, -1, 0);
        g_shop_soldier_rename_error_shown = 0;
        g_shop_soldier_rename_prompt_initialized = 1;
        formation_grid_init(0);
        g_shop_background_visible = 0;
    }
    if (g_formation_unit_banner_enabled) {
        text_id = HELP_GRID_BANNER_TOP;
        if (g_formation_unit_banner_at_bottom) {
            text_id = HELP_GRID_BANNER_BOTTOM;
        }
        g_help_message_text_id = text_id;
    } else {
        g_help_message_text_id = 0;
    }
    unit_grid_update(1, 1, 0, g_menu_input_secondary_repeat, g_menu_input_lock_mode, get_rename_unit_marker, 0);
    if (g_shop_soldier_rename_error_shown) {
        g_help_message_text_id = -1;
        if (g_menu_input_primary_repeat & (PSX_PAD_TRIANGLE | PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SQUARE)) {
            g_shop_soldier_rename_error_shown = 0;
            thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, -1, 0);
        }
    }
    if (!thread_is_running(THREAD_SCREEN_SLOT_MESSAGE) && unit_grid_check_scroll() == 0) {
        input = g_menu_input_primary_repeat;
        if (input & PSX_PAD_CIRCLE) {
            if (g_formation_unit_pointers[g_unit_selected_index]->sprite_set == CHARACTER_IDENTITY_REIS_DRAGON) {
                if (g_formation_unit_banner_at_bottom) {
                    mode = DIALOG_POSITION_TOP;
                } else {
                    mode = DIALOG_POSITION_BOTTOM;
                }
                thread_start(THREAD_SCREEN_SLOT_MESSAGE, message_box_thread);
                thread_set_parameters(THREAD_SCREEN_SLOT_MESSAGE,
                    DIALOG_BOX_TYPE_PORTRAIT | DIALOG_OPTIONS_NO_TAIL | mode, TEXT_ID_SHOP_SOLDIER_RENAME_REIS, 0);
                g_sound_queued_effect_id = SOUND_SFX_INVALID;
                g_shop_soldier_rename_error_shown = 1;
            } else {
                g_shop_menu_step = SHOP_STEP_SOLDIER_RENAME_NAME_ENTRY;
                g_sound_queued_effect_id = SOUND_SFX_CONFIRM;
                g_formation_unit_banner_enabled = 0;
                g_shop_soldier_rename_prompt_initialized = 0;
            }
        } else if (input & PSX_PAD_CROSS) {
            g_shop_background_visible = 1;
            g_shop_soldier_rename_prompt_initialized = 0;
            g_formation_unit_banner_enabled = 0;
            thread_start(THREAD_SCREEN_SLOT_MESSAGE, message_box_thread);
            thread_set_parameters(
                THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SOLDIER_ANYTHING_ELSE, 0);
            g_sound_queued_effect_id = SOUND_SFX_CANCEL;
            g_shop_menu_step = SHOP_STEP_SOLDIER_REOPEN;
        }
    }
}

/* Soldier office: the name entry keyboard of the Rename service; sibling of
 * shop_soldier_hire_update_name, which goes on to the fee prompt (TEXT_ID_SHOP_SOLDIER_FEE). */
void shop_soldier_rename_update_name(void) {
    if (!g_shop_soldier_rename_name_entry_initialized) {
        g_formation_unit_banner_enabled = 0;
        unit_panel_toggle_banner_thread(0);
        g_shop_soldier_rename_name_entry_initialized = 1;
    }
    unit_grid_update(1, 0, 0, 0, g_menu_input_lock_mode, get_rename_unit_marker, 0);
    s_office_entered_name = name_entry_update(g_formation_unit_pointers[g_unit_selected_index]->name, 0);
    if (s_office_entered_name) {
        g_shop_menu_step = SHOP_STEP_SOLDIER_REOPEN;
        formation_unit_set_name(g_unit_selected_index, s_office_entered_name);
        thread_start(THREAD_SCREEN_SLOT_MESSAGE, message_box_thread);
        thread_set_parameters(
            THREAD_SCREEN_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_SHOP_SOLDIER_ANYTHING_ELSE, 0);
        g_shop_background_visible = 1;
        g_shop_soldier_rename_name_entry_initialized = 0;
    }
}

/* Menu callback: the hiring fee shown for the highlighted row of the hire menu, 1500 gil for
 * a male recruit and 1400 for a female one. The fee actually charged is 1000 plus the
 * recruit's equipment, computed when the recruit is generated (shop_soldier_update_menu). */
static s32 get_hire_fee(s32 unused_row) {
    s16 row = g_shop_soldier_hire_menu_thread_data.selected_index;

    if (row == SHOP_SOLDIER_MENU_ROW_HIRE_MALE) {
        return 1500;
    }
    return (row == SHOP_SOLDIER_MENU_ROW_HIRE_FEMALE) ? 1400 : 0;
}

/* Run the soldier office's fee display script with
 * get_hire_fee installed as menu value callback 0,
 * then restore the previous callback. */
void shop_soldier_draw_fee(void) {
    menu_callback_t* callback_slot;
    s32 (*previous_callback)(s32);

    callback_slot = g_menu_row_callbacks;
    previous_callback = callback_slot->value;
    callback_slot->value = get_hire_fee;
    menu_script_run_with_palette_mode(g_shop_soldier_fee_script, 0, 0);
    callback_slot->value = previous_callback;
}

/* Display the party unit count directly while value callback 0 is disabled. */
void shop_soldier_draw_unit_count(void) {
    s32 (*previous_callback)(s32);

    previous_callback = g_menu_row_callbacks[0].value;
    g_menu_row_callbacks[0].value = 0;
    g_shop_soldier_unit_count_script.unit_count.value = g_shop_soldier_unit_count;
    menu_script_run_with_palette_mode(&g_shop_soldier_unit_count_script, 0, 0);
    g_menu_row_callbacks[0].value = previous_callback;
}
