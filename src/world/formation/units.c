/* Formation changes learned abilities and builds the unit and job sprite sources used by its menus. */

#include "fft/game/ability.h"
#include "fft/game/battle_unit.h"
#include "fft/game/character_identity.h"
#include "fft/game/item.h"
#include "fft/game/job.h"
#include "fft/game/skillset.h"
#include "fft/gfx/gfx.h"
#include "fft/menu/menu.h"
#include "fft/party/formation.h"
#include "fft/party/formation_ability.h"
#include "fft/party/formation_item.h"
#include "psx/libc.h"
#include "psx/libgpu.h"
#include "psx/types.h"

/* Formation sprite cells: u, v, width, height, CLUT, texture page. */
// clang-format off
static texture_source_t s_formation_sprite_sources[84] = {
    /*  0 */ { 0, 0, 24, 40, 0x3814, 0x64 }, { 24, 0, 24, 40, 0x3815, 0x64 }, { 48, 0, 24, 40, 0x3816, 0x64 },
    /*  3 */ { 72, 0, 24, 40, 0x3817, 0x64 }, { 96, 0, 24, 40, 0x3854, 0x64 }, { 120, 0, 24, 40, 0x3855, 0x64 },
    /*  6 */ { 144, 0, 24, 40, 0x3856, 0x64 }, { 168, 0, 24, 40, 0x3857, 0x64 }, { 192, 0, 24, 40, 0x3894, 0x64 },
    /*  9 */ { 216, 0, 24, 40, 0x3895, 0x64 }, { 0, 40, 24, 40, 0x3896, 0x64 }, { 24, 40, 24, 40, 0x3897, 0x64 },
    /* 12 */ { 48, 40, 24, 40, 0x38d4, 0x64 }, { 72, 40, 24, 40, 0x38d5, 0x64 }, { 96, 40, 24, 40, 0x38d6, 0x64 },
    /* 15 */ { 120, 40, 24, 40, 0x38d7, 0x64 }, { 144, 40, 24, 40, 0x3914, 0x64 }, { 168, 40, 24, 40, 0x3915, 0x64 },
    /* 18 */ { 192, 40, 24, 40, 0x3916, 0x64 }, { 216, 40, 24, 40, 0x3917, 0x64 }, { 0, 80, 24, 40, 0x3954, 0x64 },
    /* 21 */ { 24, 80, 24, 40, 0x3955, 0x64 }, { 48, 80, 24, 40, 0x3956, 0x64 }, { 72, 80, 24, 40, 0x3957, 0x64 },
    /* 24 */ { 96, 80, 24, 40, 0x3994, 0x64 }, { 120, 80, 24, 40, 0x3995, 0x64 }, { 144, 80, 24, 40, 0x3996, 0x64 },
    /* 27 */ { 168, 80, 24, 40, 0x3997, 0x64 }, { 192, 80, 24, 40, 0x39d4, 0x64 }, { 216, 80, 24, 40, 0x39d5, 0x64 },
    /* 30 */ { 0, 120, 24, 40, 0x39d6, 0x64 }, { 24, 120, 24, 40, 0x39d7, 0x64 }, { 48, 120, 24, 40, 0x3a14, 0x64 },
    /* 33 */ { 72, 120, 24, 40, 0x3a15, 0x64 }, { 96, 120, 24, 40, 0x3a16, 0x64 }, { 120, 120, 24, 40, 0x3a17, 0x64 },
    /* 36 */ { 144, 120, 24, 40, 0x3a54, 0x64 }, { 168, 120, 24, 40, 0x3a55, 0x64 }, { 192, 120, 24, 40, 0x3a56, 0x64 },
    /* 39 */ { 216, 120, 24, 40, 0x3a57, 0x64 }, { 0, 160, 24, 40, 0x3a94, 0x64 }, { 24, 160, 24, 40, 0x3a95, 0x64 },
    /* 42 */ { 48, 160, 24, 40, 0x3a96, 0x64 }, { 72, 160, 24, 40, 0x3a97, 0x64 }, { 96, 160, 24, 40, 0x3ad4, 0x64 },
    /* 45 */ { 120, 160, 24, 40, 0x3ad5, 0x64 }, { 144, 160, 24, 40, 0x3ad6, 0x64 }, { 168, 160, 24, 40, 0x3ad7, 0x64 },
    /* 48 */ { 192, 160, 24, 40, 0x3b14, 0x64 }, { 216, 160, 24, 40, 0x3b15, 0x64 }, { 0, 200, 24, 40, 0x3b16, 0x64 },
    /* 51 */ { 24, 200, 24, 40, 0x3b17, 0x64 }, { 48, 200, 24, 40, 0x3b54, 0x64 }, { 72, 200, 24, 40, 0x3b55, 0x64 },
    /* 54 */ { 96, 200, 24, 40, 0x3b56, 0x64 }, { 120, 200, 24, 40, 0x3b57, 0x64 }, { 144, 200, 24, 40, 0x3b94, 0x64 },
    /* 57 */ { 168, 200, 24, 40, 0x3b95, 0x64 }, { 192, 200, 24, 40, 0x3b96, 0x64 }, { 216, 200, 24, 40, 0x3b97, 0x64 },
    /* 60 */ { 0, 0, 24, 40, 0x3bd4, 0x65 }, { 24, 0, 24, 40, 0x3bd5, 0x65 }, { 0, 40, 48, 48, 0x3254, 0x65 },
    /* 63 */ { 48, 0, 24, 40, 0x31d6, 0x65 }, { 48, 40, 48, 48, 0x3255, 0x65 }, { 144, 40, 48, 48, 0x3257, 0x65 },
    /* 66 */ { 72, 0, 24, 40, 0x31d7, 0x65 }, { 96, 0, 24, 40, 0x3214, 0x65 }, { 96, 40, 48, 48, 0x3256, 0x65 },
    /* 69 */ { 120, 0, 24, 40, 0x3215, 0x65 }, { 144, 0, 24, 40, 0x3216, 0x65 }, { 168, 0, 24, 40, 0x3217, 0x65 },
    /* 72 */ { 192, 40, 48, 48, 0x3294, 0x65 }, { 0, 88, 48, 48, 0x3295, 0x65 }, { 48, 88, 48, 48, 0x3296, 0x65 },
    /* 75 */ { 96, 88, 48, 48, 0x3297, 0x65 }, { 144, 88, 48, 48, 0x32d4, 0x65 }, { 192, 88, 48, 48, 0x32d5, 0x65 },
    /* 78 */ { 0, 136, 48, 48, 0x32d6, 0x65 }, { 48, 136, 48, 48, 0x32d6, 0x65 }, { 96, 136, 48, 48, 0x3317, 0x65 },
    /* 81 */ { 96, 136, 48, 48, 0x3317, 0x65 }, { 144, 136, 48, 48, 0x3314, 0x65 }, { 192, 136, 48, 48, 0x3315, 0x65 },
};
// clang-format on

/* Fixed character identities select sprite sources here; jobs below 0x35 use the same mapping. */
static u8 s_formation_sprite_index_by_identity[80] = {
    0,
    0,
    1,
    2,
    3,
    0,
    0,
    4,
    0,
    0,
    0,
    0,
    5,
    6,
    0,
    7,
    0,
    13,
    9,
    10,
    11,
    12,
    19,
    13,
    0,
    14,
    15,
    0,
    16,
    0,
    23,
    17,
    18,
    18,
    19,
    0,
    0,
    0,
    0,
    0,
    18,
    14,
    20,
    0,
    21,
    0,
    0,
    20,
    21,
    0,
    22,
    0,
    23,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
};

/*
 * Change an ability slot and optionally replace incompatible equipment.
 *
 * The record is saved to the party and anything the new ability set no
 * longer allows is removed. With `update_equipment`, a unit other than the
 * preview unit and not a Mime is then given its best-fit equipment: the old
 * items return to the inventory before the replacement set is taken from it,
 * and the auto-equip banner (0xD811) shows for 30 frames. Return 1 on success
 * and -2 when the unit is locked (see formation_unit_get_lock).
 */
s32 formation_ability_set_slot(s16 unit_id, s16 slot, s16 ability, s32 update_equipment) {
    s16 equipment[MENU_EQUIPMENT_SLOT_COUNT];
    s32 i;

    if (formation_unit_get_lock(unit_id) == FORMATION_UNIT_UNLOCKED) {
        formation_unit_t* unit = g_formation_unit_pointers[unit_id];
        unit->detail.abilities[slot] = ability;
        formation_save_records();
        formation_remove_invalid_loadout(unit_id);
        if (update_equipment != 0 && unit_id != FORMATION_PREVIEW_UNIT_INDEX
            && g_formation_unit_pointers[unit_id]->identity.job_id != JOB_ID_MIME) {
            formation_item_build_best_fit(unit_id, equipment);
            for (i = 0; i < MENU_EQUIPMENT_SLOT_COUNT; i++) {
                item_adjust_inventory_count(g_formation_unit_pointers[unit_id]->detail.equipment[i], 1);
            }
            for (i = 0; i < MENU_EQUIPMENT_SLOT_COUNT; i++) {
                g_formation_unit_pointers[unit_id]->detail.equipment[i] = equipment[i];
                item_adjust_inventory_count(equipment[i], -1);
            }
            formation_save_records();
            formation_update_banner(0xD811, 0x1E);
        }
        return 1;
    }
    return -2;
}

/* Why a formation unit cannot use a menu, as a FORMATION_UNIT_LOCK_*
 * value: away on a proposition, a monster, an egg or a Mime, tested in that
 * order; FORMATION_UNIT_UNLOCKED otherwise. */
s32 formation_unit_get_lock(s32 unit_id) {
    formation_unit_t* unit = g_formation_unit_pointers[unit_id];

    if (unit->proposition_status != 0) {
        return FORMATION_UNIT_LOCK_PROPOSITION;
    }
    if (unit->detail.uses_monster_skillset != 0) {
        return FORMATION_UNIT_LOCK_MONSTER;
    }
    if (job_is_special_monster(unit->identity.job_id) != 0) {
        return FORMATION_UNIT_LOCK_MONSTER;
    }
    if (g_formation_unit_pointers[unit_id]->gender_flags & UNIT_FLAG_EGG) {
        return FORMATION_UNIT_LOCK_EGG;
    }
    if (g_formation_unit_pointers[unit_id]->identity.job_id == JOB_ID_MIME) {
        return FORMATION_UNIT_LOCK_MIME;
    }
    return FORMATION_UNIT_UNLOCKED;
}

/* Mark an ability learned for a job: find its position in the job's skillset list and set that
 * bit, most significant first, in the unit's learned-ability bytes for the job. */
void formation_ability_learn(s16 unit_id, s16 job_id, s16 ability_id) {
    s32 skillset = job_get_skillset(job_id);
    s16 generic_job = job_get_generic_index(job_id);
    s16* list = (s16*)skillset_build_ability_list(skillset, SKILLSET_ABILITY_FILTER_ALL);
    s32 i = 0;
    s32 byte;
    s32 bit;

    while (list[i] != ability_id) {
        i++;
    }
    byte = i >> 3;
    bit = 7 - (i & 7);
    /* i is reused for the mask; a separate local reorders the address arithmetic. */
    i = 1 << bit;
    g_formation_unit_pointers[unit_id]->learned_abilities[generic_job][byte] |= i;
}

/* Build the sprite texture source and palette for a formation unit.
 *
 * Special jobs use fixed sprite entries; generic humans derive theirs from
 * job and gender. The third argument is retained because all known callers
 * pass it even though this function does not consume it. */
void formation_unit_build_sprite_source(s16 formation_index, texture_source_t* destination, s32 unused) {
    formation_unit_t* unit = g_formation_unit_pointers[formation_index];
    s16 job_id;
    s32 index;
    s32 palette;
    s16 clut_x;

    job_id = unit->identity.job_id;
    if (job_id == JOB_ID_BYBLOS) {
        index = 0x4E;
    } else if (job_id == JOB_ID_STEEL_GIANT) {
        index = 0x52;
    } else if (job_id == JOB_ID_APANDA) {
        index = 0x4E;
    } else if (job_id == JOB_ID_SERPENTARIUS) {
        index = 0x4F;
    } else if (job_id == JOB_ID_ARCHAIC_DEMON) {
        index = 0x51;
    } else if (job_id == JOB_ID_ULTIMA_DEMON) {
        index = 0x51;
    } else if (job_id == JOB_ID_HOLY_DRAGON_REIS) {
        index = 0x4C;
    } else if (unit->sprite_set == CHARACTER_IDENTITY_MONSTER) {
        index = unit->monster_graphic + 0x3D;
    } else if (unit->sprite_set < CHARACTER_IDENTITY_BOY) {
        index = s_formation_sprite_index_by_identity[unit->sprite_set];
    } else {
        formation_job_build_sprite_source(job_id, unit->gender_flags & UNIT_FLAG_FEMALE, destination);
        return;
    }
    bcopy(&s_formation_sprite_sources[index], destination, sizeof(*destination));
    palette
        = (s16)formation_get_party_unit_palette_index(g_formation_unit_pointers[formation_index]->identity.roster_slot);
    clut_x = (palette % 4) * 16 + 0x140;
    /* Reusing job_id for the palette row matches the original register use. */
    job_id = palette / 4;
    destination->clut = GetClut(clut_x, job_id + 0xE0);
}

/* Find the current formation-list index for a roster slot.
 *
 * Narrow the requested slot to s16. On a miss, return the number of entries searched.
 */
s32 formation_unit_find_index_by_roster_slot(s16 roster_slot) {
    s32 index;

    for (index = 0; index < g_formation_record_count; index++) {
        if (g_formation_unit_pointers[index]->identity.roster_slot == roster_slot) {
            break;
        }
    }
    return index;
}

/* Build the sprite texture source for a job. Jobs below 0x35 share their
 * character identity lookup; of the rest, Bard and Dancer have fixed entries
 * (0x3a, 0x3b), while Mime uses 0x3c and the others job * 2 - 0x7c, both
 * plus one for a female unit. */
void formation_job_build_sprite_source(s32 job_id, s16 is_female, texture_source_t* destination) {
    s16 id = job_id;
    s16 index;

    if (id < JOB_ID_CHEMIST_35) {
        index = s_formation_sprite_index_by_identity[id];
    } else if (id == JOB_ID_DANCER) {
        index = 0x3B;
    } else if (id == JOB_ID_BARD) {
        index = 0x3A;
    } else {
        if (id == JOB_ID_MIME) {
            index = 0x3C;
        } else {
            index = job_id * 2 - 0x7C;
        }
        if (is_female != 0) {
            index++;
        }
    }
    bcopy(&s_formation_sprite_sources[index], destination, sizeof(*destination));
}

/*
 * Copy a formation unit into the shared temporary record.
 *
 * The snapshot caller supplies the preview index as a second argument; this
 * routine ignores it and always uses g_formation_temp_unit.
 */
void formation_unit_copy_to_preview(s16 index, s32 unused_slot) {
    bcopy(g_formation_unit_pointers[index], g_formation_preview_unit, sizeof(formation_unit_t));
}
