/* Move, Act and Wait confirmation and the native menu-request dispatcher.
 * Selection restoration, announcements, auto-battle choices and crystal pickup
 * share the request table and its command-dialog state. */

#include "fft/battle/action.h"
#include "fft/battle/battle_state.h"
#include "fft/battle/camera.h"
#include "fft/battle/command.h"
#include "fft/battle/crystal.h"
#include "fft/battle/result.h"
#include "fft/battle/unit_view.h"
#include "fft/game/ability.h"
#include "fft/game/battle_unit.h"
#include "fft/game/item.h"
#include "fft/game/job.h"
#include "fft/game/skillset.h"
#include "fft/game/status.h"
#include "fft/map/map_unit.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_list.h"
#include "fft/menu/menu_selection.h"
#include "fft/menu/option.h"
#include "fft/party/ability_list.h"
#include "fft/party/unit_panel.h"
#include "fft/script/script.h"
#include "fft/script/script_variable.h"
#include "fft/sys/sound.h"
#include "fft/sys/system.h"
#include "fft/sys/thread.h"
#include "fft/text/message.h"
#include "fft/text/text.h"
#include "fft/world/tutorial.h"
#include "psx/pad.h"
#include "psx/types.h"

extern s16 g_command_wait_row_actions[4];
extern s16 g_command_confirm_stored_unit_row_actions;
extern u8 g_command_restriction_message_ids[];
extern s32 g_menu_active_menu;

/* active menu */
extern s16 g_menu_result;

/* menu result: -4 pending, -1 canceled */
extern s16 g_menu_selected_option;

/* Command selection and remembered results. */
static u16 s_ability_list_anything_ability_id;
extern s16 g_menu_set_auto_battle_row_actions;
extern s32 g_command_resolved_command;
extern s32 g_command_used_skillset_id;
extern s32 g_command_used_item_id;

/* Spell announcements and scenario handoff. */
extern s32 g_announcement_spell_quote_last_ability_id;

/* Handed to the crystal pickup panel thread as its second parameter. Nothing stores to it and the thread
 * does not read the parameter. */
extern s32 g_crystal_pickup_panel_parameter;

/* System-function selections. */
extern s32 g_menu_request_command;
extern s32 g_menu_request_option;
extern u16 g_menu_request_row_actions[];

/* One row of g_request_entries (request_thread,
 * dispatch_request). Provisional. */
typedef struct request_entry {
    s16 menu_id;                /* 0x00; copied to g_command_current_id */
    u16 text_id;                /* 0x02; menu entry text id */
    s16 menu_entry_index;       /* 0x04; g_menu_thread_menu_data index */
    u16 row_action;             /* 0x06; copied to g_menu_request_row_actions */
    u16 thread_count;           /* 0x08; menu entry thread_count */
    u8 _padding_0a[2];          /* aligns thread_entry */
    void (*thread_entry)(void); /* 0x0c; started as thread 8 */
    s16 alternate_id;           /* 0x10; replaces the id when navigation messages are not On */
    u8 _padding_12[2];          /* tail padding to 4-byte alignment */
} request_entry_t;
typedef char request_entry_size_must_be_20[(sizeof(request_entry_t) == 20) ? 1 : -1];

static u8 s_announcement_spell_quote_exception_skillsets[8]
    = { SKILLSET_ID_ATTACK, SKILLSET_ID_DEFEND, SKILLSET_ID_EQUIP_CHANGE, SKILLSET_ID_BLANK_04, SKILLSET_ID_JUMP,
          SKILLSET_ID_ITEM, SKILLSET_ID_THROW, SKILLSET_ID_NONE };
/* System-menu requests: callbacks and their initial message/selection parameters. */
static request_entry_t s_request_entries[51] = {
    { COMMAND_MENU_MESSAGE_YES_NO, 0x8004, COMMAND_MENU_MESSAGE, COMMAND_MENU_MESSAGE_YES_NO, 1, { 0, 0 },
        menu_icon_linked_entry_thread, MENU_PROMPT_MOUNT_CONFIRM, { 0, 0 } }, /* 0 */
    { COMMAND_MENU_MESSAGE, 0x800f, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread,
        MENU_PROMPT_CLOSE, { 0, 0 } }, /* 1 */
    { COMMAND_MENU_TARGET_KIND, 0x5056, COMMAND_MENU_TARGET_KIND, 0xffff, 1, { 0, 0 }, menu_icon_selection_thread, 2,
        { 0, 0 } }, /* 2 */
    { COMMAND_MENU_PANEL_EXECUTE, 0x5058, COMMAND_MENU_PANEL_EXECUTE, 0xffff, 1, { 0, 0 }, menu_icon_selection_thread,
        3, { 0, 0 } }, /* 3 */
    { COMMAND_MENU_NONE, 0x505a, COMMAND_MENU_MESSAGE, 0xffff, 0, { 0, 0 }, command_request_close_thread,
        MENU_PROMPT_CLOSE, { 0, 0 } }, /* 4 */
    { COMMAND_MENU_NONE, 0x505a, COMMAND_MENU_MESSAGE, 0xffff, 0, { 0, 0 }, command_request_close_thread,
        MENU_PROMPT_CLOSE, { 0, 0 } }, /* 5 */
    { COMMAND_MENU_MESSAGE, 0x800b, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread,
        MENU_PROMPT_CLOSE, { 0, 0 } }, /* 6 */
    { COMMAND_MENU_MESSAGE, 0x8003, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread,
        MENU_PROMPT_CLOSE, { 0, 0 } }, /* 7 */
    { COMMAND_MENU_NONE, 0x505a, COMMAND_MENU_MESSAGE, 0xffff, 0, { 0, 0 }, command_request_close_thread,
        MENU_PROMPT_CLOSE, { 0, 0 } }, /* 8 */
    { COMMAND_MENU_EXECUTE, 0x5061, COMMAND_MENU_EXECUTE, 0xffff, 1, { 0, 0 }, menu_icon_selection_thread, 9,
        { 0, 0 } }, /* 9 */
    { COMMAND_MENU_MESSAGE, 0x5062, COMMAND_MENU_ANNOUNCEMENT, 0xffff, 1, { 0, 0 }, menu_icon_timed_thread,
        MENU_PROMPT_ABILITY_ANNOUNCEMENT, { 0, 0 } }, /* 10 */
    { 100, 0x8010, COMMAND_MENU_MESSAGE, COMMAND_MENU_MESSAGE_TARGET_KIND, 1, { 0, 0 }, menu_icon_linked_entry_thread,
        2, { 0, 0 } }, /* 11 */
    { 101, 0x8011, COMMAND_MENU_MESSAGE, COMMAND_MENU_MESSAGE_PANEL_EXECUTE, 1, { 0, 0 }, menu_icon_linked_entry_thread,
        3, { 0, 0 } }, /* 12 */
    { 102, 0x8011, COMMAND_MENU_MESSAGE, COMMAND_MENU_MESSAGE_EXECUTE, 1, { 0, 0 }, menu_icon_linked_entry_thread, 9,
        { 0, 0 } }, /* 13 */
    { COMMAND_MENU_NONE, 0x505a, COMMAND_MENU_MESSAGE, 0xffff, 0, { 0, 0 }, command_request_close_thread,
        MENU_PROMPT_CLOSE, { 0, 0 } }, /* 14 */
    { 99, 0x1004, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread,
        MENU_PROMPT_MOVE_REJECTED_FIRST, { 0, 0 } }, /* 15 */
    { 99, 0x8006, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread, MENU_PROMPT_CLOSE,
        { 0, 0 } }, /* 16 */
    { 99, 0x8007, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread, MENU_PROMPT_CLOSE,
        { 0, 0 } }, /* 17 */
    { 99, 0x8008, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread, MENU_PROMPT_CLOSE,
        { 0, 0 } }, /* 18 */
    { 99, 0x8009, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread, MENU_PROMPT_CLOSE,
        { 0, 0 } }, /* 19 */
    { COMMAND_MENU_MESSAGE, 0x1012, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread,
        MENU_PROMPT_FIGHT_FOR_LIFE_TARGET, { 0, 0 } }, /* 20 */
    { COMMAND_MENU_MESSAGE, 0x1015, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread,
        MENU_PROMPT_PROTECT_ALLIES_TARGET, { 0, 0 } }, /* 21 */
    { 99, 0x1014, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread,
        MENU_PROMPT_FIGHT_FOR_LIFE_TARGET_DENIED, { 0, 0 } }, /* 22 */
    { 99, 0x1016, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread,
        MENU_PROMPT_PROTECT_ALLIES_TARGET_DENIED, { 0, 0 } }, /* 23 */
    { COMMAND_MENU_AUTO_BATTLE_UNIT, 0x506e, COMMAND_MENU_AUTO_BATTLE_UNIT, 0xffff, 1, { 0, 0 },
        menu_icon_selection_thread, MENU_PROMPT_CLOSE, { 0, 0 } }, /* 24 */
    { COMMAND_MENU_AUTO_BATTLE_UNIT, 0x506f, COMMAND_MENU_AUTO_BATTLE_UNIT, 0xffff, 1, { 0, 0 },
        menu_icon_selection_thread, MENU_PROMPT_CLOSE, { 0, 0 } }, /* 25 */
    { 103, 0x800d, COMMAND_MENU_MESSAGE, COMMAND_MENU_MESSAGE_ATTACK_UNIT, 1, { 0, 0 }, menu_icon_linked_entry_thread,
        24, { 0, 0 } }, /* 26 */
    { 104, 0x800e, COMMAND_MENU_MESSAGE, COMMAND_MENU_MESSAGE_DEFEND_UNIT, 1, { 0, 0 }, menu_icon_linked_entry_thread,
        25, { 0, 0 } }, /* 27 */
    { COMMAND_MENU_MESSAGE_YES_NO, 0x802e, COMMAND_MENU_MESSAGE, COMMAND_MENU_MESSAGE_YES_NO, 1, { 0, 0 },
        menu_icon_linked_entry_thread, MENU_PROMPT_CLOSE, { 0, 0 } }, /* 28 */
    { COMMAND_MENU_MESSAGE, 0x0, COMMAND_MENU_EFFECT_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_timed_thread,
        MENU_PROMPT_EFFECT_MESSAGE, { 0, 0 } }, /* 29 */
    { COMMAND_MENU_MESSAGE_YES_NO, 0x1017, COMMAND_MENU_MESSAGE, COMMAND_MENU_MESSAGE_YES_NO, 1, { 0, 0 },
        menu_icon_linked_entry_thread, MENU_PROMPT_CLOSE, { 0, 0 } }, /* 30 */
    { COMMAND_MENU_CRYSTAL_PICKUP, 0x505a, COMMAND_MENU_MESSAGE, 0xffff, 0, { 0, 0 }, command_request_close_thread,
        MENU_PROMPT_CRYSTAL_OR_TREASURE, { 0, 0 } }, /* 31 */
    { 99, 0x1013, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread, MENU_PROMPT_TARGET_NO_UNIT,
        { 0, 0 } }, /* 32 */
    { COMMAND_MENU_MESSAGE_YES_NO, 0x8006, COMMAND_MENU_MESSAGE, COMMAND_MENU_MESSAGE_YES_NO, 1, { 0, 0 },
        menu_icon_linked_entry_thread, MENU_PROMPT_CLOSE, { 0, 0 } }, /* 33 */
    { COMMAND_MENU_MESSAGE, 0x1830, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread,
        MENU_PROMPT_TRAP_RESULT_FIRST, { 0, 0 } }, /* 34 */
    { COMMAND_MENU_MESSAGE, 0x1831, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread, 35,
        { 0, 0 } }, /* 35 */
    { COMMAND_MENU_MESSAGE, 0x1832, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread, 36,
        { 0, 0 } }, /* 36 */
    { COMMAND_MENU_MESSAGE, 0x1833, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread, 37,
        { 0, 0 } }, /* 37 */
    { COMMAND_MENU_MESSAGE, 0x101d, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread,
        MENU_PROMPT_MOVE_FIND_ITEM_SOLD, { 0, 0 } }, /* 38 */
    { COMMAND_MENU_MESSAGE, 0x101c, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread,
        MENU_PROMPT_MOVE_FIND_ITEM, { 0, 0 } }, /* 39 */
    { COMMAND_MENU_MESSAGE, 0x0, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_input_thread,
        MENU_PROMPT_MOVE_CONFIRM_SILENT, { 0, 0 } }, /* 40 */
    { 99, 0x100a, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread, MENU_PROMPT_ACT_NO_TARGET,
        { 0, 0 } }, /* 41 */
    { 106, 0x800c, COMMAND_MENU_MESSAGE, COMMAND_MENU_MESSAGE_EXECUTE, 1, { 0, 0 }, menu_icon_linked_entry_thread, 43,
        { 0, 0 } },                                                                                      /* 42 */
    { 98, 0x5061, COMMAND_MENU_EXECUTE, 0xffff, 1, { 0, 0 }, menu_icon_selection_thread, 43, { 0, 0 } }, /* 43 */
    { COMMAND_MENU_MESSAGE, 0x5089, COMMAND_MENU_ANNOUNCEMENT, 0xffff, 1, { 0, 0 }, menu_icon_timed_thread,
        MENU_PROMPT_MATH_SKILL_ANNOUNCEMENT, { 0, 0 } }, /* 44 */
    { 101, 0x8012, COMMAND_MENU_MESSAGE, COMMAND_MENU_MESSAGE_PANEL_EXECUTE, 1, { 0, 0 }, menu_icon_linked_entry_thread,
        3, { 0, 0 } }, /* 45 */
    { 102, 0x8012, COMMAND_MENU_MESSAGE, COMMAND_MENU_MESSAGE_EXECUTE, 1, { 0, 0 }, menu_icon_linked_entry_thread, 9,
        { 0, 0 } }, /* 46 */
    { 99, 0x100f, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread, MENU_PROMPT_CLOSE,
        { 0, 0 } }, /* 47 */
    { COMMAND_MENU_MESSAGE_YES_NO, 0x8005, COMMAND_MENU_MESSAGE, COMMAND_MENU_MESSAGE_YES_NO, 1, { 0, 0 },
        menu_icon_linked_entry_thread, MENU_PROMPT_CLOSE, { 0, 0 } }, /* 48 */
    { 99, 0x1025, COMMAND_MENU_MESSAGE, 0xffff, 1, { 0, 0 }, menu_icon_linked_entry_thread, MENU_PROMPT_MOVE_NO_RANGE,
        { 0, 0 } }, /* 49 */
    { COMMAND_MENU_MESSAGE, 0x508c, COMMAND_MENU_ANNOUNCEMENT, 0xffff, 1, { 0, 0 }, menu_icon_timed_thread,
        MENU_PROMPT_POST_ACTION_RESULT, { 0, 0 } }, /* 50 */
};

static s32 dispatch_request(s32 command, s32 option, s32 unit_id, s32 parameter, s32 enabled, action_command_t* action);

/* Queue the confirm sound unless a menu restore is replaying selections. */
static void queue_confirm_sound(void) {
    if (g_menu_restore_pending == 0) {
        g_sound_pending_sfx_id = SOUND_SFX_CONFIRM;
    }
}

/* Runs the menu's action handler on a simulated, silent Circle press with
 * option 0 selected, then clears the injected input. */
static void confirm_action_silently(menu_entry_t* menu) {
    g_sound_suppressed = 1;
    g_script_event_input = PSX_PAD_CIRCLE;
    menu_handle_confirm_input(menu, 0);
    g_sound_suppressed = 0;
    g_script_event_input = 0;
}

/* Menu-opening thread 6: the Wait menu. */
void command_wait_thread(void) {
    menu_entry_t* menu = (menu_entry_t*)thread_current_get_parameter_1();

    g_command_wait_row_actions[0] = -2;
    g_command_wait_row_actions[1] = -2;
    confirm_action_silently(menu);
    thread_current_exit();
}

/* Thread entry of menu entry 0x22, which confirms the Move command.
 *
 * A unit with Don't Move gets the invalid sound and the linked-entry icon thread
 * (stored row action -1). In a menu whose move is already used (ids 0x0e, 0x14,
 * 0x21, 0x2f, 0x31 and 0x33) only the invalid sound plays. Otherwise the command
 * is confirmed at once, as a silent Circle press. */
void command_move_thread(void) {
    s16* stored_actions;
    menu_entry_t* entry = (menu_entry_t*)thread_current_get_parameter_1();
    s32 menu;

    stored_actions = &g_command_confirm_stored_unit_row_actions;
    *stored_actions = -2;
    if (unit_panel_get_selected_battle_unit()->status_sets.current[STATUS_BYTE_INDEX(STATUS_ID_DONT_MOVE)]
        & STATUS_BYTE_MASK(STATUS_ID_DONT_MOVE)) {
        *stored_actions = -1;
        sound_queue_invalid();
        menu_icon_linked_entry_thread();
        thread_current_exit();
    }
    menu = g_command_current_id;
    if (menu == COMMAND_MENU_TURN_MOVED || menu == COMMAND_MENU_TURN_MOVED_ACTED
        || menu == COMMAND_MENU_TURN_NO_ACT_MOVED || menu == COMMAND_MENU_RIDER_TURN_MOVED
        || menu == COMMAND_MENU_RIDER_TURN_MOVED_ACTED || menu == COMMAND_MENU_RIDER_TURN_NO_ACT_MOVED) {
        sound_queue_invalid();
        thread_current_exit();
    }
    queue_confirm_sound();
    confirm_action_silently(entry);
    thread_current_exit();
}

/*
 * Check action-menu restrictions and show the applicable warning.
 *
 * Menu groups 0x13/0x14 and 0x30/0x31 use the battle eligibility check.
 * Other menus inspect the unit's current status and last action. The packed
 * options can suppress status warnings, but messages 0x1002/0x1003 always
 * stop the current thread after any warning thread finishes.
 */
void command_check_act_restrictions(void) {
    s32 message = 0;
    battle_unit_t* unit;
    s32 menu;
    s32 result;
    s32 mode;

    unit = unit_panel_get_selected_battle_unit();
    menu = g_command_current_id;
    if (menu == COMMAND_MENU_TURN_ACTED || menu == COMMAND_MENU_TURN_MOVED_ACTED
        || menu == COMMAND_MENU_RIDER_TURN_ACTED || menu == COMMAND_MENU_RIDER_TURN_MOVED_ACTED) {
        result = battle_unit_get_action_restriction(unit);
        if (result == UNIT_ACTION_RESTRICTION_NONE) {
            sound_queue_invalid();
            thread_current_exit();
        }
        if (result == UNIT_ACTION_RESTRICTION_CANNOT_ACT) {
            message = 0x1002;
        }
        if (result == UNIT_ACTION_RESTRICTION_DEEP_WATER) {
            message = 0x1003;
        }
    } else {
        if (unit->status_sets.current[STATUS_BYTE_INDEX(STATUS_ID_CHARGING)] & STATUS_BYTE_MASK(STATUS_ID_CHARGING)) {
            if (g_command_menu_types_by_skillset[unit->action_command.skillset_id] == ACTION_MENU_TYPE_CHARGE) {
                g_text_substitution_values[0] = unit->action_command.skillset_id | TEXT_ID_SKILLSET_NAME_SOURCE_BASE;
            } else {
                g_text_substitution_values[0] = unit->action_command.ability_id + TEXT_ID_ABILITY_NAME_BASE;
            }
            message = 0x8001;
        } else if (unit->status_sets.current[STATUS_BYTE_INDEX(STATUS_ID_PERFORMING)]
            & STATUS_BYTE_MASK(STATUS_ID_PERFORMING)) {
            message = 0x8002;
        }
    }
    /* Messages 0x10xx always show; 0x80xx are navigation messages that the option turns off.
     * The test compares the message's high byte with the option bits themselves, which works
     * because GAME_OPTIONS_NAVIGATION_MESSAGES_OFF_BITS is also 0x8000. */
    if (message != 0) {
        mode = g_game_options.value & GAME_OPTIONS_NAVIGATION_MESSAGES_MASK;
        if (mode == GAME_OPTIONS_NAVIGATION_MESSAGES_OFF_BITS && (message & 0xff00) == mode) {
            queue_confirm_sound();
        } else if (g_menu_restore_pending == 0) {
            sound_queue_invalid();
            g_menu_thread_menu_data[COMMAND_MENU_ACTION_RESTRICTION_MESSAGE].text_id = message;
            thread_start(g_thread_current_id - 1, menu_icon_linked_entry_thread);
            thread_set_parameters(
                g_thread_current_id - 1, (s32)&g_menu_thread_menu_data[COMMAND_MENU_ACTION_RESTRICTION_MESSAGE], 0, 0);
            thread_wait_inactive(g_thread_current_id - 1);
        }
        if (message == 0x1002 || message == 0x1003) {
            thread_current_exit();
        }
    } else {
        queue_confirm_sound();
    }
}

/* Check a chosen action-menu row before it opens. With check_unit, deep water, Frog or the menu's
 * own restriction shows its message, plays the invalid sound and ends the thread; a Math Skill
 * row shows navigation message 0x8009 - value. A row with no message and a negative action mode is
 * confirmed at once without sound. */
void command_check_row_restrictions(s32 menu, s32 value, s32 check_unit) {
    s32 mode;
    s32 message;
    menu_entry_t* parameter;
    battle_unit_t* unit;

    g_menu_active_menu = menu;
    parameter = (menu_entry_t*)thread_current_get_parameter_1();
    mode = 0;
    message = 0;
    unit = unit_panel_get_selected_battle_unit();
    if (check_unit != 0) {
        if (battle_unit_get_action_restriction(unit) == UNIT_ACTION_RESTRICTION_DEEP_WATER) {
            message = 0x1003;
            mode = 2;
        } else if (unit->status_sets.current[STATUS_BYTE_INDEX(STATUS_ID_FROG)] & STATUS_BYTE_MASK(STATUS_ID_FROG)) {
            message = 0x1007;
            mode = 2;
        } else {
            mode = 2;
            message = g_command_restriction_message_ids[menu] + 0x1000;
        }
    }
    if (message == 0 && menu == ACTION_MENU_TYPE_MATH_SKILL) {
        message = 0x8009 - value;
        mode = 1;
    }
    if (mode != 0) {
        if (g_game_options.fields.navigation_messages != GAME_OPTION_OFF || (message & 0xff00) != 0x8000) {
            g_menu_thread_menu_data[COMMAND_MENU_ACTION_RESTRICTION_MESSAGE].text_id = message;
            thread_start(g_thread_current_id - 1, menu_icon_linked_entry_thread);
            thread_set_parameters(
                g_thread_current_id - 1, (s32)&g_menu_thread_menu_data[COMMAND_MENU_ACTION_RESTRICTION_MESSAGE], 0, 0);
        }
        if (mode == 2) {
            sound_queue_invalid();
            if (g_game_options.fields.navigation_messages == GAME_OPTION_ON) {
                thread_wait_inactive(g_thread_current_id - 1);
            }
            thread_current_exit();
        }
    } else {
        mode = g_command_action_type_modes
                   [g_menu_skillset_types[g_menu_thread_menu_data[COMMAND_MENU_SKILLSET_LIST].selected_index]]
                       .row_action;
        if (mode < 0) {
            g_command_action_slot_row_actions[0] = mode;
            confirm_action_silently(parameter);
            thread_current_exit();
        }
    }
    g_menu_restore_depth = 2;
}

/* Thread body: validates the skill chosen in menu entry 3
 * for the current menu (MP cost, blocking status, per-menu restrictions) and, when it is not usable, shows the matching
 * message before ending the thread. */
void command_validate_ability_thread(void) {
    s32 skill = g_menu_thread_menu_data[COMMAND_MENU_ABILITY_LIST].selected_index;
    menu_entry_t* parameter = (menu_entry_t*)thread_current_get_parameter_1();
    s32 ct;
    s32 entry;
    s32 mp_cost;
    s32 message;
    s32 blocked;
    battle_unit_t* unit;
    menu_ability_list_t* skill_tables = &g_event_work->ability_list;

    ct = skill_tables->skill_ct[skill];
    entry = g_ability_list_ability_layout.columns.text_colors[0][skill];
    mp_cost = skill_tables->mp_costs[skill];
    if (ct == 0xFF) {
        ct = 0;
    }
    message = 0;
    blocked = skill_tables->flags[skill] & MENU_ABILITY_FLAG_AFFECTED_BY_SILENCE;
    unit = unit_panel_get_selected_battle_unit();
    if (g_menu_active_menu == ACTION_MENU_TYPE_DEFAULT && unit->mp - mp_cost < 0) {
        message = 0x800A;
        if (ct == 0) {
            message = 0x1008;
        }
    }
    g_command_selected_skill_ct = ct;
    if ((g_menu_active_menu == ACTION_MENU_TYPE_MONSTER || g_menu_active_menu == ACTION_MENU_TYPE_DEFAULT)
        && blocked != 0
        && (unit->status_sets.current[STATUS_BYTE_INDEX(STATUS_ID_SILENCE)] & STATUS_BYTE_MASK(STATUS_ID_SILENCE))) {
        message = 0x8013;
        if (ct == 0) {
            message = 0x1009;
        }
    }
    if (g_menu_active_menu == ACTION_MENU_TYPE_ITEM_INVENTORY && entry != 0) {
        message = 0x100B;
    }
    if (g_menu_active_menu == ACTION_MENU_TYPE_WEAPON_INVENTORY && entry != 0) {
        message = 0x100C;
    }
    if (g_menu_active_menu == ACTION_MENU_TYPE_KATANA_INVENTORY && entry != 0) {
        message = 0x100D;
    }
    g_menu_result = -4;
    if (message != 0) {
        if (g_game_options.fields.navigation_messages == GAME_OPTION_OFF) {
            queue_confirm_sound();
        } else {
            g_menu_modal_open = 1;
            g_menu_selected_option = 0;
            g_menu_thread_menu_data[COMMAND_MENU_ACTION_RESTRICTION_MESSAGE].text_id = message;
            thread_start(g_thread_current_id - 1, menu_icon_linked_entry_thread);
            thread_set_parameters(
                g_thread_current_id - 1, (s32)&g_menu_thread_menu_data[COMMAND_MENU_ACTION_RESTRICTION_MESSAGE], 0, 0);
            sound_queue_invalid();
            thread_wait_inactive(g_thread_current_id - 1);
            g_menu_modal_open = 0;
        }
        if ((message != 0x800A && message != 0x8013) || g_menu_selected_option == -1) {
            g_menu_result = -1;
        }
    } else {
        queue_confirm_sound();
    }
    confirm_action_silently(parameter);
    thread_current_exit();
}

/* 1 when the skillset is in s_announcement_spell_quote_exception_skillsets (ended by SKILLSET_ID_NONE).
 * announcement_select shows no spell quote and no ability name for such skillsets,
 * except Item and Throw, whose names still show. */
static s32 check_quote_exception(s32 skillset_id) {
    s32 i;
    s32 found = 0;

    for (i = 0; s_announcement_spell_quote_exception_skillsets[i] != SKILLSET_ID_NONE; i++) {
        if (s_announcement_spell_quote_exception_skillsets[i] == skillset_id) {
            found = 1;
            break;
        }
    }
    return found;
}

/*
 * Resolve the pending action-menu command, option, and item selection.
 *
 * Remaps menu-specific values through the current menu's command map, publishes the
 * resolved selection, and returns command | option << 8 | item << 16.
 */
s32 command_resolve_selection(void) {
    s32 command = (u8)g_command_pending_selection[0];
    s32 option = (u8)g_command_pending_selection[1];
    u32 item = (u16)g_command_pending_selection[2];
    s32 index;
    s32 i;
    s32 menu;

    g_command_selected_command.kind = command;
    index = option;
    /* The mask test skips both unresolved commands, TURN_COMMAND_UNRESOLVED_FE and _FF. */
    if (command != TURN_COMMAND_REFRESH_CONTROL && (command & 0xfe) != 0xfe) {
        menu = g_command_current_id;
        for (i = 0; i < 31; i++) {
            if (menu == g_command_maps[i].menu_id) {
                if (command != TURN_COMMAND_UNRESOLVED_FF) {
                    if (menu == COMMAND_MENU_CRYSTAL_PICKUP) {
                        command = g_crystal_pickup_action;
                        g_command_selected_command.data.action.item_id = g_crystal_pickup_item;
                        option = MENU_SELECTION_NONE;
                    } else if (menu == COMMAND_MENU_MESSAGE_YES_NO || menu >= 0x64) {
                        /* Pointer sums: indexing map[option + 1] changes the address arithmetic. */
                        command = *(g_command_maps[i].map + option + 1);
                        option = MENU_SELECTION_NONE;
                    } else {
                        command = *(g_command_maps[i].map + command + 1);
                    }
                } else {
                    command = g_command_maps[i].map[0];
                }
                break;
            }
        }
        if (i == 31) {
            command = TURN_COMMAND_NO_MENU_RECORD;
        }
        if (i < 16) {
            g_command_resolved_command = command;
        } else if (command == 5 || command == 6) {
            g_command_selected_command.data.action.targeting_type = command;
        }
        if (command == TURN_COMMAND_ACT) {
            g_menu_restore_pending = 1;
        }
        /* The auto-battle menu's choice, resolved to its TURN_COMMAND_AUTOBATTLE_* command. */
        if (command == 12) {
            if (option < 3) {
                /* Two partial sums: a single expression orders the additions differently. */
                s32 option_offset = (option - 1) * 2;
                s32 adjusted_item = item + 12;

                command = option_offset + adjusted_item;
            } else {
                command = option + 13;
            }
            option = MENU_SELECTION_NONE;
            item = MENU_SELECTION_NONE;
            g_command_resolved_command = command;
        }
        g_command_selected_command.kind = command;
        if ((option & 0xfe) != 0xfe) {
            option = g_command_skillsets[index];
            if (option == SKILLSET_ID_ATTACK || option == SKILLSET_ID_DEFEND || option == SKILLSET_ID_EQUIP_CHANGE
                || option == SKILLSET_ID_BLANK_04 || option == SKILLSET_ID_ELEMENTAL || option == SKILLSET_ID_JUMP) {
                g_command_selected_command.data.action.ability_id = 0;
                item = MENU_SELECTION_NONE;
            } else if (option == ACTION_MENU_PSEUDO_SKILLSET_ANYTHING && g_command_skillset_build_result == 0) {
                item = s_ability_list_anything_ability_id;
            } else {
                item = g_event_work->ability_list.ids[item] & 0x1FF;
            }
            g_command_selected_command.data.action.skillset_id = option;
            g_command_used_skillset_id = option;
            if (item != MENU_SELECTION_NONE) {
                if (option == SKILLSET_ID_ITEM || option == SKILLSET_ID_DRAW_OUT || option == SKILLSET_ID_THROW) {
                    g_command_selected_command.data.action.item_id = item;
                } else {
                    g_command_selected_command.data.action.ability_id = item;
                }
                g_command_used_item_id = item;
            }
        }
    }
    return command | ((option & 0xFF) << 8) | (item << 16);
}

/* Wait for menu/event threads, then start the selected system-function entry. */
static void request_thread(void) {
    s32 id;
    s32 menu_id;
    request_entry_t* entry;

    g_menu_request_busy = 1;
    text_init_section_pointers();
    id = g_thread_contexts[g_thread_current_id].function_parameter_1;
    if (g_game_options.fields.navigation_messages != GAME_OPTION_ON) {
        id = s_request_entries[id].alternate_id;
    }
    thread_wait_inactive(THREAD_SLOT_MENU);
    if (g_menu_input_mode == MENU_INPUT_PLAYER) {
        while (thread_is_running_asm(THREAD_SLOT_EVENT)) {
            if (g_thread_contexts[THREAD_SLOT_EVENT].task_id == THREAD_TASK_EXECUTE_EVENT) {
                thread_current_exit();
            }
            thread_yield();
        }
    }
    camera_wait_idle();
    entry = &s_request_entries[id];
    menu_id = entry->menu_id;
    g_menu_thread_menu_data[entry->menu_entry_index].text_id = entry->text_id;
    g_menu_request_row_actions[0] = entry->row_action;
    g_command_current_id = menu_id;
    g_menu_thread_menu_data[entry->menu_entry_index].thread_count = entry->thread_count;
    if (id == MENU_PROMPT_CRYSTAL_OR_TREASURE) {
        thread_start(THREAD_SLOT_MENU, crystal_pickup_panel_thread);
        thread_set_parameters(THREAD_SLOT_MENU, 0, g_crystal_pickup_panel_parameter, 0);
        thread_current_exit();
    }
    if (id != MENU_PROMPT_CLOSE) {
        tutorial_pulse_wait_value(id);
    }
    thread_start(THREAD_SLOT_MENU, entry->thread_entry);
    thread_set_four_parameters(THREAD_SLOT_MENU, (s32)&g_menu_thread_menu_data[entry->menu_entry_index], 0, 0, 0);
    g_menu_request_busy = 0;
    thread_current_exit();
}

/* Clear menu selections and start the system-function worker. */
static void start_request_thread(s32 system_function) {
    menu_clear_entry_selections();
    thread_start(THREAD_SLOT_SYSTEM_FUNCTION, request_thread);
    thread_set_parameters(THREAD_SLOT_SYSTEM_FUNCTION, system_function, 0, 0);
}

/* Confirm the current menu action, recording the auto-battle mode it selects. */
void auto_battle_confirm_thread(void) {
    battle_unit_t* attacker;
    s32 row;
    menu_entry_t* parameter = (menu_entry_t*)thread_current_get_parameter_1();

    attacker = unit_panel_get_selected_battle_unit();
    row = g_menu_thread_menu_data[COMMAND_MENU_AUTO_BATTLE].selected_index;
    if (row == 3) {
        attacker->auto_battle_setting = AI_AUTOBATTLE_FADING_LIFE;
    } else if (row == 4) {
        attacker->auto_battle_setting = AI_AUTOBATTLE_RETREAT;
    }
    g_menu_set_auto_battle_row_actions = -3;
    confirm_action_silently(parameter);
    thread_current_exit();
}

/* Store a unit's auto-battle target together with the resolved menu command as
 * its auto-battle setting. */
void auto_battle_store_target(s32 target_id, s32 battle_unit_id) {
    battle_unit_t* battle_unit = battle_unit_get(battle_unit_id);

    battle_unit->auto_battle_target = target_id;
    battle_unit->auto_battle_setting = g_command_resolved_command;
}

/* Choose how an ability is announced: with the caster's spell quote, or with its name.
 *
 * A spell quote (SPELL_QUOTE) needs a skillset outside the exception list and not one the
 * unit's spell_quote_skillsets flags suppress, an ability other than the last one quoted
 * (g_announcement_spell_quote_last_ability_id) that is no item and has the spell-quote flag, a unit
 * that is not a Calculator or Mime and neither Transparent nor a Frog, ability names on, and a
 * 4 in 16 roll of the event RNG. Otherwise ABILITY_ANNOUNCEMENT runs: enabled when the
 * ability's type flags ask for its name (names on) or it is an Item or Throw, else with enabled
 * cleared. */
void announcement_select(action_command_t* action, s32 unit_id, s32 enabled) {
    const ability_data_t* ability;
    ability_secondary_pointer_t secondary;
    battle_unit_t* unit;
    s32 known;

    ability_get_records(action->ability_id & ABILITY_ID_MASK, &ability, &secondary);
    unit = battle_unit_get(unit_id);
    if (action->skillset_id != 0) {
        known = check_quote_exception(action->skillset_id);
    } else {
        known = 1;
    }
    if (action->skillset_id == unit->primary_skillset
        && (unit->position.spell_quote_skillsets & UNIT_SPELL_QUOTE_SUPPRESS_PRIMARY)) {
        known = 1;
    }
    if (action->skillset_id == unit->secondary_skillset
        && (unit->position.spell_quote_skillsets & UNIT_SPELL_QUOTE_SUPPRESS_SECONDARY)) {
        known = 1;
    }
    if (known == 0 && g_announcement_spell_quote_last_ability_id != (action->ability_id & ABILITY_ID_MASK)
        && unit->job_id != JOB_ID_CALCULATOR && unit->job_id != JOB_ID_MIME
        && action->ability_id < ABILITY_ID_ITEM_FIRST
        && (secondary.range->flags_3 & ABILITY_SECONDARY_FLAG_3_SPELL_QUOTE)
        && !(unit->status_sets.current[STATUS_BYTE_INDEX(STATUS_ID_TRANSPARENT)]
            & (STATUS_BYTE_MASK(STATUS_ID_TRANSPARENT) | STATUS_BYTE_MASK(STATUS_ID_FROG)))
        && g_game_options.fields.ability_names == GAME_OPTION_ON
        && (script_variable_get(SCRIPT_VAR_RANDOM_VALUE) & 0xF) < 4) {
        g_announcement_spell_quote_last_ability_id = action->ability_id & ABILITY_ID_MASK;
        dispatch_request(MENU_REQUEST_SPELL_QUOTE, 0, unit_id, 0, enabled, action);
        return;
    }
    if (action->skillset_id != 0) {
        known = check_quote_exception(action->skillset_id);
    } else {
        known = 0;
    }
    if ((known == 0 && (ability->type_flags & ABILITY_TYPE_FLAG_SHOW_NAME)
            && g_game_options.fields.ability_names == GAME_OPTION_ON)
        || action->skillset_id == SKILLSET_ID_ITEM || action->skillset_id == SKILLSET_ID_THROW) {
        dispatch_request(MENU_REQUEST_ABILITY_ANNOUNCEMENT, 0, unit_id, 0, enabled, action);
    } else {
        dispatch_request(MENU_REQUEST_ABILITY_ANNOUNCEMENT, 0, unit_id, 0, 0, action);
    }
}

/* Run a system function (menu_request_e) for unit_id, looking up
 * the unit's command action first except for SCENARIO_CHECK and CLOSE.
 *
 * SPELL_QUOTE goes to announcement_select, a void routine whose
 * leftover v0 is returned. ABILITY_ANNOUNCEMENT drops option, parameter and
 * enabled. Everything else returns dispatch_request's result;
 * for SCENARIO_CHECK and CLOSE the action pointer passed on is unset. */
s32 command_dispatch_request(s32 type, s32 option, s32 unit_id, s32 parameter, s32 enabled) {
    action_command_t* action;

    if (type != MENU_REQUEST_SCENARIO_CHECK && type != MENU_REQUEST_CLOSE) {
        action = map_unit_get_action_command_by_battle_unit_id(unit_id);
        if (type == MENU_REQUEST_SPELL_QUOTE) {
            /* The target returns the void callee's leftover $v0. */
            return ((s32 (*)(action_command_t*, s32, s32))announcement_select)(action, unit_id, enabled);
        }
        if (type == MENU_REQUEST_ABILITY_ANNOUNCEMENT) {
            return dispatch_request(MENU_REQUEST_ABILITY_ANNOUNCEMENT, 0, unit_id, 0, 0, action);
        }
    }
    return dispatch_request(type, option, unit_id, parameter, enabled, action);
}

/* Run crystal_pickup_build_result for the unit on the main stack,
 * keep its record in g_crystal_pickup_context and return the treasure item for
 * CRYSTAL_PICKUP_TREASURE, otherwise -1. */
s32 crystal_pickup_resolve(s32 battle_unit_id) {
    battle_unit_t* battle_unit = battle_unit_get(battle_unit_id);
    crystal_pickup_result_t* result;

    g_thread_call_target = (void (*)(void))crystal_pickup_build_result;
    result = (crystal_pickup_result_t*)thread_call_on_main_stack(battle_unit);
    g_crystal_pickup_context = result;
    if (result->result == CRYSTAL_PICKUP_NONE || result->result == CRYSTAL_PICKUP_NOTHING) {
        system_report(0x11, 7);
    }
    /* Reload the published context after the call; reusing result changes the frame and registers. */
    if (g_crystal_pickup_context->result != CRYSTAL_PICKUP_TREASURE) {
        return -1;
    }
    return g_crystal_pickup_context->treasure_item;
}

/* Dispatch a battle menu system command (menu_request_e) for unit_id. The scenario
 * check may start an event (game over, a scenario condition's event, battle start, battle won);
 * with MENU_SCENARIO_CHECK_TEST it only records the event to run next (g_script_next_event_id). Each other
 * command starts one system function thread, a message or menu, after setting its text values.
 * Returns a MENU_SYSTEM_DISPATCH_* result and remembers the command and option. */
static s32 dispatch_request(
    s32 command, s32 option, s32 unit_id, s32 parameter, s32 enabled, action_command_t* action) {
    battle_unit_t* unit;
    s32 value;
    s32 count;
    s32 i;
    const item_data_t* item;
    request_entry_t* entry;
    s32 flags;
    u8 item_id;

    g_menu_thread_menu_data = g_command_idle_action_entries;
    g_command_current_id = COMMAND_MENU_NONE;
    g_menu_restore_pending = 0;
    unit = battle_unit_get(unit_id);
    if (command == MENU_REQUEST_SCENARIO_CHECK) {
        value = script_variable_get(SCRIPT_VAR_CURRENT_EVENT);
        if (value >= EVENT_ID_TUTORIAL_FIRST && value <= EVENT_ID_TUTORIAL_LAST) {
            if (option != MENU_SCENARIO_CHECK_TEST) {
                start_request_thread(MENU_PROMPT_CLOSE);
            }
            return MENU_REQUEST_RESULT_DONE;
        } else if (g_menu_input_mode != MENU_INPUT_PLAYER) {
            if (option != MENU_SCENARIO_CHECK_TEST) {
                start_request_thread(MENU_PROMPT_CLOSE);
            }
            return MENU_REQUEST_RESULT_DONE;
        } else if (option != MENU_SCENARIO_CHECK_SKIP) {
            if (thread_is_running_asm(THREAD_SLOT_EVENT)) {
                system_report(7, 3);
                if (option != MENU_SCENARIO_CHECK_TEST) {
                    start_request_thread(MENU_PROMPT_CLOSE);
                }
                return MENU_REQUEST_RESULT_DONE;
            } else {
                count = 0;
                g_scenario_condition_battle_unit_id = unit_id;
                for (i = 0; i < 3; i++) {
                    if (battle_unit_find_id_by_character_identity(i + 1) == UNIT_CHARACTER_SLOT_UNAVAILABLE) {
                        count++;
                    }
                }
                if ((battle_check_outcome() < 0 || count != 0)
                    && script_variable_get(SCRIPT_VAR_BATTLE_NOT_STARTED) == 0) {
                    if (option != MENU_SCENARIO_CHECK_TEST) {
                        script_variable_set(SCRIPT_VAR_CURRENT_EVENT, EVENT_ID_GAME_OVER);
                        unit_view_request_mode(UNIT_VIEW_MODE_NONE, UNIT_VIEW_UNIT_NONE, UNIT_VIEW_UNIT_NONE);
                        g_menu_overlay_state = 1;
                        g_scenario_event_active = 1;
                        script_start_current_event_thread();
                    } else {
                        g_script_next_event_id = EVENT_ID_GAME_OVER;
                    }
                    return MENU_REQUEST_RESULT_EVENT;
                }
                if (g_scenario_event_active != 0) {
                    if (scenario_run_conditions() != 0) {
                        if (option != MENU_SCENARIO_CHECK_TEST) {
                            unit_view_request_mode(UNIT_VIEW_MODE_NONE, UNIT_VIEW_UNIT_NONE, UNIT_VIEW_UNIT_NONE);
                            g_menu_overlay_state = 1;
                            script_start_current_event_thread();
                        } else {
                            g_script_next_event_id = script_variable_get(SCRIPT_VAR_CURRENT_EVENT);
                            script_variable_set(SCRIPT_VAR_CURRENT_EVENT, value);
                        }
                        return MENU_REQUEST_RESULT_EVENT;
                    }
                    if (option != MENU_SCENARIO_CHECK_TEST) {
                        start_request_thread(MENU_PROMPT_CLOSE);
                    }
                    return MENU_REQUEST_RESULT_DONE;
                } else if (script_variable_get(SCRIPT_VAR_BATTLE_NOT_STARTED) != 0) {
                    if (option != MENU_SCENARIO_CHECK_TEST) {
                        unit_view_request_mode(UNIT_VIEW_MODE_NONE, UNIT_VIEW_UNIT_NONE, UNIT_VIEW_UNIT_NONE);
                        g_menu_overlay_state = 1;
                        if (script_variable_get(SCRIPT_VAR_WORLD_DEBUG_BATTLE_STYLE) != 0) {
                            script_variable_set(SCRIPT_VAR_CURRENT_EVENT, EVENT_ID_DEBUG_BATTLE_START);
                        } else {
                            script_variable_set(SCRIPT_VAR_CURRENT_EVENT, EVENT_ID_BATTLE_START);
                        }
                        script_start_current_event_thread();
                    } else {
                        g_script_next_event_id = EVENT_ID_BATTLE_START;
                    }
                    return MENU_REQUEST_RESULT_EVENT;
                } else if (battle_check_outcome() == 0) {
                    if (option != MENU_SCENARIO_CHECK_TEST) {
                        unit_view_request_mode(UNIT_VIEW_MODE_NONE, UNIT_VIEW_UNIT_NONE, UNIT_VIEW_UNIT_NONE);
                        g_menu_overlay_state = 1;
                        script_variable_set(SCRIPT_VAR_CURRENT_EVENT, EVENT_ID_BATTLE_WON);
                        g_scenario_event_active = 1;
                        script_start_current_event_thread();
                    } else {
                        g_script_next_event_id = EVENT_ID_BATTLE_WON;
                    }
                    return MENU_REQUEST_RESULT_EVENT;
                } else {
                    if (option != MENU_SCENARIO_CHECK_TEST) {
                        start_request_thread(MENU_PROMPT_CLOSE);
                    }
                    return MENU_REQUEST_RESULT_DONE;
                }
            }
        }
        start_request_thread(MENU_PROMPT_CLOSE);
        return MENU_REQUEST_RESULT_DONE;
    }
    if (enabled == 0) {
        start_request_thread(MENU_PROMPT_CLOSE);
        return MENU_REQUEST_RESULT_DONE;
    }
    if (command == MENU_REQUEST_TARGETING_PROMPT) {
        value = MENU_PROMPT_CLOSE;
        if (g_command_resolved_command == TURN_COMMAND_MOVE || g_command_resolved_command == TURN_COMMAND_MOVE_SELF) {
            value = MENU_PROMPT_MOVE_TARGET;
            if (option == MENU_TARGETING_PROMPT_NO_MOVE_RANGE) {
                value = MENU_PROMPT_MOVE_NO_RANGE;
            }
        } else if (g_command_resolved_command == TURN_COMMAND_ACT) {
            g_menu_restore_pending = 1;
            value = MENU_PROMPT_ACT_TARGET;
            if (option == MENU_TARGETING_PROMPT_NO_TARGET) {
                value = MENU_PROMPT_ACT_NO_TARGET;
            }
        } else if (g_command_resolved_command == TURN_COMMAND_AUTOBATTLE_FIGHT_FOR_LIFE_SELECT) {
            value = MENU_PROMPT_FIGHT_FOR_LIFE_TARGET;
        } else if (g_command_resolved_command == TURN_COMMAND_AUTOBATTLE_PROTECT_ALLIES_SELECT) {
            value = MENU_PROMPT_PROTECT_ALLIES_TARGET;
        } else if (g_command_used_skillset_id == SKILLSET_ID_DEFEND) {
            value = MENU_PROMPT_DEFEND_CONFIRM;
        }
        start_request_thread(value);
    } else if (command == MENU_REQUEST_MOVE_FEEDBACK) {
        sound_queue_confirm();
        if (option == MENU_MOVE_FEEDBACK_CLOSE) {
            start_request_thread(MENU_PROMPT_CLOSE);
        } else if (option == MENU_MOVE_FEEDBACK_MOUNT) {
            start_request_thread(MENU_PROMPT_MOUNT_CONFIRM);
        } else if (option == MENU_MOVE_FEEDBACK_CRYSTAL) {
            start_request_thread(MENU_PROMPT_CRYSTAL_CONFIRM);
        } else {
            /* The rejections from row 15 on: option 2 (MENU_MOVE_FEEDBACK_ILLEGAL_MOVE) shows
             * MENU_PROMPT_MOVE_REJECTED_FIRST. */
            sound_queue_invalid();
            start_request_thread(option + 13);
        }
    } else if (command == MENU_REQUEST_WAIT_MENU) {
        if (g_menu_request_command == MENU_REQUEST_MOVE_FEEDBACK && g_menu_request_option == MENU_MOVE_FEEDBACK_MOUNT) {
            start_request_thread(MENU_PROMPT_CLOSE);
        } else {
            start_request_thread(MENU_PROMPT_WAIT_MENU);
        }
    } else if (command == MENU_REQUEST_ACTION_CONFIRM) {
        if (option == 5) {
            value = MENU_PROMPT_ILLEGAL_RANGE;
        } else if (option == 1) {
            value = 0xB;
        } else if (option == 2 || option == 4) {
            if (g_command_used_item_id == MENU_SELECTION_NONE || g_command_selected_skill_ct == 0) {
                value = 0x2D;
            } else {
                value = 0xC;
            }
        } else if (g_command_used_item_id != MENU_SELECTION_NONE || g_command_selected_skill_ct == 0) {
            value = 0x2E;
        } else {
            value = 0xD;
        }
        g_menu_restore_pending = 1;
        start_request_thread(value);
    } else if (command == MENU_REQUEST_SPELL_QUOTE) {
        g_announcement_spell_quote_last_ability_id = action->ability_id & ABILITY_ID_MASK;
        thread_start(THREAD_SLOT_SYSTEM_FUNCTION, announcement_spell_quote_thread);
        thread_set_parameters(THREAD_SLOT_SYSTEM_FUNCTION, unit_id, g_announcement_spell_quote_last_ability_id, 0);
    } else if (command == MENU_REQUEST_ABILITY_ANNOUNCEMENT) {
        message_set_duration(60);
        if (g_command_menu_types_by_skillset[unit->action_command.skillset_id] == ACTION_MENU_TYPE_MATH_SKILL) {
            g_text_substitution_values[1] = unit->action_command.calculator_multiplier + TEXT_ID_ABILITY_NAME_BASE;
            g_text_substitution_values[0] = unit->action_command.calculator_type + TEXT_ID_ABILITY_NAME_BASE;
            g_text_substitution_values[2] = unit->action_command.ability_id + TEXT_ID_ABILITY_NAME_BASE;
            start_request_thread(MENU_PROMPT_MATH_SKILL_ANNOUNCEMENT);
        } else {
            if (action->skillset_id == SKILLSET_ID_ITEM || action->skillset_id == SKILLSET_ID_THROW) {
                item_id = action->item_id;
                g_text_substitution_values[0] = item_id + TEXT_ID_ITEM_NAME_BASE;
            } else {
                value = action->ability_id & ABILITY_ID_MASK;
                /* Summon and Draw Out announce the names of their own section, from Moogle on. */
                if (value >= ABILITY_ID_SUMMON_MAGIC_MOOGLE && value <= ABILITY_ID_DRAW_OUT_CHIRIJIRADEN) {
                    g_text_substitution_values[0]
                        = value - ABILITY_ID_SUMMON_MAGIC_MOOGLE + TEXT_ID_SUMMON_DRAW_OUT_NAME_BASE;
                } else {
                    g_text_substitution_values[0] = value + TEXT_ID_ABILITY_NAME_BASE;
                }
            }
            start_request_thread(MENU_PROMPT_ABILITY_ANNOUNCEMENT);
        }
    } else if (command == MENU_REQUEST_CLOSE) {
        start_request_thread(MENU_PROMPT_CLOSE);
    } else if (command == MENU_REQUEST_TARGET_CONFIRM) {
        value = MENU_PROMPT_CLOSE;
        if (option == MENU_TARGET_CONFIRM_FIGHT_FOR_LIFE_DENIED) {
            value = MENU_PROMPT_FIGHT_FOR_LIFE_TARGET_DENIED;
        } else if (option == MENU_TARGET_CONFIRM_PROTECT_ALLIES_DENIED) {
            value = MENU_PROMPT_PROTECT_ALLIES_TARGET_DENIED;
        } else if (option == MENU_TARGET_CONFIRM_NO_UNIT) {
            value = MENU_PROMPT_TARGET_NO_UNIT;
        } else if (g_command_resolved_command == TURN_COMMAND_AUTOBATTLE_FIGHT_FOR_LIFE_SELECT) {
            value = MENU_PROMPT_FIGHT_FOR_LIFE_CONFIRM;
        } else if (g_command_resolved_command == TURN_COMMAND_AUTOBATTLE_PROTECT_ALLIES_SELECT) {
            value = MENU_PROMPT_PROTECT_ALLIES_CONFIRM;
        }
        start_request_thread(value);
    } else if (command == MENU_REQUEST_EFFECT_MESSAGE) {
        if (g_game_options.fields.effect_messages != GAME_OPTION_ON) {
            start_request_thread(MENU_PROMPT_CLOSE);
        } else {
            s_request_entries[MENU_PROMPT_EFFECT_MESSAGE].text_id = option;
            g_text_substitution_values[0] = parameter & 0xFF;
            start_request_thread(MENU_PROMPT_EFFECT_MESSAGE);
        }
    } else if (command == MENU_REQUEST_ABILITY_LEARNED) {
        g_text_substitution_values[0] = option + TEXT_ID_ABILITY_NAME_BASE;
        start_request_thread(MENU_PROMPT_ABILITY_LEARNED);
    } else if (command == MENU_REQUEST_CRYSTAL_OR_TREASURE) {
        start_request_thread(MENU_PROMPT_CRYSTAL_OR_TREASURE);
    } else if (command == MENU_REQUEST_MOVE_CONFIRM) {
        start_request_thread(MENU_PROMPT_MOVE_CONFIRM);
    } else if (command == MENU_REQUEST_TRAP_RESULT) {
        start_request_thread(option + MENU_PROMPT_TRAP_RESULT_FIRST);
    } else if (command == MENU_REQUEST_MOVE_FIND_ITEM) {
        /* With 99 already held, the found item is sold for a quarter of its price instead. The
         * discarded data pointer lookups are retail. */
        if (item_get_total_quantity(option, 1) == ITEM_QUANTITY_MAX) {
            item_get_data(option);
            g_text_substitution_values[0] = option;
            g_text_substitution_values[1] = option;
            item = item_get_data(option);
            g_text_substitution_values[2] = item->price >> 2;
            script_variable_set(SCRIPT_VAR_WAR_FUNDS, (item->price >> 2) + script_variable_get(SCRIPT_VAR_WAR_FUNDS));
            start_request_thread(MENU_PROMPT_MOVE_FIND_ITEM_SOLD);
        } else {
            item_get_data(option);
            g_text_substitution_values[0] = option;
            g_item_quantities[option]++;
            start_request_thread(MENU_PROMPT_MOVE_FIND_ITEM);
        }
    } else if (command == MENU_REQUEST_MOVE_CONFIRM_SILENT) {
        start_request_thread(MENU_PROMPT_MOVE_CONFIRM_SILENT);
    } else if (command == MENU_REQUEST_POST_ACTION_RESULT) {
        entry = &s_request_entries[MENU_PROMPT_POST_ACTION_RESULT];
        flags = parameter;
        if (option >= ACTION_DISPLAY_IMAGE_CT && option <= ACTION_DISPLAY_IMAGE_LEVEL) {
            g_text_substitution_values[0] = unit_id;
            g_text_substitution_values[1] = option + 0x506B;
            if (option == ACTION_DISPLAY_IMAGE_LEVEL) {
                flags = 1;
                if (parameter & ACTION_STAT_CHANGE_INCREASE) {
                    flags = 1 | ACTION_STAT_CHANGE_INCREASE;
                }
            }
            g_text_substitution_values[2] = flags;
            if (flags & ACTION_STAT_CHANGE_INCREASE) {
                g_text_substitution_values[2] = flags & ACTION_STAT_CHANGE_VALUE_MASK;
                entry->text_id = 0x508C;
            } else {
                entry->text_id = 0x508D;
            }
            if (option == ACTION_DISPLAY_IMAGE_CT) {
                if (flags == 0xFF) {
                    entry->text_id = 0x509A;
                } else if (flags == 0x7F) {
                    entry->text_id = 0x5099;
                }
            }
            start_request_thread(MENU_PROMPT_POST_ACTION_RESULT);
        } else if (option == ACTION_DISPLAY_IMAGE_GIL) {
            g_text_substitution_values[0] = parameter < 0 ? -parameter : parameter;
            entry->text_id = 0x508F;
            start_request_thread(MENU_PROMPT_POST_ACTION_RESULT);
        } else if (option == ACTION_DISPLAY_IMAGE_EXP) {
            g_text_substitution_values[0] = parameter & 0x7F;
            entry->text_id = 0x508E;
            start_request_thread(MENU_PROMPT_POST_ACTION_RESULT);
        } else if (option == ACTION_DISPLAY_IMAGE_STOLEN || option == ACTION_DISPLAY_IMAGE_BROKEN) {
            if (parameter & MENU_POST_ACTION_RESULT_KATANA_BROKEN) {
                g_text_substitution_values[0] = (parameter & 0xFF) + TEXT_ID_ITEM_NAME_BASE;
                entry->text_id = 0x509B;
            } else {
                g_text_substitution_values[0] = parameter + TEXT_ID_ITEM_NAME_BASE;
                entry->text_id = option + 0x5074;
            }
            start_request_thread(MENU_PROMPT_POST_ACTION_RESULT);
        } else {
            start_request_thread(MENU_PROMPT_CLOSE);
        }
    } else {
        system_report(7, 5);
        start_request_thread(MENU_PROMPT_CLOSE);
        g_menu_request_command = command;
        g_menu_request_option = option;
        return MENU_REQUEST_RESULT_UNKNOWN_COMMAND;
    }
    g_menu_request_command = command;
    g_menu_request_option = option;
    return MENU_REQUEST_RESULT_DONE;
}
