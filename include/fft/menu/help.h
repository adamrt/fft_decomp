#ifndef HELP_H
#define HELP_H

/* Help windows: the help text sections, the help cursor's navigation records and grid ids, and the battle and
 * after-battle help menus. */

#include "fft/text/text.h"
#include "psx/types.h"

/* help text */
/* The help text file, which HELPMENU and WORLD's help menu bind section by
 * section while a help window is open. */
typedef enum help_text_section {
    HELP_TEXT_SECTION_UNIT_STATUS = 1,   /* the fields of the unit status panels */
    HELP_TEXT_SECTION_MENU_COMMANDS = 2, /* the rows of each command menu */
    HELP_TEXT_SECTION_TERRAIN = 11,      /* by the cursor tile's surface type */
    HELP_TEXT_SECTION_JOBS = 12,         /* by job id */
    HELP_TEXT_SECTION_ITEMS = 13,        /* by item id */
    HELP_TEXT_SECTION_ABILITIES = 15,    /* by ability id */
    HELP_TEXT_SECTION_LOCATIONS = 16,    /* by world map location */
    HELP_TEXT_SECTION_MAPS = 17,         /* by map_id_e */
    HELP_TEXT_SECTION_SKILLSETS = 19,    /* by skillset id */
    HELP_TEXT_SECTION_STATUSES = 20      /* by status id */
} help_text_section_e;

/* The first text id of the help text sections the code adds an id to. help_navigation_record_t.help_base
 * holds the 16-bit form, in which the skillsets' base reads as -0x6800. */
enum {
    HELP_TEXT_ID_UNIT_STATUS_BASE = HELP_TEXT_SECTION_UNIT_STATUS << TEXT_ID_SECTION_SHIFT,
    HELP_TEXT_ID_MENU_COMMAND_BASE = HELP_TEXT_SECTION_MENU_COMMANDS << TEXT_ID_SECTION_SHIFT,
    HELP_TEXT_ID_TERRAIN_BASE = HELP_TEXT_SECTION_TERRAIN << TEXT_ID_SECTION_SHIFT,
    HELP_TEXT_ID_JOB_BASE = HELP_TEXT_SECTION_JOBS << TEXT_ID_SECTION_SHIFT,
    HELP_TEXT_ID_ITEM_BASE = HELP_TEXT_SECTION_ITEMS << TEXT_ID_SECTION_SHIFT,
    HELP_TEXT_ID_ABILITY_BASE = HELP_TEXT_SECTION_ABILITIES << TEXT_ID_SECTION_SHIFT,
    HELP_TEXT_ID_LOCATION_BASE = HELP_TEXT_SECTION_LOCATIONS << TEXT_ID_SECTION_SHIFT,
    HELP_TEXT_ID_MAP_BASE = HELP_TEXT_SECTION_MAPS << TEXT_ID_SECTION_SHIFT,
    HELP_TEXT_ID_SKILLSET_BASE = HELP_TEXT_SECTION_SKILLSETS << TEXT_ID_SECTION_SHIFT,
    HELP_TEXT_ID_STATUS_BASE = HELP_TEXT_SECTION_STATUSES << TEXT_ID_SECTION_SHIFT
};

/* The unit name's help: the unit box's help cursor shows it on the name, above the job. A
 * mixed list column whose text id is no ability, skillset or item name opens it. */
enum { HELP_TEXT_ID_UNIT_NAME = HELP_TEXT_ID_UNIT_STATUS_BASE + 7 };

/* The dialog type of a help window: a Help box without a tail; the help screens center it. */
enum {
    HELP_DIALOG_TYPE = DIALOG_BOX_TYPE_HELP | DIALOG_OPTIONS_NO_TAIL,
    HELP_DIALOG_TYPE_CENTERED = HELP_DIALOG_TYPE | DIALOG_POSITION_CENTER
};

extern u16* const* g_help_active_text_id_tables;

/* The help text file's section offsets, which text_bind_section_pointers binds while a help window is open. */
extern text_bank_t g_help_text_bank;

/* help cursor */
/* One cursor-navigation node of the help screens, deployment, unit editor and
 * WLDCORE status panel: the value or text id it refers to, its help-text base, the node
 * reached for each d-pad direction (up 0x1000, down 0x4000, right 0x2000,
 * left 0x8000) and the cursor position. */
typedef struct help_navigation_record {
    s16* value;          /* 0x00 */
    s16 help_base;       /* 0x04 */
    u8 destination[4];   /* 0x06: up, down, right, left */
    s16 x;               /* 0x0a */
    s16 y;               /* 0x0c */
    s16 vertical_cursor; /* 0x0e: nonzero: the cursor points down and bobs along y */
} help_navigation_record_t;
typedef char help_navigation_record_size_must_be_16[(sizeof(help_navigation_record_t) == 16) ? 1 : -1];

/* The grid help cursor over a unit's status display. A value above the text
 * ids in the pending description id (g_text_selection_id) selects one; it is latched in
 * g_menu_screen_grid_id / g_unit_list_help_screen_id instead of showing a
 * description. */
typedef enum help_grid_id {
    HELP_GRID_NONE = 0,
    HELP_GRID_BANNER_TOP = 0x20000, /* the status banner is at the top of the screen */
    HELP_GRID_BANNER_BOTTOM = 0x20001,
    HELP_GRID_UNIT_BROWSE = 0x20002,
    HELP_GRID_RECRUIT_PREVIEW = 0x20003 /* WORLD: the cursor skips cell 7 */
} help_grid_id_e;

/* The pending help message, or a help_grid_id_e. */
extern s32 g_help_message_text_id;

/* help menus */
/* Special select_text_table selectors; other values index ordinary help tables. */
typedef enum help_request_kind {
    HELP_REQUEST_NONE = 0,
    HELP_REQUEST_GAME_OPTIONS = 1, /* the help table of the game options' rows */
    HELP_REQUEST_SKILLSET_ROW = 4,
    HELP_REQUEST_ABILITY_ROW = 5,
    HELP_REQUEST_NAVIGATION = 16,
    HELP_REQUEST_ITEM_ROW = 17,
    HELP_REQUEST_STATUS_COLUMNS = 18,
    HELP_REQUEST_MIXED_SECOND_COLUMN = 19,
    HELP_REQUEST_DRAW_OUT_ROW = 23,
    HELP_REQUEST_RESULT_ABILITY = 256
} help_request_kind_e;

/* Set while a help window is open; menu input is suppressed meanwhile. */
extern s32 g_help_open;

/* Opens the help menu on the menu-building thread slot unless input is held off or another screen is busy. */
void help_menu_start_thread(void);
void help_menu_thread(void);

/* HELPMENU's menu/unit-view help loop; WORLD also links this body. Opens a pending
 * request or runs the help cursor over the menu or unit-view navigation table. */
void helpmenu_battle_entrypoint(void);

/* HELPMENU's help loop over REQUIRE; WORLD also links an uncalled copy. */
void helpmenu_after_battle_entrypoint(void);

/* REQUIRE's after-battle help thread. */
void help_menu_after_battle_thread(void);

/* Starts the help text thread for the pending help message: binds the help text and locks the menu input. */
void help_start_text(s32 thread_data);

#endif
