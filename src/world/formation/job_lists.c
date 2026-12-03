/* Formation's job and ability choices: unlocked jobs, secondary skillsets,
 * JP-learning lists and the Reaction, Support and Movement abilities a unit
 * can equip. The support-ability checks also serve equipment and shop menus. */

#include "fft/game/ability.h"
#include "fft/game/battle_unit.h"
#include "fft/game/character_identity.h"
#include "fft/game/job.h"
#include "fft/game/party_unit.h"
#include "fft/game/skillset.h"
#include "fft/party/ability_list.h"
#include "fft/party/formation.h"
#include "fft/party/formation_ability.h"
#include "fft/party/formation_job.h"
#include "fft/party/job_list.h"
#include "fft/sys/bits.h"
#include "psx/types.h"

/* Map Squire through Mime to zero-based indexes; unique jobs map to zero. */
s32 job_get_generic_index(s32 job_id) {
    u16 id = job_id;
    s16 result;

    if (id >= JOB_ID_SQUIRE && id <= JOB_ID_MIME) {
        result = id;
        result -= JOB_ID_SQUIRE;
    } else {
        result = 0;
    }
    return result;
}

/* Return the lowest job ID with this skillset, or -1. */
s32 job_find_first_for_skillset(s32 skillset) {
    s32 i;

    for (i = 0; i < JOB_ID_COUNT; i++) {
        if (job_get_data(i)->skillset == skillset) {
            return i;
        }
    }
    return -1;
}

/* The job that heads a unit's job list: a monster's own job, Squire for a
 * generic human identity, and for a special character the identity value
 * itself, which is that character's job id. */
static s32 get_base_job(s16 unit_id) {
    formation_unit_t* unit = g_formation_unit_pointers[unit_id];
    u32 job = unit->sprite_set;

    if (job == CHARACTER_IDENTITY_MONSTER) {
        job = unit->identity.job_id;
    } else if (job >= CHARACTER_IDENTITY_SELECTOR_FIRST) {
        job = JOB_ID_SQUIRE;
    }
    return job;
}

/* Returns 1 when no formation unit (special monsters aside) has generic job
 * `job_id` unlocked. */
static s32 no_unit_has_unlocked_job(s16 job_id) {
    s32 i;

    for (i = 0; i < g_formation_unit_count; i++) {
        if (!job_is_special_monster(g_formation_unit_pointers[i]->identity.job_id)) {
            /* One bit per generic job, Squire first: skip to this job's bit. */
            bits_secondary_init_reader(g_formation_unit_pointers[i]->unlocked_jobs);
            bits_secondary_read(job_id - JOB_ID_SQUIRE);
            if (bits_secondary_read(1)) {
                return 0;
            }
        }
    }
    return 1;
}

/* Store generic-job unlocks in the party record's big-endian byte order. */
void job_calculate_and_store_unlocks(party_unit_t* party, u8 unlocked_jobs[UNIT_UNLOCKED_JOB_BYTE_COUNT]) {
    s32 jobs
        = job_calculate_unlocks(party->career.job_levels, party->gender_flags & (UNIT_FLAG_FEMALE | UNIT_FLAG_MALE));
    unlocked_jobs[0] = jobs >> 16;
    unlocked_jobs[1] = jobs >> 8;
    unlocked_jobs[2] = jobs;
}

/*
 * Writes a formation unit's selectable jobs to a -1-terminated list and
 * returns their count.
 *
 * The base job comes first, followed by the generic jobs whose unlocked bit
 * is set (Bard excluded for female units, Dancer for male units); special
 * monsters and units using monster skillsets get only the base job. Mode 2
 * marks the current job and also lists jobs another unit has unlocked, with
 * the 0x4000 entry flag.
 */
s32 job_list_build(u8 unit_index, s16* jobs, s32 mode) {
    s32 count = 0;
    s32 job;
    s32 i;
    s32 unlocked;

    bits_primary_init(g_formation_unit_pointers[unit_index]->unlocked_jobs);
    /* get_base_job is declared s32: the target uses its result without the
     * re-extension an s16 return would make GCC emit (the callee already extends). */
    job = get_base_job(unit_index);
    if (mode == FORMATION_JOB_LIST_MODE_INCLUDE_OTHER_UNIT_UNLOCKS
        && job == g_formation_unit_pointers[unit_index]->identity.job_id) {
        job |= FORMATION_JOB_LIST_ENTRY_UNAVAILABLE;
    }
    jobs[count++] = job;
    if (job_is_special_monster(g_formation_unit_pointers[unit_index]->identity.job_id) == 0
        && !g_formation_unit_pointers[unit_index]->detail.uses_monster_skillset) {
        /* Skip Squire's bit: the base job above takes Squire's place. */
        bits_primary_read(1);
        for (i = 1; i < JOB_ID_GENERIC_COUNT; i++) {
            job = i + JOB_ID_SQUIRE;
            unlocked = bits_primary_read(1);
            if (job == JOB_ID_BARD && (g_formation_unit_pointers[unit_index]->gender_flags & UNIT_FLAG_FEMALE)) {
                continue;
            }
            if (job == JOB_ID_DANCER && (g_formation_unit_pointers[unit_index]->gender_flags & UNIT_FLAG_MALE)) {
                continue;
            }
            if (mode == FORMATION_JOB_LIST_MODE_INCLUDE_OTHER_UNIT_UNLOCKS
                && job == g_formation_unit_pointers[unit_index]->identity.job_id) {
                jobs[count++] = job | FORMATION_JOB_LIST_ENTRY_UNAVAILABLE;
            } else if (unlocked != 0) {
                jobs[count++] = job;
            } else if (mode == FORMATION_JOB_LIST_MODE_INCLUDE_OTHER_UNIT_UNLOCKS && !no_unit_has_unlocked_job(job)) {
                jobs[count++] = job + FORMATION_JOB_LIST_ENTRY_UNAVAILABLE;
            }
        }
    }
    jobs[count] = -1;
    return count;
}

/* Return the skillset of a job from the job data table. */
s32 job_get_skillset(s32 job_id) {
    return job_get_data(job_id)->skillset;
}

/* List the skillsets a formation unit can set as its secondary: those of its unlocked jobs other
 * than its own job and Mime. The list ends with -1; return the count. */
static s32 list_secondary_skillsets(s16 unit_id, s16* skillsets) {
    s16 jobs[24];
    s32 count;
    s32 i;
    s32 job;
    s16 own_job;

    own_job = g_formation_unit_pointers[unit_id]->identity.job_id;
    job_list_build(unit_id, jobs, 1);
    count = 0;
    for (i = 0; jobs[i] != -1; i++) {
        job = jobs[i];
        if (own_job != job && job != JOB_ID_MIME) {
            skillsets[count++] = job_get_skillset(job);
        }
    }
    skillsets[count] = -1;
    return count;
}

/* Return nonzero when the formation unit has the Two Swords support ability set. */
s32 ability_has_two_swords(s16 unit_id) {
    return g_formation_unit_pointers[unit_id]->support_abilities[2] & UNIT_SUPPORT_SET_3_TWO_SWORDS;
}

/* Return nonzero when the formation unit has the Two Hands support ability set. */
s32 ability_has_two_hands(s16 unit_id) {
    return g_formation_unit_pointers[unit_id]->support_abilities[2] & UNIT_SUPPORT_SET_3_TWO_HANDS;
}

/* Return nonzero when the formation unit has the Secret Hunt support ability set. */
s32 formation_ability_has_secret_hunt(s32 unit_id) {
    return g_formation_unit_pointers[(s16)unit_id]->support_abilities[2] & UNIT_SUPPORT_SET_3_SECRET_HUNT;
}

/*
 * List the abilities of `job`'s skillset for a formation unit and return the
 * number listed.
 *
 * `ability_category` selects the ability id range (action, reaction, support,
 * movement, otherwise all). `mode`:
 *   VIEW_ALL          every ability, unlearned ones tagged DISABLED, plus
 *                     HIDE_DETAILS when they cannot be learned with JP;
 *   LEARNED_ONLY      learned ones (for action abilities it lists the unit's
 *                     secondary skillsets instead);
 *   LEARN_MENU        learned ones tagged LEARNED, and unlearned ones that
 *                     can be learned with JP, DISABLED when the unit's JP in
 *                     the job cannot pay for them;
 *   COUNT_UNLEARNED   only counts unlearned ones, with no list written.
 * A special monster counts every ability as learned, and a unit using a
 * monster skillset counts its first three as learned and lists no more.
 *
 * The second loop indexes `abilities` and `list` rather than walking pointers:
 * the target's cursors are the loop optimizer's reduced induction variables,
 * set after the unit-pointer address is formed.
 */
s32 ability_list_build(s16 unit_index, s16 job, menu_ability_category_e ability_category, s16* list, s32 mode) {
    s32 skillset;
    s16 generic;
    s16* abilities;
    s16 lo;
    s16 hi;
    s32 i;
    s32 count;
    s16 jp;
    s32 learned;
    s16 id;

    if (mode == ABILITY_LIST_MODE_LEARNED_ONLY && ability_category == MENU_ABILITY_CATEGORY_ACTION) {
        return list_secondary_skillsets(unit_index, list);
    }
    skillset = job_get_skillset(job);
    generic = job_get_generic_index(job);
    /* A skillset no job owns (a special character's) falls back to the unit's primary skillset. */
    if (job_find_first_for_skillset(skillset) == -1) {
        skillset = g_formation_unit_pointers[unit_index]->detail.abilities[FORMATION_ABILITY_SLOT_PRIMARY_SKILLSET];
    }
    abilities = (s16*)skillset_build_ability_list(skillset, SKILLSET_ABILITY_FILTER_ALL);
    if (ability_category == MENU_ABILITY_CATEGORY_ACTION) {
        lo = 1;
        hi = ABILITY_ID_REACTION_FIRST - 1;
    } else if (ability_category == MENU_ABILITY_CATEGORY_REACTION) {
        lo = ABILITY_ID_REACTION_FIRST;
        hi = ABILITY_ID_SUPPORT_FIRST - 1;
    } else if (ability_category == MENU_ABILITY_CATEGORY_SUPPORT) {
        lo = ABILITY_ID_SUPPORT_FIRST;
        hi = ABILITY_ID_MOVEMENT_FIRST - 1;
    } else {
        lo = 1;
        if (ability_category == MENU_ABILITY_CATEGORY_MOVEMENT) {
            lo = ABILITY_ID_MOVEMENT_FIRST;
        }
        hi = ABILITY_ID_RANDOM_FIRST - 1;
    }
    for (i = 0; i < SKILLSET_ABILITY_LIST_COUNT; i++) {
        if (abilities[i] < lo || hi < abilities[i]) {
            abilities[i] = 0;
        }
    }
    count = 0;
    jp = g_formation_unit_pointers[unit_index]->job_points.current.values[generic];
    bits_primary_init(g_formation_unit_pointers[unit_index]->learned_abilities[generic]);
    for (i = 0; i < SKILLSET_ABILITY_LIST_COUNT; i++) {
        if (job_is_special_monster(g_formation_unit_pointers[unit_index]->identity.job_id)) {
            learned = 1;
        } else if (g_formation_unit_pointers[unit_index]->detail.uses_monster_skillset) {
            if (i >= 3) {
                break;
            }
            learned = 1;
        } else {
            learned = bits_primary_read(1);
        }
        id = abilities[i];
        if (id == 0) {
            continue;
        }
        if (mode == ABILITY_LIST_MODE_VIEW_ALL) {
            if (!learned) {
                if (!(g_ability_data[id].type_flags >> ABILITY_TYPE_FLAG_CANNOT_LEARN_WITH_JP_SHIFT)) {
                    id |= ABILITY_LIST_ENTRY_DISABLED;
                } else {
                    id |= ABILITY_LIST_ENTRY_DISABLED | ABILITY_LIST_ENTRY_HIDE_DETAILS;
                }
            }
            list[count] = id;
            count++;
        } else if (mode == ABILITY_LIST_MODE_LEARNED_ONLY) {
            if (learned) {
                list[count] = id;
                count++;
            }
        } else if (mode == ABILITY_LIST_MODE_LEARN_MENU) {
            if (!learned) {
                if (g_ability_data[id].type_flags >> ABILITY_TYPE_FLAG_CANNOT_LEARN_WITH_JP_SHIFT) {
                    continue;
                }
                if (jp < g_ability_data[id].jp_cost) {
                    id |= ABILITY_LIST_ENTRY_DISABLED;
                }
            } else {
                id |= ABILITY_LIST_ENTRY_LEARNED;
            }
            list[count] = id;
            count++;
        } else if (mode == ABILITY_LIST_MODE_COUNT_UNLEARNED) {
            if (!learned) {
                count++;
            }
        }
    }
    if (mode != ABILITY_LIST_MODE_COUNT_UNLEARNED) {
        list[count] = -1;
    }
    return count;
}

/*
 * Builds a sorted, unique list of Reaction, Support, or Movement abilities
 * that a formation unit can equip.
 *
 * The list includes abilities learned in the unit's base job and generic jobs
 * Chemist through Dancer. Squire appears only when it is the base job, and
 * Mime is excluded. The -1-terminated result marks the current job's innate
 * support ability unavailable so the menu rejects it. `category` is the
 * menu_ability_category_e: REACTION, SUPPORT or MOVEMENT.
 *
 * `n` is the bubble-sort bound and then the ability being filtered; the two
 * uses share one register.
 */
s32 formation_ability_build_rsm_list(s16 unit_index, s32 category, s16* out) {
    s16 abilities[204];
    s32 count;
    s32 i;
    s32 n;
    s32 swap;
    s32 last;
    s16 job_id = g_formation_unit_pointers[unit_index]->identity.job_id;

    count
        = ability_list_build(unit_index, get_base_job(unit_index), category, abilities, ABILITY_LIST_MODE_LEARNED_ONLY);
    for (i = 1; i < JOB_ID_GENERIC_COUNT - 1; i++) {
        count += ability_list_build(
            unit_index, JOB_ID_SQUIRE + i, category, &abilities[count], ABILITY_LIST_MODE_LEARNED_ONLY);
    }

    for (n = count - 1; n > 0; n--) {
        /* The bytes need this guarded do-while; a for loop allocates registers differently. */
        i = 0;
        if (n > 0) {
            do {
                if (abilities[i] >= abilities[i + 1]) {
                    swap = abilities[i];
                    abilities[i] = abilities[i + 1];
                    abilities[i + 1] = swap;
                }
                i++;
            } while (i < n);
        }
    }

    last = ABILITY_LIST_ENTRY_END;
    count = 0;
    for (i = 0; abilities[i] != ABILITY_LIST_ENTRY_END; i++) {
        n = abilities[i];
        if (n != last) {
            if (job_id == JOB_ID_CHEMIST && n == ABILITY_ID_SUPPORT_THROW_ITEM) {
                n = ABILITY_LIST_ENTRY_DISABLED | ABILITY_ID_SUPPORT_THROW_ITEM;
            }
            if (job_id == JOB_ID_MONK && n == ABILITY_ID_SUPPORT_MARTIAL_ARTS) {
                n = ABILITY_LIST_ENTRY_DISABLED | ABILITY_ID_SUPPORT_MARTIAL_ARTS;
            }
            if (job_id == JOB_ID_MEDIATOR && n == ABILITY_ID_SUPPORT_MONSTER_TALK) {
                n = ABILITY_LIST_ENTRY_DISABLED | ABILITY_ID_SUPPORT_MONSTER_TALK;
            }
            if (job_id == JOB_ID_NINJA && n == ABILITY_ID_SUPPORT_TWO_SWORDS) {
                n = ABILITY_LIST_ENTRY_DISABLED | ABILITY_ID_SUPPORT_TWO_SWORDS;
            }
            out[count++] = n;
            last = abilities[i];
        }
    }
    out[count] = ABILITY_LIST_ENTRY_END;
    return count;
}
