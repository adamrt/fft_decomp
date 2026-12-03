/* Brave Story lists the unlocked Facts and opens each fact in a text window. */

#include "fft/gfx/display_object.h"
#include "fft/gfx/gfx.h"
#include "fft/menu/menu_input.h"
#include "fft/script/script_variable.h"
#include "fft/sys/file.h"
#include "fft/sys/sound.h"
#include "fft/sys/thread.h"
#include "fft/text/text.h"
#include "fft/world/brave_story.h"
#include "fft/world/menu_stack.h"
#include "fft/world/menu_stack_records.h"
#include "fft/world/window.h"
#include "fft/world/world_map.h"
#include "psx/pad.h"
#include "psx/types.h"

static void open_fact_detail(s32 value);

/* Open the Brave Story Facts list: one row per fact flag set (SCRIPT_VAR_FACT_FIRST onward),
 * up to eight, hiding the parent's content panel. */
void brave_story_open_fact_list(void) {
    window_panel_layout_t layout;
    point32_t origin;
    s16* values;
    s16* colors;
    s32 count = 0;
    s32 i = 0; /* zeroed ahead of the row pointers, as the target schedules it */
    s32 record_index;

    colors = g_menu_stack_row_text_colors;
    values = g_menu_stack_entry_values;
    for (; i < SCRIPT_VAR_FACT_COUNT; i++) {
        if (script_variable_get(i + SCRIPT_VAR_FACT_FIRST) != 0) {
            *values = i + TEXT_ID_FACT_NAME_BASE;
            *colors = 0;
            colors++;
            values++;
            count++;
        }
    }
    g_menu_stack_records[g_menu_stack_depth].panel.entry_count = count;
    if (count < 8) {
        i = count;
    } else {
        i = 8;
    }
    layout.text_width = 140;
    origin.x = 88;
    layout.visible_rows = i;
    origin.y = 80;
    menu_stack_restore_cursor(MENU_STACK_CURSOR_SLOT_FACTS, count, i);
    window_start_panel_thread(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL,
        g_menu_stack_records[g_menu_stack_depth].panel.entry_count, &layout, &origin);
    g_world_map_flags |= WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE;
    g_display_object_gs_image_pool[g_menu_stack_records[g_menu_stack_depth - 1].brave_story.casualty_image].flags
        |= DISPLAY_OBJECT_HIDDEN;
    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_INTRO, 0);
    record_index = g_menu_stack_depth;
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
    g_menu_stack_ot_offset = 9;
    g_menu_stack_types[record_index] = MENU_STACK_LEVEL_BRAVE_STORY_FACTS;
    g_menu_stack_depth = record_index + 1;
}

/* Resume handler of the Facts list: block Circle, Cross and Select from the WORLD menu frame
 * again. */
void brave_story_resume_fact_list(menu_stack_record_t* unused_level) {
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
}

/* Withholds every button from the WORLD menu frame while the next menu level
 * runs. The caller hands in its menu level; the target reads no argument. */
void brave_story_suspend_fact_list(menu_stack_record_t* unused_level) {
    g_menu_blocked_buttons = -1;
}

/* Input step of the Facts list; twin of tutorial_update_topic_list_input
 * with HELP_TEXT_ID_FACTS, handing a confirmed entry's value to
 * open_fact_detail. */
void brave_story_update_fact_list_input(menu_stack_record_t* level) {
    if ((g_world_map_flags & WORLD_MAP_FLAG_INPUT_BLOCKED) && !thread_is_running(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL)) {
        g_menu_blocked_buttons = 0;
        g_menu_stack_ot_offset = 1;
        g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED;
        g_menu_stack_depth--;
        if (level->panel.result != 0) {
            menu_stack_store_cursor(MENU_STACK_CURSOR_SLOT_FACTS);
            open_fact_detail(
                g_menu_stack_entry_values[g_window_panel_render_state.selected_index] & TEXT_ID_ENTRY_MASK);
            return;
        }
        menu_stack_clear_cursor(MENU_STACK_CURSOR_SLOT_FACTS);
        menu_stack_dispatch_resume();
        return;
    }
    if ((g_world_map_input_new_button_presses & PSX_PAD_CROSS) && g_file_cd_state.state == FILE_LOAD_STATE_IDLE) {
        sound_play_effect(SOUND_SFX_CANCEL);
        level->panel.result = 0;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_SELECT) && level->panel.entry_count != 0) {
        brave_story_suspend_fact_list(level);
        menu_stack_open_message(HELP_TEXT_ID_FACTS, 1);
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_CIRCLE) && level->panel.entry_count != 0
        && g_file_cd_state.state == FILE_LOAD_STATE_IDLE) {
        sound_play_effect(SOUND_SFX_CONFIRM);
        level->panel.result = 1;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
    }
}

/* Pushes MENU_STACK_LEVEL_BRAVE_STORY_FACT, the text of one fact, which
 * brave_story_update_fact_detail closes: records the entry on the new
 * level, sets up g_text_window on its text
 * (TEXT_ID_WORLD_MESSAGE_BASE + entry) with no substitutions, hides the Brave
 * Story menu's four windows and frame, and says
 * TEXT_ID_BRAVE_STORY_ENTRY_INFO with the fact's name
 * (TEXT_ID_FACT_NAME_BASE + entry).
 *
 * Matching constraint: the constant switch, with the selected case last,
 * keeps image_position.y at its absolute address while later stores reuse
 * the text_id base. This spelling does not establish the original source.
 *
 * The depth is spelled as the global at every use rather than cached in a
 * local: the target re-reads g_menu_stack_depth after each call. */
static void open_fact_detail(s32 value) {
    s32 coordinate_mode = 1;

    g_menu_stack_records[g_menu_stack_depth].window_index = value;
    g_text_window.text_id = value + TEXT_ID_WORLD_MESSAGE_BASE;
    switch (coordinate_mode) {
    case 0:
        g_text_window.image_position.x = 0;
        g_text_window.image_position.y = 96;
        break;
    case 1:
        g_text_window.image_position.x = 0;
        g_text_window.image_position.y = 112;
        break;
    }
    g_text_window.base.x = -122;
    g_text_window.base.y = -40;
    g_text_window.text_width = 220;
    g_text_window.rows_per_page = 8;
    g_text_window.priority = 9;
    g_text_window.image_coordinate_mode = coordinate_mode;
    g_text_window.extra_render_index = -1;
    g_text_window.text_substitutions[1] = -1;
    g_text_window.text_substitutions[0] = -1;
    window_open_paged_text(&g_text_window);
    g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth - 1].brave_story.cursor_window].flags
        |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth - 1].brave_story.label_window].flags
        |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_gs_image_pool[g_menu_stack_records[g_menu_stack_depth - 1].brave_story.rows_image].flags
        |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth - 1].brave_story.land_completion_star].flags
        |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth - 1].brave_story.treasure_completion_star]
        .flags |= DISPLAY_OBJECT_HIDDEN;
    g_text_substitution_values[0] = value + TEXT_ID_FACT_NAME_BASE;
    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_ENTRY_INFO, 0);
    g_menu_stack_types[g_menu_stack_depth] = MENU_STACK_LEVEL_BRAVE_STORY_FACT;
    g_menu_stack_depth++;
}

/* Steps a fact's text window until window_update_paged_text reports it
 * closed, then pops the level, shows the Brave Story menu's windows and
 * frame again and reopens the Facts list (brave_story_open_fact_list). */
void brave_story_update_fact_detail(menu_stack_record_t* unused_level) {
    s32 depth;

    if (!(g_display_object_gs_image_pool[g_text_window.render_record_index].flags & DISPLAY_OBJECT_POP_IN)
        && window_update_paged_text(&g_text_window) == 0) {
        depth = g_menu_stack_depth;
        g_display_object_gs_image_pool[g_menu_stack_records[depth - 2].brave_story.rows_image].flags
            |= DISPLAY_OBJECT_POP_IN;
        g_display_object_animated_pool[g_menu_stack_records[depth - 2].brave_story.cursor_window].flags
            &= ~DISPLAY_OBJECT_HIDDEN;
        g_display_object_animated_pool[g_menu_stack_records[depth - 2].brave_story.label_window].flags
            &= ~DISPLAY_OBJECT_HIDDEN;
        g_display_object_gs_image_pool[g_menu_stack_records[depth - 2].brave_story.rows_image].flags
            &= ~DISPLAY_OBJECT_HIDDEN;
        g_display_object_animated_pool[g_menu_stack_records[depth - 2].brave_story.land_completion_star].flags
            &= ~DISPLAY_OBJECT_HIDDEN;
        g_menu_stack_depth = depth - 1;
        g_display_object_animated_pool[g_menu_stack_records[depth - 2].brave_story.treasure_completion_star].flags
            &= ~DISPLAY_OBJECT_HIDDEN;
        brave_story_open_fact_list();
    }
}
