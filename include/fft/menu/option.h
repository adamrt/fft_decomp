#ifndef OPTION_H
#define OPTION_H

/* The Options screen, in the OPTION overlay and in WORLD's copy: its packet pages, the option values being
 * edited, and the live, default and saved game options. */

#include "fft/gfx/gfx.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_text.h"
#include "fft/menu/menu_window.h"
#include "psx/libgpu.h"
#include "psx/types.h"

/* game options */
/* The live options word is g_game_options. The options screen unpacks its fields in menu order. Toggle
 * settings encode On as 0 and Off as 1. The menu compares each full field with its reference value
 * when choosing between Customize and Initialize. */
enum {
    GAME_OPTIONS_NAVIGATION_MESSAGES_MASK = 0x00018000,
    GAME_OPTIONS_MAX_EQUIP_AT_JOB_CHANGE_MASK = 0x60000000,
    GAME_OPTIONS_NAVIGATION_MESSAGES_OFF_BITS = 0x00008000
};

typedef enum game_option_index {
    GAME_OPTION_CURSOR_MOVEMENT = 0,
    GAME_OPTION_CURSOR_REPEAT_SPEED = 1,
    GAME_OPTION_MULTI_HEIGHT_CURSOR_SPEED = 2,
    GAME_OPTION_FINGER_CURSOR_REPEAT_SPEED = 3,
    GAME_OPTION_MESSAGE_DISPLAY_SPEED = 4,
    GAME_OPTION_NAVIGATION_MESSAGES = 5,
    GAME_OPTION_ABILITY_NAMES = 6,
    GAME_OPTION_EFFECT_MESSAGES = 7,
    GAME_OPTION_DISPLAY_GAINED_EXP_JP = 8,
    GAME_OPTION_TARGET_FLASHING = 9,
    GAME_OPTION_SHOW_UNEQUIPPABLE_ITEMS = 10,
    GAME_OPTION_MAX_EQUIP_AT_JOB_CHANGE = 11,
    GAME_OPTION_SOUND_MODE = 12,
    GAME_OPTION_INITIALIZE = 13 /* menu-only row: Customize or Initialize */
} game_option_index_e;

enum { GAME_OPTION_COUNT = 13, GAME_OPTION_MENU_ROW_COUNT = 14 };

typedef enum game_option_toggle { GAME_OPTION_ON = 0, GAME_OPTION_OFF = 1 } game_option_toggle_e;

typedef enum game_cursor_movement {
    GAME_CURSOR_MOVEMENT_TYPE_A = 0,
    GAME_CURSOR_MOVEMENT_TYPE_B = 1
} game_cursor_movement_e;

typedef enum game_cursor_repeat_speed {
    GAME_CURSOR_REPEAT_SPEED_FAST = 0,
    GAME_CURSOR_REPEAT_SPEED_REGULAR = 1,
    GAME_CURSOR_REPEAT_SPEED_SLOW = 2
} game_cursor_repeat_speed_e;

typedef enum game_multi_height_cursor_speed {
    GAME_MULTI_HEIGHT_CURSOR_SPEED_FAST = 0,
    GAME_MULTI_HEIGHT_CURSOR_SPEED_REGULAR = 1,
    GAME_MULTI_HEIGHT_CURSOR_SPEED_SLOW = 2,
    GAME_MULTI_HEIGHT_CURSOR_SPEED_STOP = 3
} game_multi_height_cursor_speed_e;

typedef enum game_finger_cursor_repeat_speed {
    GAME_FINGER_CURSOR_REPEAT_SPEED_FASTEST = 0,
    GAME_FINGER_CURSOR_REPEAT_SPEED_FASTER = 1,
    GAME_FINGER_CURSOR_REPEAT_SPEED_FAST = 2,
    GAME_FINGER_CURSOR_REPEAT_SPEED_REGULAR = 3,
    GAME_FINGER_CURSOR_REPEAT_SPEED_SLOW = 4,
    GAME_FINGER_CURSOR_REPEAT_SPEED_SLOWER = 5,
    GAME_FINGER_CURSOR_REPEAT_SPEED_SLOWEST = 6,
    GAME_FINGER_CURSOR_REPEAT_SPEED_COUNT = 7
} game_finger_cursor_repeat_speed_e;

typedef enum game_message_display_speed {
    GAME_MESSAGE_DISPLAY_SPEED_FAST = 0,
    GAME_MESSAGE_DISPLAY_SPEED_REGULAR = 1,
    GAME_MESSAGE_DISPLAY_SPEED_SLOW = 2
} game_message_display_speed_e;

typedef struct game_options_fields {
    u32 cursor_movement : 3;
    u32 cursor_repeat_speed : 3;
    u32 multi_height_cursor_speed : 3;
    u32 finger_cursor_repeat_speed : 3;
    u32 message_display_speed : 3;
    u32 navigation_messages : 2;
    u32 ability_names : 2;
    u32 effect_messages : 2;
    u32 sound_mode : 2; /* suzuki_sound_type_e */
    u32 show_unequippable_items : 2;
    u32 display_gained_exp_jp : 2;
    u32 target_flashing : 2;
    u32 max_equip_at_job_change : 2;
    u32 _unused_03_bit7 : 1;
} game_options_fields_t;

/* The reset loads and stores this four-byte record as a scalar; a struct copy
 * moves the defaults load ahead of the input-timing stores. */
typedef union game_options {
    u32 value;
    game_options_fields_t fields;
} game_options_t;
typedef char game_options_size_must_be_4[sizeof(game_options_t) == 4 ? 1 : -1];

extern game_options_t g_game_options;

/* The player's options, saved while a tutorial event forces its own and restored when it ends. BATTLE and WORLD each
 * define it. */
extern game_options_t g_game_options_saved;

/* entry */
/* The argument of option_entrypoint, both the OPTION overlay's and WORLD's: which of the OPTION overlay's screens to
 * run. */
typedef enum option_screen {
    OPTION_SCREEN_GAME_OPTIONS = 0,
    OPTION_SCREEN_AT_LIST = 1,
    OPTION_SCREEN_CRYSTAL_PICKUP = 2 /* crystal and treasure panel */
} option_screen_e;

/* Dispatch Game Options, AT List or crystal pickup; OPTION and WORLD each build their own body. */
void option_entrypoint(s32 menu_type);

/* game options screen */
/* One of the two packet pages of the options screen, alternated each frame. */
typedef struct option_page {
    SPRT setting_panel;                   /* 0x000: lower panel and Current setting heading */
    SPRT setting_value;                   /* 0x014: the selected option value */
    scaled_draw_area_pair_t list_area;    /* 0x028 */
    scaled_draw_area_pair_t setting_area; /* 0x050 */
    DR_MODE text_mode;                    /* 0x078 */
    DR_MODE list_mode;                    /* 0x084 */
    DR_MODE icon_mode;                    /* 0x090 */
    menu_icon_record_t icons;             /* 0x09c */
    SPRT list_text;                       /* 0x118: scrolling list text */
    SPRT arrows[2];                       /* 0x12c: scroll arrows */
    SPRT arrow_marks[2];                  /* 0x154 */
    SPRT thumb;                           /* 0x17c: scroll-bar thumb */
} option_page_t;
typedef char option_page_size_must_be_400[(sizeof(option_page_t) == 400) ? 1 : -1];

extern option_page_t g_option_pages[2];

/* The first value name of each option row in the menu text (g_option_value_text_id_bases); the row's
 * value is added to it. */
typedef enum option_value_text_id {
    OPTION_VALUE_TEXT_ID_CURSOR_MOVEMENT = 0x5020, /* by game_cursor_movement_e */
    OPTION_VALUE_TEXT_ID_SPEED = 0x5024,           /* fast, regular, slow */
    OPTION_VALUE_TEXT_ID_TOGGLE = 0x5027,          /* by game_option_toggle_e */
    OPTION_VALUE_TEXT_ID_INITIALIZE = 0x5029,      /* Customize or Initialize */
    OPTION_VALUE_TEXT_ID_FINGER_CURSOR_REPEAT_SPEED = 0x5070,
    OPTION_VALUE_TEXT_ID_MULTI_HEIGHT_CURSOR_SPEED = 0x5077,
    OPTION_VALUE_TEXT_ID_SOUND_MODE = 0x507b
} option_value_text_id_e;

/* The title of the panel that shows the selected row's value. */
enum { OPTION_TEXT_ID_CURRENT_SETTING = 0x502b };

/* WORLD and OPTION each define one column layout for the game options list. */
extern menu_text_layout_t g_option_entry_table;
extern menu_input_timing_profile_t g_option_input_repeat_timings[];
extern RECT g_option_title_image_rect;
extern RECT g_option_entry_panel_rect;
extern RECT g_option_value_image_rect;
extern s32 g_option_values[GAME_OPTION_MENU_ROW_COUNT]; /* edited values plus the Initialize row */
extern s32 g_option_reference_values[GAME_OPTION_MENU_ROW_COUNT];
extern s32 g_option_value_text_id_bases[GAME_OPTION_MENU_ROW_COUNT];

void option_game_options_thread(void);
void option_choice_thread(void); /* the value picker thread of one game option */

#endif
