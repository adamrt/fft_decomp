/* The world map's menu screens and the Tutorial. Opening a screen from the menu hides the parent
 * list, prepares the destination screen and later restores its presentation; the Tutorial menu opens
 * the Formation and Battle topic lists and records which entries have been visited. */

#include "fft/world/tutorial.h"
#include "fft/gfx/display_object.h"
#include "fft/gfx/gfx.h"
#include "fft/gfx/zodiac.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_screen.h"
#include "fft/party/formation.h"
#include "fft/script/script_variable.h"
#include "fft/sys/bits.h"
#include "fft/sys/file.h"
#include "fft/sys/input.h"
#include "fft/sys/music.h"
#include "fft/sys/sound.h"
#include "fft/sys/suzuki.h"
#include "fft/sys/thread.h"
#include "fft/text/message.h"
#include "fft/text/text.h"
#include "fft/world/brave_story.h"
#include "fft/world/menu_stack.h"
#include "fft/world/menu_stack_records.h"
#include "fft/world/window.h"
#include "fft/world/world_map.h"
#include "psx/libetc.h"
#include "psx/libgpu.h"
#include "psx/pad.h"
#include "psx/types.h"

static void hide_parent_brave_story_menu(void);
static void hide_parent_tutorial_menu(void);
static void open_tutorial_menu(s32 selected_entry, s32 reset);
static void build_tutorial_menu_panel(tutorial_menu_level_t* panel);
static void open_formation_list(void);
static void open_battle_list(void);

/* screen transitions */

/* Push a screen transition into `destination_level` (a menu level type): clear the map, hide date, location label and
 * value, fade in, do that screen's setup (music, list, message block), clear the scratch buffer
 * and start the zoom thread; param_a and param_b are kept for the new screen. */
void world_map_open_screen_transition(menu_stack_level_e destination_level, s32 param_a, s32 param_b) {
    u32* clear;
    s32 count;
    s32 i;
    s32 depth;

    world_map_clear_screen(1);
    g_world_map_flags
        |= WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE | WORLD_MAP_FLAG_HIDE_CALENDAR_DATE | WORLD_MAP_FLAG_HIDE_LOCATION_LABEL;
    world_map_start_fade(0, 16);
    switch (destination_level) {
    case MENU_STACK_LEVEL_BRAVE_STORY:
        display_object_set_queues_enabled(0);
        music_queue_wait_until_empty();
        music_queue_start_track(MUSIC_QUEUE_TRACK(2, MUSIC_BRAVE_STORY));
        break;
    case MENU_STACK_LEVEL_BRAVE_STORY_EVENTS:
        display_object_set_queues_enabled(0);
        menu_screen_set_world_menu_cursor(2);
        count = 0;
        music_queue_wait_until_empty();
        music_queue_start_track(MUSIC_QUEUE_TRACK(2, MUSIC_BRAVE_STORY));
        world_map_suspend_cursor_level(&g_menu_stack_records[g_menu_stack_depth - 1]);
        if (script_variable_get(SCRIPT_VAR_FACTS_ENABLED) != 0) {
            for (i = 0; i < SCRIPT_VAR_FACT_COUNT; i++) {
                if (script_variable_get(i + SCRIPT_VAR_FACT_FIRST) != 0) {
                    count++;
                }
            }
        }
        if (count != 0) {
            g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY].selected_index = 1;
        } else {
            g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY].selected_index = 0;
        }
        brave_story_open_menu();
        g_world_map_flags |= WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE;
        hide_parent_brave_story_menu();
        message_load_block_if_changed(MESSAGE_BLOCK_STORY_EVENTS);
        file_wait_pending();
        g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_EVENTS] = g_brave_story_saved_list_cursor_state;
        break;
    case MENU_STACK_LEVEL_TUTORIAL:
        display_object_set_queues_enabled(0);
        music_queue_wait_until_empty();
        music_queue_start_track(MUSIC_QUEUE_TRACK(2, MUSIC_TUTORIAL));
        break;
    case MENU_STACK_LEVEL_TUTORIAL_FORMATION_LIST:
        build_tutorial_menu_panel(&g_menu_stack_records[g_menu_stack_depth - 1].tutorial_menu);
        hide_parent_tutorial_menu();
        break;
    case MENU_STACK_LEVEL_TUTORIAL_BATTLE_LIST:
        display_object_set_queues_enabled(0);
        menu_screen_set_world_menu_cursor(3);
        world_map_suspend_cursor_level(&g_menu_stack_records[g_menu_stack_depth - 1]);
        open_tutorial_menu(1, 0);
        hide_parent_tutorial_menu();
        g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BATTLE_TUTORIALS] = g_brave_story_saved_list_cursor_state;
        break;
    case MENU_STACK_LEVEL_BRAVE_STORY_TREASURE:
        hide_parent_brave_story_menu();
        message_load_block_if_changed(MESSAGE_BLOCK_TREASURES);
        file_wait_pending();
        music_queue_wait_until_empty();
        suzuki_sound_set_master_volume(0x3FFF, 1);
        music_queue_start_track(MUSIC_QUEUE_TRACK(2, MUSIC_BRAVE_STORY));
        break;
    default:
        break;
    }

    /* Blank the backdrop image from the end. */
    i = WORLD_MAP_BACKDROP_WORDS - 1;
    clear = &g_world_map_scratch_buffer[WORLD_MAP_BACKDROP_WORDS - 1];
    depth = g_menu_stack_depth;
    g_menu_stack_records[depth].menu_screen_transition.destination_level = destination_level;
    g_menu_stack_records[depth].menu_screen_transition.param_a = param_a;
    g_menu_stack_records[depth].menu_screen_transition.param_b = param_b;
    for (; i >= 0; i--) {
        *clear = 0;
        clear--;
    }

    menu_screen_set_brightness(0, 0, 0);
    thread_start(WORLD_MAP_THREAD_SLOT_TRANSITION, zodiac_backdrop_thread);
    thread_set_parameters(WORLD_MAP_THREAD_SLOT_TRANSITION, 0, 0, 0);
    g_menu_stack_records[g_menu_stack_depth].menu_screen_transition.delay = 20;
    g_menu_stack_records[g_menu_stack_depth].menu_screen_transition.phase = 0;
    g_menu_stack_types[g_menu_stack_depth] = MENU_STACK_LEVEL_MENU_SCREEN_TRANSITION;
    g_menu_stack_depth++;
}

/* Grays and hides every window of the Brave Story menu beneath the current level: the
 * main window goes to palette 10 (sequence, frame_index and anim_counter
 * cleared), the side window to palette 6, the frame and content render
 * records to palette 2, and the completion stars to palette 5, each hidden. */
static void hide_parent_brave_story_menu(void) {
    s32 index = g_menu_stack_depth - 1;

    g_display_object_animated_pool[g_menu_stack_records[index].brave_story.cursor_window].palette = 10;
    g_display_object_animated_pool[g_menu_stack_records[index].brave_story.cursor_window].sequence
        = DISPLAY_OBJECT_ANIM_CURSOR_STILL;
    g_display_object_animated_pool[g_menu_stack_records[index].brave_story.cursor_window].frame_index
        = g_display_object_animated_pool[g_menu_stack_records[index].brave_story.cursor_window].anim_counter = 0;
    g_display_object_animated_pool[g_menu_stack_records[index].brave_story.cursor_window].flags
        |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[g_menu_stack_records[index].brave_story.label_window].palette = 6;
    g_display_object_animated_pool[g_menu_stack_records[index].brave_story.label_window].flags |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_gs_image_pool[g_menu_stack_records[index].brave_story.rows_image].palette = 2;
    g_display_object_gs_image_pool[g_menu_stack_records[index].brave_story.rows_image].flags |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_gs_image_pool[g_menu_stack_records[index].brave_story.casualty_image].palette = 2;
    g_display_object_gs_image_pool[g_menu_stack_records[index].brave_story.casualty_image].flags
        |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[g_menu_stack_records[index].brave_story.land_completion_star].palette = 5;
    g_display_object_animated_pool[g_menu_stack_records[index].brave_story.land_completion_star].flags
        |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[g_menu_stack_records[index].brave_story.treasure_completion_star].palette = 5;
    g_display_object_animated_pool[g_menu_stack_records[index].brave_story.treasure_completion_star].flags
        |= DISPLAY_OBJECT_HIDDEN;
}

/* Grays and hides the tutorial category menu beneath the current level: the main
 * window goes to palette 10 (sequence, frame_index and anim_counter cleared),
 * the side window to palette 6 and the frame render record to palette 2, each
 * hidden. */
static void hide_parent_tutorial_menu(void) {
    s32 index = g_menu_stack_depth - 1;

    g_display_object_animated_pool[g_menu_stack_records[index].tutorial_menu.cursor_window].palette = 10;
    g_display_object_animated_pool[g_menu_stack_records[index].tutorial_menu.cursor_window].sequence
        = DISPLAY_OBJECT_ANIM_CURSOR_STILL;
    g_display_object_animated_pool[g_menu_stack_records[index].tutorial_menu.cursor_window].flags
        |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[g_menu_stack_records[index].tutorial_menu.cursor_window].frame_index
        = g_display_object_animated_pool[g_menu_stack_records[index].tutorial_menu.cursor_window].anim_counter = 0;
    g_display_object_animated_pool[g_menu_stack_records[index].tutorial_menu.label_window].palette = 6;
    g_display_object_animated_pool[g_menu_stack_records[index].tutorial_menu.label_window].flags
        |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_gs_image_pool[g_menu_stack_records[index].tutorial_menu.rows_image].palette = 2;
    g_display_object_gs_image_pool[g_menu_stack_records[index].tutorial_menu.rows_image].flags |= DISPLAY_OBJECT_HIDDEN;
}

/*
 * Steps the menu level that swaps the world-map screen for a full-screen
 * menu level.
 *
 * After `delay` frames it stores the 256x240 frame buffer into the scratch
 * buffer, asks the transition thread to finish and forgets the loaded
 * background set. Once that thread has ended it pops itself, restarts the
 * message box (TEXT_ID_BRAVE_STORY_INTRO, or
 * TEXT_ID_TUTORIAL_WELCOME for the tutorial lists) and pushes the
 * level named by `destination_level`: Brave Story, a story event text, the tutorial
 * categories, the formation tutorials, the battle tutorials or a
 * treasure detail. The two tutorial entry lists first un-hide the parent
 * list's windows and frame.
 */
void world_map_update_screen_transition(menu_stack_record_t* level) {
    RECT rect;

    if (level->menu_screen_transition.delay == 0) {
        if (level->menu_screen_transition.phase == 0) {
            DrawSync(0);
            rect.x = 0;
            rect.y = 0;
            rect.w = 256;
            rect.h = 240;
            StoreImage(&rect, g_world_map_scratch_buffer);
            DrawSync(0);
            VSync(0);
            thread_set_parameters(WORLD_MAP_THREAD_SLOT_TRANSITION, 0, 0, 1);
            g_picture_background_loaded_set = -1;
            level->menu_screen_transition.phase++;
            return;
        }
        if (thread_is_running(WORLD_MAP_THREAD_SLOT_TRANSITION)) {
            return;
        }
        g_menu_stack_depth--;
        switch (level->menu_screen_transition.destination_level) {
        case MENU_STACK_LEVEL_BRAVE_STORY:
            thread_start(WORLD_MAP_THREAD_SLOT_MESSAGE, message_box_thread);
            thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_INTRO, 0);
            brave_story_open_menu();
            break;
        case MENU_STACK_LEVEL_BRAVE_STORY_EVENTS:
            thread_start(WORLD_MAP_THREAD_SLOT_MESSAGE, message_box_thread);
            thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_INTRO, 0);
            brave_story_open_event_detail(g_brave_story_replay_story_event_index);
            break;
        case MENU_STACK_LEVEL_TUTORIAL:
            thread_start(WORLD_MAP_THREAD_SLOT_MESSAGE, message_box_thread);
            thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_TUTORIAL_WELCOME, 0);
            open_tutorial_menu(level->menu_screen_transition.param_a, level->menu_screen_transition.param_b);
            break;
        case MENU_STACK_LEVEL_TUTORIAL_FORMATION_LIST:
            thread_start(WORLD_MAP_THREAD_SLOT_MESSAGE, message_box_thread);
            thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_TUTORIAL_WELCOME, 0);
            g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth - 1].tutorial_menu.cursor_window]
                .flags &= ~DISPLAY_OBJECT_HIDDEN;
            g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth - 1].tutorial_menu.label_window]
                .flags &= ~DISPLAY_OBJECT_HIDDEN;
            g_display_object_gs_image_pool[g_menu_stack_records[g_menu_stack_depth - 1].tutorial_menu.rows_image].flags
                &= ~DISPLAY_OBJECT_HIDDEN;
            open_formation_list();
            break;
        case MENU_STACK_LEVEL_TUTORIAL_BATTLE_LIST:
            thread_start(WORLD_MAP_THREAD_SLOT_MESSAGE, message_box_thread);
            thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_TUTORIAL_WELCOME, 0);
            g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth - 1].tutorial_menu.cursor_window]
                .flags &= ~DISPLAY_OBJECT_HIDDEN;
            g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth - 1].tutorial_menu.label_window]
                .flags &= ~DISPLAY_OBJECT_HIDDEN;
            g_display_object_gs_image_pool[g_menu_stack_records[g_menu_stack_depth - 1].tutorial_menu.rows_image].flags
                &= ~DISPLAY_OBJECT_HIDDEN;
            open_battle_list();
            break;
        case MENU_STACK_LEVEL_BRAVE_STORY_TREASURE:
            thread_start(WORLD_MAP_THREAD_SLOT_MESSAGE, message_box_thread);
            thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_INTRO, 0);
            brave_story_open_treasure_detail(level->menu_screen_transition.param_a);
            break;
        }
    } else {
        level->menu_screen_transition.delay--;
    }
}

/* tutorial menus */

/* One bit per tutorial-list entry, set when the entry is chosen. */
typedef struct tutorial_progress_masks {
    u32 formation; /* the formation tutorials */
    u32 battle;    /* the battle tutorials */
} tutorial_progress_masks_t;
typedef char tutorial_progress_masks_size_must_be_8[(sizeof(tutorial_progress_masks_t) == 8) ? 1 : -1];

extern tutorial_progress_masks_t g_tutorial_progress_masks;

static s32 s_tutorial_battle_event_ids[TUTORIAL_BATTLE_COUNT] = { EVENT_ID_TUTORIAL_FIRST, EVENT_ID_TUTORIAL_FIRST + 2,
    EVENT_ID_TUTORIAL_FIRST + 4, EVENT_ID_TUTORIAL_FIRST + 6, EVENT_ID_TUTORIAL_FIRST + 8, EVENT_ID_TUTORIAL_FIRST + 10,
    EVENT_ID_TUTORIAL_FIRST + 12, EVENT_ID_TUTORIAL_FIRST + 14 };

/* Pushes the tutorial category menu (MENU_STACK_LEVEL_TUTORIAL)
 * with the cursor on selected_entry.
 *
 * Appends a cursor window, a header window and the frame render record, seeds
 * the four category entries, and positions both windows relative to the render
 * record's origin. With `reset` set it also clears the two 32-bit tutorial
 * progress masks at g_tutorial_progress_masks.
 *
 * The 40 bytes of `dead_locals` reproduce the target's 0x50-byte frame;
 * the original local declarations are unknown.
 * The `- -(...)` in the cursor-row Y expression only flips the commutative
 * operand order of the final `addu`; it is arithmetically identical. */
static void open_tutorial_menu(s32 selected_entry, s32 reset) {
    s32 dead_locals[10];
    s32 window_index;
    s32 record_index;

    if (reset != 0) {
        g_tutorial_progress_masks.battle = 0;
        g_tutorial_progress_masks.formation = 0;
    }

    window_index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].tutorial_menu.cursor_window = window_index;
    g_display_object_animated_pool[window_index].sequence = DISPLAY_OBJECT_ANIM_CURSOR_IDLE;
    g_display_object_animated_pool[window_index].priority = 10;
    g_display_object_animated_pool[window_index].anim_counter = 0;
    g_display_object_animated_pool[window_index].frame_index = 0;

    window_index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].tutorial_menu.label_window = window_index;
    g_display_object_animated_pool[window_index].sequence = DISPLAY_OBJECT_ANIM_LIST_SIDE_LABEL;
    g_display_object_animated_pool[window_index].priority = 10;
    g_display_object_animated_pool[window_index].anim_counter = 0;
    g_display_object_animated_pool[window_index].frame_index = 0;
    g_menu_stack_records[g_menu_stack_depth].tutorial_menu.entries[0] = TUTORIAL_MENU_ROW_FORMATION;
    g_menu_stack_records[g_menu_stack_depth].tutorial_menu.entries[1] = TUTORIAL_MENU_ROW_BATTLE;
    g_menu_stack_records[g_menu_stack_depth].tutorial_menu.entries[2] = TUTORIAL_MENU_ROW_TOPICS;
    g_menu_stack_records[g_menu_stack_depth].tutorial_menu.entries[3] = TUTORIAL_MENU_ROW_LEAVE;
    g_menu_stack_records[g_menu_stack_depth].tutorial_menu.entry_count = TUTORIAL_MENU_ROW_COUNT;

    g_menu_stack_records[g_menu_stack_depth].tutorial_menu.rows_image
        = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);
    build_tutorial_menu_panel(&g_menu_stack_records[g_menu_stack_depth].tutorial_menu);

    record_index = g_menu_stack_depth;
    g_menu_stack_records[record_index].tutorial_menu.selected_entry = selected_entry;
    g_menu_stack_records[record_index].tutorial_menu.mode = MENU_STACK_WINDOW_MODE_BROWSE;
    g_display_object_animated_pool[g_menu_stack_records[record_index].tutorial_menu.cursor_window].position.x
        = g_display_object_gs_image_pool[g_menu_stack_records[record_index].tutorial_menu.rows_image].position.x + 6;
    g_display_object_animated_pool[g_menu_stack_records[record_index].tutorial_menu.cursor_window].position.y
        = g_display_object_gs_image_pool[g_menu_stack_records[record_index].tutorial_menu.rows_image].position.y
        - -(g_menu_stack_records[record_index].tutorial_menu.selected_entry * 16) + 14;
    g_display_object_animated_pool[g_menu_stack_records[record_index].tutorial_menu.label_window].position.x
        = g_display_object_gs_image_pool[g_menu_stack_records[record_index].tutorial_menu.rows_image].position.x + 3;
    g_menu_stack_depth = record_index + 1;
    g_display_object_animated_pool[g_menu_stack_records[record_index].tutorial_menu.label_window].position.y
        = g_display_object_gs_image_pool[g_menu_stack_records[record_index].tutorial_menu.rows_image].position.y - 2;
    g_menu_stack_records[record_index].tutorial_menu._unread_0c = 24;
    g_menu_stack_types[record_index] = MENU_STACK_LEVEL_TUTORIAL;
}

/* Build the image of the 68-wide tutorial category panel: one 16-pixel row
 * per row id (TEXT_ID_TUTORIAL_CATEGORY_ROW_FIRST + id), at
 * (-120, -40) with OT priority 10, popping in.
 *
 * The position is written through a pointer to the record's position; the
 * target addresses both coordinates from it, not from the record start. */
static void build_tutorial_menu_panel(tutorial_menu_level_t* panel) {
    RECT bounds;
    point32_t point;
    s32 index = panel->rows_image;
    point32_t* base;
    s32 i;

    bounds.x = 0;
    bounds.y = 0;
    bounds.w = 68;
    bounds.h = panel->entry_count * 16 + 16;
    window_build_render_record_image(index, bounds, 0, g_window_image_buffer);
    g_display_object_gs_image_pool[index].priority = 10;
    g_display_object_gs_image_pool[index].flags |= DISPLAY_OBJECT_POP_IN;
    base = &g_display_object_gs_image_pool[index].position;
    base->x = -120;
    base->y = -40;
    point.x = 8;
    point.y = 8;
    for (i = 0; i < panel->entry_count; i++) {
        window_render_text_entry(
            index, panel->entries[i] + TEXT_ID_TUTORIAL_CATEGORY_ROW_FIRST, point, g_window_image_buffer);
        point.y += 16;
    }
    window_load_render_record_image(index, g_window_image_buffer);
}

/* Restore the tutorial list's palettes and cursor animation, then show its welcome text. */
void tutorial_resume_menu(menu_stack_record_t* level) {
    s32 cursor_window;
    s32 label_window;
    s32 slot;
    /* The original frame reserves eight unused bytes. */
    s32 unused[2];

    cursor_window = level->tutorial_menu.cursor_window;
    label_window = level->tutorial_menu.label_window;
    g_display_object_gs_image_pool[level->tutorial_menu.rows_image].palette = 0;
    g_display_object_animated_pool[label_window].palette = 0;
    g_display_object_animated_pool[cursor_window].palette = 0;
    g_display_object_animated_pool[level->tutorial_menu.cursor_window].sequence = DISPLAY_OBJECT_ANIM_CURSOR_IDLE;
    slot = level->tutorial_menu.cursor_window;
    g_display_object_animated_pool[slot].anim_counter = 0;
    g_display_object_animated_pool[slot].frame_index = 0;
    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_TUTORIAL_WELCOME, 0);
}

/* Gray out the tutorial category menu while a sub-level opens over it. The
 * target contains a second copy of bar_suspend_menu; see there for
 * the matching notes. */
void tutorial_suspend_menu(menu_stack_record_t* level) {
    s32 index;

    g_display_object_animated_pool[level->tutorial_menu.cursor_window].palette = 10;
    g_display_object_animated_pool[level->tutorial_menu.label_window].palette = 6;
    g_display_object_gs_image_pool[level->tutorial_menu.rows_image].palette = 2;
    g_display_object_animated_pool[level->tutorial_menu.cursor_window].sequence = DISPLAY_OBJECT_ANIM_CURSOR_PRESS;
    index = level->tutorial_menu.cursor_window;
    g_display_object_animated_pool[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;
}

/* Input step of the tutorial category menu: Circle opens the formation tutorials, the battle
 * tutorials or the topics (or leaves); Cross or Leave shows the parting prompt and fades out, back
 * to the title when opened from there; Select shows the row's help; Up and Down wrap. */
void tutorial_update_menu(menu_stack_record_t* level) {
    u32 buttons;

    if (g_display_object_gs_image_pool[level->tutorial_menu.rows_image].flags & DISPLAY_OBJECT_POP_IN) {
        return;
    }

    if (g_world_map_flags & WORLD_MAP_FLAG_INPUT_BLOCKED) {
        if (level->tutorial_menu.mode == MENU_STACK_WINDOW_MODE_FADE_OR_HELP
            && !(g_world_map_flags & WORLD_MAP_FLAG_FADING)) {
            level->tutorial_menu.mode = MENU_STACK_WINDOW_MODE_LEAVE_WAIT;
            world_map_clear_image_buffers(1);
        }
        if (level->tutorial_menu.mode == MENU_STACK_WINDOW_MODE_LEAVE_WAIT
            && thread_is_running(WORLD_MAP_THREAD_SLOT_MESSAGE) == 0) {
            if (!(g_world_map_flags & WORLD_MAP_FLAG_TITLE_TUTORIAL) || g_music_queue.count == 0) {
                g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED;
                display_object_set_queues_enabled(1);
                g_menu_stack_depth--;
                g_world_map_flags &= ~(WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE | WORLD_MAP_FLAG_HIDE_CALENDAR_DATE
                    | WORLD_MAP_FLAG_HIDE_LOCATION_LABEL);
                menu_stack_dispatch_suspend();
                if (g_world_map_flags & WORLD_MAP_FLAG_TITLE_TUTORIAL) {
                    g_world_map_flags = (g_world_map_flags ^ (WORLD_MAP_FLAG_RUNNING | WORLD_MAP_FLAG_TITLE_TUTORIAL))
                        | WORLD_MAP_FLAG_RETURN_TO_TITLE;
                    return;
                }
                world_map_start_fade(WORLD_MAP_FADE_REDRAW_MAP, 16);
                world_map_open_menu_level();
            }
        }
        return;
    }

    if (level->tutorial_menu.mode == MENU_STACK_WINDOW_MODE_LEAVE_MESSAGE) {
        if (g_world_map_input_new_button_presses & (PSX_PAD_CIRCLE | PSX_PAD_CROSS)) {
            level->tutorial_menu.mode = MENU_STACK_WINDOW_MODE_FADE_OR_HELP;
            thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, 0, -1, 0);
            g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
            world_map_start_fade(WORLD_MAP_FADE_OUT, 16);
            if (g_world_map_flags & WORLD_MAP_FLAG_TITLE_TUTORIAL) {
                music_queue_add(MUSIC_QUEUE_COMMAND_FADE_OUT, 0x10);
                music_queue_add(MUSIC_QUEUE_COMMAND_UNLOAD, 0);
            } else {
                music_queue_start_track(MUSIC_QUEUE_TRACK(1, MUSIC_WORLD_MAP));
            }
            g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_TUTORIAL].selected_index = 0;
        }
        return;
    }

    if (g_music_queue.count != 0) {
        return;
    }

    buttons = g_world_map_input_new_button_presses;
    if (buttons & PSX_PAD_CROSS) {
        sound_play_effect(SOUND_SFX_CANCEL);
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_TUTORIAL_PROMPT, 0);
        level->tutorial_menu.mode = MENU_STACK_WINDOW_MODE_LEAVE_MESSAGE;
        g_display_object_animated_count -= 2;
        g_display_object_image_count--;
        g_display_object_queue_count -= 3;
        return;
    }

    if (buttons & PSX_PAD_SELECT) {
        tutorial_suspend_menu(level);
        menu_stack_open_message(
            HELP_TEXT_ID_FORMATION_TUTORIALS + level->tutorial_menu.entries[level->tutorial_menu.selected_entry], 1);
        return;
    }

    if (buttons & PSX_PAD_CIRCLE) {
        sound_play_effect(SOUND_SFX_CONFIRM);
        g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_TUTORIAL].selected_index
            = level->tutorial_menu.selected_entry;
        switch (level->tutorial_menu.entries[level->tutorial_menu.selected_entry]) {
        case TUTORIAL_MENU_ROW_FORMATION:
            tutorial_suspend_menu(level);
            g_display_object_animated_pool[level->tutorial_menu.cursor_window].sequence
                = DISPLAY_OBJECT_ANIM_CURSOR_PRESS;
            open_formation_list();
            return;
        case TUTORIAL_MENU_ROW_BATTLE:
            tutorial_suspend_menu(level);
            g_display_object_animated_pool[level->tutorial_menu.cursor_window].sequence
                = DISPLAY_OBJECT_ANIM_CURSOR_PRESS;
            open_battle_list();
            return;
        case TUTORIAL_MENU_ROW_TOPICS:
            message_load_block_if_changed(MESSAGE_BLOCK_TUTORIAL_TOPICS);
            tutorial_suspend_menu(level);
            g_display_object_animated_pool[level->tutorial_menu.cursor_window].sequence
                = DISPLAY_OBJECT_ANIM_CURSOR_PRESS;
            tutorial_open_topic_list();
            return;
        case TUTORIAL_MENU_ROW_LEAVE:
            thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_TUTORIAL_PROMPT, 0);
            level->tutorial_menu.mode = MENU_STACK_WINDOW_MODE_LEAVE_MESSAGE;
            g_display_object_animated_count -= 2;
            g_display_object_image_count--;
            g_display_object_queue_count -= 3;
            return;
        }
        return;
    }

    if (input_update_repeat(PSX_PAD_UP) != 0) {
        if (level->tutorial_menu.selected_entry != 0) {
            g_display_object_animated_pool[level->tutorial_menu.cursor_window].position.y -= 16;
            level->tutorial_menu.selected_entry--;
        } else {
            g_display_object_animated_pool[level->tutorial_menu.cursor_window].position.y
                += (level->tutorial_menu.entry_count - 1) * 16;
            level->tutorial_menu.selected_entry = level->tutorial_menu.entry_count - 1;
        }
        sound_play_effect(SOUND_SFX_CURSOR_MOVE);
    }

    if (input_update_repeat(PSX_PAD_DOWN) != 0) {
        if (level->tutorial_menu.selected_entry < level->tutorial_menu.entry_count - 1) {
            g_display_object_animated_pool[level->tutorial_menu.cursor_window].position.y += 16;
            level->tutorial_menu.selected_entry++;
        } else {
            g_display_object_animated_pool[level->tutorial_menu.cursor_window].position.y
                -= (level->tutorial_menu.entry_count - 1) * 16;
            level->tutorial_menu.selected_entry = 0;
        }
        sound_play_effect(SOUND_SFX_CURSOR_MOVE);
    }
}

/* Opens the list of the seven formation tutorials (TEXT_ID_TUTORIAL_NAME_BASE
 * + row), a row drawn in text color 8 once its bit of
 * g_tutorial_progress_masks.formation shows it was viewed, at (84, 80),
 * 140 wide, and pushes MENU_STACK_LEVEL_TUTORIAL_FORMATION_LIST. */
static void open_formation_list(void) {
    window_panel_layout_t layout;
    point32_t origin;
    s32 i;
    s32 count;
    s32 record_index;

    for (i = 0; i < TUTORIAL_FORMATION_COUNT; i++) {
        g_menu_stack_entry_values[i] = i + TEXT_ID_TUTORIAL_NAME_BASE;
        if (bits_test(&g_tutorial_progress_masks.formation, i) != 0) {
            g_menu_stack_row_text_colors[i] = 8;
        } else {
            g_menu_stack_row_text_colors[i] = 0;
        }
    }
    count = i;
    g_menu_stack_records[g_menu_stack_depth].panel.entry_count = i;
    if (count < 8) {
        i = count;
    } else {
        i = 8;
    }
    layout.text_width = 140;
    origin.x = 84;
    layout.visible_rows = i;
    origin.y = 80;
    menu_stack_restore_cursor(MENU_STACK_CURSOR_SLOT_FORMATION_TUTORIALS, count, i);
    window_start_panel_thread(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL,
        g_menu_stack_records[g_menu_stack_depth].panel.entry_count, &layout, &origin);
    record_index = g_menu_stack_depth;
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
    g_menu_stack_ot_offset = 9;
    g_menu_stack_records[record_index].panel.result = 0;
    g_menu_stack_types[record_index] = MENU_STACK_LEVEL_TUTORIAL_FORMATION_LIST;
    g_menu_stack_depth = record_index + 1;
}

/* Resume handler of the formation tutorials list: block Circle, Cross and Select from the WORLD
 * menu frame again. */
void tutorial_resume_formation_list(menu_stack_record_t* unused_level) {
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
}

/* Withholds every button from the WORLD menu frame while the next menu level
 * runs. The caller hands in its menu level; the target reads no argument. */
void tutorial_suspend_formation_list(menu_stack_record_t* unused_level) {
    g_menu_blocked_buttons = -1;
}

/* Input step of the formation tutorials list (HELP_TEXT_ID_FORMATION_TUTORIALS). Circle
 * fades the screen out and closes the panel; once it has closed the level
 * moves to result 2, turns the display off and closes the message box. When
 * that has ended, the tutorial is marked viewed in
 * g_tutorial_progress_masks.formation, the menu brightness is restored, WORLD's
 * formation screen runs the tutorial, and a screen transition brings the
 * list back. */
void tutorial_update_formation_list_input(menu_stack_record_t* level) {
    if (level->panel.result == 2) {
        if (thread_is_running(WORLD_MAP_THREAD_SLOT_MESSAGE) == 0) {
            bits_set_value(&g_tutorial_progress_masks.formation, g_window_panel_render_state.selected_index, 1);
            menu_screen_set_brightness(0x80, 0x80, 0x80);
            formation_run_tutorial(g_window_panel_render_state.selected_index);
            g_menu_stack_ot_offset = 1;
            g_menu_blocked_buttons = 0;
            g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED | WORLD_MAP_FLAG_DISPLAY_OFF;
            g_menu_stack_depth--;
            world_map_open_screen_transition(MENU_STACK_LEVEL_TUTORIAL_FORMATION_LIST, 0, 0);
        }
        return;
    }

    if (g_world_map_flags & WORLD_MAP_FLAG_FADING) {
        return;
    }

    if ((g_world_map_flags & WORLD_MAP_FLAG_INPUT_BLOCKED)
        && thread_is_running(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL) == 0) {
        if (level->panel.result != 0) {
            menu_stack_store_cursor(MENU_STACK_CURSOR_SLOT_FORMATION_TUTORIALS);
            level->panel.result = 2;
            g_world_map_flags |= WORLD_MAP_FLAG_DISPLAY_OFF;
            thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, 0, -1, 0);
            return;
        }
        g_menu_stack_ot_offset = 1;
        g_menu_blocked_buttons = 0;
        g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED;
        g_menu_stack_depth--;
        menu_stack_clear_cursor(MENU_STACK_CURSOR_SLOT_FORMATION_TUTORIALS);
        menu_stack_dispatch_resume();
        return;
    }

    if (g_world_map_input_new_button_presses & PSX_PAD_CROSS) {
        sound_play_effect(SOUND_SFX_CANCEL);
        level->panel.result = 0;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_SELECT) && level->panel.entry_count != 0) {
        tutorial_suspend_formation_list(level);
        menu_stack_open_message(HELP_TEXT_ID_FORMATION_TUTORIALS, 1);
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_CIRCLE) && level->panel.entry_count != 0) {
        sound_play_effect(SOUND_SFX_CONFIRM);
        level->panel.result = 1;
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        world_map_start_fade(WORLD_MAP_FADE_OUT, 16);
    }
}

/* Opens the list of the eight battle tutorials (TEXT_ID_TUTORIAL_NAME_BASE +
 * 16 + row), a row drawn in text color 8 once its bit of
 * g_tutorial_progress_masks.battle shows it was viewed, at (84, 80),
 * 140 wide, and pushes MENU_STACK_LEVEL_TUTORIAL_BATTLE_LIST. Sibling of
 * open_formation_list. */
static void open_battle_list(void) {
    window_panel_layout_t layout;
    point32_t origin;
    s32 i;
    s32 count;
    s32 record_index;

    for (i = 0; i < TUTORIAL_BATTLE_COUNT; i++) {
        g_menu_stack_entry_values[i] = i + TEXT_ID_TUTORIAL_NAME_BASE + 16;
        if (bits_test(&g_tutorial_progress_masks.battle, i) != 0) {
            g_menu_stack_row_text_colors[i] = 8;
        } else {
            g_menu_stack_row_text_colors[i] = 0;
        }
    }
    count = i;
    g_menu_stack_records[g_menu_stack_depth].panel.entry_count = i;
    if (count < 8) {
        i = count;
    } else {
        i = 8;
    }
    layout.text_width = 140;
    origin.x = 84;
    layout.visible_rows = i;
    origin.y = 80;
    menu_stack_restore_cursor(MENU_STACK_CURSOR_SLOT_BATTLE_TUTORIALS, count, i);
    window_start_panel_thread(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL,
        g_menu_stack_records[g_menu_stack_depth].panel.entry_count, &layout, &origin);
    record_index = g_menu_stack_depth;
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
    g_menu_stack_ot_offset = 9;
    g_menu_stack_records[record_index].panel.result = 0;
    g_menu_stack_types[record_index] = MENU_STACK_LEVEL_TUTORIAL_BATTLE_LIST;
    g_menu_stack_depth = record_index + 1;
}

/* Resume handler of the battle tutorial list: block Circle, Cross and Select from the WORLD menu
 * frame again. */
void tutorial_resume_battle_list(menu_stack_record_t* unused_level) {
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
}

/* Withhold every button from the WORLD menu frame while a level opened from the battle tutorial
 * list runs. */
void tutorial_suspend_battle_list(menu_stack_record_t* unused_level) {
    g_menu_blocked_buttons = -1;
}

/* Input step of the battle tutorials list, which plays the chosen tutorial as
 * an event.
 *
 * Cross and Circle close the panel and record the choice; Circle also fades
 * the screen out, and Select on a non-empty list opens HELP_TEXT_ID_BATTLE_TUTORIALS.
 * Once input is blocked and the fade is over, a cancel pops the level and a
 * choice turns the display off, closes the message box and moves to result 2.
 * When the message box has gone, the tutorial is marked viewed in
 * g_tutorial_progress_masks.battle, its event is set as
 * SCRIPT_VAR_CURRENT_EVENT (with SCRIPT_VAR_EVENT_REPLAY set, so it leaves
 * the story's progress alone), the list cursor and weather are saved, and
 * the world loop ends with WORLD_MAP_FLAG_TUTORIAL_EVENT. */
void tutorial_update_battle_list_input(menu_stack_record_t* level) {
    if (level->panel.result == 2) {
        if (thread_is_running(WORLD_MAP_THREAD_SLOT_MESSAGE) == 0) {
            bits_set_value(&g_tutorial_progress_masks.battle, g_window_panel_render_state.selected_index, 1);
            script_variable_set(SCRIPT_VAR_EVENT_REPLAY, 1);
            script_variable_set(
                SCRIPT_VAR_CURRENT_EVENT, s_tutorial_battle_event_ids[g_window_panel_render_state.selected_index]);
            menu_stack_store_cursor(MENU_STACK_CURSOR_SLOT_BATTLE_TUTORIALS);
            g_brave_story_saved_list_cursor_state = g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BATTLE_TUTORIALS];
            g_world_map_flags = (g_world_map_flags | WORLD_MAP_FLAG_TUTORIAL_EVENT) ^ WORLD_MAP_FLAG_RUNNING;
            g_brave_story_saved_weather_variable = script_variable_get(SCRIPT_VAR_WEATHER);
        }
        return;
    }

    if ((g_world_map_flags & WORLD_MAP_FLAG_INPUT_BLOCKED) && !(g_world_map_flags & WORLD_MAP_FLAG_FADING)) {
        if (level->panel.result != 0) {
            g_world_map_flags |= WORLD_MAP_FLAG_DISPLAY_OFF;
            thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, 0, -1, 0);
            level->panel.result = 2;
            return;
        }
        g_menu_stack_ot_offset = 1;
        g_menu_blocked_buttons = 0;
        g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED;
        g_menu_stack_depth--;
        menu_stack_clear_cursor(MENU_STACK_CURSOR_SLOT_BATTLE_TUTORIALS);
        menu_stack_dispatch_resume();
        return;
    }

    if (g_world_map_input_new_button_presses & PSX_PAD_CROSS) {
        sound_play_effect(SOUND_SFX_CANCEL);
        level->panel.result = 0;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_SELECT) && level->panel.entry_count != 0) {
        tutorial_suspend_battle_list(level);
        menu_stack_open_message(HELP_TEXT_ID_BATTLE_TUTORIALS, 1);
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_CIRCLE) && level->panel.entry_count != 0) {
        sound_play_effect(SOUND_SFX_CONFIRM);
        level->panel.result = 1;
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        world_map_start_fade(WORLD_MAP_FADE_OUT, 16);
    }
}
