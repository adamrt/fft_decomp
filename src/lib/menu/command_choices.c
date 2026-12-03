/* Icon primitives, the auto battle setting, icon selection and ability preview AT lists. */

#include "fft/battle/at_list.h"
#include "fft/battle/command.h"
#include "fft/battle/target.h"
#include "fft/game/battle_unit.h"
#include "fft/game/skillset.h"
#include "fft/gfx/gfx.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/menu/help.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_list.h"
#include "fft/menu/menu_text.h"
#include "fft/menu/menu_window.h"
#include "fft/party/ability_list.h"
#include "fft/party/unit_panel.h"
#include "fft/script/script.h"
#include "fft/sys/memory.h"
#include "fft/sys/thread.h"
#include "fft/text/text.h"
#include "fft/world/tutorial.h"
#include "psx/libgpu.h"
#include "psx/pad.h"
#include "psx/types.h"

extern menu_scroll_text_layout_t g_at_list_layout;
extern s16 g_auto_battle_option_colors[5]; /* text color per option */

/* Provisional: the AT-list work area build_ability_preview
 * fills, reached through g_heap_companion_overlay_load_address. The five
 * parallel 16-bit columns become the layout's text_ids/text_colors tables,
 * `text` is published through g_text_section_pointers[TEXT_SECTION_AT_LIST].
 * The main-stack preview fills all 40 AT entries; the menu displays entries
 * 1 through 39. */
typedef struct at_list_work {
    s16 primary_text_ids[AT_LIST_CAPACITY];   /* 0x000: first text column, unit or action names */
    s16 secondary_text_ids[AT_LIST_CAPACITY]; /* 0x050: second text column, unit names on action rows */
    s16 entry_numbers[AT_LIST_CAPACITY];      /* 0x0a0: ordinal column */
    s16 primary_colors[AT_LIST_CAPACITY];     /* 0x0f0 */
    s16 secondary_colors[AT_LIST_CAPACITY];   /* 0x140 */
    u8 text[0x4f0];                           /* 0x190: packed 0xfe-terminated names */
    at_entry_t entries[AT_LIST_CAPACITY];     /* 0x680; entry 0 is omitted from the menu */
} at_list_work_t;
typedef char at_list_work_size_must_be_1824[(sizeof(at_list_work_t) == 1824) ? 1 : -1];

/* Row actions of the auto-battle setting menu (menu entry 0x80166b4c, +0x24). */
static s16 s_auto_battle_row_actions[8] = { 1000, COMMAND_MENU_AUTO_BATTLE_TARGET, COMMAND_MENU_AUTO_BATTLE_TARGET,
    COMMAND_MENU_AUTO_BATTLE_TARGET, COMMAND_MENU_AUTO_BATTLE_TARGET, 0, -3, -3 };

/* Draw or queue an icon frame's six packets: sprites 3, 1 and 2, the draw mode, sprite 0, then the
 * first draw mode. Queued into one ordering-table entry they run in the reverse order. */
void menu_submit_icon_primitives(menu_icon_sprites_t* frame) {
    gfx_draw_or_append_gpu_primitive(&frame->sprites[3]);
    gfx_draw_or_append_gpu_primitive(&frame->sprites[1]);
    gfx_draw_or_append_gpu_primitive(&frame->sprites[2]);
    gfx_draw_or_append_gpu_primitive(&frame->draw_mode);
    gfx_draw_or_append_gpu_primitive(&frame->sprites[0]);
    gfx_draw_or_append_gpu_primitive(&frame->first_draw_mode);
}

/* The Auto-battle settings window: Manual and the four AI policies, with the cursor
 * starting on the selected unit's current setting.
 *
 * On the first frame and on each Circle it redraws the five option names (text 0x5009 on)
 * and acts on the cursor row. Manual takes effect at once, and rebuilds the idle action menu
 * when that changes which menu the unit gets. A policy row only becomes the highlighted one;
 * its row action leads to AUTO_BATTLE_CONFIRM, or for rows 1 and 2 chosen again to
 * AUTO_BATTLE_TARGET. Text palette 8 marks the active row. */
void auto_battle_settings_thread(void) {
    RECT rect;
    menu_icon_record_t records[2];
    s32 cursor;
    s32 previous;
    battle_unit_t* battle_unit;
    menu_entry_t* param;
    u8* buffer;
    s32 i;
    s32 j;
    s32 image_pending_free;
    s32 before;
    s32 after;
    s32 selected;
    s16* color;
    menu_icon_record_t* record;

    param = (menu_entry_t*)thread_current_get_parameter_1();
    cursor = param->selected_index;
    battle_unit = unit_panel_get_selected_battle_unit();
    if (battle_unit->auto_battle_setting == AI_AUTOBATTLE_MANUAL) {
        cursor = 0;
    } else if (battle_unit->auto_battle_setting == AI_AUTOBATTLE_FIGHT_FOR_LIFE) {
        cursor = 1;
    } else if (battle_unit->auto_battle_setting == AI_AUTOBATTLE_PROTECT_ALLIES) {
        cursor = 2;
    } else if (battle_unit->auto_battle_setting == AI_AUTOBATTLE_FADING_LIFE) {
        cursor = 3;
    } else {
        cursor = 4;
    }
    previous = cursor;
    menu_build_window_sprites(&rect, param, &records[0]);
    mem_copy_bytes_nonempty(&records[1], &records[0], sizeof(records[1]));
    image_pending_free = 0;
    for (i = 0, color = g_auto_battle_option_colors;; i++) {
        record = &records[i & 1];
        if (i == 0 || (g_script_event_input & PSX_PAD_CIRCLE)) {
            buffer = menu_build_window_frame_image(
                param->inner_width, param->inner_height, &rect, MENU_WINDOW_FRAME_BUILD);
            if (((g_script_event_input & PSX_PAD_CIRCLE) && !thread_is_previous_running()) || i == 0) {
                selected = cursor;
                if (selected == 0) {
                    before = command_get_menu_id_by_battle_unit_id(g_unit_panel_selected_unit.battle_unit_id);
                    battle_unit->auto_battle_setting = AI_AUTOBATTLE_MANUAL;
                    g_command_pending_selection[0] = TURN_COMMAND_REFRESH_CONTROL;
                    color[0] = 8;
                    color[1] = MENU_TEXT_PALETTE_DIMMED;
                    color[2] = MENU_TEXT_PALETTE_DIMMED;
                    color[3] = MENU_TEXT_PALETTE_DIMMED;
                    color[4] = MENU_TEXT_PALETTE_DIMMED;
                    after = command_get_menu_id_by_battle_unit_id(g_unit_panel_selected_unit.battle_unit_id);
                    if (before != after) {
                        thread_set_parameters(THREAD_SLOT_MENU, 0, 0, 1);
                        command_open_menu(after);
                    }
                } else {
                    color[0] = MENU_TEXT_PALETTE_DIMMED;
                    color[1] = 0;
                    color[2] = 0;
                    color[3] = 0;
                    color[4] = 0;
                    color[selected] = 8;
                }
                s_auto_battle_row_actions[1] = COMMAND_MENU_AUTO_BATTLE_CONFIRM;
                s_auto_battle_row_actions[2] = COMMAND_MENU_AUTO_BATTLE_CONFIRM;
                s_auto_battle_row_actions[3] = COMMAND_MENU_AUTO_BATTLE_CONFIRM;
                s_auto_battle_row_actions[4] = COMMAND_MENU_AUTO_BATTLE_CONFIRM;
                if (cursor == previous) {
                    s_auto_battle_row_actions[1] = COMMAND_MENU_AUTO_BATTLE_TARGET;
                    s_auto_battle_row_actions[2] = COMMAND_MENU_AUTO_BATTLE_TARGET;
                }
                previous = cursor;
                g_menu_thread_menu_data[COMMAND_MENU_AUTO_BATTLE_TARGET].selected_index = 0;
                menu_handle_confirm_input(param, previous);
            }
            for (j = 0; j < 5; j++) {
                g_menu_text_palette_offset = color[j];
                g_menu_window_text_pen.stride = param->inner_width;
                menu_text_set_origin(8, j * 16 + 9);
                text_render_entry_to_image(j + 0x5009, buffer, &g_menu_window_text_pen);
            }
            LoadImage(&rect, (u32*)buffer);
            image_pending_free = 1;
        }
        thread_yield();
        if (image_pending_free != 0) {
            menu_free_memory(buffer);
            image_pending_free = 0;
        }
        param->selected_index = cursor;
        if (menu_poll_thread_close(&g_script_event_input)) {
            break;
        }
        menu_update_row_cursor(param, &cursor);
        menu_handle_cancel_input(param);
        menu_select_icon_cluts(&record->base);
        menu_update_icon_cursor_sprites(param, &record->base, i, cursor);
        menu_submit_icon_primitives(&record->base);
    }
    thread_yield();
    thread_current_exit();
}

/* Run a wrapping icon menu; parameter 2 controls whether it exits its thread. */
void menu_icon_selection_thread(void) {
    RECT rect;
    menu_icon_record_t records[2];
    s32 cursor;
    menu_entry_t* param;
    u8* buffer;
    s32 i;
    menu_icon_record_t* record;

    param = (menu_entry_t*)thread_current_get_parameter_1();
    record = &records[0];
    cursor = param->selected_index;
    if (cursor == -1) {
        cursor = 0;
    }
    menu_build_window_sprites(&rect, param, record);
    mem_copy_bytes_nonempty(&records[1], record, sizeof(records[1]));
    buffer = menu_build_window_frame_image(param->inner_width, param->inner_height, &rect, MENU_WINDOW_FRAME_BUILD);
    g_menu_window_text_pen.stride = param->inner_width;
    menu_text_set_origin(8, 9);
    g_menu_text_palette_offset = 0;
    text_render_entry_to_image(param->text_id, buffer, &g_menu_window_text_pen);
    LoadImage(&rect, (u32*)buffer);
    for (i = 0;; i++) {
        thread_yield();
        if (i == 0) {
            menu_free_memory(buffer);
        }
        record = &records[i & 1];
        param->selected_index = cursor;
        menu_select_icon_cluts(&record->base);
        menu_update_icon_cursor_sprites(param, &record->base, i, cursor);
        if ((records[0].bob_active == 0 && records[1].bob_active == 2)
            || (records[0].bob_active == 2 && records[1].bob_active == 0)) {
            records[0].bob_active = 0;
            records[1].bob_active = 0;
        }
        if (menu_poll_thread_close(&g_script_event_input)) {
            break;
        }
        menu_handle_confirm_input(param, cursor);
        menu_update_row_cursor(param, &cursor);
        menu_handle_cancel_input(param);
        menu_submit_icon_primitives(&record->base);
    }
    thread_yield();
    if (thread_current_get_parameter_2() == 0) {
        thread_current_exit();
    }
}

/* Preview where the highlighted ability or item would fall in the turn order.
 *
 * at_list_preview runs on the main stack for the selected unit and fills the
 * AT list work area in the companion overlay space. The names of the listed units are written
 * into the AT list text section, and the ABILITY_PREVIEW_AT_LIST entry is laid out with
 * number, unit and action columns (the action column and wide window only when an action row
 * is listed), scrolled so the previewed row shows. When the action gets no turn, this
 * thread shows ABILITY_PREVIEW_MESSAGE (text 0x1023) instead and exits there. */
static void build_ability_preview(void) {
    at_list_work_t* work;
    menu_entry_t* entry;
    battle_unit_t* battle_unit;
    u8* text;
    action_command_t* action;
    u8* published;
    s32 turn;
    s32 count;
    s32 index;
    s32 bracketed;
    s32 staged_item;
    u16 text_id;
    const u16* at_table = g_event_work->ability_list.ids;

    work = (at_list_work_t*)g_heap_companion_overlay_load_address;
    g_menu_thread_menu_data[COMMAND_MENU_ABILITY_PREVIEW_AT_LIST].select_text_table = HELP_REQUEST_MIXED_SECOND_COLUMN;
    g_menu_thread_menu_data[COMMAND_MENU_ABILITY_PREVIEW_AT_LIST].context = &g_at_list_layout;
    text_id = at_table[g_menu_thread_menu_data[COMMAND_MENU_ABILITY_LIST].selected_index];
    g_command_selected_command.data.action.targeting_type = TARGET_TYPE_TILE;
    entry = &g_menu_thread_menu_data[COMMAND_MENU_ABILITY_PREVIEW_AT_LIST];

    if ((text_id & TEXT_ID_SECTION_MASK) == TEXT_ID_ABILITY_NAME_BASE) {
        staged_item = 0;
        g_command_selected_command.data.action.ability_id = text_id - TEXT_ID_ABILITY_NAME_BASE;
    } else {
        staged_item = 1;
        g_command_selected_command.data.action.item_id = text_id;
    }

    action = &g_command_selected_command.data.action;
    action->actor_id = g_unit_panel_selected_unit.battle_unit_id;
    battle_unit = unit_panel_get_selected_battle_unit();
    g_thread_call_target = (void (*)(void))at_list_preview;
    turn = thread_call_on_main_stack(battle_unit, action, work->entries);
    /* An item preview marks the first entry as the item action; the loop below names it
     * from the item text. */
    if (staged_item != 0) {
        work->entries[1].unit_code |= AT_ENTRY_ACTION;
        work->entries[1].action_id_low = g_command_selected_command.data.action.item_id;
    }

    /* Without an AT position for the action, this thread shows preview message 0x1023
     * and exits. */
    if (turn < 0 || turn == 0xff) {
        g_menu_thread_menu_data[COMMAND_MENU_ABILITY_PREVIEW_MESSAGE].text_id = 0x1023;
        thread_set_parameters(
            g_thread_current_id, (s32)&g_menu_thread_menu_data[COMMAND_MENU_ABILITY_PREVIEW_MESSAGE], 0, 0);
        menu_icon_linked_entry_thread();
    }

    for (index = 0; index < AT_LIST_CAPACITY; index++) {
        work->primary_colors[index] = 0;
        work->secondary_colors[index] = 0;
    }

    published = work->text;
    g_text_section_pointers[TEXT_SECTION_AT_LIST] = published;
    count = 0;
    bracketed = 0;
    /* Keep the published text cursor separate before the turn adjustment. */
    text = published;
    /* `turn` becomes the 0-based row of the previewed action. */
    if (turn != 0) {
        turn--;
    }

    for (index = 0; index < AT_LIST_CAPACITY - 1; index++) {
        at_entry_t* slot = &work->entries[index + 1];
        s32 name_index;

        if ((slot->unit_code & AT_ENTRY_UNIT_ID_MASK) == AT_ENTRY_END_OF_LIST) {
            break;
        }
        work->entry_numbers[index] = index + 1;
        battle_unit = battle_unit_get(slot->unit_code & AT_ENTRY_UNIT_ID_MASK);
        /* Action rows wrap the unit name in the 0xd9be/0xd9bf glyph pair. */
        if (slot->unit_code & AT_ENTRY_ACTION) {
            *text++ = 0xd9;
            *text++ = 0xbe;
        }
        for (name_index = 0; name_index < UNIT_NAME_SIZE; name_index++) {
            u8 character = battle_unit->name[name_index];
            *text = character;
            if ((character & 0xfe) == 0xfe) {
                break;
            }
            text++;
        }
        if (slot->unit_code & AT_ENTRY_ACTION) {
            *text++ = 0xd9;
            *text++ = 0xbf;
        }
        *text++ = 0xfe;

        /* Entry `index` of the AT list section is the name just written: unit rows show it in
         * the first text column, action rows in the second. */
        if (slot->unit_code & AT_ENTRY_ACTION) {
            work->secondary_text_ids[count] = TEXT_ID_AT_LIST_BASE + index;
        } else {
            work->primary_text_ids[count] = TEXT_ID_AT_LIST_BASE + index;
        }
        if (!(slot->unit_code & AT_ENTRY_ACTION)) {
            work->secondary_text_ids[count] = TEXT_ID_ABILITY_NAME_BASE;
        } else {
            s32 action_text_id;
            s32 action_id;

            /* The action's name: the Jump skillset's, the staged item's or the ability's. */
            bracketed = 1;
            if (slot->unit_code & AT_ENTRY_JUMP) {
                action_text_id = TEXT_ID_SKILLSET_NAME_SOURCE_BASE + SKILLSET_ID_JUMP;
            } else {
                action_id = slot->action_id_low;
                if (index == 0 && staged_item != 0) {
                    action_text_id = action_id + TEXT_ID_ITEM_NAME_BASE;
                } else {
                    if (slot->unit_code & AT_ENTRY_ABILITY_ID_HIGH_BIT) {
                        action_id += 0x100;
                    }
                    action_text_id = action_id + TEXT_ID_ABILITY_NAME_BASE;
                }
            }
            work->primary_text_ids[count] = action_text_id;
        }

        if ((battle_unit->initial_team_flags & UNIT_TEAM_MASK) != UNIT_TEAM_BLUE) {
            work->secondary_colors[count] = 8;
        }
        count++;
    }

    if (count >= AT_LIST_CAPACITY - 1) {
        count = AT_LIST_CAPACITY - 1;
    }

    /* Color the previewed action's row. */
    work->primary_colors[turn] = MENU_TEXT_PALETTE_DIMMED;
    work->secondary_colors[turn] = MENU_TEXT_PALETTE_DIMMED;
    g_at_list_layout.columns.mode[0] = MENU_TEXT_COLUMN_NUMBER_GLYPHS;
    g_at_list_layout.columns.mode[1] = MENU_TEXT_COLUMN_TEXT;
    g_at_list_layout.columns.mode[2] = MENU_TEXT_COLUMN_TEXT;
    /* Action rows need the wide window and the second text column. Each block below reads
     * entry->context into its own local: one shared local changes the register allocation. */
    if (bracketed != 0) {
        menu_scroll_text_layout_t* layout = entry->context;

        layout->columns.row_count = 6;
        entry->window.x = 140;
        entry->window.y = 48;
        entry->window.w = 232;
        entry->text_image.source.w = 232;
        entry->inner_width = 232;
    } else {
        menu_scroll_text_layout_t* layout = entry->context;

        layout->columns.row_count = 6;
        entry->window.x = 190;
        entry->window.y = 48;
        entry->window.w = 132;
        entry->text_image.source.w = 132;
        entry->inner_width = 132;
        g_at_list_layout.columns.mode[2] = MENU_TEXT_COLUMN_HIDDEN;
    }

    if (count < 6) {
        menu_scroll_text_layout_t* layout;
        menu_scroll_text_layout_t* hidden_rows_layout;

        entry->window.y = (6 - count) * 8 + 32;
        layout = entry->context;
        layout->columns.row_count = count;
        hidden_rows_layout = entry->context;
        hidden_rows_layout->columns.hidden_rows = 0;
    } else {
        menu_scroll_text_layout_t* layout = entry->context;

        layout->columns.hidden_rows = count - 6;
    }

    /* Scroll so the previewed row sits fourth from the top where the list allows. */
    entry->selected_index = turn;
    if (turn < 3) {
        menu_scroll_text_layout_t* layout = entry->context;

        layout->row_offset = 0;
    } else if (turn >= count - 6) {
        menu_scroll_text_layout_t* layout = entry->context;

        layout->row_offset = count - 6;
    } else {
        menu_scroll_text_layout_t* layout = entry->context;

        layout->row_offset = turn - 3;
    }

    g_at_list_layout.columns.text_ids[0] = work->entry_numbers;
    g_at_list_layout.columns.text_ids[2] = work->secondary_text_ids;
    g_at_list_layout.columns.text_colors[0] = work->primary_colors;
    g_at_list_layout.columns.text_ids[1] = work->primary_text_ids;
    g_at_list_layout.columns.text_colors[1] = work->secondary_colors;
    g_at_list_layout.columns.text_colors[2] = work->secondary_colors;
}

/* Thread body started from the ability list: build the AT list preview for the
 * highlighted ability, pulse SCRIPT_TUTORIAL_WAIT_ABILITY_AT_LIST and run it as a
 * scrolling list. */
void at_list_ability_preview_thread(void) {
    build_ability_preview();
    tutorial_pulse_wait_value(SCRIPT_TUTORIAL_WAIT_ABILITY_AT_LIST);
    ability_list_scrolling_thread();
}
