/* Scenario battle setup, music and darkness, and deployment availability. */

#include "fft/battle/deploy.h"
#include "fft/battle/encounter.h"
#include "fft/game/party.h"
#include "fft/game/party_unit.h"
#include "fft/gfx/portrait.h"
#include "fft/map/map_light.h"
#include "fft/script/script.h"
#include "fft/script/script_variable.h"
#include "fft/sys/memory.h"
#include "fft/sys/music.h"
#include "fft/sys/sound.h"
#include "fft/sys/system.h"
#include "fft/sys/thread.h"
#include "fft/text/text.h"
#include "psx/libgte.h"
#include "psx/types.h"

extern u16 g_event_scenario_music_1_id;
extern u16 g_event_scenario_music_2_id;

typedef struct scenario_setup {
    u8 id[2];               /* 0x00 */
    u8 map_id;              /* 0x02 */
    u8 weather;             /* 0x03 */
    u8 daytime;             /* 0x04 */
    u8 music_1;             /* 0x05 */
    u8 music_2;             /* 0x06 */
    u8 entd_id[2];          /* 0x07 */
    u8 squad_1[2];          /* 0x09 */
    u8 squad_2[2];          /* 0x0b */
    u8 portrait_id;         /* 0x0d */
    u8 portrait_unit_id;    /* 0x0e */
    u8 story_entd_id[2];    /* 0x0f */
    u8 ramza_mandatory;     /* 0x11 */
    u8 next_scenario[2];    /* 0x12 */
    u8 finish_operation[2]; /* 0x14; SCRIPT_FINISH_ value in the low byte */
    u8 condition_block[2];  /* 0x16; index of the scenario's condition block */
} scenario_setup_t;
typedef char scenario_setup_size_must_be_24[sizeof(scenario_setup_t) == 24 ? 1 : -1];

/* The scans of g_scenario_table stop after this many records, or at a zero id. */
enum { SCENARIO_SETUP_COUNT = 500 };

/*
 * Advances the scenario flags and loads the current scenario's battle setup.
 *
 * In SCRIPT_ATTACK_ENTRY_PRELOADED mode only the special portrait and unit of the
 * pending scenario are looked up; that path returns without a value, like the target (v0 keeps
 * whatever the last expression left). Otherwise the event id is advanced, the
 * finish word table is rebuilt from every scenario record, and the
 * current scenario's map, music, ENTD, squads and condition script are copied
 * into the script variables. Returns 1 when the scenario has no first squad.
 */
s32 scenario_load_setup(void) {
    /* sp+0x10 squad 1, sp+0x14 squad 2, sp+0x1c story ENTD; [2] is unused.
     * The story ENTD lives in the array: as a scalar it would take a
     * callee-saved register instead of the target's stack slot. */
    s32 squads[4];
    scenario_setup_t* scenario;
    s32 i;
    s32 id;
    s32 value;
    s32 event;
    s32 map_id;
    s32 weather;
    s32 daytime;
    s32 entd;
    s32 ramza;
    s32 script;
    s16* conditions;
    s16* base;
    s32 first;
    s32 count;

    if (script_variable_get(SCRIPT_VAR_NEXT_SCENARIO) != 0
        && script_variable_get(SCRIPT_VAR_CURRENT_EVENT) == EVENT_ID_MILITARY_ACADEMY) {
        script_variable_set(SCRIPT_VAR_CURRENT_EVENT, EVENT_ID_GARILAND_BATTLE_SETUP);
        script_variable_set(SCRIPT_VAR_NEXT_SCENARIO, 0);
        g_script_attack_entry_mode = SCRIPT_ATTACK_ENTRY_NORMAL;
        g_system_go_straight_to_battle = 0;
    }

    if (g_script_attack_entry_mode == SCRIPT_ATTACK_ENTRY_PRELOADED) {
        g_portrait_special_wldface_id = 0;
        g_portrait_special_unit_id = 0;
        value = g_scenario_event_finish_words[script_variable_get(SCRIPT_VAR_CURRENT_EVENT)];
        if (value == 0) {
            return;
        }

        /* A finish word keeps the next scenario's low byte in bits 0-7 and its bits 8-9 in bits 10-11. */
        event = ((value & 0xc00) >> 2) + (value & 0xff);
        /* A zero id ends the scenario table. */
        scenario = (scenario_setup_t*)g_scenario_table;
        for (i = 0; i < SCENARIO_SETUP_COUNT; i++) {
            id = scenario->id[0] + (scenario->id[1] << 8);
            if (id == event || id == 0) {
                break;
            }
            scenario++;
        }

        if (id == 0) {
            return;
        }
        g_portrait_special_wldface_id = scenario->portrait_id;
        g_portrait_special_unit_id = scenario->portrait_unit_id;
        return;
    }

    g_scenario_event_active = 0;
    for (i = SCRIPT_VAR_SCENARIO_LOCAL_FIRST; i < SCRIPT_VAR_SCENARIO_LOCAL_END; i++) {
        script_variable_set(i, 0);
    }
    script_variable_set(SCRIPT_VAR_BATTLE_NOT_STARTED, 1);

    /* Chapter 1 advances to Chapter 2. "The lying heart" normally advances to the Riovanes
     * aftermath; after the funeral, it selects the epilogue instead. */
    if (script_variable_get(SCRIPT_VAR_OLAN_SAW_RAMZA_FUNERAL) != 0
        && script_variable_get(SCRIPT_VAR_NEXT_SCENARIO) != 0
        && script_variable_get(SCRIPT_VAR_CURRENT_EVENT) == EVENT_ID_THE_LYING_HEART) {
        script_variable_set(SCRIPT_VAR_CURRENT_EVENT, EVENT_ID_EPILOGUE_SETUP);
    } else if (script_variable_get(SCRIPT_VAR_NEXT_SCENARIO) != 0) {
        id = script_variable_get(SCRIPT_VAR_CURRENT_EVENT);
        if (id == EVENT_ID_FORT_ZEAKDEN_EXPLOSION) {
            script_variable_set(SCRIPT_VAR_CURRENT_EVENT, EVENT_ID_CHAPTER_2_SETUP);
        } else if (id == EVENT_ID_THE_LYING_HEART) {
            script_variable_set(SCRIPT_VAR_CURRENT_EVENT, EVENT_ID_RIOVANES_AFTERMATH_SETUP);
        } else {
            script_variable_set(SCRIPT_VAR_CURRENT_EVENT, id + 1);
        }
    } else if (g_system_go_straight_to_battle != 0) {
        script_variable_set(SCRIPT_VAR_CURRENT_EVENT, 1);
        for (i = 1; i < PARTY_ROSTER_SLOT_COUNT; i++) {
            party_unit_remove(i);
        }
    }

    g_system_go_straight_to_battle = 0;
    script_variable_set(SCRIPT_VAR_NEXT_SCENARIO, 0);
    event = script_variable_get(SCRIPT_VAR_CURRENT_EVENT);

    /* Rebuild the finish word table from every scenario record (the finish operation from
     * bit 8, the next scenario encoded as above), then fix the battle-result events' entries. */
    scenario = (scenario_setup_t*)g_scenario_table;
    for (i = 0; i < SCENARIO_SETUP_COUNT; i++) {
        id = scenario->id[0] + (scenario->id[1] << 8);
        if (id == 0) {
            break;
        }
        g_scenario_event_finish_words[id]
            = (scenario->finish_operation[0] << 8) | ((scenario->next_scenario[1] << 10) + scenario->next_scenario[0]);
        scenario++;
    }

    /* The battle-result events finish to the world map (0x80) or reset (0x82), with no next scenario. */
    g_scenario_event_finish_words[EVENT_ID_BATTLE_WON] = 0x8000;
    g_scenario_event_finish_words[EVENT_ID_BATTLE_START] = 0;
    g_scenario_event_finish_words[EVENT_ID_DEBUG_BATTLE_START] = 0;
    if (script_variable_get(SCRIPT_VAR_WORLD_DEBUG_BATTLE_STYLE) != 0) {
        g_scenario_event_finish_words[EVENT_ID_GAME_OVER] = 0x8000;
        g_scenario_event_finish_words[EVENT_ID_GAME_OVER_RAMZA] = 0x8000;
    } else {
        g_scenario_event_finish_words[EVENT_ID_GAME_OVER] = 0x8200;
        g_scenario_event_finish_words[EVENT_ID_GAME_OVER_RAMZA] = 0x8200;
    }

    scenario = (scenario_setup_t*)g_scenario_table;
    for (i = 0; i < SCENARIO_SETUP_COUNT; i++) {
        id = scenario->id[0] + (scenario->id[1] << 8);
        if (id == event || id == 0) {
            break;
        }
        scenario++;
    }

    if (id == 0) {
        script_variable_set(SCRIPT_VAR_MAP_ARRANGEMENT, 0);
        script_variable_set(SCRIPT_VAR_CURRENT_EVENT, 0);
        return 0;
    }

    /* The id, next-scenario and finish-operation loads below are discarded, as in retail. */
    g_scenario_event_active++;
    mem_load_unaligned_s16(scenario->id);
    map_id = scenario->map_id;
    weather = scenario->weather;
    daytime = scenario->daytime;
    g_event_scenario_music_1_id = scenario->music_1;
    g_event_scenario_music_2_id = scenario->music_2;
    entd = mem_load_unaligned_s16(scenario->entd_id);
    squads[0] = mem_load_unaligned_s16(scenario->squad_1);
    squads[1] = mem_load_unaligned_s16(scenario->squad_2);
    g_portrait_special_wldface_id = scenario->portrait_id;
    g_portrait_special_unit_id = scenario->portrait_unit_id;
    squads[3] = mem_load_unaligned_s16(scenario->story_entd_id);
    ramza = scenario->ramza_mandatory;
    mem_load_unaligned_s16(scenario->next_scenario);
    mem_load_unaligned_s16(scenario->finish_operation);
    script = mem_load_unaligned_s16(scenario->condition_block);

    /* The condition blocks open with a table of byte offsets; the script's list of offsets is copied
     * relative to its first entry, up to a zero. */
    base = (s16*)g_scenario_event_condition_blocks;
    conditions = base + base[script] / 2;
    first = *conditions;
    for (i = 0; i < 16; i++) {
        g_scenario_condition_offsets[i] = *conditions - first;
        if (*conditions == 0) {
            g_scenario_condition_offsets[i] = 0;
            break;
        }
        conditions++;
    }

    for (i = 0; i < 256; i++) {
        g_scenario_condition_data[i] = (base + ((s16)g_scenario_condition_offsets[0] + first) / 2)[i];
    }

    /* Publish the battle setup: map, arrangement, weather, time of day, the ENTD (the story
     * ENTD during an event replay) and the squads. */
    count = 0;
    for (i = 0; i < 2; i++) {
        if (squads[i] != 0) {
            count++;
        }
    }

    script_variable_set(SCRIPT_VAR_CURRENT_MAP, map_id);
    /* The weather byte's high nibble is the map arrangement. */
    script_variable_set(SCRIPT_VAR_MAP_ARRANGEMENT, weather >> 4);
    script_variable_set(SCRIPT_VAR_WEATHER, weather & 0xf);
    script_variable_set(SCRIPT_VAR_TIME_OF_DAY, daytime);
    if (entd != 0) {
        if (script_variable_get(SCRIPT_VAR_EVENT_REPLAY) != 0) {
            script_variable_set(SCRIPT_VAR_CURRENT_ENTD, squads[3]);
        } else {
            script_variable_set(SCRIPT_VAR_CURRENT_ENTD, entd);
        }
    } else if (script_variable_get(SCRIPT_VAR_DEEP_DUNGEON_EXIT) >= 5) {
        script_variable_set(SCRIPT_VAR_DEEP_DUNGEON_EXIT, 0);
    }

    g_encounter_selection_mode = ENCOUNTER_SELECTION_SCRIPT_VARIABLE;
    script_variable_set(SCRIPT_VAR_DEPLOYMENT_SQUAD_COUNT, count);
    script_variable_set(SCRIPT_VAR_DEPLOYMENT_UNIT_LIMIT, 0);

    if (squads[0] == 0) {
        return 1;
    }
    script_variable_set(SCRIPT_VAR_DEPLOYMENT_PRIMARY_SQUAD_ID, squads[0]);
    script_variable_set(SCRIPT_VAR_DEPLOYMENT_SECONDARY_SQUAD_ID, squads[1]);
    script_variable_set(SCRIPT_VAR_DEPLOYMENT_THIRD_SQUAD_ID, 0);
    script_variable_set(SCRIPT_VAR_DEPLOYMENT_FOURTH_SQUAD_ID, 0);
    script_variable_set(SCRIPT_VAR_RAMZA_MANDATORY_IN_SQUAD, ramza);
    return 0;
}

/* Re-syncs the two battle scenario-music slots with the pending track pair,
 * then sets the map darkness color to black.
 *
 * The music step is skipped when g_scenario_event_active is clear or the current
 * event is in 410..425. When the playing track is one of the pending pair, only the idle
 * slot ((index ^ 1) + 1) is reloaded, with the pair's track for the playing index;
 * otherwise both tracks restart.
 * `playing` is s32 rather than u16 because a u16 merge of the two lhu results
 * adds an andi 0xffff that the target does not have. */
void scenario_restore_music_and_darkness(void) {
    /* Map darkness uses RGB and ignores the fourth byte. */
    CVECTOR darkness = { 0, 0, 0, 0 };
    s32 scenario;
    s32 playing;
    u16 replacement;

    scenario = script_variable_get(SCRIPT_VAR_CURRENT_EVENT);
    if (g_scenario_event_active != 0 && (scenario < EVENT_ID_TUTORIAL_FIRST || scenario > EVENT_ID_TUTORIAL_LAST)) {
        if (g_sound_music_track_1_id == 0 && g_sound_music_track_2_id == 0) {
            g_sound_current_music_track_index = 0;
            music_play_tracks(g_event_scenario_music_1_id, g_event_scenario_music_2_id);
        } else {
            if (g_sound_current_music_track_index == 0) {
                playing = g_sound_music_track_1_id;
                replacement = g_event_scenario_music_1_id;
            } else {
                playing = g_sound_music_track_2_id;
                replacement = g_event_scenario_music_2_id;
            }

            if (playing != g_event_scenario_music_1_id && playing != g_event_scenario_music_2_id) {
                g_sound_current_music_track_index = 0;
                music_play_tracks(g_event_scenario_music_1_id, g_event_scenario_music_2_id);
            } else {
                g_thread_call_target = (void (*)(void))music_unload_scenario_slot;
                thread_call_on_main_stack((g_sound_current_music_track_index ^ 1) + 1);
                g_thread_call_target = (void (*)(void))music_load_into_slot;
                thread_call_on_main_stack(replacement, (g_sound_current_music_track_index ^ 1) + 1);
                music_wait_load();
            }
        }

        g_sound_music_track_1_id = g_event_scenario_music_1_id;
        g_sound_music_track_2_id = g_event_scenario_music_2_id;
    }

    map_light_dispatch_command(MAP_LIGHT_COMMAND_SET_DARKNESS_COLOR, &darkness);
    text_build_unit_name_list();
}

/* Rebuild the "deployable" flags of the 20 roster slots for the current
 * squad: every fieldable unit, minus the units already placed in one of the
 * other three squads. */
void deploy_find_deployable_units(void) {
    s32 squad_id;
    s32 i;
    s32 unit_id;

    mem_copy_bytes_nonempty(g_deploy_roster_unit_deployable, g_deploy_unit_fieldable, PARTY_ROSTER_SLOT_COUNT);
    for (squad_id = 0; squad_id < DEPLOY_SQUAD_COUNT; squad_id++) {
        if (squad_id != g_deploy_current_squad) {
            for (i = 0; i < DEPLOY_GRID_TILE_COUNT; i++) {
                unit_id = g_deploy_roster_ids_by_squad[squad_id][i];
                if (unit_id != DEPLOY_ROSTER_ID_NONE) {
                    g_deploy_roster_unit_deployable[unit_id] = 0;
                }
            }
        }
    }
}

/* Return 1 when the roster unit stands on one of the current squad's 5x5 deployment tiles.
 * ATTACK.OUT links this body twice, the second copy as deploy_has_roster_unit_on_tiles. */
s32 deploy_is_roster_unit_deployed(s32 roster_id) {
    s32 row;
    s32 column;

    for (row = 0; row < DEPLOY_GRID_SIZE; row++) {
        for (column = 0; column < DEPLOY_GRID_SIZE; column++) {
            if (g_deploy_roster_id_by_tile[row][column] == roster_id) {
                return 1;
            }
        }
    }
    return 0;
}
