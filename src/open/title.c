/* The title controller stack carries the logo movies, title and sound
 * menus, and the new-game flow through Ramza's name and birthday confirmation. */

#include "fft/front/title.h"
#include "fft/front/controller_stack.h"
#include "fft/front/ending.h"
#include "fft/front/prologue.h"
#include "fft/game/party.h"
#include "fft/game/party_unit.h"
#include "fft/gfx/display_object.h"
#include "fft/gfx/fade.h"
#include "fft/gfx/gfx.h"
#include "fft/menu/menu_screen.h"
#include "fft/menu/option.h"
#include "fft/party/name_entry.h"
#include "fft/script/script_variable.h"
#include "fft/sys/file.h"
#include "fft/sys/input.h"
#include "fft/sys/movie.h"
#include "fft/sys/music.h"
#include "fft/sys/sound.h"
#include "fft/sys/suzuki.h"
#include "fft/sys/system.h"
#include "fft/text/text.h"
#include "fft/world/calendar.h"
#include "fft/world/save.h"
#include "fft/world/window.h"
#include "fft/world/world_map.h"
#include "psx/libc.h"
#include "psx/libcd.h"
#include "psx/libetc.h"
#include "psx/libgpu.h"
#include "psx/libgte.h"
#include "psx/pad.h"
#include "psx/types.h"

/* The birthday screens' entries of OPEN's text (section 23). */
typedef enum birthday_text_id {
    TEXT_ID_BIRTHDAY_TITLE = 0xb800,
    TEXT_ID_BIRTHDAY_MONTH_FIELD = 0xb801,      /* prints the month name in substitution value 0 */
    TEXT_ID_BIRTHDAY_DAY_FIELD = 0xb802,        /* prints the day in substitution value 0 */
    TEXT_ID_BIRTHDAY_MONTH_NAME_FIRST = 0xb803, /* January to December */
    TEXT_ID_BIRTHDAY_CONFIRM_MENU = 0xb80f      /* the confirmation prompt window */
} birthday_text_id_e;

extern prologue_entry_t** g_prologue_entries;
extern u8 g_birthday_title_image[];
extern u8 g_birthday_window_image[];

static void update_logo_movie(controller_record_t* record);
static void update_opening_movie(controller_record_t* record);
static void update_title_menu(controller_record_t* record);
static void update_sound_menu(controller_record_t* record);
static void update_new_game(controller_record_t* record);
static void update_birthday_menu(controller_record_t* record);
static void update_birthday_confirmation(controller_record_t* record);
static void start_opening_movie(s32 start_sector, s32 unused_stream_length, s32 end_frame);
static void build_birthday_window(birthday_date_state_t* menu);
static void push_birthday_confirmation(void);
static void push_birthday_menu(void);
static void push_sound_menu(void);

typedef void (*controller_handler_t)(controller_record_t* record);
/* One callback for each controller_handler_e value, 0 through 12. */
static controller_handler_t s_controller_handlers[13] = {
    update_logo_movie,
    update_opening_movie,
    update_title_menu,
    update_sound_menu,
    update_new_game,
    update_birthday_menu,
    update_birthday_confirmation,
    music_test_update_menu,
    controller_stack_update_text_message,
    movie_update_fftend,
    ending_update_script,
    movie_update_title_demo,
    title_update_card_warning,
};

/* Interior sound-menu fields at +0x1c, with a 25-word controller stride.
 * Direct member stores shrink push_sound_menu's frame by eight bytes. */
extern s32 g_controller_selected_options[];

/* First controller of the title sequence: the FFTST.STR logo movie (10122 sectors; the stream ends
 * at frame 991 and the video alone at frame 734, so its CD audio plays on under the title menu), or
 * the title menu at once when skip_movie is set. */
void title_start_sequence(s32 skip_movie) {
    g_controller_depth = 0;
    if (skip_movie == 0) {
        g_gfx_active_buffer_index = 0;
        movie_start_logo(DISC_SECTOR_OPEN_FFTST_STR, 10122, 991, 734);
    } else {
        title_push_menu(0);
    }
}

/* Run the current controller c: handler
 * s_controller_handlers[g_controller_handler_indices[c - 1]] on record
 * g_controller_records[c - 1]. */
void controller_stack_dispatch_current(void) {
    s32 controller = g_controller_depth;

    s_controller_handlers[g_controller_handler_indices[controller - 1]](&g_controller_records[controller - 1]);
}

/* Start the logo movie at CD mix level 0x76 and push handler 0, whose record
 * keeps the stream's first sector and length for the title menu's CD end
 * position. */
void movie_start_logo(s32 start_sector, s32 stream_length, s32 end_frame, s32 video_end_frame) {
    s32 controller;

    movie_start_stream(start_sector, end_frame, video_end_frame, 0x76);
    g_system_runtime_flags &= ~SYSTEM_RUNTIME_FLAG_DISPLAY_BLANKED;
    controller = g_controller_depth;
    g_controller_records[controller].movie.start_sector = start_sector;
    g_controller_records[controller].movie.stream_length = stream_length;
    g_controller_handler_indices[controller] = CONTROLLER_FFTST_MOVIE;
    g_controller_depth = controller + 1;
}

/* Handler 0, the FFTST.STR logo movie: when the stream has ended, or on Start
 * (which stops the video, blanks the display and leaves the CD audio playing),
 * the controller is replaced by the title menu. The menu is given the sector just
 * past the stream, from the record's start sector and length, as the place to
 * stop the CD audio. */
static void update_logo_movie(controller_record_t* record) {
    if (g_system_runtime_flags & SYSTEM_RUNTIME_FLAG_MOVIE_STREAMING) {
        if (!(g_input_new_button_presses & PSX_PAD_START)) {
            return;
        }

        movie_stop_stream(0);
        SetDispMask(0);
        g_system_runtime_flags |= SYSTEM_RUNTIME_FLAG_DISPLAY_BLANKED;
    }

    g_controller_depth--;
    title_push_menu(record->movie.start_sector + record->movie.stream_length);
}

/* Start the opening movie (the one caller passes the sector of OPEN/FFTOP.STR) with its CD audio
 * at mix level 0x94, and push its controller. */
static void start_opening_movie(s32 start_sector, s32 unused_stream_length, s32 end_frame) {
    s32 controller;

    movie_start_stream(start_sector, end_frame, -1, 0x94);
    g_system_runtime_flags &= ~SYSTEM_RUNTIME_FLAG_DISPLAY_BLANKED;
    controller = g_controller_depth;
    g_controller_handler_indices[controller] = CONTROLLER_FFTOP_MOVIE;
    g_controller_depth = controller + 1;
}

/* CONTROLLER_FFTOP_MOVIE: Start stops the opening movie; once it has stopped the controller
 * pops, blanks the display and ends OPEN with result 0. */
static void update_opening_movie(controller_record_t* unused_record) {
    u32 flags;
    s32 controller;

    if (!(g_system_runtime_flags & SYSTEM_RUNTIME_FLAG_MOVIE_STREAMING)) {
        SetDispMask(0);
        flags = g_system_runtime_flags;
        controller = g_controller_depth;
        g_title_result = TITLE_RESULT_BATTLE;
        flags |= SYSTEM_RUNTIME_FLAG_DISPLAY_BLANKED;
        controller--;
        g_system_runtime_flags = flags;
        flags ^= SYSTEM_RUNTIME_FLAG_RUNNING;
        g_controller_depth = controller;
        g_system_runtime_flags = flags;
        return;
    }

    if (g_input_new_button_presses & PSX_PAD_START) {
        movie_stop_stream(1);
    }
}

/* Build the title menu (logo, four items and cursor) and push its controller.
 * cd_end_position is the CD sector at which the menu stops the audio still
 * playing from the logo movie.
 *
 * The target builds the records base and the x/y view in v0 and copies them
 * into their saved registers. That needs the two short-lived temporaries
 * entry and field: each is referenced again later in the function, so CSE
 * keeps them as the canonical copies, and local allocation then rewrites
 * their remaining setup uses to records and positions. */
void title_push_menu(s32 cd_end_position) {
    RECT rect;
    s32 unused[4]; /* unreferenced; measured: keeps the target's stack frame */
    s32 i;
    s32 record;
    s32 y;
    s32 controller;
    display_object_position_stride_t* positions;
    point32_t* position;
    display_object_animated_t* records;
    display_object_animated_t* entry;
    s32* field;

    g_system_runtime_flags = (g_system_runtime_flags & ~SYSTEM_RUNTIME_FLAG_RGB24) | SYSTEM_RUNTIME_FLAG_WIDE_SCREEN;
    gfx_init_screen_environments(0);
    rect.x = 0;
    rect.y = 0;
    rect.w = 320;
    rect.h = 240;
    if (g_gfx_active_buffer_index != 0) {
        rect.y = 240;
    }
    LoadImage(&rect, g_file_destination);
    DrawSync(0);

    record = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    entry = g_display_object_animated_pool;
    records = entry;
    field = &records->position.x;
    positions = (display_object_position_stride_t*)field;
    g_controller_records[g_controller_depth].title.render_indices[0] = record;
    g_display_object_animated_pool[record].sequence = TITLE_ANIM_LOGO;
    g_display_object_animated_pool[record].priority = 4;
    g_display_object_animated_pool[record].anim_counter = 0;
    g_display_object_animated_pool[record].frame_index = 0;
    positions[record].x = 0;
    positions[record].y = 100;

    for (i = 0, y = 30; i < 4; i++) {
        record = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
        g_controller_records[g_controller_depth].title.render_indices[i + 1] = record;
        g_display_object_animated_pool[record].sequence = TITLE_ANIM_MENU_ENTRY_FIRST + i;
        g_display_object_animated_pool[record].priority = 4;
        records[record].anim_counter = 0;
        g_display_object_animated_pool[record].frame_index = 0;
        positions[record].y = y;
        y += 12;
        positions[record].x = -24;
    }

    record = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_controller_records[g_controller_depth].title.cursor_record = record;
    entry = &g_display_object_animated_pool[record];
    entry->sequence = TITLE_ANIM_MENU_CURSOR;
    g_display_object_animated_pool[record].priority = 4;
    g_display_object_animated_pool[record].anim_counter = 0;
    g_display_object_animated_pool[record].frame_index = 0;
    g_display_object_animated_pool[record].flags |= DISPLAY_OBJECT_HIDDEN;
    position = &g_display_object_animated_pool[record].position;
    position->x = 96;
    position->y = 88;

    if (g_system_runtime_flags & SYSTEM_RUNTIME_FLAG_DISPLAY_BLANKED) {
        fade_tile_start_in(32);
    }

    controller = g_controller_depth;
    g_controller_records[controller].title.cursor = TITLE_MENU_NEW_GAME;
    g_controller_records[controller].title.idle_timer = 0;
    g_controller_records[controller].title.cd_end_position = cd_end_position;
    g_controller_records[controller].title.state = TITLE_STATE_MENU;
    g_controller_records[controller].title.exiting = 0;
    record = g_controller_records[controller].title.render_indices[g_controller_records[controller].title.cursor + 1];
    g_controller_depth = controller + 1;
    g_display_object_animated_pool[record].palette = TITLE_MENU_ENTRY_HIGHLIGHTED_PALETTE;
    field = &g_controller_handler_indices[controller];
    *field = CONTROLLER_TITLE_MENU;
}

/* Show the four title menu entries. */
static void show_menu_entries(title_menu_state_t* title) {
    g_display_object_animated_pool[title->render_indices[1]].flags &= ~DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[title->render_indices[2]].flags &= ~DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[title->render_indices[3]].flags &= ~DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[title->render_indices[4]].flags &= ~DISPLAY_OBJECT_HIDDEN;
}

/* Hide the four title menu entries. */
static void hide_menu_entries(title_menu_state_t* title) {
    g_display_object_animated_pool[title->render_indices[1]].flags |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[title->render_indices[2]].flags |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[title->render_indices[3]].flags |= DISPLAY_OBJECT_HIDDEN;
    g_display_object_animated_pool[title->render_indices[4]].flags |= DISPLAY_OBJECT_HIDDEN;
}

/* Per-frame handler for the OPEN title menu controller.
 *
 * While the CD audio plays it watches the current sector and stops the drive
 * at the record's end position. Once the audio has stopped and the menu has
 * been idle for 601 frames it fades out and starts the next demo movie.
 * Circle or Start confirms the cursor entry: New Game, Continue and Tutorial
 * fade out and then dispatch (Continue runs the memory card screen and ends
 * OPEN with 0 or 1 for a loaded save, Tutorial ends it with 2), while
 * Sound opens the sound type menu without fading. Up and Down (and Select)
 * move the highlight between the four entries.
 */
static void update_title_menu(controller_record_t* record) {
    title_menu_state_t* state = &record->title;
    u8 loc[8];
    s32 status;
    s32 remaining;
    s32 flags;
    s32 demo;
    s32 start_sector;
    s32 stream_length;
    s32 end_frame;
    s32 cd_mix_level;

    if (g_fade_tile.flags & FADE_TILE_ACTIVE) {
        return;
    }

    /* Stop the CD audio as the exit timer runs out: pause at 3, then hold at 2 until the
     * pause completes, pausing again after a disk error. */
    if (state->exiting != 0) {
        if (g_system_runtime_flags & SYSTEM_RUNTIME_FLAG_CD_AUDIO_PLAYING) {
            state->exit_timer--;
            if (state->exit_timer == 3) {
                CdControl(CdlPause, 0, 0);
            }

            /* remaining is 2 here, which is also CdSync's complete status. */
            remaining = state->exit_timer;
            if (remaining == 2) {
                status = CdSync(1, loc);
                if (status == CdlDiskError) {
                    CdControl(CdlPause, 0, 0);
                } else if (status != remaining) {
                    state->exit_timer++;
                }
            }
            if (state->exit_timer != 0) {
                return;
            }
            state->exiting = 0;
            g_system_runtime_flags ^= SYSTEM_RUNTIME_FLAG_CD_AUDIO_PLAYING;
            return;
        }
        state->exiting = 0;
        return;
    }

    /* At the track's end position, fade the CD mix out and start the exit countdown. */
    if (g_system_runtime_flags & SYSTEM_RUNTIME_FLAG_CD_AUDIO_PLAYING) {
        CdControlB(CdlGetlocL, 0, loc);
        if (CdPosToInt((CdlLOC*)loc) >= state->cd_end_position) {
            sound_set_cd_mix_and_volume(0, 32);
            state->exit_timer = 32;
            state->exiting = 1;
            return;
        }
    }

    if (state->state == TITLE_STATE_DEMO_MOVIE) {
        if (g_fade_tile.flags & FADE_TILE_ACTIVE) {
            return;
        }
        /* Drop the menu's six render records and this controller, then play the next of three demos. */
        g_gfx_active_buffer_index = 1;
        g_system_runtime_flags ^= SYSTEM_RUNTIME_FLAG_INPUT_DISABLED;
        g_display_object_animated_count -= 6;
        g_display_object_queue_count -= 6;
        demo = g_title_demo_movie_index;
        g_controller_depth--;
        switch (demo) {
        case 1:
            start_sector = DISC_SECTOR_OPEN_FFTPR_STR;
            stream_length = 7520;
            end_frame = 695;
            cd_mix_level = 0x7a;
            break;
        case 2:
            start_sector = DISC_SECTOR_OPEN_FFTUNIT_STR;
            stream_length = 34449;
            end_frame = 3405;
            cd_mix_level = 0x73;
            break;
        default:
            start_sector = DISC_SECTOR_OPEN_FFTPRE_STR;
            stream_length = 14544;
            end_frame = 1358;
            cd_mix_level = 0x85;
            break;
        }

        movie_start_title_demo(start_sector, stream_length, end_frame, cd_mix_level);
        g_title_demo_movie_index++;
        if (g_title_demo_movie_index >= 3) {
            g_title_demo_movie_index = 0;
        }
        return;
    }

    if (state->state == TITLE_STATE_SOUND_MENU) {
        state->state = TITLE_STATE_MENU;
        hide_menu_entries(state);
        push_sound_menu();
        return;
    }

    /* Input is disabled while a confirm fades out; once the fade ends, act on the chosen entry. */
    flags = g_system_runtime_flags;
    if (flags & SYSTEM_RUNTIME_FLAG_INPUT_DISABLED) {
        s32 cursor;

        if (g_fade_tile.flags & FADE_TILE_ACTIVE) {
            return;
        }

        g_system_runtime_flags = flags ^ SYSTEM_RUNTIME_FLAG_INPUT_DISABLED;
        movie_pause_cd_audio();
        g_system_runtime_flags &= ~SYSTEM_RUNTIME_FLAG_WIDE_SCREEN;
        gfx_init_screen_environments(1);
        cursor = state->cursor;
        switch (cursor) {
        case TITLE_MENU_NEW_GAME:
            g_debug_display_enabled = 0;
            g_system_runtime_flags &= ~(SYSTEM_RUNTIME_FLAG_WORLD_OVERLAY_LOADED | SYSTEM_RUNTIME_FLAG_PARTY_CHOSEN);
            g_display_object_animated_count -= 6;
            g_display_object_queue_count -= 6;
            g_controller_depth--;
            title_start_new_game();
            return;

        case TITLE_MENU_CONTINUE:
            g_system_runtime_flags |= SYSTEM_RUNTIME_FLAG_DISPLAY_BLANKED;
            title_prepare_party(PARTY_NEW_GAME_EMPTY, 1);
            DrawSync(0);
            VSync(0);
            SetDispMask(1);

            /* Nothing was loaded: rebuild the title screen and its menu controller. */
            if (save_run_screen(0) == 0) {
                g_file_current_openbk_image_id = -1;
                file_request_opnbk_image(0, g_file_destination);
                file_wait_pending();
                g_display_object_animated_count -= 6;
                g_display_object_queue_count -= 6;
                g_controller_depth--;
                SetDispMask(0);
                g_system_runtime_flags |= SYSTEM_RUNTIME_FLAG_DISPLAY_BLANKED;
                title_push_menu(0);
                return;
            }

            /* A loaded save ends OPEN with 1 (the cursor) or, when it has a next scenario
             * and no formation return event, with 0. */
            g_system_runtime_flags ^= SYSTEM_RUNTIME_FLAG_RUNNING;
            if (script_variable_get(SCRIPT_VAR_FORMATION_RETURN_EVENT) != 0
                || script_variable_get(SCRIPT_VAR_NEXT_SCENARIO) == 0) {
                g_title_result = cursor;
                return;
            }
            g_title_result = TITLE_RESULT_BATTLE;
            return;

        case TITLE_MENU_TUTORIAL:
            title_prepare_party(PARTY_NEW_GAME_RAMZA, 1);
            g_title_result = TITLE_RESULT_TUTORIAL;
            g_display_object_animated_count -= 6;
            g_display_object_queue_count -= 6;
            g_controller_depth--;
            g_world_map_flags |= WORLD_MAP_FLAG_TITLE_TUTORIAL;
            g_system_runtime_flags ^= SYSTEM_RUNTIME_FLAG_RUNNING;
            return;
        }
        return;
    }

    /* After 601 idle frames with the CD audio stopped, fade out into a demo movie. */
    state->idle_timer++;
    if (!(flags & SYSTEM_RUNTIME_FLAG_CD_AUDIO_PLAYING) && state->idle_timer >= 601) {
        state->state = TITLE_STATE_DEMO_MOVIE;
        g_fade_tile.ot_index = 2;
        fade_tile_start_out(32);
        g_system_runtime_flags |= SYSTEM_RUNTIME_FLAG_INPUT_DISABLED;
        return;
    }

    if (g_input_new_button_presses & (PSX_PAD_CIRCLE | PSX_PAD_START)) {
        sound_set_cd_mix_and_volume(0, 100);
        state->exit_timer = 50;
        state->exiting = 1;
        sound_play_sfx(SOUND_SFX_CONFIRM);

        /* These three fade out first; the dispatch above runs once the fade ends. */
        switch (state->cursor) {
        case TITLE_MENU_NEW_GAME:
        case TITLE_MENU_CONTINUE:
        case TITLE_MENU_TUTORIAL:
            g_fade_tile.ot_index = 2;
            fade_tile_start_out(32);
            g_system_runtime_flags |= SYSTEM_RUNTIME_FLAG_INPUT_DISABLED;
            return;
        case TITLE_MENU_SOUND:
            state->state = TITLE_STATE_SOUND_MENU;
            return;
        }
        return;
    }

    if (input_update_repeat(PSX_PAD_UP)) {
        state->idle_timer = 0;
        g_display_object_animated_pool[state->render_indices[state->cursor + 1]].palette = 0;
        state->cursor--;
        if (state->cursor < 0) {
            state->cursor = TITLE_MENU_SOUND;
        }
        g_display_object_animated_pool[state->render_indices[state->cursor + 1]].palette
            = TITLE_MENU_ENTRY_HIGHLIGHTED_PALETTE;
        sound_play_sfx(SOUND_SFX_CURSOR_MOVE);
    }

    if (input_update_repeat(PSX_PAD_DOWN) || (g_input_new_button_presses & PSX_PAD_SELECT)) {
        state->idle_timer = 0;
        g_display_object_animated_pool[state->render_indices[state->cursor + 1]].palette = 0;
        state->cursor++;
        if (state->cursor >= 4) {
            state->cursor = TITLE_MENU_NEW_GAME;
        }
        g_display_object_animated_pool[state->render_indices[state->cursor + 1]].palette
            = TITLE_MENU_ENTRY_HIGHLIGHTED_PALETTE;
        sound_play_sfx(SOUND_SFX_CURSOR_MOVE);
    }
}

/* Build the three-entry sound-type menu and select the saved option.
 *
 * The target reaches three fields through a pointer to the record or to its
 * x member (base register plus offset) and the others as plain array members
 * (absolute address plus index); the spellings below keep that split. The
 * selected render-record index is likewise read through the controller
 * record, while sound_mode_selection and step are addressed through
 * g_controller_selected_options. */
static void push_sound_menu(void) {
    s32 i;
    s32 record;
    /* Pin required: unpinned, the controller index and the stream base swap
     * $a0 and $a1. */
    register s32 controller_index __asm__("$4");
    s32 sound_type;
    s32 selected_record;
    point32_t* position;
    title_sound_type_menu_t* menu;

    for (i = 0; i < TITLE_SOUND_MENU_ENTRY_COUNT; i++) {
        record = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
        g_controller_records[g_controller_depth].sound_menu.entry_render_indices[i] = record;
        g_display_object_animated_pool[record].priority = 4;
        g_display_object_animated_pool[record].sequence = TITLE_ANIM_SOUND_ENTRY_FIRST + i;
        (&g_display_object_animated_pool[record])->anim_counter = 0;
        g_display_object_animated_pool[record].frame_index = 0;
        position = &g_display_object_animated_pool[record].position;
        position->y = i * 12 + 30;
        position->x = -20;
    }

    g_controller_selected_options[g_controller_depth * 25 + 1] = 0;
    sound_type = suzuki_sound_get_type();
    controller_index = g_controller_depth;
    g_controller_selected_options[controller_index * 25] = sound_type;
    menu = &g_controller_records[controller_index].sound_menu;
    sound_type <<= 2;
    /* The explicit byte offset preserves the target's index shift before the
     * menu-base addition; direct array indexing schedules those instructions
     * in the opposite order. */
    sound_type += (s32)menu;
    selected_record = *(s32*)sound_type;
    g_controller_depth = controller_index + 1;
    g_display_object_animated_pool[selected_record].palette = TITLE_MENU_ENTRY_HIGHLIGHTED_PALETTE;
    g_controller_handler_indices[controller_index] = CONTROLLER_SOUND_TYPE_MENU;
}

/* Per-frame handler of the sound type menu (handler 3).
 *
 * Circle or Start applies the highlighted mode (mono, stereo or wide) with
 * suzuki_sound_set_type and stores it in the game options; Cross leaves the mode as
 * it is. Both set step 2, and the next update releases the three option records,
 * pops the controller, shows the title menu's four entries again and zeroes the
 * title controller's idle timer. Up, and Down or Select, move the highlight and
 * wrap around. */
static void update_sound_menu(controller_record_t* record) {
    title_sound_type_menu_t* menu = &record->sound_menu;
    s32 render_record;

    if (menu->step == 2) {
        g_display_object_animated_count -= TITLE_SOUND_MENU_ENTRY_COUNT;
        g_display_object_queue_count -= TITLE_SOUND_MENU_ENTRY_COUNT;
        g_controller_depth -= 1;
        show_menu_entries(&g_controller_records[g_controller_depth - 1].title);
        /* The title menu underneath, addressed from the pushed-record base. */
        g_controller_records[g_controller_depth - 1].title.idle_timer = 0;
        return;
    }

    if (g_input_new_button_presses & (PSX_PAD_CIRCLE | PSX_PAD_START)) {
        suzuki_sound_set_type(menu->sound_mode_selection);
        g_game_options.fields.sound_mode = menu->sound_mode_selection;
        sound_play_sfx(SOUND_SFX_CONFIRM);
        menu->step = 2;
        return;
    }
    if (g_input_new_button_presses & PSX_PAD_CROSS) {
        sound_play_sfx(SOUND_SFX_CANCEL);
        menu->step = 2;
        return;
    }

    if (input_update_repeat(PSX_PAD_UP)) {
        render_record = menu->entry_render_indices[menu->sound_mode_selection];
        g_display_object_animated_pool[render_record].palette = 0;
        menu->sound_mode_selection -= 1;
        if (menu->sound_mode_selection < SUZUKI_SOUND_TYPE_MONO) {
            menu->sound_mode_selection = SUZUKI_SOUND_TYPE_WIDE;
        }
        render_record = menu->entry_render_indices[menu->sound_mode_selection];
        g_display_object_animated_pool[render_record].palette = TITLE_MENU_ENTRY_HIGHLIGHTED_PALETTE;
        sound_play_sfx(SOUND_SFX_CURSOR_MOVE);
    }

    if (input_update_repeat(PSX_PAD_DOWN) || (g_input_new_button_presses & PSX_PAD_SELECT)) {
        render_record = menu->entry_render_indices[menu->sound_mode_selection];
        g_display_object_animated_pool[render_record].palette = 0;
        menu->sound_mode_selection += 1;
        if (menu->sound_mode_selection > SUZUKI_SOUND_TYPE_WIDE) {
            menu->sound_mode_selection = SUZUKI_SOUND_TYPE_MONO;
        }
        render_record = menu->entry_render_indices[menu->sound_mode_selection];
        g_display_object_animated_pool[render_record].palette = TITLE_MENU_ENTRY_HIGHLIGHTED_PALETTE;
        sound_play_sfx(SOUND_SFX_CURSOR_MOVE);
    }
}

/* Begin the new-game prologue: start MUSIC_NEW_GAME with the master volume
 * ramping up from 0, upload the prologue's text pages, read OPNBK image 1 as the
 * frame image, request the 12-entry sequence g_prologue_entries
 * with its text in ordering-table entries 3 and 4, and push the new-game
 * controller (handler 4) at step 0 as the screen is revealed. */
void prologue_start(void) {
    s32 controller;
    s32 unused[4]; /* unreferenced; measured: keeps the target's stack frame */

    suzuki_sound_set_master_volume(0, 1);
    music_set_track(MUSIC_NEW_GAME);
    suzuki_sound_set_master_volume(0x3fff, 5);
    prologue_load_text_pages();
    file_request_opnbk_image(1, g_file_destination);
    file_wait_pending();
    prologue_init_sequence(12, 3, g_prologue_entries);
    fade_tile_start_in(32);

    controller = g_controller_depth;
    g_controller_records[controller].new_game.step = NEW_GAME_STEP_PROLOGUE;
    g_controller_handler_indices[controller] = CONTROLLER_NEW_GAME_START;
    g_controller_depth = controller + 1;
}

/* Per-frame handler of the new-game controller (handler 4).
 *
 * NEW_GAME_STEP_PROLOGUE waits for the overlay fade and runs the prologue
 * (prologue_update) to its end. NEW_GAME_STEP_NAME_ENTRY builds the new-game
 * party (loading WORLD if needed), copies the displayed frame into the frame
 * image and the other buffer, runs the WORLD name-entry screen, stores the
 * 16-byte name in party slot 0 and replaces itself with the birthday date
 * controller.
 *
 * NEW_GAME_STEP_MUSIC_TEST unloads the music and starts the music test
 * controller; nothing in OPEN.BIN stores it. */
static void update_new_game(controller_record_t* record) {
    new_game_state_t* state = &record->new_game;
    RECT rect;
    u8* name;
    party_unit_t* party;

    if (state->step == NEW_GAME_STEP_MUSIC_TEST) {
        if (g_fade_tile.flags & FADE_TILE_ACTIVE) {
            return;
        }
        music_unload_current_scenario();
        g_controller_depth -= 1;
        music_test_open_menu();
        return;
    }

    if (state->step == NEW_GAME_STEP_NAME_ENTRY) {
        title_prepare_party(PARTY_NEW_GAME_RAMZA, 0);
        menu_screen_init_open_text();

        /* Copy the displayed buffer into the frame image, then into the draw buffer. */
        if (g_gfx_active_buffer_index != 0) {
            rect.x = 0;
            rect.y = 0;
            rect.w = 256;
            rect.h = 240;
        } else {
            rect.x = 0;
            rect.y = 240;
            rect.w = 256;
            rect.h = 240;
        }
        StoreImage(&rect, g_file_destination);
        DrawSync(0);

        if (g_gfx_active_buffer_index == 0) {
            rect.x = 0;
            rect.y = 0;
            rect.w = 256;
            rect.h = 240;
        } else {
            rect.x = 0;
            rect.y = 240;
            rect.w = 256;
            rect.h = 240;
        }
        LoadImage(&rect, g_file_destination);
        DrawSync(0);

        g_file_current_openbk_image_id = -1;
        name = name_entry_run_screen(text_find_entry(TEXT_ID_UNIT_NAME_SPECIAL_BASE), g_file_destination);
        party = party_unit_get(0);
        memcpy(party->name, name, sizeof(party->name));
        g_controller_depth -= 1;
        push_birthday_menu();
        return;
    }

    if (g_fade_tile.flags & FADE_TILE_ACTIVE) {
        return;
    }
    if (prologue_update() != 0) {
        return;
    }
    prologue_finished_stub();
    state->step = NEW_GAME_STEP_NAME_ENTRY;
}

/* Pushes the birthday date-entry controller (handler 5,
 * update_birthday_menu) with its cursor record and the date prompt
 * record, then seeds month/day to 1 and builds the menu text.
 *
 * Shaped like push_birthday_confirmation: the controller record
 * is reached through g_controller_records[g_controller_depth]
 * on every use (the target reloads the index after each call rather than
 * keeping it in a local), and the prompt record's position is written through
 * the images x/y view so the base register is set before the index scale.
 *
 * One `record` variable serves both the 36- and the 56-byte allocation; two
 * variables let the first live in v0 and drop s2 from the frame. `s32
 * unused[4]` is the 0x10-byte frame hole the declared locals cannot explain,
 * giving the target's 0x48-byte frame. `half_width` is its own statement
 * before the position stores, which hoists the `lhu` of quad.w into the
 * load-delay slot instead of emitting a nop.
 */
static void push_birthday_menu(void) {
    RECT quad;
    s32 unused[4]; /* unreferenced; measured: keeps the target's stack frame */
    s32 record;
    s32 controller;
    s32 half_width;
    point32_t* position;

    record = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_controller_records[g_controller_depth].birthday_date.cursor_record = record;
    g_display_object_animated_pool[record].sequence = TITLE_ANIM_DATE_CURSOR;
    g_display_object_animated_pool[record].priority = 4;
    g_display_object_animated_pool[record].anim_counter = 0;
    g_display_object_animated_pool[record].frame_index = 0;

    record = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);
    g_controller_records[g_controller_depth].birthday_date.title_image = record;
    quad.x = 0;
    quad.y = 0;
    quad.w = 128;
    quad.h = 64;
    window_init_text_record(record, quad, 0, TEXT_ID_BIRTHDAY_TITLE, g_birthday_title_image);
    position = &g_display_object_gpu_image_pool[0].position;
    position = (point32_t*)((u8*)position + record * sizeof(display_object_gpu_image_t));
    half_width = quad.w / 2;
    position->y = -96;
    position->x = -half_width;
    g_display_object_gpu_image_pool[record].priority = 4;
    g_controller_records[g_controller_depth].birthday_date.month = 1;
    g_controller_records[g_controller_depth].birthday_date.day = 1;
    build_birthday_window(&g_controller_records[g_controller_depth].birthday_date);

    controller = g_controller_depth;
    g_display_object_gpu_image_pool[g_controller_records[controller].birthday_date.window_image].flags
        |= DISPLAY_OBJECT_POP_IN;
    g_display_object_animated_pool[g_controller_records[controller].birthday_date.cursor_record].position.x
        = g_display_object_gpu_image_pool[g_controller_records[controller].birthday_date.window_image].position.x + 70;
    g_controller_depth = controller + 1;
    g_display_object_animated_pool[g_controller_records[controller].birthday_date.cursor_record].position.y
        = g_display_object_gpu_image_pool[g_controller_records[controller].birthday_date.window_image].position.y + 24;
    g_controller_records[controller].birthday_date.selecting_month = 0;
    g_controller_handler_indices[controller] = CONTROLLER_BIRTHDAY_DATE;
}

/* Rebuild the selected birthday's month and day in the lower menu window.
 *
 * The month label is centered from its measured width; both entries are drawn
 * into one scratch image before it is uploaded to VRAM. */
static void build_birthday_window(birthday_date_state_t* menu) {
    RECT quad;
    point32_t position;
    s16 width;
    s16 rows;
    s32 index = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);
    s32 text_id;
    point32_t* translation;
    s32* substitution;

    menu->window_image = index;
    quad.x = 0;
    quad.y = 64;
    quad.w = 80;
    quad.h = 32;
    window_build_render_record_image(index, quad, 0, (u32*)g_birthday_window_image);

    text_id = TEXT_ID_BIRTHDAY_MONTH_NAME_FIRST + menu->month - 1;
    text_measure_pixels(&width, &rows, text_find_entry(text_id));

    position.x = 28 - width / 2;
    position.y = 8;
    substitution = g_text_substitution_values;
    *substitution = text_id;
    window_render_text_entry(index, TEXT_ID_BIRTHDAY_MONTH_FIELD, position, g_birthday_window_image);

    position.x = 48;
    position.y = 8;
    *substitution = menu->day;
    window_render_text_entry(index, TEXT_ID_BIRTHDAY_DAY_FIELD, position, g_birthday_window_image);

    window_load_render_record_image(index, (u32*)g_birthday_window_image);

    translation = &g_display_object_gpu_image_pool[0].position;
    translation = (point32_t*)((u8*)translation + index * sizeof(display_object_gpu_image_t));
    translation->x = -(quad.w / 2);
    translation->y = -16;
    g_display_object_gpu_image_pool[index].priority = 4;
    g_display_object_gpu_image_pool[index].flags &= ~DISPLAY_OBJECT_POP_IN;
}

/* Restore the date-selection records after leaving the confirmation prompt. */
static void restore_birthday_menu(birthday_date_state_t* menu) {
    display_object_gpu_image_t* images = g_display_object_gpu_image_pool;
    /* The target reserves a 24-byte frame it never touches, as in the twin
     * dim_birthday_menu. */
    s32 unused[6];
    s32 cursor;
    s32 cursor_last;
    display_object_gpu_image_t* window;
    display_object_gpu_image_t* title;

    g_display_object_animated_pool[menu->cursor_record].sequence = TITLE_ANIM_DATE_CURSOR;

    cursor = menu->cursor_record;
    g_display_object_animated_pool[cursor].anim_counter = 0;
    g_display_object_animated_pool[cursor].frame_index = 0;

    g_display_object_animated_pool[menu->retained_title_record].color.r = 0x80;
    g_display_object_animated_pool[menu->retained_title_record].color.g = 0x80;
    g_display_object_animated_pool[menu->retained_title_record].color.b = 0x80;

    window = &images[menu->window_image];
    cursor_last = menu->cursor_record;
    title = &images[menu->title_image];
    window->palette = 0;
    title->palette = 0;
    g_display_object_animated_pool[cursor_last].palette = 0;
}

/* Recolor the birthday menu's render records for the confirmation prompt:
 * the date cursor takes TITLE_ANIM_DATE_CURSOR_DIMMED and palette 7, the retained title actor is grayed, and
 * the title and date windows take palette 2 (the CLUT 16 entries right of
 * clut).
 *
 * The target reserves a 24-byte frame it never touches (the stack adjustment
 * is even scheduled into the last load-delay slot), retained here as an unused local. */
static void dim_birthday_menu(birthday_date_state_t* state) {
    s32 unused[6]; /* unreferenced; measured: keeps the target's stack frame */

    g_display_object_animated_pool[state->cursor_record].sequence = TITLE_ANIM_DATE_CURSOR_DIMMED;
    g_display_object_animated_pool[state->cursor_record].frame_index
        = g_display_object_animated_pool[state->cursor_record].anim_counter = 0;

    g_display_object_animated_pool[state->retained_title_record].color.r = 0x40;
    g_display_object_animated_pool[state->retained_title_record].color.g = 0x40;
    g_display_object_animated_pool[state->retained_title_record].color.b = 0x40;

    g_display_object_animated_pool[state->cursor_record].palette = 7;

    g_display_object_gpu_image_pool[state->title_image].palette = 2;
    g_display_object_gpu_image_pool[state->window_image].palette = 2;
}

#define BIRTHDAY_MONTH_COUNT 12
#define BIRTHDAY_CURSOR_STEP 32

/* Per-frame handler of the birthday date-entry controller (handler 5).
 *
 * Input is ignored while the date window is popping in. Start or Circle recolors
 * the menu for the prompt and pushes the confirmation controller. Up and Down
 * (with auto-repeat) step the selected field: a day rolls over into the next or
 * previous month, a month wraps between December and January and clamps the day
 * to the new month's length. Each change releases the date window record (the
 * last one allocated) and rebuilds it. Left selects the month field and Right the
 * day field, moving the cursor 32 pixels.
 *
 * February has 28 days in g_calendar_month_lengths, so 29 February cannot be
 * entered. */
static void update_birthday_menu(controller_record_t* record) {
    birthday_date_state_t* menu = &record->birthday_date;
    if (g_display_object_gpu_image_pool[menu->window_image].flags & DISPLAY_OBJECT_POP_IN) {
        return;
    }

    if (g_input_new_button_presses & (PSX_PAD_START | PSX_PAD_CIRCLE)) {
        sound_play_sfx(SOUND_SFX_CONFIRM);
        dim_birthday_menu(menu);
        push_birthday_confirmation();
        return;
    }

    if (input_update_repeat(PSX_PAD_UP)) {
        if (menu->selecting_month == 0) {
            menu->day += 1;
            if (g_calendar_month_lengths[menu->month - 1] < menu->day) {
                menu->month += 1;
                if (menu->month > BIRTHDAY_MONTH_COUNT) {
                    menu->month = 1;
                }
                menu->day = 1;
            }
        } else {
            menu->month += 1;
            if (menu->month > BIRTHDAY_MONTH_COUNT) {
                menu->month = 1;
            }
            if (g_calendar_month_lengths[menu->month - 1] < menu->day) {
                menu->day = g_calendar_month_lengths[menu->month - 1];
            }
        }
        g_display_object_queue_count -= 1;
        g_display_object_image_count -= 1;
        build_birthday_window(menu);
        sound_play_sfx(SOUND_SFX_CURSOR_MOVE);
    } else if (input_update_repeat(PSX_PAD_DOWN)) {
        if (menu->selecting_month == 0) {
            menu->day -= 1;
            if (menu->day <= 0) {
                menu->month -= 1;
                if (menu->month <= 0) {
                    menu->month = BIRTHDAY_MONTH_COUNT;
                }
                menu->day = g_calendar_month_lengths[menu->month - 1];
            }
        } else {
            menu->month -= 1;
            if (menu->month <= 0) {
                menu->month = BIRTHDAY_MONTH_COUNT;
            }
            if (g_calendar_month_lengths[menu->month - 1] < menu->day) {
                menu->day = g_calendar_month_lengths[menu->month - 1];
            }
        }
        g_display_object_queue_count -= 1;
        g_display_object_image_count -= 1;
        build_birthday_window(menu);
        sound_play_sfx(SOUND_SFX_CURSOR_MOVE);
    }

    if ((g_input_new_button_presses & PSX_PAD_LEFT) && menu->selecting_month == 0) {
        menu->selecting_month = 1;
        g_display_object_animated_pool[menu->cursor_record].position.x -= BIRTHDAY_CURSOR_STEP;
        sound_play_sfx(SOUND_SFX_CURSOR_MOVE);
    }

    if ((g_input_new_button_presses & PSX_PAD_RIGHT) && menu->selecting_month != 0) {
        menu->selecting_month = 0;
        g_display_object_animated_pool[menu->cursor_record].position.x += BIRTHDAY_CURSOR_STEP;
        sound_play_sfx(SOUND_SFX_CURSOR_MOVE);
    }
}

/* Pushes the birthday confirmation controller (handler 6,
 * update_birthday_confirmation) with its two cursor records and
 * the confirmation prompt window.
 *
 * The pushed record is written member by member through the record array:
 * only direct array indexing keeps the target's per-field absolute
 * addressing. The prompt window's position is written through the
 * images x/y view, which sets the base register before the index scale.
 * The unused array reproduces the target's 0x70-byte frame.
 */
static void push_birthday_confirmation(void) {
    RECT quad;
    s32 unused[12]; /* unreferenced; measured: keeps the target's stack frame */
    s32 record;
    s32 controller;
    point32_t* position;

    record = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_controller_records[g_controller_depth].birthday_confirmation.cursor_record = record;
    g_display_object_animated_pool[record].sequence = TITLE_ANIM_CONFIRM_CURSOR;
    g_display_object_animated_pool[record].priority = 3;
    g_display_object_animated_pool[record].anim_counter = 0;
    g_display_object_animated_pool[record].frame_index = 0;

    record = display_object_append_animated(g_display_object_queue, &g_display_object_queue_count);
    g_controller_records[g_controller_depth].birthday_confirmation.label_record = record;
    g_display_object_animated_pool[record].sequence = TITLE_ANIM_CONFIRM_LABEL;
    g_display_object_animated_pool[record].priority = 3;
    g_display_object_animated_pool[record].anim_counter = 0;
    g_display_object_animated_pool[record].frame_index = 0;

    record = display_object_append_image(g_display_object_queue, &g_display_object_queue_count);
    g_controller_records[g_controller_depth].birthday_confirmation.menu_image = record;
    quad.x = 0;
    quad.y = 96;
    quad.w = 40;
    quad.h = 48;
    window_init_text_record(record, quad, 0, TEXT_ID_BIRTHDAY_CONFIRM_MENU, g_birthday_title_image);
    controller = g_controller_depth;
    position = &g_display_object_gpu_image_pool[0].position;
    position = (point32_t*)((u8*)position + record * sizeof(display_object_gpu_image_t));
    position->x = 60;
    position->y = 40;
    g_display_object_gpu_image_pool[record].priority = 3;

    g_display_object_animated_pool[g_controller_records[controller].birthday_confirmation.cursor_record].position.x
        = g_display_object_gpu_image_pool[record].position.x + 4;
    g_display_object_animated_pool[g_controller_records[controller].birthday_confirmation.cursor_record].position.y
        = g_display_object_gpu_image_pool[record].position.y + 12;
    g_display_object_animated_pool[g_controller_records[controller].birthday_confirmation.label_record].position.x
        = g_display_object_gpu_image_pool[record].position.x + 2;
    g_controller_depth = controller + 1;
    g_display_object_animated_pool[g_controller_records[controller].birthday_confirmation.label_record].position.y
        = g_display_object_gpu_image_pool[record].position.y - 2;
    g_controller_records[controller].birthday_confirmation.selected_option = 0;
    g_controller_handler_indices[controller] = CONTROLLER_BIRTHDAY_CONFIRMATION;
}

/* Handle the final birthday prompt. Circle on the first option stores Ramza's birthday and zodiac
 * and fades out; once the fade has finished, the birthday controllers are released and the
 * FFTOP.STR opening movie starts. Circle on the second option, like Cross, returns to the date
 * menu. Up and Down toggle the option.
 *
 * The zodiac byte holds bit 8 of the day of the year in bit 0 and the sign (0 = Aries) in the high
 * nibble.
 */
static void update_birthday_confirmation(controller_record_t* record) {
    birthday_confirmation_state_t* menu = &record->birthday_confirmation;
    s32 month;
    s32 day;
    s32 value;
    party_unit_t* member;
    u32 buttons;

    if ((g_system_runtime_flags & SYSTEM_RUNTIME_FLAG_INPUT_DISABLED) && !(g_fade_tile.flags & FADE_TILE_ACTIVE)) {
        /* Release both birthday controllers and their six render records. */
        g_system_runtime_flags ^= SYSTEM_RUNTIME_FLAG_INPUT_DISABLED;
        music_unload_current_scenario();
        g_gfx_active_buffer_index = 1;
        g_display_object_image_count -= 3;
        g_display_object_animated_count -= 3;
        g_display_object_queue_count -= 6;
        g_controller_depth -= 2;
        start_opening_movie(DISC_SECTOR_OPEN_FFTOP_STR, 25816, 2532);
        return;
    }

    buttons = g_input_new_button_presses;
    if (buttons & PSX_PAD_CIRCLE) {
        sound_play_sfx(SOUND_SFX_CONFIRM);
        if (menu->selected_option == 0) {
            /* The date controller sits below this one on the controller stack. */
            month = g_controller_records[g_controller_depth - 2].birthday_date.month;
            day = g_controller_records[g_controller_depth - 2].birthday_date.day;
            script_variable_set(SCRIPT_VAR_PLAYER_BIRTH_MONTH, month);
            script_variable_set(SCRIPT_VAR_PLAYER_BIRTH_DAY, day);
            value = calendar_date_to_day_index(month, day);
            calendar_date_to_zodiac(&month, &day);
            member = party_unit_get(0);
            member->birthday_day = value;
            member->zodiac
                = ((value & (PARTY_BIRTHDAY_DAY_HIGH_BIT_MASK << 8)) >> 8) | ((month - 1) << PARTY_ZODIAC_SHIFT);
            music_set_target_volume(0, 96);
            fade_tile_start_out(32);
            g_system_runtime_flags |= SYSTEM_RUNTIME_FLAG_INPUT_DISABLED;
            return;
        }
        /* Release this controller's three render records and return to the date menu. */
        g_display_object_queue_count -= 3;
        g_display_object_image_count -= 1;
        g_display_object_animated_count -= 2;
        g_controller_depth -= 1;
        restore_birthday_menu(&g_controller_records[g_controller_depth - 1].birthday_date);
        return;
    }
    if (buttons & PSX_PAD_CROSS) {
        sound_play_sfx(SOUND_SFX_CANCEL);
        /* Same cancel path as above; GCC cross-jumps the two copies into this one. */
        g_display_object_queue_count -= 3;
        g_display_object_image_count -= 1;
        g_display_object_animated_count -= 2;
        g_controller_depth -= 1;
        restore_birthday_menu(&g_controller_records[g_controller_depth - 1].birthday_date);
        return;
    }

    if (input_update_repeat(PSX_PAD_UP) || input_update_repeat(PSX_PAD_DOWN)) {
        menu->selected_option ^= 1;
        /* Adding 12 before the option offset keeps the target's (option * 16 + 12) + y evaluation. */
        g_display_object_animated_pool[menu->cursor_record].position.y
            = g_display_object_gpu_image_pool[menu->menu_image].position.y + 12 + menu->selected_option * 16;
        sound_play_sfx(SOUND_SFX_CURSOR_MOVE);
    }
}
