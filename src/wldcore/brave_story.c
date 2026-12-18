/* The Brave Story and the screens around it: the sound-novel reader a treasure opens, with its quit
 * prompt and reading history; the discovered Unexplored Lands and Treasures; the spinning or fading
 * transition from the world map into an event; the Brave Story main menu with its Record and Person
 * lists and detail pages; the Tutorial's topic list and pages; and the Propositions section, with
 * dispatched work, participants and completed histories. */

#include "fft/world/brave_story.h"
#include "fft/game/ability.h"
#include "fft/game/battle_unit.h"
#include "fft/game/item.h"
#include "fft/game/skillset.h"
#include "fft/gfx/display_object.h"
#include "fft/gfx/gfx.h"
#include "fft/gfx/portrait.h"
#include "fft/menu/help.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_screen.h"
#include "fft/party/formation.h"
#include "fft/party/unit_panel.h"
#include "fft/script/script_variable.h"
#include "fft/sys/file.h"
#include "fft/sys/input.h"
#include "fft/sys/music.h"
#include "fft/sys/sound.h"
#include "fft/sys/suzuki.h"
#include "fft/sys/thread.h"
#include "fft/text/message.h"
#include "fft/text/text.h"
#include "fft/world/calendar.h"
#include "fft/world/menu_stack.h"
#include "fft/world/menu_stack_records.h"
#include "fft/world/novel.h"
#include "fft/world/proposition.h"
#include "fft/world/save.h"
#include "fft/world/tutorial.h"
#include "fft/world/window.h"
#include "fft/world/world_map.h"
#include "psx/libc.h"
#include "psx/libgpu.h"
#include "psx/libgs.h"
#include "psx/libgte.h"
#include "psx/pad.h"
#include "psx/types.h"

static void open_quit_menu(void);
static void restore_hud(void);
static void open_history(void);
static void draw_history_entry(novel_history_level_t* level, s32 index);
static void open_land_detail(s32 value);
static s32 update_picture_dissolve(GsIMAGE* image, s32 step);
static void open_reading_choice(s32 treasure_id);
static void build_menu_rows(void);
static void open_event_list(void);
static void open_person_list(void);
static void open_person_detail(s32 value);
static void open_topic(s32 topic);
static void open_propositions_level(void);
static void open_advancing_list(void);
static void open_participant_list(s32 proposition);
static void open_participant_detail(s32 proposition, s32 participant);
static void open_work_history(void);
static void open_work_history_entry(s32 value);

/* tables */

static u8 s_novel_quit_help_text_ids[4] = { 56, 79, 197, 201 };

u8 g_unexplored_land_picture_sets[16] = { 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32 };

u8 g_treasure_picture_sets[48] = { 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 53, 51, 52, 50,
    54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 64, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 0 };

static u8 s_treasure_sound_novel_ids[48] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 233 };

static u8 s_brave_story_help_text_ids[8] = { 143, 85, 86, 87, 88, 31, 134, 60 };

unit_panel_thread_t g_unit_panel_banner_params = { { 0, 0 }, 0, 0, 0 };

unit_panel_thread_t g_unit_panel_panel_params = { { 0, 0 }, 0, 0, 0 };

unit_panel_thread_t g_unit_panel_numbers_params = { { 0, 0 }, 0, 0, 0 };

/* sound novel reader */

extern point32_t g_hud_saved_value_position;

/* g_novel_reading.text_history[0] as a scalar for the Quit shuffle: the member access shares one
 * address register between the load and the -1 store, where the target addresses each directly. */
extern s16 g_novel_history_0;

/*
 * Pushes the sound-novel menu level (MENU_STACK_LEVEL_SOUND_NOVEL).
 * `treasure_id` is kept in the level and names the treasure detail reopened
 * when the novel ends; the novel read is the one in
 * g_novel_selected.
 *
 * Hides the context value display, clears VRAM and the scratch buffer, and
 * appends the level's display objects, all hidden: the two button prompts,
 * the VRAM strip record and the overlay. It then appends the novel's sound
 * effect data, restores any saved reading state into the first render record
 * (novel_restore_reading), blocks Cross, Square and Select
 * for the menu and starts the screen fade.
 */
static void open_novel_reader(s32 treasure_id) {
    RECT bounds;
    point32_t origin;
    display_object_animated_t* window1;
    display_object_animated_t* window2;
    display_object_animated_t* window4;
    s32 bar_render;
    s32 index;
    point32_t* pos1;
    point32_t* pos2;
    point32_t* pos3;
    point32_t* pos4;
    point32_t* render_pos;

    /* Held from entry: with every saved register taken, reload rematerializes
     * the constant beside its one use, which is the target's la placement. */
    render_pos = &g_display_object_gs_image_pool[0].position;
    g_hud_saved_value_position = g_hud_value_position;
    g_world_map_flags |= WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE;
    world_map_clear_image_buffers(1);
    g_menu_stack_records[g_menu_stack_depth].novel.treasure_id = treasure_id;

    bar_render = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);

    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].novel.quit_prompt_window = index;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_SOUND_NOVEL_START_BUTTON;
    window1 = &g_display_object_animated_pool[index];
    window1->priority = 10;
    g_display_object_animated_pool[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;
    g_display_object_animated_pool[index].flags |= DISPLAY_OBJECT_HIDDEN;
    pos1 = &g_display_object_animated_pool[index].position;
    pos1->x = -122;
    pos1->y = 96;
    g_display_object_animated_pool[index].palette = 10;

    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].novel.history_prompt_window = index;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_SOUND_NOVEL_SQUARE_BUTTON;
    g_display_object_animated_pool[index].priority = 10;
    g_display_object_animated_pool[index].flags |= DISPLAY_OBJECT_HIDDEN;
    window2 = &g_display_object_animated_pool[index];
    window2->anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;
    pos2 = &g_display_object_animated_pool[index].position;
    pos2->x = 66;
    pos2->y = 96;
    g_display_object_animated_pool[index].palette = 10;

    index = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].novel.brightness_image = index;
    bounds.x = 484;
    bounds.y = 488;
    bounds.w = 32;
    bounds.h = 8;
    origin.x = 32;
    origin.y = 488;
    display_object_init_image(index, bounds, origin, 0);
    pos3 = (point32_t*)((u8*)render_pos + index * sizeof(display_object_gs_image_t));
    pos3->x = 52;
    pos3->y = 85;
    g_display_object_gs_image_pool[index].priority = 8;
    g_display_object_gs_image_pool[index].flags |= DISPLAY_OBJECT_HIDDEN | DISPLAY_OBJECT_UNTINTED;

    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].novel.brightness_overlay_window = index;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_SOUND_NOVEL_OVERLAY;
    g_display_object_animated_pool[index].priority = 8;
    g_display_object_animated_pool[index].flags |= DISPLAY_OBJECT_HIDDEN | DISPLAY_OBJECT_UNTINTED;
    window4 = &g_display_object_animated_pool[index];
    window4->anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;
    pos4 = &g_display_object_animated_pool[index].position;
    pos4->x = 84;
    pos4->y = 88;
    g_display_object_animated_pool[index].palette = 0;

    suzuki_sound_append_resource(g_novel_sound_resource);
    novel_restore_reading(bar_render);
    g_menu_blocked_buttons = PSX_PAD_CROSS | PSX_PAD_SQUARE | PSX_PAD_SELECT;
    g_menu_stack_ot_offset = 9;
    g_world_map_fade.priorities[0] = 8;
    g_world_map_fade.flags[1] |= WORLD_MAP_FADE_BOX_VISIBLE;
    g_menu_stack_records[g_menu_stack_depth].novel._unread_20 = 1;
    g_menu_stack_records[g_menu_stack_depth].novel.countdown = 9999;
    g_menu_stack_records[g_menu_stack_depth].novel.fade_timer = 0;
    g_menu_stack_records[g_menu_stack_depth].novel.phase = NOVEL_PHASE_RUN;
    g_menu_stack_types[g_menu_stack_depth] = MENU_STACK_LEVEL_SOUND_NOVEL;
    g_menu_stack_depth++;
    world_map_start_fade(0, 16);
}

/* Resume handler of the sound novel level: reload the saved background set, show the picture again
 * (and the side windows when the script left them visible) and resume the message thread. */
void novel_resume_reader(menu_stack_record_t* level) {
    s16 set = g_novel_reading.background_set;

    if (set != -1) {
        world_map_load_background_picture_set(set);
        file_wait_pending();
    }
    g_display_object_gs_image_pool[g_novel_reading.picture_render_index].flags &= ~DISPLAY_OBJECT_BLANK;
    if (g_novel_reading.state_flags & NOVEL_STATE_PARENT_WINDOWS_VISIBLE) {
        g_display_object_animated_pool[level->novel.quit_prompt_window].flags &= ~DISPLAY_OBJECT_HIDDEN;
        g_display_object_animated_pool[level->novel.history_prompt_window].flags &= ~DISPLAY_OBJECT_HIDDEN;
    }
    thread_resume(WORLD_MAP_THREAD_SLOT_MESSAGE);
}

/* The s_level_suspend_handlers entry of MENU_STACK_LEVEL_SOUND_NOVEL: nothing to suspend. */
void novel_suspend_reader(menu_stack_record_t* unused_level) {
}

/*
 * Per-frame step of the sound novel (MENU_STACK_LEVEL_SOUND_NOVEL).
 *
 * It runs the novel's script until it yields (novel_run_script).
 * L1 and R1 raise and lower the screen brightness, showing the brightness bar
 * for 60 frames. While the message box waits for a button: Select opens help
 * HELP_TEXT_ID_NOVEL_READER, Start (with the side windows up) opens the Quit/Continue
 * menu and holding Square opens the text history after 8 frames. When the
 * script ends the message box is stopped and the music and screen fade out;
 * then (END) the level's records are released and a screen transition reopens
 * the treasure detail the novel was started from.
 *
 * The unused array reproduces the target's 0x40-byte frame.
 */
void novel_update_reader(menu_stack_record_t* level) {
    s32 unused[2]; /* unreferenced; measured: keeps the target's stack frame */
    world_map_fade_t* fade;
    u32 buttons;
    s32 width;
    s32 window;
    u16 shade;

    if ((g_world_map_flags & WORLD_MAP_FLAG_INPUT_BLOCKED) && !(g_world_map_flags & WORLD_MAP_FLAG_FADING)) {
        switch (level->novel.phase) {
        case NOVEL_PHASE_OPEN_HISTORY:
            if (level->novel.countdown == 0) {
                g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED;
                open_history();
                return;
            }
            level->novel.countdown--;
            return;
        case NOVEL_PHASE_END:
            if (thread_is_running(WORLD_MAP_THREAD_SLOT_MESSAGE) != 0) {
                return;
            }
            g_menu_blocked_buttons = 0;
            g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED;
            restore_hud();
            fade = &g_world_map_fade;
            g_world_map_fade.priorities[0] = 15;
            g_world_map_fade.flags[1] = 0;
            g_display_object_animated_count -= 3;
            g_display_object_image_count -= 2;
            g_display_object_queue_count -= 5;
            g_menu_stack_depth--;
            fade->flags[0] = (fade->flags[0] & ~WORLD_MAP_FADE_BOX_VISIBLE) | WORLD_MAP_FADE_OUT;
            sound_stop_all_sfx();
            suzuki_sound_remove_resource(g_novel_sound_resource);
            novel_reset_selected_reading(g_novel_selected);
            g_novel_countdown_frames = 0;
            world_map_open_screen_transition(MENU_STACK_LEVEL_BRAVE_STORY_TREASURE, level->novel.treasure_id, 0);
            return;
        }
    }

    if (g_novel_reading.state_flags & NOVEL_STATE_END) {
        return;
    }

    if (novel_run_script() != 0) {
        if (g_input_current_buttons & (PSX_PAD_L1 | PSX_PAD_R1)) {
            if (g_input_current_buttons & PSX_PAD_L1) {
                if (g_novel_reading.brightness < 0xFF) {
                    g_novel_reading.brightness++;
                }
            }
            if (g_input_current_buttons & PSX_PAD_R1) {
                if (g_novel_reading.brightness != 0) {
                    g_novel_reading.brightness--;
                }
            }
            shade = g_novel_reading.brightness;
            g_world_map_fade.boxes[1].r = shade;
            g_world_map_fade.boxes[1].g = shade;
            g_world_map_fade.boxes[1].b = shade;
            level->novel.fade_timer = 60;
        }

        if (level->novel.fade_timer != 0) {
            g_display_object_gs_image_pool[level->novel.brightness_image].flags &= ~DISPLAY_OBJECT_HIDDEN;
            g_display_object_animated_pool[level->novel.brightness_overlay_window].flags &= ~DISPLAY_OBJECT_HIDDEN;
            width = 256 - g_novel_reading.brightness;
            g_display_object_gs_image_pool[level->novel.brightness_image].bounds.w = width / 4;
            level->novel.fade_timer--;
        } else {
            g_display_object_gs_image_pool[level->novel.brightness_image].flags |= DISPLAY_OBJECT_HIDDEN;
            g_display_object_animated_pool[level->novel.brightness_overlay_window].flags |= DISPLAY_OBJECT_HIDDEN;
        }

        if (menu_screen_is_dialog_waiting() != 0) {
            buttons = g_world_map_input_new_button_presses;
            if (buttons & PSX_PAD_CIRCLE) {
                return;
            }
            g_display_object_animated_pool[level->novel.quit_prompt_window].palette
                = g_display_object_animated_pool[level->novel.history_prompt_window].palette = 0;
            if (buttons & PSX_PAD_SELECT) {
                menu_stack_open_message(HELP_TEXT_ID_NOVEL_READER, 1);
                return;
            }
            if ((buttons & PSX_PAD_START) && (g_novel_reading.state_flags & NOVEL_STATE_PARENT_WINDOWS_VISIBLE)
                && !(g_novel_reading.state_flags & NOVEL_STATE_WHITE_OVERLAY)) {
                g_display_object_animated_pool[level->novel.quit_prompt_window].sequence
                    = DISPLAY_OBJECT_ANIM_SOUND_NOVEL_START_BUTTON_PRESS;
                g_display_object_animated_pool[level->novel.quit_prompt_window].frame_index
                    = g_display_object_animated_pool[level->novel.quit_prompt_window].anim_counter = 0;
                level->novel.fade_timer = 0;
                g_display_object_gs_image_pool[level->novel.brightness_image].flags |= DISPLAY_OBJECT_HIDDEN;
                g_display_object_animated_pool[level->novel.brightness_overlay_window].flags |= DISPLAY_OBJECT_HIDDEN;
                open_quit_menu();
                return;
            }
            if ((g_input_current_buttons & PSX_PAD_SQUARE)
                && (g_novel_reading.state_flags & NOVEL_STATE_PARENT_WINDOWS_VISIBLE)
                && g_novel_reading.text_history[3] != -1) {
                g_display_object_animated_pool[level->novel.history_prompt_window].sequence
                    = DISPLAY_OBJECT_ANIM_SOUND_NOVEL_SQUARE_BUTTON_PRESS;
                window = level->novel.history_prompt_window;
                g_display_object_animated_pool[window].anim_counter = 0;
                g_display_object_animated_pool[window].frame_index = 0;
                level->novel.fade_timer = 0;
                g_display_object_gs_image_pool[level->novel.brightness_image].flags |= DISPLAY_OBJECT_HIDDEN;
                g_display_object_animated_pool[level->novel.brightness_overlay_window].flags |= DISPLAY_OBJECT_HIDDEN;
                g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
                level->novel.phase = NOVEL_PHASE_OPEN_HISTORY;
                level->novel.countdown = 8;
            }
        } else {
            g_display_object_animated_pool[level->novel.quit_prompt_window].palette
                = g_display_object_animated_pool[level->novel.history_prompt_window].palette = 10;
        }
    } else {
        if (thread_is_running(WORLD_MAP_THREAD_SLOT_MESSAGE) != 0) {
            menu_screen_thread_request_stop(WORLD_MAP_THREAD_SLOT_MESSAGE);
        }
        music_queue_add(MUSIC_QUEUE_COMMAND_FADE_OUT, 0x20);
        sound_stop_all_sfx();
        level->novel.phase = NOVEL_PHASE_END;
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
        if (!(g_novel_reading.state_flags & NOVEL_STATE_WHITE_OVERLAY)) {
            world_map_start_fade(WORLD_MAP_FADE_OUT, 16);
        }
    }
}

/* Pushes the sound novel's Quit/Continue menu (MENU_STACK_LEVEL_SOUND_NOVEL_QUIT):
 * the cursor and side label windows and a 60 x 48 TEXT_ID_QUIT_CONTINUE
 * record at (-30, -24), with the windows placed on it. Blocks every
 * button, shows the fade box black (the step dims the screen with it) and
 * starts on Quit with no fade.
 *
 * The level is written through the novel_quit member of the stack-record
 * union; union field access keeps the target's per-field `$at` bases. The
 * fade state is written through a pointer, which keeps the
 * target's register base for the offset-0 32-bit flags. The unused array
 * preserves the target's 0x68-byte frame. */
static void open_quit_menu(void) {
    RECT bounds;
    u8 unused[0x28];
    point32_t* base;
    s32 index;
    s32 depth;
    world_map_fade_t* fade;

    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].novel_quit.cursor_window = index;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_CURSOR_IDLE;
    g_display_object_animated_pool[index].priority = 8;
    g_display_object_animated_pool[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;
    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].novel_quit.second_window = index;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_LIST_SIDE_LABEL;
    g_display_object_animated_pool[index].priority = 8;
    g_display_object_animated_pool[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;
    index = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].novel_quit.render_index = index;
    bounds.x = 128;
    bounds.w = 60;
    bounds.h = 48;
    bounds.y = 0;
    window_init_text_record(index, bounds, 0, TEXT_ID_QUIT_CONTINUE, g_window_image_buffer);
    base = &g_display_object_gs_image_pool[index].position;
    g_display_object_gs_image_pool[index].priority = 8;
    depth = g_menu_stack_depth;
    base->x = -(bounds.w / 2);
    base->y = -24;
    g_display_object_animated_pool[g_menu_stack_records[depth].novel_quit.cursor_window].position.x
        = g_display_object_gs_image_pool[index].position.x + 6;
    g_display_object_animated_pool[g_menu_stack_records[depth].novel_quit.cursor_window].position.y
        = g_display_object_gs_image_pool[index].position.y + 14;
    g_display_object_animated_pool[g_menu_stack_records[depth].novel_quit.second_window].position.x
        = g_display_object_gs_image_pool[index].position.x + 4;
    g_menu_blocked_buttons = -1;
    g_display_object_animated_pool[g_menu_stack_records[depth].novel_quit.second_window].position.y
        = g_display_object_gs_image_pool[index].position.y - 2;
    g_menu_stack_depth = depth + 1;
    fade = &g_world_map_fade;
    fade->boxes[0].r = 0;
    fade->boxes[0].g = 0;
    fade->boxes[0].b = 0;
    fade->flags[0] |= WORLD_MAP_FADE_BOX_VISIBLE;
    g_menu_stack_records[depth].novel_quit.choice = 0;
    g_menu_stack_records[depth].novel_quit._unread_18 = 0;
    g_menu_stack_records[depth].novel_quit.fade_in = 0;
    g_menu_stack_records[depth].novel_quit.fade_out = 0;
    g_menu_stack_types[depth] = MENU_STACK_LEVEL_SOUND_NOVEL_QUIT;
}

/* Resume handler of the Quit/Continue menu: default palettes and the idle
 * cursor again. */
void novel_resume_quit_menu(menu_stack_record_t* level) {
    s32 cursor_window = level->novel_quit.cursor_window;
    s32 second_window = level->novel_quit.second_window;
    s32 index;
    /* The original frame reserves eight unused bytes. */
    s32 scratch[2];

    g_display_object_gs_image_pool[level->novel_quit.render_index].palette = 0;
    g_display_object_animated_pool[second_window].palette = 0;
    g_display_object_animated_pool[cursor_window].palette = 0;
    g_display_object_animated_pool[level->novel_quit.cursor_window].sequence = DISPLAY_OBJECT_ANIM_CURSOR_IDLE;
    index = level->novel_quit.cursor_window;
    g_display_object_animated_pool[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;
}

/* Gray out the Quit/Continue menu (palettes 10, 6 and 2) and still its cursor
 * while a help message opens over it. */
void novel_suspend_quit_menu(menu_stack_record_t* level) {
    s32 index;

    g_display_object_animated_pool[level->novel_quit.cursor_window].palette = 10;
    g_display_object_animated_pool[level->novel_quit.second_window].palette = 6;
    g_display_object_gs_image_pool[level->novel_quit.render_index].palette = 2;
    g_display_object_animated_pool[level->novel_quit.cursor_window].sequence = DISPLAY_OBJECT_ANIM_CURSOR_STILL;
    index = level->novel_quit.cursor_window;
    g_display_object_animated_pool[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;
}

/* Step of the sound novel's Quit/Continue menu.
 *
 * The screen dims behind it: fade_in raises the black box by 8 a frame to
 * 0x60, and fade_out (set by Cross or Continue) lowers it again and pops the
 * level at 0. While no fade runs: Select opens the highlighted row's help
 * (s_novel_quit_help_text_ids), Up and Down toggle the rows,
 * and Circle on Quit stops the novel: input blocks, the menu's records go, the
 * message box stops and the music fades. The box then darkens to black; once
 * the message box has gone, the text history shifts down a slot (the cleared
 * first slot becomes -1), the play time display comes back and a screen
 * transition reopens the treasure detail.
 *
 * Every color store rereads the 32-bit fade value through a local: a direct
 * byte assignment directly from the fade field narrows the reload to `lbu`, while the
 * target keeps `lw`. The target stores the -1 history marker with a signed
 * `addiu`, so the first history slot is declared s16. The cursor
 * update needs the window pointer, the base_y local and a separate offset
 * local: that keeps base_y as the first `addu` operand and stops fold from
 * reassociating the +14. */
void novel_update_quit_menu(menu_stack_record_t* level) {
    u32 flags;
    u32 buttons;
    s32 value;
    s32 fade;
    s32 base;
    s32 offset;
    display_object_animated_t* record;
    s32 window;
    u16 first;

    if (level->novel_quit.fade_in < 0x60) {
        level->novel_quit.fade_in += 8;
        fade = level->novel_quit.fade_in;
        g_world_map_fade.boxes[0].r = fade;
        fade = level->novel_quit.fade_in;
        g_world_map_fade.boxes[0].g = fade;
        fade = level->novel_quit.fade_in;
        g_world_map_fade.boxes[0].b = fade;
    }

    if (level->novel_quit.fade_out != 0) {
        level->novel_quit.fade_out -= 8;
        fade = level->novel_quit.fade_out;
        g_world_map_fade.boxes[0].r = fade;
        fade = level->novel_quit.fade_out;
        g_world_map_fade.boxes[0].g = fade;
        fade = level->novel_quit.fade_out;
        g_world_map_fade.boxes[0].b = fade;
        if (level->novel_quit.fade_out <= 0) {
            g_menu_blocked_buttons = PSX_PAD_CROSS | PSX_PAD_SQUARE | PSX_PAD_SELECT;
            g_world_map_fade.flags[0] ^= WORLD_MAP_FADE_BOX_VISIBLE;
            g_display_object_animated_count -= 2;
            g_display_object_image_count--;
            g_display_object_queue_count -= 3;
            g_menu_stack_depth--;
            menu_stack_dispatch_resume();
        }
        return;
    }

    if (g_display_object_gs_image_pool[level->novel_quit.render_index].flags & DISPLAY_OBJECT_POP_IN) {
        return;
    }

    flags = g_world_map_flags;
    if (flags & WORLD_MAP_FLAG_FADING) {
        return;
    }

    if (flags & WORLD_MAP_FLAG_INPUT_BLOCKED) {
        if (level->novel_quit.fade_in < 0xFF) {
            level->novel_quit.fade_in += 8;
            if (level->novel_quit.fade_in >= 0x100) {
                level->novel_quit.fade_in = 0xFF;
            }
            fade = level->novel_quit.fade_in;
            g_world_map_fade.boxes[0].r = fade;
            fade = level->novel_quit.fade_in;
            g_world_map_fade.boxes[0].g = fade;
            fade = level->novel_quit.fade_in;
            g_world_map_fade.boxes[0].b = fade;
            return;
        }
        if (thread_is_running(WORLD_MAP_THREAD_SLOT_MESSAGE) != 0) {
            return;
        }
        g_world_map_brightness_rgb.r = 0;
        g_world_map_brightness_rgb.g = 0;
        g_world_map_brightness_rgb.b = 0;
        g_world_map_fade.flags[0] |= WORLD_MAP_FADE_OUT;
        first = g_novel_history_0;
        g_novel_history_0 = -1;
        g_menu_blocked_buttons = 0;
        g_novel_countdown_frames = 0;
        g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED;
        g_novel_reading.text_history[3] = g_novel_reading.text_history[2];
        g_novel_reading.text_history[2] = g_novel_reading.text_history[1];
        g_novel_reading.text_history[1] = first;
        restore_hud();
        g_world_map_fade.priorities[0] = 15;
        g_world_map_fade.flags[1] = 0;
        g_display_object_animated_count -= 3;
        g_display_object_image_count -= 2;
        g_display_object_queue_count -= 5;
        g_menu_stack_depth -= 2;
        suzuki_sound_remove_resource(g_novel_sound_resource);
        world_map_open_screen_transition(
            MENU_STACK_LEVEL_BRAVE_STORY_TREASURE, g_menu_stack_records[g_menu_stack_depth].novel.treasure_id, 0);
        return;
    }

    buttons = g_world_map_input_new_button_presses;
    if (buttons & PSX_PAD_CROSS) {
        level->novel_quit.fade_out = level->novel_quit.fade_in;
        return;
    }

    if (buttons & PSX_PAD_SELECT) {
        novel_suspend_quit_menu(level);
        menu_stack_open_text_window(
            s_novel_quit_help_text_ids[level->novel_quit.choice] | HELP_TEXT_ID_MENU_COMMAND_BASE, 1);
        return;
    }

    if (input_update_repeat(PSX_PAD_UP) != 0 || input_update_repeat(PSX_PAD_DOWN) != 0) {
        value = level->novel_quit.choice ^ 1;
        level->novel_quit.choice = value;
        record = &g_display_object_animated_pool[level->novel_quit.cursor_window];
        base = g_display_object_gs_image_pool[level->novel_quit.render_index].position.y;
        offset = value * 16 + 14;
        record->position.y = base + offset;
        sound_play_effect(SOUND_SFX_CURSOR_MOVE);
    }

    if (g_world_map_input_new_button_presses & PSX_PAD_CIRCLE) {
        g_display_object_animated_pool[level->novel_quit.cursor_window].sequence = DISPLAY_OBJECT_ANIM_CURSOR_PRESS;
        window = level->novel_quit.cursor_window;
        g_display_object_animated_pool[window].anim_counter = 0;
        g_display_object_animated_pool[window].frame_index = 0;
        if (level->novel_quit.choice == 0) {
            g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
            g_display_object_animated_count -= 2;
            g_display_object_image_count--;
            g_display_object_queue_count -= 3;
            if (thread_is_running(WORLD_MAP_THREAD_SLOT_MESSAGE) != 0) {
                menu_screen_thread_request_stop(WORLD_MAP_THREAD_SLOT_MESSAGE);
            }
            music_queue_add(MUSIC_QUEUE_COMMAND_FADE_OUT, 0x20);
            sound_stop_all_sfx();
            sound_play_effect(SOUND_SFX_CONFIRM);
            return;
        }
        level->novel_quit.fade_out = level->novel_quit.fade_in;
    }
}

/* Restore the saved HUD position and play-time fields, leaving the display hidden.
 * Cache the flags and time before publishing the display fields. */
static void restore_hud(void) {
    u32 flags;
    s32 hours;
    s32 minutes;
    s32 seconds;

    g_hud_value_position = g_hud_saved_value_position;
    g_hud_value_mode = HUD_VALUE_PLAY_TIME;
    g_hud_ot_priority = 1;
    flags = g_world_map_flags;
    hours = g_save_play_time_hours;
    minutes = g_save_play_time_minutes;
    seconds = g_save_play_time_seconds;
    g_world_map_flags = flags | WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE;
    g_hud_value = hours;
    g_hud_value_secondary = minutes;
    g_hud_value_tertiary = seconds;
}

/* Pushes the sound novel's text history (MENU_STACK_LEVEL_SOUND_NOVEL_HISTORY).
 *
 * Suspends the message box, appends the upper and lower scroll indicators
 * (the lower one hidden) and the 248 x 176 text panel, draws the newest
 * history entry (TEXT_ID_WORLD_MESSAGE_BASE + text_history[3]) centered in it,
 * and copies the four history entries (newest first) into the level. It also
 * grays the novel's Start button window, sets the picture to full brightness
 * and shows the black fade box for the dim. The upper indicator is hidden
 * when there is no older entry.
 *
 * The level is written through the novel_history member of the
 * stack-record union (as in open_quit_menu).
 *
 * Several spellings are load-bearing. `windows` holds the record base in a
 * saved register: the window positions are derived from it and the second
 * window's anim_counter store goes through it, while the other field stores use
 * the absolute `$at` form. The render position and color pointers reproduce
 * the target's shared render-record base. The history is read through a
 * pointer to its newest entry: the indexed reads count as in-struct
 * references, so the scheduler keeps each load after the preceding level
 * store. `top` and `depth` are separate locals for the target's register
 * assignment, and `unused` preserves the 0x50-byte frame. */
static void open_history(void) {
    RECT bounds;
    u8 unused[8]; /* unreferenced; measured: keeps the target's stack frame */
    display_object_animated_t* windows;
    display_object_position_stride_t* positions;
    point32_t* position;
    CVECTOR* colors;
    s16* newest;
    s32 index;
    s32 depth;
    s32 top;

    thread_suspend(WORLD_MAP_THREAD_SLOT_MESSAGE);

    windows = g_display_object_animated_pool;
    positions = (display_object_position_stride_t*)&windows->position;
    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].novel_history.upper_window = index;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_SOUND_NOVEL_HISTORY_UPPER;
    g_display_object_animated_pool[index].priority = 9;
    g_display_object_animated_pool[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;
    positions[index].x = 0;
    positions[index].y = -106;

    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].novel_history.lower_window = index;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_SOUND_NOVEL_HISTORY_LOWER;
    g_display_object_animated_pool[index].priority = 9;
    windows[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;
    g_display_object_animated_pool[index].flags |= DISPLAY_OBJECT_HIDDEN;
    positions[index].x = 0;
    positions[index].y = 94;

    index = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].novel_history.render_index = index;
    bounds.w = 248;
    bounds.h = 176;
    bounds.x = 0;
    bounds.y = 0;
    window_build_render_record_image(index, bounds, 1, g_window_image_buffer);
    position = &g_display_object_gs_image_pool[index].position;
    newest = &g_novel_reading.text_history[3];
    g_display_object_gs_image_pool[index].priority = g_menu_stack_ot_offset;
    position->x = -128;
    position->y = -100;
    g_display_object_gs_image_pool[index].clut.x = 960;
    g_display_object_gs_image_pool[index].clut.y = 498;
    novel_draw_history_text(index, *newest + TEXT_ID_WORLD_MESSAGE_BASE);

    g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth - 1].novel.quit_prompt_window].palette = 10;
    /* Direct record.color access changes the column base and instruction scheduling. */
    colors = &g_display_object_gs_image_pool->color;
    ((CVECTOR*)((u8*)colors + g_novel_reading.picture_render_index * sizeof(g_display_object_gs_image_pool[0])))->r
        = 0x80;
    ((CVECTOR*)((u8*)colors + g_novel_reading.picture_render_index * sizeof(g_display_object_gs_image_pool[0])))->g
        = 0x80;
    ((CVECTOR*)((u8*)colors + g_novel_reading.picture_render_index * sizeof(g_display_object_gs_image_pool[0])))->b
        = 0x80;
    g_world_map_fade.boxes[0].r = 0;
    g_world_map_fade.boxes[0].g = 0;
    g_world_map_fade.boxes[0].b = 0;
    g_world_map_fade.flags[0] |= WORLD_MAP_FADE_BOX_VISIBLE;

    top = g_menu_stack_depth;
    g_menu_stack_records[top].novel_history.scroll = 0;
    g_menu_stack_records[top].novel_history.newest_text_id = *newest;
    g_menu_stack_records[top].novel_history.text_ids[0] = newest[-1];
    g_menu_stack_records[top].novel_history.text_ids[1] = newest[-2];
    g_menu_blocked_buttons = -1;
    g_menu_stack_records[top].novel_history.text_ids[2] = newest[-3];
    if (g_menu_stack_records[top].novel_history.text_ids[0] == -1) {
        g_display_object_animated_pool[g_menu_stack_records[top].novel_history.upper_window].flags
            |= DISPLAY_OBJECT_HIDDEN;
    }

    depth = g_menu_stack_depth;
    g_menu_stack_records[depth].novel_history.phase = NOVEL_HISTORY_PHASE_DIM;
    g_menu_stack_records[depth].novel_history.step = 0;
    g_menu_stack_types[depth] = MENU_STACK_LEVEL_SOUND_NOVEL_HISTORY;
    g_menu_stack_depth = depth + 1;
}

/* Step of the sound novel's text history.
 *
 * DIM darkens the picture (g_novel_reading.picture_render_index)
 * and g_hud_color from 0x80 to 0x60 in five steps while the fade box
 * brightens. BROWSE scrolls the history with Up and Down, hiding each
 * indicator at its end, until Square is released. RESTORE runs the reverse
 * ramp and then, if g_novel_reading.text_id names a text,
 * clears the panel image (width * height / 8 32-bit values), redraws that
 * text into it past its choice marks, uploads it and clears the pending
 * sound, weather and music variables; it then pops the level and resumes the
 * message box.
 *
 * Load-bearing spellings: the nonzero phases are a switch nested under
 * `phase != 0`, matching the target's test order; each fade case holds
 * &g_novel_reading.picture_render_index in its own pointer local, and `shade` is shared between the
 * cases (a global pseudo, as in the target's $a2); the text box position is
 * read into `x`/`y` so the s32 point is loaded with `lw`; `unused` preserves
 * the 0x58-byte frame. */
void novel_update_history(menu_stack_record_t* level) {
    glyph_blit_t box;
    point32_t point;
    u8 unused[0x20];
    u32* image;
    s16* dim_picture;
    s16* restore_picture;
    s32 shade;
    s32 i;
    s32 text_id;
    s32 step;
    s32 depth;
    s32 x;
    s32 y;

    if (level->novel_history.phase != NOVEL_HISTORY_PHASE_BROWSE) {
        switch (level->novel_history.phase) {
        case NOVEL_HISTORY_PHASE_DIM:
            shade = 0x80 - level->novel_history.step * 8;
            dim_picture = &g_novel_reading.picture_render_index;
            g_display_object_gs_image_pool[*dim_picture].color.r = shade;
            g_display_object_gs_image_pool[*dim_picture].color.g = shade;
            g_display_object_gs_image_pool[*dim_picture].color.b = shade;
            g_hud_color.r = shade;
            g_hud_color.g = shade;
            g_hud_color.b = shade;
            shade = level->novel_history.step * 8;
            g_world_map_fade.boxes[0].r = shade;
            g_world_map_fade.boxes[0].g = shade;
            g_world_map_fade.boxes[0].b = shade;
            step = level->novel_history.step + 1;
            level->novel_history.step = step;
            if (step >= 5) {
                level->novel_history.step = 0;
                level->novel_history.phase = NOVEL_HISTORY_PHASE_BROWSE;
            }
            break;
        case NOVEL_HISTORY_PHASE_RESTORE:
            restore_picture = &g_novel_reading.picture_render_index;
            shade = level->novel_history.step * 0x10 + 0x40;
            g_display_object_gs_image_pool[*restore_picture].color.r = shade;
            g_display_object_gs_image_pool[*restore_picture].color.g = shade;
            g_display_object_gs_image_pool[*restore_picture].color.b = shade;
            g_hud_color.r = shade;
            g_hud_color.g = shade;
            g_hud_color.b = shade;
            shade = 0x20 - level->novel_history.step * 8;
            g_world_map_fade.boxes[0].r = shade;
            g_world_map_fade.boxes[0].g = shade;
            g_world_map_fade.boxes[0].b = shade;
            step = level->novel_history.step + 1;
            level->novel_history.step = step;
            if (step < 5) {
                break;
            }
            text_id = g_novel_reading.text_id;
            if (text_id != -1) {
                text_id += TEXT_ID_WORLD_MESSAGE_BASE;
                i = 0;
                image = g_window_image_buffer;
                point.x = 8;
                point.y = 8;
                while (i < g_display_object_gs_image_pool[level->novel_history.render_index].bounds.w
                        * g_display_object_gs_image_pool[level->novel_history.render_index].bounds.h / 8) {
                    i++;
                    *image++ = 0;
                }
                x = point.x;
                y = point.y;
                box.rect.x = x;
                box.rect.y = y;
                box.stride = g_display_object_gs_image_pool[level->novel_history.render_index].bounds.w;
                text_render_entry_past_choice_marks(text_id, g_window_image_buffer, &box);
                window_load_render_record_image(level->novel_history.render_index, g_window_image_buffer);
                script_variable_set(SCRIPT_VAR_PENDING_SOUND_EFFECT, 0);
                script_variable_set(SCRIPT_VAR_PENDING_WEATHER_SOUND, 0);
                script_variable_set(SCRIPT_VAR_PENDING_MUSIC_TRACK, 0);
            }
            level->novel_history.step = 0;
            level->novel_history.phase = NOVEL_HISTORY_PHASE_BROWSE;
            g_menu_blocked_buttons = PSX_PAD_CROSS | PSX_PAD_SQUARE | PSX_PAD_SELECT;
            g_world_map_fade.flags[0] ^= WORLD_MAP_FADE_BOX_VISIBLE;
            depth = g_menu_stack_depth;
            g_display_object_animated_count -= 2;
            g_display_object_image_count--;
            g_display_object_queue_count -= 3;
            g_menu_stack_depth = depth - 1;
            g_display_object_animated_pool[g_menu_stack_records[depth - 2].novel.quit_prompt_window].palette = 0;
            thread_resume(WORLD_MAP_THREAD_SLOT_MESSAGE);
            break;
        }
        return;
    }

    if (input_update_repeat(PSX_PAD_UP) != 0) {
        if (level->novel_history.scroll < 3 && level->novel_history.text_ids[level->novel_history.scroll] != -1) {
            draw_history_entry(&level->novel_history, 4);
            level->novel_history.scroll++;
            if (level->novel_history.scroll == 3 || level->novel_history.text_ids[level->novel_history.scroll] == -1) {
                g_display_object_animated_pool[level->novel_history.upper_window].flags |= DISPLAY_OBJECT_HIDDEN;
            } else {
                g_display_object_animated_pool[level->novel_history.upper_window].flags &= ~DISPLAY_OBJECT_HIDDEN;
            }
            g_display_object_animated_pool[level->novel_history.lower_window].flags &= ~DISPLAY_OBJECT_HIDDEN;
        }
    }

    if (input_update_repeat(PSX_PAD_DOWN) != 0 && level->novel_history.scroll != 0) {
        draw_history_entry(&level->novel_history, 2);
        level->novel_history.scroll--;
        if (level->novel_history.scroll == 0) {
            g_display_object_animated_pool[level->novel_history.lower_window].flags |= DISPLAY_OBJECT_HIDDEN;
        } else {
            g_display_object_animated_pool[level->novel_history.lower_window].flags &= ~DISPLAY_OBJECT_HIDDEN;
        }
        g_display_object_animated_pool[level->novel_history.upper_window].flags &= ~DISPLAY_OBJECT_HIDDEN;
    }

    if (!(g_input_current_buttons & PSX_PAD_SQUARE)) {
        level->novel_history.phase = NOVEL_HISTORY_PHASE_RESTORE;
    }
}

/* Draw the history entry at 32-bit slot `index + scroll` of the level (counted
 * from the level's start) centered in the panel; an empty entry (-1) draws
 * nothing. */
static void draw_history_entry(novel_history_level_t* level, s32 index) {
    /* Named text-array access reverses the final address-add operands. */
    s32 text_id = ((s32*)level)[index + level->scroll];

    if (text_id != -1) {
        novel_draw_history_text(level->render_index, text_id + TEXT_ID_WORLD_MESSAGE_BASE);
    }
}

/* lands and treasures */

/* Offsets of the 1 KiB bands of a picture, in the order its dissolving upload fills them. */
extern u16* g_picture_dissolve_band_order;

extern u8 g_dissolve_progress[16];

/* Open the Brave Story list of unexplored lands found so far (their script flags set), up to eight
 * rows. */
static void open_unexplored_land_list(void) {
    window_panel_layout_t layout;
    point32_t origin;
    s32 count = 0;
    s32 i; /* reused as the visible-row count, which the target keeps in $s0 */
    s32 record_index;

    for (i = 0; i < SCRIPT_VAR_UNEXPLORED_LAND_COUNT; i++) {
        if (script_variable_get(i + SCRIPT_VAR_UNEXPLORED_LAND_FIRST) != 0) {
            g_menu_stack_entry_values[count] = i + TEXT_ID_UNEXPLORED_LAND_NAME_BASE;
            g_menu_stack_row_text_colors[count] = 0;
            count++;
        }
    }
    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_INTRO, 0);
    g_menu_stack_records[g_menu_stack_depth].panel.entry_count = count;
    if (count < 8) {
        i = count;
    } else {
        i = 8;
    }
    layout.text_width = 96;
    origin.x = 128;
    layout.visible_rows = i;
    origin.y = 80;
    menu_stack_restore_cursor(MENU_STACK_CURSOR_SLOT_UNEXPLORED_LANDS, count, i);
    window_start_panel_thread(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL,
        g_menu_stack_records[g_menu_stack_depth].panel.entry_count, &layout, &origin);
    record_index = g_menu_stack_depth;
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
    g_menu_stack_types[record_index] = MENU_STACK_LEVEL_BRAVE_STORY_UNEXPLORED_LANDS;
    g_menu_stack_depth = record_index + 1;
}

/* Resume handler of the unexplored lands list: block Circle, Cross and Select for the
 * levels underneath and show TEXT_ID_BRAVE_STORY_INTRO again. */
void brave_story_resume_unexplored_land_list(menu_stack_record_t* unused_level) {
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_INTRO, 0);
}

/* Withholds every button from the WORLD menu frame while the next menu level
 * runs. The caller hands in its menu level; the target reads no argument. */
void brave_story_suspend_unexplored_land_list(menu_stack_record_t* unused_level) {
    g_menu_blocked_buttons = -1;
}

/* Input step of the unexplored lands list; twin of rumor_update_list_input
 * that closes the level inline, opens HELP_TEXT_ID_UNEXPLORED_LANDS on Select, and hands
 * a confirmed entry to open_land_detail. Cross
 * is accepted even while a file is loading.
 *
 * The target passes the level to brave_story_suspend_unexplored_land_list,
 * which reads no argument. */
void brave_story_update_unexplored_land_list_input(menu_stack_record_t* level) {
    if ((g_world_map_flags & WORLD_MAP_FLAG_INPUT_BLOCKED) && !thread_is_running(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL)) {
        g_menu_stack_ot_offset = 1;
        g_menu_blocked_buttons = 0;
        g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED;
        g_menu_stack_depth--;
        if (level->panel.result != 0) {
            menu_stack_store_cursor(MENU_STACK_CURSOR_SLOT_UNEXPLORED_LANDS);
            open_land_detail(
                g_menu_stack_entry_values[g_window_panel_render_state.selected_index] & TEXT_ID_ENTRY_MASK);
            return;
        }
        menu_stack_clear_cursor(MENU_STACK_CURSOR_SLOT_UNEXPLORED_LANDS);
        menu_stack_dispatch_resume();
        return;
    }
    if (g_world_map_input_new_button_presses & PSX_PAD_CROSS) {
        sound_play_effect(SOUND_SFX_CANCEL);
        level->panel.result = 0;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_SELECT) && level->panel.entry_count != 0
        && g_file_cd_state.state == FILE_LOAD_STATE_IDLE) {
        brave_story_suspend_unexplored_land_list(level);
        menu_stack_open_message(HELP_TEXT_ID_UNEXPLORED_LANDS, 1);
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_CIRCLE) && level->panel.entry_count != 0
        && g_file_cd_state.state == FILE_LOAD_STATE_IDLE) {
        sound_play_effect(SOUND_SFX_CONFIRM);
        level->panel.result = 1;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
    }
}

/* Pushes MENU_STACK_LEVEL_BRAVE_STORY_UNEXPLORED_LAND, the picture and text of
 * one unexplored land. Records the land on the new level, loads its picture
 * data set, appends a hidden render record for the picture at (-116, -34),
 * reads the land's discovery date from g_brave_story_land_discovery_date_bits, and
 * sets up g_text_window on the land's text
 * (TEXT_ID_WORLD_MESSAGE_BASE + land) with the month name
 * (TEXT_ID_MONTH_NAME_BASE + month) and the day substituted. Then
 * hides the Brave Story menu's four windows and frame and says
 * TEXT_ID_BRAVE_STORY_ENTRY_INFO with the land's name.
 *
 * Matching constraint: the constant switch, with the selected case last,
 * keeps image_position.y at its absolute address while later stores reuse
 * the text_id base. This spelling does not establish the original source.
 *
 * The render record's position is written through a pointer to its base: the
 * target reaches base.x/base.y at 0 and 4 off one register holding
 * &g_display_object_gs_image_pool[index].position, while the flags update above
 * it still uses the $at absolute form. Spelling both coordinates as ordinary
 * indexed field stores recomputes the $at base twice and costs four
 * instructions.
 *
 * `unused` reproduces eight bytes of locals below the date bytes that the
 * target never touches. */
static void open_land_detail(s32 value) {
    s32 index;
    point32_t* base;
    s32 coordinate_mode = 1;
    u8 unused[8]; /* unreferenced; measured: keeps the target's stack frame */
    calendar_date_t date;

    g_menu_stack_records[g_menu_stack_depth].detail.value = value;
    world_map_load_picture_set(g_unexplored_land_picture_sets[value]);
    index = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].detail.render_index = index;
    g_display_object_gs_image_pool[index].flags |= DISPLAY_OBJECT_HIDDEN;
    base = &g_display_object_gs_image_pool[index].position;
    base->x = -116;
    base->y = -34;
    calendar_read_date_bits(g_brave_story_land_discovery_date_bits, value, &date);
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
    g_text_window.priority = 10;
    g_text_window.image_coordinate_mode = coordinate_mode;
    g_text_window.extra_render_index = -1;
    g_text_window.text_substitutions[0] = date.month + TEXT_ID_MONTH_NAME_BASE;
    g_text_window.text_substitutions[1] = date.day;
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
    g_text_substitution_values[0] = value + TEXT_ID_UNEXPLORED_LAND_NAME_BASE;
    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_ENTRY_INFO, 0);
    g_menu_stack_records[g_menu_stack_depth].detail.phase = BRAVE_STORY_DETAIL_PHASE_LOAD;
    g_menu_stack_types[g_menu_stack_depth] = MENU_STACK_LEVEL_BRAVE_STORY_UNEXPLORED_LAND;
    g_menu_stack_depth++;
}

/* Step of the unexplored-land detail level.
 *
 * LOAD waits until render record saved_record_index is not popping in; no
 * push sets that field (retail). BUILD, once file loading finishes, uploads
 * the land picture's TIM pixels and CLUT, binds the level's render record to
 * the VRAM image at (-116, -34) and makes it the scrollable text window's
 * extra render record (position and image rectangle). POP_IN waits for that
 * record's pop-in. SHOWN waits for the text window to finish, shows the
 * Brave Story menu's windows and frame again, pops the level and reopens the
 * unexplored-land list.
 *
 * The TIM widths are read unsigned (`lhu`), as Psy-Q's GsIMAGE declares
 * pw/ph. The text window's base and image rectangle are each copied as one
 * aggregate: the target loads both 32-bit values before either store. */
void brave_story_update_unexplored_land_detail(menu_stack_record_t* level) {
    GsIMAGE image;
    RECT bounds;
    point32_t clut_position;
    point32_t* base;
    s32 render;
    s32 depth;

    switch (level->detail.phase) {
    case BRAVE_STORY_DETAIL_PHASE_LOAD:
        if (!(g_display_object_gs_image_pool[level->detail.saved_record_index].flags & DISPLAY_OBJECT_POP_IN)) {
            level->detail.phase = BRAVE_STORY_DETAIL_PHASE_BUILD;
        }
        break;
    case BRAVE_STORY_DETAIL_PHASE_BUILD:
        if (g_file_cd_state.state != FILE_LOAD_STATE_IDLE) {
            break;
        }
        GsGetTimInfo(g_picture_buffer + 1, &image);
        LoadTPage(image.pixel, 0, 0, image.px, image.py, image.pw * 4, image.ph);
        LoadClut(image.clut, image.cx, image.cy);
        render = level->detail.render_index;
        bounds.x = image.px;
        bounds.y = image.py;
        bounds.w = image.pw;
        bounds.h = image.ph;
        clut_position.x = image.cx;
        clut_position.y = image.cy;
        display_object_init_image(render, bounds, clut_position, DISPLAY_OBJECT_8BIT_CLUT);
        g_display_object_gs_image_pool[render].priority = 10;
        base = &g_display_object_gs_image_pool[render].position;
        base->x = -116;
        base->y = -34;
        g_display_object_gs_image_pool[render].flags
            = (g_display_object_gs_image_pool[render].flags & ~DISPLAY_OBJECT_HIDDEN) | DISPLAY_OBJECT_POP_IN;
        g_text_window.extra_render_index = render;
        g_text_window.extra_base = *base;
        g_text_window.extra_bounds = g_display_object_gs_image_pool[render].bounds;
        level->detail.phase++;
        break;
    case BRAVE_STORY_DETAIL_PHASE_POP_IN:
        if (!(g_display_object_gs_image_pool[level->detail.render_index].flags & DISPLAY_OBJECT_POP_IN)) {
            level->detail.phase = BRAVE_STORY_DETAIL_PHASE_SHOWN;
        }
        break;
    default:
        if (g_display_object_gs_image_pool[g_text_window.render_record_index].flags & DISPLAY_OBJECT_POP_IN) {
            break;
        }
        if (window_update_paged_text(&g_text_window) != 0) {
            break;
        }
        depth = g_menu_stack_depth;
        g_display_object_animated_pool[g_menu_stack_records[depth - 2].brave_story.cursor_window].flags
            ^= DISPLAY_OBJECT_HIDDEN;
        g_display_object_animated_pool[g_menu_stack_records[depth - 2].brave_story.label_window].flags
            ^= DISPLAY_OBJECT_HIDDEN;
        g_display_object_gs_image_pool[g_menu_stack_records[depth - 2].brave_story.rows_image].flags
            ^= DISPLAY_OBJECT_HIDDEN;
        g_display_object_gs_image_pool[g_menu_stack_records[depth - 2].brave_story.rows_image].flags
            |= DISPLAY_OBJECT_POP_IN;
        g_display_object_animated_pool[g_menu_stack_records[depth - 2].brave_story.land_completion_star].flags
            ^= DISPLAY_OBJECT_HIDDEN;
        g_display_object_image_count--;
        g_display_object_queue_count--;
        g_display_object_animated_pool[g_menu_stack_records[depth - 2].brave_story.treasure_completion_star].flags
            ^= DISPLAY_OBJECT_HIDDEN;
        g_menu_stack_depth = depth - 1;
        open_unexplored_land_list();
        break;
    }
}

/* Opens the Brave Story's treasure list: every treasure found
 * (SCRIPT_VAR_TREASURE_FIRST + treasure set), by name
 * (TEXT_ID_TREASURE_NAME_BASE + treasure), up to eight rows at (136, 80),
 * 90 wide, and pushes MENU_STACK_LEVEL_BRAVE_STORY_TREASURES. Twin of
 * open_unexplored_land_list. */
static void open_treasure_list(void) {
    window_panel_layout_t layout;
    point32_t origin;
    s32 count = 0;
    s32 i; /* reused as the visible-row count, which the target keeps in $s0 */
    s32 record_index;

    for (i = 0; i < SCRIPT_VAR_TREASURE_COUNT; i++) {
        if (script_variable_get(i + SCRIPT_VAR_TREASURE_FIRST) != 0) {
            g_menu_stack_entry_values[count] = i + TEXT_ID_TREASURE_NAME_BASE;
            g_menu_stack_row_text_colors[count] = 0;
            count++;
        }
    }
    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_INTRO, 0);
    g_menu_stack_records[g_menu_stack_depth].panel.entry_count = count;
    if (count < 8) {
        i = count;
    } else {
        i = 8;
    }
    layout.text_width = 90;
    origin.x = 136;
    layout.visible_rows = i;
    origin.y = 80;
    menu_stack_restore_cursor(MENU_STACK_CURSOR_SLOT_TREASURES, count, i);
    window_start_panel_thread(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL,
        g_menu_stack_records[g_menu_stack_depth].panel.entry_count, &layout, &origin);
    record_index = g_menu_stack_depth;
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
    g_menu_stack_types[record_index] = MENU_STACK_LEVEL_BRAVE_STORY_TREASURES;
    g_menu_stack_depth = record_index + 1;
}

/* Resume handler of the treasures list: block Circle, Cross and Select for the
 * levels underneath and show TEXT_ID_BRAVE_STORY_INTRO again. */
void brave_story_resume_treasure_list(menu_stack_record_t* unused_level) {
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_INTRO, 0);
}

/* Withhold every button from the WORLD menu frame while a level opened from the treasures list
 * runs. */
void brave_story_suspend_treasure_list(menu_stack_record_t* unused_level) {
    g_menu_blocked_buttons = -1;
}

/* Input step of the treasure list; twin of brave_story_update_unexplored_land_list_input.
 * Cross and Circle wait for file loading, close the panel and record the
 * choice in result; Select on a non-empty list opens HELP_TEXT_ID_TREASURES.
 * Once the panel has closed the level pops, and a confirmed choice passes the
 * selected entry's value to brave_story_open_treasure_detail.
 *
 * The target passes the level to brave_story_suspend_unexplored_land_list,
 * which reads no argument. */
void brave_story_update_treasure_list_input(menu_stack_record_t* level) {
    if ((g_world_map_flags & WORLD_MAP_FLAG_INPUT_BLOCKED) && !thread_is_running(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL)) {
        g_menu_stack_ot_offset = 1;
        g_menu_blocked_buttons = 0;
        g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED;
        g_menu_stack_depth--;
        if (level->panel.result != 0) {
            menu_stack_store_cursor(MENU_STACK_CURSOR_SLOT_TREASURES);
            brave_story_open_treasure_detail(
                g_menu_stack_entry_values[g_window_panel_render_state.selected_index] & TEXT_ID_ENTRY_MASK);
            return;
        }
        menu_stack_clear_cursor(MENU_STACK_CURSOR_SLOT_TREASURES);
        menu_stack_dispatch_resume();
        return;
    }
    if ((g_world_map_input_new_button_presses & PSX_PAD_CROSS) && g_file_cd_state.state == FILE_LOAD_STATE_IDLE) {
        sound_play_effect(SOUND_SFX_CANCEL);
        level->panel.result = 0;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_SELECT) && level->panel.entry_count != 0) {
        brave_story_suspend_unexplored_land_list(level);
        menu_stack_open_message(HELP_TEXT_ID_TREASURES, 1);
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_CIRCLE) && level->panel.entry_count != 0
        && g_file_cd_state.state == FILE_LOAD_STATE_IDLE) {
        sound_play_effect(SOUND_SFX_CONFIRM);
        level->panel.result = 1;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
    }
}

/* Pushes MENU_STACK_LEVEL_BRAVE_STORY_TREASURE, the picture and text of one
 * treasure; the twin of open_land_detail and
 * brave_story_open_event_detail.
 *
 * Records the treasure on the new level, loads its picture data set from
 * g_treasure_picture_sets, appends a hidden render record for the
 * picture, reads the acquisition date from
 * g_brave_story_treasure_acquisition_date_bits and sets up
 * g_text_window on its text (TEXT_ID_WORLD_MESSAGE_BASE +
 * value) with the month name and the day substituted. It then hides the
 * Brave Story menu's four windows and frame and says
 * TEXT_ID_BRAVE_STORY_ENTRY_INFO with the treasure's name.
 *
 * Unlike open_land_detail this one does not
 * place the picture render record (the step does), and it clears the new
 * level's timer as well as starting it in LOAD.
 *
 * Matching constraint: the constant switch, with the selected case last,
 * keeps image_position.y at its absolute address while later stores reuse
 * the text_id base. This spelling does not establish the original source.
 *
 * `unused` reproduces eight bytes of locals below the date bytes that the
 * target never touches. */
void brave_story_open_treasure_detail(s32 value) {
    s32 index;
    s32 coordinate_mode = 1;
    u8 unused[8]; /* unreferenced; measured: keeps the target's stack frame */
    calendar_date_t date;

    g_menu_stack_records[g_menu_stack_depth].detail.value = value;
    world_map_load_picture_set(g_treasure_picture_sets[value]);
    index = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].detail.render_index = index;
    g_display_object_gs_image_pool[index].flags |= DISPLAY_OBJECT_HIDDEN;
    calendar_read_date_bits(g_brave_story_treasure_acquisition_date_bits, value, &date);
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
    g_text_window.priority = 10;
    g_text_window.image_coordinate_mode = coordinate_mode;
    g_text_window.extra_render_index = -1;
    g_text_window.text_substitutions[0] = date.month + TEXT_ID_MONTH_NAME_BASE;
    g_text_window.text_substitutions[1] = date.day;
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
    g_text_substitution_values[0] = value + TEXT_ID_TREASURE_NAME_BASE;
    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_ENTRY_INFO, 0);
    g_menu_stack_records[g_menu_stack_depth].detail.phase = BRAVE_STORY_DETAIL_PHASE_LOAD;
    g_menu_stack_records[g_menu_stack_depth].detail.timer = 0;
    g_menu_stack_types[g_menu_stack_depth] = MENU_STACK_LEVEL_BRAVE_STORY_TREASURE;
    g_menu_stack_depth++;
}

/* Handler of the treasure detail level (the treasure's picture and text): the
 * phases mirror brave_story_update_unexplored_land_detail.
 *
 * LOAD waits until render record saved_record_index is not popping in; no
 * push sets that field (retail). BUILD, once file loading finishes, uploads
 * the picture TIM's CLUT, binds the level's render record to the VRAM image
 * with its right edge at x -62 and centered on y 16, starts the dissolve
 * upload (update_picture_dissolve) and publishes the record in
 * g_text_window (extra_render_index, extra_base,
 * extra_bounds). POP_IN advances that upload one step per frame. SHOWN:
 * Triangle on a treasure with a sound novel (s_treasure_sound_novel_ids)
 * picks it, blocks input and closes the message box, fading the screen out
 * unless a saved reading exists; once that is done the level is released
 * and the novel opens (open_reading_choice for a saved
 * reading, else open_novel_reader). When the text window
 * finishes instead, the Brave Story menu comes back and the treasure list
 * reopens.
 *
 * The record index is staged in `saved` before the depth store: the target
 * reloads the full 32-bit value for the 16-bit store instead of narrowing the load.
 * The button path's byte uses its own local; sharing `slot` changes the
 * register allocation. */
void brave_story_update_treasure_detail(menu_stack_record_t* level) {
    GsIMAGE image;
    RECT bounds;
    point32_t clut_position;
    point32_t* base;
    s32 render;
    s32 slot;
    s32 depth;
    s32 saved;
    s32 entry;

    switch (level->detail.phase) {
    case BRAVE_STORY_DETAIL_PHASE_LOAD:
        if (!(g_display_object_gs_image_pool[level->detail.saved_record_index].flags & DISPLAY_OBJECT_POP_IN)) {
            level->detail.phase = BRAVE_STORY_DETAIL_PHASE_BUILD;
        }
        break;
    case BRAVE_STORY_DETAIL_PHASE_BUILD:
        if (g_file_cd_state.state != FILE_LOAD_STATE_IDLE) {
            break;
        }
        GsGetTimInfo(g_picture_buffer + 1, &image);
        LoadClut(image.clut, image.cx, image.cy);
        render = level->detail.render_index;
        bounds.x = image.px;
        bounds.y = image.py;
        bounds.w = image.pw;
        bounds.h = image.ph;
        clut_position.x = image.cx;
        clut_position.y = image.cy;
        display_object_init_image(render, bounds, clut_position, DISPLAY_OBJECT_8BIT_CLUT);
        g_display_object_gs_image_pool[render].priority = 10;
        g_display_object_gs_image_pool[render].flags &= ~(DISPLAY_OBJECT_HIDDEN | DISPLAY_OBJECT_POP_IN);
        base = &g_display_object_gs_image_pool[render].position;
        base->x = -62 - image.pw;
        base->y = 16 - (image.ph >> 1);
        update_picture_dissolve(&image, 0);
        g_text_window.extra_render_index = render;
        g_text_window.extra_base = *base;
        g_text_window.extra_bounds = g_display_object_gs_image_pool[render].bounds;
        level->detail.phase++;
        break;
    case BRAVE_STORY_DETAIL_PHASE_POP_IN:
        level->detail.timer++;
        GsGetTimInfo(g_picture_buffer + 1, &image);
        if (update_picture_dissolve(&image, level->detail.timer) == 0) {
            level->detail.phase = BRAVE_STORY_DETAIL_PHASE_SHOWN;
        }
        break;
    default:
        if ((g_world_map_flags & (WORLD_MAP_FLAG_INPUT_BLOCKED | WORLD_MAP_FLAG_FADING)) == WORLD_MAP_FLAG_INPUT_BLOCKED
            && !thread_is_running(WORLD_MAP_THREAD_SLOT_MESSAGE)) {
            slot = level->detail.saved_record_index;
            g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED;
            g_display_object_animated_count -= 4;
            g_display_object_image_count -= 2;
            g_display_object_queue_count -= 6;
            saved = level->detail.saved_record_index;
            g_menu_stack_depth--;
            g_novel_selected = saved;
            if (slot < NOVEL_SAVED_READING_COUNT && g_novel_saved_readings[slot].section != 0) {
                open_reading_choice(level->detail.value);
                break;
            }
            open_novel_reader(level->detail.value);
            break;
        }
        if (window_update_paged_text(&g_text_window) == 0) {
            depth = g_menu_stack_depth;
            g_display_object_animated_pool[g_menu_stack_records[depth - 2].brave_story.cursor_window].flags
                ^= DISPLAY_OBJECT_HIDDEN;
            g_display_object_animated_pool[g_menu_stack_records[depth - 2].brave_story.label_window].flags
                ^= DISPLAY_OBJECT_HIDDEN;
            g_display_object_gs_image_pool[g_menu_stack_records[depth - 2].brave_story.rows_image].flags
                ^= DISPLAY_OBJECT_HIDDEN;
            g_display_object_gs_image_pool[g_menu_stack_records[depth - 2].brave_story.rows_image].flags
                |= DISPLAY_OBJECT_POP_IN;
            g_display_object_animated_pool[g_menu_stack_records[depth - 2].brave_story.land_completion_star].flags
                ^= DISPLAY_OBJECT_HIDDEN;
            g_display_object_image_count--;
            g_display_object_queue_count--;
            g_display_object_animated_pool[g_menu_stack_records[depth - 2].brave_story.treasure_completion_star].flags
                ^= DISPLAY_OBJECT_HIDDEN;
            g_menu_stack_depth = depth - 1;
            open_treasure_list();
            break;
        }
        if (g_world_map_input_new_button_presses & PSX_PAD_TRIANGLE) {
            entry = s_treasure_sound_novel_ids[level->detail.value];
            if (entry != 0) {
                level->detail.saved_record_index = entry - 1;
                if (entry - 1 >= NOVEL_SAVED_READING_COUNT || g_novel_saved_readings[entry - 1].section == 0) {
                    world_map_start_fade(WORLD_MAP_FADE_OUT, 16);
                }
                g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
                thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, 0, -1, 0);
                sound_play_effect(SOUND_SFX_CONFIRM);
            }
        }
        break;
    }
}

/* Free RAM above WLDCORE's data that the dissolve upload stages its image in. */
#define DISSOLVE_STAGING_BUFFER ((u8*)0x801EE000)

/*
 * Streams an image into VRAM through the 0x801EE000 staging buffer in 1 KiB
 * bands, copying 32 more bytes of each active band per step in the order
 * given by the g_picture_dissolve_band_order offset table.
 *
 * Step 0 clears the buffer to 0xFF, uploads it and resets the per-band
 * progress. Its result is unspecified, and initialization callers ignore it.
 * Later steps return 0 once step reaches 50, otherwise 1.
 */
static s32 update_picture_dissolve(GsIMAGE* image, s32 step) {
    const u8* pixels = (const u8*)image->pixel;
    const u16* order = g_picture_dissolve_band_order;
    u8* buffer = DISSOLVE_STAGING_BUFFER;
    s32 i;
    s32 j;
    s32 size;
    s32 base;
    s32 index;
    s32 start;
    s32 rows;
    u32 height;
    s32 count;
    s32 first;
    u8* state;

    if (step == 0) {
        for (i = 0; i < image->pw * (image->ph << 1); i++) {
            buffer[i] = 0xff;
        }
        LoadTPage((u32*)buffer, 0, 0, image->px, image->py, image->pw * 4, image->ph);
        state = &g_dissolve_progress[15];
        for (i = 15; i >= 0; i--) {
            *state-- = 0;
        }
        return;
    }

    if (step >= 50) {
        return 0;
    }

    step--;
    size = image->pw * image->ph * 2;
    height = image->ph;
    rows = height >> 3;
    if (height & 7) {
        start = 15 - rows;
    } else {
        start = 16 - rows;
    }

    for (i = start; i < 16; i++) {
        if (i <= step && (count = g_dissolve_progress[i]) < 32U) {
            base = (15 - i) << 10;
            /* Computed before the size check: the target copies it into j. */
            first = count * 32;
            if (base >= size) {
                continue;
            }
            for (j = first; j < first + 32; j++) {
                index = base + order[j];
                if (index < size) {
                    buffer[index] = pixels[index];
                }
            }
            g_dissolve_progress[i]++;
        }
        LoadTPage((u32*)buffer, 0, 0, image->px, image->py, image->pw * 4, image->ph);
    }

    return 1;
}

/* Pushes MENU_STACK_LEVEL_SOUND_NOVEL_RESTART (stepped by
 * novel_update_reading_choice) for treasure `treasure_id`, whose sound
 * novel has a saved reading: appends the cursor window, a VRAM render record
 * for the TIM at g_picture_buffer (uploaded progressively through
 * update_picture_dissolve, starting at step 0), and two text
 * records: the treasure's name (TEXT_ID_SUBSTITUTED_TEXT) and the
 * resume choices (TEXT_ID_SOUND_NOVEL_RESUME_CHOICES). The picture
 * record is placed against the first text record from the TIM's width and
 * half height, and the cursor window at the second text record's origin +
 * (24, 60).
 *
 * The target reserves 16 frame bytes the function never uses. The
 * two offset temporaries keep GCC from folding base_x - (width - 62) into
 * (base_x + 62) - width, and each render-record base pointer is its own
 * local so the pointer shares the register of the constant it dies into. */
static void open_reading_choice(s32 treasure_id) {
    GsIMAGE image;
    RECT bounds;
    point32_t clut;
    s32 unused[4]; /* unreferenced; measured: keeps the target's stack frame */
    s32 index;
    s32 depth;
    s32 offset_x;
    s32 offset_y;
    point32_t* base1;
    point32_t* base2;
    point32_t* base3;
    point32_t* base4;

    g_menu_stack_records[g_menu_stack_depth].novel_resume.treasure_id = treasure_id;
    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].novel_resume.cursor_window = index;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_CURSOR_IDLE;
    g_display_object_animated_pool[index].priority = 10;
    g_display_object_animated_pool[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;
    GsGetTimInfo(g_picture_buffer + 1, &image);

    index = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].novel_resume.picture_render = index;
    bounds.x = image.px;
    bounds.y = image.py;
    bounds.w = image.pw;
    bounds.h = image.ph;
    clut.x = image.cx;
    clut.y = image.cy;
    display_object_init_image(index, bounds, clut, DISPLAY_OBJECT_8BIT_CLUT);
    g_display_object_gs_image_pool[index].priority = 10;
    update_picture_dissolve(&image, 0);

    index = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].novel_resume.message_render = index;
    bounds.x = 0;
    bounds.y = 112;
    bounds.w = 124;
    bounds.h = 128;
    g_text_substitution_values[0] = treasure_id + TEXT_ID_TREASURE_NAME_BASE;
    window_init_text_record(index, bounds, 1, TEXT_ID_SUBSTITUTED_TEXT, g_window_image_buffer);
    g_display_object_gs_image_pool[index].priority = 10;
    base1 = &g_display_object_gs_image_pool[index].position;
    base1->x = -112;
    base1->y = -56;
    DrawSync(0);
    depth = g_menu_stack_depth;
    base2 = &g_display_object_gs_image_pool[g_menu_stack_records[depth].novel_resume.picture_render].position;
    offset_x = image.pw - 62;
    base2->x = g_display_object_gs_image_pool[index].position.x - offset_x;
    base3 = &g_display_object_gs_image_pool[g_menu_stack_records[depth].novel_resume.picture_render].position;
    offset_y = (image.ph >> 1) - 76;
    base3->y = g_display_object_gs_image_pool[index].position.y - offset_y;

    index = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].novel_resume.option_render = index;
    bounds.x = 128;
    bounds.y = 112;
    bounds.w = 112;
    bounds.h = 112;
    window_init_text_record(index, bounds, 1, TEXT_ID_SOUND_NOVEL_RESUME_CHOICES, g_window_image_buffer + 0x400);
    g_display_object_gs_image_pool[index].priority = 10;
    base4 = &g_display_object_gs_image_pool[index].position;
    base4->x = 8;
    base4->y = -56;
    g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth].novel_resume.cursor_window].position.x
        = g_display_object_gs_image_pool[index].position.x + 24;
    g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth].novel_resume.cursor_window].position.y
        = g_display_object_gs_image_pool[index].position.y + 60;
    g_menu_stack_records[g_menu_stack_depth].novel_resume.dissolve_step = 1;
    g_menu_stack_records[g_menu_stack_depth].novel_resume.cursor_row = 0;
    g_menu_stack_types[g_menu_stack_depth] = MENU_STACK_LEVEL_SOUND_NOVEL_RESTART;
    g_menu_stack_depth++;
}

/* Input step of the sound novel resume level.
 *
 * While dissolve_step is set the level feeds the dissolve upload
 * (update_picture_dissolve), one step per frame. Cross
 * releases the level, restarts the message box and returns to the treasure
 * detail; Circle fades the screen out, and once the fade is over the level is
 * released and the novel opens, its saved reading discarded when the second
 * row was chosen. Up and down toggle cursor_row, moving the cursor by 16.
 *
 * novel_reset_selected_reading ignores its argument; retail still
 * passes g_novel_selected. */
void novel_update_reading_choice(menu_stack_record_t* level) {
    GsIMAGE image;
    s32 buttons;

    if (g_display_object_gs_image_pool[level->novel_resume.message_render].flags & DISPLAY_OBJECT_POP_IN) {
        return;
    }

    if (level->novel_resume.dissolve_step != 0) {
        GsGetTimInfo(g_picture_buffer + 1, &image);
        if (update_picture_dissolve(&image, level->novel_resume.dissolve_step) == 0) {
            level->novel_resume.dissolve_step = 0;
            return;
        }
        level->novel_resume.dissolve_step++;
        return;
    }

    if ((g_world_map_flags & WORLD_MAP_FLAG_INPUT_BLOCKED) && !(g_world_map_flags & WORLD_MAP_FLAG_FADING)) {
        g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED;
        g_display_object_animated_count--;
        g_display_object_image_count -= 3;
        g_display_object_queue_count -= 4;
        g_menu_stack_depth--;
        if (level->novel_resume.cursor_row != 0) {
            novel_reset_selected_reading(g_novel_selected);
        }
        open_novel_reader(level->novel_resume.treasure_id);
        return;
    }

    buttons = g_world_map_input_new_button_presses;
    if (buttons & PSX_PAD_CROSS) {
        g_display_object_animated_count--;
        g_display_object_image_count -= 3;
        g_display_object_queue_count -= 4;
        g_menu_stack_depth--;
        thread_start(WORLD_MAP_THREAD_SLOT_MESSAGE, message_box_thread);
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_INTRO, 0);
        sound_play_effect(SOUND_SFX_CANCEL);
        brave_story_open_treasure_detail(level->novel_resume.treasure_id);
        return;
    }

    if (buttons & PSX_PAD_CIRCLE) {
        g_display_object_animated_pool[level->novel_resume.cursor_window].sequence = DISPLAY_OBJECT_ANIM_CURSOR_PRESS;
        g_display_object_animated_pool[level->novel_resume.cursor_window].frame_index
            = g_display_object_animated_pool[level->novel_resume.cursor_window].anim_counter = 0;
        world_map_start_fade(WORLD_MAP_FADE_OUT, 16);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
        sound_play_effect(SOUND_SFX_CONFIRM);
        return;
    }

    if (!input_update_repeat(PSX_PAD_UP) && !input_update_repeat(PSX_PAD_DOWN)) {
        return;
    }

    level->novel_resume.cursor_row ^= 1;
    g_display_object_animated_pool[level->novel_resume.cursor_window].position.y
        = g_display_object_gs_image_pool[level->novel_resume.option_render].position.y + 60
        + level->novel_resume.cursor_row * 16;
    sound_play_effect(SOUND_SFX_CURSOR_MOVE);
}

/* event transition */

/* The event transition's spinning screen-capture sprite, sorted with GsSortSprite by
 * world_map_draw_event_transition_sprite. */
extern GsSPRITE g_event_transition_sprite;

/* Pushes the event transition level (MENU_STACK_LEVEL_EVENT_TRANSITION)
 * after starting the seek to BATTLE.BIN. A FADE transition freezes the map
 * and fades the screen out. The spinning ones hide everything on the map but
 * the tiles, save VRAM (256, 0) 128x256 to (512, 256) and clear it for
 * the screen capture, set up the transition sprite over that area, fade the
 * music out and pick a random drift and spin direction. */
void world_map_open_event_transition(s32 mode) {
    RECT rect;
    s32 depth;

    world_map_seek_event_battle_bin();
    if (mode == EVENT_TRANSITION_MODE_FADE) {
        g_world_map_flags |= WORLD_MAP_FLAG_FREEZE_ANIMATION;
        world_map_start_fade(WORLD_MAP_FADE_OUT, 32);
    } else {
        rect.x = 256;
        rect.y = 0;
        rect.w = 128;
        rect.h = 256;
        g_world_map_flags |= WORLD_MAP_FLAG_DRAW_MAP | WORLD_MAP_FLAG_HIDE_MAP_DOTS | WORLD_MAP_FLAG_HIDE_MAP_ROUTES
            | WORLD_MAP_FLAG_NO_BACKGROUND_IMAGE | WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE | WORLD_MAP_FLAG_HIDE_CALENDAR_DATE
            | WORLD_MAP_FLAG_HIDE_LOCATION_LABEL;
        g_world_map_marker_state.marker.render.flags |= DISPLAY_OBJECT_HIDDEN;
        MoveImage(&rect, 512, 256);
        DrawSync(0);
        rect.x = 256;
        rect.y = 0;
        rect.w = 256;
        rect.h = 240;
        ClearImage(&rect, 0, 0, 0);
        g_event_transition_sprite.attribute = GsALON | 0x02000000; /* 0x02000000: a 16-bit texture */
        g_event_transition_sprite.x = 32;
        g_event_transition_sprite.y = 32;
        g_event_transition_sprite.tpage = GetTPage(2, 0, 256, 0);
        g_event_transition_sprite.w = 255;
        g_event_transition_sprite.mx = 160;
        g_event_transition_sprite.my = 152;
        g_event_transition_sprite.scaley = ONE;
        g_event_transition_sprite.scalex = ONE;
        g_event_transition_sprite.cy = 0;
        g_event_transition_sprite.cx = 0;
        g_event_transition_sprite.v = 0;
        g_event_transition_sprite.u = 0;
        g_event_transition_sprite.h = 240;
        g_event_transition_sprite.rotate = 0;
        g_event_transition_sprite.r = 0x80;
        g_event_transition_sprite.g = 0x80;
        g_event_transition_sprite.b = 0x80;
        music_queue_add(MUSIC_QUEUE_COMMAND_FADE_OUT, 0x10);
        g_menu_stack_records[g_menu_stack_depth].event_transition.frame = 0;
        g_menu_stack_records[g_menu_stack_depth].event_transition.anim_step = 0;
        g_menu_stack_records[g_menu_stack_depth].event_transition.drift_direction = (rand() * 4) >> 15;
        g_menu_stack_records[g_menu_stack_depth].event_transition.spin_direction = (rand() * 2) >> 15;
        g_menu_stack_records[g_menu_stack_depth].event_transition.phase = EVENT_TRANSITION_PHASE_SPIN_IN;
        g_menu_stack_records[g_menu_stack_depth].event_transition.fade_phase = EVENT_TRANSITION_FADE_NONE;
    }

    depth = g_menu_stack_depth;
    g_menu_stack_records[depth].event_transition.mode = mode;
    g_menu_stack_types[depth] = MENU_STACK_LEVEL_EVENT_TRANSITION;
    g_menu_stack_depth = depth + 1;
}

/* Draws the event transition's spinning sprite while that level is on top of
 * the menu stack, unless it is a plain fade. */
void world_map_draw_event_transition_sprite(GsOT* ordering_table) {
    s32 current = g_menu_stack_depth;

    if (g_menu_stack_types[current - 1] == MENU_STACK_LEVEL_EVENT_TRANSITION
        && g_menu_stack_records[current - 1].event_transition.mode != EVENT_TRANSITION_MODE_FADE) {
        GsSortSprite(&g_event_transition_sprite, ordering_table, 2);
    }
}

/* Per-frame step of the event-transition level (MENU_STACK_LEVEL_EVENT_TRANSITION)
 * pushed by world_map_open_event_transition: the screen effect that
 * leads from the map into an event or battle.
 *
 * In FADE mode it only waits for the screen fade and then ends the world loop
 * (toggling WORLD_MAP_FLAG_RUNNING off). Otherwise frame 1 copies the screen
 * to VRAM (256, 0) and hides the map and root windows; the sprite drifts a
 * pixel a frame and, every third frame, spins and shrinks in SPIN_IN, then in
 * SPIN mode spins back out (SPIN_OUT) textured with the captured screen. The
 * fade box (g_world_map_fade.boxes[0]) flashes up by 0x10 a frame
 * to 0x80 (FLASH), then whites out by 8 a frame (WHITE_OUT); at full white the
 * world loop ends and the picture at VRAM (512, 256) is moved to
 * (256, 0). */
void world_map_update_event_transition(menu_stack_record_t* level) {
    RECT rect;
    s32 step;
    s32 shade;
    u8 red_sum;
    s32 angle;

    if (level->event_transition.mode == EVENT_TRANSITION_MODE_FADE) {
        if (!(g_world_map_flags & WORLD_MAP_FLAG_FADING)) {
            g_world_map_flags ^= WORLD_MAP_FLAG_RUNNING;
        }
        return;
    }

    /* Capture the screen into VRAM at (256, 0) and hide the map and root windows. */
    if (level->event_transition.frame == 1) {
        rect.w = 255;
        rect.x = 0;
        rect.y = 0;
        rect.h = 240;
        MoveImage(&rect, 256, 0);
        DrawSync(0);
        g_display_object_animated_pool[g_world_map_window_index].flags |= DISPLAY_OBJECT_HIDDEN;
        g_display_object_animated_pool[g_world_map_cursor_window].flags |= DISPLAY_OBJECT_HIDDEN;
    }

    /* White-out: brighten the overlay by 8 a frame; at full white, toggle the running flag
     * and move the image at VRAM (512, 256) back to (256, 0). */
    if (level->event_transition.fade_phase == EVENT_TRANSITION_FADE_WHITE_OUT) {
        red_sum = g_world_map_fade.boxes[0].r + 8;
        g_world_map_fade.boxes[0].r = red_sum;
        g_world_map_fade.boxes[0].g += 8;
        g_world_map_fade.boxes[0].b += 8;
        if (red_sum >= 0xF8) {
            g_world_map_fade.boxes[0].b = 0xFF;
            g_world_map_fade.boxes[0].g = 0xFF;
            g_world_map_fade.boxes[0].r = 0xFF;
            rect.x = 512;
            rect.y = 256;
            rect.w = 128;
            rect.h = 256;
            g_world_map_flags ^= WORLD_MAP_FLAG_RUNNING;
            MoveImage(&rect, 256, 0);
            DrawSync(0);
        }
        return;
    }

    /* Flash: brighten by 0x10 a frame to 0x80, then cut to black and start the white-out. */
    if (level->event_transition.fade_phase == EVENT_TRANSITION_FADE_FLASH) {
        g_world_map_fade.boxes[0].r += 0x10;
        g_world_map_fade.boxes[0].g += 0x10;
        g_world_map_fade.boxes[0].b += 0x10;
        if (g_world_map_fade.boxes[0].g >= 0x80) {
            g_world_map_fade.boxes[0].r = 0;
            g_world_map_fade.boxes[0].g = 0;
            g_world_map_fade.boxes[0].b = 0;
            level->event_transition.fade_phase = EVENT_TRANSITION_FADE_WHITE_OUT;
        }
    }

    /* The sprite drifts a pixel a frame on each axis; spin, scale and shade step every third frame. */
    switch (level->event_transition.phase) {
    case EVENT_TRANSITION_PHASE_SPIN_IN:
        if (level->event_transition.drift_direction & EVENT_TRANSITION_DRIFT_RIGHT) {
            g_event_transition_sprite.x++;
        } else {
            g_event_transition_sprite.x--;
        }
        if (level->event_transition.drift_direction & EVENT_TRANSITION_DRIFT_DOWN) {
            g_event_transition_sprite.y++;
        } else {
            g_event_transition_sprite.y--;
        }

        if (level->event_transition.frame % 3 == 0) {
            step = level->event_transition.anim_step + 2;
            level->event_transition.anim_step = step;
            g_event_transition_sprite.scalex = 0x1100 - (step << 7);
            g_event_transition_sprite.scaley = 0x1100 - (level->event_transition.anim_step << 7);
            if (level->event_transition.spin_direction != 0) {
                angle = g_event_transition_sprite.rotate + 0x2000;
            } else {
                angle = g_event_transition_sprite.rotate - 0x2000;
            }
            g_event_transition_sprite.rotate = angle;

            /* Stored as a byte, -0x80 - 4 * step darkens the sprite from 0x80. */
            shade = -0x80 - (level->event_transition.anim_step * 4);
            g_event_transition_sprite.b = shade;
            g_event_transition_sprite.g = shade;
            g_event_transition_sprite.r = shade;

            if (level->event_transition.mode == EVENT_TRANSITION_MODE_SPIN) {
                if (level->event_transition.anim_step == 4) {
                    sound_play_effect(SOUND_SFX_EVENT_TRANSITION_MODE_0);
                }

                /* Spin back out at full size, textured from the 16-bit page holding the capture. */
                if (level->event_transition.anim_step >= 32) {
                    level->event_transition.phase = EVENT_TRANSITION_PHASE_SPIN_OUT;
                    g_event_transition_sprite.attribute = GsALON | GsAONE | 0x02000000;
                    g_event_transition_sprite.tpage = GetTPage(2, 1, 256, 0);
                    g_event_transition_sprite.scaley = ONE;
                    g_event_transition_sprite.scalex = ONE;
                }
            } else {
                if (level->event_transition.anim_step == 4) {
                    sound_play_effect(SOUND_SFX_EVENT_TRANSITION_MODE_1);
                }
                if (level->event_transition.anim_step >= 32) {
                    level->event_transition.phase = EVENT_TRANSITION_PHASE_DONE;
                }
                if (level->event_transition.anim_step == 24) {
                    g_world_map_fade.flags[0] |= WORLD_MAP_FADE_BOX_VISIBLE;
                    g_world_map_fade.boxes[0].r = 0;
                    g_world_map_fade.boxes[0].g = 0;
                    g_world_map_fade.boxes[0].b = 0;
                    level->event_transition.fade_phase = EVENT_TRANSITION_FADE_WHITE_OUT;
                }
            }
        }
        break;

    case EVENT_TRANSITION_PHASE_SPIN_OUT:
        if (level->event_transition.drift_direction & EVENT_TRANSITION_DRIFT_RIGHT) {
            g_event_transition_sprite.x--;
        } else {
            g_event_transition_sprite.x++;
        }
        if (level->event_transition.drift_direction & EVENT_TRANSITION_DRIFT_DOWN) {
            g_event_transition_sprite.y--;
        } else {
            g_event_transition_sprite.y++;
        }

        if (level->event_transition.frame % 3 == 0) {
            step = level->event_transition.anim_step + 4;
            level->event_transition.anim_step = step;
            g_event_transition_sprite.scalex = 0x1100 - ((64 - step) << 7);
            g_event_transition_sprite.scaley = 0x1100 - ((64 - level->event_transition.anim_step) << 7);
            g_event_transition_sprite.b = (level->event_transition.anim_step - 32) * 4;
            if (level->event_transition.spin_direction != 0) {
                angle = g_event_transition_sprite.rotate - 0x2000;
            } else {
                angle = g_event_transition_sprite.rotate + 0x2000;
            }
            g_event_transition_sprite.rotate = angle;

            if (level->event_transition.anim_step >= 56) {
                g_world_map_fade.flags[0] |= WORLD_MAP_FADE_BOX_VISIBLE;
                g_world_map_fade.boxes[0].r = 0;
                g_world_map_fade.boxes[0].g = 0;
                g_world_map_fade.boxes[0].b = 0;
                level->event_transition.fade_phase = EVENT_TRANSITION_FADE_FLASH;
            }
            if (level->event_transition.anim_step >= 80) {
                g_event_transition_sprite.r = 0;
                g_event_transition_sprite.g = 0;
                g_event_transition_sprite.b = 0;
                level->event_transition.phase = EVENT_TRANSITION_PHASE_DONE;
            }
        }
        break;
    }

    level->event_transition.frame++;
}

/* main menu */

/* Replay setup events in Record-list order. The existing
 * g_brave_story_event_ids pointer cell points at this table. */
extern u16 g_brave_story_replay_event_table[SCRIPT_VAR_STORY_EVENT_COUNT];
extern u16* g_brave_story_event_ids;

/* Pushes the Brave Story menu (MENU_STACK_LEVEL_BRAVE_STORY).
 *
 * Appends the cursor, the two completion stars and the side label, draws one
 * row per entry (TEXT_ID_BRAVE_STORY_ROW_FIRST + row) into a new render
 * record, draws the injured and casualty counts (each capped at 9999) into a
 * second record with TEXT_ID_INJURED_CASUALTIES, selects the
 * play-time display, clamps the saved cursor row of
 * MENU_STACK_CURSOR_SLOT_BRAVE_STORY to the entry count and positions the windows relative to the list
 * record before committing the level at depth + 1.
 *
 * The unused 48-byte local reproduces the target's frame size. */
void brave_story_open_menu(void) {
    RECT bounds;
    point32_t point;
    s32 index;
    s32 value;
    s32 i;
    s32 depth;
    s32 temp;
    u8 unused[0x30];

    g_world_map_flags &= ~WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE;

    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].brave_story.cursor_window = index;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_CURSOR_IDLE;
    g_display_object_animated_pool[index].priority = 10;
    g_display_object_animated_pool[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;

    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].brave_story.land_completion_star = index;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_BRAVE_STORY_MARKER;
    g_display_object_animated_pool[index].priority = 10;
    g_display_object_animated_pool[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;

    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].brave_story.treasure_completion_star = index;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_BRAVE_STORY_MARKER;
    g_display_object_animated_pool[index].priority = 10;
    g_display_object_animated_pool[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;

    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].brave_story.label_window = index;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_LIST_SIDE_LABEL;
    g_display_object_animated_pool[index].priority = 10;
    g_display_object_animated_pool[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;

    build_menu_rows();

    index = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].brave_story.rows_image = index;
    bounds.x = 0;
    bounds.y = 0;
    bounds.w = 92;
    bounds.h = g_menu_stack_records[g_menu_stack_depth].brave_story.entry_count * 16 + 16;
    window_build_render_record_image(index, bounds, 0, g_window_image_buffer);
    g_display_object_gs_image_pool[index].priority = 10;
    g_display_object_gs_image_pool[index].flags |= DISPLAY_OBJECT_POP_IN;
    {
        point32_t* base = &g_display_object_gs_image_pool[index].position;
        base->x = -120;
        base->y = -40;
    }

    point.x = 8;
    point.y = 8;
    for (i = 0; i < g_menu_stack_records[g_menu_stack_depth].brave_story.entry_count; i++) {
        window_render_text_entry(index,
            g_menu_stack_records[g_menu_stack_depth].brave_story.entries[i] + TEXT_ID_BRAVE_STORY_ROW_FIRST, point,
            g_window_image_buffer);
        point.y += 16;
    }
    window_load_render_record_image(index, g_window_image_buffer);

    index = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].brave_story.casualty_image = index;
    value = script_variable_get(SCRIPT_VAR_INJURED);
    if (value >= 10000) {
        value = 9999;
    }
    g_text_substitution_values[0] = value;
    value = script_variable_get(SCRIPT_VAR_CASUALTIES);
    if (value >= 10000) {
        value = 9999;
    }
    g_text_substitution_values[1] = value;
    bounds.x = 128;
    bounds.y = 64;
    bounds.w = 92;
    bounds.h = 48;
    window_init_text_record(index, bounds, 0, TEXT_ID_INJURED_CASUALTIES, g_window_image_buffer);
    g_display_object_gs_image_pool[index].priority = 10;
    {
        point32_t* base = &g_display_object_gs_image_pool[index].position;
        base->x = 28;
        base->y = -40;
    }

    g_hud_value_mode = HUD_VALUE_PLAY_TIME;
    g_hud_value = g_save_play_time_hours;
    g_hud_value_secondary = g_save_play_time_minutes;
    g_hud_value_tertiary = g_save_play_time_seconds;

    depth = g_menu_stack_depth;
    /* temp spans two blocks without crossing a call, so global allocation
     * gives the clamp flag and the land star's y sum the target's v1.
     * A saved cursor past the last entry restarts at row 0. */
    temp = g_menu_stack_records[depth].brave_story.entry_count
        < g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY].selected_index + 1;
    if (temp) {
        g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY].selected_index = 0;
    }
    g_menu_stack_records[depth].brave_story.selected_entry
        = g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY].selected_index;
    g_menu_stack_records[depth].brave_story.mode = MENU_STACK_WINDOW_MODE_BROWSE;

    /* Place the windows on the list record: the cursor 16 pixels per saved row, and the two
     * stars by adding the row offsets build_menu_rows stored in their y. */
    index = g_menu_stack_records[depth].brave_story.rows_image;
    g_display_object_animated_pool[g_menu_stack_records[depth].brave_story.cursor_window].position.x
        = g_display_object_gs_image_pool[index].position.x + 6;
    g_display_object_animated_pool[g_menu_stack_records[depth].brave_story.cursor_window].position.y
        = g_display_object_gs_image_pool[index].position.y
        - g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY].selected_index * -16 + 14;
    g_display_object_animated_pool[g_menu_stack_records[depth].brave_story.label_window].position.x
        = g_display_object_gs_image_pool[index].position.x + 3;
    g_display_object_animated_pool[g_menu_stack_records[depth].brave_story.label_window].position.y
        = g_display_object_gs_image_pool[index].position.y - 2;
    g_display_object_animated_pool[g_menu_stack_records[depth].brave_story.land_completion_star].position.x
        = g_display_object_gs_image_pool[index].position.x + 76;
    {
        s32 base_y = g_display_object_gs_image_pool[index].position.y;

        temp = g_display_object_animated_pool[g_menu_stack_records[depth].brave_story.land_completion_star].position.y
            + base_y;
        g_display_object_animated_pool[g_menu_stack_records[depth].brave_story.land_completion_star].position.y = temp;
    }
    g_display_object_animated_pool[g_menu_stack_records[depth].brave_story.treasure_completion_star].position.x
        = g_display_object_gs_image_pool[index].position.x + 48;
    g_menu_stack_depth = depth + 1;
    g_display_object_animated_pool[g_menu_stack_records[depth].brave_story.treasure_completion_star].position.y
        += g_display_object_gs_image_pool[index].position.y;
    g_menu_stack_types[depth] = MENU_STACK_LEVEL_BRAVE_STORY;
}

/* Build the Brave Story rows of the level brave_story_open_menu
 * pushes. The facts row is listed when SCRIPT_VAR_FACTS_ENABLED and any
 * fact flag are set; the story events and persons rows always; the
 * propositions row while any job is active or completed; the unexplored
 * lands and treasures rows once one is found; then Leave. The completion stars
 * show (DISPLAY_OBJECT_BLANK cleared) once all 16 lands or
 * the 31 proposition treasures are found.
 */
static void build_menu_rows(void) {
    s32 count;
    s32 i;

    g_menu_stack_records[g_menu_stack_depth].brave_story.entry_count = 0;
    if (script_variable_get(SCRIPT_VAR_FACTS_ENABLED) != 0) {
        count = 0;
        for (i = 0; i < SCRIPT_VAR_FACT_COUNT; i++) {
            if (script_variable_get(i + SCRIPT_VAR_FACT_FIRST) != 0) {
                count++;
            }
        }
        if (count != 0) {
            g_menu_stack_records[g_menu_stack_depth].brave_story.entries[0] = BRAVE_STORY_ROW_FACTS;
            g_menu_stack_records[g_menu_stack_depth].brave_story.entry_count = 1;
        }
    }
    g_menu_stack_records[g_menu_stack_depth]
        .brave_story.entries[g_menu_stack_records[g_menu_stack_depth].brave_story.entry_count] = BRAVE_STORY_ROW_EVENTS;
    g_menu_stack_records[g_menu_stack_depth]
        .brave_story.entries[g_menu_stack_records[g_menu_stack_depth].brave_story.entry_count + 1]
        = BRAVE_STORY_ROW_PERSONS;
    g_menu_stack_records[g_menu_stack_depth].brave_story.entry_count += 2;

    count = g_proposition_count;
    for (i = 0; i < SCRIPT_VAR_PROPOSITION_COUNT; i++) {
        if (script_variable_get(i + SCRIPT_VAR_PROPOSITION_FIRST) & PROPOSITION_VARIABLE_COMPLETED) {
            count++;
        }
    }
    if (count != 0) {
        g_menu_stack_records[g_menu_stack_depth]
            .brave_story.entries[g_menu_stack_records[g_menu_stack_depth].brave_story.entry_count]
            = BRAVE_STORY_ROW_PROPOSITIONS;
        g_menu_stack_records[g_menu_stack_depth].brave_story.entry_count++;
    }

    count = 0;
    g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth].brave_story.land_completion_star].flags
        |= DISPLAY_OBJECT_BLANK;
    for (i = 0; i < SCRIPT_VAR_UNEXPLORED_LAND_COUNT; i++) {
        if (script_variable_get(i + SCRIPT_VAR_UNEXPLORED_LAND_FIRST) != 0) {
            count++;
        }
    }
    if (count != 0) {
        g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth].brave_story.land_completion_star]
            .position.y = g_menu_stack_records[g_menu_stack_depth].brave_story.entry_count * 16 + 14;
        if (count >= SCRIPT_VAR_UNEXPLORED_LAND_COUNT) {
            g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth].brave_story.land_completion_star]
                .flags &= ~DISPLAY_OBJECT_BLANK;
        }
        g_menu_stack_records[g_menu_stack_depth]
            .brave_story.entries[g_menu_stack_records[g_menu_stack_depth].brave_story.entry_count]
            = BRAVE_STORY_ROW_UNEXPLORED_LANDS;
        g_menu_stack_records[g_menu_stack_depth].brave_story.entry_count++;
    }

    count = 0;
    g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth].brave_story.treasure_completion_star].flags
        |= DISPLAY_OBJECT_BLANK;
    for (i = 0; i < SCRIPT_VAR_TREASURE_COUNT; i++) {
        if (script_variable_get(i + SCRIPT_VAR_TREASURE_FIRST) != 0) {
            count++;
        }
    }
    if (count != 0) {
        count = 0;
        g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth].brave_story.treasure_completion_star]
            .position.y = g_menu_stack_records[g_menu_stack_depth].brave_story.entry_count * 16 + 14;
        for (i = 0; i < SCRIPT_VAR_PROPOSITION_TREASURE_COUNT; i++) {
            if (script_variable_get(i + SCRIPT_VAR_TREASURE_FIRST) != 0) {
                count++;
            }
        }
        if (count >= SCRIPT_VAR_PROPOSITION_TREASURE_COUNT) {
            g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth]
                                               .brave_story.treasure_completion_star]
                .flags &= ~DISPLAY_OBJECT_BLANK;
        }
        g_menu_stack_records[g_menu_stack_depth]
            .brave_story.entries[g_menu_stack_records[g_menu_stack_depth].brave_story.entry_count]
            = BRAVE_STORY_ROW_TREASURES;
        g_menu_stack_records[g_menu_stack_depth].brave_story.entry_count++;
    }
    g_menu_stack_records[g_menu_stack_depth]
        .brave_story.entries[g_menu_stack_records[g_menu_stack_depth].brave_story.entry_count] = BRAVE_STORY_ROW_LEAVE;
    g_menu_stack_records[g_menu_stack_depth].brave_story.entry_count++;
}

/* Return the Brave Story menu to browsing when a sub-level closes: restore
 * its palettes and the idle cursor, show TEXT_ID_BRAVE_STORY_INTRO
 * again and show (with their pop-in) whichever of its records a sub-level
 * hid. */
void brave_story_resume_menu(menu_stack_record_t* level) {
    g_display_object_animated_pool[level->brave_story.cursor_window].palette
        = g_display_object_animated_pool[level->brave_story.label_window].palette
        = g_display_object_gs_image_pool[level->brave_story.rows_image].palette
        = g_display_object_gs_image_pool[level->brave_story.casualty_image].palette = 0;
    g_display_object_animated_pool[level->brave_story.land_completion_star].palette
        = g_display_object_animated_pool[level->brave_story.treasure_completion_star].palette = 0;
    g_display_object_animated_pool[level->brave_story.cursor_window].sequence = DISPLAY_OBJECT_ANIM_CURSOR_IDLE;
    g_display_object_animated_pool[level->brave_story.cursor_window].frame_index
        = g_display_object_animated_pool[level->brave_story.cursor_window].anim_counter = 0;
    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_INTRO, 0);
    if (g_display_object_gs_image_pool[level->brave_story.rows_image].flags & DISPLAY_OBJECT_HIDDEN) {
        g_display_object_animated_pool[level->brave_story.cursor_window].flags &= ~DISPLAY_OBJECT_HIDDEN;
        g_display_object_animated_pool[level->brave_story.label_window].flags &= ~DISPLAY_OBJECT_HIDDEN;
        g_display_object_gs_image_pool[level->brave_story.rows_image].flags &= ~DISPLAY_OBJECT_HIDDEN;
        g_display_object_gs_image_pool[level->brave_story.rows_image].flags |= DISPLAY_OBJECT_POP_IN;
        g_display_object_animated_pool[level->brave_story.land_completion_star].flags &= ~DISPLAY_OBJECT_HIDDEN;
        g_display_object_animated_pool[level->brave_story.treasure_completion_star].flags &= ~DISPLAY_OBJECT_HIDDEN;
    }
    if (g_display_object_gs_image_pool[level->brave_story.casualty_image].flags & DISPLAY_OBJECT_HIDDEN) {
        g_display_object_gs_image_pool[level->brave_story.casualty_image].flags &= ~DISPLAY_OBJECT_HIDDEN;
        g_world_map_flags &= ~WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE;
        g_display_object_gs_image_pool[level->brave_story.casualty_image].flags |= DISPLAY_OBJECT_POP_IN;
    }
    level->brave_story.mode = MENU_STACK_WINDOW_MODE_BROWSE;
}

/* Gray out the Brave Story menu while a sub-level opens over it: the cursor
 * takes palette 10 and restarts its press animation, the side label 6, the
 * frame 2 and both stars 5. Under a help message (FADE_OR_HELP) the
 * injured/casualties record is grayed too; otherwise any row but Persons hides
 * it and the play-time display (WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE).
 *
 * The chained store keeps one main-window index for both cleared fields. */
void brave_story_suspend_menu(menu_stack_record_t* level) {
    g_display_object_animated_pool[level->brave_story.cursor_window].palette = 10;
    g_display_object_animated_pool[level->brave_story.label_window].palette = 6;
    g_display_object_gs_image_pool[level->brave_story.rows_image].palette = 2;
    g_display_object_animated_pool[level->brave_story.land_completion_star].palette = 5;
    g_display_object_animated_pool[level->brave_story.treasure_completion_star].palette = 5;
    g_display_object_animated_pool[level->brave_story.cursor_window].sequence = DISPLAY_OBJECT_ANIM_CURSOR_PRESS;
    g_display_object_animated_pool[level->brave_story.cursor_window].frame_index
        = g_display_object_animated_pool[level->brave_story.cursor_window].anim_counter = 0;
    if (level->brave_story.mode == MENU_STACK_WINDOW_MODE_FADE_OR_HELP) {
        g_display_object_gs_image_pool[level->brave_story.casualty_image].palette = 2;
        return;
    }
    if (level->brave_story.entries[level->brave_story.selected_entry] != BRAVE_STORY_ROW_PERSONS) {
        g_world_map_flags |= WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE;
        g_display_object_gs_image_pool[level->brave_story.casualty_image].flags |= DISPLAY_OBJECT_HIDDEN;
    }
}

/* Input step of the Brave Story list level.
 *
 * Copies the play time into the displayed numeric values, then:
 *  - while input is blocked: once the fade out ends, wait for the message
 *    thread (and, when opened from the title, the music queue), pop the level
 *    and either return to the title or fade the map back in and push the
 *    entry window level;
 *  - after the goodbye message: Circle or Cross starts the fade out and the
 *    world-map music (from the title, fades out and unloads the music);
 *  - otherwise: Cross and the Leave row show the goodbye message and release
 *    the level's windows; Select shows the highlighted row's help; Circle
 *    opens the highlighted row's list; Up and Down move the cursor with
 *    wrap-around, stepping the window record's y by 16.
 *
 * The cancel path and the Leave row each spell out the window-count release;
 * jump2 cross-jumps them after the two count loads. The target reloads the
 * cursor after storing it to the saved cursor slot, which an array element store makes
 * possible (a scalar store does not alias the level field). The wrap-to-bottom step is written `y
 * -= n * -16` to keep y as the first addu operand.
 */
void brave_story_update_menu(menu_stack_record_t* level) {
    u32 flags;
    u32 buttons;

    g_hud_value = g_save_play_time_hours;
    g_hud_value_secondary = g_save_play_time_minutes;
    g_hud_value_tertiary = g_save_play_time_seconds;

    if (g_display_object_gs_image_pool[level->brave_story.casualty_image].flags & DISPLAY_OBJECT_POP_IN) {
        return;
    }

    flags = g_world_map_flags;
    if (flags & WORLD_MAP_FLAG_INPUT_BLOCKED) {
        if (level->brave_story.mode == MENU_STACK_WINDOW_MODE_FADE_OR_HELP && !(flags & WORLD_MAP_FLAG_FADING)) {
            level->brave_story.mode = MENU_STACK_WINDOW_MODE_LEAVE_WAIT;
            g_world_map_flags = flags | WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE;
            world_map_clear_image_buffers(1);
        }
        if (level->brave_story.mode != MENU_STACK_WINDOW_MODE_LEAVE_WAIT) {
            return;
        }
        if (thread_is_running(WORLD_MAP_THREAD_SLOT_MESSAGE)) {
            return;
        }
        if ((g_world_map_flags & WORLD_MAP_FLAG_TITLE_BRAVE_STORY) && g_music_queue.count != 0) {
            return;
        }

        g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED;
        display_object_set_queues_enabled(1);
        g_menu_stack_depth--;
        g_world_map_flags &= ~(
            WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE | WORLD_MAP_FLAG_HIDE_CALENDAR_DATE | WORLD_MAP_FLAG_HIDE_LOCATION_LABEL);
        menu_stack_dispatch_suspend();

        /* Opened from the title screen: go back there instead of to the map. */
        if (g_world_map_flags & WORLD_MAP_FLAG_TITLE_BRAVE_STORY) {
            g_world_map_flags = (g_world_map_flags ^ (WORLD_MAP_FLAG_RUNNING | WORLD_MAP_FLAG_TITLE_BRAVE_STORY))
                | WORLD_MAP_FLAG_RETURN_TO_TITLE;
            return;
        }
        world_map_start_fade(WORLD_MAP_FADE_REDRAW_MAP, 16);
        world_map_open_menu_level();
        return;
    }

    if (level->brave_story.mode == MENU_STACK_WINDOW_MODE_LEAVE_MESSAGE) {
        if (!(g_world_map_input_new_button_presses & (PSX_PAD_CIRCLE | PSX_PAD_CROSS))) {
            return;
        }
        level->brave_story.mode = MENU_STACK_WINDOW_MODE_FADE_OR_HELP;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, 0, -1, 0);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
        world_map_start_fade(WORLD_MAP_FADE_OUT, 16);
        if (g_world_map_flags & WORLD_MAP_FLAG_TITLE_BRAVE_STORY) {
            music_queue_add(MUSIC_QUEUE_COMMAND_FADE_OUT, 0x10);
            music_queue_add(MUSIC_QUEUE_COMMAND_UNLOAD, 0);
        } else {
            music_queue_start_track(MUSIC_QUEUE_TRACK(1, MUSIC_WORLD_MAP));
        }
        g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY].selected_index = 0;
        return;
    }

    if (g_music_queue.count != 0) {
        return;
    }

    buttons = g_world_map_input_new_button_presses;
    if (buttons & PSX_PAD_CROSS) {
        sound_play_effect(SOUND_SFX_CANCEL);
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_GOODBYE, 0);
        level->brave_story.mode = MENU_STACK_WINDOW_MODE_LEAVE_MESSAGE;

        /* Release the level's four windows and two render records: six queue entries. */
        g_display_object_animated_count -= 4;
        g_display_object_image_count -= 2;
        g_display_object_queue_count -= 6;
        return;
    }

    if (buttons & PSX_PAD_SELECT) {
        level->brave_story.mode = MENU_STACK_WINDOW_MODE_FADE_OR_HELP;
        brave_story_suspend_menu(level);
        menu_stack_open_message(
            s_brave_story_help_text_ids[level->brave_story.entries[level->brave_story.selected_entry]]
                | HELP_TEXT_ID_MENU_COMMAND_BASE,
            1);
        return;
    }

    if (buttons & PSX_PAD_CIRCLE) {
        sound_play_effect(SOUND_SFX_CONFIRM);
        g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY].selected_index
            = level->brave_story.selected_entry;
        switch (level->brave_story.entries[level->brave_story.selected_entry]) {
        case BRAVE_STORY_ROW_FACTS:
            message_load_block_if_changed(MESSAGE_BLOCK_FACTS);
            brave_story_suspend_menu(level);
            g_display_object_animated_pool[level->brave_story.cursor_window].sequence
                = DISPLAY_OBJECT_ANIM_CURSOR_PRESS;
            brave_story_open_fact_list();
            return;
        case BRAVE_STORY_ROW_EVENTS:
            message_load_block_if_changed(MESSAGE_BLOCK_STORY_EVENTS);
            brave_story_suspend_menu(level);
            g_display_object_animated_pool[level->brave_story.cursor_window].sequence
                = DISPLAY_OBJECT_ANIM_CURSOR_PRESS;
            open_event_list();
            return;
        case BRAVE_STORY_ROW_PERSONS:
            brave_story_suspend_menu(level);
            g_display_object_animated_pool[level->brave_story.cursor_window].sequence
                = DISPLAY_OBJECT_ANIM_CURSOR_PRESS;
            open_person_list();
            return;
        case BRAVE_STORY_ROW_PROPOSITIONS:
            message_load_block_if_changed(MESSAGE_BLOCK_BRAVE_STORY_PROPOSITIONS);
            brave_story_suspend_menu(level);
            open_propositions_level();
            return;
        case BRAVE_STORY_ROW_UNEXPLORED_LANDS:
            message_load_block_if_changed(MESSAGE_BLOCK_UNEXPLORED_LANDS);
            brave_story_suspend_menu(level);
            g_display_object_animated_pool[level->brave_story.cursor_window].sequence
                = DISPLAY_OBJECT_ANIM_CURSOR_PRESS;
            open_unexplored_land_list();
            return;
        case BRAVE_STORY_ROW_TREASURES:
            message_load_block_if_changed(MESSAGE_BLOCK_TREASURES);
            brave_story_suspend_menu(level);
            g_display_object_animated_pool[level->brave_story.cursor_window].sequence
                = DISPLAY_OBJECT_ANIM_CURSOR_PRESS;
            open_treasure_list();
            return;
        case BRAVE_STORY_ROW_LEAVE:
            /* The same goodbye and release as the cancel path above. */
            thread_set_parameters(
                WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_GOODBYE, 0);
            level->brave_story.mode = MENU_STACK_WINDOW_MODE_LEAVE_MESSAGE;
            g_display_object_animated_count -= 4;
            g_display_object_image_count -= 2;
            g_display_object_queue_count -= 6;
            return;
        }
        return;
    }

    if (input_update_repeat(PSX_PAD_UP)) {
        if (level->brave_story.selected_entry != 0) {
            g_display_object_animated_pool[level->brave_story.cursor_window].position.y -= 16;
            level->brave_story.selected_entry--;
        } else {
            g_display_object_animated_pool[level->brave_story.cursor_window].position.y
                -= (level->brave_story.entry_count - 1) * -16;
            level->brave_story.selected_entry = level->brave_story.entry_count - 1;
        }
        sound_play_effect(SOUND_SFX_CURSOR_MOVE);
    }

    if (input_update_repeat(PSX_PAD_DOWN)) {
        if (level->brave_story.selected_entry < level->brave_story.entry_count - 1) {
            g_display_object_animated_pool[level->brave_story.cursor_window].position.y += 16;
            level->brave_story.selected_entry++;
        } else {
            g_display_object_animated_pool[level->brave_story.cursor_window].position.y
                -= (level->brave_story.entry_count - 1) * 16;
            level->brave_story.selected_entry = 0;
        }
        sound_play_effect(SOUND_SFX_CURSOR_MOVE);
    }
}

/* Opens the Brave Story's Record list: every story event whose script
 * variable (SCRIPT_VAR_STORY_EVENT_FIRST + index) is set, by name
 * (TEXT_ID_STORY_EVENT_NAME_BASE + index), up to eight rows at (76, 79),
 * 148 wide, and pushes MENU_STACK_LEVEL_BRAVE_STORY_EVENTS. Twin of
 * open_treasure_list, but walks the output arrays by pointer. */
static void open_event_list(void) {
    window_panel_layout_t layout;
    point32_t origin;
    s16* values;
    s16* colors;
    s32 count;
    s32 i;
    s32 record_index;

    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_INTRO, 0);
    count = 0;
    i = 0; /* zeroed ahead of the row pointers, as the target schedules it */
    colors = g_menu_stack_row_text_colors;
    values = g_menu_stack_entry_values;
    for (; i < SCRIPT_VAR_STORY_EVENT_COUNT; i++) {
        if (script_variable_get(i + SCRIPT_VAR_STORY_EVENT_FIRST) != 0) {
            *values = i + TEXT_ID_STORY_EVENT_NAME_BASE;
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
    layout.text_width = 148;
    origin.x = 76;
    layout.visible_rows = i;
    origin.y = 79;
    menu_stack_restore_cursor(MENU_STACK_CURSOR_SLOT_EVENTS, count, i);
    window_start_panel_thread(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL,
        g_menu_stack_records[g_menu_stack_depth].panel.entry_count, &layout, &origin);
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
    g_menu_stack_ot_offset = 9;
    record_index = g_menu_stack_depth;
    g_world_map_flags |= WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE;
    g_menu_stack_types[record_index] = MENU_STACK_LEVEL_BRAVE_STORY_EVENTS;
    g_menu_stack_depth = record_index + 1;
}

/* Resume handler of the story events list: block Circle, Cross and Select for the
 * levels underneath and show TEXT_ID_BRAVE_STORY_INTRO again. */
void brave_story_resume_event_list(menu_stack_record_t* unused_level) {
    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_INTRO, 0);
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
}

/* Withholds every button from the WORLD menu frame while the next menu level
 * runs. The caller hands in its menu level; the target reads no argument. */
void brave_story_suspend_event_list(menu_stack_record_t* unused_level) {
    g_menu_blocked_buttons = -1;
}

/* Input step of the story events list; twin of brave_story_update_person_list_input with help
 * HELP_TEXT_ID_EVENTS. Cancel and confirm wait for file loading to finish; a
 * confirmed entry's value is passed to brave_story_open_event_detail. */
void brave_story_update_event_list_input(menu_stack_record_t* level) {
    if ((g_world_map_flags & WORLD_MAP_FLAG_INPUT_BLOCKED) && !thread_is_running(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL)) {
        g_menu_blocked_buttons = 0;
        g_menu_stack_ot_offset = 1;
        g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED;
        g_menu_stack_depth--;
        if (level->panel.result != 0) {
            menu_stack_store_cursor(MENU_STACK_CURSOR_SLOT_EVENTS);
            brave_story_open_event_detail(
                g_menu_stack_entry_values[g_window_panel_render_state.selected_index] & TEXT_ID_ENTRY_MASK);
            return;
        }
        g_display_object_gs_image_pool[g_menu_stack_records[g_menu_stack_depth - 1].brave_story.casualty_image].flags
            |= DISPLAY_OBJECT_POP_IN;
        menu_stack_clear_cursor(MENU_STACK_CURSOR_SLOT_EVENTS);
        menu_stack_dispatch_resume();
        return;
    }
    if ((g_world_map_input_new_button_presses & PSX_PAD_CROSS) && g_file_cd_state.state == FILE_LOAD_STATE_IDLE) {
        sound_play_effect(SOUND_SFX_CANCEL);
        level->panel.result = 0;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_SELECT) && level->panel.entry_count != 0) {
        brave_story_suspend_event_list(level);
        menu_stack_open_message(HELP_TEXT_ID_EVENTS, 1);
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_CIRCLE) && level->panel.entry_count != 0
        && g_file_cd_state.state == FILE_LOAD_STATE_IDLE) {
        sound_play_effect(SOUND_SFX_CONFIRM);
        level->panel.result = 1;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
    }
}

/* Pushes MENU_STACK_LEVEL_BRAVE_STORY_EVENT for story event `value`: records
 * the entry on the new level, sets up g_text_window on its
 * text (TEXT_ID_WORLD_MESSAGE_BASE + value, from the story events message
 * block) with no substitutions, hides the Brave Story menu's four windows and
 * frame, and says TEXT_ID_BRAVE_STORY_ENTRY_INFO with the event's name.
 *
 * Masked-identical to open_fact_detail across all 165
 * instructions. The two differ only in the name base substituted
 * (TEXT_ID_FACT_NAME_BASE there), the menu level type and the frame size.
 *
 * Matching constraint: the constant switch, with the selected case last,
 * keeps image_position.y at its absolute address while later stores reuse
 * the text_id base. This spelling does not establish the original source.
 *
 * The depth is spelled as the global at every use rather than cached in a
 * local: the target re-reads g_menu_stack_depth after each call.
 *
 * The frame is 32 bytes against the twin's 24: the target reserves eight bytes
 * below its two saved registers that it never touches, reproduced by the
 * unused local. */
void brave_story_open_event_detail(s32 value) {
    s32 unused[2]; /* unreferenced; measured: keeps the target's stack frame */
    s32 coordinate_mode = 1;

    g_menu_stack_records[g_menu_stack_depth].story_event_index = value;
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
    g_text_substitution_values[0] = value + TEXT_ID_STORY_EVENT_NAME_BASE;
    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_ENTRY_INFO, 0);
    g_menu_stack_types[g_menu_stack_depth] = MENU_STACK_LEVEL_BRAVE_STORY_EVENT;
    g_menu_stack_depth++;
}

/* Input step of a story event's text page. Triangle replays the event: it
 * sets SCRIPT_VAR_CURRENT_EVENT and SCRIPT_VAR_EVENT_REPLAY (so the replay
 * leaves the story's progress alone) and fades out, and once the fade ends
 * the world loop stops with WORLD_MAP_FLAG_STORY_EVENT_REPLAY, saving the
 * list cursor and the weather variable. When the text window closes, the
 * story event list reopens. */
void brave_story_update_event_detail_input(menu_stack_record_t* level) {
    s32 depth;
    s32 index;
    s32 value;
    u32 flags;

    if (g_display_object_gs_image_pool[g_text_window.render_record_index].flags & DISPLAY_OBJECT_POP_IN) {
        return;
    }

    if ((g_world_map_flags & WORLD_MAP_FLAG_INPUT_BLOCKED) && !thread_is_running(WORLD_MAP_THREAD_SLOT_MESSAGE)) {
        flags = g_world_map_flags;
        if (!(flags & WORLD_MAP_FLAG_FADING)) {
            value = level->story_event_index;
            g_brave_story_saved_list_cursor_state = g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_EVENTS];
            g_world_map_flags = (flags ^ WORLD_MAP_FLAG_RUNNING) | WORLD_MAP_FLAG_STORY_EVENT_REPLAY;
            g_brave_story_replay_story_event_index = value;
            g_brave_story_saved_weather_variable = script_variable_get(SCRIPT_VAR_WEATHER);
            return;
        }
    }

    if (g_world_map_input_new_button_presses & PSX_PAD_TRIANGLE) {
        script_variable_set(SCRIPT_VAR_EVENT_REPLAY, 1);
        script_variable_set(SCRIPT_VAR_CURRENT_EVENT, g_brave_story_event_ids[level->story_event_index]);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
        world_map_start_fade(WORLD_MAP_FADE_OUT, 16);
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, 0, -1, 0);
        sound_play_effect(SOUND_SFX_CONFIRM);
        music_queue_add(MUSIC_QUEUE_COMMAND_FADE_OUT, 0x10);
        return;
    }

    if (window_update_paged_text(&g_text_window) != 0) {
        return;
    }

    sound_play_effect(SOUND_SFX_CANCEL);
    depth = g_menu_stack_depth;
    index = depth - 2;
    g_display_object_gs_image_pool[g_menu_stack_records[index].brave_story.rows_image].flags |= DISPLAY_OBJECT_POP_IN;
    g_display_object_animated_pool[g_menu_stack_records[index].brave_story.cursor_window].flags
        &= ~DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[g_menu_stack_records[index].brave_story.label_window].flags
        &= ~DISPLAY_OBJECT_HIDDEN;
    g_display_object_gs_image_pool[g_menu_stack_records[index].brave_story.rows_image].flags &= ~DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[g_menu_stack_records[index].brave_story.land_completion_star].flags
        &= ~DISPLAY_OBJECT_HIDDEN;
    g_menu_stack_depth = depth - 1;
    g_display_object_animated_pool[g_menu_stack_records[index].brave_story.treasure_completion_star].flags
        &= ~DISPLAY_OBJECT_HIDDEN;
    open_event_list();
}

/* Opens the Brave Story's Persons list: every person whose profile variable
 * (SCRIPT_VAR_PERSON_PROFILE_FIRST + person) is set, by the name of that
 * profile (TEXT_ID_PERSON_PROFILE_NAME_BASE + person * 16 + profile), up to
 * eight rows at (128, 80), 96 wide; hides the injured/casualties record
 * and pushes MENU_STACK_LEVEL_BRAVE_STORY_PERSONS. Twin of
 * open_work_history. */
static void open_person_list(void) {
    window_panel_layout_t layout;
    point32_t origin;
    s16* values;
    s16* colors;
    s32 count;
    s32 i;
    s32 value;
    s32 record_index;

    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_INTRO, 0);
    count = 0;
    i = 0; /* zeroed ahead of the row pointers, as the target schedules it */
    colors = g_menu_stack_row_text_colors;
    values = g_menu_stack_entry_values;
    for (; i < SCRIPT_VAR_PERSON_PROFILE_COUNT; i++) {
        value = script_variable_get(i + SCRIPT_VAR_PERSON_PROFILE_FIRST);
        if (value != 0) {
            *values = TEXT_ID_PERSON_PROFILE_NAME_BASE + (i << 4) + value;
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
    layout.text_width = 96;
    origin.x = 128;
    layout.visible_rows = i;
    origin.y = 80;
    menu_stack_restore_cursor(MENU_STACK_CURSOR_SLOT_PERSONS, count, i);
    window_start_panel_thread(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL,
        g_menu_stack_records[g_menu_stack_depth].panel.entry_count, &layout, &origin);
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
    g_menu_stack_ot_offset = 9;
    record_index = g_menu_stack_depth;
    g_world_map_flags |= WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE;
    g_display_object_gs_image_pool[g_menu_stack_records[record_index - 1].brave_story.casualty_image].flags
        |= DISPLAY_OBJECT_HIDDEN;
    g_menu_stack_types[record_index] = MENU_STACK_LEVEL_BRAVE_STORY_PERSONS;
    g_menu_stack_depth = record_index + 1;
}

/* Resume handler of the persons list: block Circle, Cross and Select for the
 * levels underneath and show TEXT_ID_BRAVE_STORY_INTRO again. */
void brave_story_resume_person_list(menu_stack_record_t* unused_level) {
    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_INTRO, 0);
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
}

/* Withholds every button from the WORLD menu frame while the next menu level
 * runs. The caller hands in its menu level; the target reads no argument. */
void brave_story_suspend_person_list(menu_stack_record_t* unused_level) {
    g_menu_blocked_buttons = -1;
}

/* Input step of the persons list opened by open_person_list; twin of
 * brave_story_update_unexplored_land_list_input with HELP_TEXT_ID_PERSONS.
 * Canceling pops the injured/casualties record back in; a confirmed entry's
 * value is passed to open_person_detail. */
void brave_story_update_person_list_input(menu_stack_record_t* level) {
    if ((g_world_map_flags & WORLD_MAP_FLAG_INPUT_BLOCKED) && !thread_is_running(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL)) {
        g_menu_blocked_buttons = 0;
        g_menu_stack_ot_offset = 1;
        g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED;
        g_menu_stack_depth--;
        if (level->panel.result != 0) {
            menu_stack_store_cursor(MENU_STACK_CURSOR_SLOT_PERSONS);
            open_person_detail(
                g_menu_stack_entry_values[g_window_panel_render_state.selected_index] & TEXT_ID_ENTRY_MASK);
            return;
        }
        g_display_object_gs_image_pool[g_menu_stack_records[g_menu_stack_depth - 1].brave_story.casualty_image].flags
            |= DISPLAY_OBJECT_POP_IN;
        menu_stack_clear_cursor(MENU_STACK_CURSOR_SLOT_PERSONS);
        menu_stack_dispatch_resume();
        return;
    }
    if (g_world_map_input_new_button_presses & PSX_PAD_CROSS) {
        sound_play_effect(SOUND_SFX_CANCEL);
        level->panel.result = 0;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_SELECT) && level->panel.entry_count != 0) {
        brave_story_suspend_person_list(level);
        menu_stack_open_message(HELP_TEXT_ID_PERSONS, 1);
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_CIRCLE) && level->panel.entry_count != 0) {
        sound_play_effect(SOUND_SFX_CONFIRM);
        level->panel.result = 1;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
    }
}

/* Opens the detail view (MENU_STACK_LEVEL_BRAVE_STORY_PERSON) of a person
 * chosen in brave_story_update_person_list_input: value is person * 16 + profile.
 * It loads the message block of the person's group of 16 (blocks 6 on),
 * appends a hidden render record for the portrait, hides the Brave Story menu
 * and says TEXT_ID_RAMZA_INFO with his title (person 0) or
 * TEXT_ID_BRAVE_STORY_ENTRY_INFO with the profile's name.
 *
 * The unused 48-byte local reproduces the target's frame size. */
static void open_person_detail(s32 value) {
    u8 unused[0x30];
    s32 variable;
    s32 index;
    s32 depth;

    variable = value >> 4;
    message_load_block_if_changed(variable / 16 + 6);
    g_menu_stack_records[g_menu_stack_depth].detail.value = value;
    index = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].detail.render_index = index;
    g_display_object_gs_image_pool[index].flags
        = (g_display_object_gs_image_pool[index].flags & ~DISPLAY_OBJECT_8BIT_CLUT) | DISPLAY_OBJECT_HIDDEN;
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
    if (variable == 0) {
        g_text_substitution_values[0] = (value & 0xF) + TEXT_ID_RAMZA_TITLE_FIRST;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_RAMZA_INFO, 0);
    } else {
        g_text_substitution_values[0] = value + TEXT_ID_PERSON_PROFILE_NAME_BASE;
        thread_set_parameters(
            WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_ENTRY_INFO, 0);
    }
    depth = g_menu_stack_depth;
    g_menu_stack_records[depth].detail.phase = BRAVE_STORY_DETAIL_PHASE_LOAD;
    g_menu_stack_records[depth].detail.timer = 0;
    g_menu_stack_types[depth] = MENU_STACK_LEVEL_BRAVE_STORY_PERSON;
    g_menu_stack_depth = depth + 1;
}

/* The dialog portrait value that stands for none: BUILD seeds the variable with it, and a profile's text that names a
 * portrait replaces it. */
enum { BRAVE_STORY_NO_PORTRAIT = 0xff };

/* Per-frame step of a person's detail level.
 *
 * LOAD waits for the message block. BUILD (from the eighth frame, once the
 * message box is ready) sets up the shared scrollable text window on the
 * profile's text, with Ramza's title and age or the person's age substituted,
 * and binds the portrait render record to the texture rectangle of the
 * portrait POLY_FT4. The portrait id also selects its CLUT: four 16-color
 * CLUTs to a VRAM row from (640, 496), ten rows to a group of 40
 * portraits, each group 64 pixels further right. POP_IN shows the portrait
 * once the text window has opened; SHOWN pops the level back to the persons
 * list once the text window has finished.
 *
 * The unused RECT reserves the 8 bytes that put the descriptor
 * at sp+0x18, and page_x keeps the target's (column + 640) association. */
void brave_story_update_person_detail(menu_stack_record_t* level) {
    RECT rect;
    POLY_FT4 portrait;
    s32 entry;
    s32 character;
    s32 render_index;
    s32 depth;
    s32 value;
    s32 page_x;
    RECT* bounds;
    CVECTOR* color;
    point32_t* base;

    switch (level->detail.phase) {
    case BRAVE_STORY_DETAIL_PHASE_LOAD:
        level->detail.timer++;
        if (g_file_cd_state.state == FILE_LOAD_STATE_IDLE) {
            level->detail.phase++;
        }
        return;
    case BRAVE_STORY_DETAIL_PHASE_BUILD:
        if (level->detail.timer < 8 || !menu_screen_is_dialog_waiting()) {
            level->detail.timer++;
            return;
        }
        script_variable_set(SCRIPT_VAR_DIALOG_PORTRAIT, BRAVE_STORY_NO_PORTRAIT);
        entry = level->detail.value;
        g_text_window.image_position.y = 112;
        g_text_window.base.x = -122;
        g_text_window.base.y = -40;
        g_text_window.text_width = 220;
        g_text_window.rows_per_page = 8;
        g_text_window.priority = 9;
        g_text_window.image_position.x = 0;
        g_text_window.image_coordinate_mode = 1;
        character = entry >> 4;
        g_text_window.text_id = (entry & 0xFF) | TEXT_ID_WORLD_MESSAGE_BASE;
        if (character == 0) {
            g_text_window.text_substitutions[0] = g_text_substitution_values[0];
            g_text_window.text_substitutions[1] = g_brave_story_character_ages[0];
        } else {
            g_text_window.text_substitutions[0] = g_brave_story_character_ages[character];
            g_text_window.text_substitutions[1] = -1;
        }
        g_text_window.extra_render_index = -1;
        window_open_paged_text(&g_text_window);
        value = script_variable_get(SCRIPT_VAR_DIALOG_PORTRAIT);
        render_index = level->detail.render_index;
        if (value != BRAVE_STORY_NO_PORTRAIT) {
            portrait_build_wldface_poly(&portrait, value);
            page_x = 640;
            g_display_object_gs_image_pool[render_index].clut.x = ((value / 40) << 6) + ((value % 4) * 16 + page_x);
            g_display_object_gs_image_pool[render_index].clut.y = ((value % 40) / 4) + 496;
            g_display_object_gs_image_pool[render_index].tpage = portrait.tpage;
            /* The rectangle at +0x28 and the color triple at +0x30 are written
             * through their own addresses; the rectangle and the base point are
             * then copied as blocks into the text window's extra-record fields. */
            bounds = &g_display_object_gs_image_pool[render_index].bounds;
            bounds->x = portrait.u0;
            bounds->y = portrait.v0;
            bounds->w = portrait.u1 - portrait.u0;
            bounds->h = portrait.v2 - portrait.v0;
            color = &g_display_object_gs_image_pool[render_index].color;
            color->b = color->g = color->r = 0x80;
            g_display_object_gs_image_pool[render_index].pop_in_step = 0;
            base = &g_display_object_gs_image_pool[render_index].position;
            base->x = -114;
            base->y = -34;
            g_display_object_gs_image_pool[render_index].priority = 9;
            g_text_window.extra_render_index = render_index;
            g_text_window.extra_base = *base;
            g_text_window.extra_bounds = g_display_object_gs_image_pool[render_index].bounds;
        } else {
            g_display_object_gs_image_pool[render_index].flags |= DISPLAY_OBJECT_BLANK;
        }
        level->detail.phase++;
        return;
    case BRAVE_STORY_DETAIL_PHASE_POP_IN:
        if (!(g_display_object_gs_image_pool[g_text_window.render_record_index].flags & DISPLAY_OBJECT_POP_IN)) {
            g_display_object_gs_image_pool[level->detail.render_index].flags &= ~DISPLAY_OBJECT_HIDDEN;
            level->detail.phase = BRAVE_STORY_DETAIL_PHASE_SHOWN;
        }
        return;
    default:
        if (window_update_paged_text(&g_text_window) == 0) {
            depth = g_menu_stack_depth;
            g_display_object_gs_image_pool[g_menu_stack_records[depth - 2].brave_story.rows_image].flags
                |= DISPLAY_OBJECT_POP_IN;
            g_display_object_animated_pool[g_menu_stack_records[depth - 2].brave_story.cursor_window].flags
                &= ~DISPLAY_OBJECT_HIDDEN;
            g_display_object_animated_pool[g_menu_stack_records[depth - 2].brave_story.label_window].flags
                &= ~DISPLAY_OBJECT_HIDDEN;
            g_display_object_gs_image_pool[g_menu_stack_records[depth - 2].brave_story.rows_image].flags
                &= ~DISPLAY_OBJECT_HIDDEN;
            g_menu_stack_depth = depth - 1;
            g_display_object_animated_pool[g_menu_stack_records[depth - 2].brave_story.land_completion_star].flags
                &= ~DISPLAY_OBJECT_HIDDEN;
            g_display_object_image_count--;
            g_display_object_queue_count--;
            g_display_object_animated_pool[g_menu_stack_records[depth - 2].brave_story.treasure_completion_star].flags
                &= ~DISPLAY_OBJECT_HIDDEN;
            open_person_list();
        }
    }
}

/* tutorial topics */

/* The do/while (0) wrapper is load-bearing: written out as plain statements, the loop body
 * loses its loop notes and tutorial_open_topic_list no longer matches. */
#define append_panel_list_entry(count, value)                                                                          \
    do {                                                                                                               \
        g_menu_stack_entry_values[count] = value;                                                                      \
        g_menu_stack_row_text_colors[count] = 0;                                                                       \
        count = (count) + 1;                                                                                           \
    } while (0)

/* Opens the list of the 41 tutorial topics (TEXT_ID_TIP_NAME_BASE + topic),
 * up to eight rows at (84, 80), 140 wide, and pushes
 * MENU_STACK_LEVEL_TUTORIAL_TOPICS.
 *
 * The list is indexed by `count` rather than `i`; indexing by `i` lets loop.c
 * fold the final count to the constant 41. */
void tutorial_open_topic_list(void) {
    window_panel_layout_t layout;
    point32_t origin;
    s32 count = 0;
    s32 i;
    s32 visible;
    s32 record_index;

    for (i = 0; i < 41; i++) {
        append_panel_list_entry(count, i + TEXT_ID_TIP_NAME_BASE);
    }
    g_menu_stack_records[g_menu_stack_depth].panel.entry_count = count;
    if (count < 8) {
        visible = count;
    } else {
        visible = 8;
    }
    layout.text_width = 140;
    origin.x = 84;
    layout.visible_rows = visible;
    origin.y = 80;
    menu_stack_restore_cursor(MENU_STACK_CURSOR_SLOT_TUTORIAL_TOPICS, count, visible);
    window_start_panel_thread(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL,
        g_menu_stack_records[g_menu_stack_depth].panel.entry_count, &layout, &origin);
    record_index = g_menu_stack_depth;
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
    g_menu_stack_ot_offset = 9;
    g_menu_stack_types[record_index] = MENU_STACK_LEVEL_TUTORIAL_TOPICS;
    g_menu_stack_depth = record_index + 1;
}

/* Resume handler of the tutorial topics list: block Circle, Cross and Select from the WORLD menu
 * frame again. */
void tutorial_resume_topic_list(menu_stack_record_t* unused_level) {
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
}

/* Withholds every button from the WORLD menu frame while the next menu level
 * runs. The caller hands in its menu level; the target reads no argument. */
void tutorial_suspend_topic_list(menu_stack_record_t* unused_level) {
    g_menu_blocked_buttons = -1;
}

/* Input step of the tutorial topics list; twin of
 * brave_story_update_treasure_list_input with HELP_TEXT_ID_TUTORIAL_TIPS. A confirmed
 * topic's value is passed to open_topic. */
void tutorial_update_topic_list_input(menu_stack_record_t* level) {
    if ((g_world_map_flags & WORLD_MAP_FLAG_INPUT_BLOCKED) && !thread_is_running(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL)) {
        g_menu_blocked_buttons = 0;
        g_menu_stack_ot_offset = 1;
        g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED;
        g_menu_stack_depth--;
        if (level->panel.result != 0) {
            menu_stack_store_cursor(MENU_STACK_CURSOR_SLOT_TUTORIAL_TOPICS);
            open_topic(g_menu_stack_entry_values[g_window_panel_render_state.selected_index] & TEXT_ID_ENTRY_MASK);
            return;
        }
        menu_stack_clear_cursor(MENU_STACK_CURSOR_SLOT_TUTORIAL_TOPICS);
        menu_stack_dispatch_resume();
        return;
    }
    if ((g_world_map_input_new_button_presses & PSX_PAD_CROSS) && g_file_cd_state.state == FILE_LOAD_STATE_IDLE) {
        sound_play_effect(SOUND_SFX_CANCEL);
        level->panel.result = 0;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_SELECT) && level->panel.entry_count != 0) {
        tutorial_suspend_topic_list(level);
        menu_stack_open_message(HELP_TEXT_ID_TUTORIAL_TIPS, 1);
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_CIRCLE) && level->panel.entry_count != 0
        && g_file_cd_state.state == FILE_LOAD_STATE_IDLE) {
        sound_play_effect(SOUND_SFX_CONFIRM);
        level->panel.result = 1;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
    }
}

/* Pushes MENU_STACK_LEVEL_TUTORIAL_TOPIC: records the topic on the new
 * level, sets up g_text_window on the topic's text
 * (TEXT_ID_WORLD_MESSAGE_BASE + topic), and hides the tutorial menu's two
 * windows and frame. tutorial_update_topic
 * steps the window and pops the level, showing all three again.
 *
 * Matching constraint: the constant switch, with the selected case last,
 * keeps image_position.y at its absolute address while later stores reuse
 * the text_id base. This spelling does not establish the original source.
 *
 * The menu-stack type store comes last so the
 * compiler scales depth by four late and in place, forcing the copy into v0
 * for depth + 1. */
static void open_topic(s32 topic) {
    s32 coordinate_mode = 1;
    s32 depth;

    g_menu_stack_records[g_menu_stack_depth].tutorial_topic_index = topic;
    g_text_window.text_id = topic + TEXT_ID_WORLD_MESSAGE_BASE;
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
    depth = g_menu_stack_depth;
    g_display_object_animated_pool[g_menu_stack_records[depth - 1].tutorial_menu.cursor_window].flags
        |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[g_menu_stack_records[depth - 1].tutorial_menu.label_window].flags
        |= DISPLAY_OBJECT_HIDDEN;
    g_menu_stack_depth = depth + 1;
    g_display_object_gs_image_pool[g_menu_stack_records[depth - 1].tutorial_menu.rows_image].flags
        |= DISPLAY_OBJECT_HIDDEN;
    g_menu_stack_types[depth] = MENU_STACK_LEVEL_TUTORIAL_TOPIC;
}

/* Step of the tutorial topic text level pushed by
 * open_topic: once the text window has
 * closed (window_update_paged_text), pop the level, show the
 * tutorial menu's windows and frame again and reopen the topic list. */
void tutorial_update_topic(menu_stack_record_t* unused_level) {
    s32 depth;

    if (!(g_display_object_gs_image_pool[g_text_window.render_record_index].flags & DISPLAY_OBJECT_POP_IN)
        && window_update_paged_text(&g_text_window) == 0) {
        sound_play_effect(SOUND_SFX_CANCEL);
        depth = g_menu_stack_depth;
        g_display_object_gs_image_pool[g_menu_stack_records[depth - 2].tutorial_menu.rows_image].flags
            |= DISPLAY_OBJECT_POP_IN;
        g_display_object_animated_pool[g_menu_stack_records[depth - 2].tutorial_menu.cursor_window].flags
            &= ~DISPLAY_OBJECT_HIDDEN;
        g_display_object_animated_pool[g_menu_stack_records[depth - 2].tutorial_menu.label_window].flags
            &= ~DISPLAY_OBJECT_HIDDEN;
        g_menu_stack_depth = depth - 1;
        g_display_object_gs_image_pool[g_menu_stack_records[depth - 2].tutorial_menu.rows_image].flags
            &= ~DISPLAY_OBJECT_HIDDEN;
        tutorial_open_topic_list();
    }
}

/* propositions */

/* The unit unit_panel_prepare_party_unit loads from a party slot for the status panels. */
static battle_unit_t s_unit_panel_unit;

/* Push the Brave Story's job category menu (MENU_STACK_LEVEL_BRAVE_STORY_PROPOSITIONS).
 *
 * The active-jobs row is listed while any proposition is dispatched and the
 * completed-jobs row once any proposition is completed; each draws
 * TEXT_ID_PROPOSITION_CATEGORY_ROW_FIRST + row. The Brave Story menu
 * is hidden underneath. The cursor is restored from
 * MENU_STACK_CURSOR_SLOT_BRAVE_STORY_PROPOSITIONS (reset when out of range).
 *
 * `value` holds the cursor and then the reloaded main-window index: as one
 * multi-set variable it is left to global allocation, which gives the
 * target's v1/v0 assignment in the tail. `unused` reproduces the 0x58 frame.
 */
static void open_propositions_level(void) {
    point32_t point;
    RECT bounds;
    s32 unused[4]; /* unreferenced; measured: keeps the target's stack frame */
    point32_t* base;
    s32 index;
    s32 i;
    s32 completed;
    s32 depth;
    s32 value;

    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].brave_story_propositions.cursor_window = index;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_CURSOR_IDLE;
    g_display_object_animated_pool[index].priority = 9;
    g_display_object_animated_pool[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;
    g_menu_stack_records[g_menu_stack_depth].brave_story_propositions.entry_count = 0;
    completed = g_proposition_count;
    if (completed != 0) {
        g_menu_stack_records[g_menu_stack_depth].brave_story_propositions.entries[0]
            = BRAVE_STORY_PROPOSITION_ROW_ADVANCING;
        g_menu_stack_records[g_menu_stack_depth].brave_story_propositions.entry_count++;
    }
    completed = 0;
    for (i = 0; i < SCRIPT_VAR_PROPOSITION_COUNT; i++) {
        if (script_variable_get(i + SCRIPT_VAR_PROPOSITION_FIRST) & PROPOSITION_VARIABLE_COMPLETED) {
            completed++;
        }
    }
    if (completed != 0) {
        g_menu_stack_records[g_menu_stack_depth]
            .brave_story_propositions
            .entries[g_menu_stack_records[g_menu_stack_depth].brave_story_propositions.entry_count]
            = BRAVE_STORY_PROPOSITION_ROW_WORK_HISTORY;
        g_menu_stack_records[g_menu_stack_depth].brave_story_propositions.entry_count++;
    }

    index = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].brave_story_propositions.rows_image = index;
    bounds.x = 128;
    bounds.y = 128;
    bounds.w = 76;
    bounds.h = g_menu_stack_records[g_menu_stack_depth].brave_story_propositions.entry_count * 16 + 16;
    window_build_render_record_image(index, bounds, 0, g_window_image_buffer);
    g_display_object_gs_image_pool[index].priority = 9;
    g_display_object_gs_image_pool[index].flags |= DISPLAY_OBJECT_POP_IN;
    base = &g_display_object_gs_image_pool[index].position;
    base->x = -120;
    base->y = -40;
    point.x = 8;
    point.y = 8;
    for (i = 0; i < g_menu_stack_records[g_menu_stack_depth].brave_story_propositions.entry_count; i++) {
        window_render_text_entry(index,
            g_menu_stack_records[g_menu_stack_depth].brave_story_propositions.entries[i]
                + TEXT_ID_PROPOSITION_CATEGORY_ROW_FIRST,
            point, g_window_image_buffer);
        point.y += 16;
    }
    window_load_render_record_image(index, g_window_image_buffer);

    depth = g_menu_stack_depth;
    g_display_object_animated_pool[g_menu_stack_records[depth - 1].brave_story.cursor_window].flags
        |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[g_menu_stack_records[depth - 1].brave_story.label_window].flags
        |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_gs_image_pool[g_menu_stack_records[depth - 1].brave_story.rows_image].flags
        |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[g_menu_stack_records[depth - 1].brave_story.land_completion_star].flags
        |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[g_menu_stack_records[depth - 1].brave_story.treasure_completion_star].flags
        |= DISPLAY_OBJECT_HIDDEN;
    if (g_menu_stack_records[depth].brave_story_propositions.entry_count
        < g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY_PROPOSITIONS].selected_index + 1) {
        g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY_PROPOSITIONS].selected_index = 0;
    }
    value = g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY_PROPOSITIONS].selected_index;
    g_menu_stack_records[depth].brave_story_propositions.selected_entry = value;
    g_display_object_animated_pool[g_menu_stack_records[depth].brave_story_propositions.cursor_window].position.x
        = g_display_object_gs_image_pool[index].position.x + 6;
    g_menu_stack_depth = depth + 1;
    value = g_menu_stack_records[depth].brave_story_propositions.cursor_window;
    g_display_object_animated_pool[value].position.y = g_display_object_gs_image_pool[index].position.y
        - -(g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY_PROPOSITIONS].selected_index * 16) + 14;
    g_menu_stack_types[depth] = MENU_STACK_LEVEL_BRAVE_STORY_PROPOSITIONS;
}

/* Resume handler of the proposition-category level, undoing
 * brave_story_suspend_propositions_level: default palettes and the idle cursor; the
 * Brave Story menu's injured/casualties record below, if hidden, pops in again with the
 * play-time display. */
void brave_story_resume_propositions_level(menu_stack_record_t* level) {
    g_display_object_animated_pool[level->brave_story_propositions.cursor_window].palette
        = g_display_object_gs_image_pool[level->brave_story_propositions.rows_image].palette
        = g_display_object_gs_image_pool[g_menu_stack_records[g_menu_stack_depth - 2].brave_story.casualty_image]
              .palette = 0;
    g_display_object_animated_pool[level->brave_story_propositions.cursor_window].sequence
        = DISPLAY_OBJECT_ANIM_CURSOR_IDLE;
    g_display_object_animated_pool[level->brave_story_propositions.cursor_window].frame_index
        = g_display_object_animated_pool[level->brave_story_propositions.cursor_window].anim_counter = 0;
    if (g_display_object_gs_image_pool[g_menu_stack_records[g_menu_stack_depth - 2].brave_story.casualty_image].flags
        & DISPLAY_OBJECT_HIDDEN) {
        g_display_object_gs_image_pool[g_menu_stack_records[g_menu_stack_depth - 2].brave_story.casualty_image].flags
            &= ~DISPLAY_OBJECT_HIDDEN;
        g_world_map_flags &= ~WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE;
        g_display_object_gs_image_pool[g_menu_stack_records[g_menu_stack_depth - 2].brave_story.casualty_image].flags
            |= DISPLAY_OBJECT_POP_IN;
    }
}

/* Suspend handler of the proposition-category level: the cursor takes palette 10 and
 * stills, the rows take palette 2, and the Brave Story menu's injured/casualties record
 * below is hidden with the play-time display. */
void brave_story_suspend_propositions_level(menu_stack_record_t* level) {
    g_display_object_animated_pool[level->brave_story_propositions.cursor_window].palette = 10;
    g_display_object_gs_image_pool[level->brave_story_propositions.rows_image].palette = 2;
    g_display_object_animated_pool[level->brave_story_propositions.cursor_window].sequence
        = DISPLAY_OBJECT_ANIM_CURSOR_STILL;
    g_display_object_animated_pool[level->brave_story_propositions.cursor_window].frame_index
        = g_display_object_animated_pool[level->brave_story_propositions.cursor_window].anim_counter = 0;
    g_world_map_flags |= WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE;
    g_display_object_gs_image_pool[g_menu_stack_records[g_menu_stack_depth - 2].brave_story.casualty_image].flags
        |= DISPLAY_OBJECT_HIDDEN;
}

/* Input step of the Brave Story's job category menu.
 *
 * Refreshes the displayed play time each frame, then, once the menu has
 * popped in: Select opens the highlighted row's help (HELP_TEXT_ID_ADVANCING_JOBS + row),
 * Cross pops the level, Circle opens the active jobs list
 * (open_advancing_list) or the completed jobs list
 * (open_work_history), and Up and Down wrap the
 * cursor, moving the cursor window by 16 pixels a row. The wrap-around move
 * is spelled as a subtraction of a negative step to keep the window's y as
 * the first addition operand. */
void brave_story_update_propositions_input(menu_stack_record_t* level) {
    s32 window;
    s32 entry;
    s32 count;
    u32 buttons;

    g_hud_value = g_save_play_time_hours;
    g_hud_value_secondary = g_save_play_time_minutes;
    g_hud_value_tertiary = g_save_play_time_seconds;

    if ((g_display_object_gs_image_pool[level->brave_story_propositions.rows_image].flags & DISPLAY_OBJECT_POP_IN)
        != 0) {
        return;
    }

    buttons = g_world_map_input_new_button_presses;
    if (buttons & PSX_PAD_SELECT) {
        g_display_object_animated_pool[level->brave_story_propositions.cursor_window].palette = 10;
        g_display_object_gs_image_pool[level->brave_story_propositions.rows_image].palette = 2;
        g_display_object_gs_image_pool[g_menu_stack_records[g_menu_stack_depth - 2].brave_story.casualty_image].palette
            = 2;
        g_display_object_animated_pool[level->brave_story_propositions.cursor_window].sequence
            = DISPLAY_OBJECT_ANIM_CURSOR_PRESS;
        window = level->brave_story_propositions.cursor_window;
        g_display_object_animated_pool[window].anim_counter = 0;
        g_display_object_animated_pool[window].frame_index = 0;
        menu_stack_open_message(HELP_TEXT_ID_ADVANCING_JOBS
                + level->brave_story_propositions.entries[level->brave_story_propositions.selected_entry],
            1);
        return;
    }

    if ((buttons & PSX_PAD_CROSS) && g_file_cd_state.state == FILE_LOAD_STATE_IDLE) {
        sound_play_effect(SOUND_SFX_CANCEL);
        g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY_PROPOSITIONS].selected_index = 0;
        g_display_object_animated_count--;
        g_display_object_image_count--;
        g_display_object_queue_count -= 2;
        g_menu_stack_depth--;
        menu_stack_dispatch_resume();
        return;
    }

    if ((g_world_map_input_new_button_presses & PSX_PAD_CIRCLE) && g_file_cd_state.state == FILE_LOAD_STATE_IDLE) {
        sound_play_effect(SOUND_SFX_CONFIRM);
        g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY_PROPOSITIONS].selected_index
            = level->brave_story_propositions.selected_entry;
        entry = level->brave_story_propositions.entries[level->brave_story_propositions.selected_entry];
        switch (entry) {
        case BRAVE_STORY_PROPOSITION_ROW_ADVANCING:
            brave_story_suspend_propositions_level(level);
            g_display_object_animated_pool[level->brave_story_propositions.cursor_window].sequence
                = DISPLAY_OBJECT_ANIM_CURSOR_PRESS;
            open_advancing_list();
            break;
        case BRAVE_STORY_PROPOSITION_ROW_WORK_HISTORY:
            brave_story_suspend_propositions_level(level);
            g_display_object_animated_pool[level->brave_story_propositions.cursor_window].sequence
                = DISPLAY_OBJECT_ANIM_CURSOR_PRESS;
            open_work_history();
            break;
        }
        return;
    }

    if (input_update_repeat(PSX_PAD_UP) != 0) {
        if (level->brave_story_propositions.entry_count >= 2) {
            if (level->brave_story_propositions.selected_entry != 0) {
                g_display_object_animated_pool[level->brave_story_propositions.cursor_window].position.y -= 16;
                level->brave_story_propositions.selected_entry--;
            } else {
                g_display_object_animated_pool[level->brave_story_propositions.cursor_window].position.y
                    -= (level->brave_story_propositions.entry_count - 1) * -16;
                level->brave_story_propositions.selected_entry = level->brave_story_propositions.entry_count - 1;
            }
            sound_play_effect(SOUND_SFX_CURSOR_MOVE);
        }
    }

    if (input_update_repeat(PSX_PAD_DOWN) != 0) {
        count = level->brave_story_propositions.entry_count;
        if (count >= 2) {
            count--;
            if (level->brave_story_propositions.selected_entry < count) {
                g_display_object_animated_pool[level->brave_story_propositions.cursor_window].position.y += 16;
                level->brave_story_propositions.selected_entry++;
            } else {
                g_display_object_animated_pool[level->brave_story_propositions.cursor_window].position.y -= count * 16;
                level->brave_story_propositions.selected_entry = 0;
            }
            sound_play_effect(SOUND_SFX_CURSOR_MOVE);
        }
    }
}

/* Pushes the active jobs list (MENU_STACK_LEVEL_BRAVE_STORY_ADVANCING).
 *
 * Shows TEXT_ID_BRAVE_STORY_INTRO, shows the category menu's cursor
 * and panel again (popping the panel in) when they are hidden, then appends a
 * cursor window and three column-header windows plus one render record sized
 * to g_proposition_count rows. One row is seeded per dispatched
 * proposition, and the panel image is drawn in three passes: the proposition
 * name at x=8 (TEXT_ID_PROPOSITION_NAME_BASE | proposition_id), the
 * participant count at x=156 (TEXT_ID_VALUE) and the days remaining
 * at x=182 (TEXT_ID_TWO_DIGIT_VALUE, assigned_days - elapsed_days);
 * both numeric columns go through g_text_substitution_values[0]. Finally the
 * saved cursor row
 * of MENU_STACK_CURSOR_SLOT_BRAVE_STORY_ADVANCING is clamped, the four windows are positioned relative to the
 * render record's origin, and the level is committed at depth + 1.
 *
 * `dead_locals` reserves 0x50 bytes to reproduce the target's 0xb8-byte frame;
 * the original local declarations are unknown.
 *
 * The seeding loop's entry test is spelled `i < count` (the target's signed
 * `blez`) around a do-while that re-reads the u8 count, which gives the
 * hoisted bound copy the target keeps in $a0.  The cursor row is folded as
 * base_y - row * -16 + 14 to keep base_y as the first addu operand.
 */
static void open_advancing_list(void) {
    point32_t point;
    RECT bounds;
    point32_t* base;
    s32 index;
    s32 depth;
    s32 i;
    s32 temp;
    s32 dead_locals[20];

    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_INTRO, 0);

    if (g_display_object_gs_image_pool[g_menu_stack_records[g_menu_stack_depth - 1].brave_story_propositions.rows_image]
            .flags
        & DISPLAY_OBJECT_HIDDEN) {
        g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth - 1]
                                           .brave_story_propositions.cursor_window]
            .flags &= ~DISPLAY_OBJECT_HIDDEN;
        g_display_object_gs_image_pool[g_menu_stack_records[g_menu_stack_depth - 1].brave_story_propositions.rows_image]
            .flags &= ~DISPLAY_OBJECT_HIDDEN;
        g_display_object_gs_image_pool[g_menu_stack_records[g_menu_stack_depth - 1].brave_story_propositions.rows_image]
            .flags |= DISPLAY_OBJECT_POP_IN;
    }

    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].proposition_list.cursor_window = index;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_CURSOR_IDLE;
    g_display_object_animated_pool[index].priority = 8;
    g_display_object_animated_pool[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;

    i = 0;
    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].proposition_list.title_window = index;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_PROPOSITION_TITLE_LABEL;
    g_display_object_animated_pool[index].priority = 8;
    g_display_object_animated_pool[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;

    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].proposition_list.count_window = index;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_PROPOSITION_COUNT_LABEL;
    g_display_object_animated_pool[index].priority = 8;
    g_display_object_animated_pool[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;

    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].proposition_list.days_window = index;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_PROPOSITION_DAYS_LABEL;
    g_display_object_animated_pool[index].priority = 8;
    g_display_object_animated_pool[index].anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;

    /* One row per saved proposition, in save order. */
    g_menu_stack_records[g_menu_stack_depth].proposition_list.entry_count = 0;
    while (i < g_proposition_count) {
        g_menu_stack_records[g_menu_stack_depth]
            .proposition_list.entries[g_menu_stack_records[g_menu_stack_depth].proposition_list.entry_count] = i;
        i++;
        g_menu_stack_records[g_menu_stack_depth].proposition_list.entry_count++;
    }

    i = 0;
    index = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].proposition_list.render_index = index;
    bounds.y = 64;
    bounds.x = 0;
    bounds.w = 216;
    bounds.h = g_menu_stack_records[g_menu_stack_depth].proposition_list.entry_count * 16 + 16;
    window_build_render_record_image(index, bounds, 2, g_window_image_buffer);
    g_display_object_gs_image_pool[index].priority = 8;
    g_display_object_gs_image_pool[index].flags |= DISPLAY_OBJECT_POP_IN;
    base = &g_display_object_gs_image_pool[index].position;
    base->x = -96;
    base->y = -40;

    point.x = 8;
    point.y = 8;
    while (i < g_menu_stack_records[g_menu_stack_depth].proposition_list.entry_count) {
        window_render_text_entry(index,
            g_proposition_active[g_menu_stack_records[g_menu_stack_depth].proposition_list.entries[i]].proposition_id
                | TEXT_ID_PROPOSITION_NAME_BASE,
            point, g_window_image_buffer);
        point.y += 16;
        i++;
    }

    point.x = 156;
    point.y = 8;
    for (i = 0; i < g_menu_stack_records[g_menu_stack_depth].proposition_list.entry_count; i++) {
        g_text_substitution_values[0]
            = g_proposition_active[g_menu_stack_records[g_menu_stack_depth].proposition_list.entries[i]]
                  .participant_count;
        window_render_text_entry(index, TEXT_ID_VALUE, point, g_window_image_buffer);
        point.y += 16;
    }

    point.x = 182;
    point.y = 8;
    for (i = 0; i < g_menu_stack_records[g_menu_stack_depth].proposition_list.entry_count; i++) {
        s32 entry = g_menu_stack_records[g_menu_stack_depth].proposition_list.entries[i];
        g_text_substitution_values[0]
            = g_proposition_active[entry].assigned_days - g_proposition_active[entry].elapsed_days;
        window_render_text_entry(index, TEXT_ID_TWO_DIGIT_VALUE, point, g_window_image_buffer);
        point.y += 16;
    }

    window_load_render_record_image(index, g_window_image_buffer);

    depth = g_menu_stack_depth;
    /* temp spans two blocks without crossing a call, so global allocation
     * gives the clamp flag and the cursor copy the target's v1.
     * A saved cursor past the last entry restarts at row 0. */
    temp = g_menu_stack_records[depth].proposition_list.entry_count
        < g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY_ADVANCING].selected_index + 1;
    if (temp) {
        g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY_ADVANCING].selected_index = 0;
    }
    temp = g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY_ADVANCING].selected_index;
    g_menu_stack_records[depth].proposition_list.cursor = temp;

    /* Place the windows on the list record: the cursor 16 pixels per saved row, the labels above their columns. */
    g_display_object_animated_pool[g_menu_stack_records[depth].proposition_list.cursor_window].position.x
        = g_display_object_gs_image_pool[index].position.x + 6;
    g_display_object_animated_pool[g_menu_stack_records[depth].proposition_list.cursor_window].position.y
        = g_display_object_gs_image_pool[index].position.y
        - g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY_ADVANCING].selected_index * -16 + 14;
    g_display_object_animated_pool[g_menu_stack_records[depth].proposition_list.title_window].position.x
        = g_display_object_gs_image_pool[index].position.x + 3;
    g_display_object_animated_pool[g_menu_stack_records[depth].proposition_list.title_window].position.y
        = g_display_object_gs_image_pool[index].position.y - 2;
    g_display_object_animated_pool[g_menu_stack_records[depth].proposition_list.count_window].position.x
        = g_display_object_gs_image_pool[index].position.x + 148;
    g_display_object_animated_pool[g_menu_stack_records[depth].proposition_list.count_window].position.y
        = g_display_object_gs_image_pool[index].position.y - 2;
    g_display_object_animated_pool[g_menu_stack_records[depth].proposition_list.days_window].position.x
        = g_display_object_gs_image_pool[index].position.x + 178;
    g_menu_stack_depth = depth + 1;
    g_display_object_animated_pool[g_menu_stack_records[depth].proposition_list.days_window].position.y
        = g_display_object_gs_image_pool[index].position.y - 2;
    g_menu_stack_types[depth] = MENU_STACK_LEVEL_BRAVE_STORY_ADVANCING;
}

/* Resume handler of the active-proposition list: restore the palettes of its four windows and
 * render record and idle the cursor, undoing brave_story_suspend_advancing_list. */
void brave_story_resume_advancing_list(menu_stack_record_t* level) {
    g_display_object_animated_pool[level->proposition_list.cursor_window].palette
        = g_display_object_animated_pool[level->proposition_list.title_window].palette
        = g_display_object_animated_pool[level->proposition_list.count_window].palette
        = g_display_object_animated_pool[level->proposition_list.days_window].palette
        = g_display_object_gs_image_pool[level->proposition_list.render_index].palette = 0;
    g_display_object_animated_pool[level->proposition_list.cursor_window].sequence = DISPLAY_OBJECT_ANIM_CURSOR_IDLE;
    g_display_object_animated_pool[level->proposition_list.cursor_window].frame_index
        = g_display_object_animated_pool[level->proposition_list.cursor_window].anim_counter = 0;
}

/* Suspend handler of the active-proposition list: the cursor takes palette 10, the three column labels 6
 * and the list 2. */
void brave_story_suspend_advancing_list(menu_stack_record_t* level) {
    g_display_object_animated_pool[level->proposition_list.cursor_window].palette = 10;
    g_display_object_animated_pool[level->proposition_list.title_window].palette
        = g_display_object_animated_pool[level->proposition_list.count_window].palette
        = g_display_object_animated_pool[level->proposition_list.days_window].palette = 6;
    g_display_object_gs_image_pool[level->proposition_list.render_index].palette = 2;
}

/* Input step of the active jobs list. Select opens HELP_TEXT_ID_ADVANCING_JOBS, Cross
 * pops back to the category menu, and Circle releases the list and pushes the
 * chosen job's participant list. The wrap-around move is spelled as
 * a subtraction of a negative step: that keeps the window's y operand first
 * in the addition, as the target's register assignment requires. */
void brave_story_update_advancing_list_input(menu_stack_record_t* level) {
    u32 buttons;
    s32 count;
    s32 window;

    if (g_display_object_gs_image_pool[level->proposition_list.render_index].flags & DISPLAY_OBJECT_POP_IN) {
        return;
    }

    buttons = g_world_map_input_new_button_presses;
    if (buttons & PSX_PAD_SELECT) {
        g_display_object_animated_pool[level->proposition_list.cursor_window].sequence
            = DISPLAY_OBJECT_ANIM_CURSOR_PRESS;
        window = level->proposition_list.cursor_window;
        g_display_object_animated_pool[window].anim_counter = 0;
        g_display_object_animated_pool[window].frame_index = 0;
        brave_story_suspend_advancing_list(level);
        menu_stack_open_message(HELP_TEXT_ID_ADVANCING_JOBS, 1);
        return;
    }

    if (buttons & PSX_PAD_CROSS) {
        sound_play_effect(SOUND_SFX_CANCEL);
        g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY_ADVANCING].selected_index = 0;
        g_display_object_animated_count -= 4;
        g_display_object_image_count--;
        g_display_object_queue_count -= 5;
        g_menu_stack_depth--;
        menu_stack_dispatch_resume();
        return;
    }

    if (buttons & PSX_PAD_CIRCLE) {
        sound_play_effect(SOUND_SFX_CONFIRM);
        g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_BRAVE_STORY_ADVANCING].selected_index
            = level->proposition_list.cursor;
        g_display_object_animated_count -= 4;
        g_display_object_image_count--;
        g_display_object_queue_count -= 5;
        g_menu_stack_depth--;
        open_participant_list(level->proposition_list.entries[level->proposition_list.cursor]);
        return;
    }

    if (input_update_repeat(PSX_PAD_UP) != 0) {
        if (level->proposition_list.entry_count >= 2) {
            if (level->proposition_list.cursor != 0) {
                g_display_object_animated_pool[level->proposition_list.cursor_window].position.y -= 16;
                level->proposition_list.cursor--;
            } else {
                g_display_object_animated_pool[level->proposition_list.cursor_window].position.y
                    -= (level->proposition_list.entry_count - 1) * -16;
                level->proposition_list.cursor = level->proposition_list.entry_count - 1;
            }
            sound_play_effect(SOUND_SFX_CURSOR_MOVE);
        }
    }

    if (input_update_repeat(PSX_PAD_DOWN) != 0) {
        count = level->proposition_list.entry_count;
        if (count >= 2) {
            count--;
            if (level->proposition_list.cursor < count) {
                g_display_object_animated_pool[level->proposition_list.cursor_window].position.y += 16;
                level->proposition_list.cursor++;
            } else {
                g_display_object_animated_pool[level->proposition_list.cursor_window].position.y -= count * 16;
                level->proposition_list.cursor = 0;
            }
            sound_play_effect(SOUND_SFX_CURSOR_MOVE);
        }
    }
}

/* Pushes the participant list (MENU_STACK_LEVEL_BRAVE_STORY_PARTICIPANTS) of
 * g_proposition_active[proposition]: hides the job list underneath,
 * draws the job's detail panel with its units
 * (proposition_build_detail_panel) and says
 * TEXT_ID_BRAVE_STORY_ENTRY_INFO with the job's name. The cursor
 * starts at the saved participant row.
 *
 * The 0x40 frame needs 32 bytes of locals the body never uses. The `- -`
 * spellings keep the target's operand order (render-record base first) that a
 * plain `+` of a loaded field loses to expand_binop's commutative swap. */
static void open_participant_list(s32 proposition) {
    /* Target frame evidence establishes 32 bytes of otherwise unused locals. */
    u8 stack_scratch[32];
    s32 depth;
    s32 window;

    proposition_unpack_row(&g_proposition_selected_row, g_proposition_active[proposition].proposition_id);
    g_menu_stack_records[g_menu_stack_depth].participant_list.proposition = proposition;
    g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth - 1].brave_story_propositions.cursor_window]
        .flags |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_gs_image_pool[g_menu_stack_records[g_menu_stack_depth - 1].brave_story_propositions.rows_image]
        .flags |= DISPLAY_OBJECT_HIDDEN;
    window = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].participant_list.cursor_window = window;
    g_display_object_animated_pool[window].sequence = DISPLAY_OBJECT_ANIM_CURSOR_IDLE;
    g_display_object_animated_pool[window].priority = 8;
    g_display_object_animated_pool[window].anim_counter = 0;
    g_display_object_animated_pool[window].frame_index = 0;
    proposition_build_detail_panel(&g_menu_stack_records[g_menu_stack_depth].proposition_detail_panel, proposition, 1);
    g_text_substitution_values[0] = g_proposition_active[proposition].proposition_id | TEXT_ID_PROPOSITION_NAME_BASE;
    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_ENTRY_INFO, 0);
    depth = g_menu_stack_depth;
    g_display_object_animated_pool[g_menu_stack_records[depth].participant_list.cursor_window].position.x
        = g_display_object_gs_image_pool[g_menu_stack_records[depth].participant_list.render_index].position.x + 56;
    g_display_object_animated_pool[g_menu_stack_records[depth].participant_list.cursor_window].position.y
        = g_display_object_gs_image_pool[g_menu_stack_records[depth].participant_list.render_index].position.y
        - -(g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_PARTICIPANTS].selected_index * 16)
        - -(g_menu_stack_records[depth].participant_list.panel_rows * 16 + 14);
    g_menu_stack_records[depth].participant_list.entry_count = g_proposition_active[proposition].participant_count;
    if (g_menu_stack_records[depth].participant_list.entry_count
        < g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_PARTICIPANTS].selected_index + 1) {
        g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_PARTICIPANTS].selected_index = 0;
    }
    g_menu_stack_records[depth].participant_list.cursor
        = g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_PARTICIPANTS].selected_index;
    g_menu_stack_depth = depth + 1;
    g_menu_stack_records[depth].participant_list.mode = MENU_STACK_WINDOW_MODE_BROWSE;
    g_menu_stack_types[depth] = MENU_STACK_LEVEL_BRAVE_STORY_PARTICIPANTS;
}

/* Input step of the participant list.
 *
 * Nothing happens while the panel pops in. Cross tears the level down and
 * returns to the active jobs list; Circle saves the participant-list cursor and
 * closes the message box. Once it has gone, the level hands the row to
 * open_participant_detail. Both release the cursor window
 * and the panel. Up/down wrap the cursor and slide the cursor window by one
 * 16-pixel row, and do nothing when there are fewer than two rows.
 *
 * The two directional blocks mirror brave_story_update_advancing_list_input: the up wrap is spelled as
 * a subtraction of a negative step so the window's y stays the first addend,
 * and the down block decrements its own count in place. */
void brave_story_update_participant_list_input(menu_stack_record_t* level) {
    s32 count;

    if (g_display_object_gs_image_pool[level->participant_list.render_index].flags & DISPLAY_OBJECT_POP_IN) {
        return;
    }

    if ((g_world_map_flags & WORLD_MAP_FLAG_INPUT_BLOCKED) && thread_is_running(WORLD_MAP_THREAD_SLOT_MESSAGE) == 0) {
        g_menu_stack_depth--;
        g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED;
        open_participant_detail(level->participant_list.proposition, level->participant_list.cursor);
        return;
    }

    if (g_world_map_input_new_button_presses & PSX_PAD_CROSS) {
        sound_play_effect(SOUND_SFX_CANCEL);
        g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_PARTICIPANTS].selected_index = 0;
        g_display_object_animated_count--;
        g_display_object_image_count--;
        g_display_object_queue_count -= 2;
        g_menu_stack_depth--;
        open_advancing_list();
        return;
    }

    if (g_world_map_input_new_button_presses & PSX_PAD_CIRCLE) {
        sound_play_effect(SOUND_SFX_CONFIRM);
        g_display_object_animated_count--;
        g_menu_stack_cursor_states[MENU_STACK_CURSOR_SLOT_PARTICIPANTS].selected_index = level->participant_list.cursor;
        g_display_object_image_count--;
        g_display_object_queue_count -= 2;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, 0, -1, 0);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
        return;
    }

    if (input_update_repeat(PSX_PAD_UP) != 0) {
        if (level->participant_list.entry_count >= 2) {
            if (level->participant_list.cursor != 0) {
                g_display_object_animated_pool[level->participant_list.cursor_window].position.y -= 16;
                level->participant_list.cursor--;
            } else {
                g_display_object_animated_pool[level->participant_list.cursor_window].position.y
                    -= (level->participant_list.entry_count - 1) * -16;
                level->participant_list.cursor = level->participant_list.entry_count - 1;
            }
            sound_play_effect(SOUND_SFX_CURSOR_MOVE);
        }
    }

    if (input_update_repeat(PSX_PAD_DOWN) != 0) {
        count = level->participant_list.entry_count;
        if (count >= 2) {
            count--;
            if (level->participant_list.cursor < count) {
                g_display_object_animated_pool[level->participant_list.cursor_window].position.y += 16;
                level->participant_list.cursor++;
            } else {
                g_display_object_animated_pool[level->participant_list.cursor_window].position.y -= count * 16;
                level->participant_list.cursor = 0;
            }
            sound_play_effect(SOUND_SFX_CURSOR_MOVE);
        }
    }
}

/* Push the participant detail level (MENU_STACK_LEVEL_BRAVE_STORY_PARTICIPANT):
 * the unit status panels of one unit sent on the job.
 *
 * Saves the 64x256 VRAM strip at (384, 0) to (512, 256) (the panels
 * draw over it; leaving the level moves it back), appends the L1 and R1
 * prompt windows, fills the panel data for the selected participant and
 * starts the three unit panel threads. Each window has its own pos/window
 * pointer: a single-set pointer keeps its address computation beside its
 * first use.
 */
static void open_participant_detail(s32 proposition, s32 participant) {
    RECT rect;
    display_object_animated_t* window1;
    display_object_animated_t* window2;
    point32_t* pos1;
    point32_t* pos2;
    s32 index;
    s32 depth;

    rect.x = 384;
    rect.y = 0;
    rect.w = 64;
    rect.h = 256;
    MoveImage(&rect, 512, 256);
    DrawSync(0);
    g_menu_stack_records[g_menu_stack_depth].participant.proposition = proposition;
    g_menu_stack_records[g_menu_stack_depth].participant.participant = participant;

    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].participant.left_window = index;
    g_display_object_animated_pool[index].priority = 8;
    pos1 = &g_display_object_animated_pool[index].position;
    pos1->x = -116;
    pos1->y = -105;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_L1_BUTTON;
    window1 = &g_display_object_animated_pool[index];
    window1->anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;

    index = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_menu_stack_records[g_menu_stack_depth].participant.right_window = index;
    g_display_object_animated_pool[index].priority = 8;
    pos2 = &g_display_object_animated_pool[index].position;
    pos2->x = 96;
    pos2->y = -105;
    g_display_object_animated_pool[index].sequence = DISPLAY_OBJECT_ANIM_R1_BUTTON;
    window2 = &g_display_object_animated_pool[index];
    window2->anim_counter = 0;
    g_display_object_animated_pool[index].frame_index = 0;

    unit_panel_prepare_party_unit(g_proposition_active[proposition].participant_indices[participant]);

    g_unit_panel_banner_params.position.x = 0;
    g_unit_panel_banner_params.position.y = 0;
    g_unit_panel_panel_params.position.y = 0;
    g_unit_panel_numbers_params.position.y = 0;
    thread_start(THREAD_SCREEN_SLOT_UNIT_STATUS, unit_panel_banner_thread);
    thread_set_parameters(THREAD_SCREEN_SLOT_UNIT_STATUS, (s32)&g_unit_panel_banner_params, 0, 0);
    thread_start(THREAD_SCREEN_SLOT_NUMERIC_PANEL, unit_panel_numbers_thread);
    thread_set_parameters(THREAD_SCREEN_SLOT_NUMERIC_PANEL, (s32)&g_unit_panel_panel_params, 0, 0);
    thread_start(THREAD_SCREEN_SLOT_CHARACTER_STATUS, unit_panel_equipment_ability_thread);
    thread_set_parameters(THREAD_SCREEN_SLOT_CHARACTER_STATUS, (s32)&g_unit_panel_numbers_params, 0, 0);
    g_world_map_flags |= WORLD_MAP_FLAG_UNIT_PANEL_THREADS;

    depth = g_menu_stack_depth;
    g_menu_stack_records[depth].participant._unread_08 = 0;
    g_menu_stack_types[depth] = MENU_STACK_LEVEL_BRAVE_STORY_PARTICIPANT;
    g_menu_stack_depth = depth + 1;
}

/* Loads party member party_index into s_unit_panel_unit and
 * fills the status-panel records the participant detail level draws.
 *
 * Empty hand slots fall back to the shield; empty equipment reads as -1 and
 * a zero ability id is decremented to -1. Monsters show their primary
 * skillset's first five abilities instead of their equipped ability set. */
void unit_panel_prepare_party_unit(s32 party_index) {
    battle_unit_t* unit;
    unit_panel_summary_t* gauges;
    menu_unit_status_identity_t* identity;
    menu_status_panel_slot_state_t* detail;
    u16* abilities;
    s32 i;
    u8 flags;
    u16 maximum_hp;
    u16 maximum_mp;

    if (battle_unit_init_from_party_slot(&s_unit_panel_unit, party_index, 1) == -1) {
        return;
    }

    unit = &s_unit_panel_unit;
    gauges = &g_unit_panel_selected_unit_stat_summary;
    identity = &g_formation_selected_unit_identity;
    detail = &g_formation_selected_unit_stat_detail.state;

    /* Team, level, experience and the HP, MP and CT gauges (a zero maximum
     * becomes 1), with the job, Brave, Faith and zodiac. */
    gauges->team_kind = 0;
    gauges->level = unit->level;
    flags = unit->team_flags;
    if (flags & UNIT_TEAM_MASK) {
        gauges->team_kind = 1;
    }

    if (!(flags & UNIT_TEAM_OR_PLAYER_CONTROL_MASK)) {
        gauges->team_kind = 2;
    }

    gauges->list_index = 0;
    gauges->unit_count = 0;
    gauges->experience = unit->experience;
    maximum_hp = unit->max_hp;
    gauges->gauges[MENU_UNIT_STATUS_GAUGE_HP].max = maximum_hp;
    if (maximum_hp == 0) {
        gauges->gauges[MENU_UNIT_STATUS_GAUGE_HP].max = maximum_hp + 1;
    }

    gauges->gauges[MENU_UNIT_STATUS_GAUGE_HP].bonus = 0;
    gauges->gauges[MENU_UNIT_STATUS_GAUGE_HP].value = unit->hp;
    maximum_mp = unit->max_mp;
    gauges->gauges[MENU_UNIT_STATUS_GAUGE_MP].max = maximum_mp;
    if (maximum_mp == 0) {
        gauges->gauges[MENU_UNIT_STATUS_GAUGE_MP].max = maximum_mp + 1;
    }

    gauges->gauges[MENU_UNIT_STATUS_GAUGE_CT].max = UNIT_TURN_CT_THRESHOLD;
    gauges->gauges[MENU_UNIT_STATUS_GAUGE_MP].value = unit->mp;
    gauges->gauges[MENU_UNIT_STATUS_GAUGE_CT].value = unit->ct;
    identity->job_id = unit->job_id;
    identity->brave = unit->brave;
    gauges->gauges[MENU_UNIT_STATUS_GAUGE_MP].bonus = 0;
    gauges->unit_index = party_index;
    identity->unit_index = party_index;
    identity->roster_slot = party_index;
    identity->faith = unit->faith;
    identity->zodiac = unit->birthday.zodiac;

    /* Movement, attack and evasion; each shield evade is the better hand's. */
    detail->move = unit->move;
    detail->speed = unit->attributes[UNIT_ATTRIBUTE_SPEED];
    detail->jump = unit->jump;
    detail->right_weapon_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_RIGHT_WEAPON_EVADE];
    detail->left_weapon_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_LEFT_WEAPON_EVADE];
    detail->right_weapon_power = unit->equipment_stats[UNIT_EQUIPMENT_STAT_RIGHT_WEAPON_POWER];
    detail->left_weapon_power = unit->equipment_stats[UNIT_EQUIPMENT_STAT_LEFT_WEAPON_POWER];
    detail->physical_attack = unit->attributes[UNIT_ATTRIBUTE_PHYSICAL_ATTACK];
    detail->physical_class_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_CLASS_PHYSICAL_EVADE];
    detail->physical_shield_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_RIGHT_SHIELD_PHYSICAL_EVADE];
    if (unit->equipment_stats[UNIT_EQUIPMENT_STAT_RIGHT_SHIELD_PHYSICAL_EVADE]
        <= unit->equipment_stats[UNIT_EQUIPMENT_STAT_LEFT_SHIELD_PHYSICAL_EVADE]) {
        detail->physical_shield_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_LEFT_SHIELD_PHYSICAL_EVADE];
    }

    detail->physical_accessory_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_ACCESSORY_PHYSICAL_EVADE];
    detail->magical_attack = unit->attributes[UNIT_ATTRIBUTE_MAGIC_ATTACK];
    detail->magical_class_evade = 0;
    detail->magical_shield_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_RIGHT_SHIELD_MAGIC_EVADE];
    if (unit->equipment_stats[UNIT_EQUIPMENT_STAT_RIGHT_SHIELD_MAGIC_EVADE]
        <= unit->equipment_stats[UNIT_EQUIPMENT_STAT_LEFT_SHIELD_MAGIC_EVADE]) {
        detail->magical_shield_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_LEFT_SHIELD_MAGIC_EVADE];
    }

    detail->magical_accessory_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_ACCESSORY_MAGIC_EVADE];

    detail->equipment[MENU_EQUIPMENT_SLOT_RIGHT_HAND]
        = unit->equipment[UNIT_EQUIPMENT_SLOT_RIGHT_HAND_WEAPON] != ITEM_ID_NONE
        ? unit->equipment[UNIT_EQUIPMENT_SLOT_RIGHT_HAND_WEAPON]
        : unit->equipment[UNIT_EQUIPMENT_SLOT_RIGHT_HAND_SHIELD];
    detail->equipment[MENU_EQUIPMENT_SLOT_LEFT_HAND]
        = unit->equipment[UNIT_EQUIPMENT_SLOT_LEFT_HAND_WEAPON] != ITEM_ID_NONE
        ? unit->equipment[UNIT_EQUIPMENT_SLOT_LEFT_HAND_WEAPON]
        : unit->equipment[UNIT_EQUIPMENT_SLOT_LEFT_HAND_SHIELD];
    detail->equipment[MENU_EQUIPMENT_SLOT_HEAD] = unit->equipment[UNIT_EQUIPMENT_SLOT_HEAD];
    detail->equipment[MENU_EQUIPMENT_SLOT_BODY] = unit->equipment[UNIT_EQUIPMENT_SLOT_BODY];
    detail->equipment[MENU_EQUIPMENT_SLOT_ACCESSORY] = unit->equipment[UNIT_EQUIPMENT_SLOT_ACCESSORY];
    for (i = 0; i < MENU_EQUIPMENT_SLOT_COUNT; i++) {
        if (detail->equipment[i] == 0 || detail->equipment[i] == ITEM_ID_NONE) {
            detail->equipment[i] = -1;
        }
    }

    detail->generic_monster = unit->unit_flags & UNIT_FLAG_MONSTER;
    if (detail->generic_monster != 0) {
        abilities = skillset_build_ability_list(unit->primary_skillset, SKILLSET_ABILITY_FILTER_ACTION);
        for (i = 0; i < 5; i++) {
            detail->ability_ids[i] = *abilities++;
        }
    } else {
        detail->ability_ids[0] = unit->primary_skillset;
        detail->ability_ids[1] = unit->secondary_skillset;
        detail->ability_ids[2] = unit->abilities.reaction;
        detail->ability_ids[3] = unit->abilities.support;
        detail->ability_ids[4] = unit->abilities.movement;
    }

    for (i = 0; i < 5; i++) {
        if (detail->ability_ids[i] == 0) {
            detail->ability_ids[i]--;
        }
    }
}

/* Restore the participant detail windows' palettes. */
void brave_story_resume_participant_detail(menu_stack_record_t* level) {
    s32 left = level->participant.left_window;

    g_display_object_animated_pool[level->participant.right_window].palette = 0;
    g_display_object_animated_pool[left].palette = 0;
}

/* The s_level_suspend_handlers entry of MENU_STACK_LEVEL_BRAVE_STORY_PARTICIPANT: nothing to suspend. */
void brave_story_suspend_participant_detail(menu_stack_record_t* unused_level) {
}

/*
 * Input step of the proposition participant detail level (the unit status
 * panels of one unit sent on a job).
 *
 * Circle or Cross asks the three panel threads to close and blocks input;
 * once the status banner thread has ended the level pops, the saved screen
 * strip is moved back, TEXT_ID_BRAVE_STORY_ENTRY_INFO is shown with the proposition's name and
 * the participant list level is pushed again. Select opens the layout window.
 * R1 and L1 step to the next or previous participant with wrap-around and
 * request a redraw of the panels (banner direction 1 or 2); with a single
 * participant they only play the page sound. The L1/R1 prompts show their
 * pressed sequence while held, and one button is ignored while the other's
 * pressed sequence is showing.
 */
void brave_story_update_participant_detail_input(menu_stack_record_t* level) {
    RECT rect;
    u32 buttons;
    s32 count;
    s32 direction;
    s32 participant;

    if ((g_world_map_flags & WORLD_MAP_FLAG_INPUT_BLOCKED) && thread_is_running(THREAD_SCREEN_SLOT_UNIT_STATUS) == 0) {
        rect.x = 512;
        rect.y = 256;
        rect.w = 64;
        rect.h = 256;
        g_world_map_flags &= ~(WORLD_MAP_FLAG_INPUT_BLOCKED | WORLD_MAP_FLAG_UNIT_PANEL_THREADS);
        g_menu_stack_depth--;
        MoveImage(&rect, 384, 0);
        DrawSync(0);
        g_text_substitution_values[0]
            = g_proposition_active[level->participant.proposition].proposition_id | TEXT_ID_PROPOSITION_NAME_BASE;
        thread_start(WORLD_MAP_THREAD_SLOT_MESSAGE, message_box_thread);
        thread_set_parameters(
            WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_ENTRY_INFO, 0);
        open_participant_list(level->participant.proposition);
        return;
    }

    buttons = g_world_map_input_new_button_presses;
    if (buttons & (PSX_PAD_CIRCLE | PSX_PAD_CROSS)) {
        sound_play_effect(SOUND_SFX_CANCEL);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
        g_display_object_animated_count -= 2;
        g_display_object_queue_count -= 2;
        thread_set_parameters(THREAD_SCREEN_SLOT_UNIT_STATUS, 0, 0, 1);
        thread_set_parameters(THREAD_SCREEN_SLOT_NUMERIC_PANEL, 0, 0, 1);
        thread_set_parameters(THREAD_SCREEN_SLOT_CHARACTER_STATUS, 0, 0, 1);
        return;
    }

    if (buttons & PSX_PAD_SELECT) {
        g_display_object_animated_pool[level->participant.left_window].palette
            = g_display_object_animated_pool[level->participant.right_window].palette = 10;
        sound_play_effect(SOUND_SFX_CONFIRM);
        unit_panel_open_help();
        return;
    }

    if (!(g_input_current_buttons & (PSX_PAD_L1 | PSX_PAD_R1))) {
        g_display_object_animated_pool[level->participant.left_window].sequence = DISPLAY_OBJECT_ANIM_L1_BUTTON;
        g_display_object_animated_pool[level->participant.right_window].sequence = DISPLAY_OBJECT_ANIM_R1_BUTTON;
        g_display_object_animated_pool[level->participant.left_window].frame_index
            = g_display_object_animated_pool[level->participant.left_window].anim_counter
            = g_display_object_animated_pool[level->participant.right_window].frame_index
            = g_display_object_animated_pool[level->participant.right_window].anim_counter = 0;
    }

    if (input_update_repeat(PSX_PAD_R1) != 0
        && g_display_object_animated_pool[level->participant.left_window].sequence
            != DISPLAY_OBJECT_ANIM_L1_BUTTON_PRESS) {
        g_display_object_animated_pool[level->participant.right_window].sequence = DISPLAY_OBJECT_ANIM_R1_BUTTON_PRESS;
        g_display_object_animated_pool[level->participant.right_window].frame_index
            = g_display_object_animated_pool[level->participant.right_window].anim_counter = 0;
        count = g_proposition_active[level->participant.proposition].participant_count;
        if (count == 1) {
            /* Shared tail: both single-participant cases branch to the closing
             * sound effect; nesting the redraw under `count != 1` changes the
             * register allocation. */
            goto done;
        }
        participant = level->participant.participant + 1;
        if (participant >= count) {
            level->participant.participant = 0;
        } else {
            level->participant.participant = participant;
        }
        direction = 1;
    } else {
        if (input_update_repeat(PSX_PAD_L1) == 0
            || g_display_object_animated_pool[level->participant.right_window].sequence
                == DISPLAY_OBJECT_ANIM_R1_BUTTON_PRESS) {
            return;
        }
        g_display_object_animated_pool[level->participant.left_window].sequence = DISPLAY_OBJECT_ANIM_L1_BUTTON_PRESS;
        g_display_object_animated_pool[level->participant.left_window].frame_index
            = g_display_object_animated_pool[level->participant.left_window].anim_counter = 0;
        if (g_proposition_active[level->participant.proposition].participant_count == 1) {
            goto done;
        }
        if (level->participant.participant != 0) {
            level->participant.participant--;
        } else {
            level->participant.participant = g_proposition_active[level->participant.proposition].participant_count - 1;
        }
        direction = 2;
    }

    g_unit_panel_banner_params.redraw_request = direction;
    unit_panel_prepare_party_unit(
        g_proposition_active[level->participant.proposition].participant_indices[level->participant.participant]);
    g_unit_panel_panel_params.redraw_request = 1;
    g_unit_panel_numbers_params.redraw_request = 1;
done:
    sound_play_effect(SOUND_SFX_PAGE_SWITCH);
}

/* Push the Brave Story list of completed propositions: show its intro message, list each
 * completed proposition's name in a panel of up to 8 visible rows at its saved cursor,
 * and hide the parent list's content while it is open. */
static void open_work_history(void) {
    window_panel_layout_t layout;
    point32_t origin;
    s16* values;
    s16* colors;
    s32 count;
    s32 i;
    s32 record_index;

    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_INTRO, 0);
    count = 0;
    i = 0;
    colors = g_menu_stack_row_text_colors;
    values = g_menu_stack_entry_values;
    for (; i < SCRIPT_VAR_PROPOSITION_COUNT; i++) {
        if (script_variable_get(i + SCRIPT_VAR_PROPOSITION_FIRST) & PROPOSITION_VARIABLE_COMPLETED) {
            *values = i + TEXT_ID_COMPLETED_PROPOSITION_NAME_BASE;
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
    layout.text_width = 150;
    origin.x = 76;
    layout.visible_rows = i;
    origin.y = 80;
    menu_stack_restore_cursor(MENU_STACK_CURSOR_SLOT_WORK_HISTORY, count, i);
    window_start_panel_thread(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL,
        g_menu_stack_records[g_menu_stack_depth].panel.entry_count, &layout, &origin);
    g_menu_blocked_buttons = PSX_PAD_CIRCLE | PSX_PAD_CROSS | PSX_PAD_SELECT;
    g_menu_stack_ot_offset = 8;
    record_index = g_menu_stack_depth;
    g_world_map_flags |= WORLD_MAP_FLAG_HIDE_CONTEXT_VALUE;
    g_display_object_gs_image_pool[g_menu_stack_records[record_index - 1].brave_story_propositions.retained_image_index]
        .flags |= DISPLAY_OBJECT_HIDDEN;
    g_menu_stack_types[record_index] = MENU_STACK_LEVEL_BRAVE_STORY_WORK_HISTORY;
    g_menu_stack_depth = record_index + 1;
}

/* The s_level_resume_handlers entry of MENU_STACK_LEVEL_BRAVE_STORY_WORK_HISTORY: nothing to restore. */
void brave_story_resume_work_history(menu_stack_record_t* unused_level) {
}

/* The s_level_suspend_handlers entry of MENU_STACK_LEVEL_BRAVE_STORY_WORK_HISTORY: nothing to suspend. */
void brave_story_suspend_work_history(menu_stack_record_t* unused_level) {
}

/* Input step of the completed jobs list opened by
 * open_work_history: twin of
 * brave_story_update_unexplored_land_list_input with HELP_TEXT_ID_WORK_HISTORY and no
 * file-loading gate. Closing without a selection pops in the category level's retained_image_index
 * before resuming the category menu; a
 * confirmed entry goes to open_work_history_entry. */
void brave_story_update_work_history_input(menu_stack_record_t* level) {
    s32 depth;

    if ((g_world_map_flags & WORLD_MAP_FLAG_INPUT_BLOCKED)
        && thread_is_running(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL) == 0) {
        depth = g_menu_stack_depth;
        g_menu_blocked_buttons = 0;
        g_menu_stack_ot_offset = 1;
        g_world_map_flags ^= WORLD_MAP_FLAG_INPUT_BLOCKED;
        g_menu_stack_depth = depth - 1;
        if (level->panel.result != 0) {
            menu_stack_store_cursor(MENU_STACK_CURSOR_SLOT_WORK_HISTORY);
            open_work_history_entry(
                g_menu_stack_entry_values[g_window_panel_render_state.selected_index] & TEXT_ID_ENTRY_MASK);
            return;
        }
        g_display_object_gs_image_pool[g_menu_stack_records[depth - 2].brave_story_propositions.retained_image_index]
            .flags |= DISPLAY_OBJECT_POP_IN;
        menu_stack_clear_cursor(MENU_STACK_CURSOR_SLOT_WORK_HISTORY);
        menu_stack_dispatch_resume();
        return;
    }
    if (g_world_map_input_new_button_presses & PSX_PAD_CROSS) {
        sound_play_effect(SOUND_SFX_CANCEL);
        level->panel.result = 0;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_SELECT) && level->panel.entry_count != 0) {
        menu_stack_open_message(HELP_TEXT_ID_WORK_HISTORY, 1);
    } else if ((g_world_map_input_new_button_presses & PSX_PAD_CIRCLE) && level->panel.entry_count != 0) {
        sound_play_effect(SOUND_SFX_CONFIRM);
        level->panel.result = 1;
        thread_set_parameters(WORLD_MAP_THREAD_SLOT_WINDOW_PANEL, 0, 0, 1);
        g_world_map_flags |= WORLD_MAP_FLAG_INPUT_BLOCKED;
    }
}

/* Pushes MENU_STACK_LEVEL_BRAVE_STORY_WORK_HISTORY_ENTRY, the text of a
 * completed job; brave_story_update_work_history_entry closes it.
 * Records the entry on the new level, reads the date the job was last done
 * from g_proposition_last_attempt_date_bits, and sets up
 * g_text_window on the job's text
 * (TEXT_ID_WORLD_MESSAGE_BASE + entry) with the month name
 * (TEXT_ID_MONTH_NAME_BASE + month) and the day substituted. Then
 * hides the category menu's window and frame and says
 * TEXT_ID_BRAVE_STORY_ENTRY_INFO with the job's name.
 *
 * Matching constraint: the constant switch, with the selected case last,
 * keeps image_position.y at its absolute address while later stores reuse
 * the text_id base. This spelling does not establish the original source.
 *
 * `unused` reproduces eight bytes of locals below the date bytes that the
 * target never touches. */
static void open_work_history_entry(s32 value) {
    s32 coordinate_mode = 1;
    u8 unused[8]; /* unreferenced; measured: keeps the target's stack frame */
    calendar_date_t date;

    file_wait_pending();
    g_menu_stack_records[g_menu_stack_depth].work_history_entry = value;
    calendar_read_date_bits(g_proposition_last_attempt_date_bits, value, &date);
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
    g_text_window.priority = 8;
    g_text_window.image_coordinate_mode = coordinate_mode;
    g_text_window.extra_render_index = -1;
    g_text_window.text_substitutions[0] = date.month + TEXT_ID_MONTH_NAME_BASE;
    g_text_window.text_substitutions[1] = date.day;
    window_open_paged_text(&g_text_window);
    g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth - 1].brave_story_propositions.cursor_window]
        .flags |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_gs_image_pool[g_menu_stack_records[g_menu_stack_depth - 1].brave_story_propositions.rows_image]
        .flags |= DISPLAY_OBJECT_HIDDEN;
    g_text_substitution_values[0] = value + TEXT_ID_COMPLETED_PROPOSITION_NAME_BASE;
    thread_set_parameters(WORLD_MAP_THREAD_SLOT_MESSAGE, DIALOG_TYPE_MESSAGE_BOX, TEXT_ID_BRAVE_STORY_ENTRY_INFO, 0);
    g_menu_stack_types[g_menu_stack_depth] = MENU_STACK_LEVEL_BRAVE_STORY_WORK_HISTORY_ENTRY;
    g_menu_stack_depth++;
}

/* Close a completed job's text level once its window has popped in and
 * window_update_paged_text reports it closed: show the category
 * menu's window and frame again (replaying the frame's pop-in), pop the
 * stack and reopen the completed jobs list. Mirrors
 * update_text_level. */
void brave_story_update_work_history_entry(menu_stack_record_t* unused_level) {
    s32* index = &g_text_window.render_record_index;
    s32 depth;

    if (g_display_object_gs_image_pool[*index].flags & DISPLAY_OBJECT_POP_IN) {
        return;
    }
    if (window_update_paged_text(&g_text_window) != 0) {
        return;
    }
    depth = g_menu_stack_depth;
    g_display_object_animated_pool[g_menu_stack_records[depth - 2].brave_story_propositions.cursor_window].flags
        &= ~DISPLAY_OBJECT_HIDDEN;
    g_display_object_gs_image_pool[g_menu_stack_records[depth - 2].brave_story_propositions.rows_image].flags
        &= ~DISPLAY_OBJECT_HIDDEN;
    g_menu_stack_depth = depth - 1;
    g_display_object_gs_image_pool[g_menu_stack_records[depth - 2].brave_story_propositions.rows_image].flags
        |= DISPLAY_OBJECT_POP_IN;
    open_work_history();
}
