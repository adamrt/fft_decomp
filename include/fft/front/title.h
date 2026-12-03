#ifndef TITLE_H
#define TITLE_H

/* OPEN's title screen: its main loop, the title menu and the controllers it pushes (sound type, card warning, new game,
 * birthday); the music test is in music.h. */

#include "psx/types.h"

union controller_record;

/* title screen */
/* Result returned to MAIN by open_title_entrypoint. */
typedef enum title_result {
    TITLE_RESULT_BATTLE = 0,  /* new game, or a loaded save whose next scenario runs first */
    TITLE_RESULT_WORLD = 1,   /* a loaded save routed through WORLD, including a formation return */
    TITLE_RESULT_TUTORIAL = 2 /* the title's Tutorial choice; WORLD opens its tutorial menu */
} title_result_e;

extern title_result_e g_title_result;

/* Run OPEN's title/movie loop and return the next game route; nonzero skips the opening movie. */
title_result_e open_title_entrypoint(s32 skip_movie);

/* Load OPEN and return the title sequence's route to the resident game loop. */
title_result_e overlay_run_title(s32 skip_movie);
void title_init_sequence(s32 skip_movie);
void title_start_sequence(s32 skip_movie);
void title_load_graphics(void);
s32 title_check_card_slots(void);

/* The rows of OPEN's animation catalog (display_object_animated_t.sequence) that the title
 * controllers play. */
typedef enum title_animation {
    TITLE_ANIM_CONFIRM_CURSOR = 2,      /* the birthday confirmation's cursor */
    TITLE_ANIM_MENU_ENTRY_FIRST = 3,    /* the title menu entries, by title_menu_entry_e */
    TITLE_ANIM_SOUND_ENTRY_FIRST = 7,   /* Mono, Stereo and Wide */
    TITLE_ANIM_DATE_CURSOR_DIMMED = 10, /* the date cursor under the confirmation prompt */
    TITLE_ANIM_DATE_CURSOR = 12,
    TITLE_ANIM_CONFIRM_LABEL = 14,
    TITLE_ANIM_LOGO = 17,
    TITLE_ANIM_CARD_WARNING = 18, /* the no-memory-card notice */
    TITLE_ANIM_MENU_CURSOR = 19
} title_animation_e;

/* title menu */
/* title_menu_state_t.cursor: the four title menu entries. */
typedef enum title_menu_entry {
    TITLE_MENU_NEW_GAME = 0,
    TITLE_MENU_CONTINUE = 1,
    TITLE_MENU_TUTORIAL = 2,
    TITLE_MENU_SOUND = 3
} title_menu_entry_e;

/* display_object_animated_t.palette of the selected menu entry. */
enum { TITLE_MENU_ENTRY_HIGHLIGHTED_PALETTE = 9 };

/* title_menu_state_t.state. */
typedef enum title_state {
    TITLE_STATE_MENU = 0,
    TITLE_STATE_SOUND_MENU = 2, /* pushes the sound type menu on the next update */
    TITLE_STATE_DEMO_MOVIE = 3  /* idle timeout: starts the next demo movie once the screen has faded */
} title_state_e;

/* Title-menu controller state (handler 2), pushed into the next controller
 * record by title_push_menu and run by update_title_menu. */
typedef struct title_menu_state {
    /* 0x00 */ s32 render_indices[5]; /* logo, then the four menu items */
    /* 0x14 */ s32 idle_timer;
    /* 0x18 */ s32 cd_end_position;
    /* 0x1c */ s32 cursor; /* title_menu_entry_e */
    /* 0x20 */ s32 state;  /* title_state_e */
    /* 0x24 */ s32 cursor_record;
    /* 0x28 */ s32 _unused_28[2];
    /* 0x30 */ s32 exit_timer;
    /* 0x34 */ s32 exiting;
    /* 0x38 */ u8 _unused_38[0x64 - 0x38];
} title_menu_state_t;

enum { TITLE_SOUND_MENU_ENTRY_COUNT = 3 };

/* Sound-type menu controller state (handler 3). */
typedef struct title_sound_type_menu {
    /* 0x00 */ s32 entry_render_indices[TITLE_SOUND_MENU_ENTRY_COUNT]; /* Mono, Stereo and Wide labels */
    u8 _unused_0c[16];
    /* 0x1c */ s32 sound_mode_selection; /* Signed so decrement can wrap below Mono. */
    /* 0x20 */ s32 step;
} title_sound_type_menu_t;
typedef char title_sound_type_menu_size_must_be_36[sizeof(title_sound_type_menu_t) == 36 ? 1 : -1];

extern s32 g_title_demo_movie_index;

void title_push_menu(s32 cd_end_position);
void title_start_new_game(void);

/* card warning */
/* 32-bit state of the no-memory-card warning controller (title_update_card_warning). */
typedef enum title_card_warning_step {
    TITLE_CARD_WARNING_INPUT = 0,
    TITLE_CARD_WARNING_CANCEL = 1, /* cross: back to the title menu */
    TITLE_CARD_WARNING_CONFIRM = 2 /* circle or start: the new-game prologue */
} title_card_warning_step_e;

/* No-memory-card warning controller state (handler 12). */
typedef struct title_card_warning_state {
    s32 state; /* title_card_warning_step_e */
} title_card_warning_state_t;

void title_update_card_warning(union controller_record* record);

/* new game */
/* new_game_state_t.step. Values 1-3 are never used. */
typedef enum new_game_step {
    NEW_GAME_STEP_PROLOGUE = 0,   /* wait for the fade, then run the prologue to its end */
    NEW_GAME_STEP_NAME_ENTRY = 4, /* build the party and run Ramza's name entry */
    NEW_GAME_STEP_MUSIC_TEST = 5  /* open the music test; nothing in OPEN.BIN stores it */
} new_game_step_e;

/* New-game start controller state (handler 4). */
typedef struct new_game_state {
    /* 0x00 */ u8 _unused_00[0x10];
    /* 0x10 */ s32 step; /* new_game_step_e */
    /* 0x14 */ u8 _unused_14[0x0c];
    /* 0x20 */ s32 _unused_20;
} new_game_state_t;

void title_prepare_party(s32 party_mode, s32 world_load_mode);

/* birthday */
/* Birthday date-selection controller state (handler 5), shared with its redraw routine. */
typedef struct birthday_date_state {
    s32 cursor_record;         /* 0x00: cursor moved between month and day */
    s32 retained_title_record; /* 0x04: title-menu actor index; the date constructor does not set it */
    s32 title_image;           /* 0x08: birthday title image; palette 2 on confirmation, 0 on restore */
    s32 window_image;          /* 0x0c: flags bit 8 blocks input */
    s32 _unused_10[4];
    s32 month;           /* 0x20: 1..12 */
    s32 day;             /* 0x24 */
    s32 selecting_month; /* 0x28: 0 edits the day, 1 edits the month */
} birthday_date_state_t;

/* Final birthday-confirmation controller state (handler 6). */
typedef struct birthday_confirmation_state {
    s32 cursor_record;   /* 0x00 */
    s32 label_record;    /* 0x04 */
    s32 menu_image;      /* 0x08 */
    s32 selected_option; /* 0x0C: 0 confirms, 1 returns to date entry */
    s32 _unused_10[4];
    s32 month; /* 0x20 */
    s32 day;   /* 0x24 */
    u8 _unused_28[0x64 - 0x28];
} birthday_confirmation_state_t;
typedef char birthday_confirmation_state_size_must_be_100[(sizeof(birthday_confirmation_state_t) == 100) ? 1 : -1];

#endif
