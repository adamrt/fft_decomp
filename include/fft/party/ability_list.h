#ifndef ABILITY_LIST_H
#define ABILITY_LIST_H

/* Ability lists: the scrolling ability list of the battle action menus, and the ability page that the Unit List, the
 * Status screen and Formation show, with its packed entries, list building and row values. */

#include "fft/menu/menu.h"
#include "fft/menu/menu_list.h"
#include "psx/libgpu.h"
#include "psx/types.h"

/* scrolling ability list */
/* The ability list's layout; its menu entry passes it as the context. */
extern menu_scroll_text_layout_t g_ability_list_ability_layout;
extern u16 g_ability_list_ability_display_flags[80];

/* BATTLE and WORLD each build their own body. */
void ability_list_scrolling_thread(void);
void ability_list_draw_text(menu_entry_t* entry, s32* row_offset, u8* buffer);

/* Shared with the per-program event interpreter and dialog thread. */
u8* ability_list_update_page_scroll(menu_entry_t* entry, s32* row_offset, s32* ring_position, s32* cursor, RECT* area);

/* ability page */
/* Packed entries shared by the WORLD, BUNIT, and JOBSTTS ability menus. The
 * low-ten-bit mask is intentionally wider than ABILITY_ID_MASK: bit 9 is
 * unused by supported IDs, while bits 10 and 11 remain outside the ID. */
enum { ABILITY_LIST_ENTRY_ID_MASK = 0x03ff, ABILITY_LIST_ENTRY_DISABLED_SHIFT = 14, ABILITY_LIST_ENTRY_END = -1 };

typedef enum ability_list_entry_flag {
    ABILITY_LIST_ENTRY_LEARNED = 0x1000,
    ABILITY_LIST_ENTRY_HIDE_DETAILS = 0x2000,
    ABILITY_LIST_ENTRY_DISABLED = 0x4000
} ability_list_entry_flag_e;

/* Ability list tab of the WORLD, BUNIT and JOBSTTS ability menus
 * (g_formation_ability_category and g_ability_list_ability_category) and the kind
 * argument of their list builders. */
typedef enum menu_ability_category {
    MENU_ABILITY_CATEGORY_ACTION = 0,
    MENU_ABILITY_CATEGORY_REACTION = 1,
    MENU_ABILITY_CATEGORY_SUPPORT = 2,
    MENU_ABILITY_CATEGORY_MOVEMENT = 3,
    MENU_ABILITY_CATEGORY_ALL = 15 /* the list builders take any other value as all */
} menu_ability_category_e;

/* BUNIT/WORLD ability_list_build modes: every ability of the job, the learned
 * ones, the learn menu's rows, or only a count of the unlearned ones. */
typedef enum ability_list_mode {
    ABILITY_LIST_MODE_VIEW_ALL = 0,
    ABILITY_LIST_MODE_LEARNED_ONLY = 1,
    ABILITY_LIST_MODE_LEARN_MENU = 2,
    ABILITY_LIST_MODE_COUNT_UNLEARNED = 3
} ability_list_mode_e;

extern s16 g_ability_list_ability_category;  /* menu_ability_category_e; BUNIT and JOBSTTS tab selection */
extern s16 g_ability_list_ability_entries[]; /* Packed ability IDs/flags; -1 terminates the list. */

s32 ability_list_update(void);

/* BUNIT and WORLD take ability_list_mode_e. JOBSTTS treats mode as a Boolean:
 * zero lists all abilities; any nonzero value lists only unlearned abilities. */
s32 ability_list_build(
    s16 unit_index, s16 job_id, menu_ability_category_e ability_category, s16* ability_list, s32 mode);

/* row callbacks */
/* Slots of g_menu_row_callbacks that the job ability-page display scripts call. */
typedef enum ability_page_callback {
    ABILITY_PAGE_CALLBACK_JOB_LEVEL = 0,
    ABILITY_PAGE_CALLBACK_TOTAL_JP = 1,
    ABILITY_PAGE_CALLBACK_NEXT_LEVEL_JP = 2,
    ABILITY_PAGE_CALLBACK_CURRENT_JP = 3,
    ABILITY_PAGE_CALLBACK_NON_ACTION_ENABLED = 4,
    ABILITY_PAGE_CALLBACK_JOB_MASTERED = 5,
    ABILITY_PAGE_CALLBACK_LEARNED = 6,
    ABILITY_PAGE_CALLBACK_MP_COST = 7,
    ABILITY_PAGE_CALLBACK_CHARGE_TIME = 8,
    ABILITY_PAGE_CALLBACK_JP_COST = 9,
    ABILITY_PAGE_CALLBACK_MOVEMENT_TAB = 10,
    ABILITY_PAGE_CALLBACK_SUPPORT_TAB = 11,
    ABILITY_PAGE_CALLBACK_REACTION_TAB = 12,
    ABILITY_PAGE_CALLBACK_ACTION_TAB = 13,
    ABILITY_PAGE_CALLBACK_NON_ACTION_DISABLED = 14,
    ABILITY_PAGE_CALLBACK_ACTION_ABILITY = 15
} ability_page_callback_e;

/* Row callbacks of the ability lists: predicates that pick a row's icon or color, and its displayed costs. The
 * lookups cache the listed ability's data for the panel. */
s32 ability_list_is_learned(s32 index); /* 1 unless the entry's disabled bit (0x4000) is set */
s32 ability_list_is_action(s32 unused_row);
s32 ability_list_is_non_action_enabled(s32 index);
s32 ability_list_is_non_action_disabled(s32 index);
s32 ability_list_is_action_tab(s32 unused_row);
s32 ability_list_is_reaction_tab(s32 unused_row);
s32 ability_list_is_support_tab(s32 unused_row);
s32 ability_list_is_movement_tab(s32 unused_row);
s32 ability_list_get_mp_cost(s32 index);
s32 ability_list_get_ct(s32 index);
s32 ability_list_get_jp_cost(s32 index);

#endif
