/* The units of the resident executable: the status masks and item-location flags prepared before a
 * fresh session, the party roster that survives battles and program loads (with new-recruit
 * generation), the game's ability, job, item, status, skillset and terrain tables with their accessors,
 * and battle unit records:
 * a unit built for a battle or Formation from a party slot or ENTD unit, an ENTD unit's generated
 * equipment and abilities, stat rebuilding and level growth, job levels and unlocks from JP, and
 * status changes and battle resets. This is MAIN's last code image; the original compiled it as one
 * object, with small memory, item-count, random and zodiac helpers among the unit code. */

#include "fft/battle/action.h"
#include "fft/battle/command.h"
#include "fft/battle/encounter.h"
#include "fft/game/ability.h"
#include "fft/game/battle_unit.h"
#include "fft/game/character_identity.h"
#include "fft/game/entd.h"
#include "fft/game/item.h"
#include "fft/game/job.h"
#include "fft/game/party.h"
#include "fft/game/party_unit.h"
#include "fft/game/skillset.h"
#include "fft/game/status.h"
#include "fft/gfx/zodiac.h"
#include "fft/map/map.h"
#include "fft/script/script_variable.h"
#include "fft/sys/math.h"
#include "fft/sys/memory.h"
#include "fft/sys/system.h"
#include "fft/text/text.h"
#include "psx/libc.h"
#include "psx/types.h"

static void generate_record(party_unit_t* party, unit_generation_type_e unit_type);
static void generate_record_raw_stats(party_unit_t* party, unit_generation_type_e unit_type);
static void generate_raw_stats(unit_raw_stat_t raw_stats[UNIT_RAW_STAT_COUNT], unit_generation_type_e unit_type);
static void finish_build(battle_unit_t* unit);
static void set_ramza_identity(battle_unit_t* unit);
static s32 set_encounter_data(battle_unit_t* unit, const entd_unit_t* entd);
static s32 init_encounter_party_member(battle_unit_t* unit, const entd_unit_t* entd_unit);
static void copy_party_record(battle_unit_t* unit, const party_unit_t* party);
static void set_encounter_jobs(battle_unit_t* unit, const entd_unit_t* entd);
static s32 choose_unlocked_job(const battle_unit_t* unit);
static void copy_job_data(battle_unit_t* unit);
static void enable_rsm_flags(battle_unit_t* unit);
static void set_rsm_flag(battle_unit_t* unit, u32 ability_id);
static void calculate_base_stats(battle_unit_t* unit, s32 mode);
static void set_encounter_abilities(battle_unit_t* unit, const entd_unit_t* entd);
static void set_encounter_equipment(battle_unit_t* unit, const entd_unit_t* entd);
static void add_equippable_types(battle_unit_t* unit);
static void set_equipment_stats(battle_unit_t* unit);
static void set_equipment_attributes(battle_unit_t* unit, s32 level_up_check);
static void apply_movement_bonuses(battle_unit_t* unit, s32 keep_hp_mp);
static void store_names(battle_unit_t* unit);
static void copy_bytes_source_first(const void* source, void* destination, int count);
static s32 generate_random_equipment(
    const battle_unit_t* unit, u8 item_type_flag, u8 weapon_flag_mask, u8 required_item_type);
static void learn_job_abilities(battle_unit_t* unit, s32 job_id, const entd_unit_t* entd);
static u16 select_rsm(const battle_unit_t* unit, u16 ability_id, s32 flags, const entd_unit_t* entd);
static void init_timers(battle_unit_t* unit);
static void reconcile_statuses(battle_unit_t* unit);
static void refresh_stats(battle_unit_t* unit, s32 skip_status_check, s32 initializing);
static void calculate_job_levels_from_jp(
    const unit_job_point_table_t* unit_job_jp, u8 unit_job_levels[UNIT_JOB_LEVEL_BYTE_COUNT]);
static void reset_battle_state(battle_unit_t* unit);
static u8 resolve_sprite_identity(const battle_unit_t* unit, u8* palette);
static s32 calculate_zodiac_sign(u16 birthday);

/* status check data */

/* At boot, clear the item location flags and build g_status_check_sets: rows 0 to 9
 * from each status's effect flags, and the unmountable row from a fixed status list. */
void status_init_check_data(void) {
    int status;
    u8 flags_1;
    u8 flags_2;
    int byte;
    u8 mask;

    mem_zero(g_item_location_flags, sizeof(g_item_location_flags));
    mem_zero(g_status_check_sets, sizeof(g_status_check_sets));
    for (status = 0; status < STATUS_COUNT; status++) {
        flags_1 = g_status_effect_data[status].flags_1;
        flags_2 = g_status_effect_data[status].flags_2;
        byte = status / 8;
        mask = 0x80 >> (status & 7);
        if (flags_1 & STATUS_EFFECT_FLAG_1_KO) {
            g_status_check_sets[STATUS_CHECK_SET_KO][byte] |= mask;
        }
        if (flags_1 & STATUS_EFFECT_FLAG_1_UNIT_LOST) {
            g_status_check_sets[STATUS_CHECK_SET_UNIT_LOST][byte] |= mask;
        }
        if (flags_1 & STATUS_EFFECT_FLAG_1_CHECK_SET_2) {
            g_status_check_sets[STATUS_CHECK_SET_UNREAD_2][byte] |= mask;
        }
        if (flags_1 & STATUS_EFFECT_FLAG_1_FREEZE_CT) {
            g_status_check_sets[STATUS_CHECK_SET_FREEZE_CT][byte] |= mask;
        }
        if (flags_2 & STATUS_EFFECT_FLAG_2_PREVENT_REACTION) {
            g_status_check_sets[STATUS_CHECK_SET_PREVENT_REACTION][byte] |= mask;
        }
        if (flags_2 & STATUS_EFFECT_FLAG_2_IMMORTAL_IMMUNITY) {
            g_status_check_sets[STATUS_CHECK_SET_IMMORTAL_IMMUNITY][byte] |= mask;
        }
        if (flags_2 & STATUS_EFFECT_FLAG_2_FORMATION_IMMUNITY) {
            g_status_check_sets[STATUS_CHECK_SET_FORMATION_IMMUNITY][byte] |= mask;
        }
        if (flags_2 & STATUS_EFFECT_FLAG_2_CHECK_SET_7) {
            g_status_check_sets[STATUS_CHECK_SET_UNREAD_7][byte] |= mask;
        }
        if (flags_2 & STATUS_EFFECT_FLAG_2_SCRIPT_FILTER_EXCLUDED) {
            g_status_check_sets[STATUS_CHECK_SET_SCRIPT_FILTER_EXCLUDED][byte] |= mask;
        }
        if (flags_2 & STATUS_EFFECT_FLAG_2_MOUNT_REMOVAL) {
            g_status_check_sets[STATUS_CHECK_SET_MOUNT_REMOVAL][byte] |= mask;
        }
    }
    g_status_check_sets[STATUS_CHECK_SET_UNMOUNTABLE][STATUS_BYTE_INDEX(STATUS_ID_CRYSTAL)]
        = STATUS_BYTE_MASK(STATUS_ID_CRYSTAL) | STATUS_BYTE_MASK(STATUS_ID_DEAD);
    g_status_check_sets[STATUS_CHECK_SET_UNMOUNTABLE][STATUS_BYTE_INDEX(STATUS_ID_PETRIFY)]
        = STATUS_BYTE_MASK(STATUS_ID_PETRIFY) | STATUS_BYTE_MASK(STATUS_ID_BLOOD_SUCK)
        | STATUS_BYTE_MASK(STATUS_ID_TREASURE);
    g_status_check_sets[STATUS_CHECK_SET_UNMOUNTABLE][STATUS_BYTE_INDEX(STATUS_ID_BERSERK)]
        = STATUS_BYTE_MASK(STATUS_ID_BERSERK) | STATUS_BYTE_MASK(STATUS_ID_CHICKEN) | STATUS_BYTE_MASK(STATUS_ID_FROG);
    g_status_check_sets[STATUS_CHECK_SET_UNMOUNTABLE][STATUS_BYTE_INDEX(STATUS_ID_CHARM)]
        = STATUS_BYTE_MASK(STATUS_ID_CHARM);
}

/* party roster */

/* One row of g_unit_generation_base_data, selected by
 * unit_generation_type_e. */
typedef struct unit_generation_base_data {
    u8 raw_stat_seeds[UNIT_RAW_STAT_COUNT];
    u8 equipment[UNIT_EQUIPMENT_SLOT_COUNT];
} unit_generation_base_data_t;
typedef char unit_generation_base_data_size_must_be_12[(sizeof(unit_generation_base_data_t) == 12) ? 1 : -1];

/* Raw stat seeds (shifted left 14) and starting equipment per generated unit type. */
/* clang-format off */
unit_generation_base_data_t g_unit_generation_base_data[UNIT_GENERATION_TYPE_COUNT] = {
    [UNIT_GENERATION_TYPE_MALE] = {
        .raw_stat_seeds = {
            [UNIT_RAW_STAT_HP]              = 30,
            [UNIT_RAW_STAT_MP]              = 14,
            [UNIT_RAW_STAT_SPEED]           =  6,
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] =  5,
            [UNIT_RAW_STAT_MAGIC_ATTACK]    =  4,
        },
        .equipment = {
            [UNIT_EQUIPMENT_SLOT_HEAD]              = ITEM_ID_LEATHER_HAT,
            [UNIT_EQUIPMENT_SLOT_BODY]              = ITEM_ID_CLOTHES,
            [UNIT_EQUIPMENT_SLOT_ACCESSORY]         = ITEM_ID_NONE,
            [UNIT_EQUIPMENT_SLOT_RIGHT_HAND_WEAPON] = ITEM_ID_BROAD_SWORD,
            [UNIT_EQUIPMENT_SLOT_RIGHT_HAND_SHIELD] = ITEM_ID_NONE,
            [UNIT_EQUIPMENT_SLOT_LEFT_HAND_WEAPON]  = ITEM_ID_NONE,
            [UNIT_EQUIPMENT_SLOT_LEFT_HAND_SHIELD]  = ITEM_ID_NONE,
        },
    },
    [UNIT_GENERATION_TYPE_FEMALE] = {
        .raw_stat_seeds = {
            [UNIT_RAW_STAT_HP]              = 28,
            [UNIT_RAW_STAT_MP]              = 15,
            [UNIT_RAW_STAT_SPEED]           =  6,
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] =  4,
            [UNIT_RAW_STAT_MAGIC_ATTACK]    =  5,
        },
        .equipment = {
            [UNIT_EQUIPMENT_SLOT_HEAD]              = ITEM_ID_LEATHER_HAT,
            [UNIT_EQUIPMENT_SLOT_BODY]              = ITEM_ID_CLOTHES,
            [UNIT_EQUIPMENT_SLOT_ACCESSORY]         = ITEM_ID_NONE,
            [UNIT_EQUIPMENT_SLOT_RIGHT_HAND_WEAPON] = ITEM_ID_DAGGER,
            [UNIT_EQUIPMENT_SLOT_RIGHT_HAND_SHIELD] = ITEM_ID_NONE,
            [UNIT_EQUIPMENT_SLOT_LEFT_HAND_WEAPON]  = ITEM_ID_NONE,
            [UNIT_EQUIPMENT_SLOT_LEFT_HAND_SHIELD]  = ITEM_ID_NONE,
        },
    },
    [UNIT_GENERATION_TYPE_RAMZA] = {
        .raw_stat_seeds = {
            [UNIT_RAW_STAT_HP]              = 30,
            [UNIT_RAW_STAT_MP]              = 15,
            [UNIT_RAW_STAT_SPEED]           =  6,
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] =  5,
            [UNIT_RAW_STAT_MAGIC_ATTACK]    =  5,
        },
        .equipment = {
            [UNIT_EQUIPMENT_SLOT_HEAD]              = ITEM_ID_LEATHER_HAT,
            [UNIT_EQUIPMENT_SLOT_BODY]              = ITEM_ID_CLOTHES,
            [UNIT_EQUIPMENT_SLOT_ACCESSORY]         = ITEM_ID_BATTLE_BOOTS,
            [UNIT_EQUIPMENT_SLOT_RIGHT_HAND_WEAPON] = ITEM_ID_BROAD_SWORD,
            [UNIT_EQUIPMENT_SLOT_RIGHT_HAND_SHIELD] = ITEM_ID_NONE,
            [UNIT_EQUIPMENT_SLOT_LEFT_HAND_WEAPON]  = ITEM_ID_NONE,
            [UNIT_EQUIPMENT_SLOT_LEFT_HAND_SHIELD]  = ITEM_ID_NONE,
        },
    },
    [UNIT_GENERATION_TYPE_MONSTER] = {
        .raw_stat_seeds = {
            [UNIT_RAW_STAT_HP]              = 35,
            [UNIT_RAW_STAT_MP]              =  8,
            [UNIT_RAW_STAT_SPEED]           =  5,
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] =  5,
            [UNIT_RAW_STAT_MAGIC_ATTACK]    =  5,
        },
        .equipment = {
            [UNIT_EQUIPMENT_SLOT_HEAD]              = ITEM_ID_NONE,
            [UNIT_EQUIPMENT_SLOT_BODY]              = ITEM_ID_NONE,
            [UNIT_EQUIPMENT_SLOT_ACCESSORY]         = ITEM_ID_NONE,
            [UNIT_EQUIPMENT_SLOT_RIGHT_HAND_WEAPON] = ITEM_ID_NONE,
            [UNIT_EQUIPMENT_SLOT_RIGHT_HAND_SHIELD] = ITEM_ID_NONE,
            [UNIT_EQUIPMENT_SLOT_LEFT_HAND_WEAPON]  = ITEM_ID_NONE,
            [UNIT_EQUIPMENT_SLOT_LEFT_HAND_SHIELD]  = ITEM_ID_NONE,
        },
    },
};
/* clang-format on */

/* clang-format off */
u8 g_unit_generation_raw_stat_variance[UNIT_GENERATION_TYPE_COUNT][UNIT_RAW_STAT_COUNT] = {
    [UNIT_GENERATION_TYPE_MALE]    = { 2, 1, 0, 0, 0 },
    [UNIT_GENERATION_TYPE_FEMALE]  = { 2, 1, 0, 0, 0 },
    [UNIT_GENERATION_TYPE_RAMZA]   = { 2, 1, 0, 0, 0 },
    [UNIT_GENERATION_TYPE_MONSTER] = { 3, 1, 0, 1, 1 },
};
/* clang-format on */

/* Uncalled empty routine (jr ra; nop in the original) preceding party_clear. */
static void noop(void) {
}

/* Mark all 20 roster slots empty (party_id = PARTY_ID_NONE); the rest of each record is left as
 * is. */
void party_clear(void) {
    s32 i;

    for (i = PARTY_ROSTER_SLOT_COUNT - 1; i >= 0; i--) {
        g_party_units[i].party_id = PARTY_ID_NONE;
    }
}

/* Return the roster record at party_index, or NULL at or past PARTY_ROSTER_SLOT_COUNT (negative
 * indexes are not rejected). */
party_unit_t* party_unit_get(s32 party_index) {
    return party_index < PARTY_ROSTER_SLOT_COUNT ? &g_party_units[party_index] : 0;
}

/* Build a battle unit from one ENTD unit slot on the stack and save it into the
 * party roster. Returns -2 for an empty ENTD slot, otherwise
 * party_unit_save's result (0, or -1 when the roster is full). */
s32 party_save_encounter_unit(const entd_encounter_t* entd, s32 unit_id, s32 allow_guest, s32 use_world_text) {
    const entd_unit_t* entd_unit = &entd->units[unit_id];

    g_encounter_current_unit = entd_unit;
    if (entd_unit->sprite_set == CHARACTER_IDENTITY_ENTD_NONE) {
        return -2;
    }
    {
        battle_unit_t unit;
        battle_unit_t* unit_data = &unit;

        unit_data->battle_unit_id = 0xff;
        /* Placeholder for this temporary roster-conversion record. */
        unit_data->active_battle_unit_id = 0x20;
        unit_data->existence = UNIT_EXISTENCE_ACTIVE;
        unit_data->formation_index = UNIT_FORMATION_INDEX_NONE;
        battle_unit_init_from_encounter(unit_data, entd_unit, use_world_text, UNIT_ENTD_INIT_NEW);
        return party_unit_save(unit_data, allow_guest);
    }
}

/*
 * Save an in-battle unit into the party roster. Returns 0, or -1 when there
 * is no room. A unit already in the roster keeps its slot, except that a
 * non-guest save moves a unit out of a guest slot (16-19) into a free
 * ordinary slot. A new unit takes a free ordinary slot, or a free guest slot
 * when allow_guest is set and it is a story character carrying
 * UNIT_FLAG_SAVE_FORMATION. A guest record keeps the unit's palette; an
 * ordinary one gets palette 0 and drops the save-formation flag.
 */
s32 party_unit_save(const battle_unit_t* unit, s32 allow_guest) {
    party_unit_t* party;
    s32 slot;
    s32 index;
    u32 unit_slot;
    u8 kind = unit->unit_flags & UNIT_FLAG_SAVE_FORMATION;
    u8 palette;
    u16 birthday;
    s32 sprite_set;

    if (unit->character_identity >= CHARACTER_IDENTITY_SELECTOR_FIRST || allow_guest == 0) {
        kind = 0;
    }
    index = unit->formation_index;
    unit_slot = index & 0xff;

    if (kind == 0 && index >= PARTY_GUEST_SLOT_FIRST && index < PARTY_ROSTER_SLOT_COUNT) {
        /* A non-guest save of a unit that currently sits in a guest slot. */
        party_unit_remove(index);
        index = party_find_free_slot(0, &palette);
        if (index == -1) {
            return -1;
        }
        slot = index;
    } else if (unit_slot >= BATTLE_UNIT_SLOT_COUNT) {
        /* GCC cross-jumps this search into the identical one above. */
        index = party_find_free_slot(kind, &palette);
        if (index == -1) {
            return -1;
        }
        slot = index;
    } else {
        party_find_free_slot(0, &palette);
        slot = unit_slot;
    }

    party = party_unit_get(slot);
    sprite_set = unit->character_identity;
    party->party_id = slot;
    party->sprite_set = sprite_set;
    party->job_id = unit->job_id;
    if (slot >= PARTY_GUEST_SLOT_FIRST) {
        party->palette = unit->sprite_palette;
        party->gender_flags = unit->unit_flags & ~UNIT_FLAG_EGG;
    } else {
        party->palette = palette;
        party->gender_flags = unit->unit_flags & ~(UNIT_FLAG_EGG | UNIT_FLAG_SAVE_FORMATION);
    }

    /* The 16-bit value at 0x008 packs the birthday (9 bits) and zodiac (top nibble). */
    birthday = unit->birthday.birthday | (unit->birthday.zodiac << 12);
    party->birthday_day = birthday;
    party->zodiac = birthday >> 8;
    mem_copy_byte_data_source_first(&unit->secondary_skillset, &party->secondary_skillset, 0x10);
    party->brave = unit->original_brave;
    party->faith = unit->original_faith;
    mem_copy_byte_data_source_first(unit->raw_stats, party->raw_stats, sizeof(party->raw_stats));
    /* The saved span includes the career record and following 16-byte name. */
    mem_copy_byte_data_source_first(&unit->career, &party->career, sizeof(party->career) + sizeof(party->name));
    /* name_id is stored as two byte writes (lbu / lhu+srl), not one sh. */
    party->name_id.index = unit->quote_name_id.value;
    party->name_id.name_class = unit->quote_name_id.value >> 8;
    party->proposition_status = 0;
    party->egg_color = 0;
    return 0;
}

/* Return the first empty roster slot, or -1 when the searched range is full.
 *
 * A nonzero save_formation searches the four guest slots (16..19), zero the
 * sixteen ordinary slots. *palette is always set to 0. */
s32 party_find_free_slot(s32 save_formation, u8* palette) {
    party_unit_t* party_units[PARTY_ROSTER_SLOT_COUNT];
    s32 party_index;
    s32 start_index;
    s32 limit;

    *palette = 0;

    for (party_index = 0; party_index < PARTY_ROSTER_SLOT_COUNT; party_index++) {
        party_units[party_index] = party_unit_get(party_index);
    }

    if (save_formation != 0) {
        start_index = PARTY_GUEST_SLOT_FIRST;
        limit = PARTY_ROSTER_SLOT_COUNT;
    } else {
        start_index = 0;
        limit = PARTY_MEMBER_SLOT_COUNT;
    }

    for (party_index = start_index; party_index < limit; party_index++) {
        if (party_units[party_index]->party_id == PARTY_ID_NONE) {
            return party_index;
        }
    }

    return -1;
}

/* Add an egg of monster_job to the first empty ordinary roster slot. Returns the
 * slot, or -1 when there is none.
 *
 * egg_modifier is stored as the unit's birthday (values from 0x16e up become 1)
 * and the zodiac sign is derived from it; the breeding code passes the same value
 * in both nibbles. */
s32 party_create_monster_egg(s32 monster_job, s32 egg_modifier, s32 egg_color) {
    s32 party_index = party_unit_generate(UNIT_GENERATION_TYPE_MONSTER);
    party_unit_t* party;
    u16 birthday;
    s32 zodiac;

    if (party_index == -1) {
        return party_index;
    }
    party = party_unit_get(party_index);
    party->job_id = monster_job;
    party->egg_color = egg_color;
    party->gender_flags |= UNIT_FLAG_EGG;
    birthday = egg_modifier;
    if (birthday >= 0x16e) {
        birthday = 1;
    }
    zodiac = calculate_zodiac_sign(birthday);
    party->birthday_day = birthday;
    party->zodiac = ((birthday & 0x100) >> 8) + (zodiac << 4);
    return party_index;
}

/* Generate a new unit of unit_type (UNIT_GENERATION_TYPE_*) in the first empty ordinary
 * roster slot (0..15), with palette 0. Returns the slot, or -1 when all sixteen
 * are taken. */
s32 party_unit_generate(unit_generation_type_e unit_type) {
    party_unit_t* party_units[PARTY_ROSTER_SLOT_COUNT];
    s32 party_index;
    s32 palette = 0;

    for (party_index = 0; party_index < PARTY_ROSTER_SLOT_COUNT; party_index++) {
        party_units[party_index] = party_unit_get(party_index);
    }

    for (party_index = 0; party_index < PARTY_MEMBER_SLOT_COUNT; party_index++) {
        if (party_units[party_index]->party_id == PARTY_ID_NONE) {
            party_units[party_index]->party_id = party_index;
            party_units[party_index]->palette = palette;
            generate_record(party_units[party_index], unit_type);
            return party_index;
        }
    }

    return -1;
}

/* Return the first occupied roster slot whose sprite set matches, or -1. */
static s32 find_party_slot_by_sprite_set(s32 sprite_set) {
    s32 party_index = 0;
    s32 empty_party_id = PARTY_ID_NONE;
    party_unit_t* party = g_party_units;

    for (; party_index < PARTY_ROSTER_SLOT_COUNT; party_index++, party++) {
        if (party->party_id != empty_party_id && party->sprite_set == sprite_set) {
            return party_index;
        }
    }

    return -1;
}

/* Free a roster slot by marking its party_id empty; the record's other bytes are kept. */
void party_unit_remove(u32 index) {
    g_party_units[index].party_id = PARTY_ID_NONE;
}

/* Fills a fresh party record for a generic male (0), generic female (1),
 * monster (3) or Ramza (anything else, forced to 2).
 *
 * The birthday is a random day 1..365. Brave and Faith are each rolled in
 * 40..70; Ramza gets 70 and 70. The unit starts at level 1 with 0 EXP, and a
 * human gets 100..199 JP and job level 1 in every job but the one its sex
 * cannot take (Bard, Dancer). The name is drawn until no party member of the
 * same kind has it; the roll rand() * 255 / 0x8000 gives 0..254, so name
 * index 255 is never drawn. */
static void generate_record(party_unit_t* party, unit_generation_type_e unit_type) {
    s32 name_flags;
    unit_name_id_t name_base;
    unit_name_id_t name_id;
    unit_name_id_t existing_name;
    u16 birthday;
    s32 zodiac;
    s32 gender;
    s32 i;
    u8 generic_id;
    unit_generation_base_data_t* base;
    unit_generation_base_data_t* table;
    party_unit_t* other;
    s32 found;
    s32 jp;

    if (unit_type == UNIT_GENERATION_TYPE_MALE) {
        name_flags = TEXT_ID_UNIT_NAME_GENERIC_MALE_BASE;
        name_base.value = 0;
        name_base.fields.name_class = PARTY_NAME_CLASS_GENERIC_MALE;
        party->sprite_set = CHARACTER_IDENTITY_GENERIC_MALE;
        party->gender_flags = UNIT_FLAG_MALE;
        party->job_id = JOB_ID_SQUIRE;
    } else if (unit_type == UNIT_GENERATION_TYPE_FEMALE) {
        name_flags = TEXT_ID_UNIT_NAME_GENERIC_FEMALE_BASE;
        name_base.value = 0;
        name_base.fields.name_class = PARTY_NAME_CLASS_GENERIC_FEMALE;
        party->sprite_set = CHARACTER_IDENTITY_GENERIC_FEMALE;
        party->gender_flags = UNIT_FLAG_FEMALE;
        party->job_id = JOB_ID_SQUIRE;
    } else if (unit_type == UNIT_GENERATION_TYPE_MONSTER) {
        name_flags = TEXT_ID_UNIT_NAME_GENERIC_MONSTER_BASE;
        name_base.value = 0;
        name_base.fields.name_class = PARTY_NAME_CLASS_GENERIC_MONSTER;
        party->sprite_set = CHARACTER_IDENTITY_MONSTER;
        party->gender_flags = UNIT_FLAG_MONSTER;
        party->job_id = JOB_ID_SQUIRE;
    } else {
        name_flags = TEXT_ID_UNIT_NAME_SPECIAL_BASE;
        unit_type = UNIT_GENERATION_TYPE_RAMZA;
        name_base.value = 0;
        name_base.fields.name_class = PARTY_NAME_CLASS_SPECIAL;
        party->sprite_set = CHARACTER_IDENTITY_RAMZA_CHAPTER_1;
        party->gender_flags = UNIT_FLAG_MALE;
        party->job_id = JOB_ID_SQUIRE_RAMZA_CHAPTER_1;
    }

    birthday = (rand() * 365) / 0x8000 + 1;
    zodiac = calculate_zodiac_sign(birthday) << PARTY_ZODIAC_SHIFT;
    party->birthday_day = birthday;
    party->zodiac = ((birthday & (PARTY_BIRTHDAY_DAY_HIGH_BIT_MASK << 8)) >> 8) + zodiac;

    if (unit_type == UNIT_GENERATION_TYPE_RAMZA) {
        party->brave = 70;
        party->faith = 70;
    } else {
        party->brave = (rand() * 31) / 0x8000 + 40;
        party->faith = (rand() * 31) / 0x8000 + 40;
    }

    mem_zero(&party->secondary_skillset, 7);
    generate_record_raw_stats(party, unit_type);
    party->level = 1;
    party->experience = 0;
    mem_zero(&party->career, sizeof(party->career));

    gender = party->gender_flags;
    if (gender & (UNIT_FLAG_FEMALE | UNIT_FLAG_MALE)) {
        for (i = 0; i < UNIT_CAREER_JOB_COUNT; i++) {
            if (i == UNIT_CAREER_JOB_INDEX_BARD && (gender & UNIT_FLAG_FEMALE)) {
                continue;
            }
            if (i == UNIT_CAREER_JOB_INDEX_DANCER && (gender & UNIT_FLAG_MALE)) {
                continue;
            }
            jp = (rand() * 100) / 0x8000 + 100;
            party->career.job_points.total.entries[i].low = jp;
            party->career.job_points.current.entries[i].low = jp;
            party->career.job_levels[i / UNIT_JOBS_PER_LEVEL_BYTE] = UNIT_JOB_LEVEL_ONE_BOTH_NIBBLES;
        }
    }
    if (gender & UNIT_FLAG_MALE) {
        party->career.job_levels[UNIT_JOB_LEVEL_BYTE_INDEX_DANCER_MIME] = UNIT_JOB_LEVEL_ONE_LOW_NIBBLE;
    }
    if (gender & UNIT_FLAG_FEMALE) {
        party->career.job_levels[UNIT_JOB_LEVEL_BYTE_INDEX_CALCULATOR_BARD] = UNIT_JOB_LEVEL_ONE_HIGH_NIBBLE;
    }

    table = g_unit_generation_base_data;
    base = table + unit_type;
    generic_id = party->sprite_set;
    party->career.unlocked_jobs[0] = UNIT_UNLOCKED_JOB_SQUIRE >> 16;
    /* Keep sprite sets 0x80+ for the name-uniqueness comparison; collapse
     * other identities to zero. */
    generic_id = generic_id >= CHARACTER_IDENTITY_SELECTOR_FIRST ? generic_id : 0;
    for (i = 0; i < UNIT_EQUIPMENT_SLOT_COUNT; i++) {
        party->equipment[i] = base->equipment[i];
    }

    if (unit_type == UNIT_GENERATION_TYPE_RAMZA) {
        name_id.value = 1;
    } else {
        party->name_id.index = 0xff;
        party->name_id.name_class = name_base.fields.name_class;
        do {
            found = 1;
            name_id.value = name_base.value + (rand() * 255) / 0x8000;
            for (i = 0; i < PARTY_MEMBER_SLOT_COUNT; i++) {
                other = &g_party_units[i];
                if (other->party_id != PARTY_ID_NONE && (other->sprite_set & -(other->sprite_set >> 7)) == generic_id) {
                    existing_name.value = 0;
                    existing_name.fields.name_class = other->name_id.name_class;
                    existing_name.fields.index = other->name_id.index;
                    if (existing_name.value == name_id.value) {
                        found = 0;
                        break;
                    }
                }
            }
        } while (found == 0);
    }
    party->name_id.index = name_id.fields.index;
    party->name_id.name_class = name_id.fields.name_class;
    name_flags += name_id.fields.index;
    copy_bytes_source_first(text_find_world_entry(name_flags), party->name, sizeof(party->name));
    party->proposition_status = 0;
    party->egg_color = 0;
    if (unit_type == UNIT_GENERATION_TYPE_RAMZA) {
        party->career.learned_abilities[0][0] = 4;
    }
}

/* The target leaves a1 intact while advancing a0 to the raw-stat field. */
static void generate_record_raw_stats(party_unit_t* party, unit_generation_type_e unit_type) {
    generate_raw_stats(party->raw_stats, unit_type);
}

/* Roll the unit's raw stats by its sex flags; a unit with neither flag is rolled
 * as a monster. */
static void generate_unit_raw_stats(battle_unit_t* unit) {
    unit_generation_type_e unit_type;

    if (unit->unit_flags & UNIT_FLAG_MALE) {
        unit_type = UNIT_GENERATION_TYPE_MALE;
    } else if (unit->unit_flags & UNIT_FLAG_FEMALE) {
        unit_type = UNIT_GENERATION_TYPE_FEMALE;
    } else {
        unit_type = UNIT_GENERATION_TYPE_MONSTER;
    }
    generate_raw_stats(unit->raw_stats, unit_type);
}

/* Roll the five little-endian 24-bit raw stats for the selected unit type. */
static void generate_raw_stats(unit_raw_stat_t raw_stats[UNIT_RAW_STAT_COUNT], unit_generation_type_e unit_type) {
    /* Without the pin, type_index, index and base rotate among $s2/$s3/$s4. */
    register s32 type_index __asm__("$20") = unit_type;
    s32 index = 0;
    u8(*variance)[UNIT_RAW_STAT_COUNT] = g_unit_generation_raw_stat_variance;
    unit_generation_base_data_t* table = g_unit_generation_base_data;
    u8* base = table[type_index].raw_stat_seeds;

    do {
        s32 value = base[index] << 14;

        /* Removing the tied use changes the prologue schedule. */
        __asm__("" : "=r"(type_index) : "0"(type_index));
        value += (rand() * variance[type_index][index]) / 2;
        raw_stats[index].low = value;
        raw_stats[index].middle = (u32)value >> 8;
        raw_stats[index].high = value >> 16;
        index++;
    } while (index < UNIT_RAW_STAT_COUNT);
}

/* Copy the current job's growth and multiplier pairs for HP, MP, Speed, PA and MA into the unit. */
static void copy_job_growths(battle_unit_t* unit) {
    mem_copy_byte_data_source_first(
        g_job_data_pointer[unit->job_id].stat_growths, unit->stat_growths, sizeof(unit->stat_growths));
}

/* game tables */

/* Packed skillset rows decoded by skillset_get_ability_id. */
typedef struct ability_human_skillset {
    u8 high_id_bits[3];
    u8 ability_ids[HUMAN_SKILLSET_ABILITY_COUNT];
} ability_human_skillset_t;
typedef char ability_human_skillset_size_must_be_25[sizeof(ability_human_skillset_t) == 25 ? 1 : -1];

typedef struct ability_monster_skillset {
    u8 high_id_bits;
    u8 ability_ids[MONSTER_SKILLSET_ABILITY_COUNT];
} ability_monster_skillset_t;
typedef char ability_monster_skillset_size_must_be_5[sizeof(ability_monster_skillset_t) == 5 ? 1 : -1];

/* Two bytes per map_surface_type_e; all 64 pairs are 25, 25. */
/* clang-format off */
u8 g_terrain_tile_info_pairs[64][2] = {
    { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 },
    { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 },
    { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 },
    { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 },
    { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 },
    { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 },
    { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 },
    { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 }, { 25, 25 },
};
/* clang-format on */

/* clang-format off */
u8 g_terrain_geomancy_abilities[64] = {
    0x7e, 0x86, 0x86, 0x80, 0x80, 0x87, 0x82, 0x81, 0x7e, 0x85, 0x85, 0x85, 0x82, 0x87, 0x7f, 0x7f,
    0x7f, 0x7f, 0x89, 0x7e, 0x84, 0x81, 0x88, 0x81, 0x88, 0x83, 0x86, 0x83, 0x84, 0x84, 0x83, 0x84,
    0x83, 0x88, 0x81, 0x83, 0x80, 0x84, 0x83, 0x80, 0x84, 0x89, 0x83, 0x83, 0x81, 0x7f, 0x83, 0x83,
    0x83, 0x83, 0x83, 0x83, 0x83, 0x83, 0x83, 0x83, 0x83, 0x83, 0x83, 0x83, 0x83, 0x83, 0x83, 0x83,
};
/* clang-format on */

/* clang-format off */
u8 g_terrain_status_flags[64] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};
/* clang-format on */

/* One row per terrain_cost_table_e, one cost per map_surface_type_e. */
/* clang-format off */
u8 g_terrain_movement_cost_tables[6][64] = {
    {
          1,   1,   1,   1,   1,   1,   1,   1,   1,   0,   0,   0,   1,   1,   2,   2,
          2,   2, 255,   1,   1,   1,   1,   1,   1, 255,   0,   1, 255,   1,   1,   1,
          1,   1,   1,   1,   0,   1,   1,   1,   1,   1,   1,   1,   1,   2,   1,   1,
          1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1, 255,
    },
    {
          1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,
          1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,
          1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,
          1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1, 255,
    },
    {
          1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,
          1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,
          1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,
          1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1, 255,
    },
    {
          1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,
          1,   1, 255,   1,   1,   1,   1,   1,   1, 255,   0,   1, 255,   1,   1,   1,
          1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,
          1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1, 255,
    },
    {
          1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,
          1,   1, 255,   1,   1,   1,   1,   1,   1, 255,   0,   1, 255,   1,   1,   1,
          1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,
          1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1, 255,
    },
    {
          1,   1,   1,   1,   1,   1,   1,   1,   1,   0,   0,   0,   1,   1,   2,   2,
          2,   2,   1,   1,   1,   1,   1,   1,   1, 255,   0,   1, 255,   1,   1,   1,
          1,   1,   1,   1,   0,   1,   1,   1,   1,   1,   1,   1,   1,   2,   1,   1,
          1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1, 255,
    },
};
/* clang-format on */

/* clang-format off */
u8 g_ability_reaction_behavior_flags[ABILITY_ID_SUPPORT_FIRST - ABILITY_ID_REACTION_FIRST] = {
    0x06, 0x06, 0x06, 0x06, 0x06, 0x06, 0x06, 0x06, 0x06, 0x06, 0x06, 0x06, 0x2a, 0x29, 0x29, 0x29,
    0x06, 0x06, 0x2d, 0x29, 0x29, 0x06, 0x0e, 0x10, 0x0e, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x19,
};
/* clang-format on */

/* clang-format off */
ability_data_t g_ability_data[ABILITY_ID_COUNT] = {
    [0] = {
        .jp_cost =    0, .learn_rate =   0, .type_flags = 0x00,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_WHITE_MAGIC_CURE] = {
        .jp_cost =   50, .learn_rate =  90, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x81, .flags_2 = 0x75, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_MAGIC_CURE_2] = {
        .jp_cost =  180, .learn_rate =  80, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x81, .flags_2 = 0x75, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_MAGIC_CURE_3] = {
        .jp_cost =  400, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x81, .flags_2 = 0x75, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_MAGIC_CURE_4] = {
        .jp_cost =  700, .learn_rate =  40, .type_flags = 0x61,
        .ai_flags = { .flags_1 = 0x81, .flags_2 = 0x35, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_MAGIC_RAISE] = {
        .jp_cost =  180, .learn_rate =  70, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x75, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_MAGIC_RAISE_2] = {
        .jp_cost =  500, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x75, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_MAGIC_RERAISE] = {
        .jp_cost =  800, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x55, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_MAGIC_REGEN] = {
        .jp_cost =  300, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x91, .flags_2 = 0x55, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_MAGIC_PROTECT] = {
        .jp_cost =   70, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x55, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_MAGIC_PROTECT_2] = {
        .jp_cost =  500, .learn_rate =  10, .type_flags = 0x61,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x15, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_MAGIC_SHELL] = {
        .jp_cost =   70, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x55, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_MAGIC_SHELL_2] = {
        .jp_cost =  500, .learn_rate =  10, .type_flags = 0x61,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x15, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_MAGIC_WALL] = {
        .jp_cost =  380, .learn_rate =  20, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x55, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_MAGIC_ESUNA] = {
        .jp_cost =  280, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x55, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_MAGIC_HOLY] = {
        .jp_cost =  600, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BLACK_MAGIC_FIRE] = {
        .jp_cost =   50, .learn_rate =  90, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BLACK_MAGIC_FIRE_2] = {
        .jp_cost =  200, .learn_rate =  65, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BLACK_MAGIC_FIRE_3] = {
        .jp_cost =  480, .learn_rate =  40, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BLACK_MAGIC_FIRE_4] = {
        .jp_cost =  850, .learn_rate =  30, .type_flags = 0x61,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BLACK_MAGIC_BOLT] = {
        .jp_cost =   50, .learn_rate =  90, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BLACK_MAGIC_BOLT_2] = {
        .jp_cost =  200, .learn_rate =  75, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BLACK_MAGIC_BOLT_3] = {
        .jp_cost =  480, .learn_rate =  55, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BLACK_MAGIC_BOLT_4] = {
        .jp_cost =  850, .learn_rate =  30, .type_flags = 0x61,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BLACK_MAGIC_ICE] = {
        .jp_cost =   50, .learn_rate =  90, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BLACK_MAGIC_ICE_2] = {
        .jp_cost =  200, .learn_rate =  85, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BLACK_MAGIC_ICE_3] = {
        .jp_cost =  480, .learn_rate =  70, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BLACK_MAGIC_ICE_4] = {
        .jp_cost =  850, .learn_rate =  30, .type_flags = 0x61,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BLACK_MAGIC_POISON] = {
        .jp_cost =  150, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BLACK_MAGIC_FROG] = {
        .jp_cost =  500, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x30, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BLACK_MAGIC_DEATH] = {
        .jp_cost =  600, .learn_rate =  20, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x75, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BLACK_MAGIC_FLARE] = {
        .jp_cost =  900, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TIME_MAGIC_HASTE] = {
        .jp_cost =  100, .learn_rate =  80, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x55, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TIME_MAGIC_HASTE_2] = {
        .jp_cost =  550, .learn_rate =  20, .type_flags = 0x61,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x15, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TIME_MAGIC_SLOW] = {
        .jp_cost =   80, .learn_rate =  80, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TIME_MAGIC_SLOW_2] = {
        .jp_cost =  520, .learn_rate =  20, .type_flags = 0x61,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TIME_MAGIC_STOP] = {
        .jp_cost =  330, .learn_rate =  40, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TIME_MAGIC_DONT_MOVE] = {
        .jp_cost =  100, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TIME_MAGIC_FLOAT] = {
        .jp_cost =  200, .learn_rate =  40, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x55, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TIME_MAGIC_REFLECT] = {
        .jp_cost =  300, .learn_rate =  70, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x55, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ALTIMA_ARCH_ANGEL_TELEPORT_ARRIVAL] = {
        .jp_cost =    0, .learn_rate =   0, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_TIME_MAGIC_QUICK] = {
        .jp_cost =  800, .learn_rate =  10, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x09, .flags_2 = 0x55, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TIME_MAGIC_DEMI] = {
        .jp_cost =  250, .learn_rate =  75, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TIME_MAGIC_DEMI_2] = {
        .jp_cost =  550, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TIME_MAGIC_METEOR] = {
        .jp_cost = 1500, .learn_rate =  30, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [45] = {
        .jp_cost =    0, .learn_rate =   0, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_YIN_YANG_MAGIC_BLIND] = {
        .jp_cost =  100, .learn_rate =  80, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_YIN_YANG_MAGIC_SPELL_ABSORB] = {
        .jp_cost =  200, .learn_rate =  20, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x42, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_YIN_YANG_MAGIC_LIFE_DRAIN] = {
        .jp_cost =  350, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x35, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_YIN_YANG_MAGIC_PRAY_FAITH] = {
        .jp_cost =  400, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x10, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_YIN_YANG_MAGIC_DOUBT_FAITH] = {
        .jp_cost =  400, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x10, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_YIN_YANG_MAGIC_ZOMBIE] = {
        .jp_cost =  300, .learn_rate =  20, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_YIN_YANG_MAGIC_SILENCE_SONG] = {
        .jp_cost =  170, .learn_rate =  70, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_YIN_YANG_MAGIC_BLIND_RAGE] = {
        .jp_cost =  400, .learn_rate =  40, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x10, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_YIN_YANG_MAGIC_FOXBIRD] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x1a, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_YIN_YANG_MAGIC_CONFUSION_SONG] = {
        .jp_cost =  400, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_YIN_YANG_MAGIC_DISPEL_MAGIC] = {
        .jp_cost =  700, .learn_rate =  30, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x22, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_YIN_YANG_MAGIC_PARALYZE] = {
        .jp_cost =  100, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_YIN_YANG_MAGIC_SLEEP] = {
        .jp_cost =  350, .learn_rate =  70, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_YIN_YANG_MAGIC_PETRIFY] = {
        .jp_cost =  580, .learn_rate =  20, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_SUMMON_MAGIC_MOOGLE] = {
        .jp_cost =  110, .learn_rate =  90, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x81, .flags_2 = 0x35, .flags_3 = 0x00, .flags_4 = 0xc0 },
    },
    [ABILITY_ID_SUMMON_MAGIC_SHIVA] = {
        .jp_cost =  200, .learn_rate =  70, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_SUMMON_MAGIC_RAMUH] = {
        .jp_cost =  200, .learn_rate =  75, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_SUMMON_MAGIC_IFRIT] = {
        .jp_cost =  200, .learn_rate =  80, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_SUMMON_MAGIC_TITAN] = {
        .jp_cost =  220, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_SUMMON_MAGIC_GOLEM] = {
        .jp_cost =  500, .learn_rate =  10, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x08, .flags_2 = 0x09, .flags_3 = 0x00, .flags_4 = 0xc0 },
    },
    [ABILITY_ID_SUMMON_MAGIC_CARBUNKLE] = {
        .jp_cost =  350, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x15, .flags_3 = 0x00, .flags_4 = 0xc0 },
    },
    [ABILITY_ID_SUMMON_MAGIC_BAHAMUT] = {
        .jp_cost = 1200, .learn_rate =  20, .type_flags = 0x61,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_SUMMON_MAGIC_ODIN] = {
        .jp_cost =  900, .learn_rate =  20, .type_flags = 0x61,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_SUMMON_MAGIC_LEVIATHAN] = {
        .jp_cost =  850, .learn_rate =  40, .type_flags = 0x61,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_SUMMON_MAGIC_SALAMANDER] = {
        .jp_cost =  820, .learn_rate =  30, .type_flags = 0x61,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_SUMMON_MAGIC_SILF] = {
        .jp_cost =  400, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xc0 },
    },
    [ABILITY_ID_SUMMON_MAGIC_FAIRY] = {
        .jp_cost =  400, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x81, .flags_2 = 0x35, .flags_3 = 0x00, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_SUMMON_MAGIC_LICH] = {
        .jp_cost =  600, .learn_rate =  30, .type_flags = 0x61,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_SUMMON_MAGIC_CYCLOPS] = {
        .jp_cost = 1000, .learn_rate =  20, .type_flags = 0x61,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_SUMMON_MAGIC_ZODIAC] = {
        .jp_cost = 9999, .learn_rate =  90, .type_flags = 0xe1,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_DRAW_OUT_ASURA] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_DRAW_OUT_KOUTETSU] = {
        .jp_cost =  180, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_DRAW_OUT_BIZEN_BOAT] = {
        .jp_cost =  260, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x42, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_DRAW_OUT_MURASAME] = {
        .jp_cost =  340, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x81, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0xc0 },
    },
    [ABILITY_ID_DRAW_OUT_HEAVENS_CLOUD] = {
        .jp_cost =  420, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_DRAW_OUT_KIYOMORI] = {
        .jp_cost =  500, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0xc0 },
    },
    [ABILITY_ID_DRAW_OUT_MURAMASA] = {
        .jp_cost =  580, .learn_rate =  30, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_DRAW_OUT_KIKUICHIMOJI] = {
        .jp_cost =  660, .learn_rate =  40, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x22, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_DRAW_OUT_MASAMUNE] = {
        .jp_cost =  740, .learn_rate =  20, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0xc0 },
    },
    [ABILITY_ID_DRAW_OUT_CHIRIJIRADEN] = {
        .jp_cost =  820, .learn_rate =  10, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_SONG_ANGEL_SONG] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x41, .flags_2 = 0x80, .flags_3 = 0x00, .flags_4 = 0xc0 },
    },
    [ABILITY_ID_SONG_LIFE_SONG] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x81, .flags_2 = 0x80, .flags_3 = 0x00, .flags_4 = 0xc0 },
    },
    [ABILITY_ID_SONG_CHEER_SONG] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x09, .flags_2 = 0x80, .flags_3 = 0x00, .flags_4 = 0xc0 },
    },
    [ABILITY_ID_SONG_BATTLE_SONG] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x09, .flags_2 = 0x80, .flags_3 = 0x00, .flags_4 = 0xc0 },
    },
    [ABILITY_ID_SONG_MAGIC_SONG] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x09, .flags_2 = 0x80, .flags_3 = 0x00, .flags_4 = 0xc0 },
    },
    [ABILITY_ID_SONG_NAMELESS_SONG] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x88, .flags_3 = 0x00, .flags_4 = 0xc0 },
    },
    [ABILITY_ID_SONG_LAST_SONG] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x09, .flags_2 = 0x80, .flags_3 = 0x00, .flags_4 = 0xc0 },
    },
    [ABILITY_ID_DANCE_WITCH_HUNT] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x42, .flags_2 = 0x80, .flags_3 = 0x00, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_DANCE_WIZNAIBUS] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x80, .flags_3 = 0x00, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_DANCE_SLOW_DANCE] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x80, .flags_3 = 0x00, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_DANCE_POLKA_POLKA] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x80, .flags_3 = 0x00, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_DANCE_DISILLUSION] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x80, .flags_3 = 0x00, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_DANCE_NAMELESS_DANCE] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x88, .flags_3 = 0x00, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_DANCE_LAST_DANCE] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x80, .flags_3 = 0x00, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_PUNCH_ART_SPIN_FIST] = {
        .jp_cost =  150, .learn_rate =  90, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_PUNCH_ART_REPEATING_FIST] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_PUNCH_ART_WAVE_FIST] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_PUNCH_ART_EARTH_SLASH] = {
        .jp_cost =  600, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x21, .flags_4 = 0x81 },
    },
    [ABILITY_ID_PUNCH_ART_SECRET_FIST] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_PUNCH_ART_STIGMA_MAGIC] = {
        .jp_cost =  200, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_PUNCH_ART_CHAKRA] = {
        .jp_cost =  350, .learn_rate =  70, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0xc1, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_PUNCH_ART_REVIVE] = {
        .jp_cost =  500, .learn_rate =  30, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x20, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_STEAL_GIL_TAKING] = {
        .jp_cost =   10, .learn_rate =  90, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x61 },
    },
    [ABILITY_ID_STEAL_HEART] = {
        .jp_cost =  150, .learn_rate =  40, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_STEAL_HELMET] = {
        .jp_cost =  350, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x86, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_STEAL_ARMOR] = {
        .jp_cost =  450, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x86, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_STEAL_SHIELD] = {
        .jp_cost =  350, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x06, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_STEAL_WEAPON] = {
        .jp_cost =  600, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x06, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_STEAL_ACCESSORY] = {
        .jp_cost =  500, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x06, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_STEAL_EXP] = {
        .jp_cost =  250, .learn_rate =  55, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x02, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x41 },
    },
    [ABILITY_ID_TALK_INVITATION] = {
        .jp_cost =  100, .learn_rate =  80, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x01, .flags_3 = 0x00, .flags_4 = 0x20 },
    },
    [ABILITY_ID_TALK_PERSUADE] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x01, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TALK_PRAISE] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x09, .flags_2 = 0x01, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TALK_THREATEN] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x01, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TALK_PREACH] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x08, .flags_2 = 0x01, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TALK_SOLUTION] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x08, .flags_2 = 0x01, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TALK_DEATH_SENTENCE] = {
        .jp_cost =  500, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x01, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TALK_NEGOTIATE] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x01, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_TALK_INSULT] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x01, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TALK_MIMIC_DARAVON] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x01, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ELEMENTAL_PITFALL] = {
        .jp_cost =  150, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ELEMENTAL_WATER_BALL] = {
        .jp_cost =  150, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ELEMENTAL_HELL_IVY] = {
        .jp_cost =  150, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ELEMENTAL_CARVE_MODEL] = {
        .jp_cost =  150, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ELEMENTAL_LOCAL_QUAKE] = {
        .jp_cost =  150, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ELEMENTAL_KAMAITACHI] = {
        .jp_cost =  150, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ELEMENTAL_DEMON_FIRE] = {
        .jp_cost =  150, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ELEMENTAL_QUICKSAND] = {
        .jp_cost =  150, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ELEMENTAL_SAND_STORM] = {
        .jp_cost =  150, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ELEMENTAL_BLIZZARD] = {
        .jp_cost =  150, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ELEMENTAL_GUSTY_WIND] = {
        .jp_cost =  150, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ELEMENTAL_LAVA_BALL] = {
        .jp_cost =  150, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BATTLE_SKILL_HEAD_BREAK] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x86, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_BATTLE_SKILL_ARMOR_BREAK] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x86, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_BATTLE_SKILL_SHIELD_BREAK] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x06, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_BATTLE_SKILL_WEAPON_BREAK] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x06, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_BATTLE_SKILL_MAGIC_BREAK] = {
        .jp_cost =  250, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x42, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_BATTLE_SKILL_SPEED_BREAK] = {
        .jp_cost =  250, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_BATTLE_SKILL_POWER_BREAK] = {
        .jp_cost =  250, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_BATTLE_SKILL_MIND_BREAK] = {
        .jp_cost =  250, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_BASIC_SKILL_ACCUMULATE] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x09, .flags_2 = 0x80, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BASIC_SKILL_DASH] = {
        .jp_cost =   80, .learn_rate =  90, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_BASIC_SKILL_THROW_STONE] = {
        .jp_cost =   90, .learn_rate =  80, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x41, .flags_4 = 0x81 },
    },
    [ABILITY_ID_BASIC_SKILL_HEAL] = {
        .jp_cost =  150, .learn_rate =  70, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_GUTS_YELL] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x09, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_GUTS_CHEER_UP] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x09, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_GUTS_WISH] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x81, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_GUTS_SCREAM] = {
        .jp_cost =  500, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x09, .flags_2 = 0x80, .flags_3 = 0x00, .flags_4 = 0x40 },
    },
    [ABILITY_ID_GUTS_ULTIMA] = {
        .jp_cost = 9999, .learn_rate = 100, .type_flags = 0xe1,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_HOLY_SWORD_STASIS_SWORD] = {
        .jp_cost =  100, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_HOLY_SWORD_SPLIT_PUNCH] = {
        .jp_cost =  400, .learn_rate =  80, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_HOLY_SWORD_CRUSH_PUNCH] = {
        .jp_cost =  500, .learn_rate =  70, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_HOLY_SWORD_LIGHTNING_STAB] = {
        .jp_cost =  700, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_HOLY_SWORD_HOLY_EXPLOSION] = {
        .jp_cost =  800, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x21, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MIGHTY_SWORD_SHELLBUST_STAB] = {
        .jp_cost =  200, .learn_rate =  90, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x86, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MIGHTY_SWORD_BLASTAR_PUNCH] = {
        .jp_cost =  400, .learn_rate =  80, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x86, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MIGHTY_SWORD_HELLCRY_PUNCH] = {
        .jp_cost =  500, .learn_rate =  70, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x06, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MIGHTY_SWORD_ICEWOLF_BITE] = {
        .jp_cost =  800, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x06, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_DARK_SWORD] = {
        .jp_cost =  500, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x42, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_DARK_SWORD_NIGHT_SWORD] = {
        .jp_cost =  100, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ALL_MAGIC_DARK_HOLY] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_HOLY_MAGIC_DEATHSPELL_2] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x15, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_STARRY_HEAVEN_GALAXY_STOP] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x80, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_TRUTH_HEAVEN_THUNDER] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x09, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TRUTH_ASURA] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x09, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TRUTH_DIAMOND_SWORD] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x09, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TRUTH_HYDRAGON_PIT] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x09, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TRUTH_SPACE_STORAGE] = {
        .jp_cost =  500, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x09, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_TRUTH_SKY_DEMON] = {
        .jp_cost =  600, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x09, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_UN_TRUTH_HEAVEN_BOLTBACK] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x09, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_UN_TRUTH_ASURA_BACK] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x09, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_UN_TRUTH_DIAMOND_SWORD_BACK] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x09, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_UN_TRUTH_DRAGON_PIT_BACK] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x09, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_UN_TRUTH_SPACE_STORAGE_BACK] = {
        .jp_cost =  500, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x09, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_UN_TRUTH_SKY_DEMON_BACK] = {
        .jp_cost =  600, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x09, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_USE_HAND_SEAL] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x22, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_USE_HAND_SHADOW_STITCH] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_USE_HAND_STOP_BRACELET] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_ALTIMA_HOLY_ANGEL_TELEPORT_ARRIVAL] = {
        .jp_cost =    0, .learn_rate =   0, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_BYBLOS_SHOCK] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BYBLOS_DIFFERENCE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_FEAR_SEAL] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_FEAR_CHICKEN_RACE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_HOLD_TIGHT] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_FEAR_DARKNESS] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_FEAR_LOSE_VOICE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_FEAR_LOSS] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_FEAR_SPELL] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_FEAR_NIGHTMARE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_FEAR_DEATH_COLD] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_DESTROY_SWORD_MAGIC_RUIN] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x42, .flags_2 = 0x04, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_DESTROY_SWORD_SPEED_RUIN] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x04, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_DESTROY_SWORD_POWER_RUIN] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x04, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_DESTROY_SWORD_MIND_RUIN] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x04, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BLOOD_SUCK] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_USE_HAND_ALLURE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_IMPURE_BIO_DARKNESS] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_IMPURE_BIO_POISON] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_IMPURE_BIO_OIL] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_IMPURE_BIO_2_FROG] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_IMPURE_BIO_2_SLOW] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_IMPURE_BIO_2_SILENCE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_IMPURE_BIO_2_PETRIFY] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_IMPURE_BIO_3_UNDEAD] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ALL_MAGIC_BIO_3_DEAD] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_IMPURE_BIO_3_PETRIFY] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_HOLY_MAGIC_MBARRIER] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x11, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_SNIPE_LEG_AIM] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_SNIPE_ARM_AIM] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_SNIPE_SEAL_EVIL] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_DIMENSION_MAGIC_MELT] = {
        .jp_cost = 9999, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_DIMENSION_MAGIC_TORNADO] = {
        .jp_cost = 9999, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ALL_MAGIC_QUAKE] = {
        .jp_cost = 9999, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ALTIMA_HOLY_ANGEL_TELEPORT_DEPARTURE] = {
        .jp_cost =    0, .learn_rate =   0, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_ALTIMA_ARCH_ANGEL_TELEPORT_DEPARTURE] = {
        .jp_cost =    0, .learn_rate =   0, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_JA_MAGIC_TOAD_2] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_JA_MAGIC_GRAVI_2] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_JA_MAGIC_FLARE_2] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_JA_MAGIC_BLIND_2] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_MONSTER_GRENADE_SMALL_BOMB] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_EXPLOSIVE_SMALL_BOMB] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_JA_MAGIC_CONFUSE_2] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_JA_MAGIC_SLEEP_2] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_ULTIMATE_MAGIC_ULTIMA] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_COMPLETE_MAGIC_ALL_ULTIMA] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x1d, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_SATURATION_MUTE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x42, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_SATURATION_DESPAIR_2] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x22, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_SATURATION_RETURN_2] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_MAGIC_SWORD_BLIND] = {
        .jp_cost =   50, .learn_rate =  60, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x04, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MAGIC_SWORD_ASPEL] = {
        .jp_cost =  100, .learn_rate =  62, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x42, .flags_2 = 0x04, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_AID_DRAIN] = {
        .jp_cost =  180, .learn_rate =  64, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x24, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MAGIC_SWORD_FAITH] = {
        .jp_cost =  200, .learn_rate =  66, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x10, .flags_2 = 0x04, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MAGIC_SWORD_INNOCENT] = {
        .jp_cost =  200, .learn_rate =  68, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x10, .flags_2 = 0x04, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MAGIC_SWORD_ZOMBIE] = {
        .jp_cost =  150, .learn_rate =  70, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x04, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_AID_SILENCE] = {
        .jp_cost =   90, .learn_rate =  72, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x04, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MAGIC_SWORD_BERSERK] = {
        .jp_cost =  200, .learn_rate =  74, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x04, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MAGIC_SWORD_CHICKEN] = {
        .jp_cost =  500, .learn_rate =  76, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x04, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_AID_CONFUSE] = {
        .jp_cost =  200, .learn_rate =  78, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x04, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MAGIC_SWORD_DESPAIR] = {
        .jp_cost =  300, .learn_rate =  80, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x22, .flags_2 = 0x04, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_AID_DONT_ACT] = {
        .jp_cost =   50, .learn_rate =  82, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x04, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WHITE_AID_SLEEP] = {
        .jp_cost =  170, .learn_rate =  84, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x04, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MAGIC_SWORD_BREAK] = {
        .jp_cost =  300, .learn_rate =  86, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x04, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_DRAGON_ICE_BRACELET] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x52, .flags_4 = 0x80 },
    },
    [ABILITY_ID_DRAGON_FIRE_BRACELET] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x52, .flags_4 = 0x80 },
    },
    [ABILITY_ID_DRAGON_THUNDER_BRACELET] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x52, .flags_4 = 0x80 },
    },
    [ABILITY_ID_DRAGON_TAME] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x20 },
    },
    [ABILITY_ID_DRAGON_CARE] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_DRAGON_POWER_UP] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x09, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_DRAGON_LEVEL_UP] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x09, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_DRAGON_HOLY_BRACELET] = {
        .jp_cost =  900, .learn_rate =  50, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x08, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MAGIC_SWORD_SHOCK] = {
        .jp_cost =  600, .learn_rate =  10, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_LIMIT_BRAVER] = {
        .jp_cost =  150, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_LIMIT_CROSS_SLASH] = {
        .jp_cost =  200, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_LIMIT_BLADE_BEAM] = {
        .jp_cost =  250, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_LIMIT_CLIMHAZZARD] = {
        .jp_cost =  450, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_LIMIT_METEORAIN] = {
        .jp_cost =  560, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_LIMIT_FINISH_TOUCH] = {
        .jp_cost =  670, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_LIMIT_OMNISLASH] = {
        .jp_cost =  900, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x06, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_LIMIT_CHERRY_BLOSSOM] = {
        .jp_cost = 1200, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_CHOCOBO_CHOCO_ATTACK] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_BLACK_CHOCOBO_CHOCO_BALL] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_BLACK_CHOCOBO_CHOCO_METEOR] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_CHOCOBO_CHOCO_ESUNA] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_CHOCOBO_CHOCO_CURE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x81, .flags_2 = 0x20, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_GOBLIN_TACKLE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_GOBLIN_PUNCH] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_BLACK_GOBLIN_TURN_PUNCH] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_GOBLIN_EYE_GOUGE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_GOBBLEDEGUCK_MUTILATE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x22, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_BOMB_BITE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_BOMB_SMALL_BOMB] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_BOMB_SELF_DESTRUCT] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_GRENADE_FLAME_ATTACK] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_EXPLOSIVE_SPARK] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_RED_PANTHER_SCRATCH] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_RED_PANTHER_CAT_KICK] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_CUAR_BLASTER] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x02, .flags_3 = 0x42, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_RED_PANTHER_POISON_NAIL] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_VAMPIRE_BLOOD_SUCK] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x02, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_PISCO_DEMON_TENTACLE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_PISCO_DEMON_BLACK_INK] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x02, .flags_3 = 0x51, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_SQUIDLARKIN_ODD_SOUNDWAVE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x22, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_SQUIDLARKIN_MIND_BLAST] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_MINDFLARE_LEVEL_BLAST] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_SKELETON_KNIFE_HAND] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_SKELETON_THUNDER_SOUL] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x41, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_SKELETON_AQUA_SOUL] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x41, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_BONE_SNATCH_ICE_SOUL] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x41, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_LIVING_BONE_WIND_SOUL] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x41, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_GHOUL_THROW_SPIRIT] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x41, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_REVNANT_ZOMBIE_TOUCH] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_GHOUL_SLEEP_TOUCH] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_GUST_DRAIN_TOUCH] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x22, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_GHOUL_GREASE_TOUCH] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_FLOTIBALL_WING_ATTACK] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_AHRIMAN_LOOK_OF_DEVIL] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x02, .flags_3 = 0x41, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_FLOTIBALL_LOOK_OF_FRIGHT] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x02, .flags_3 = 0x42, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_PLAGUE_CIRCLE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x42, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_AHRIMAN_DEATH_SENTENCE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x01, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_JURAVIS_SCRATCH_UP] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_STEEL_HAWK_BEAK] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_STEEL_HAWK_SHINE_LOVER] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x01 },
    },
    [ABILITY_ID_MONSTER_JURAVIS_FEATHER_BOMB] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_COCATORIS_BEAKING] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x02, .flags_3 = 0x02, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_URIBO_STRAIGHT_DASH] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_PORKY_NOSE_BRACELET] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0xa1 },
    },
    [ABILITY_ID_MONSTER_URIBO_OINK] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x20, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_PORKY_POOH] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_WILDBOW_PLEASE_EAT] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x09, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_WOODMAN_LEAF_DANCE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_WOODMAN_PROTECT_SPIRIT] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_TRENT_CLAM_SPIRIT] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_TRENT_SPIRIT_OF_LIFE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x81, .flags_2 = 0x20, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_TAIJU_MAGIC_SPIRIT] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x41, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_BULL_DEMON_SHAKE_OFF] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_MINITAURUS_WAVE_AROUND] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_SACRED_MIMIC_TITAN] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_BULL_DEMON_GATHER_POWER] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x09, .flags_2 = 0x80, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_MINITAURUS_BLOW_FIRE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x52, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_MORBOL_TENTACLE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_MORBOL_LICK] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x11, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_OCHU_GOO] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x22, .flags_2 = 0x02, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_MORBOL_BAD_BRACELET] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x22, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_GREAT_MORBOL_MOLDBALL_VIRUS] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x0a, .flags_2 = 0x02, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_BEHEMOTH_STAB_UP] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_BEHEMOTH_SUDDEN_CRY] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_NIGHT_MAGIC_HURRICANE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_NIGHT_MAGIC_ULMAGUEST] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_DARK_MAGIC_GIGA_FLARE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_DRAGON_DASH] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MONSTER_DRAGON_TAIL_SWING] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_BREATH_ICE_BRACELET] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x52, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BREATH_FIRE_BRACELET] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x52, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BREATH_THUNDER_BRACELET] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x52, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_HYUDRA_TRIPLE_ATTACK] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x09, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_HYUDRA_TRIPLE_BRACELET] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x06, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_HYDRA_TRIPLE_THUNDER] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x08, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_HYDRA_TRIPLE_FLAME] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x08, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_MONSTER_TIAMAT_DARK_WHISPER] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x08, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_DARK_CLOUD_SNAKE_CARRIER] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x02, .flags_3 = 0x01, .flags_4 = 0x80 },
    },
    [ABILITY_ID_DARK_CLOUD_POISON_FROG] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_PHANTOM_MIDGAR_SWARM] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x11, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_DARK_MAGIC_LIFEBREAK] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x10, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_NIGHT_MAGIC_NANOFLARE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x10, .flags_3 = 0x02, .flags_4 = 0x80 },
    },
    [ABILITY_ID_CHAOS_GRAND_CROSS] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x10, .flags_3 = 0x00, .flags_4 = 0xa0 },
    },
    [ABILITY_ID_WORK_DESTROY] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WORK_COMPRESS] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WORK_DISPOSE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_WORK_CRUSH] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x41,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BYBLOS_ENERGY] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x01,
        .ai_flags = { .flags_1 = 0x81, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_BYBLOS_PARASITE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x01,
        .ai_flags = { .flags_1 = 0x12, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [357] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x01,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [358] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x01,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [359] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x01,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [360] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x01,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [361] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x01,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [362] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x01,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [363] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x01,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [364] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x01,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [365] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x01,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [366] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x01,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_FROG_ATTACK] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x01,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x01, .flags_4 = 0x81 },
    },
    [ABILITY_ID_ITEM_POTION] = {
        .jp_cost =   30, .learn_rate = 100, .type_flags = 0x42,
        .ai_flags = { .flags_1 = 0x81, .flags_2 = 0x20, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ITEM_HI_POTION] = {
        .jp_cost =  200, .learn_rate =  70, .type_flags = 0x42,
        .ai_flags = { .flags_1 = 0x81, .flags_2 = 0x20, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ITEM_X_POTION] = {
        .jp_cost =  300, .learn_rate =  45, .type_flags = 0x42,
        .ai_flags = { .flags_1 = 0x81, .flags_2 = 0x20, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ITEM_ETHER] = {
        .jp_cost =  300, .learn_rate =  25, .type_flags = 0x42,
        .ai_flags = { .flags_1 = 0x41, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ITEM_HI_ETHER] = {
        .jp_cost =  400, .learn_rate =  10, .type_flags = 0x42,
        .ai_flags = { .flags_1 = 0x41, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ITEM_ELIXIR] = {
        .jp_cost =  900, .learn_rate =   5, .type_flags = 0x42,
        .ai_flags = { .flags_1 = 0xc1, .flags_2 = 0x20, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ITEM_ANTIDOTE] = {
        .jp_cost =   70, .learn_rate =  65, .type_flags = 0x42,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ITEM_EYE_DROP] = {
        .jp_cost =   80, .learn_rate =  35, .type_flags = 0x42,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ITEM_ECHO_GRASS] = {
        .jp_cost =  120, .learn_rate =  35, .type_flags = 0x42,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ITEM_MAIDENS_KISS] = {
        .jp_cost =  200, .learn_rate =  35, .type_flags = 0x42,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ITEM_SOFT] = {
        .jp_cost =  250, .learn_rate =  35, .type_flags = 0x42,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ITEM_HOLY_WATER] = {
        .jp_cost =  400, .learn_rate =  10, .type_flags = 0x42,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ITEM_REMEDY] = {
        .jp_cost =  700, .learn_rate =  70, .type_flags = 0x42,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_ITEM_PHOENIX_DOWN] = {
        .jp_cost =   90, .learn_rate =  60, .type_flags = 0x42,
        .ai_flags = { .flags_1 = 0x21, .flags_2 = 0x20, .flags_3 = 0x00, .flags_4 = 0x80 },
    },
    [ABILITY_ID_THROW_SHURIKEN] = {
        .jp_cost =   50, .learn_rate =  90, .type_flags = 0x03,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_THROW_KNIFE] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x03,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_THROW_SWORD] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x03,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_THROW_HAMMER] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x03,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_THROW_KATANA] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x03,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_THROW_NINJA_SWORD] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x03,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_THROW_AXE] = {
        .jp_cost =  120, .learn_rate =  50, .type_flags = 0x03,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_THROW_SPEAR] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x03,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_THROW_STICK] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x03,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_THROW_KNIGHT_SWORD] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x03,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_THROW_DICTIONARY] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x03,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_THROW_BALL] = {
        .jp_cost =   70, .learn_rate =  50, .type_flags = 0x03,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_JUMP_LEVEL_2] = {
        .jp_cost =  150, .learn_rate =  50, .type_flags = 0x04,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_JUMP_LEVEL_3] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x04,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_JUMP_LEVEL_4] = {
        .jp_cost =  450, .learn_rate =  50, .type_flags = 0x04,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_JUMP_LEVEL_5] = {
        .jp_cost =  600, .learn_rate =  50, .type_flags = 0x04,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_JUMP_LEVEL_8] = {
        .jp_cost =  900, .learn_rate =  50, .type_flags = 0x04,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_JUMP_VERTICAL_2] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x04,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_JUMP_VERTICAL_3] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x04,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_JUMP_VERTICAL_4] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x04,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_JUMP_VERTICAL_5] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x04,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_JUMP_VERTICAL_6] = {
        .jp_cost =  500, .learn_rate =  50, .type_flags = 0x04,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_JUMP_VERTICAL_7] = {
        .jp_cost =  600, .learn_rate =  50, .type_flags = 0x04,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_JUMP_VERTICAL_8] = {
        .jp_cost =  900, .learn_rate =  50, .type_flags = 0x04,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_CHARGE_PLUS_1] = {
        .jp_cost =  100, .learn_rate =  70, .type_flags = 0x45,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_CHARGE_PLUS_2] = {
        .jp_cost =  150, .learn_rate =  50, .type_flags = 0x45,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_CHARGE_PLUS_3] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x45,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_CHARGE_PLUS_4] = {
        .jp_cost =  250, .learn_rate =  50, .type_flags = 0x45,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_CHARGE_PLUS_5] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x45,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_CHARGE_PLUS_7] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x45,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_CHARGE_PLUS_10] = {
        .jp_cost =  600, .learn_rate =  50, .type_flags = 0x45,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_CHARGE_PLUS_20] = {
        .jp_cost = 1000, .learn_rate =  50, .type_flags = 0x45,
        .ai_flags = { .flags_1 = 0x82, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x81 },
    },
    [ABILITY_ID_MATH_CT] = {
        .jp_cost =  250, .learn_rate =  40, .type_flags = 0x06,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MATH_LEVEL] = {
        .jp_cost =  350, .learn_rate =  45, .type_flags = 0x06,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MATH_EXP] = {
        .jp_cost =  200, .learn_rate =  55, .type_flags = 0x06,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MATH_HEIGHT] = {
        .jp_cost =  250, .learn_rate =  60, .type_flags = 0x06,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MATH_PRIME_NUMBER] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x06,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MATH_5] = {
        .jp_cost =  200, .learn_rate =  55, .type_flags = 0x06,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MATH_4] = {
        .jp_cost =  400, .learn_rate =  65, .type_flags = 0x06,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MATH_3] = {
        .jp_cost =  600, .learn_rate =  70, .type_flags = 0x06,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_PA_SAVE] = {
        .jp_cost =  550, .learn_rate =  50, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_MA_SAVE] = {
        .jp_cost =  450, .learn_rate =  50, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_SPEED_SAVE] = {
        .jp_cost =  800, .learn_rate =  50, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_SUNKEN_STATE] = {
        .jp_cost =  900, .learn_rate =  10, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_CAUTION] = {
        .jp_cost =  200, .learn_rate =  10, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_DRAGON_SPIRIT] = {
        .jp_cost =  560, .learn_rate =  50, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_REGENERATOR] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_BRAVE_UP] = {
        .jp_cost =  500, .learn_rate =  45, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_FAITH_UP] = {
        .jp_cost =  500, .learn_rate =  45, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_HP_RESTORE] = {
        .jp_cost =  500, .learn_rate =  50, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_MP_RESTORE] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_CRITICAL_QUICK] = {
        .jp_cost =  700, .learn_rate =  30, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_MEATBONE_SLASH] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_COUNTER_MAGIC] = {
        .jp_cost =  800, .learn_rate =  50, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_COUNTER_TACKLE] = {
        .jp_cost =  180, .learn_rate =  50, .type_flags = 0x07,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_COUNTER_FLOOD] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_ABSORB_USED_MP] = {
        .jp_cost =  250, .learn_rate =  50, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_GILGAME_HEART] = {
        .jp_cost =  200, .learn_rate =  20, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_REFLECT] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x07,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_AUTO_POTION] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_COUNTER] = {
        .jp_cost =  300, .learn_rate =  80, .type_flags = 0x07,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [443] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_DISTRIBUTE] = {
        .jp_cost =  200, .learn_rate =  40, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_MP_SWITCH] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_DAMAGE_SPLIT] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_WEAPON_GUARD] = {
        .jp_cost =  200, .learn_rate =  60, .type_flags = 0x07,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_FINGER_GUARD] = {
        .jp_cost =  300, .learn_rate =  40, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_ABANDON] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x07,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_CATCH] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_BLADE_GRASP] = {
        .jp_cost =  700, .learn_rate =  50, .type_flags = 0x07,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_ARROW_GUARD] = {
        .jp_cost =  450, .learn_rate =  50, .type_flags = 0x07,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_REACTION_HAMEDO] = {
        .jp_cost = 1200, .learn_rate =  50, .type_flags = 0x47,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_EQUIP_ARMOR] = {
        .jp_cost =  500, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_EQUIP_SHIELD] = {
        .jp_cost =  250, .learn_rate =  45, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_EQUIP_SWORD] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_EQUIP_KNIFE] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_EQUIP_CROSSBOW] = {
        .jp_cost =  350, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_EQUIP_SPEAR] = {
        .jp_cost =  400, .learn_rate =  10, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_EQUIP_AXE] = {
        .jp_cost =  170, .learn_rate =   5, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_EQUIP_GUN] = {
        .jp_cost =  750, .learn_rate =  25, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_HALF_OF_MP] = {
        .jp_cost =  900, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_GAINED_JP_UP] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_GAINED_EXP_UP] = {
        .jp_cost =  350, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_ATTACK_UP] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_DEFENSE_UP] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_MAGIC_ATTACK_UP] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_MAGIC_DEFEND_UP] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_CONCENTRATE] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_TRAIN] = {
        .jp_cost =  450, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_SECRET_HUNT] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_MARTIAL_ARTS] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_MONSTER_TALK] = {
        .jp_cost =  100, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_THROW_ITEM] = {
        .jp_cost =  350, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_MAINTENANCE] = {
        .jp_cost =  250, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_TWO_HANDS] = {
        .jp_cost =  900, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_TWO_SWORDS] = {
        .jp_cost =  900, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_MONSTER_SKILL] = {
        .jp_cost =  200, .learn_rate =  55, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_DEFEND] = {
        .jp_cost =   50, .learn_rate =  35, .type_flags = 0x48,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_EQUIP_CHANGE] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [481] = {
        .jp_cost =    0, .learn_rate =   0, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_SHORT_CHARGE] = {
        .jp_cost =  800, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_SUPPORT_NON_CHARGE] = {
        .jp_cost = 3000, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [484] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [485] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x08,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_MOVE_PLUS_1] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_MOVE_PLUS_2] = {
        .jp_cost =  520, .learn_rate =  42, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_MOVE_PLUS_3] = {
        .jp_cost = 1000, .learn_rate =  32, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_JUMP_PLUS_1] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_JUMP_PLUS_2] = {
        .jp_cost =  480, .learn_rate =  45, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_JUMP_PLUS_3] = {
        .jp_cost = 1000, .learn_rate =  32, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_IGNORE_HEIGHT] = {
        .jp_cost =  700, .learn_rate =  50, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_MOVE_HP_UP] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_MOVE_MP_UP] = {
        .jp_cost =  350, .learn_rate =  50, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_MOVE_GET_EXP] = {
        .jp_cost =  400, .learn_rate =  50, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_MOVE_GET_JP] = {
        .jp_cost =  360, .learn_rate =  50, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [497] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_TELEPORT] = {
        .jp_cost =  600, .learn_rate =  50, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_TELEPORT_2] = {
        .jp_cost =    0, .learn_rate = 100, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_ANY_WEATHER] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_ANY_GROUND] = {
        .jp_cost =  220, .learn_rate =  50, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_MOVE_IN_WATER] = {
        .jp_cost =  420, .learn_rate =  50, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_WALK_ON_WATER] = {
        .jp_cost =  300, .learn_rate =  50, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_MOVE_ON_LAVA] = {
        .jp_cost =  150, .learn_rate =  30, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_MOVE_UNDERWATER] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_FLOAT] = {
        .jp_cost =  540, .learn_rate =  50, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_FLY] = {
        .jp_cost = 1200, .learn_rate =  50, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_SILENT_WALK] = {
        .jp_cost =  700, .learn_rate =  50, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [ABILITY_ID_MOVEMENT_MOVE_FIND_ITEM] = {
        .jp_cost =  100, .learn_rate =  75, .type_flags = 0x09,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [510] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x00,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
    [511] = {
        .jp_cost =  200, .learn_rate =  50, .type_flags = 0x00,
        .ai_flags = { .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00 },
    },
};
/* clang-format on */

/* clang-format off */
ability_secondary_data_t g_ability_range_data[ABILITY_ID_ITEM_FIRST] = {
    [0] = {
        .range =  0, .aoe =   0, .vertical =   0, .flags_1 = 0x20, .flags_2 = 0x00, .flags_3 = 0x08, .flags_4 = 0x92,
        .element = 0x00, .formula = 13, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_WHITE_MAGIC_CURE] = {
        .range =  4, .aoe =   1, .vertical =   1, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x00,
        .element = 0x00, .formula = 12, .x =   0, .y =  14, .status_infliction_id =   0, .ct =  4, .mp_cost =  6,
    },
    [ABILITY_ID_WHITE_MAGIC_CURE_2] = {
        .range =  4, .aoe =   1, .vertical =   1, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x00,
        .element = 0x00, .formula = 12, .x =   0, .y =  20, .status_infliction_id =   0, .ct =  5, .mp_cost = 10,
    },
    [ABILITY_ID_WHITE_MAGIC_CURE_3] = {
        .range =  4, .aoe =   1, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x00,
        .element = 0x00, .formula = 12, .x =   0, .y =  30, .status_infliction_id =   0, .ct =  7, .mp_cost = 16,
    },
    [ABILITY_ID_WHITE_MAGIC_CURE_4] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x00, .formula = 12, .x =   0, .y =  40, .status_infliction_id =   0, .ct = 10, .mp_cost = 20,
    },
    [ABILITY_ID_WHITE_MAGIC_RAISE] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x00,
        .element = 0x00, .formula = 13, .x = 180, .y =  50, .status_infliction_id =  32, .ct =  4, .mp_cost = 10,
    },
    [ABILITY_ID_WHITE_MAGIC_RAISE_2] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x00,
        .element = 0x00, .formula = 13, .x = 160, .y = 100, .status_infliction_id =  32, .ct = 10, .mp_cost = 20,
    },
    [ABILITY_ID_WHITE_MAGIC_RERAISE] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x = 140, .y =   0, .status_infliction_id =  33, .ct =  7, .mp_cost = 16,
    },
    [ABILITY_ID_WHITE_MAGIC_REGEN] = {
        .range =  3, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x = 170, .y =   0, .status_infliction_id =  34, .ct =  4, .mp_cost =  8,
    },
    [ABILITY_ID_WHITE_MAGIC_PROTECT] = {
        .range =  3, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x = 200, .y =   0, .status_infliction_id =  35, .ct =  4, .mp_cost =  6,
    },
    [ABILITY_ID_WHITE_MAGIC_PROTECT_2] = {
        .range =  3, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x = 120, .y =   0, .status_infliction_id =  35, .ct =  7, .mp_cost = 24,
    },
    [ABILITY_ID_WHITE_MAGIC_SHELL] = {
        .range =  3, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x = 200, .y =   0, .status_infliction_id =  36, .ct =  4, .mp_cost =  6,
    },
    [ABILITY_ID_WHITE_MAGIC_SHELL_2] = {
        .range =  3, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x = 120, .y =   0, .status_infliction_id =  36, .ct =  7, .mp_cost = 20,
    },
    [ABILITY_ID_WHITE_MAGIC_WALL] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x = 140, .y =   0, .status_infliction_id =  37, .ct =  4, .mp_cost = 24,
    },
    [ABILITY_ID_WHITE_MAGIC_ESUNA] = {
        .range =  3, .aoe =   1, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x = 190, .y =   0, .status_infliction_id =  38, .ct =  3, .mp_cost = 18,
    },
    [ABILITY_ID_WHITE_MAGIC_HOLY] = {
        .range =  5, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x40,
        .element = 0x02, .formula =  8, .x =   0, .y =  50, .status_infliction_id =   0, .ct =  6, .mp_cost = 56,
    },
    [ABILITY_ID_BLACK_MAGIC_FIRE] = {
        .range =  4, .aoe =   1, .vertical =   1, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x80, .formula =  8, .x =   0, .y =  14, .status_infliction_id =   0, .ct =  4, .mp_cost =  6,
    },
    [ABILITY_ID_BLACK_MAGIC_FIRE_2] = {
        .range =  4, .aoe =   1, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x80, .formula =  8, .x =   0, .y =  18, .status_infliction_id =   0, .ct =  5, .mp_cost = 12,
    },
    [ABILITY_ID_BLACK_MAGIC_FIRE_3] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x80, .formula =  8, .x =   0, .y =  24, .status_infliction_id =   0, .ct =  7, .mp_cost = 24,
    },
    [ABILITY_ID_BLACK_MAGIC_FIRE_4] = {
        .range =  4, .aoe =   2, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x01, .flags_3 = 0x22, .flags_4 = 0x02,
        .element = 0x80, .formula =  8, .x =   0, .y =  32, .status_infliction_id =   0, .ct = 10, .mp_cost = 48,
    },
    [ABILITY_ID_BLACK_MAGIC_BOLT] = {
        .range =  4, .aoe =   1, .vertical =   1, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x40, .formula =  8, .x =   0, .y =  14, .status_infliction_id =   0, .ct =  4, .mp_cost =  6,
    },
    [ABILITY_ID_BLACK_MAGIC_BOLT_2] = {
        .range =  4, .aoe =   1, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x40, .formula =  8, .x =   0, .y =  18, .status_infliction_id =   0, .ct =  5, .mp_cost = 10,
    },
    [ABILITY_ID_BLACK_MAGIC_BOLT_3] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x40, .formula =  8, .x =   0, .y =  24, .status_infliction_id =   0, .ct =  7, .mp_cost = 24,
    },
    [ABILITY_ID_BLACK_MAGIC_BOLT_4] = {
        .range =  4, .aoe =   2, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x01, .flags_3 = 0x22, .flags_4 = 0x02,
        .element = 0x40, .formula =  8, .x =   0, .y =  32, .status_infliction_id =   0, .ct = 10, .mp_cost = 48,
    },
    [ABILITY_ID_BLACK_MAGIC_ICE] = {
        .range =  4, .aoe =   1, .vertical =   1, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x20, .formula =  8, .x =   0, .y =  14, .status_infliction_id =   0, .ct =  4, .mp_cost =  6,
    },
    [ABILITY_ID_BLACK_MAGIC_ICE_2] = {
        .range =  4, .aoe =   1, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x20, .formula =  8, .x =   0, .y =  18, .status_infliction_id =   0, .ct =  5, .mp_cost = 12,
    },
    [ABILITY_ID_BLACK_MAGIC_ICE_3] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x20, .formula =  8, .x =   0, .y =  24, .status_infliction_id =   0, .ct =  7, .mp_cost = 24,
    },
    [ABILITY_ID_BLACK_MAGIC_ICE_4] = {
        .range =  4, .aoe =   2, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x01, .flags_3 = 0x22, .flags_4 = 0x02,
        .element = 0x20, .formula =  8, .x =   0, .y =  32, .status_infliction_id =   0, .ct = 10, .mp_cost = 48,
    },
    [ABILITY_ID_BLACK_MAGIC_POISON] = {
        .range =  4, .aoe =   1, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula = 10, .x = 160, .y =   0, .status_infliction_id =  39, .ct =  3, .mp_cost =  6,
    },
    [ABILITY_ID_BLACK_MAGIC_FROG] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula = 10, .x = 120, .y =   0, .status_infliction_id = 115, .ct =  5, .mp_cost = 12,
    },
    [ABILITY_ID_BLACK_MAGIC_DEATH] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula = 14, .x = 100, .y = 100, .status_infliction_id =  41, .ct = 10, .mp_cost = 24,
    },
    [ABILITY_ID_BLACK_MAGIC_FLARE] = {
        .range =  5, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula =  8, .x =   0, .y =  46, .status_infliction_id =   0, .ct =  7, .mp_cost = 60,
    },
    [ABILITY_ID_TIME_MAGIC_HASTE] = {
        .range =  3, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x = 180, .y =   0, .status_infliction_id =  42, .ct =  2, .mp_cost =  8,
    },
    [ABILITY_ID_TIME_MAGIC_HASTE_2] = {
        .range =  3, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x = 240, .y =   0, .status_infliction_id =  42, .ct =  7, .mp_cost = 30,
    },
    [ABILITY_ID_TIME_MAGIC_SLOW] = {
        .range =  3, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula = 10, .x = 180, .y =   0, .status_infliction_id =  43, .ct =  2, .mp_cost =  8,
    },
    [ABILITY_ID_TIME_MAGIC_SLOW_2] = {
        .range =  3, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x22, .flags_4 = 0x02,
        .element = 0x00, .formula = 10, .x = 240, .y =   0, .status_infliction_id =  43, .ct =  7, .mp_cost = 30,
    },
    [ABILITY_ID_TIME_MAGIC_STOP] = {
        .range =  3, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula = 10, .x = 110, .y =   0, .status_infliction_id =  44, .ct =  7, .mp_cost = 14,
    },
    [ABILITY_ID_TIME_MAGIC_DONT_MOVE] = {
        .range =  3, .aoe =   1, .vertical =   1, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula = 10, .x = 190, .y =   0, .status_infliction_id =  45, .ct =  3, .mp_cost = 10,
    },
    [ABILITY_ID_TIME_MAGIC_FLOAT] = {
        .range =  4, .aoe =   1, .vertical =   1, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x = 140, .y =   0, .status_infliction_id =  46, .ct =  2, .mp_cost =  8,
    },
    [ABILITY_ID_TIME_MAGIC_REFLECT] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x = 180, .y =   0, .status_infliction_id =  47, .ct =  2, .mp_cost = 12,
    },
    [ABILITY_ID_TIME_MAGIC_QUICK] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xa2, .flags_4 = 0x40,
        .element = 0x00, .formula = 18, .x = 140, .y =   0, .status_infliction_id =   0, .ct =  4, .mp_cost = 24,
    },
    [ABILITY_ID_TIME_MAGIC_DEMI] = {
        .range =  4, .aoe =   1, .vertical =   1, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula =  9, .x = 190, .y =  25, .status_infliction_id =   0, .ct =  6, .mp_cost = 24,
    },
    [ABILITY_ID_TIME_MAGIC_DEMI_2] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula =  9, .x = 120, .y =  50, .status_infliction_id =   0, .ct =  9, .mp_cost = 50,
    },
    [ABILITY_ID_TIME_MAGIC_METEOR] = {
        .range =  4, .aoe =   3, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x22, .flags_4 = 0x40,
        .element = 0x00, .formula =  8, .x =   0, .y =  60, .status_infliction_id =   0, .ct = 13, .mp_cost = 70,
    },
    [ABILITY_ID_YIN_YANG_MAGIC_BLIND] = {
        .range =  4, .aoe =   1, .vertical =   1, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula = 10, .x = 200, .y =   0, .status_infliction_id =  48, .ct =  2, .mp_cost =  4,
    },
    [ABILITY_ID_YIN_YANG_MAGIC_SPELL_ABSORB] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x01, .flags_3 = 0x22, .flags_4 = 0x40,
        .element = 0x00, .formula = 15, .x = 160, .y =  33, .status_infliction_id =   0, .ct =  2, .mp_cost =  2,
    },
    [ABILITY_ID_YIN_YANG_MAGIC_LIFE_DRAIN] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x01, .flags_3 = 0x22, .flags_4 = 0x40,
        .element = 0x00, .formula = 16, .x = 160, .y =  25, .status_infliction_id =   0, .ct =  2, .mp_cost = 16,
    },
    [ABILITY_ID_YIN_YANG_MAGIC_PRAY_FAITH] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x00,
        .element = 0x00, .formula = 10, .x = 150, .y =   0, .status_infliction_id =  49, .ct =  4, .mp_cost =  6,
    },
    [ABILITY_ID_YIN_YANG_MAGIC_DOUBT_FAITH] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x00,
        .element = 0x00, .formula = 10, .x = 150, .y =   0, .status_infliction_id =  50, .ct =  4, .mp_cost =  6,
    },
    [ABILITY_ID_YIN_YANG_MAGIC_ZOMBIE] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula = 10, .x = 100, .y =   0, .status_infliction_id =  51, .ct =  5, .mp_cost = 20,
    },
    [ABILITY_ID_YIN_YANG_MAGIC_SILENCE_SONG] = {
        .range =  4, .aoe =   1, .vertical =   1, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula = 10, .x = 180, .y =   0, .status_infliction_id =  52, .ct =  3, .mp_cost = 16,
    },
    [ABILITY_ID_YIN_YANG_MAGIC_BLIND_RAGE] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula = 10, .x = 120, .y =   0, .status_infliction_id =  53, .ct =  5, .mp_cost = 16,
    },
    [ABILITY_ID_YIN_YANG_MAGIC_FOXBIRD] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula = 97, .x = 140, .y =  30, .status_infliction_id =   0, .ct =  4, .mp_cost = 20,
    },
    [ABILITY_ID_YIN_YANG_MAGIC_CONFUSION_SONG] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula = 10, .x = 130, .y =   0, .status_infliction_id =  54, .ct =  5, .mp_cost = 20,
    },
    [ABILITY_ID_YIN_YANG_MAGIC_DISPEL_MAGIC] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x62, .flags_4 = 0x40,
        .element = 0x00, .formula = 10, .x = 200, .y =   0, .status_infliction_id =  55, .ct =  3, .mp_cost = 34,
    },
    [ABILITY_ID_YIN_YANG_MAGIC_PARALYZE] = {
        .range =  4, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula = 10, .x = 185, .y =   0, .status_infliction_id =  56, .ct =  5, .mp_cost = 10,
    },
    [ABILITY_ID_YIN_YANG_MAGIC_SLEEP] = {
        .range =  4, .aoe =   1, .vertical =   1, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula = 10, .x = 170, .y =   0, .status_infliction_id =  57, .ct =  6, .mp_cost = 24,
    },
    [ABILITY_ID_YIN_YANG_MAGIC_PETRIFY] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0xe2, .flags_4 = 0x42,
        .element = 0x00, .formula = 10, .x = 120, .y =   0, .status_infliction_id =  58, .ct =  9, .mp_cost = 16,
    },
    [ABILITY_ID_SUMMON_MAGIC_MOOGLE] = {
        .range =  4, .aoe =   2, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x80, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x00, .formula = 12, .x =   0, .y =  12, .status_infliction_id =   0, .ct =  2, .mp_cost =  8,
    },
    [ABILITY_ID_SUMMON_MAGIC_SHIVA] = {
        .range =  4, .aoe =   2, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x20, .formula =  8, .x =   0, .y =  24, .status_infliction_id =   0, .ct =  4, .mp_cost = 24,
    },
    [ABILITY_ID_SUMMON_MAGIC_RAMUH] = {
        .range =  4, .aoe =   2, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x40, .formula =  8, .x =   0, .y =  24, .status_infliction_id =   0, .ct =  4, .mp_cost = 24,
    },
    [ABILITY_ID_SUMMON_MAGIC_IFRIT] = {
        .range =  4, .aoe =   2, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x80, .formula =  8, .x =   0, .y =  24, .status_infliction_id =   0, .ct =  4, .mp_cost = 24,
    },
    [ABILITY_ID_SUMMON_MAGIC_TITAN] = {
        .range =  4, .aoe =   2, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x08, .formula =  8, .x =   0, .y =  28, .status_infliction_id =   0, .ct =  5, .mp_cost = 30,
    },
    [ABILITY_ID_SUMMON_MAGIC_GOLEM] = {
        .range =  0, .aoe =   0, .vertical =   0, .flags_1 = 0x02, .flags_2 = 0x10, .flags_3 = 0x22, .flags_4 = 0x01,
        .element = 0x00, .formula = 20, .x = 200, .y =   0, .status_infliction_id =   0, .ct =  3, .mp_cost = 40,
    },
    [ABILITY_ID_SUMMON_MAGIC_CARBUNKLE] = {
        .range =  4, .aoe =   2, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x80, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x = 150, .y =   0, .status_infliction_id =  47, .ct =  4, .mp_cost = 30,
    },
    [ABILITY_ID_SUMMON_MAGIC_BAHAMUT] = {
        .range =  4, .aoe =   3, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x00, .formula =  8, .x =   0, .y =  46, .status_infliction_id =   0, .ct = 10, .mp_cost = 60,
    },
    [ABILITY_ID_SUMMON_MAGIC_ODIN] = {
        .range =  4, .aoe =   3, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x00, .formula =  8, .x =   0, .y =  40, .status_infliction_id =   0, .ct =  9, .mp_cost = 50,
    },
    [ABILITY_ID_SUMMON_MAGIC_LEVIATHAN] = {
        .range =  4, .aoe =   3, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x04, .formula =  8, .x =   0, .y =  38, .status_infliction_id =   0, .ct =  9, .mp_cost = 48,
    },
    [ABILITY_ID_SUMMON_MAGIC_SALAMANDER] = {
        .range =  4, .aoe =   2, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x80, .formula =  8, .x =   0, .y =  38, .status_infliction_id =   0, .ct =  9, .mp_cost = 48,
    },
    [ABILITY_ID_SUMMON_MAGIC_SILF] = {
        .range =  4, .aoe =   2, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x00, .formula = 10, .x = 150, .y =   0, .status_infliction_id =  52, .ct =  5, .mp_cost = 26,
    },
    [ABILITY_ID_SUMMON_MAGIC_FAIRY] = {
        .range =  4, .aoe =   2, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x80, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x00, .formula = 12, .x =   0, .y =  24, .status_infliction_id =   0, .ct =  4, .mp_cost = 28,
    },
    [ABILITY_ID_SUMMON_MAGIC_LICH] = {
        .range =  4, .aoe =   2, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x01, .formula =  9, .x = 160, .y =  50, .status_infliction_id =   0, .ct =  9, .mp_cost = 40,
    },
    [ABILITY_ID_SUMMON_MAGIC_CYCLOPS] = {
        .range =  4, .aoe =   2, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x00, .formula =  8, .x =   0, .y =  50, .status_infliction_id =   0, .ct =  9, .mp_cost = 62,
    },
    [ABILITY_ID_SUMMON_MAGIC_ZODIAC] = {
        .range =  4, .aoe =   3, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x22, .flags_4 = 0x00,
        .element = 0x00, .formula =  8, .x =   0, .y =  96, .status_infliction_id =   0, .ct = 10, .mp_cost = 99,
    },
    [ABILITY_ID_DRAW_OUT_ASURA] = {
        .range =  0, .aoe =   2, .vertical =   3, .flags_1 = 0x02, .flags_2 = 0x40, .flags_3 = 0x02, .flags_4 = 0x01,
        .element = 0x00, .formula = 32, .x =   0, .y =   8, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DRAW_OUT_KOUTETSU] = {
        .range =  0, .aoe =   2, .vertical =   3, .flags_1 = 0x02, .flags_2 = 0x40, .flags_3 = 0x02, .flags_4 = 0x01,
        .element = 0x00, .formula = 32, .x =   0, .y =  12, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DRAW_OUT_BIZEN_BOAT] = {
        .range =  0, .aoe =   2, .vertical =   3, .flags_1 = 0x02, .flags_2 = 0x40, .flags_3 = 0x02, .flags_4 = 0x01,
        .element = 0x00, .formula = 33, .x =   0, .y =   4, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DRAW_OUT_MURASAME] = {
        .range =  0, .aoe =   2, .vertical =   3, .flags_1 = 0x02, .flags_2 = 0x80, .flags_3 = 0x02, .flags_4 = 0x01,
        .element = 0x00, .formula = 35, .x =   0, .y =  12, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DRAW_OUT_HEAVENS_CLOUD] = {
        .range =  0, .aoe =   2, .vertical =   3, .flags_1 = 0x02, .flags_2 = 0x40, .flags_3 = 0x02, .flags_4 = 0x01,
        .element = 0x00, .formula = 32, .x =   0, .y =  14, .status_infliction_id =  43, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DRAW_OUT_KIYOMORI] = {
        .range =  0, .aoe =   2, .vertical =   3, .flags_1 = 0x02, .flags_2 = 0x80, .flags_3 = 0x02, .flags_4 = 0x01,
        .element = 0x00, .formula = 34, .x =   0, .y =   0, .status_infliction_id =  37, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DRAW_OUT_MURAMASA] = {
        .range =  0, .aoe =   2, .vertical =   3, .flags_1 = 0x02, .flags_2 = 0x40, .flags_3 = 0x02, .flags_4 = 0x01,
        .element = 0x00, .formula = 32, .x =   0, .y =  18, .status_infliction_id =  77, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DRAW_OUT_KIKUICHIMOJI] = {
        .range =  8, .aoe =   8, .vertical =   3, .flags_1 = 0x11, .flags_2 = 0x55, .flags_3 = 0x02, .flags_4 = 0x00,
        .element = 0x00, .formula = 32, .x =   0, .y =  16, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DRAW_OUT_MASAMUNE] = {
        .range =  0, .aoe =   2, .vertical =   3, .flags_1 = 0x02, .flags_2 = 0x80, .flags_3 = 0x02, .flags_4 = 0x01,
        .element = 0x00, .formula = 34, .x =   0, .y =   0, .status_infliction_id =  78, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DRAW_OUT_CHIRIJIRADEN] = {
        .range =  0, .aoe =   2, .vertical =   3, .flags_1 = 0x02, .flags_2 = 0x40, .flags_3 = 0x02, .flags_4 = 0x01,
        .element = 0x00, .formula = 32, .x =   0, .y =  30, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_SONG_ANGEL_SONG] = {
        .range =  0, .aoe = 255, .vertical = 255, .flags_1 = 0x02, .flags_2 = 0x80, .flags_3 = 0x04, .flags_4 = 0x01,
        .element = 0x00, .formula = 28, .x = 100, .y =  20, .status_infliction_id =   0, .ct =  6, .mp_cost =  0,
    },
    [ABILITY_ID_SONG_LIFE_SONG] = {
        .range =  0, .aoe = 255, .vertical = 255, .flags_1 = 0x02, .flags_2 = 0x80, .flags_3 = 0x04, .flags_4 = 0x01,
        .element = 0x00, .formula = 28, .x = 100, .y =  10, .status_infliction_id =   0, .ct =  6, .mp_cost =  0,
    },
    [ABILITY_ID_SONG_CHEER_SONG] = {
        .range =  0, .aoe = 255, .vertical = 255, .flags_1 = 0x02, .flags_2 = 0x80, .flags_3 = 0x04, .flags_4 = 0x01,
        .element = 0x00, .formula = 28, .x =  50, .y =   0, .status_infliction_id =   0, .ct =  8, .mp_cost =  0,
    },
    [ABILITY_ID_SONG_BATTLE_SONG] = {
        .range =  0, .aoe = 255, .vertical = 255, .flags_1 = 0x02, .flags_2 = 0x80, .flags_3 = 0x04, .flags_4 = 0x01,
        .element = 0x00, .formula = 28, .x =  50, .y =   0, .status_infliction_id =   0, .ct =  8, .mp_cost =  0,
    },
    [ABILITY_ID_SONG_MAGIC_SONG] = {
        .range =  0, .aoe = 255, .vertical = 255, .flags_1 = 0x02, .flags_2 = 0x80, .flags_3 = 0x04, .flags_4 = 0x01,
        .element = 0x00, .formula = 28, .x =  50, .y =   0, .status_infliction_id =   0, .ct = 10, .mp_cost =  0,
    },
    [ABILITY_ID_SONG_NAMELESS_SONG] = {
        .range =  0, .aoe = 255, .vertical = 255, .flags_1 = 0x02, .flags_2 = 0x80, .flags_3 = 0x04, .flags_4 = 0x01,
        .element = 0x00, .formula = 28, .x =  50, .y =   0, .status_infliction_id =  59, .ct = 10, .mp_cost =  0,
    },
    [ABILITY_ID_SONG_LAST_SONG] = {
        .range =  0, .aoe = 255, .vertical = 255, .flags_1 = 0x02, .flags_2 = 0x80, .flags_3 = 0x04, .flags_4 = 0x01,
        .element = 0x00, .formula = 28, .x =  50, .y =   0, .status_infliction_id =   0, .ct = 20, .mp_cost =  0,
    },
    [ABILITY_ID_DANCE_WITCH_HUNT] = {
        .range =  0, .aoe = 255, .vertical = 255, .flags_1 = 0x02, .flags_2 = 0x40, .flags_3 = 0x04, .flags_4 = 0x01,
        .element = 0x00, .formula = 29, .x = 100, .y =  20, .status_infliction_id =   0, .ct =  6, .mp_cost =  0,
    },
    [ABILITY_ID_DANCE_WIZNAIBUS] = {
        .range =  0, .aoe = 255, .vertical = 255, .flags_1 = 0x02, .flags_2 = 0x40, .flags_3 = 0x04, .flags_4 = 0x01,
        .element = 0x00, .formula = 29, .x = 100, .y =  10, .status_infliction_id =   0, .ct =  6, .mp_cost =  0,
    },
    [ABILITY_ID_DANCE_SLOW_DANCE] = {
        .range =  0, .aoe = 255, .vertical = 255, .flags_1 = 0x02, .flags_2 = 0x40, .flags_3 = 0x04, .flags_4 = 0x01,
        .element = 0x00, .formula = 29, .x =  50, .y =   0, .status_infliction_id =   0, .ct =  8, .mp_cost =  0,
    },
    [ABILITY_ID_DANCE_POLKA_POLKA] = {
        .range =  0, .aoe = 255, .vertical = 255, .flags_1 = 0x02, .flags_2 = 0x40, .flags_3 = 0x04, .flags_4 = 0x01,
        .element = 0x00, .formula = 29, .x =  50, .y =   0, .status_infliction_id =   0, .ct =  8, .mp_cost =  0,
    },
    [ABILITY_ID_DANCE_DISILLUSION] = {
        .range =  0, .aoe = 255, .vertical = 255, .flags_1 = 0x02, .flags_2 = 0x40, .flags_3 = 0x04, .flags_4 = 0x01,
        .element = 0x00, .formula = 29, .x =  50, .y =   0, .status_infliction_id =   0, .ct = 10, .mp_cost =  0,
    },
    [ABILITY_ID_DANCE_NAMELESS_DANCE] = {
        .range =  0, .aoe = 255, .vertical = 255, .flags_1 = 0x02, .flags_2 = 0x40, .flags_3 = 0x04, .flags_4 = 0x01,
        .element = 0x00, .formula = 29, .x =  50, .y =   0, .status_infliction_id =  60, .ct = 10, .mp_cost =  0,
    },
    [ABILITY_ID_DANCE_LAST_DANCE] = {
        .range =  0, .aoe = 255, .vertical = 255, .flags_1 = 0x02, .flags_2 = 0x40, .flags_3 = 0x04, .flags_4 = 0x01,
        .element = 0x00, .formula = 29, .x =  34, .y =   0, .status_infliction_id =   0, .ct = 20, .mp_cost =  0,
    },
    [ABILITY_ID_PUNCH_ART_SPIN_FIST] = {
        .range =  0, .aoe =   1, .vertical =   0, .flags_1 = 0x03, .flags_2 = 0x11, .flags_3 = 0x00, .flags_4 = 0x03,
        .element = 0x00, .formula = 49, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_PUNCH_ART_REPEATING_FIST] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x02, .flags_4 = 0x02,
        .element = 0x00, .formula = 50, .x =   9, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_PUNCH_ART_WAVE_FIST] = {
        .range =  3, .aoe =   0, .vertical =   3, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x02, .flags_4 = 0x02,
        .element = 0x00, .formula = 49, .x =   0, .y =   2, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_PUNCH_ART_EARTH_SLASH] = {
        .range =  8, .aoe =   8, .vertical =   2, .flags_1 = 0x11, .flags_2 = 0x15, .flags_3 = 0x02, .flags_4 = 0x00,
        .element = 0x08, .formula = 49, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_PUNCH_ART_SECRET_FIST] = {
        .range =  1, .aoe =   0, .vertical =   0, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x02, .flags_4 = 0x00,
        .element = 0x00, .formula = 80, .x =  50, .y =   0, .status_infliction_id =  61, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_PUNCH_ART_STIGMA_MAGIC] = {
        .range =  0, .aoe =   1, .vertical =   0, .flags_1 = 0x02, .flags_2 = 0x10, .flags_3 = 0x00, .flags_4 = 0x01,
        .element = 0x00, .formula = 51, .x = 120, .y =   0, .status_infliction_id =  38, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_PUNCH_ART_CHAKRA] = {
        .range =  0, .aoe =   1, .vertical =   0, .flags_1 = 0x02, .flags_2 = 0x10, .flags_3 = 0x00, .flags_4 = 0x01,
        .element = 0x00, .formula = 52, .x =   0, .y =   5, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_PUNCH_ART_REVIVE] = {
        .range =  1, .aoe =   0, .vertical =   0, .flags_1 = 0x09, .flags_2 = 0x10, .flags_3 = 0x00, .flags_4 = 0x00,
        .element = 0x00, .formula = 53, .x =  70, .y =  20, .status_infliction_id =  32, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_STEAL_GIL_TAKING] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x51, .flags_3 = 0x00, .flags_4 = 0x12,
        .element = 0x00, .formula = 39, .x = 200, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_STEAL_HEART] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x51, .flags_3 = 0x00, .flags_4 = 0x00,
        .element = 0x00, .formula = 41, .x =  50, .y =   0, .status_infliction_id =  62, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_STEAL_HELMET] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x51, .flags_3 = 0x00, .flags_4 = 0x12,
        .element = 0x00, .formula = 38, .x =  40, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_STEAL_ARMOR] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x51, .flags_3 = 0x00, .flags_4 = 0x12,
        .element = 0x00, .formula = 38, .x =  35, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_STEAL_SHIELD] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x51, .flags_3 = 0x00, .flags_4 = 0x12,
        .element = 0x00, .formula = 38, .x =  35, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_STEAL_WEAPON] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x51, .flags_3 = 0x00, .flags_4 = 0x12,
        .element = 0x00, .formula = 38, .x =  30, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_STEAL_ACCESSORY] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x51, .flags_3 = 0x00, .flags_4 = 0x12,
        .element = 0x00, .formula = 38, .x =  40, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_STEAL_EXP] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x00, .flags_4 = 0x00,
        .element = 0x00, .formula = 40, .x =  70, .y =   5, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_TALK_INVITATION] = {
        .range =  3, .aoe =   0, .vertical =   3, .flags_1 = 0x09, .flags_2 = 0x50, .flags_3 = 0x20, .flags_4 = 0x00,
        .element = 0x00, .formula = 42, .x =  20, .y =   0, .status_infliction_id =  63, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_TALK_PERSUADE] = {
        .range =  3, .aoe =   0, .vertical =   3, .flags_1 = 0x08, .flags_2 = 0x10, .flags_3 = 0x20, .flags_4 = 0x00,
        .element = 0x00, .formula = 42, .x =  30, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_TALK_PRAISE] = {
        .range =  3, .aoe =   0, .vertical =   3, .flags_1 = 0x08, .flags_2 = 0x10, .flags_3 = 0x20, .flags_4 = 0x00,
        .element = 0x00, .formula = 42, .x =  50, .y =   4, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_TALK_THREATEN] = {
        .range =  3, .aoe =   0, .vertical =   3, .flags_1 = 0x08, .flags_2 = 0x10, .flags_3 = 0x20, .flags_4 = 0x00,
        .element = 0x00, .formula = 42, .x =  90, .y =  20, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_TALK_PREACH] = {
        .range =  3, .aoe =   0, .vertical =   3, .flags_1 = 0x08, .flags_2 = 0x10, .flags_3 = 0x20, .flags_4 = 0x00,
        .element = 0x00, .formula = 42, .x =  50, .y =   4, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_TALK_SOLUTION] = {
        .range =  3, .aoe =   0, .vertical =   3, .flags_1 = 0x08, .flags_2 = 0x10, .flags_3 = 0x20, .flags_4 = 0x00,
        .element = 0x00, .formula = 42, .x =  90, .y =  20, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_TALK_DEATH_SENTENCE] = {
        .range =  3, .aoe =   0, .vertical =   3, .flags_1 = 0x08, .flags_2 = 0x10, .flags_3 = 0x20, .flags_4 = 0x00,
        .element = 0x00, .formula = 42, .x =  30, .y =   0, .status_infliction_id =  61, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_TALK_NEGOTIATE] = {
        .range =  3, .aoe =   0, .vertical =   3, .flags_1 = 0x09, .flags_2 = 0x51, .flags_3 = 0x20, .flags_4 = 0x00,
        .element = 0x00, .formula = 42, .x =  90, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_TALK_INSULT] = {
        .range =  3, .aoe =   0, .vertical =   3, .flags_1 = 0x08, .flags_2 = 0x10, .flags_3 = 0x20, .flags_4 = 0x00,
        .element = 0x00, .formula = 42, .x =  40, .y =   0, .status_infliction_id =  53, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_TALK_MIMIC_DARAVON] = {
        .range =  3, .aoe =   1, .vertical =   3, .flags_1 = 0x08, .flags_2 = 0x10, .flags_3 = 0x20, .flags_4 = 0x00,
        .element = 0x00, .formula = 42, .x =  40, .y =   0, .status_infliction_id =  57, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_ELEMENTAL_PITFALL] = {
        .range =  5, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x11, .flags_3 = 0x00, .flags_4 = 0x80,
        .element = 0x00, .formula = 36, .x =   0, .y =   2, .status_infliction_id =  65, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_ELEMENTAL_WATER_BALL] = {
        .range =  5, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x11, .flags_3 = 0x00, .flags_4 = 0x80,
        .element = 0x04, .formula = 36, .x =   0, .y =   2, .status_infliction_id =  66, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_ELEMENTAL_HELL_IVY] = {
        .range =  5, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x11, .flags_3 = 0x00, .flags_4 = 0x80,
        .element = 0x00, .formula = 36, .x =   0, .y =   2, .status_infliction_id =  67, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_ELEMENTAL_CARVE_MODEL] = {
        .range =  5, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x11, .flags_3 = 0x00, .flags_4 = 0x80,
        .element = 0x00, .formula = 36, .x =   0, .y =   2, .status_infliction_id =  68, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_ELEMENTAL_LOCAL_QUAKE] = {
        .range =  5, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x11, .flags_3 = 0x00, .flags_4 = 0x80,
        .element = 0x08, .formula = 36, .x =   0, .y =   2, .status_infliction_id =  69, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_ELEMENTAL_KAMAITACHI] = {
        .range =  5, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x11, .flags_3 = 0x00, .flags_4 = 0x80,
        .element = 0x10, .formula = 36, .x =   0, .y =   2, .status_infliction_id =  70, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_ELEMENTAL_DEMON_FIRE] = {
        .range =  5, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x11, .flags_3 = 0x00, .flags_4 = 0x80,
        .element = 0x80, .formula = 36, .x =   0, .y =   2, .status_infliction_id =  71, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_ELEMENTAL_QUICKSAND] = {
        .range =  5, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x11, .flags_3 = 0x00, .flags_4 = 0x80,
        .element = 0x04, .formula = 36, .x =   0, .y =   2, .status_infliction_id =  72, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_ELEMENTAL_SAND_STORM] = {
        .range =  5, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x11, .flags_3 = 0x00, .flags_4 = 0x80,
        .element = 0x10, .formula = 36, .x =   0, .y =   2, .status_infliction_id =  73, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_ELEMENTAL_BLIZZARD] = {
        .range =  5, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x11, .flags_3 = 0x00, .flags_4 = 0x80,
        .element = 0x20, .formula = 36, .x =   0, .y =   2, .status_infliction_id =  74, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_ELEMENTAL_GUSTY_WIND] = {
        .range =  5, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x11, .flags_3 = 0x00, .flags_4 = 0x80,
        .element = 0x10, .formula = 36, .x =   0, .y =   2, .status_infliction_id =  75, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_ELEMENTAL_LAVA_BALL] = {
        .range =  5, .aoe =   1, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x11, .flags_3 = 0x00, .flags_4 = 0x80,
        .element = 0x80, .formula = 36, .x =   0, .y =   2, .status_infliction_id =  76, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BATTLE_SKILL_HEAD_BREAK] = {
        .range =  0, .aoe =   0, .vertical =   0, .flags_1 = 0x20, .flags_2 = 0x10, .flags_3 = 0x00, .flags_4 = 0x12,
        .element = 0x00, .formula = 37, .x =   0, .y =  45, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BATTLE_SKILL_ARMOR_BREAK] = {
        .range =  0, .aoe =   0, .vertical =   0, .flags_1 = 0x20, .flags_2 = 0x10, .flags_3 = 0x00, .flags_4 = 0x12,
        .element = 0x00, .formula = 37, .x =   0, .y =  40, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BATTLE_SKILL_SHIELD_BREAK] = {
        .range =  0, .aoe =   0, .vertical =   0, .flags_1 = 0x20, .flags_2 = 0x10, .flags_3 = 0x00, .flags_4 = 0x12,
        .element = 0x00, .formula = 37, .x =   0, .y =  55, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BATTLE_SKILL_WEAPON_BREAK] = {
        .range =  0, .aoe =   0, .vertical =   0, .flags_1 = 0x20, .flags_2 = 0x10, .flags_3 = 0x00, .flags_4 = 0x12,
        .element = 0x00, .formula = 37, .x =   0, .y =  30, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BATTLE_SKILL_MAGIC_BREAK] = {
        .range =  0, .aoe =   0, .vertical =   0, .flags_1 = 0x20, .flags_2 = 0x10, .flags_3 = 0x00, .flags_4 = 0x12,
        .element = 0x00, .formula = 44, .x =  50, .y =  50, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BATTLE_SKILL_SPEED_BREAK] = {
        .range =  0, .aoe =   0, .vertical =   0, .flags_1 = 0x20, .flags_2 = 0x10, .flags_3 = 0x00, .flags_4 = 0x12,
        .element = 0x00, .formula = 43, .x =   2, .y =  50, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BATTLE_SKILL_POWER_BREAK] = {
        .range =  0, .aoe =   0, .vertical =   0, .flags_1 = 0x20, .flags_2 = 0x10, .flags_3 = 0x00, .flags_4 = 0x12,
        .element = 0x00, .formula = 43, .x =   3, .y =  50, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BATTLE_SKILL_MIND_BREAK] = {
        .range =  0, .aoe =   0, .vertical =   0, .flags_1 = 0x20, .flags_2 = 0x10, .flags_3 = 0x00, .flags_4 = 0x12,
        .element = 0x00, .formula = 43, .x =   3, .y =  50, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BASIC_SKILL_ACCUMULATE] = {
        .range =  0, .aoe =   0, .vertical =   0, .flags_1 = 0x02, .flags_2 = 0x10, .flags_3 = 0x00, .flags_4 = 0x00,
        .element = 0x00, .formula = 54, .x =   0, .y =   1, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BASIC_SKILL_DASH] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x00, .flags_4 = 0x00,
        .element = 0x00, .formula = 55, .x =   0, .y =   4, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BASIC_SKILL_THROW_STONE] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x00, .flags_4 = 0x22,
        .element = 0x00, .formula = 55, .x =   0, .y =   2, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BASIC_SKILL_HEAL] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x08, .flags_2 = 0x10, .flags_3 = 0x00, .flags_4 = 0x00,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id =  79, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_GUTS_YELL] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 57, .x =   0, .y =   1, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_GUTS_CHEER_UP] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 58, .x =   0, .y =   5, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_GUTS_WISH] = {
        .range =  1, .aoe =   0, .vertical =   3, .flags_1 = 0x09, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 60, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_GUTS_SCREAM] = {
        .range =  0, .aoe =   0, .vertical =   0, .flags_1 = 0x02, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 59, .x =  10, .y =   1, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_GUTS_ULTIMA] = {
        .range =  4, .aoe =   1, .vertical =   1, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x32, .flags_4 = 0x00,
        .element = 0x00, .formula =  8, .x =   0, .y =  23, .status_infliction_id =   0, .ct =  5, .mp_cost = 10,
    },
    [ABILITY_ID_HOLY_SWORD_STASIS_SWORD] = {
        .range =  2, .aoe =   1, .vertical =   0, .flags_1 = 0x04, .flags_2 = 0x11, .flags_3 = 0x12, .flags_4 = 0x08,
        .element = 0x02, .formula = 45, .x =   0, .y =   2, .status_infliction_id = 117, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_HOLY_SWORD_SPLIT_PUNCH] = {
        .range =  3, .aoe =   0, .vertical =   2, .flags_1 = 0x0c, .flags_2 = 0x11, .flags_3 = 0x12, .flags_4 = 0x08,
        .element = 0x02, .formula = 45, .x =   0, .y =   3, .status_infliction_id = 118, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_HOLY_SWORD_CRUSH_PUNCH] = {
        .range =  3, .aoe =   0, .vertical =   1, .flags_1 = 0x0c, .flags_2 = 0x11, .flags_3 = 0x12, .flags_4 = 0x08,
        .element = 0x02, .formula = 45, .x =   0, .y =   2, .status_infliction_id = 119, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_HOLY_SWORD_LIGHTNING_STAB] = {
        .range =  3, .aoe =   1, .vertical =   1, .flags_1 = 0x04, .flags_2 = 0x11, .flags_3 = 0x12, .flags_4 = 0x08,
        .element = 0x42, .formula = 45, .x =   0, .y =   4, .status_infliction_id = 120, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_HOLY_SWORD_HOLY_EXPLOSION] = {
        .range =  5, .aoe =   5, .vertical =   2, .flags_1 = 0x15, .flags_2 = 0x15, .flags_3 = 0x12, .flags_4 = 0x08,
        .element = 0x02, .formula = 45, .x =   0, .y =   5, .status_infliction_id = 121, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MIGHTY_SWORD_SHELLBUST_STAB] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x12, .flags_4 = 0x08,
        .element = 0x00, .formula = 46, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MIGHTY_SWORD_BLASTAR_PUNCH] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x12, .flags_4 = 0x08,
        .element = 0x00, .formula = 46, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MIGHTY_SWORD_HELLCRY_PUNCH] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x12, .flags_4 = 0x08,
        .element = 0x00, .formula = 46, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MIGHTY_SWORD_ICEWOLF_BITE] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x12, .flags_4 = 0x08,
        .element = 0x00, .formula = 46, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DARK_SWORD] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x12, .flags_4 = 0x08,
        .element = 0x01, .formula = 47, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DARK_SWORD_NIGHT_SWORD] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x12, .flags_4 = 0x08,
        .element = 0x01, .formula = 48, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_ALL_MAGIC_DARK_HOLY] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x32, .flags_4 = 0x40,
        .element = 0x01, .formula =  8, .x =   0, .y =  37, .status_infliction_id =   0, .ct =  7, .mp_cost = 40,
    },
    [ABILITY_ID_HOLY_MAGIC_DEATHSPELL_2] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x30, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x = 200, .y =   0, .status_infliction_id =  80, .ct =  4, .mp_cost = 20,
    },
    [ABILITY_ID_STARRY_HEAVEN_GALAXY_STOP] = {
        .range =  0, .aoe = 255, .vertical = 255, .flags_1 = 0x02, .flags_2 = 0x50, .flags_3 = 0x12, .flags_4 = 0x01,
        .element = 0x00, .formula = 65, .x =  50, .y =   0, .status_infliction_id =  81, .ct =  5, .mp_cost =  0,
    },
    [ABILITY_ID_TRUTH_HEAVEN_THUNDER] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x08, .flags_3 = 0x33, .flags_4 = 0x01,
        .element = 0x40, .formula = 30, .x =   6, .y =   8, .status_infliction_id =   0, .ct =  3, .mp_cost =  0,
    },
    [ABILITY_ID_TRUTH_ASURA] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x08, .flags_3 = 0x33, .flags_4 = 0x01,
        .element = 0x80, .formula = 30, .x =   6, .y =   9, .status_infliction_id =   0, .ct =  4, .mp_cost =  0,
    },
    [ABILITY_ID_TRUTH_DIAMOND_SWORD] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x08, .flags_3 = 0x33, .flags_4 = 0x01,
        .element = 0x10, .formula = 30, .x =   6, .y =  10, .status_infliction_id =   0, .ct =  5, .mp_cost =  0,
    },
    [ABILITY_ID_TRUTH_HYDRAGON_PIT] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x08, .flags_3 = 0x33, .flags_4 = 0x01,
        .element = 0x04, .formula = 30, .x =   6, .y =  12, .status_infliction_id =   0, .ct =  6, .mp_cost =  0,
    },
    [ABILITY_ID_TRUTH_SPACE_STORAGE] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x08, .flags_3 = 0x33, .flags_4 = 0x01,
        .element = 0x00, .formula = 30, .x =   6, .y =   6, .status_infliction_id =  82, .ct =  5, .mp_cost =  0,
    },
    [ABILITY_ID_TRUTH_SKY_DEMON] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x08, .flags_3 = 0x33, .flags_4 = 0x01,
        .element = 0x08, .formula = 30, .x =   6, .y =  20, .status_infliction_id =   0, .ct =  7, .mp_cost =  0,
    },
    [ABILITY_ID_UN_TRUTH_HEAVEN_BOLTBACK] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x08, .flags_3 = 0x33, .flags_4 = 0x01,
        .element = 0x40, .formula = 31, .x =   6, .y =  27, .status_infliction_id =   0, .ct =  3, .mp_cost =  0,
    },
    [ABILITY_ID_UN_TRUTH_ASURA_BACK] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x08, .flags_3 = 0x33, .flags_4 = 0x01,
        .element = 0x80, .formula = 31, .x =   6, .y =  30, .status_infliction_id =   0, .ct =  4, .mp_cost =  0,
    },
    [ABILITY_ID_UN_TRUTH_DIAMOND_SWORD_BACK] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x08, .flags_3 = 0x33, .flags_4 = 0x01,
        .element = 0x10, .formula = 31, .x =   6, .y =  34, .status_infliction_id =   0, .ct =  5, .mp_cost =  0,
    },
    [ABILITY_ID_UN_TRUTH_DRAGON_PIT_BACK] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x08, .flags_3 = 0x33, .flags_4 = 0x01,
        .element = 0x04, .formula = 31, .x =   6, .y =  40, .status_infliction_id =   0, .ct =  6, .mp_cost =  0,
    },
    [ABILITY_ID_UN_TRUTH_SPACE_STORAGE_BACK] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x08, .flags_3 = 0x33, .flags_4 = 0x01,
        .element = 0x00, .formula = 31, .x =   6, .y =  20, .status_infliction_id =  82, .ct =  5, .mp_cost =  0,
    },
    [ABILITY_ID_UN_TRUTH_SKY_DEMON_BACK] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x08, .flags_3 = 0x33, .flags_4 = 0x01,
        .element = 0x08, .formula = 31, .x =   6, .y =  60, .status_infliction_id =   0, .ct =  7, .mp_cost =  0,
    },
    [ABILITY_ID_USE_HAND_SEAL] = {
        .range =  6, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id =  83, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_USE_HAND_SHADOW_STITCH] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id =  44, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_USE_HAND_STOP_BRACELET] = {
        .range =  1, .aoe =   0, .vertical =   0, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id =  41, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BYBLOS_SHOCK] = {
        .range =  5, .aoe =   0, .vertical =   3, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 67, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BYBLOS_DIFFERENCE] = {
        .range =  5, .aoe =   0, .vertical =   3, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 68, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_FEAR_SEAL] = {
        .range =  5, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x12, .flags_4 = 0x00,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id = 114, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_FEAR_CHICKEN_RACE] = {
        .range =  5, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x12, .flags_4 = 0x00,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id =  56, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_HOLD_TIGHT] = {
        .range =  5, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x12, .flags_4 = 0x00,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id =  45, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_FEAR_DARKNESS] = {
        .range =  5, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x12, .flags_4 = 0x00,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id =  48, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_FEAR_LOSE_VOICE] = {
        .range =  5, .aoe =   1, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x01, .flags_3 = 0x12, .flags_4 = 0x00,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id =  52, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_FEAR_LOSS] = {
        .range =  5, .aoe =   1, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x01, .flags_3 = 0x12, .flags_4 = 0x00,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id =  54, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_FEAR_SPELL] = {
        .range =  5, .aoe =   1, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x01, .flags_3 = 0x12, .flags_4 = 0x00,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id =  44, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_FEAR_NIGHTMARE] = {
        .range =  5, .aoe =   1, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x01, .flags_3 = 0x12, .flags_4 = 0x00,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id =  84, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_FEAR_DEATH_COLD] = {
        .range =  5, .aoe =   1, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x01, .flags_3 = 0x12, .flags_4 = 0x00,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id =  98, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DESTROY_SWORD_MAGIC_RUIN] = {
        .range =  4, .aoe =   1, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x01, .flags_3 = 0x12, .flags_4 = 0x08,
        .element = 0x00, .formula = 27, .x = 250, .y =  50, .status_infliction_id =   0, .ct =  3, .mp_cost = 20,
    },
    [ABILITY_ID_DESTROY_SWORD_SPEED_RUIN] = {
        .range =  4, .aoe =   1, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x01, .flags_3 = 0x12, .flags_4 = 0x08,
        .element = 0x00, .formula = 26, .x =   3, .y = 250, .status_infliction_id =   0, .ct =  3, .mp_cost = 20,
    },
    [ABILITY_ID_DESTROY_SWORD_POWER_RUIN] = {
        .range =  4, .aoe =   1, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x01, .flags_3 = 0x12, .flags_4 = 0x08,
        .element = 0x00, .formula = 26, .x =   5, .y = 250, .status_infliction_id =   0, .ct =  3, .mp_cost = 20,
    },
    [ABILITY_ID_DESTROY_SWORD_MIND_RUIN] = {
        .range =  4, .aoe =   1, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x01, .flags_3 = 0x12, .flags_4 = 0x08,
        .element = 0x00, .formula = 26, .x =   5, .y = 250, .status_infliction_id =   0, .ct =  3, .mp_cost = 20,
    },
    [ABILITY_ID_BLOOD_SUCK] = {
        .range =  1, .aoe =   0, .vertical =   0, .flags_1 = 0x09, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 71, .x =   0, .y =  25, .status_infliction_id =  85, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_USE_HAND_ALLURE] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x51, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 41, .x =  70, .y =   0, .status_infliction_id =  62, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_IMPURE_BIO_DARKNESS] = {
        .range =  4, .aoe =   1, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x01, .flags_3 = 0xb2, .flags_4 = 0x42,
        .element = 0x00, .formula =  8, .x =   0, .y =  12, .status_infliction_id =  86, .ct =  3, .mp_cost =  8,
    },
    [ABILITY_ID_IMPURE_BIO_POISON] = {
        .range =  4, .aoe =   1, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x01, .flags_3 = 0xb2, .flags_4 = 0x42,
        .element = 0x00, .formula =  8, .x =   0, .y =  12, .status_infliction_id =  87, .ct =  3, .mp_cost =  8,
    },
    [ABILITY_ID_IMPURE_BIO_OIL] = {
        .range =  4, .aoe =   1, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x01, .flags_3 = 0xb2, .flags_4 = 0x42,
        .element = 0x00, .formula =  8, .x =   0, .y =  12, .status_infliction_id =  88, .ct =  3, .mp_cost =  8,
    },
    [ABILITY_ID_IMPURE_BIO_2_FROG] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x01, .flags_3 = 0xb2, .flags_4 = 0x42,
        .element = 0x00, .formula = 10, .x = 110, .y =   0, .status_infliction_id =  97, .ct =  5, .mp_cost = 16,
    },
    [ABILITY_ID_IMPURE_BIO_2_SLOW] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x01, .flags_3 = 0xb2, .flags_4 = 0x42,
        .element = 0x00, .formula = 10, .x = 110, .y =   0, .status_infliction_id =  98, .ct =  5, .mp_cost = 16,
    },
    [ABILITY_ID_IMPURE_BIO_2_SILENCE] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x01, .flags_3 = 0xb2, .flags_4 = 0x42,
        .element = 0x00, .formula = 10, .x = 120, .y =   0, .status_infliction_id =  99, .ct =  5, .mp_cost = 16,
    },
    [ABILITY_ID_IMPURE_BIO_2_PETRIFY] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x01, .flags_3 = 0xb2, .flags_4 = 0x42,
        .element = 0x00, .formula = 10, .x = 110, .y =   0, .status_infliction_id = 114, .ct =  5, .mp_cost = 16,
    },
    [ABILITY_ID_IMPURE_BIO_3_UNDEAD] = {
        .range =  4, .aoe =   2, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x01, .flags_3 = 0xb2, .flags_4 = 0x42,
        .element = 0x00, .formula =  8, .x =   0, .y =  24, .status_infliction_id =  89, .ct =  6, .mp_cost = 24,
    },
    [ABILITY_ID_ALL_MAGIC_BIO_3_DEAD] = {
        .range =  4, .aoe =   2, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x01, .flags_3 = 0xb2, .flags_4 = 0x42,
        .element = 0x00, .formula =  8, .x =   0, .y =  24, .status_infliction_id =  90, .ct =  6, .mp_cost = 24,
    },
    [ABILITY_ID_IMPURE_BIO_3_PETRIFY] = {
        .range =  4, .aoe =   2, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x01, .flags_3 = 0xb2, .flags_4 = 0x42,
        .element = 0x00, .formula =  8, .x =   0, .y =  24, .status_infliction_id =  91, .ct =  6, .mp_cost = 24,
    },
    [ABILITY_ID_HOLY_MAGIC_MBARRIER] = {
        .range =  5, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x30, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x = 200, .y =   0, .status_infliction_id =  92, .ct =  4, .mp_cost = 30,
    },
    [ABILITY_ID_SNIPE_LEG_AIM] = {
        .range =  0, .aoe =   0, .vertical =   0, .flags_1 = 0x20, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 63, .x =  50, .y =   0, .status_infliction_id =  45, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_SNIPE_ARM_AIM] = {
        .range =  0, .aoe =   0, .vertical =   0, .flags_1 = 0x20, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 63, .x =  50, .y =   0, .status_infliction_id =  56, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_SNIPE_SEAL_EVIL] = {
        .range =  0, .aoe =   0, .vertical =   0, .flags_1 = 0x20, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 64, .x =  70, .y =   0, .status_infliction_id =  93, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DIMENSION_MAGIC_MELT] = {
        .range =  4, .aoe =   3, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x32, .flags_4 = 0x40,
        .element = 0x80, .formula =  8, .x =   0, .y =  38, .status_infliction_id =   0, .ct =  7, .mp_cost = 70,
    },
    [ABILITY_ID_DIMENSION_MAGIC_TORNADO] = {
        .range =  4, .aoe =   3, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x32, .flags_4 = 0x40,
        .element = 0x10, .formula =  8, .x =   0, .y =  37, .status_infliction_id =   0, .ct =  7, .mp_cost = 70,
    },
    [ABILITY_ID_ALL_MAGIC_QUAKE] = {
        .range =  4, .aoe =   3, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x32, .flags_4 = 0x40,
        .element = 0x08, .formula =  8, .x =   0, .y =  39, .status_infliction_id =   0, .ct =  7, .mp_cost = 70,
    },
    [ABILITY_ID_JA_MAGIC_TOAD_2] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x32, .flags_4 = 0x00,
        .element = 0x00, .formula = 10, .x = 160, .y =   0, .status_infliction_id =  40, .ct =  4, .mp_cost = 35,
    },
    [ABILITY_ID_JA_MAGIC_GRAVI_2] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x32, .flags_4 = 0x00,
        .element = 0x00, .formula = 23, .x = 160, .y =   0, .status_infliction_id =   0, .ct =  4, .mp_cost = 35,
    },
    [ABILITY_ID_JA_MAGIC_FLARE_2] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x32, .flags_4 = 0x00,
        .element = 0x00, .formula =  8, .x =   0, .y =  38, .status_infliction_id =   0, .ct =  4, .mp_cost = 35,
    },
    [ABILITY_ID_JA_MAGIC_BLIND_2] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x32, .flags_4 = 0x00,
        .element = 0x00, .formula = 10, .x = 200, .y =   0, .status_infliction_id =  48, .ct =  4, .mp_cost = 35,
    },
    [ABILITY_ID_MONSTER_GRENADE_SMALL_BOMB] = {
        .range =  1, .aoe =   0, .vertical =   0, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x02,
        .element = 0x00, .formula = 49, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_EXPLOSIVE_SMALL_BOMB] = {
        .range =  1, .aoe =   0, .vertical =   0, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x02,
        .element = 0x00, .formula = 49, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_JA_MAGIC_CONFUSE_2] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x32, .flags_4 = 0x00,
        .element = 0x00, .formula = 10, .x = 160, .y =   0, .status_infliction_id =  54, .ct =  4, .mp_cost = 35,
    },
    [ABILITY_ID_JA_MAGIC_SLEEP_2] = {
        .range =  4, .aoe =   1, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x32, .flags_4 = 0x00,
        .element = 0x00, .formula = 10, .x = 150, .y =   0, .status_infliction_id =  57, .ct =  4, .mp_cost = 35,
    },
    [ABILITY_ID_ULTIMATE_MAGIC_ULTIMA] = {
        .range =  4, .aoe =   2, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x32, .flags_4 = 0x00,
        .element = 0x00, .formula =  8, .x =   0, .y =  30, .status_infliction_id =   0, .ct = 10, .mp_cost = 40,
    },
    [ABILITY_ID_COMPLETE_MAGIC_ALL_ULTIMA] = {
        .range =  5, .aoe =   3, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x32, .flags_4 = 0x00,
        .element = 0x00, .formula =  8, .x =   0, .y =  55, .status_infliction_id =   0, .ct = 15, .mp_cost = 50,
    },
    [ABILITY_ID_SATURATION_MUTE] = {
        .range =  4, .aoe =   2, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x32, .flags_4 = 0x00,
        .element = 0x00, .formula = 22, .x = 200, .y =   0, .status_infliction_id =   0, .ct =  7, .mp_cost =  0,
    },
    [ABILITY_ID_SATURATION_DESPAIR_2] = {
        .range =  4, .aoe =   2, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x32, .flags_4 = 0x00,
        .element = 0x00, .formula = 10, .x = 200, .y =   0, .status_infliction_id =  55, .ct =  7, .mp_cost =  0,
    },
    [ABILITY_ID_SATURATION_RETURN_2] = {
        .range =  4, .aoe =   2, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x40, .flags_3 = 0x32, .flags_4 = 0x00,
        .element = 0x00, .formula = 21, .x = 200, .y =   0, .status_infliction_id =   0, .ct =  7, .mp_cost =  0,
    },
    [ABILITY_ID_MAGIC_SWORD_BLIND] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x0a,
        .element = 0x00, .formula = 10, .x = 220, .y =   0, .status_infliction_id =  48, .ct =  0, .mp_cost =  6,
    },
    [ABILITY_ID_MAGIC_SWORD_ASPEL] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x0a,
        .element = 0x00, .formula = 15, .x = 200, .y =  25, .status_infliction_id =   0, .ct =  0, .mp_cost =  2,
    },
    [ABILITY_ID_WHITE_AID_DRAIN] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x0a,
        .element = 0x00, .formula = 16, .x = 200, .y =  25, .status_infliction_id =   0, .ct =  0, .mp_cost = 12,
    },
    [ABILITY_ID_MAGIC_SWORD_FAITH] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x0a,
        .element = 0x00, .formula = 10, .x = 200, .y =   0, .status_infliction_id =  49, .ct =  0, .mp_cost = 10,
    },
    [ABILITY_ID_MAGIC_SWORD_INNOCENT] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x0a,
        .element = 0x00, .formula = 10, .x = 200, .y =   0, .status_infliction_id =  50, .ct =  0, .mp_cost = 10,
    },
    [ABILITY_ID_MAGIC_SWORD_ZOMBIE] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x0a,
        .element = 0x00, .formula = 10, .x = 190, .y =   0, .status_infliction_id =  51, .ct =  0, .mp_cost = 14,
    },
    [ABILITY_ID_WHITE_AID_SILENCE] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x0a,
        .element = 0x00, .formula = 10, .x = 200, .y =   0, .status_infliction_id =  52, .ct =  0, .mp_cost = 16,
    },
    [ABILITY_ID_MAGIC_SWORD_BERSERK] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x0a,
        .element = 0x00, .formula = 10, .x = 180, .y =   0, .status_infliction_id =  53, .ct =  0, .mp_cost = 16,
    },
    [ABILITY_ID_MAGIC_SWORD_CHICKEN] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x0a,
        .element = 0x00, .formula = 97, .x = 200, .y =  50, .status_infliction_id =   0, .ct =  0, .mp_cost = 12,
    },
    [ABILITY_ID_WHITE_AID_CONFUSE] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x0a,
        .element = 0x00, .formula = 10, .x = 190, .y =   0, .status_infliction_id =  54, .ct =  0, .mp_cost = 14,
    },
    [ABILITY_ID_MAGIC_SWORD_DESPAIR] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x0a,
        .element = 0x00, .formula = 10, .x = 200, .y =   0, .status_infliction_id =  55, .ct =  0, .mp_cost = 20,
    },
    [ABILITY_ID_WHITE_AID_DONT_ACT] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x0a,
        .element = 0x00, .formula = 10, .x = 200, .y =   0, .status_infliction_id =  56, .ct =  0, .mp_cost = 14,
    },
    [ABILITY_ID_WHITE_AID_SLEEP] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x0a,
        .element = 0x00, .formula = 10, .x = 190, .y =   0, .status_infliction_id =  57, .ct =  0, .mp_cost = 20,
    },
    [ABILITY_ID_MAGIC_SWORD_BREAK] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x0a,
        .element = 0x00, .formula = 10, .x = 180, .y =   0, .status_infliction_id =  58, .ct =  0, .mp_cost = 24,
    },
    [ABILITY_ID_DRAGON_ICE_BRACELET] = {
        .range =  2, .aoe =   2, .vertical =   2, .flags_1 = 0x19, .flags_2 = 0x15, .flags_3 = 0x11, .flags_4 = 0x22,
        .element = 0x20, .formula = 78, .x =   0, .y =  12, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DRAGON_FIRE_BRACELET] = {
        .range =  2, .aoe =   2, .vertical =   2, .flags_1 = 0x19, .flags_2 = 0x15, .flags_3 = 0x11, .flags_4 = 0x22,
        .element = 0x80, .formula = 78, .x =   0, .y =  12, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DRAGON_THUNDER_BRACELET] = {
        .range =  2, .aoe =   2, .vertical =   2, .flags_1 = 0x19, .flags_2 = 0x15, .flags_3 = 0x11, .flags_4 = 0x22,
        .element = 0x40, .formula = 78, .x =   0, .y =  12, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DRAGON_TAME] = {
        .range =  2, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x51, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 90, .x =   0, .y =   0, .status_infliction_id =  63, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DRAGON_CARE] = {
        .range =  2, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 91, .x =   0, .y =   0, .status_infliction_id =  94, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DRAGON_POWER_UP] = {
        .range =  2, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 92, .x =   5, .y =   2, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DRAGON_LEVEL_UP] = {
        .range =  2, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 93, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DRAGON_HOLY_BRACELET] = {
        .range =  4, .aoe =   2, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x19, .flags_3 = 0x11, .flags_4 = 0x00,
        .element = 0x02, .formula = 30, .x =   4, .y =  20, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MAGIC_SWORD_SHOCK] = {
        .range =  8, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x08,
        .element = 0x00, .formula = 67, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost = 20,
    },
    [ABILITY_ID_LIMIT_BRAVER] = {
        .range =  2, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x04,
        .element = 0x00, .formula = 78, .x =   0, .y =  12, .status_infliction_id =   0, .ct =  3, .mp_cost =  0,
    },
    [ABILITY_ID_LIMIT_CROSS_SLASH] = {
        .range =  2, .aoe =   1, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x04,
        .element = 0x00, .formula = 78, .x =   0, .y =  22, .status_infliction_id =   0, .ct =  4, .mp_cost =  0,
    },
    [ABILITY_ID_LIMIT_BLADE_BEAM] = {
        .range =  2, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x04,
        .element = 0x00, .formula = 67, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  5, .mp_cost =  0,
    },
    [ABILITY_ID_LIMIT_CLIMHAZZARD] = {
        .range =  2, .aoe =   0, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x04,
        .element = 0x00, .formula = 69, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  7, .mp_cost =  0,
    },
    [ABILITY_ID_LIMIT_METEORAIN] = {
        .range =  3, .aoe =   2, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x04,
        .element = 0x00, .formula = 78, .x =   0, .y =  26, .status_infliction_id =   0, .ct = 10, .mp_cost =  0,
    },
    [ABILITY_ID_LIMIT_FINISH_TOUCH] = {
        .range =  3, .aoe =   1, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x04,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id =  95, .ct =  5, .mp_cost =  0,
    },
    [ABILITY_ID_LIMIT_OMNISLASH] = {
        .range =  3, .aoe =   2, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x04,
        .element = 0x00, .formula = 78, .x =   0, .y =  40, .status_infliction_id =   0, .ct = 15, .mp_cost =  0,
    },
    [ABILITY_ID_LIMIT_CHERRY_BLOSSOM] = {
        .range =  3, .aoe =   2, .vertical =   0, .flags_1 = 0x05, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x04,
        .element = 0x00, .formula = 78, .x =   0, .y =  60, .status_infliction_id =   0, .ct = 20, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_CHOCOBO_CHOCO_ATTACK] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x92,
        .element = 0x00, .formula =  1, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_BLACK_CHOCOBO_CHOCO_BALL] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x02,
        .element = 0x00, .formula = 49, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_BLACK_CHOCOBO_CHOCO_METEOR] = {
        .range =  5, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 78, .x =   0, .y =   4, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_CHOCOBO_CHOCO_ESUNA] = {
        .range =  0, .aoe =   1, .vertical =   2, .flags_1 = 0x02, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 81, .x =  65, .y =   0, .status_infliction_id = 100, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_CHOCOBO_CHOCO_CURE] = {
        .range =  0, .aoe =   1, .vertical =   2, .flags_1 = 0x02, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 76, .x =   0, .y =   3, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_GOBLIN_TACKLE] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x92,
        .element = 0x00, .formula =  1, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_GOBLIN_PUNCH] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x12,
        .element = 0x00, .formula = 79, .x =  35, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_BLACK_GOBLIN_TURN_PUNCH] = {
        .range =  0, .aoe =   1, .vertical =   1, .flags_1 = 0x03, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x01,
        .element = 0x00, .formula = 49, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_GOBLIN_EYE_GOUGE] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x12,
        .element = 0x00, .formula = 80, .x =  45, .y =   0, .status_infliction_id =  48, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_GOBBLEDEGUCK_MUTILATE] = {
        .range =  1, .aoe =   0, .vertical =   0, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x02,
        .element = 0x00, .formula = 77, .x =  30, .y =  75, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_BOMB_BITE] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x92,
        .element = 0x00, .formula =  1, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_BOMB_SMALL_BOMB] = {
        .range =  1, .aoe =   0, .vertical =   0, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x02,
        .element = 0x00, .formula = 78, .x =   0, .y =   4, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_BOMB_SELF_DESTRUCT] = {
        .range =  0, .aoe =   2, .vertical =   3, .flags_1 = 0x02, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x01,
        .element = 0x00, .formula = 82, .x =   0, .y =   0, .status_infliction_id = 101, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_GRENADE_FLAME_ATTACK] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x02,
        .element = 0x80, .formula = 78, .x =   0, .y =   3, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_EXPLOSIVE_SPARK] = {
        .range =  0, .aoe =   2, .vertical =   1, .flags_1 = 0x02, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x01,
        .element = 0x80, .formula = 78, .x =   0, .y =   2, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_RED_PANTHER_SCRATCH] = {
        .range =  1, .aoe =   0, .vertical =   3, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x92,
        .element = 0x00, .formula =  1, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_RED_PANTHER_CAT_KICK] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x02,
        .element = 0x00, .formula = 55, .x =   0, .y =   8, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_CUAR_BLASTER] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x22,
        .element = 0x00, .formula = 61, .x =  30, .y =   0, .status_infliction_id = 102, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_RED_PANTHER_POISON_NAIL] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x12,
        .element = 0x00, .formula = 80, .x =  40, .y =   0, .status_infliction_id =  39, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_VAMPIRE_BLOOD_SUCK] = {
        .range =  1, .aoe =   0, .vertical =   0, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x12,
        .element = 0x00, .formula = 71, .x =   0, .y =  25, .status_infliction_id = 107, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_PISCO_DEMON_TENTACLE] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x92,
        .element = 0x00, .formula =  1, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_PISCO_DEMON_BLACK_INK] = {
        .range =  2, .aoe =   2, .vertical =   2, .flags_1 = 0x19, .flags_2 = 0x15, .flags_3 = 0x11, .flags_4 = 0x22,
        .element = 0x00, .formula = 80, .x =  50, .y =   0, .status_infliction_id =  48, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_SQUIDLARKIN_ODD_SOUNDWAVE] = {
        .range =  0, .aoe =   2, .vertical =   1, .flags_1 = 0x02, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x01,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id =  55, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_SQUIDLARKIN_MIND_BLAST] = {
        .range =  3, .aoe =   1, .vertical =   1, .flags_1 = 0x00, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 61, .x =  35, .y =   0, .status_infliction_id = 103, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_MINDFLARE_LEVEL_BLAST] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 89, .x =  60, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_SKELETON_KNIFE_HAND] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x92,
        .element = 0x00, .formula =  1, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_SKELETON_THUNDER_SOUL] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x22,
        .element = 0x40, .formula = 78, .x =   0, .y =   2, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_SKELETON_AQUA_SOUL] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x22,
        .element = 0x04, .formula = 78, .x =   0, .y =   2, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_BONE_SNATCH_ICE_SOUL] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x22,
        .element = 0x20, .formula = 78, .x =   0, .y =   2, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_LIVING_BONE_WIND_SOUL] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x22,
        .element = 0x10, .formula = 78, .x =   0, .y =   3, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_GHOUL_THROW_SPIRIT] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0xa2,
        .element = 0x00, .formula =  1, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_REVNANT_ZOMBIE_TOUCH] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x12,
        .element = 0x00, .formula = 80, .x =  45, .y =   0, .status_infliction_id = 108, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_GHOUL_SLEEP_TOUCH] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x12,
        .element = 0x00, .formula = 80, .x =  40, .y =   0, .status_infliction_id = 109, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_GUST_DRAIN_TOUCH] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x12,
        .element = 0x00, .formula = 77, .x =  60, .y =  34, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_GHOUL_GREASE_TOUCH] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x12,
        .element = 0x00, .formula = 80, .x =  50, .y =   0, .status_infliction_id = 110, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_FLOTIBALL_WING_ATTACK] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x92,
        .element = 0x00, .formula =  1, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_AHRIMAN_LOOK_OF_DEVIL] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x22,
        .element = 0x00, .formula = 80, .x =  35, .y =   0, .status_infliction_id = 111, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_FLOTIBALL_LOOK_OF_FRIGHT] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x22,
        .element = 0x00, .formula = 98, .x =  40, .y =  10, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_PLAGUE_CIRCLE] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 86, .x =  55, .y =   2, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_AHRIMAN_DEATH_SENTENCE] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x30, .flags_4 = 0x00,
        .element = 0x00, .formula = 61, .x =  40, .y =   0, .status_infliction_id =  61, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_JURAVIS_SCRATCH_UP] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x92,
        .element = 0x00, .formula =  1, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_STEEL_HAWK_BEAK] = {
        .range =  1, .aoe =   0, .vertical =   0, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x12,
        .element = 0x00, .formula = 80, .x =  37, .y =   0, .status_infliction_id = 112, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_STEEL_HAWK_SHINE_LOVER] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x51, .flags_3 = 0x10, .flags_4 = 0x12,
        .element = 0x00, .formula = 39, .x = 200, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_JURAVIS_FEATHER_BOMB] = {
        .range =  3, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 78, .x =   0, .y =   2, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_COCATORIS_BEAKING] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x12,
        .element = 0x00, .formula = 85, .x =  45, .y =   2, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_URIBO_STRAIGHT_DASH] = {
        .range =  1, .aoe =   0, .vertical =   0, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x92,
        .element = 0x00, .formula =  1, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_PORKY_NOSE_BRACELET] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x51, .flags_3 = 0x11, .flags_4 = 0x00,
        .element = 0x00, .formula = 41, .x =  40, .y =   0, .status_infliction_id =  62, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_URIBO_OINK] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x11, .flags_4 = 0x00,
        .element = 0x00, .formula = 53, .x =  70, .y = 100, .status_infliction_id =  32, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_PORKY_POOH] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x11, .flags_4 = 0x00,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id = 104, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_WILDBOW_PLEASE_EAT] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 87, .x =   0, .y =   0, .status_infliction_id =  96, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_WOODMAN_LEAF_DANCE] = {
        .range =  0, .aoe =   1, .vertical =   0, .flags_1 = 0x03, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x81,
        .element = 0x00, .formula = 78, .x =   0, .y =   3, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_WOODMAN_PROTECT_SPIRIT] = {
        .range =  0, .aoe =   1, .vertical =   0, .flags_1 = 0x03, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x01,
        .element = 0x00, .formula = 81, .x =  45, .y =   0, .status_infliction_id =  35, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_TRENT_CLAM_SPIRIT] = {
        .range =  0, .aoe =   1, .vertical =   0, .flags_1 = 0x03, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x01,
        .element = 0x00, .formula = 81, .x =  45, .y =   0, .status_infliction_id =  36, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_TRENT_SPIRIT_OF_LIFE] = {
        .range =  0, .aoe =   1, .vertical =   0, .flags_1 = 0x03, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x01,
        .element = 0x00, .formula = 76, .x =   0, .y =   2, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_TAIJU_MAGIC_SPIRIT] = {
        .range =  0, .aoe =   1, .vertical =   0, .flags_1 = 0x03, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x01,
        .element = 0x00, .formula = 84, .x =   0, .y =   1, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_BULL_DEMON_SHAKE_OFF] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x92,
        .element = 0x00, .formula =  1, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_MINITAURUS_WAVE_AROUND] = {
        .range =  0, .aoe =   1, .vertical =   1, .flags_1 = 0x03, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x11,
        .element = 0x00, .formula = 49, .x =   0, .y =   1, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_SACRED_MIMIC_TITAN] = {
        .range =  0, .aoe =   2, .vertical =   1, .flags_1 = 0x03, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x01,
        .element = 0x08, .formula = 78, .x =   0, .y =   3, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_BULL_DEMON_GATHER_POWER] = {
        .range =  0, .aoe =   0, .vertical =   0, .flags_1 = 0x02, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 54, .x =   0, .y =   2, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_MINITAURUS_BLOW_FIRE] = {
        .range =  2, .aoe =   2, .vertical =   2, .flags_1 = 0x19, .flags_2 = 0x15, .flags_3 = 0x11, .flags_4 = 0x22,
        .element = 0x80, .formula = 78, .x =   0, .y =   4, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_MORBOL_TENTACLE] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x92,
        .element = 0x00, .formula =  1, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_MORBOL_LICK] = {
        .range =  1, .aoe =   0, .vertical =   0, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id =  47, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_OCHU_GOO] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x12,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id =  45, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_MORBOL_BAD_BRACELET] = {
        .range =  0, .aoe =   2, .vertical =   0, .flags_1 = 0x03, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x01,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id = 105, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_GREAT_MORBOL_MOLDBALL_VIRUS] = {
        .range =  1, .aoe =   0, .vertical =   0, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x02,
        .element = 0x00, .formula = 88, .x =   5, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_BEHEMOTH_STAB_UP] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x92,
        .element = 0x00, .formula =  1, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_BEHEMOTH_SUDDEN_CRY] = {
        .range =  1, .aoe =   0, .vertical =   0, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x12,
        .element = 0x00, .formula = 49, .x =   0, .y =   2, .status_infliction_id =  41, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_NIGHT_MAGIC_HURRICANE] = {
        .range =  4, .aoe =   2, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x10, .formula = 83, .x =  50, .y =  34, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_NIGHT_MAGIC_ULMAGUEST] = {
        .range =  4, .aoe =   2, .vertical =   1, .flags_1 = 0x00, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 67, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DARK_MAGIC_GIGA_FLARE] = {
        .range =  4, .aoe =   2, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x10, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 78, .x =   0, .y =   7, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_DRAGON_DASH] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x92,
        .element = 0x00, .formula =  1, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_DRAGON_TAIL_SWING] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x12,
        .element = 0x00, .formula = 55, .x =   0, .y =  15, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BREATH_ICE_BRACELET] = {
        .range =  2, .aoe =   2, .vertical =   2, .flags_1 = 0x19, .flags_2 = 0x15, .flags_3 = 0x11, .flags_4 = 0x22,
        .element = 0x20, .formula = 78, .x =   0, .y =   5, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BREATH_FIRE_BRACELET] = {
        .range =  2, .aoe =   2, .vertical =   2, .flags_1 = 0x19, .flags_2 = 0x15, .flags_3 = 0x11, .flags_4 = 0x22,
        .element = 0x80, .formula = 78, .x =   0, .y =   5, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BREATH_THUNDER_BRACELET] = {
        .range =  2, .aoe =   2, .vertical =   2, .flags_1 = 0x19, .flags_2 = 0x15, .flags_3 = 0x11, .flags_4 = 0x22,
        .element = 0x40, .formula = 78, .x =   0, .y =   5, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_HYUDRA_TRIPLE_ATTACK] = {
        .range =  1, .aoe =   1, .vertical =   1, .flags_1 = 0x11, .flags_2 = 0x13, .flags_3 = 0x10, .flags_4 = 0x92,
        .element = 0x00, .formula =  1, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_HYUDRA_TRIPLE_BRACELET] = {
        .range =  2, .aoe =   2, .vertical =   2, .flags_1 = 0x19, .flags_2 = 0x13, .flags_3 = 0x11, .flags_4 = 0x02,
        .element = 0x00, .formula = 83, .x = 120, .y =  50, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_HYDRA_TRIPLE_THUNDER] = {
        .range =  4, .aoe =   1, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x19, .flags_3 = 0x11, .flags_4 = 0x00,
        .element = 0x40, .formula = 94, .x =   2, .y =  12, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_HYDRA_TRIPLE_FLAME] = {
        .range =  4, .aoe =   1, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x19, .flags_3 = 0x11, .flags_4 = 0x00,
        .element = 0x80, .formula = 94, .x =   2, .y =  24, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_MONSTER_TIAMAT_DARK_WHISPER] = {
        .range =  4, .aoe =   1, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x19, .flags_3 = 0x11, .flags_4 = 0x00,
        .element = 0x01, .formula = 94, .x =   5, .y =   1, .status_infliction_id = 113, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DARK_CLOUD_SNAKE_CARRIER] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x13,
        .element = 0x00, .formula = 49, .x =   0, .y =   5, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_DARK_CLOUD_POISON_FROG] = {
        .range =  4, .aoe =   2, .vertical =   1, .flags_1 = 0x00, .flags_2 = 0x11, .flags_3 = 0x12, .flags_4 = 0x01,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id = 116, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_PHANTOM_MIDGAR_SWARM] = {
        .range =  4, .aoe =   2, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x32, .flags_4 = 0x01,
        .element = 0x00, .formula = 78, .x =   0, .y =  24, .status_infliction_id =   0, .ct = 10, .mp_cost =  0,
    },
    [ABILITY_ID_DARK_MAGIC_LIFEBREAK] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x12, .flags_4 = 0x01,
        .element = 0x00, .formula = 67, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  2, .mp_cost =  0,
    },
    [ABILITY_ID_NIGHT_MAGIC_NANOFLARE] = {
        .range =  4, .aoe =   2, .vertical =   1, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x12, .flags_4 = 0x01,
        .element = 0x00, .formula = 95, .x =   0, .y =   5, .status_infliction_id =   0, .ct =  5, .mp_cost =  0,
    },
    [ABILITY_ID_CHAOS_GRAND_CROSS] = {
        .range =  4, .aoe =   2, .vertical =   2, .flags_1 = 0x00, .flags_2 = 0x41, .flags_3 = 0x12, .flags_4 = 0x01,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id = 106, .ct =  5, .mp_cost =  0,
    },
    [ABILITY_ID_WORK_DESTROY] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x80,
        .element = 0x00, .formula = 66, .x =   8, .y =  10, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_WORK_COMPRESS] = {
        .range =  1, .aoe =   0, .vertical =   2, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 66, .x =   6, .y =  12, .status_infliction_id =  41, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_WORK_DISPOSE] = {
        .range =  8, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 66, .x =   4, .y =  10, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_WORK_CRUSH] = {
        .range =  1, .aoe =   0, .vertical =   0, .flags_1 = 0x09, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 66, .x =   4, .y =  16, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BYBLOS_ENERGY] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 60, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_BYBLOS_PARASITE] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x01, .flags_2 = 0x11, .flags_3 = 0x10, .flags_4 = 0x00,
        .element = 0x00, .formula = 56, .x =   0, .y =   0, .status_infliction_id = 105, .ct =  0, .mp_cost =  0,
    },
    [357] = {
        .range = 15, .aoe =  15, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00,
        .element = 0x00, .formula =  8, .x =   0, .y =   6, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [358] = {
        .range = 15, .aoe =  15, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00,
        .element = 0x00, .formula =  8, .x =   0, .y =   6, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
    [359] = {
        .range =  4, .aoe =   0, .vertical =   0, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00,
        .element = 0x00, .formula = 14, .x = 200, .y = 100, .status_infliction_id =  41, .ct =  0, .mp_cost =  0,
    },
    [360] = {
        .range = 15, .aoe =  15, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x =  50, .y =   0, .status_infliction_id =  35, .ct =  0, .mp_cost =  0,
    },
    [361] = {
        .range = 15, .aoe =  15, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x =   0, .y =   0, .status_infliction_id =  36, .ct =  0, .mp_cost =  0,
    },
    [362] = {
        .range = 15, .aoe =  15, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x =   6, .y =   0, .status_infliction_id =  36, .ct =  0, .mp_cost =  0,
    },
    [363] = {
        .range = 15, .aoe =  15, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x =  16, .y =   0, .status_infliction_id =  36, .ct =  0, .mp_cost =  0,
    },
    [364] = {
        .range = 15, .aoe =  15, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x =  46, .y =   0, .status_infliction_id =  36, .ct =  0, .mp_cost =  0,
    },
    [365] = {
        .range = 15, .aoe =  15, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x =  37, .y =   0, .status_infliction_id =  36, .ct =  0, .mp_cost =  0,
    },
    [366] = {
        .range = 15, .aoe =  15, .vertical =   3, .flags_1 = 0x00, .flags_2 = 0x00, .flags_3 = 0x00, .flags_4 = 0x00,
        .element = 0x00, .formula = 11, .x = 135, .y =   0, .status_infliction_id =  36, .ct =  0, .mp_cost =  0,
    },
    [ABILITY_ID_FROG_ATTACK] = {
        .range =  1, .aoe =   0, .vertical =   1, .flags_1 = 0x09, .flags_2 = 0x01, .flags_3 = 0x18, .flags_4 = 0x82,
        .element = 0x00, .formula =  1, .x =   0, .y =   0, .status_infliction_id =   0, .ct =  0, .mp_cost =  0,
    },
};
/* clang-format on */

/* clang-format off */
u8 g_item_ability_item_ids[14] = {
          ITEM_ID_POTION,
       ITEM_ID_HI_POTION,
        ITEM_ID_X_POTION,
           ITEM_ID_ETHER,
        ITEM_ID_HI_ETHER,
          ITEM_ID_ELIXIR,
        ITEM_ID_ANTIDOTE,
        ITEM_ID_EYE_DROP,
      ITEM_ID_ECHO_GRASS,
    ITEM_ID_MAIDENS_KISS,
            ITEM_ID_SOFT,
      ITEM_ID_HOLY_WATER,
          ITEM_ID_REMEDY,
    ITEM_ID_PHOENIX_DOWN,
};
/* clang-format on */

/* clang-format off */
u8 g_ability_throw_item_types[ABILITY_ID_JUMP_FIRST - ABILITY_ID_THROW_FIRST] = {
        ITEM_TYPE_SHURIKEN,
           ITEM_TYPE_KNIFE,
           ITEM_TYPE_SWORD,
          ITEM_TYPE_HAMMER,
          ITEM_TYPE_KATANA,
     ITEM_TYPE_NINJA_SWORD,
             ITEM_TYPE_AXE,
           ITEM_TYPE_SPEAR,
           ITEM_TYPE_STICK,
    ITEM_TYPE_KNIGHT_SWORD,
      ITEM_TYPE_DICTIONARY,
            ITEM_TYPE_BALL,
};
/* clang-format on */

/* clang-format off */
ability_jump_record_t g_ability_jump_data[12] = {
    [0]  = { .range = 2, .vertical = 0 },
    [1]  = { .range = 3, .vertical = 0 },
    [2]  = { .range = 4, .vertical = 0 },
    [3]  = { .range = 5, .vertical = 0 },
    [4]  = { .range = 8, .vertical = 0 },
    [5]  = { .range = 0, .vertical = 2 },
    [6]  = { .range = 0, .vertical = 3 },
    [7]  = { .range = 0, .vertical = 4 },
    [8]  = { .range = 0, .vertical = 5 },
    [9]  = { .range = 0, .vertical = 6 },
    [10] = { .range = 0, .vertical = 7 },
    [11] = { .range = 0, .vertical = 8 },
};
/* clang-format on */

/* clang-format off */
ability_charge_record_t g_ability_charge_data[8] = {
    [0] = { .ct =  4, .power =  1 },
    [1] = { .ct =  5, .power =  2 },
    [2] = { .ct =  6, .power =  3 },
    [3] = { .ct =  8, .power =  4 },
    [4] = { .ct = 10, .power =  5 },
    [5] = { .ct = 14, .power =  7 },
    [6] = { .ct = 20, .power = 10 },
    [7] = { .ct = 35, .power = 20 },
};
/* clang-format on */

/* clang-format off */
u8 g_ability_math_rsm_data[ABILITY_ID_COUNT - ABILITY_ID_MATH_FIRST] = {
    0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05,
    0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13,
    0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21,
    0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f,
    0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d,
    0x3e, 0x3f, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b,
    0x4c, 0x4d, 0x4e, 0x4f, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x00, 0x00,
};
/* clang-format on */

/* innate_abilities holds four little-endian u16 ability ids. */
/* clang-format off */
job_data_t g_job_data[JOB_ID_COUNT] = {
    [JOB_ID_SQUIRE_RAMZA_CHAPTER_1] = {
        .skillset = SKILLSET_ID_GUTS_RAMZA_CHAPTER_1,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xd0, 0x40, 0x04, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 125 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 105 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  95, .multiplier = 107 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  49, .multiplier = 111 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  48, .multiplier = 102 },
        },
        .move = 4, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_SQUIRE_RAMZA_CHAPTER_2_3] = {
        .skillset = SKILLSET_ID_GUTS_RAMZA_CHAPTER_2_3,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xd0, 0x40, 0x1d, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 125 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 105 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  95, .multiplier = 107 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  49, .multiplier = 111 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  48, .multiplier = 102 },
        },
        .move = 4, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_SQUIRE_RAMZA_CHAPTER_4] = {
        .skillset = SKILLSET_ID_GUTS_RAMZA_CHAPTER_4,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xd8, 0x40, 0x1d, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 125 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 105 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  95, .multiplier = 107 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  49, .multiplier = 111 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  48, .multiplier = 102 },
        },
        .move = 4, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_SQUIRE_DELITA] = {
        .skillset = SKILLSET_ID_GUTS_DELITA,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xd0, 0x40, 0x04, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 130 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 120 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 4, .jump =   3, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_HOLY_KNIGHT_DELITA] = {
        .skillset = SKILLSET_ID_HOLY_SWORD_DELITA,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xd0, 0x40, 0x19, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 135 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 110 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 120 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 105 },
        },
        .move = 4, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x44, 0x06, 0x00, 0x21 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ARC_KNIGHT_DELITA] = {
        .skillset = SKILLSET_ID_MIGHTY_SWORD_DELITA,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xd8, 0x40, 0x19, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 150 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 120 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 120 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 110 },
        },
        .move = 4, .jump =   3, .class_evade = 15,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x44, 0x06, 0x00, 0x20 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_SQUIRE_ALGUS] = {
        .skillset = SKILLSET_ID_BASIC_SKILL_ALGUS,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xd0, 0x40, 0x04, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 120 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 110 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 4, .jump =   3, .class_evade = 15,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ARC_KNIGHT_ZALBAG] = {
        .skillset = SKILLSET_ID_DESTROY_SWORD,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x98, 0x00, 0x19, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 168 },
            [UNIT_RAW_STAT_MP]              = { .growth =  12, .multiplier =  80 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  97, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  38, .multiplier = 120 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  48, .multiplier = 100 },
        },
        .move = 4, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_LUNE_KNIGHT_DYCEDARG] = {
        .skillset = SKILLSET_ID_SWORD_SKILL_DYCEDARG,
        .innate_abilities = { 0xd2, 0x01, 0xd4, 0x01, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x98, 0x00, 0x19, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 170 },
            [UNIT_RAW_STAT_MP]              = { .growth =   9, .multiplier = 103 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  95, .multiplier = 110 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  48, .multiplier = 105 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  42, .multiplier = 100 },
        },
        .move = 4, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x30, 0xd4, 0x38, 0x82, 0x3d },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_DUKE_LARG] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_DUKE_GOLTANA] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_PRINCESS_OVELIA] = {
        .skillset = SKILLSET_ID_HOLY_MAGIC_OVELIA,
        .innate_abilities = { 0xd2, 0x01, 0xd4, 0x01, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x80, 0x04, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 4, .jump =   3, .class_evade = 20,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0xc0, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_HOLY_SWORDSMAN_ORLANDU] = {
        .skillset = SKILLSET_ID_ALL_SWORDSKILL,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xbc, 0x00, 0x1d, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 160 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 120 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  98, .multiplier = 110 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  42, .multiplier = 122 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  42, .multiplier = 100 },
        },
        .move = 4, .jump =   3, .class_evade = 20,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_HIGH_PRIEST_FUNERAL] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_DRAGONER_REIS] = {
        .skillset = SKILLSET_ID_DRAGON,
        .innate_abilities = { 0xd9, 0x01, 0xdd, 0x01, 0xde, 0x01, 0xd6, 0x01 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x0c },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   5, .multiplier = 140 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier = 115 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  95, .multiplier = 120 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 120 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  38, .multiplier = 110 },
        },
        .move = 3, .jump =   3, .class_evade =  7,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_HOLY_PRIEST_ZALMO] = {
        .skillset = SKILLSET_ID_WHITE_AID,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x81, 0x82, 0x84, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 160 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 200 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 120, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier =  90 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  49, .multiplier = 150 },
        },
        .move = 4, .jump =   3, .class_evade =  9,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x30, 0xc4, 0x36, 0x82, 0x3d },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_DARK_KNIGHT_GAFGARION_ENEMY] = {
        .skillset = SKILLSET_ID_DARK_SWORD_GAFGARION_ENEMY,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x90, 0x00, 0x19, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 150 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 120 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  90 },
        },
        .move = 3, .jump =   3, .class_evade = 15,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0xc4, 0x18, 0x00, 0x20 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_HELL_KNIGHT_MALAK_INNATE_KO] = {
        .skillset = SKILLSET_ID_UN_TRUTH,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   0, .multiplier =   0 },
            [UNIT_RAW_STAT_MP]              = { .growth =   0, .multiplier =   0 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =   0, .multiplier =   0 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =   0, .multiplier =   0 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   0, .multiplier =   0 },
        },
        .move = 4, .jump =   3, .class_evade =  8,
        .status_sets = {
            .innate   = { 0x20, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0xdf, 0xfd, 0xff, 0xfe, 0xff },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_BISHOP_SIMON] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  15, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 180 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_CLERIC_ALMA_STARTING_KO] = {
        .skillset = SKILLSET_ID_HOLY_MAGIC_ALMA_ULTIMA,
        .innate_abilities = { 0xd2, 0x01, 0xd4, 0x01, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x80, 0x04, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 150 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 115 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 160 },
        },
        .move = 4, .jump =   3, .class_evade = 24,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x20, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ASTROLOGIST_OLAN] = {
        .skillset = SKILLSET_ID_STARRY_HEAVEN,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x02, 0x04, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 140 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 108 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  95, .multiplier = 125 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  55, .multiplier = 130 },
        },
        .move = 3, .jump =   4, .class_evade = 15,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x30, 0x50, 0x1e, 0x00, 0x3d },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ENGINEER_MUSTADIO_JOIN] = {
        .skillset = SKILLSET_ID_SNIPE_MUSTADIO_JOIN,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x20, 0x04, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  13, .multiplier =  75 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 115 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier =  95 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 3, .jump =   4, .class_evade = 18,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_DARK_KNIGHT_GAFGARION_GUEST] = {
        .skillset = SKILLSET_ID_DARK_SWORD_GAFGARION_GUEST,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x90, 0x00, 0x19, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 150 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 120 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  90 },
        },
        .move = 3, .jump =   3, .class_evade = 15,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_CARDINAL_DRACLAU] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xc0, 0x00, 0x00, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_HEAVEN_KNIGHT_RAFA_GUEST] = {
        .skillset = SKILLSET_ID_TRUTH_RAFA_GUEST,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x80, 0x84, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier =  90 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 115 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier =  80 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_HELL_KNIGHT_MALAK] = {
        .skillset = SKILLSET_ID_UN_TRUTH,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x80, 0x84, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 110 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 110 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 105 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 4, .jump =   3, .class_evade =  8,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ARC_KNIGHT_ELMDOR] = {
        .skillset = SKILLSET_ID_SWORD_SPIRIT_ELMDOR,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x84, 0x00, 0x1d, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   9, .multiplier = 180 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier = 120 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 120 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  40, .multiplier = 120 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  42, .multiplier = 100 },
        },
        .move = 3, .jump =   5, .class_evade = 16,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x30, 0xd4, 0x3e, 0x82, 0x3d },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_DELITAS_SIS_TETA] = {
        .skillset = SKILLSET_ID_MAGIC,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   0, .multiplier =   0 },
            [UNIT_RAW_STAT_MP]              = { .growth =   0, .multiplier =   0 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =   0, .multiplier =   0 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =   0, .multiplier =   0 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   0, .multiplier =   0 },
        },
        .move = 0, .jump =   0, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x20, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0xdf, 0xfd, 0xff, 0xfe, 0xff },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ARC_DUKE_BARINTEN] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_HOLY_KNIGHT_AGRIAS_JOIN] = {
        .skillset = SKILLSET_ID_HOLY_SWORD_AGRIAS_JOIN,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x98, 0x00, 0x19, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 140 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade = 25,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_TEMPLE_KNIGHT_BEOWULF] = {
        .skillset = SKILLSET_ID_MAGIC_SWORD,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xd8, 0x00, 0x19, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 122 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 145 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 105 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  48, .multiplier = 125 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  45, .multiplier = 105 },
        },
        .move = 4, .jump =   3, .class_evade = 14,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_WHITE_KNIGHT_WIEGRAF_CHAPTER_1] = {
        .skillset = SKILLSET_ID_HOLY_SWORD_WIEGRAF_CHAPTER_1,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x98, 0x00, 0x19, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 140 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 150 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 116 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x30, 0xd4, 0x3e, 0x00, 0x31 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ARC_WITCH_BALMAFULA] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xc0, 0x00, 0x00, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ENGINEER_MUSTADIO_GUEST] = {
        .skillset = SKILLSET_ID_SNIPE_MUSTADIO_GUEST,
        .innate_abilities = { 0xdb, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x20, 0x04, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  13, .multiplier =  75 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 115 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier =  95 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 3, .jump =   4, .class_evade = 18,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_BI_COUNT_RUDVICH] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_DIVINE_KNIGHT_VORMAV] = {
        .skillset = SKILLSET_ID_MIGHTY_SWORD_VORMAV,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x98, 0x00, 0x19, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   9, .multiplier = 165 },
            [UNIT_RAW_STAT_MP]              = { .growth =   9, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 115 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  37, .multiplier = 124 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 4, .jump =   3, .class_evade = 25,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x30, 0xd4, 0x3e, 0x82, 0x3d },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_DIVINE_KNIGHT_ROFEL] = {
        .skillset = SKILLSET_ID_MIGHTY_SWORD_ROFEL,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x98, 0x00, 0x19, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 150 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 115 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  38, .multiplier = 122 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 4, .jump =   3, .class_evade = 21,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x30, 0xd4, 0x3e, 0x82, 0x3d },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_KNIGHT_BLADE_IZLUDE] = {
        .skillset = SKILLSET_ID_BATTLE_SKILL_IZLUDE,
        .innate_abilities = { 0xd5, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xb8, 0x01, 0x19, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 155 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier =  50 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 110 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  48, .multiplier = 120 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  50 },
        },
        .move = 4, .jump =   4, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x30, 0xd4, 0x3e, 0x82, 0x3d },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_SORCERER_KLETIAN] = {
        .skillset = SKILLSET_ID_ALL_MAGIC_KLETIAN,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x81, 0x80, 0x84, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 125 },
            [UNIT_RAW_STAT_MP]              = { .growth =   8, .multiplier = 140 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 105 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  55, .multiplier =  80 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  49, .multiplier = 125 },
        },
        .move = 3, .jump =   3, .class_evade = 14,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x30, 0xd4, 0x3e, 0x82, 0x35 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_WHITE_KNIGHT_WIEGRAF_CHAPTER_3] = {
        .skillset = SKILLSET_ID_HOLY_SWORD_WIEGRAF_CHAPTER_3,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x98, 0x00, 0x19, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 165 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 150 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 110 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 120 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  95 },
        },
        .move = 3, .jump =   3, .class_evade = 15,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x30, 0xd4, 0x3e, 0x82, 0x3d },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_HEAVEN_KNIGHT_RAFA_JOIN] = {
        .skillset = SKILLSET_ID_TRUTH_RAFA_JOIN,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x80, 0x84, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 115 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_DIVINE_KNIGHT_MELIADOUL_JOIN] = {
        .skillset = SKILLSET_ID_MIGHTY_SWORD_MELIADOUL_JOIN,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x98, 0x11, 0x19, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 125 },
            [UNIT_RAW_STAT_MP]              = { .growth =  15, .multiplier =  80 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 105 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 120 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  90 },
        },
        .move = 4, .jump =   3, .class_evade = 12,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ENGINEER_BALK] = {
        .skillset = SKILLSET_ID_SNIPE_BALK,
        .innate_abilities = { 0xd2, 0x01, 0xd4, 0x01, 0xd9, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0xc0, 0x30, 0x05, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   8, .multiplier = 140 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 125 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  46, .multiplier = 120 },
        },
        .move = 4, .jump =   3, .class_evade = 18,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x30, 0xd4, 0x3e, 0x82, 0x35 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_CLERIC_ALMA_INNATE_KO] = {
        .skillset = SKILLSET_ID_HOLY_MAGIC_ALMA_ULTIMA,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   0, .multiplier =   0 },
            [UNIT_RAW_STAT_MP]              = { .growth =   0, .multiplier =   0 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =   0, .multiplier =   0 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =   0, .multiplier =   0 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   0, .multiplier =   0 },
        },
        .move = 4, .jump =   3, .class_evade = 18,
        .status_sets = {
            .innate   = { 0x20, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0xdf, 0xfd, 0xff, 0xfe, 0xff },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ASSASSIN_CELIA] = {
        .skillset = SKILLSET_ID_USE_HAND_CELIA,
        .innate_abilities = { 0xdd, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x84, 0x00, 0x04, 0xbe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   9, .multiplier = 160 },
            [UNIT_RAW_STAT_MP]              = { .growth =   8, .multiplier = 125 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 105, .multiplier = 110 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 120 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  45, .multiplier = 125 },
        },
        .move = 4, .jump =   8, .class_evade = 30,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x20, 0xc0, 0x16, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ASSASSIN_LEDE] = {
        .skillset = SKILLSET_ID_USE_HAND_LEDE,
        .innate_abilities = { 0xdd, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xa0, 0x00, 0x04, 0xbe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   9, .multiplier = 155 },
            [UNIT_RAW_STAT_MP]              = { .growth =   8, .multiplier = 125 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 110, .multiplier = 115 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 120 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  45, .multiplier = 125 },
        },
        .move = 4, .jump =   8, .class_evade = 28,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x20, 0xc0, 0x16, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_DIVINE_KNIGHT_MELIADOUL_ENEMY] = {
        .skillset = SKILLSET_ID_MIGHTY_SWORD_MELIADOUL_ENEMY,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x98, 0x10, 0x19, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 125 },
            [UNIT_RAW_STAT_MP]              = { .growth =  15, .multiplier =  80 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 105 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 120 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  90 },
        },
        .move = 4, .jump =   3, .class_evade = 12,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x20, 0xc0, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_CLERIC_ALMA] = {
        .skillset = SKILLSET_ID_HOLY_MAGIC_ALMA,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x80, 0x04, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier =  90 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 105 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 160 },
        },
        .move = 4, .jump =   3, .class_evade = 18,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_PHONY_SAINT_AJORA] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_SOLDIER_CLOUD] = {
        .skillset = SKILLSET_ID_LIMIT,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x90, 0x00, 0x06, 0xbe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 125 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier = 116 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  42, .multiplier = 123 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  46, .multiplier = 120 },
        },
        .move = 3, .jump =   3, .class_evade = 20,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ARC_KNIGHT_ZALBAG_VAMPIRE] = {
        .skillset = SKILLSET_ID_DESTROY_SWORD,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x98, 0x00, 0x19, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   8, .multiplier = 170 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier = 105 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  97, .multiplier = 125 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  38, .multiplier = 125 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  48, .multiplier = 105 },
        },
        .move = 4, .jump =   3, .class_evade = 22,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_HOLY_KNIGHT_AGRIAS_GUEST] = {
        .skillset = SKILLSET_ID_HOLY_SWORD_AGRIAS_GUEST,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x98, 0x00, 0x19, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 150 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  46, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade = 25,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_CHEMIST_35] = {
        .skillset = SKILLSET_ID_ITEM,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xff, 0xff, 0xff, 0xff },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  12, .multiplier =  75 },
            [UNIT_RAW_STAT_MP]              = { .growth =  16, .multiplier =  75 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  75, .multiplier =  75 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  80 },
        },
        .move = 3, .jump =   3, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_PRIEST_36] = {
        .skillset = SKILLSET_ID_WHITE_MAGIC,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xff, 0xff, 0xff, 0xff },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier =  80 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier = 120 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 110 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier =  90 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 110 },
        },
        .move = 3, .jump =   3, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_WIZARD_37] = {
        .skillset = SKILLSET_ID_BLACK_MAGIC,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xff, 0xff, 0xff, 0xff },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  12, .multiplier =  75 },
            [UNIT_RAW_STAT_MP]              = { .growth =   9, .multiplier = 120 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  60, .multiplier =  60 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 150 },
        },
        .move = 3, .jump =   3, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ORACLE_38] = {
        .skillset = SKILLSET_ID_YIN_YANG_MAGIC,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xff, 0xff, 0xff, 0xff },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  12, .multiplier =  75 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier = 110 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  60, .multiplier =  50 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 120 },
        },
        .move = 3, .jump =   3, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [57] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x00, 0x00, 0x00, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 0, .jump =   0, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [58] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xc0, 0x00, 0x00, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [59] = {
        .skillset = SKILLSET_ID_LIMIT,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  30 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  30, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   6, .multiplier = 100 },
        },
        .move = 8, .jump =   8, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_WARLOCK_VELIUS] = {
        .skillset = SKILLSET_ID_FEAR_VELIUS,
        .innate_abilities = { 0xf1, 0x01, 0xd8, 0x01, 0xe2, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  12, .multiplier =  80 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier =  86 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  95, .multiplier = 132 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  38, .multiplier = 142 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  46, .multiplier = 140 },
        },
        .move = 5, .jump =   5, .class_evade = 18,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x70, 0xd5, 0xfe, 0xc2, 0xf5 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_KNIGHT_UNDEAD] = {
        .skillset = SKILLSET_ID_SWORD_SKILL_UNDEAD,
        .innate_abilities = { 0xde, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x98, 0x40, 0x19, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   9, .multiplier = 130 },
            [UNIT_RAW_STAT_MP]              = { .growth =  15, .multiplier =  80 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 110 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  40, .multiplier = 125 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  80 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x10, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x64, 0x30, 0xc0, 0x21 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ANGEL_OF_DEATH_ZALERA] = {
        .skillset = SKILLSET_ID_FEAR_ZALERA,
        .innate_abilities = { 0xf1, 0x01, 0xfb, 0x01, 0xe2, 0x01, 0xde, 0x01 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  12, .multiplier =  85 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  90, .multiplier = 133 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  38, .multiplier = 145 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  46, .multiplier = 140 },
        },
        .move = 5, .jump =   4, .class_evade = 24,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x40, 0x00, 0x00 },
            .immunity = { 0x70, 0xdd, 0xbe, 0xc2, 0xfd },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x08, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ARCHER_UNDEAD] = {
        .skillset = SKILLSET_ID_CHARGE_UNDEAD,
        .innate_abilities = { 0xde, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x18, 0x14, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 110 },
            [UNIT_RAW_STAT_MP]              = { .growth =  16, .multiplier =  65 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 105 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  45, .multiplier = 115 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  80 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x10, 0x00, 0x40, 0x00, 0x00 },
            .immunity = { 0x00, 0x64, 0x30, 0xc0, 0x21 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_REGULATOR_HASHMALUM] = {
        .skillset = SKILLSET_ID_FEAR_HASHMALUM,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xe2, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  12, .multiplier =  83 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier =  87 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 148 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  38, .multiplier = 141 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  46, .multiplier = 126 },
        },
        .move = 5, .jump =   4, .class_evade = 12,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x70, 0xdd, 0xfe, 0xc2, 0xf5 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_HOLY_ANGEL_ALTIMA] = {
        .skillset =                                       89,
        .innate_abilities = { 0x00, 0x00, 0xd8, 0x01, 0xe2, 0x01, 0xf3, 0x01 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  12, .multiplier =  70 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier =  90 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 118 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  40, .multiplier = 113 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  46, .multiplier = 120 },
        },
        .move = 5, .jump =   4, .class_evade = 11,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x40, 0x00, 0x00 },
            .immunity = { 0x70, 0xdd, 0xbe, 0xc2, 0xf9 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x08, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_WIZARD_UNDEAD] = {
        .skillset = SKILLSET_ID_BLACK_MAGIC_UNDEAD,
        .innate_abilities = { 0xde, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x81, 0x00, 0x04, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =   9, .multiplier = 120 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 105 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  60, .multiplier =  60 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  48, .multiplier = 150 },
        },
        .move = 3, .jump =   3, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x10, 0x00, 0x40, 0x00, 0x00 },
            .immunity = { 0x00, 0x64, 0x30, 0xc0, 0x21 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_IMPURE_KING_QUEKLAIN] = {
        .skillset = SKILLSET_ID_FEAR_QUEKLAIN,
        .innate_abilities = { 0x00, 0x00, 0xd8, 0x01, 0xe2, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  12, .multiplier =  50 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier =  90 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 130 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  42, .multiplier = 144 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  46, .multiplier = 130 },
        },
        .move = 4, .jump =   4, .class_evade = 12,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x70, 0xdd, 0xfe, 0xc2, 0xf5 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_TIME_MAGE_UNDEAD] = {
        .skillset = SKILLSET_ID_TIME_MAGIC_UNDEAD,
        .innate_abilities = { 0xde, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x80, 0x04, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier = 120 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 110 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  65, .multiplier =  50 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  48, .multiplier = 135 },
        },
        .move = 3, .jump =   3, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x10, 0x00, 0x40, 0x00, 0x00 },
            .immunity = { 0x00, 0x64, 0x30, 0xc0, 0x21 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_GHOST_OF_FURY_ADRAMELK] = {
        .skillset = SKILLSET_ID_FEAR_ADRAMELK,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xe2, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  12, .multiplier =  90 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier =  95 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 150 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  43, .multiplier = 139 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  47, .multiplier = 110 },
        },
        .move = 5, .jump =   4, .class_evade = 19,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x70, 0xd5, 0xfe, 0xc2, 0xf5 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ORACLE_UNDEAD] = {
        .skillset = SKILLSET_ID_YIN_YANG_MAGIC_UNDEAD,
        .innate_abilities = { 0xde, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x81, 0x82, 0x84, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier =  90 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier = 110 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 110 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  60, .multiplier =  50 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  45, .multiplier = 120 },
        },
        .move = 3, .jump =   3, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x10, 0x00, 0x40, 0x00, 0x00 },
            .immunity = { 0x00, 0x64, 0x30, 0xc0, 0x21 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_SUMMONER_UNDEAD] = {
        .skillset = SKILLSET_ID_SUMMON_MAGIC_UNDEAD,
        .innate_abilities = { 0xde, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x81, 0x80, 0x04, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  12, .multiplier =  85 },
            [UNIT_RAW_STAT_MP]              = { .growth =   8, .multiplier = 125 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  70, .multiplier =  50 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  40, .multiplier = 125 },
        },
        .move = 3, .jump =   3, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x10, 0x00, 0x40, 0x00, 0x00 },
            .immunity = { 0x00, 0x64, 0x30, 0xc0, 0x21 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_HOLY_DRAGON_REIS] = {
        .skillset = SKILLSET_ID_BREATH,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier = 130 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier = 115 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  90, .multiplier = 132 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 147 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   6, .multiplier = 110 },
        },
        .move = 5, .jump = 131, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x44, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x02, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x94, .job_portrait_palette = 3,
        .monster_graphic = 0x0f,
    },
    [JOB_ID_ARCH_ANGEL_ALTIMA] = {
        .skillset = SKILLSET_ID_COMPLETE_MAGIC,
        .innate_abilities = { 0x00, 0x00, 0xae, 0x01, 0xe2, 0x01, 0xf3, 0x01 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 125 },
            [UNIT_RAW_STAT_MP]              = { .growth =  15, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  95, .multiplier = 150 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  38, .multiplier = 120 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  48, .multiplier = 130 },
        },
        .move = 8, .jump =   5, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x40, 0x00, 0x00 },
            .immunity = { 0x70, 0xfd, 0xbe, 0xc2, 0xf5 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x08, 0x00, 0x02 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_SQUIRE] = {
        .skillset = SKILLSET_ID_BASIC_SKILL,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xd2, 0x40, 0x04, 0xbe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  15, .multiplier =  75 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  60, .multiplier =  90 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  80 },
        },
        .move = 4, .jump =   3, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_CHEMIST] = {
        .skillset = SKILLSET_ID_ITEM,
        .innate_abilities = { 0xda, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xc0, 0x20, 0x04, 0xbe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  12, .multiplier =  80 },
            [UNIT_RAW_STAT_MP]              = { .growth =  16, .multiplier =  75 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  75, .multiplier =  75 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  80 },
        },
        .move = 3, .jump =   3, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_KNIGHT] = {
        .skillset = SKILLSET_ID_BATTLE_SKILL,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x98, 0x00, 0x19, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 120 },
            [UNIT_RAW_STAT_MP]              = { .growth =  15, .multiplier =  80 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  40, .multiplier = 120 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  80 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ARCHER] = {
        .skillset = SKILLSET_ID_CHARGE,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x18, 0x14, 0xbe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  16, .multiplier =  65 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  45, .multiplier = 110 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  80 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_MONK] = {
        .skillset = SKILLSET_ID_PUNCH_ART,
        .innate_abilities = { 0xd8, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0xbe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   9, .multiplier = 135 },
            [UNIT_RAW_STAT_MP]              = { .growth =  13, .multiplier =  80 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 110 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  48, .multiplier = 129 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  80 },
        },
        .move = 3, .jump =   4, .class_evade = 20,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_PRIEST] = {
        .skillset = SKILLSET_ID_WHITE_MAGIC,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x80, 0x04, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier =  80 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier = 120 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 110 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier =  90 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 110 },
        },
        .move = 3, .jump =   3, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_WIZARD] = {
        .skillset = SKILLSET_ID_BLACK_MAGIC,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x81, 0x00, 0x04, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  12, .multiplier =  75 },
            [UNIT_RAW_STAT_MP]              = { .growth =   9, .multiplier = 120 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  60, .multiplier =  60 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 150 },
        },
        .move = 3, .jump =   3, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_TIME_MAGE] = {
        .skillset = SKILLSET_ID_TIME_MAGIC,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x80, 0x04, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  12, .multiplier =  75 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier = 120 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  65, .multiplier =  50 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 130 },
        },
        .move = 3, .jump =   3, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_SUMMONER] = {
        .skillset = SKILLSET_ID_SUMMON_MAGIC,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x81, 0x80, 0x04, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  13, .multiplier =  70 },
            [UNIT_RAW_STAT_MP]              = { .growth =   8, .multiplier = 125 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier =  90 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  70, .multiplier =  50 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 125 },
        },
        .move = 3, .jump =   3, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_THIEF] = {
        .skillset = SKILLSET_ID_STEAL,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xc0, 0x00, 0x04, 0xbe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier =  90 },
            [UNIT_RAW_STAT_MP]              = { .growth =  16, .multiplier =  50 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  90, .multiplier = 110 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  60 },
        },
        .move = 4, .jump =   4, .class_evade = 25,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_MEDIATOR] = {
        .skillset = SKILLSET_ID_TALK_SKILL,
        .innate_abilities = { 0xd9, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xc0, 0x20, 0x04, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier =  80 },
            [UNIT_RAW_STAT_MP]              = { .growth =  18, .multiplier =  70 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  55, .multiplier =  75 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  75 },
        },
        .move = 3, .jump =   3, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ORACLE] = {
        .skillset = SKILLSET_ID_YIN_YANG_MAGIC,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x81, 0x82, 0x84, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  12, .multiplier =  75 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier = 110 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  60, .multiplier =  50 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 120 },
        },
        .move = 3, .jump =   3, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_GEOMANCER] = {
        .skillset = SKILLSET_ID_ELEMENTAL,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x92, 0x00, 0x14, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 110 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier =  95 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  45, .multiplier = 110 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 105 },
        },
        .move = 4, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_LANCER] = {
        .skillset = SKILLSET_ID_JUMP,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x01, 0x19, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 120 },
            [UNIT_RAW_STAT_MP]              = { .growth =  15, .multiplier =  50 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  40, .multiplier = 120 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  50 },
        },
        .move = 3, .jump =   4, .class_evade = 15,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_SAMURAI] = {
        .skillset = SKILLSET_ID_DRAW_OUT,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x84, 0x00, 0x09, 0x7e },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  12, .multiplier =  75 },
            [UNIT_RAW_STAT_MP]              = { .growth =  14, .multiplier =  90 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  45, .multiplier = 128 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  90 },
        },
        .move = 3, .jump =   3, .class_evade = 20,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_NINJA] = {
        .skillset = SKILLSET_ID_THROW,
        .innate_abilities = { 0xdd, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xe0, 0x40, 0x04, 0xbe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  12, .multiplier =  70 },
            [UNIT_RAW_STAT_MP]              = { .growth =  13, .multiplier =  50 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  80, .multiplier = 120 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  43, .multiplier = 122 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  75 },
        },
        .move = 4, .jump =   4, .class_evade = 30,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_CALCULATOR] = {
        .skillset = SKILLSET_ID_MATH_SKILL,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x02, 0x84, 0xfe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  14, .multiplier =  65 },
            [UNIT_RAW_STAT_MP]              = { .growth =  10, .multiplier =  80 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier =  50 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  70, .multiplier =  50 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  70 },
        },
        .move = 3, .jump =   3, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_BARD] = {
        .skillset = SKILLSET_ID_SING,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x04, 0x04, 0xbe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  20, .multiplier =  55 },
            [UNIT_RAW_STAT_MP]              = { .growth =  20, .multiplier =  50 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  80, .multiplier =  30 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 115 },
        },
        .move = 3, .jump =   3, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_DANCER] = {
        .skillset = SKILLSET_ID_DANCE,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0xc0, 0x00, 0x24, 0xbe },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  20, .multiplier =  60 },
            [UNIT_RAW_STAT_MP]              = { .growth =  20, .multiplier =  50 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 110 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier =  95 },
        },
        .move = 3, .jump =   3, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_MIME] = {
        .skillset = SKILLSET_ID_MIMIC,
        .innate_abilities = { 0xd5, 0x01, 0xd8, 0x01, 0xde, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier = 140 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  50 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 120 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  35, .multiplier = 120 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  40, .multiplier = 115 },
        },
        .move = 4, .jump =   4, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_CHOCOBO] = {
        .skillset = SKILLSET_ID_MONSTER_CHOCOBO,
        .innate_abilities = { 0xf7, 0x01, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   8, .multiplier = 108 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  75, .multiplier = 119 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  35, .multiplier =  98 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  94 },
        },
        .move = 6, .jump =   5, .class_evade = 15,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x86, .job_portrait_palette = 0,
        .monster_graphic = 0x01,
    },
    [JOB_ID_BLACK_CHOCOBO] = {
        .skillset = SKILLSET_ID_MONSTER_BLACK_CHOCOBO,
        .innate_abilities = { 0xf7, 0x01, 0xfb, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier =  80 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier = 150 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier =  98 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 150 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 105 },
        },
        .move = 6, .jump =   5, .class_evade = 25,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x86, .job_portrait_palette = 1,
        .monster_graphic = 0x01,
    },
    [JOB_ID_RED_CHOCOBO] = {
        .skillset = SKILLSET_ID_MONSTER_RED_CHOCOBO,
        .innate_abilities = { 0xf7, 0x01, 0xec, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   4, .multiplier =  91 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  90 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 136 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 130 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  99 },
        },
        .move = 6, .jump =   5, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x86, .job_portrait_palette = 2,
        .monster_graphic = 0x01,
    },
    [JOB_ID_GOBLIN] = {
        .skillset = SKILLSET_ID_MONSTER_GOBLIN,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier = 117 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  40 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 105 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier =  98 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  85 },
        },
        .move = 3, .jump =   3, .class_evade = 18,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x20 }, .spritesheet_id = 0x87, .job_portrait_palette = 0,
        .monster_graphic = 0x02,
    },
    [JOB_ID_BLACK_GOBLIN] = {
        .skillset = SKILLSET_ID_MONSTER_BLACK_GOBLIN,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier =  86 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  35 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 114 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 103 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  87 },
        },
        .move = 3, .jump =   3, .class_evade = 19,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x20 }, .spritesheet_id = 0x87, .job_portrait_palette = 1,
        .monster_graphic = 0x02,
    },
    [JOB_ID_GOBBLEDEGUCK] = {
        .skillset = SKILLSET_ID_MONSTER_GOBBLEDEGUCK,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier =  98 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  75 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 128 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 115 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  92 },
        },
        .move = 3, .jump =   3, .class_evade = 20,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x20 }, .spritesheet_id = 0x87, .job_portrait_palette = 2,
        .monster_graphic = 0x02,
    },
    [JOB_ID_BOMB] = {
        .skillset = SKILLSET_ID_MONSTER_BOMB,
        .innate_abilities = { 0xf1, 0x01, 0xfa, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier =  85 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  20 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  90, .multiplier = 104 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  93 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0xc0, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x80, 0x08, 0x20, 0x04 }, .spritesheet_id = 0x88, .job_portrait_palette = 0,
        .monster_graphic = 0x03,
    },
    [JOB_ID_GRENADE] = {
        .skillset = SKILLSET_ID_MONSTER_GRENADE,
        .innate_abilities = { 0xf1, 0x01, 0xfa, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier =  87 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  30 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  90, .multiplier = 115 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier =  85 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  94 },
        },
        .move = 3, .jump =   3, .class_evade = 11,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0xc0, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x80, 0x08, 0x20, 0x04 }, .spritesheet_id = 0x88, .job_portrait_palette = 1,
        .monster_graphic = 0x03,
    },
    [JOB_ID_EXPLOSIVE] = {
        .skillset = SKILLSET_ID_MONSTER_EXPLOSIVE,
        .innate_abilities = { 0xf1, 0x01, 0xfa, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier = 124 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  40 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  90, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 116 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  96 },
        },
        .move = 3, .jump =   3, .class_evade = 12,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0xc0, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x80, 0x08, 0x20, 0x04 }, .spritesheet_id = 0x88, .job_portrait_palette = 2,
        .monster_graphic = 0x03,
    },
    [JOB_ID_RED_PANTHER] = {
        .skillset = SKILLSET_ID_MONSTER_RED_PANTHER,
        .innate_abilities = { 0xf1, 0x01, 0xec, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier = 116 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  50 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 116 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier =  98 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  91 },
        },
        .move = 4, .jump =   4, .class_evade = 23,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x08 }, .spritesheet_id = 0x89, .job_portrait_palette = 0,
        .monster_graphic = 0x04,
    },
    [JOB_ID_CUAR] = {
        .skillset = SKILLSET_ID_MONSTER_CUAR,
        .innate_abilities = { 0xf1, 0x01, 0xec, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier =  91 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  60 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 129 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 116 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 105 },
        },
        .move = 4, .jump =   4, .class_evade = 26,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x08 }, .spritesheet_id = 0x89, .job_portrait_palette = 1,
        .monster_graphic = 0x04,
    },
    [JOB_ID_VAMPIRE] = {
        .skillset = SKILLSET_ID_MONSTER_VAMPIRE,
        .innate_abilities = { 0xf1, 0x01, 0xec, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier =  99 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  70 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 134 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 132 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  85 },
        },
        .move = 4, .jump =   4, .class_evade = 24,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x08 }, .spritesheet_id = 0x89, .job_portrait_palette = 2,
        .monster_graphic = 0x04,
    },
    [JOB_ID_PISCO_DEMON] = {
        .skillset = SKILLSET_ID_MONSTER_PISCO_DEMON,
        .innate_abilities = { 0x00, 0x00, 0xf9, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier = 108 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier = 120 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 111 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier =  90 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  96 },
        },
        .move = 3, .jump =   3, .class_evade =  8,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x04, 0x00, 0x00, 0x40 }, .spritesheet_id = 0x8a, .job_portrait_palette = 0,
        .monster_graphic = 0x05,
    },
    [JOB_ID_SQUIDLARKIN] = {
        .skillset = SKILLSET_ID_MONSTER_SQUIDLARKIN,
        .innate_abilities = { 0x00, 0x00, 0xf9, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier = 115 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier = 115 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 101 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 101 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  96 },
        },
        .move = 3, .jump =   3, .class_evade =  9,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x04, 0x00, 0x00, 0x40 }, .spritesheet_id = 0x8a, .job_portrait_palette = 1,
        .monster_graphic = 0x05,
    },
    [JOB_ID_MINDFLARE] = {
        .skillset = SKILLSET_ID_MONSTER_MINDFLARE,
        .innate_abilities = { 0x00, 0x00, 0xf9, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier =  92 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier = 160 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 112 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 127 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  92 },
        },
        .move = 3, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x04, 0x00, 0x00, 0x40 }, .spritesheet_id = 0x8a, .job_portrait_palette = 2,
        .monster_graphic = 0x05,
    },
    [JOB_ID_SKELETON] = {
        .skillset = SKILLSET_ID_MONSTER_SKELETON,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   5, .multiplier = 115 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =   5 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 120 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 108 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  85 },
        },
        .move = 3, .jump =   4, .class_evade = 11,
        .status_sets = {
            .innate   = { 0x10, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x20, 0xc0, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x01, 0x00, 0x00, 0x82 }, .spritesheet_id = 0x8b, .job_portrait_palette = 0,
        .monster_graphic = 0x06,
    },
    [JOB_ID_BONE_SNATCH] = {
        .skillset = SKILLSET_ID_MONSTER_BONE_SNATCH,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   5, .multiplier =  90 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =   4 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 106 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 123 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  87 },
        },
        .move = 3, .jump =   4, .class_evade = 12,
        .status_sets = {
            .innate   = { 0x10, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x20, 0xc0, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x01, 0x00, 0x00, 0x82 }, .spritesheet_id = 0x8b, .job_portrait_palette = 1,
        .monster_graphic = 0x06,
    },
    [JOB_ID_LIVING_BONE] = {
        .skillset = SKILLSET_ID_MONSTER_LIVING_BONE,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   5, .multiplier = 101 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =   3 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 102 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 125 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  88 },
        },
        .move = 3, .jump =   4, .class_evade = 13,
        .status_sets = {
            .innate   = { 0x10, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x20, 0xc0, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x01, 0x00, 0x00, 0x82 }, .spritesheet_id = 0x8b, .job_portrait_palette = 2,
        .monster_graphic = 0x06,
    },
    [JOB_ID_GHOUL] = {
        .skillset = SKILLSET_ID_MONSTER_GHOUL,
        .innate_abilities = { 0xf1, 0x01, 0xfa, 0x01, 0xba, 0x01, 0xf2, 0x01 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier =  83 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier = 124 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 103 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier =  90 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 105 },
        },
        .move = 4, .jump =   4, .class_evade = 26,
        .status_sets = {
            .innate   = { 0x10, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x60, 0xc0, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x01, 0x00, 0x00, 0x82 }, .spritesheet_id = 0x8c, .job_portrait_palette = 0,
        .monster_graphic = 0x07,
    },
    [JOB_ID_GUST] = {
        .skillset = SKILLSET_ID_MONSTER_GUST,
        .innate_abilities = { 0xf1, 0x01, 0xfa, 0x01, 0xba, 0x01, 0xf2, 0x01 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier =  82 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  96 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 110 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier =  93 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 106 },
        },
        .move = 4, .jump =   4, .class_evade = 27,
        .status_sets = {
            .innate   = { 0x10, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x60, 0xc0, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x01, 0x00, 0x00, 0x82 }, .spritesheet_id = 0x8c, .job_portrait_palette = 1,
        .monster_graphic = 0x07,
    },
    [JOB_ID_REVNANT] = {
        .skillset = SKILLSET_ID_MONSTER_REVNANT,
        .innate_abilities = { 0xf1, 0x01, 0xfa, 0x01, 0xba, 0x01, 0xf2, 0x01 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier =  93 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  64 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 121 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier =  97 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 110 },
        },
        .move = 5, .jump =   4, .class_evade = 28,
        .status_sets = {
            .innate   = { 0x10, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x60, 0xc0, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x01, 0x00, 0x00, 0x82 }, .spritesheet_id = 0x8c, .job_portrait_palette = 2,
        .monster_graphic = 0x07,
    },
    [JOB_ID_FLOTIBALL] = {
        .skillset = SKILLSET_ID_MONSTER_FLOTIBALL,
        .innate_abilities = { 0xf1, 0x01, 0xfb, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier =  80 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  80 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 104 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  40, .multiplier =  90 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  89 },
        },
        .move = 5, .jump =   5, .class_evade = 12,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x10, 0x20 }, .spritesheet_id = 0x8d, .job_portrait_palette = 0,
        .monster_graphic = 0x08,
    },
    [JOB_ID_AHRIMAN] = {
        .skillset = SKILLSET_ID_MONSTER_AHRIMAN,
        .innate_abilities = { 0xf1, 0x01, 0xfb, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier =  75 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  95 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier =  95 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  40, .multiplier = 140 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  95 },
        },
        .move = 5, .jump =   5, .class_evade = 13,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x10, 0x20 }, .spritesheet_id = 0x8d, .job_portrait_palette = 1,
        .monster_graphic = 0x08,
    },
    [JOB_ID_PLAGUE] = {
        .skillset = SKILLSET_ID_MONSTER_PLAGUE,
        .innate_abilities = { 0xf1, 0x01, 0xfb, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier =  77 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier = 140 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 108 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  40, .multiplier = 127 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 120 },
        },
        .move = 5, .jump =   5, .class_evade = 11,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x10, 0x20 }, .spritesheet_id = 0x8d, .job_portrait_palette = 2,
        .monster_graphic = 0x08,
    },
    [JOB_ID_JURAVIS] = {
        .skillset = SKILLSET_ID_MONSTER_JURAVIS,
        .innate_abilities = { 0xf1, 0x01, 0xfb, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier =  90 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  40 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 113 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 105 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  85 },
        },
        .move = 6, .jump =   6, .class_evade = 30,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x10, 0x08 }, .spritesheet_id = 0x8e, .job_portrait_palette = 0,
        .monster_graphic = 0x09,
    },
    [JOB_ID_STEEL_HAWK] = {
        .skillset = SKILLSET_ID_MONSTER_STEEL_HAWK,
        .innate_abilities = { 0xf1, 0x01, 0xfb, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier =  85 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  60 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 131 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 108 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  90 },
        },
        .move = 6, .jump =   6, .class_evade = 28,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x10, 0x08 }, .spritesheet_id = 0x8e, .job_portrait_palette = 1,
        .monster_graphic = 0x09,
    },
    [JOB_ID_COCATORIS] = {
        .skillset = SKILLSET_ID_MONSTER_COCATORIS,
        .innate_abilities = { 0xf1, 0x01, 0xfb, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier = 101 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  10 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 135 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 152 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 100 },
        },
        .move = 6, .jump =   6, .class_evade = 33,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x10, 0x08 }, .spritesheet_id = 0x8e, .job_portrait_palette = 2,
        .monster_graphic = 0x09,
    },
    [JOB_ID_URIBO] = {
        .skillset = SKILLSET_ID_MONSTER_URIBO,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   9, .multiplier =  69 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =   1 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 140 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier =  70 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 110 },
        },
        .move = 3, .jump =   3, .class_evade = 42,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x8f, .job_portrait_palette = 0,
        .monster_graphic = 0x0a,
    },
    [JOB_ID_PORKY] = {
        .skillset = SKILLSET_ID_MONSTER_PORKY,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   9, .multiplier =  83 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =   1 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 139 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier =  80 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 110 },
        },
        .move = 3, .jump =   3, .class_evade = 36,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x8f, .job_portrait_palette = 1,
        .monster_graphic = 0x0a,
    },
    [JOB_ID_WILDBOW] = {
        .skillset = SKILLSET_ID_MONSTER_WILDBOW,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   9, .multiplier =  77 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =   1 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 138 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 160 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 110 },
        },
        .move = 3, .jump =   3, .class_evade = 39,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x8f, .job_portrait_palette = 2,
        .monster_graphic = 0x0a,
    },
    [JOB_ID_WOODMAN] = {
        .skillset = SKILLSET_ID_MONSTER_WOODMAN,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier = 150 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier = 160 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  90, .multiplier =  99 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 102 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x08, 0x00, 0x00, 0x80 }, .spritesheet_id = 0x90, .job_portrait_palette = 0,
        .monster_graphic = 0x0b,
    },
    [JOB_ID_TRENT] = {
        .skillset = SKILLSET_ID_MONSTER_TRENT,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier = 130 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier = 180 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  90, .multiplier =  96 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier =  89 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  95 },
        },
        .move = 3, .jump =   3, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x08, 0x00, 0x00, 0x80 }, .spritesheet_id = 0x90, .job_portrait_palette = 1,
        .monster_graphic = 0x0b,
    },
    [JOB_ID_TAIJU] = {
        .skillset = SKILLSET_ID_MONSTER_TAIJU,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   7, .multiplier = 175 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier = 150 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  90, .multiplier =  94 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier =  97 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier =  99 },
        },
        .move = 3, .jump =   3, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x08, 0x00, 0x00, 0x80 }, .spritesheet_id = 0x90, .job_portrait_palette = 2,
        .monster_graphic = 0x0b,
    },
    [JOB_ID_BULL_DEMON] = {
        .skillset = SKILLSET_ID_MONSTER_BULL_DEMON,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier = 135 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =   5 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 107 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 120 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade = 11,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x04 }, .spritesheet_id = 0x91, .job_portrait_palette = 0,
        .monster_graphic = 0x0c,
    },
    [JOB_ID_MINITAURUS] = {
        .skillset = SKILLSET_ID_MONSTER_MINITAURUS,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier = 160 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =   8 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 108 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 152 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 100 },
        },
        .move = 4, .jump =   3, .class_evade = 15,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x04 }, .spritesheet_id = 0x91, .job_portrait_palette = 1,
        .monster_graphic = 0x0c,
    },
    [JOB_ID_SACRED] = {
        .skillset = SKILLSET_ID_MONSTER_SACRED,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier = 151 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  10 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 122 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 173 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 100 },
        },
        .move = 3, .jump =   3, .class_evade = 12,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x04 }, .spritesheet_id = 0x91, .job_portrait_palette = 2,
        .monster_graphic = 0x0c,
    },
    [JOB_ID_MORBOL] = {
        .skillset = SKILLSET_ID_MONSTER_MORBOL,
        .innate_abilities = { 0x00, 0x00, 0xf6, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   8, .multiplier = 175 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  15 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  90, .multiplier =  97 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  38, .multiplier = 105 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  30, .multiplier =  99 },
        },
        .move = 3, .jump = 131, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x20 }, .spritesheet_id = 0x92, .job_portrait_palette = 0,
        .monster_graphic = 0x0d,
    },
    [JOB_ID_OCHU] = {
        .skillset = SKILLSET_ID_MONSTER_OCHU,
        .innate_abilities = { 0x00, 0x00, 0xf6, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   8, .multiplier = 145 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  15 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  90, .multiplier =  95 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 110 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  27, .multiplier = 110 },
        },
        .move = 3, .jump = 131, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x20 }, .spritesheet_id = 0x92, .job_portrait_palette = 1,
        .monster_graphic = 0x0d,
    },
    [JOB_ID_GREAT_MORBOL] = {
        .skillset = SKILLSET_ID_MONSTER_GREAT_MORBOL,
        .innate_abilities = { 0x00, 0x00, 0xf6, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   8, .multiplier = 181 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  10 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  88, .multiplier =  93 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier =  98 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  24, .multiplier =  95 },
        },
        .move = 3, .jump = 131, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x20 }, .spritesheet_id = 0x92, .job_portrait_palette = 2,
        .monster_graphic = 0x0d,
    },
    [JOB_ID_BEHEMOTH] = {
        .skillset = SKILLSET_ID_MONSTER_BEHEMOTH,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   5, .multiplier = 140 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier = 120 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 117 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  36, .multiplier = 134 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 105 },
        },
        .move = 4, .jump = 131, .class_evade = 13,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x93, .job_portrait_palette = 0,
        .monster_graphic = 0x0e,
    },
    [JOB_ID_KING_BEHEMOTH] = {
        .skillset = SKILLSET_ID_MONSTER_KING_BEHEMOTH,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   5, .multiplier = 150 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier = 140 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 123 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  35, .multiplier = 149 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 100 },
        },
        .move = 4, .jump = 131, .class_evade = 13,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x93, .job_portrait_palette = 1,
        .monster_graphic = 0x0e,
    },
    [JOB_ID_DARK_BEHEMOTH] = {
        .skillset = SKILLSET_ID_MONSTER_DARK_BEHEMOTH,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   5, .multiplier = 161 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier = 160 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 125 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  34, .multiplier = 200 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   6, .multiplier =  95 },
        },
        .move = 4, .jump = 131, .class_evade = 18,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x93, .job_portrait_palette = 2,
        .monster_graphic = 0x0e,
    },
    [JOB_ID_DRAGON] = {
        .skillset = SKILLSET_ID_MONSTER_DRAGON,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier = 133 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  75 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 118 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 136 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 100 },
        },
        .move = 5, .jump = 131, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x94, .job_portrait_palette = 0,
        .monster_graphic = 0x0f,
    },
    [JOB_ID_BLUE_DRAGON] = {
        .skillset = SKILLSET_ID_MONSTER_BLUE_DRAGON,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier = 135 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier = 110 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 124 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 130 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   7, .multiplier = 105 },
        },
        .move = 5, .jump = 131, .class_evade =  9,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x20, 0x00, 0x00, 0x80 }, .spritesheet_id = 0x94, .job_portrait_palette = 1,
        .monster_graphic = 0x0f,
    },
    [JOB_ID_RED_DRAGON] = {
        .skillset = SKILLSET_ID_MONSTER_RED_DRAGON,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier = 157 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier = 115 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 132 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 147 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =   6, .multiplier = 100 },
        },
        .move = 5, .jump = 131, .class_evade =  8,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x80, 0x00, 0x00, 0x20 }, .spritesheet_id = 0x94, .job_portrait_palette = 2,
        .monster_graphic = 0x0f,
    },
    [JOB_ID_HYUDRA] = {
        .skillset = SKILLSET_ID_MONSTER_HYUDRA,
        .innate_abilities = { 0xf1, 0x01, 0xfb, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   3, .multiplier =  80 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  50 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 126 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 133 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  33, .multiplier = 100 },
        },
        .move = 4, .jump = 132, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x30 }, .spritesheet_id = 0x95, .job_portrait_palette = 0,
        .monster_graphic = 0x10,
    },
    [JOB_ID_HYDRA] = {
        .skillset = SKILLSET_ID_MONSTER_HYDRA,
        .innate_abilities = { 0xf1, 0x01, 0xfb, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   3, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier = 160 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 133 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 151 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  31, .multiplier = 100 },
        },
        .move = 4, .jump = 132, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x30 }, .spritesheet_id = 0x95, .job_portrait_palette = 1,
        .monster_graphic = 0x10,
    },
    [JOB_ID_TIAMAT] = {
        .skillset = SKILLSET_ID_MONSTER_TIAMAT,
        .innate_abilities = { 0xf1, 0x01, 0xfb, 0x01, 0xba, 0x01, 0x00, 0x00 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   3, .multiplier = 112 },
            [UNIT_RAW_STAT_MP]              = { .growth =  30, .multiplier =  90 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  85, .multiplier = 137 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  35, .multiplier = 175 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  29, .multiplier = 120 },
        },
        .move = 4, .jump = 132, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x04, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x30 }, .spritesheet_id = 0x95, .job_portrait_palette = 2,
        .monster_graphic = 0x10,
    },
    [142] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x00, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 0, .jump =   0, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [143] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x00, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 0, .jump =   0, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_BYBLOS] = {
        .skillset = SKILLSET_ID_BYBLOS,
        .innate_abilities = { 0xf1, 0x01, 0xec, 0x01, 0xd7, 0x01, 0xba, 0x01 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier = 130 },
            [UNIT_RAW_STAT_MP]              = { .growth =   7, .multiplier = 110 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  75, .multiplier = 104 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  40, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  35, .multiplier = 100 },
        },
        .move = 3, .jump =   6, .class_evade = 33,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x44, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x80 }, .spritesheet_id = 0x96, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_STEEL_GIANT] = {
        .skillset = SKILLSET_ID_WORK,
        .innate_abilities = { 0xf1, 0x01, 0xf4, 0x01, 0xf5, 0x01, 0xba, 0x01 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   4, .multiplier = 115 },
            [UNIT_RAW_STAT_MP]              = { .growth = 100, .multiplier =   0 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  80, .multiplier = 105 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  30, .multiplier = 142 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth = 100, .multiplier =   0 },
        },
        .move = 3, .jump = 131, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x40 },
            .immunity = { 0x30, 0xec, 0xfe, 0xfe, 0xbf },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0xbb, 0x00, 0x40 }, .spritesheet_id = 0x9a, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [146] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x00, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 0, .jump =   0, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [147] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x00, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 0, .jump =   0, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [148] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x00, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 0, .jump =   0, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [149] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x00, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 0, .jump =   0, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_APANDA] = {
        .skillset = SKILLSET_ID_BIO,
        .innate_abilities = { 0xf1, 0x01, 0xec, 0x01, 0xe2, 0x01, 0xba, 0x01 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   6, .multiplier = 140 },
            [UNIT_RAW_STAT_MP]              = { .growth =   7, .multiplier = 120 },
            [UNIT_RAW_STAT_SPEED]           = { .growth =  98, .multiplier = 105 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  36, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  35, .multiplier = 100 },
        },
        .move = 4, .jump =   3, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x44, 0x40, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x80 }, .spritesheet_id = 0x96, .job_portrait_palette = 1,
        .monster_graphic = 0x00,
    },
    [JOB_ID_SERPENTARIUS] = {
        .skillset = SKILLSET_ID_DARK_CLOUD,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xe2, 0x01, 0xba, 0x01 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  10, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =   8, .multiplier = 150 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier =  90 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  70, .multiplier =  50 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 125 },
        },
        .move = 4, .jump =   3, .class_evade =  3,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x70, 0xdd, 0x7c, 0xc0, 0x3d },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x20, 0x00, 0x00 }, .spritesheet_id = 0x97, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_HOLY_DRAGON_98] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x00, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 0, .jump =   0, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x94, .job_portrait_palette = 3,
        .monster_graphic = 0x0f,
    },
    [JOB_ID_ARCHAIC_DEMON] = {
        .skillset = SKILLSET_ID_DARK_MAGIC,
        .innate_abilities = { 0xf1, 0x01, 0x00, 0x00, 0xe2, 0x01, 0xba, 0x01 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   8, .multiplier = 140 },
            [UNIT_RAW_STAT_MP]              = { .growth =   9, .multiplier = 200 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 111 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 130 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  45, .multiplier = 145 },
        },
        .move = 4, .jump =   3, .class_evade =  5,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x44, 0x50, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x02, 0x00, 0x00 }, .spritesheet_id = 0x99, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [JOB_ID_ULTIMA_DEMON] = {
        .skillset = SKILLSET_ID_NIGHT_MAGIC,
        .innate_abilities = { 0xf1, 0x01, 0xd8, 0x01, 0xe2, 0x01, 0xba, 0x01 },
        .equipment_categories = { 0x80, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =   9, .multiplier = 155 },
            [UNIT_RAW_STAT_MP]              = { .growth =   8, .multiplier = 180 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 106 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  39, .multiplier = 135 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  43, .multiplier = 128 },
        },
        .move = 5, .jump =   2, .class_evade = 10,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x44, 0x50, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x02, 0x00, 0x00 }, .spritesheet_id = 0x99, .job_portrait_palette = 1,
        .monster_graphic = 0x00,
    },
    [155] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x00, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 0, .jump =   0, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [156] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x00, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 0, .jump =   0, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [157] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x00, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 0, .jump =   0, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [158] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x00, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 0, .jump =   0, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
    [159] = {
        .skillset =                                        0,
        .innate_abilities = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        .equipment_categories = { 0x00, 0x00, 0x00, 0x00 },
        .stat_growths = {
            [UNIT_RAW_STAT_HP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_MP]              = { .growth =  11, .multiplier = 100 },
            [UNIT_RAW_STAT_SPEED]           = { .growth = 100, .multiplier = 100 },
            [UNIT_RAW_STAT_PHYSICAL_ATTACK] = { .growth =  50, .multiplier = 100 },
            [UNIT_RAW_STAT_MAGIC_ATTACK]    = { .growth =  50, .multiplier = 100 },
        },
        .move = 0, .jump =   0, .class_evade =  0,
        .status_sets = {
            .innate   = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
            .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00 }, .spritesheet_id = 0x00, .job_portrait_palette = 0,
        .monster_graphic = 0x00,
    },
};
/* clang-format on */

/* clang-format off */
item_data_t g_item_primary_data[ITEM_ID_COUNT] = {
    [ITEM_ID_NOTHING] = {
        .palette =  0, .sprite_id =   0, .required_level =  0, .type_flags = 0x80, .secondary_data_id =   0,
        .type = ITEM_TYPE_UNARMED,      .attributes =  0, .price =     0, .shop_availability =  0,
    },
    [ITEM_ID_DAGGER] = {
        .palette =  0, .sprite_id =   1, .required_level =  1, .type_flags = 0x80, .secondary_data_id =   1,
        .type = ITEM_TYPE_KNIFE,        .attributes =  0, .price =   100, .shop_availability =  1,
    },
    [ITEM_ID_MYTHRIL_KNIFE] = {
        .palette =  0, .sprite_id =   2, .required_level =  3, .type_flags = 0x80, .secondary_data_id =   2,
        .type = ITEM_TYPE_KNIFE,        .attributes =  0, .price =   500, .shop_availability =  2,
    },
    [ITEM_ID_BLIND_KNIFE] = {
        .palette =  0, .sprite_id =   4, .required_level =  7, .type_flags = 0x80, .secondary_data_id =   3,
        .type = ITEM_TYPE_KNIFE,        .attributes =  0, .price =   800, .shop_availability =  3,
    },
    [ITEM_ID_MAGE_MASHER] = {
        .palette =  2, .sprite_id =   6, .required_level = 11, .type_flags = 0x80, .secondary_data_id =   4,
        .type = ITEM_TYPE_KNIFE,        .attributes =  0, .price =  1500, .shop_availability =  4,
    },
    [ITEM_ID_PLATINA_DAGGER] = {
        .palette =  4, .sprite_id =   1, .required_level = 14, .type_flags = 0x80, .secondary_data_id =   5,
        .type = ITEM_TYPE_KNIFE,        .attributes =  0, .price =  1800, .shop_availability =  6,
    },
    [ITEM_ID_MAIN_GAUCHE] = {
        .palette =  0, .sprite_id =   3, .required_level = 21, .type_flags = 0x80, .secondary_data_id =   6,
        .type = ITEM_TYPE_KNIFE,        .attributes =  0, .price =  3000, .shop_availability = 10,
    },
    [ITEM_ID_ORICHALCUM] = {
        .palette =  4, .sprite_id =   5, .required_level = 25, .type_flags = 0x80, .secondary_data_id =   7,
        .type = ITEM_TYPE_KNIFE,        .attributes =  0, .price =  4000, .shop_availability = 11,
    },
    [ITEM_ID_ASSASSIN_DAGGER] = {
        .palette =  0, .sprite_id =   6, .required_level = 29, .type_flags = 0x80, .secondary_data_id =   8,
        .type = ITEM_TYPE_KNIFE,        .attributes =  0, .price =  5000, .shop_availability = 12,
    },
    [ITEM_ID_AIR_KNIFE] = {
        .palette =  4, .sprite_id =   2, .required_level = 33, .type_flags = 0x80, .secondary_data_id =   9,
        .type = ITEM_TYPE_KNIFE,        .attributes =  0, .price =  8000, .shop_availability = 14,
    },
    [ITEM_ID_ZORLIN_SHAPE] = {
        .palette =  2, .sprite_id =   4, .required_level = 95, .type_flags = 0x82, .secondary_data_id =  10,
        .type = ITEM_TYPE_KNIFE,        .attributes =  0, .price = 12000, .shop_availability = 20,
    },
    [ITEM_ID_HIDDEN_KNIFE] = {
        .palette =  0, .sprite_id =   7, .required_level = 10, .type_flags = 0x80, .secondary_data_id =  11,
        .type = ITEM_TYPE_NINJA_SWORD,  .attributes =  0, .price =  3000, .shop_availability =  9,
    },
    [ITEM_ID_NINJA_KNIFE] = {
        .palette =  0, .sprite_id =   9, .required_level = 13, .type_flags = 0x80, .secondary_data_id =  12,
        .type = ITEM_TYPE_NINJA_SWORD,  .attributes =  0, .price =  5000, .shop_availability = 10,
    },
    [ITEM_ID_SHORT_EDGE] = {
        .palette =  0, .sprite_id =   8, .required_level = 15, .type_flags = 0x80, .secondary_data_id =  13,
        .type = ITEM_TYPE_NINJA_SWORD,  .attributes =  0, .price =  7000, .shop_availability = 11,
    },
    [ITEM_ID_NINJA_EDGE] = {
        .palette =  2, .sprite_id =   7, .required_level = 22, .type_flags = 0x80, .secondary_data_id =  14,
        .type = ITEM_TYPE_NINJA_SWORD,  .attributes =  0, .price = 10000, .shop_availability = 12,
    },
    [ITEM_ID_SPELL_EDGE] = {
        .palette =  4, .sprite_id =   8, .required_level = 27, .type_flags = 0x80, .secondary_data_id =  15,
        .type = ITEM_TYPE_NINJA_SWORD,  .attributes =  0, .price = 16000, .shop_availability = 13,
    },
    [ITEM_ID_SASUKE_KNIFE] = {
        .palette =  4, .sprite_id =   7, .required_level = 95, .type_flags = 0x82, .secondary_data_id =  16,
        .type = ITEM_TYPE_NINJA_SWORD,  .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_IGA_KNIFE] = {
        .palette = 13, .sprite_id =  10, .required_level = 96, .type_flags = 0x82, .secondary_data_id =  17,
        .type = ITEM_TYPE_NINJA_SWORD,  .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_KOGA_KNIFE] = {
        .palette = 11, .sprite_id =  11, .required_level = 96, .type_flags = 0x82, .secondary_data_id =  18,
        .type = ITEM_TYPE_NINJA_SWORD,  .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_BROAD_SWORD] = {
        .palette =  0, .sprite_id =  12, .required_level =  1, .type_flags = 0x80, .secondary_data_id =  19,
        .type = ITEM_TYPE_SWORD,        .attributes =  0, .price =   200, .shop_availability =  1,
    },
    [ITEM_ID_LONG_SWORD] = {
        .palette =  0, .sprite_id =  13, .required_level =  4, .type_flags = 0x80, .secondary_data_id =  20,
        .type = ITEM_TYPE_SWORD,        .attributes =  0, .price =   500, .shop_availability =  2,
    },
    [ITEM_ID_IRON_SWORD] = {
        .palette =  2, .sprite_id =  14, .required_level =  7, .type_flags = 0x80, .secondary_data_id =  21,
        .type = ITEM_TYPE_SWORD,        .attributes =  0, .price =   900, .shop_availability =  3,
    },
    [ITEM_ID_MYTHRIL_SWORD] = {
        .palette =  2, .sprite_id =  15, .required_level =  9, .type_flags = 0x80, .secondary_data_id =  22,
        .type = ITEM_TYPE_SWORD,        .attributes =  0, .price =  1600, .shop_availability =  4,
    },
    [ITEM_ID_BLOOD_SWORD] = {
        .palette =  3, .sprite_id =  14, .required_level = 12, .type_flags = 0x82, .secondary_data_id =  23,
        .type = ITEM_TYPE_SWORD,        .attributes =  0, .price =  2500, .shop_availability =  5,
    },
    [ITEM_ID_CORAL_SWORD] = {
        .palette =  1, .sprite_id =  16, .required_level = 15, .type_flags = 0x80, .secondary_data_id =  24,
        .type = ITEM_TYPE_SWORD,        .attributes =  0, .price =  3300, .shop_availability =  6,
    },
    [ITEM_ID_ANCIENT_SWORD] = {
        .palette =  3, .sprite_id =  15, .required_level = 21, .type_flags = 0x80, .secondary_data_id =  25,
        .type = ITEM_TYPE_SWORD,        .attributes =  0, .price =  5000, .shop_availability =  9,
    },
    [ITEM_ID_SLEEP_SWORD] = {
        .palette =  4, .sprite_id =  12, .required_level = 23, .type_flags = 0x80, .secondary_data_id =  26,
        .type = ITEM_TYPE_SWORD,        .attributes =  0, .price =  5000, .shop_availability = 10,
    },
    [ITEM_ID_PLATINUM_SWORD] = {
        .palette =  4, .sprite_id =  17, .required_level = 28, .type_flags = 0x80, .secondary_data_id =  27,
        .type = ITEM_TYPE_SWORD,        .attributes =  0, .price = 11000, .shop_availability = 12,
    },
    [ITEM_ID_DIAMOND_SWORD] = {
        .palette =  0, .sprite_id =  18, .required_level = 26, .type_flags = 0x80, .secondary_data_id =  28,
        .type = ITEM_TYPE_SWORD,        .attributes =  0, .price =  8000, .shop_availability = 11,
    },
    [ITEM_ID_ICE_BRAND] = {
        .palette =  1, .sprite_id =  13, .required_level = 34, .type_flags = 0x80, .secondary_data_id =  29,
        .type = ITEM_TYPE_SWORD,        .attributes =  0, .price = 14000, .shop_availability = 13,
    },
    [ITEM_ID_RUNE_BLADE] = {
        .palette =  4, .sprite_id =  19, .required_level = 37, .type_flags = 0x80, .secondary_data_id =  30,
        .type = ITEM_TYPE_SWORD,        .attributes =  1, .price = 20000, .shop_availability = 14,
    },
    [ITEM_ID_NAGRAROCK] = {
        .palette =  3, .sprite_id =  20, .required_level = 95, .type_flags = 0x82, .secondary_data_id =  31,
        .type = ITEM_TYPE_SWORD,        .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_MATERIA_BLADE] = {
        .palette =  1, .sprite_id =  21, .required_level = 96, .type_flags = 0x82, .secondary_data_id =  32,
        .type = ITEM_TYPE_SWORD,        .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_DEFENDER] = {
        .palette =  3, .sprite_id =  22, .required_level = 92, .type_flags = 0x82, .secondary_data_id =  33,
        .type = ITEM_TYPE_KNIGHT_SWORD, .attributes =  0, .price = 40000, .shop_availability = 20,
    },
    [ITEM_ID_SAVE_THE_QUEEN] = {
        .palette =  0, .sprite_id =  23, .required_level = 95, .type_flags = 0x82, .secondary_data_id =  34,
        .type = ITEM_TYPE_KNIGHT_SWORD, .attributes =  2, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_EXCALIBUR] = {
        .palette =  3, .sprite_id =  24, .required_level = 96, .type_flags = 0x82, .secondary_data_id =  35,
        .type = ITEM_TYPE_KNIGHT_SWORD, .attributes =  3, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_RAGNAROK] = {
        .palette =  4, .sprite_id =  25, .required_level = 97, .type_flags = 0x82, .secondary_data_id =  36,
        .type = ITEM_TYPE_KNIGHT_SWORD, .attributes =  4, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_CHAOS_BLADE] = {
        .palette =  4, .sprite_id =  22, .required_level = 98, .type_flags = 0x82, .secondary_data_id =  37,
        .type = ITEM_TYPE_KNIGHT_SWORD, .attributes =  5, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_ASURA_KNIFE] = {
        .palette =  0, .sprite_id =  26, .required_level =  9, .type_flags = 0x80, .secondary_data_id =  38,
        .type = ITEM_TYPE_KATANA,       .attributes =  0, .price =  1600, .shop_availability =  7,
    },
    [ITEM_ID_KOUTETSU_KNIFE] = {
        .palette =  1, .sprite_id =  27, .required_level = 12, .type_flags = 0x80, .secondary_data_id =  39,
        .type = ITEM_TYPE_KATANA,       .attributes =  0, .price =  3000, .shop_availability =  7,
    },
    [ITEM_ID_BIZEN_BOAT] = {
        .palette =  1, .sprite_id =  28, .required_level = 15, .type_flags = 0x80, .secondary_data_id =  40,
        .type = ITEM_TYPE_KATANA,       .attributes =  0, .price =  5000, .shop_availability =  8,
    },
    [ITEM_ID_MURASAME] = {
        .palette =  4, .sprite_id =  26, .required_level = 21, .type_flags = 0x80, .secondary_data_id =  41,
        .type = ITEM_TYPE_KATANA,       .attributes =  0, .price =  7000, .shop_availability =  9,
    },
    [ITEM_ID_HEAVENS_CLOUD] = {
        .palette =  4, .sprite_id =  29, .required_level = 24, .type_flags = 0x80, .secondary_data_id =  42,
        .type = ITEM_TYPE_KATANA,       .attributes =  0, .price =  8000, .shop_availability = 10,
    },
    [ITEM_ID_KIYOMORI] = {
        .palette =  5, .sprite_id =  28, .required_level = 27, .type_flags = 0x80, .secondary_data_id =  43,
        .type = ITEM_TYPE_KATANA,       .attributes =  0, .price = 10000, .shop_availability = 12,
    },
    [ITEM_ID_MURAMASA] = {
        .palette =  3, .sprite_id =  30, .required_level = 30, .type_flags = 0x80, .secondary_data_id =  44,
        .type = ITEM_TYPE_KATANA,       .attributes =  0, .price = 15000, .shop_availability = 13,
    },
    [ITEM_ID_KIKUICHIMOJI] = {
        .palette =  5, .sprite_id =  31, .required_level = 33, .type_flags = 0x80, .secondary_data_id =  45,
        .type = ITEM_TYPE_KATANA,       .attributes =  0, .price = 22000, .shop_availability = 14,
    },
    [ITEM_ID_MASAMUNE] = {
        .palette =  5, .sprite_id =  27, .required_level = 95, .type_flags = 0x82, .secondary_data_id =  46,
        .type = ITEM_TYPE_KATANA,       .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_CHIRIJIRADEN] = {
        .palette =  3, .sprite_id =  26, .required_level = 96, .type_flags = 0x82, .secondary_data_id =  47,
        .type = ITEM_TYPE_KATANA,       .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_BATTLE_AXE] = {
        .palette =  0, .sprite_id =  32, .required_level =  4, .type_flags = 0x80, .secondary_data_id =  48,
        .type = ITEM_TYPE_AXE,          .attributes =  0, .price =  1500, .shop_availability =  4,
    },
    [ITEM_ID_GIANT_AXE] = {
        .palette = 15, .sprite_id =  33, .required_level = 12, .type_flags = 0x80, .secondary_data_id =  49,
        .type = ITEM_TYPE_AXE,          .attributes =  0, .price =  4000, .shop_availability =  7,
    },
    [ITEM_ID_SLASHER] = {
        .palette =  5, .sprite_id =  34, .required_level = 31, .type_flags = 0x80, .secondary_data_id =  50,
        .type = ITEM_TYPE_AXE,          .attributes =  0, .price = 12000, .shop_availability = 10,
    },
    [ITEM_ID_ROD] = {
        .palette =  5, .sprite_id =  35, .required_level =  1, .type_flags = 0x80, .secondary_data_id =  51,
        .type = ITEM_TYPE_ROD,          .attributes =  0, .price =   200, .shop_availability =  1,
    },
    [ITEM_ID_THUNDER_ROD] = {
        .palette =  2, .sprite_id =  37, .required_level =  5, .type_flags = 0x80, .secondary_data_id =  52,
        .type = ITEM_TYPE_ROD,          .attributes =  6, .price =   400, .shop_availability =  3,
    },
    [ITEM_ID_FLAME_ROD] = {
        .palette =  6, .sprite_id =  36, .required_level =  5, .type_flags = 0x80, .secondary_data_id =  53,
        .type = ITEM_TYPE_ROD,          .attributes =  7, .price =   400, .shop_availability =  3,
    },
    [ITEM_ID_ICE_ROD] = {
        .palette =  1, .sprite_id =  37, .required_level =  5, .type_flags = 0x80, .secondary_data_id =  54,
        .type = ITEM_TYPE_ROD,          .attributes =  8, .price =   400, .shop_availability =  3,
    },
    [ITEM_ID_POISON_ROD] = {
        .palette =  6, .sprite_id =  36, .required_level = 12, .type_flags = 0x80, .secondary_data_id =  55,
        .type = ITEM_TYPE_ROD,          .attributes =  0, .price =   500, .shop_availability =  6,
    },
    [ITEM_ID_WIZARD_ROD] = {
        .palette =  0, .sprite_id =  38, .required_level = 23, .type_flags = 0x80, .secondary_data_id =  56,
        .type = ITEM_TYPE_ROD,          .attributes =  9, .price =  8000, .shop_availability = 11,
    },
    [ITEM_ID_DRAGON_ROD] = {
        .palette =  7, .sprite_id =  36, .required_level = 95, .type_flags = 0x82, .secondary_data_id =  57,
        .type = ITEM_TYPE_ROD,          .attributes =  0, .price = 12000, .shop_availability = 20,
    },
    [ITEM_ID_FAITH_ROD] = {
        .palette =  3, .sprite_id =  37, .required_level = 96, .type_flags = 0x82, .secondary_data_id =  58,
        .type = ITEM_TYPE_ROD,          .attributes = 73, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_OAK_STAFF] = {
        .palette =  3, .sprite_id =  39, .required_level =  1, .type_flags = 0x80, .secondary_data_id =  59,
        .type = ITEM_TYPE_STAFF,        .attributes =  0, .price =   120, .shop_availability =  1,
    },
    [ITEM_ID_WHITE_STAFF] = {
        .palette =  2, .sprite_id =  39, .required_level =  5, .type_flags = 0x80, .secondary_data_id =  60,
        .type = ITEM_TYPE_STAFF,        .attributes =  0, .price =   800, .shop_availability =  3,
    },
    [ITEM_ID_HEALING_STAFF] = {
        .palette =  0, .sprite_id =  40, .required_level =  9, .type_flags = 0x82, .secondary_data_id =  61,
        .type = ITEM_TYPE_STAFF,        .attributes =  0, .price =  4000, .shop_availability =  4,
    },
    [ITEM_ID_RAINBOW_STAFF] = {
        .palette =  1, .sprite_id =  39, .required_level = 12, .type_flags = 0x80, .secondary_data_id =  62,
        .type = ITEM_TYPE_STAFF,        .attributes =  0, .price =  2200, .shop_availability =  6,
    },
    [ITEM_ID_WIZARD_STAFF] = {
        .palette =  3, .sprite_id =  41, .required_level = 15, .type_flags = 0x80, .secondary_data_id =  63,
        .type = ITEM_TYPE_STAFF,        .attributes = 10, .price =  4000, .shop_availability =  8,
    },
    [ITEM_ID_GOLD_STAFF] = {
        .palette =  2, .sprite_id =  41, .required_level = 24, .type_flags = 0x80, .secondary_data_id =  64,
        .type = ITEM_TYPE_STAFF,        .attributes =  0, .price =  7000, .shop_availability = 11,
    },
    [ITEM_ID_MACE_OF_ZEUS] = {
        .palette =  0, .sprite_id =  42, .required_level = 95, .type_flags = 0x82, .secondary_data_id =  65,
        .type = ITEM_TYPE_STAFF,        .attributes = 11, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_SAGE_STAFF] = {
        .palette =  2, .sprite_id =  42, .required_level = 96, .type_flags = 0x82, .secondary_data_id =  66,
        .type = ITEM_TYPE_STAFF,        .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_FLAIL] = {
        .palette =  2, .sprite_id =  43, .required_level = 10, .type_flags = 0x80, .secondary_data_id =  67,
        .type = ITEM_TYPE_HAMMER,       .attributes =  0, .price =  1200, .shop_availability =  8,
    },
    [ITEM_ID_FLAME_WHIP] = {
        .palette =  1, .sprite_id =  43, .required_level = 20, .type_flags = 0x80, .secondary_data_id =  68,
        .type = ITEM_TYPE_HAMMER,       .attributes =  0, .price =  4000, .shop_availability = 10,
    },
    [ITEM_ID_MORNING_STAR] = {
        .palette =  0, .sprite_id =  43, .required_level = 32, .type_flags = 0x80, .secondary_data_id =  69,
        .type = ITEM_TYPE_HAMMER,       .attributes =  0, .price =  9000, .shop_availability = 12,
    },
    [ITEM_ID_SCORPION_TAIL] = {
        .palette =  3, .sprite_id =  43, .required_level = 90, .type_flags = 0x82, .secondary_data_id =  70,
        .type = ITEM_TYPE_HAMMER,       .attributes =  0, .price = 40000, .shop_availability = 20,
    },
    [ITEM_ID_ROMANDA_GUN] = {
        .palette =  5, .sprite_id =  44, .required_level = 11, .type_flags = 0x82, .secondary_data_id =  71,
        .type = ITEM_TYPE_GUN,          .attributes =  0, .price =  5000, .shop_availability =  7,
    },
    [ITEM_ID_MYTHRIL_GUN] = {
        .palette =  7, .sprite_id =  44, .required_level = 15, .type_flags = 0x82, .secondary_data_id =  72,
        .type = ITEM_TYPE_GUN,          .attributes =  0, .price = 15000, .shop_availability = 10,
    },
    [ITEM_ID_STONE_GUN] = {
        .palette =  0, .sprite_id =  45, .required_level = 95, .type_flags = 0x82, .secondary_data_id =  73,
        .type = ITEM_TYPE_GUN,          .attributes = 72, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_BLAZE_GUN] = {
        .palette =  3, .sprite_id =  46, .required_level = 91, .type_flags = 0x82, .secondary_data_id =  74,
        .type = ITEM_TYPE_GUN,          .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_GLACIER_GUN] = {
        .palette =  5, .sprite_id =  46, .required_level = 92, .type_flags = 0x82, .secondary_data_id =  75,
        .type = ITEM_TYPE_GUN,          .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_BLAST_GUN] = {
        .palette =  7, .sprite_id =  46, .required_level = 93, .type_flags = 0x82, .secondary_data_id =  76,
        .type = ITEM_TYPE_GUN,          .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_BOW_GUN] = {
        .palette =  3, .sprite_id =  47, .required_level =  1, .type_flags = 0x80, .secondary_data_id =  77,
        .type = ITEM_TYPE_CROSSBOW,     .attributes =  0, .price =   400, .shop_availability =  1,
    },
    [ITEM_ID_NIGHT_KILLER] = {
        .palette =  1, .sprite_id =  47, .required_level =  5, .type_flags = 0x82, .secondary_data_id =  78,
        .type = ITEM_TYPE_CROSSBOW,     .attributes =  0, .price =  1500, .shop_availability =  4,
    },
    [ITEM_ID_CROSS_BOW] = {
        .palette =  7, .sprite_id =  47, .required_level = 11, .type_flags = 0x80, .secondary_data_id =  79,
        .type = ITEM_TYPE_CROSSBOW,     .attributes =  0, .price =  2000, .shop_availability =  7,
    },
    [ITEM_ID_POISON_BOW] = {
        .palette =  6, .sprite_id =  48, .required_level = 14, .type_flags = 0x80, .secondary_data_id =  80,
        .type = ITEM_TYPE_CROSSBOW,     .attributes =  0, .price =  4000, .shop_availability =  9,
    },
    [ITEM_ID_HUNTING_BOW] = {
        .palette =  7, .sprite_id =  48, .required_level = 24, .type_flags = 0x80, .secondary_data_id =  81,
        .type = ITEM_TYPE_CROSSBOW,     .attributes =  0, .price =  8000, .shop_availability = 11,
    },
    [ITEM_ID_GASTRAFITIS] = {
        .palette =  2, .sprite_id =  48, .required_level = 33, .type_flags = 0x82, .secondary_data_id =  82,
        .type = ITEM_TYPE_CROSSBOW,     .attributes =  0, .price = 20000, .shop_availability = 14,
    },
    [ITEM_ID_LONG_BOW] = {
        .palette =  3, .sprite_id =  49, .required_level =  2, .type_flags = 0x80, .secondary_data_id =  83,
        .type = ITEM_TYPE_BOW,          .attributes =  0, .price =   800, .shop_availability =  3,
    },
    [ITEM_ID_SILVER_BOW] = {
        .palette =  2, .sprite_id =  49, .required_level =  6, .type_flags = 0x80, .secondary_data_id =  84,
        .type = ITEM_TYPE_BOW,          .attributes =  0, .price =  1500, .shop_availability =  4,
    },
    [ITEM_ID_ICE_BOW] = {
        .palette =  5, .sprite_id =  49, .required_level = 11, .type_flags = 0x80, .secondary_data_id =  85,
        .type = ITEM_TYPE_BOW,          .attributes =  0, .price =  2000, .shop_availability =  5,
    },
    [ITEM_ID_LIGHTNING_BOW] = {
        .palette =  0, .sprite_id =  50, .required_level = 15, .type_flags = 0x80, .secondary_data_id =  86,
        .type = ITEM_TYPE_BOW,          .attributes =  0, .price =  3000, .shop_availability =  7,
    },
    [ITEM_ID_WINDSLASH_BOW] = {
        .palette =  7, .sprite_id =  49, .required_level = 27, .type_flags = 0x80, .secondary_data_id =  87,
        .type = ITEM_TYPE_BOW,          .attributes =  0, .price =  8000, .shop_availability = 11,
    },
    [ITEM_ID_MYTHRIL_BOW] = {
        .palette =  7, .sprite_id =  51, .required_level = 20, .type_flags = 0x80, .secondary_data_id =  88,
        .type = ITEM_TYPE_BOW,          .attributes =  0, .price =  5000, .shop_availability =  9,
    },
    [ITEM_ID_ULTIMUS_BOW] = {
        .palette =  1, .sprite_id =  51, .required_level = 37, .type_flags = 0x80, .secondary_data_id =  89,
        .type = ITEM_TYPE_BOW,          .attributes =  0, .price = 22000, .shop_availability = 14,
    },
    [ITEM_ID_YOICHI_BOW] = {
        .palette =  3, .sprite_id =  52, .required_level = 52, .type_flags = 0x82, .secondary_data_id =  90,
        .type = ITEM_TYPE_BOW,          .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_PERSEUS_BOW] = {
        .palette =  5, .sprite_id =  53, .required_level = 53, .type_flags = 0x82, .secondary_data_id =  91,
        .type = ITEM_TYPE_BOW,          .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_RAMIA_HARP] = {
        .palette =  3, .sprite_id =  54, .required_level = 13, .type_flags = 0x80, .secondary_data_id =  92,
        .type = ITEM_TYPE_INSTRUMENT,   .attributes =  0, .price =  5000, .shop_availability =  7,
    },
    [ITEM_ID_BLOODY_STRINGS] = {
        .palette =  6, .sprite_id =  54, .required_level = 25, .type_flags = 0x80, .secondary_data_id =  93,
        .type = ITEM_TYPE_INSTRUMENT,   .attributes =  0, .price = 10000, .shop_availability = 11,
    },
    [ITEM_ID_FAIRY_HARP] = {
        .palette =  2, .sprite_id =  54, .required_level = 36, .type_flags = 0x82, .secondary_data_id =  94,
        .type = ITEM_TYPE_INSTRUMENT,   .attributes =  0, .price = 30000, .shop_availability = 20,
    },
    [ITEM_ID_BATTLE_DICT] = {
        .palette =  2, .sprite_id =  55, .required_level = 13, .type_flags = 0x80, .secondary_data_id =  95,
        .type = ITEM_TYPE_DICTIONARY,   .attributes =  0, .price =  3000, .shop_availability =  7,
    },
    [ITEM_ID_MONSTER_DICT] = {
        .palette =  7, .sprite_id =  55, .required_level = 23, .type_flags = 0x80, .secondary_data_id =  96,
        .type = ITEM_TYPE_DICTIONARY,   .attributes =  0, .price =  6000, .shop_availability = 10,
    },
    [ITEM_ID_PAPYRUS_PLATE] = {
        .palette =  5, .sprite_id =  55, .required_level = 34, .type_flags = 0x80, .secondary_data_id =  97,
        .type = ITEM_TYPE_DICTIONARY,   .attributes =  0, .price = 10000, .shop_availability = 11,
    },
    [ITEM_ID_MADLEMGEN] = {
        .palette =  3, .sprite_id =  55, .required_level = 95, .type_flags = 0x82, .secondary_data_id =  98,
        .type = ITEM_TYPE_DICTIONARY,   .attributes =  0, .price = 30000, .shop_availability = 20,
    },
    [ITEM_ID_JAVELIN] = {
        .palette =  2, .sprite_id =  56, .required_level = 12, .type_flags = 0x80, .secondary_data_id =  99,
        .type = ITEM_TYPE_SPEAR,        .attributes =  0, .price =  1000, .shop_availability =  5,
    },
    [ITEM_ID_SPEAR] = {
        .palette =  1, .sprite_id =  59, .required_level = 16, .type_flags = 0x80, .secondary_data_id = 100,
        .type = ITEM_TYPE_SPEAR,        .attributes =  0, .price =  2000, .shop_availability =  7,
    },
    [ITEM_ID_MYTHRIL_SPEAR] = {
        .palette =  4, .sprite_id =  57, .required_level = 21, .type_flags = 0x80, .secondary_data_id = 101,
        .type = ITEM_TYPE_SPEAR,        .attributes =  0, .price =  4500, .shop_availability =  9,
    },
    [ITEM_ID_PARTISAN] = {
        .palette =  7, .sprite_id =  59, .required_level = 25, .type_flags = 0x80, .secondary_data_id = 102,
        .type = ITEM_TYPE_SPEAR,        .attributes =  0, .price =  7000, .shop_availability = 11,
    },
    [ITEM_ID_OBERISK] = {
        .palette =  4, .sprite_id =  58, .required_level = 29, .type_flags = 0x80, .secondary_data_id = 103,
        .type = ITEM_TYPE_SPEAR,        .attributes =  0, .price = 10000, .shop_availability = 14,
    },
    [ITEM_ID_HOLY_LANCE] = {
        .palette =  2, .sprite_id =  60, .required_level = 95, .type_flags = 0x82, .secondary_data_id = 104,
        .type = ITEM_TYPE_SPEAR,        .attributes =  0, .price = 36000, .shop_availability = 20,
    },
    [ITEM_ID_DRAGON_WHISKER] = {
        .palette =  5, .sprite_id =  56, .required_level = 96, .type_flags = 0x82, .secondary_data_id = 105,
        .type = ITEM_TYPE_SPEAR,        .attributes =  0, .price = 44000, .shop_availability = 20,
    },
    [ITEM_ID_JAVELIN_RARE] = {
        .palette =  6, .sprite_id =  60, .required_level = 97, .type_flags = 0x82, .secondary_data_id = 106,
        .type = ITEM_TYPE_SPEAR,        .attributes =  0, .price =  1000, .shop_availability = 20,
    },
    [ITEM_ID_CYPRESS_ROD] = {
        .palette =  0, .sprite_id =  61, .required_level =  9, .type_flags = 0x80, .secondary_data_id = 107,
        .type = ITEM_TYPE_STICK,        .attributes =  0, .price =  1000, .shop_availability =  6,
    },
    [ITEM_ID_BATTLE_BAMBOO] = {
        .palette =  7, .sprite_id =  62, .required_level = 13, .type_flags = 0x80, .secondary_data_id = 108,
        .type = ITEM_TYPE_STICK,        .attributes =  0, .price =  1400, .shop_availability =  7,
    },
    [ITEM_ID_MUSK_ROD] = {
        .palette =  2, .sprite_id =  61, .required_level = 21, .type_flags = 0x80, .secondary_data_id = 109,
        .type = ITEM_TYPE_STICK,        .attributes =  0, .price =  2400, .shop_availability =  9,
    },
    [ITEM_ID_IRON_FAN] = {
        .palette =  1, .sprite_id =  62, .required_level = 24, .type_flags = 0x80, .secondary_data_id = 110,
        .type = ITEM_TYPE_STICK,        .attributes =  0, .price =  4000, .shop_availability = 10,
    },
    [ITEM_ID_GOKUU_ROD] = {
        .palette =  3, .sprite_id =  63, .required_level = 27, .type_flags = 0x80, .secondary_data_id = 111,
        .type = ITEM_TYPE_STICK,        .attributes =  0, .price =  7500, .shop_availability = 11,
    },
    [ITEM_ID_IVORY_ROD] = {
        .palette =  6, .sprite_id =  64, .required_level = 95, .type_flags = 0x82, .secondary_data_id = 112,
        .type = ITEM_TYPE_STICK,        .attributes =  0, .price = 10000, .shop_availability = 20,
    },
    [ITEM_ID_OCTAGON_ROD] = {
        .palette =  0, .sprite_id =  63, .required_level = 40, .type_flags = 0x80, .secondary_data_id = 113,
        .type = ITEM_TYPE_STICK,        .attributes =  0, .price = 20000, .shop_availability = 14,
    },
    [ITEM_ID_WHALE_WHISKER] = {
        .palette =  3, .sprite_id =  65, .required_level = 96, .type_flags = 0x82, .secondary_data_id = 114,
        .type = ITEM_TYPE_STICK,        .attributes =  0, .price = 37000, .shop_availability = 20,
    },
    [ITEM_ID_C_BAG] = {
        .palette =  2, .sprite_id =  66, .required_level = 80, .type_flags = 0x82, .secondary_data_id = 115,
        .type = ITEM_TYPE_BAG,          .attributes = 12, .price = 53000, .shop_availability =  9,
    },
    [ITEM_ID_FS_BAG] = {
        .palette =  7, .sprite_id =  66, .required_level = 81, .type_flags = 0x82, .secondary_data_id = 116,
        .type = ITEM_TYPE_BAG,          .attributes =  0, .price = 60000, .shop_availability = 20,
    },
    [ITEM_ID_P_BAG] = {
        .palette =  5, .sprite_id =  66, .required_level = 82, .type_flags = 0x82, .secondary_data_id = 117,
        .type = ITEM_TYPE_BAG,          .attributes = 13, .price = 52000, .shop_availability = 11,
    },
    [ITEM_ID_H_BAG] = {
        .palette =  1, .sprite_id =  66, .required_level = 83, .type_flags = 0x82, .secondary_data_id = 118,
        .type = ITEM_TYPE_BAG,          .attributes = 14, .price = 58000, .shop_availability = 14,
    },
    [ITEM_ID_PERSIA] = {
        .palette =  5, .sprite_id =  67, .required_level = 24, .type_flags = 0x80, .secondary_data_id = 119,
        .type = ITEM_TYPE_CLOTH,        .attributes =  0, .price =  7000, .shop_availability = 10,
    },
    [ITEM_ID_CASHMERE] = {
        .palette =  7, .sprite_id =  68, .required_level = 29, .type_flags = 0x80, .secondary_data_id = 120,
        .type = ITEM_TYPE_CLOTH,        .attributes =  0, .price = 15000, .shop_availability = 12,
    },
    [ITEM_ID_RYOZAN_SILK] = {
        .palette =  6, .sprite_id =  67, .required_level = 95, .type_flags = 0x82, .secondary_data_id = 121,
        .type = ITEM_TYPE_CLOTH,        .attributes =  0, .price = 40000, .shop_availability = 20,
    },
    [ITEM_ID_SHURIKEN] = {
        .palette =  0, .sprite_id =  69, .required_level =  1, .type_flags = 0x80, .secondary_data_id = 122,
        .type = ITEM_TYPE_SHURIKEN,     .attributes =  0, .price =    50, .shop_availability =  5,
    },
    [ITEM_ID_MAGIC_SHURIKEN] = {
        .palette =  3, .sprite_id =  69, .required_level = 18, .type_flags = 0x80, .secondary_data_id = 123,
        .type = ITEM_TYPE_SHURIKEN,     .attributes =  0, .price =   300, .shop_availability = 10,
    },
    [ITEM_ID_YAGYU_DARKNESS] = {
        .palette =  1, .sprite_id =  69, .required_level = 33, .type_flags = 0x80, .secondary_data_id = 124,
        .type = ITEM_TYPE_SHURIKEN,     .attributes =  0, .price =  1000, .shop_availability = 13,
    },
    [ITEM_ID_FIRE_BALL] = {
        .palette =  3, .sprite_id =  70, .required_level =  1, .type_flags = 0x80, .secondary_data_id = 125,
        .type = ITEM_TYPE_BALL,         .attributes =  0, .price =   250, .shop_availability =  7,
    },
    [ITEM_ID_WATER_BALL] = {
        .palette =  5, .sprite_id =  70, .required_level = 18, .type_flags = 0x80, .secondary_data_id = 126,
        .type = ITEM_TYPE_BALL,         .attributes =  0, .price =   250, .shop_availability =  7,
    },
    [ITEM_ID_LIGHTNING_BALL] = {
        .palette =  2, .sprite_id =  70, .required_level = 29, .type_flags = 0x80, .secondary_data_id = 127,
        .type = ITEM_TYPE_BALL,         .attributes =  0, .price =   250, .shop_availability =  7,
    },
    [ITEM_ID_ESCUTCHEON] = {
        .palette =  0, .sprite_id =  71, .required_level =  1, .type_flags = 0x40, .secondary_data_id =   0,
        .type = ITEM_TYPE_SHIELD,       .attributes =  0, .price =   400, .shop_availability =  1,
    },
    [ITEM_ID_BUCKLER] = {
        .palette =  2, .sprite_id =  76, .required_level =  3, .type_flags = 0x40, .secondary_data_id =   1,
        .type = ITEM_TYPE_SHIELD,       .attributes =  0, .price =   700, .shop_availability =  3,
    },
    [ITEM_ID_BRONZE_SHIELD] = {
        .palette =  1, .sprite_id =  72, .required_level =  6, .type_flags = 0x40, .secondary_data_id =   2,
        .type = ITEM_TYPE_SHIELD,       .attributes =  0, .price =  1200, .shop_availability =  4,
    },
    [ITEM_ID_ROUND_SHIELD] = {
        .palette =  7, .sprite_id =  76, .required_level =  9, .type_flags = 0x40, .secondary_data_id =   3,
        .type = ITEM_TYPE_SHIELD,       .attributes =  0, .price =  1600, .shop_availability =  5,
    },
    [ITEM_ID_MYTHRIL_SHIELD] = {
        .palette =  5, .sprite_id =  74, .required_level = 12, .type_flags = 0x40, .secondary_data_id =   4,
        .type = ITEM_TYPE_SHIELD,       .attributes =  0, .price =  2500, .shop_availability =  6,
    },
    [ITEM_ID_GOLD_SHIELD] = {
        .palette =  0, .sprite_id =  78, .required_level = 15, .type_flags = 0x40, .secondary_data_id =   5,
        .type = ITEM_TYPE_SHIELD,       .attributes =  0, .price =  3500, .shop_availability =  7,
    },
    [ITEM_ID_ICE_SHIELD] = {
        .palette =  1, .sprite_id =  73, .required_level = 22, .type_flags = 0x40, .secondary_data_id =   6,
        .type = ITEM_TYPE_SHIELD,       .attributes = 15, .price =  6000, .shop_availability =  9,
    },
    [ITEM_ID_FLAME_SHIELD] = {
        .palette =  3, .sprite_id =  79, .required_level = 22, .type_flags = 0x40, .secondary_data_id =   7,
        .type = ITEM_TYPE_SHIELD,       .attributes = 16, .price =  6500, .shop_availability =  9,
    },
    [ITEM_ID_AEGIS_SHIELD] = {
        .palette =  3, .sprite_id =  73, .required_level = 22, .type_flags = 0x40, .secondary_data_id =   8,
        .type = ITEM_TYPE_SHIELD,       .attributes = 17, .price = 10000, .shop_availability = 10,
    },
    [ITEM_ID_DIAMOND_SHIELD] = {
        .palette =  5, .sprite_id =  77, .required_level = 25, .type_flags = 0x40, .secondary_data_id =   9,
        .type = ITEM_TYPE_SHIELD,       .attributes =  0, .price = 12000, .shop_availability = 11,
    },
    [ITEM_ID_PLATINA_SHIELD] = {
        .palette =  1, .sprite_id =  74, .required_level = 29, .type_flags = 0x40, .secondary_data_id =  10,
        .type = ITEM_TYPE_SHIELD,       .attributes =  0, .price = 16000, .shop_availability = 13,
    },
    [ITEM_ID_CRYSTAL_SHIELD] = {
        .palette =  1, .sprite_id =  77, .required_level = 36, .type_flags = 0x40, .secondary_data_id =  11,
        .type = ITEM_TYPE_SHIELD,       .attributes =  0, .price = 21000, .shop_availability = 14,
    },
    [ITEM_ID_GENJI_SHIELD] = {
        .palette =  5, .sprite_id =  73, .required_level = 36, .type_flags = 0x42, .secondary_data_id =  12,
        .type = ITEM_TYPE_SHIELD,       .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_KAISER_PLATE] = {
        .palette =  1, .sprite_id =  76, .required_level = 39, .type_flags = 0x42, .secondary_data_id =  13,
        .type = ITEM_TYPE_SHIELD,       .attributes = 18, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_VENETIAN_SHIELD] = {
        .palette =  3, .sprite_id =  75, .required_level = 40, .type_flags = 0x42, .secondary_data_id =  14,
        .type = ITEM_TYPE_SHIELD,       .attributes = 19, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_ESCUTCHEON_RARE] = {
        .palette =  7, .sprite_id =  78, .required_level = 50, .type_flags = 0x42, .secondary_data_id =  15,
        .type = ITEM_TYPE_SHIELD,       .attributes =  0, .price =   400, .shop_availability = 20,
    },
    [ITEM_ID_LEATHER_HELMET] = {
        .palette =  0, .sprite_id =  80, .required_level =  1, .type_flags = 0x20, .secondary_data_id =   0,
        .type = ITEM_TYPE_HELMET,       .attributes =  0, .price =   200, .shop_availability =  1,
    },
    [ITEM_ID_BRONZE_HELMET] = {
        .palette = 13, .sprite_id =  81, .required_level =  4, .type_flags = 0x20, .secondary_data_id =   1,
        .type = ITEM_TYPE_HELMET,       .attributes =  0, .price =   500, .shop_availability =  2,
    },
    [ITEM_ID_IRON_HELMET] = {
        .palette =  9, .sprite_id =  81, .required_level =  7, .type_flags = 0x20, .secondary_data_id =   2,
        .type = ITEM_TYPE_HELMET,       .attributes =  0, .price =  1000, .shop_availability =  3,
    },
    [ITEM_ID_BARBUTA] = {
        .palette = 11, .sprite_id =  82, .required_level =  9, .type_flags = 0x20, .secondary_data_id =   3,
        .type = ITEM_TYPE_HELMET,       .attributes =  0, .price =  1500, .shop_availability =  5,
    },
    [ITEM_ID_MYTHRIL_HELMET] = {
        .palette = 10, .sprite_id =  83, .required_level = 12, .type_flags = 0x20, .secondary_data_id =   4,
        .type = ITEM_TYPE_HELMET,       .attributes =  0, .price =  2100, .shop_availability =  6,
    },
    [ITEM_ID_GOLD_HELMET] = {
        .palette =  0, .sprite_id =  83, .required_level = 15, .type_flags = 0x20, .secondary_data_id =   5,
        .type = ITEM_TYPE_HELMET,       .attributes =  0, .price =  2800, .shop_availability =  7,
    },
    [ITEM_ID_CROSS_HELMET] = {
        .palette = 13, .sprite_id =  84, .required_level = 17, .type_flags = 0x20, .secondary_data_id =   6,
        .type = ITEM_TYPE_HELMET,       .attributes =  0, .price =  4000, .shop_availability =  8,
    },
    [ITEM_ID_DIAMOND_HELMET] = {
        .palette = 12, .sprite_id =  85, .required_level = 22, .type_flags = 0x20, .secondary_data_id =   7,
        .type = ITEM_TYPE_HELMET,       .attributes =  0, .price =  6000, .shop_availability = 10,
    },
    [ITEM_ID_PLATINA_HELMET] = {
        .palette = 10, .sprite_id =  86, .required_level = 25, .type_flags = 0x20, .secondary_data_id =   8,
        .type = ITEM_TYPE_HELMET,       .attributes =  0, .price =  8000, .shop_availability = 12,
    },
    [ITEM_ID_CIRCLET] = {
        .palette = 11, .sprite_id =  87, .required_level = 29, .type_flags = 0x20, .secondary_data_id =   9,
        .type = ITEM_TYPE_HELMET,       .attributes =  0, .price = 10000, .shop_availability = 12,
    },
    [ITEM_ID_CRYSTAL_HELMET] = {
        .palette =  9, .sprite_id =  85, .required_level = 27, .type_flags = 0x20, .secondary_data_id =  10,
        .type = ITEM_TYPE_HELMET,       .attributes =  0, .price = 14000, .shop_availability = 14,
    },
    [ITEM_ID_GENJI_HELMET] = {
        .palette = 12, .sprite_id =  88, .required_level = 36, .type_flags = 0x22, .secondary_data_id =  11,
        .type = ITEM_TYPE_HELMET,       .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_GRAND_HELMET] = {
        .palette =  9, .sprite_id =  89, .required_level = 40, .type_flags = 0x22, .secondary_data_id =  12,
        .type = ITEM_TYPE_HELMET,       .attributes = 20, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_LEATHER_HAT] = {
        .palette = 11, .sprite_id =  90, .required_level =  1, .type_flags = 0x20, .secondary_data_id =  13,
        .type = ITEM_TYPE_HAT,          .attributes =  0, .price =   150, .shop_availability =  1,
    },
    [ITEM_ID_FEATHER_HAT] = {
        .palette = 13, .sprite_id =  91, .required_level =  4, .type_flags = 0x20, .secondary_data_id =  14,
        .type = ITEM_TYPE_HAT,          .attributes =  0, .price =   350, .shop_availability =  2,
    },
    [ITEM_ID_RED_HOOD] = {
        .palette = 12, .sprite_id =  92, .required_level =  7, .type_flags = 0x20, .secondary_data_id =  15,
        .type = ITEM_TYPE_HAT,          .attributes =  0, .price =   800, .shop_availability =  3,
    },
    [ITEM_ID_HEADGEAR] = {
        .palette = 10, .sprite_id =  93, .required_level = 10, .type_flags = 0x20, .secondary_data_id =  16,
        .type = ITEM_TYPE_HAT,          .attributes = 21, .price =  1200, .shop_availability =  5,
    },
    [ITEM_ID_TRIANGLE_HAT] = {
        .palette = 12, .sprite_id =  94, .required_level = 13, .type_flags = 0x20, .secondary_data_id =  17,
        .type = ITEM_TYPE_HAT,          .attributes = 22, .price =  1800, .shop_availability =  6,
    },
    [ITEM_ID_GREEN_BERET] = {
        .palette = 11, .sprite_id =  95, .required_level = 16, .type_flags = 0x20, .secondary_data_id =  18,
        .type = ITEM_TYPE_HAT,          .attributes = 23, .price =  3000, .shop_availability =  7,
    },
    [ITEM_ID_TWIST_HEADBAND] = {
        .palette =  2, .sprite_id =  96, .required_level = 21, .type_flags = 0x20, .secondary_data_id =  19,
        .type = ITEM_TYPE_HAT,          .attributes = 24, .price =  5000, .shop_availability =  9,
    },
    [ITEM_ID_HOLY_MITER] = {
        .palette = 11, .sprite_id =  97, .required_level = 24, .type_flags = 0x20, .secondary_data_id =  20,
        .type = ITEM_TYPE_HAT,          .attributes = 25, .price =  6000, .shop_availability = 10,
    },
    [ITEM_ID_BLACK_HOOD] = {
        .palette = 15, .sprite_id =  92, .required_level = 27, .type_flags = 0x20, .secondary_data_id =  21,
        .type = ITEM_TYPE_HAT,          .attributes =  0, .price =  7000, .shop_availability = 11,
    },
    [ITEM_ID_GOLDEN_HAIRPIN] = {
        .palette = 11, .sprite_id =  98, .required_level = 32, .type_flags = 0x20, .secondary_data_id =  22,
        .type = ITEM_TYPE_HAT,          .attributes = 26, .price = 12000, .shop_availability = 12,
    },
    [ITEM_ID_FLASH_HAT] = {
        .palette = 13, .sprite_id =  99, .required_level = 38, .type_flags = 0x20, .secondary_data_id =  23,
        .type = ITEM_TYPE_HAT,          .attributes = 27, .price = 16000, .shop_availability = 14,
    },
    [ITEM_ID_THIEF_HAT] = {
        .palette =  9, .sprite_id =  95, .required_level = 46, .type_flags = 0x20, .secondary_data_id =  24,
        .type = ITEM_TYPE_HAT,          .attributes = 28, .price = 35000, .shop_availability = 15,
    },
    [ITEM_ID_CACHUSHA] = {
        .palette = 11, .sprite_id = 100, .required_level = 50, .type_flags = 0x22, .secondary_data_id =  25,
        .type = ITEM_TYPE_RIBBON,       .attributes = 69, .price = 20000, .shop_availability = 20,
    },
    [ITEM_ID_BARETTE] = {
        .palette = 12, .sprite_id = 101, .required_level = 51, .type_flags = 0x22, .secondary_data_id =  26,
        .type = ITEM_TYPE_RIBBON,       .attributes = 70, .price = 20000, .shop_availability = 20,
    },
    [ITEM_ID_RIBBON] = {
        .palette = 11, .sprite_id = 102, .required_level = 52, .type_flags = 0x22, .secondary_data_id =  27,
        .type = ITEM_TYPE_RIBBON,       .attributes = 71, .price = 60000, .shop_availability = 20,
    },
    [ITEM_ID_LEATHER_ARMOR] = {
        .palette =  0, .sprite_id = 106, .required_level =  1, .type_flags = 0x10, .secondary_data_id =  28,
        .type = ITEM_TYPE_ARMOR,        .attributes =  0, .price =   200, .shop_availability =  1,
    },
    [ITEM_ID_LINEN_CUIRASS] = {
        .palette = 11, .sprite_id = 107, .required_level =  4, .type_flags = 0x10, .secondary_data_id =  29,
        .type = ITEM_TYPE_ARMOR,        .attributes =  0, .price =   600, .shop_availability =  2,
    },
    [ITEM_ID_BRONZE_ARMOR] = {
        .palette = 14, .sprite_id = 103, .required_level =  6, .type_flags = 0x10, .secondary_data_id =  30,
        .type = ITEM_TYPE_ARMOR,        .attributes =  0, .price =   800, .shop_availability =  3,
    },
    [ITEM_ID_CHAIN_MAIL] = {
        .palette =  3, .sprite_id = 108, .required_level =  8, .type_flags = 0x10, .secondary_data_id =  31,
        .type = ITEM_TYPE_ARMOR,        .attributes =  0, .price =  1300, .shop_availability =  4,
    },
    [ITEM_ID_MYTHRIL_ARMOR] = {
        .palette =  9, .sprite_id = 103, .required_level = 11, .type_flags = 0x10, .secondary_data_id =  32,
        .type = ITEM_TYPE_ARMOR,        .attributes =  0, .price =  2000, .shop_availability =  5,
    },
    [ITEM_ID_PLATE_MAIL] = {
        .palette =  0, .sprite_id = 104, .required_level = 14, .type_flags = 0x10, .secondary_data_id =  33,
        .type = ITEM_TYPE_ARMOR,        .attributes =  0, .price =  3000, .shop_availability =  6,
    },
    [ITEM_ID_GOLD_ARMOR] = {
        .palette =  2, .sprite_id = 104, .required_level = 17, .type_flags = 0x10, .secondary_data_id =  34,
        .type = ITEM_TYPE_ARMOR,        .attributes =  0, .price =  3600, .shop_availability =  7,
    },
    [ITEM_ID_DIAMOND_ARMOR] = {
        .palette = 10, .sprite_id = 105, .required_level = 22, .type_flags = 0x10, .secondary_data_id =  35,
        .type = ITEM_TYPE_ARMOR,        .attributes =  0, .price =  6000, .shop_availability = 10,
    },
    [ITEM_ID_PLATINA_ARMOR] = {
        .palette =  8, .sprite_id = 109, .required_level = 26, .type_flags = 0x10, .secondary_data_id =  36,
        .type = ITEM_TYPE_ARMOR,        .attributes =  0, .price =  9000, .shop_availability = 12,
    },
    [ITEM_ID_CARABINI_MAIL] = {
        .palette =  8, .sprite_id = 110, .required_level = 30, .type_flags = 0x10, .secondary_data_id =  37,
        .type = ITEM_TYPE_ARMOR,        .attributes =  0, .price = 13000, .shop_availability = 13,
    },
    [ITEM_ID_CRYSTAL_MAIL] = {
        .palette =  5, .sprite_id = 105, .required_level = 37, .type_flags = 0x10, .secondary_data_id =  38,
        .type = ITEM_TYPE_ARMOR,        .attributes =  0, .price = 19000, .shop_availability = 14,
    },
    [ITEM_ID_GENJI_ARMOR] = {
        .palette =  3, .sprite_id = 111, .required_level = 37, .type_flags = 0x12, .secondary_data_id =  39,
        .type = ITEM_TYPE_ARMOR,        .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_REFLECT_MAIL] = {
        .palette =  3, .sprite_id = 112, .required_level = 39, .type_flags = 0x12, .secondary_data_id =  40,
        .type = ITEM_TYPE_ARMOR,        .attributes = 29, .price = 18000, .shop_availability = 14,
    },
    [ITEM_ID_MAXIMILLIAN] = {
        .palette = 13, .sprite_id = 113, .required_level = 45, .type_flags = 0x12, .secondary_data_id =  41,
        .type = ITEM_TYPE_ARMOR,        .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_CLOTHES] = {
        .palette =  6, .sprite_id = 116, .required_level =  1, .type_flags = 0x10, .secondary_data_id =  42,
        .type = ITEM_TYPE_CLOTHES,      .attributes =  0, .price =   150, .shop_availability =  1,
    },
    [ITEM_ID_LEATHER_OUTFIT] = {
        .palette =  3, .sprite_id = 117, .required_level =  3, .type_flags = 0x10, .secondary_data_id =  43,
        .type = ITEM_TYPE_CLOTHES,      .attributes =  0, .price =   300, .shop_availability =  2,
    },
    [ITEM_ID_LEATHER_VEST] = {
        .palette =  2, .sprite_id = 118, .required_level =  5, .type_flags = 0x10, .secondary_data_id =  44,
        .type = ITEM_TYPE_CLOTHES,      .attributes =  0, .price =   500, .shop_availability =  3,
    },
    [ITEM_ID_CHAIN_VEST] = {
        .palette =  6, .sprite_id = 119, .required_level =  7, .type_flags = 0x10, .secondary_data_id =  45,
        .type = ITEM_TYPE_CLOTHES,      .attributes =  0, .price =   900, .shop_availability =  4,
    },
    [ITEM_ID_MYTHRIL_VEST] = {
        .palette =  4, .sprite_id = 115, .required_level = 10, .type_flags = 0x10, .secondary_data_id =  46,
        .type = ITEM_TYPE_CLOTHES,      .attributes =  0, .price =  1500, .shop_availability =  5,
    },
    [ITEM_ID_ADAMAN_VEST] = {
        .palette = 11, .sprite_id = 115, .required_level = 12, .type_flags = 0x10, .secondary_data_id =  47,
        .type = ITEM_TYPE_CLOTHES,      .attributes =  0, .price =  1600, .shop_availability =  6,
    },
    [ITEM_ID_WIZARD_OUTFIT] = {
        .palette =  3, .sprite_id = 120, .required_level = 14, .type_flags = 0x10, .secondary_data_id =  48,
        .type = ITEM_TYPE_CLOTHES,      .attributes =  0, .price =  1900, .shop_availability =  7,
    },
    [ITEM_ID_BRIGANDINE] = {
        .palette =  1, .sprite_id = 121, .required_level = 17, .type_flags = 0x10, .secondary_data_id =  49,
        .type = ITEM_TYPE_CLOTHES,      .attributes =  0, .price =  2500, .shop_availability =  8,
    },
    [ITEM_ID_JUDO_OUTFIT] = {
        .palette =  0, .sprite_id = 122, .required_level = 21, .type_flags = 0x10, .secondary_data_id =  50,
        .type = ITEM_TYPE_CLOTHES,      .attributes = 30, .price =  4000, .shop_availability = 10,
    },
    [ITEM_ID_POWER_SLEEVE] = {
        .palette =  3, .sprite_id = 123, .required_level = 25, .type_flags = 0x10, .secondary_data_id =  51,
        .type = ITEM_TYPE_CLOTHES,      .attributes = 31, .price =  7000, .shop_availability = 11,
    },
    [ITEM_ID_EARTH_CLOTHES] = {
        .palette = 11, .sprite_id = 124, .required_level = 29, .type_flags = 0x10, .secondary_data_id =  52,
        .type = ITEM_TYPE_CLOTHES,      .attributes = 32, .price = 10000, .shop_availability = 13,
    },
    [ITEM_ID_SECRET_CLOTHES] = {
        .palette =  3, .sprite_id = 114, .required_level = 35, .type_flags = 0x12, .secondary_data_id =  53,
        .type = ITEM_TYPE_CLOTHES,      .attributes = 33, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_BLACK_COSTUME] = {
        .palette = 11, .sprite_id = 114, .required_level = 37, .type_flags = 0x10, .secondary_data_id =  54,
        .type = ITEM_TYPE_CLOTHES,      .attributes = 34, .price = 12000, .shop_availability = 14,
    },
    [ITEM_ID_RUBBER_COSTUME] = {
        .palette =  3, .sprite_id = 125, .required_level = 50, .type_flags = 0x12, .secondary_data_id =  55,
        .type = ITEM_TYPE_CLOTHES,      .attributes = 35, .price = 48000, .shop_availability = 20,
    },
    [ITEM_ID_LINEN_ROBE] = {
        .palette =  6, .sprite_id = 126, .required_level =  3, .type_flags = 0x10, .secondary_data_id =  56,
        .type = ITEM_TYPE_ROBE,         .attributes =  0, .price =  1200, .shop_availability =  3,
    },
    [ITEM_ID_SILK_ROBE] = {
        .palette =  1, .sprite_id = 126, .required_level =  5, .type_flags = 0x10, .secondary_data_id =  57,
        .type = ITEM_TYPE_ROBE,         .attributes =  0, .price =  2400, .shop_availability =  4,
    },
    [ITEM_ID_WIZARD_ROBE] = {
        .palette = 11, .sprite_id = 127, .required_level = 11, .type_flags = 0x10, .secondary_data_id =  58,
        .type = ITEM_TYPE_ROBE,         .attributes = 36, .price =  4000, .shop_availability =  7,
    },
    [ITEM_ID_CHAMELEON_ROBE] = {
        .palette = 11, .sprite_id = 128, .required_level = 16, .type_flags = 0x12, .secondary_data_id =  59,
        .type = ITEM_TYPE_ROBE,         .attributes = 37, .price =  5000, .shop_availability = 10,
    },
    [ITEM_ID_WHITE_ROBE] = {
        .palette = 12, .sprite_id = 129, .required_level = 26, .type_flags = 0x10, .secondary_data_id =  60,
        .type = ITEM_TYPE_ROBE,         .attributes = 38, .price =  9000, .shop_availability = 11,
    },
    [ITEM_ID_BLACK_ROBE] = {
        .palette = 12, .sprite_id = 130, .required_level = 31, .type_flags = 0x10, .secondary_data_id =  61,
        .type = ITEM_TYPE_ROBE,         .attributes = 39, .price = 13000, .shop_availability = 12,
    },
    [ITEM_ID_LIGHT_ROBE] = {
        .palette = 13, .sprite_id = 131, .required_level = 38, .type_flags = 0x10, .secondary_data_id =  62,
        .type = ITEM_TYPE_ROBE,         .attributes = 40, .price = 30000, .shop_availability = 14,
    },
    [ITEM_ID_ROBE_OF_LORDS] = {
        .palette = 13, .sprite_id = 127, .required_level = 45, .type_flags = 0x12, .secondary_data_id =  63,
        .type = ITEM_TYPE_ROBE,         .attributes = 41, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_BATTLE_BOOTS] = {
        .palette =  0, .sprite_id = 132, .required_level = 10, .type_flags = 0x08, .secondary_data_id =   0,
        .type = ITEM_TYPE_SHOES,        .attributes = 42, .price =  1000, .shop_availability =  2,
    },
    [ITEM_ID_SPIKE_SHOES] = {
        .palette =  0, .sprite_id = 133, .required_level = 20, .type_flags = 0x08, .secondary_data_id =   1,
        .type = ITEM_TYPE_SHOES,        .attributes = 43, .price =  1200, .shop_availability =  5,
    },
    [ITEM_ID_GERMINAS_BOOTS] = {
        .palette =  1, .sprite_id = 134, .required_level = 30, .type_flags = 0x08, .secondary_data_id =   2,
        .type = ITEM_TYPE_SHOES,        .attributes = 44, .price =  5000, .shop_availability = 10,
    },
    [ITEM_ID_RUBBER_SHOES] = {
        .palette =  1, .sprite_id = 135, .required_level =  5, .type_flags = 0x0a, .secondary_data_id =   3,
        .type = ITEM_TYPE_SHOES,        .attributes = 45, .price =  1500, .shop_availability =  7,
    },
    [ITEM_ID_FEATHER_BOOTS] = {
        .palette =  2, .sprite_id = 136, .required_level = 50, .type_flags = 0x0a, .secondary_data_id =   4,
        .type = ITEM_TYPE_SHOES,        .attributes = 46, .price =  2500, .shop_availability =  9,
    },
    [ITEM_ID_SPRINT_SHOES] = {
        .palette =  5, .sprite_id = 137, .required_level = 30, .type_flags = 0x0a, .secondary_data_id =   5,
        .type = ITEM_TYPE_SHOES,        .attributes = 47, .price =  7000, .shop_availability = 12,
    },
    [ITEM_ID_RED_SHOES] = {
        .palette =  3, .sprite_id = 138, .required_level = 40, .type_flags = 0x0a, .secondary_data_id =   6,
        .type = ITEM_TYPE_SHOES,        .attributes = 48, .price = 10000, .shop_availability = 14,
    },
    [ITEM_ID_POWER_WRIST] = {
        .palette =  0, .sprite_id = 139, .required_level = 20, .type_flags = 0x08, .secondary_data_id =   7,
        .type = ITEM_TYPE_GAUNTLET,     .attributes = 49, .price =  5000, .shop_availability =  6,
    },
    [ITEM_ID_GENJI_GAUNTLET] = {
        .palette =  3, .sprite_id = 140, .required_level = 50, .type_flags = 0x0a, .secondary_data_id =   8,
        .type = ITEM_TYPE_GAUNTLET,     .attributes = 50, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_MAGIC_GAUNTLET] = {
        .palette =  3, .sprite_id = 141, .required_level = 35, .type_flags = 0x08, .secondary_data_id =   9,
        .type = ITEM_TYPE_GAUNTLET,     .attributes = 51, .price = 20000, .shop_availability =  9,
    },
    [ITEM_ID_BRACER] = {
        .palette =  4, .sprite_id = 142, .required_level = 60, .type_flags = 0x08, .secondary_data_id =  10,
        .type = ITEM_TYPE_GAUNTLET,     .attributes = 52, .price = 50000, .shop_availability = 12,
    },
    [ITEM_ID_REFLECT_RING] = {
        .palette =  0, .sprite_id = 143, .required_level = 50, .type_flags = 0x0a, .secondary_data_id =  11,
        .type = ITEM_TYPE_RING,         .attributes = 53, .price = 10000, .shop_availability =  9,
    },
    [ITEM_ID_DEFENSE_RING] = {
        .palette =  6, .sprite_id = 143, .required_level = 25, .type_flags = 0x08, .secondary_data_id =  12,
        .type = ITEM_TYPE_RING,         .attributes = 54, .price =  5000, .shop_availability =  7,
    },
    [ITEM_ID_MAGIC_RING] = {
        .palette =  0, .sprite_id = 144, .required_level = 25, .type_flags = 0x08, .secondary_data_id =  13,
        .type = ITEM_TYPE_RING,         .attributes = 55, .price = 10000, .shop_availability = 11,
    },
    [ITEM_ID_CURSED_RING] = {
        .palette =  4, .sprite_id = 144, .required_level =  5, .type_flags = 0x0a, .secondary_data_id =  14,
        .type = ITEM_TYPE_RING,         .attributes = 56, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_ANGEL_RING] = {
        .palette =  8, .sprite_id = 145, .required_level = 25, .type_flags = 0x0a, .secondary_data_id =  15,
        .type = ITEM_TYPE_RING,         .attributes = 57, .price = 20000, .shop_availability = 13,
    },
    [ITEM_ID_DIAMOND_ARMLET] = {
        .palette =  4, .sprite_id = 146, .required_level = 26, .type_flags = 0x08, .secondary_data_id =  16,
        .type = ITEM_TYPE_ARMLET,       .attributes = 58, .price =  5000, .shop_availability =  8,
    },
    [ITEM_ID_JADE_ARMLET] = {
        .palette = 11, .sprite_id = 147, .required_level = 25, .type_flags = 0x08, .secondary_data_id =  17,
        .type = ITEM_TYPE_ARMLET,       .attributes = 59, .price = 10000, .shop_availability = 10,
    },
    [ITEM_ID_108_GEMS] = {
        .palette =  0, .sprite_id = 148, .required_level = 25, .type_flags = 0x08, .secondary_data_id =  18,
        .type = ITEM_TYPE_ARMLET,       .attributes = 60, .price = 15000, .shop_availability = 11,
    },
    [ITEM_ID_N_KAI_ARMLET] = {
        .palette = 11, .sprite_id = 149, .required_level = 25, .type_flags = 0x08, .secondary_data_id =  19,
        .type = ITEM_TYPE_ARMLET,       .attributes = 61, .price = 10000, .shop_availability =  9,
    },
    [ITEM_ID_DEFENSE_ARMLET] = {
        .palette =  6, .sprite_id = 150, .required_level = 25, .type_flags = 0x08, .secondary_data_id =  20,
        .type = ITEM_TYPE_ARMLET,       .attributes = 62, .price =  7000, .shop_availability =  7,
    },
    [ITEM_ID_SMALL_MANTLE] = {
        .palette =  9, .sprite_id = 151, .required_level = 10, .type_flags = 0x08, .secondary_data_id =  21,
        .type = ITEM_TYPE_MANTLE,       .attributes =  0, .price =   300, .shop_availability =  3,
    },
    [ITEM_ID_LEATHER_MANTLE] = {
        .palette = 14, .sprite_id = 152, .required_level = 20, .type_flags = 0x08, .secondary_data_id =  22,
        .type = ITEM_TYPE_MANTLE,       .attributes =  0, .price =   800, .shop_availability =  5,
    },
    [ITEM_ID_WIZARD_MANTLE] = {
        .palette = 13, .sprite_id = 153, .required_level = 30, .type_flags = 0x08, .secondary_data_id =  23,
        .type = ITEM_TYPE_MANTLE,       .attributes = 63, .price =  2000, .shop_availability =  7,
    },
    [ITEM_ID_ELF_MANTLE] = {
        .palette = 11, .sprite_id = 154, .required_level = 40, .type_flags = 0x08, .secondary_data_id =  24,
        .type = ITEM_TYPE_MANTLE,       .attributes =  0, .price =  8000, .shop_availability = 10,
    },
    [ITEM_ID_DRACULA_MANTLE] = {
        .palette = 14, .sprite_id = 155, .required_level = 49, .type_flags = 0x08, .secondary_data_id =  25,
        .type = ITEM_TYPE_MANTLE,       .attributes =  0, .price = 15000, .shop_availability = 12,
    },
    [ITEM_ID_FEATHER_MANTLE] = {
        .palette = 13, .sprite_id = 156, .required_level = 50, .type_flags = 0x08, .secondary_data_id =  26,
        .type = ITEM_TYPE_MANTLE,       .attributes =  0, .price = 20000, .shop_availability = 14,
    },
    [ITEM_ID_VANISH_MANTLE] = {
        .palette = 14, .sprite_id = 157, .required_level =  5, .type_flags = 0x0a, .secondary_data_id =  27,
        .type = ITEM_TYPE_MANTLE,       .attributes = 64, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_CHANTAGE] = {
        .palette = 11, .sprite_id = 158, .required_level =  5, .type_flags = 0x0a, .secondary_data_id =  28,
        .type = ITEM_TYPE_PERFUME,      .attributes = 65, .price = 60000, .shop_availability = 20,
    },
    [ITEM_ID_CHERCHE] = {
        .palette = 13, .sprite_id = 159, .required_level =  5, .type_flags = 0x0a, .secondary_data_id =  29,
        .type = ITEM_TYPE_PERFUME,      .attributes = 66, .price = 60000, .shop_availability = 20,
    },
    [ITEM_ID_SETIEMSON] = {
        .palette =  2, .sprite_id = 160, .required_level =  5, .type_flags = 0x0a, .secondary_data_id =  30,
        .type = ITEM_TYPE_PERFUME,      .attributes = 67, .price = 60000, .shop_availability = 20,
    },
    [ITEM_ID_SALTY_RAGE] = {
        .palette =  8, .sprite_id = 161, .required_level =  5, .type_flags = 0x0a, .secondary_data_id =  31,
        .type = ITEM_TYPE_PERFUME,      .attributes = 68, .price = 60000, .shop_availability = 20,
    },
    [ITEM_ID_POTION] = {
        .palette = 13, .sprite_id = 162, .required_level =  1, .type_flags = 0x02, .secondary_data_id =   0,
        .type = ITEM_TYPE_CONSUMABLE,   .attributes =  0, .price =    50, .shop_availability =  1,
    },
    [ITEM_ID_HI_POTION] = {
        .palette = 13, .sprite_id = 176, .required_level =  2, .type_flags = 0x02, .secondary_data_id =   1,
        .type = ITEM_TYPE_CONSUMABLE,   .attributes =  0, .price =   200, .shop_availability =  3,
    },
    [ITEM_ID_X_POTION] = {
        .palette = 13, .sprite_id = 177, .required_level =  3, .type_flags = 0x02, .secondary_data_id =   2,
        .type = ITEM_TYPE_CONSUMABLE,   .attributes =  0, .price =   700, .shop_availability =  9,
    },
    [ITEM_ID_ETHER] = {
        .palette = 11, .sprite_id = 165, .required_level =  4, .type_flags = 0x02, .secondary_data_id =   3,
        .type = ITEM_TYPE_CONSUMABLE,   .attributes =  0, .price =   200, .shop_availability =  7,
    },
    [ITEM_ID_HI_ETHER] = {
        .palette = 11, .sprite_id = 166, .required_level =  5, .type_flags = 0x02, .secondary_data_id =   4,
        .type = ITEM_TYPE_CONSUMABLE,   .attributes =  0, .price =   600, .shop_availability = 11,
    },
    [ITEM_ID_ELIXIR] = {
        .palette = 11, .sprite_id = 167, .required_level = 14, .type_flags = 0x02, .secondary_data_id =  13,
        .type = ITEM_TYPE_CONSUMABLE,   .attributes =  0, .price =    10, .shop_availability = 20,
    },
    [ITEM_ID_ANTIDOTE] = {
        .palette = 12, .sprite_id = 168, .required_level =  6, .type_flags = 0x02, .secondary_data_id =   5,
        .type = ITEM_TYPE_CONSUMABLE,   .attributes =  0, .price =    50, .shop_availability =  1,
    },
    [ITEM_ID_EYE_DROP] = {
        .palette = 14, .sprite_id = 169, .required_level =  7, .type_flags = 0x02, .secondary_data_id =   6,
        .type = ITEM_TYPE_CONSUMABLE,   .attributes =  0, .price =    50, .shop_availability =  1,
    },
    [ITEM_ID_ECHO_GRASS] = {
        .palette = 11, .sprite_id = 170, .required_level =  8, .type_flags = 0x02, .secondary_data_id =   7,
        .type = ITEM_TYPE_CONSUMABLE,   .attributes =  0, .price =    50, .shop_availability =  2,
    },
    [ITEM_ID_MAIDENS_KISS] = {
        .palette =  9, .sprite_id = 171, .required_level =  9, .type_flags = 0x02, .secondary_data_id =   8,
        .type = ITEM_TYPE_CONSUMABLE,   .attributes =  0, .price =    50, .shop_availability =  2,
    },
    [ITEM_ID_SOFT] = {
        .palette = 13, .sprite_id = 172, .required_level = 10, .type_flags = 0x02, .secondary_data_id =   9,
        .type = ITEM_TYPE_CONSUMABLE,   .attributes =  0, .price =   100, .shop_availability =  2,
    },
    [ITEM_ID_HOLY_WATER] = {
        .palette =  9, .sprite_id = 173, .required_level = 11, .type_flags = 0x02, .secondary_data_id =  10,
        .type = ITEM_TYPE_CONSUMABLE,   .attributes =  0, .price =  2000, .shop_availability =  5,
    },
    [ITEM_ID_REMEDY] = {
        .palette = 11, .sprite_id = 174, .required_level = 12, .type_flags = 0x02, .secondary_data_id =  11,
        .type = ITEM_TYPE_CONSUMABLE,   .attributes =  0, .price =   350, .shop_availability =  7,
    },
    [ITEM_ID_PHOENIX_DOWN] = {
        .palette = 14, .sprite_id = 175, .required_level = 13, .type_flags = 0x02, .secondary_data_id =  12,
        .type = ITEM_TYPE_CONSUMABLE,   .attributes =  0, .price =   300, .shop_availability =  1,
    },
    [254] = {
        .palette =  0, .sprite_id =   0, .required_level =  0, .type_flags = 0x02, .secondary_data_id =   0,
        .type = ITEM_TYPE_UNARMED,      .attributes =  0, .price =     0, .shop_availability =  0,
    },
    [ITEM_ID_NONE] = {
        .palette =  0, .sprite_id =   0, .required_level =  0, .type_flags = 0x02, .secondary_data_id =   0,
        .type = ITEM_TYPE_UNARMED,      .attributes =  0, .price =     0, .shop_availability =  0,
    },
};
/* clang-format on */

/* clang-format off */
weapon_data_t g_item_weapon_data[ITEM_ID_SHIELD_FIRST] = {
    [ITEM_ID_NOTHING] = {
        .range = 1, .flags = 0x88, .formula = 1, ._unknown_03 = 0xff, .power =  0, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_DAGGER] = {
        .range = 1, .flags = 0x8a, .formula = 1, ._unknown_03 = 0xff, .power =  3, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_MYTHRIL_KNIFE] = {
        .range = 1, .flags = 0x8a, .formula = 1, ._unknown_03 = 0xff, .power =  4, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_BLIND_KNIFE] = {
        .range = 1, .flags = 0x8a, .formula = 1, ._unknown_03 = 0xff, .power =  4, .evade =  5, .element = 0x00,
        .proc_id =  9,
    },
    [ITEM_ID_MAGE_MASHER] = {
        .range = 1, .flags = 0x8a, .formula = 1, ._unknown_03 = 0xff, .power =  4, .evade =  5, .element = 0x00,
        .proc_id = 10,
    },
    [ITEM_ID_PLATINA_DAGGER] = {
        .range = 1, .flags = 0x8a, .formula = 1, ._unknown_03 = 0xff, .power =  5, .evade = 10, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_MAIN_GAUCHE] = {
        .range = 1, .flags = 0x8a, .formula = 1, ._unknown_03 = 0xff, .power =  6, .evade = 40, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_ORICHALCUM] = {
        .range = 1, .flags = 0x8a, .formula = 1, ._unknown_03 = 0xff, .power =  7, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_ASSASSIN_DAGGER] = {
        .range = 1, .flags = 0x8a, .formula = 1, ._unknown_03 = 0xff, .power =  7, .evade =  5, .element = 0x00,
        .proc_id = 11,
    },
    [ITEM_ID_AIR_KNIFE] = {
        .range = 1, .flags = 0x8a, .formula = 1, ._unknown_03 = 0xff, .power = 10, .evade =  5, .element = 0x10,
        .proc_id =  0,
    },
    [ITEM_ID_ZORLIN_SHAPE] = {
        .range = 1, .flags = 0x8a, .formula = 1, ._unknown_03 = 0xff, .power = 12, .evade = 10, .element = 0x00,
        .proc_id = 12,
    },
    [ITEM_ID_HIDDEN_KNIFE] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power =  8, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_NINJA_KNIFE] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power =  9, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_SHORT_EDGE] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 10, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_NINJA_EDGE] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 12, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_SPELL_EDGE] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 13, .evade =  5, .element = 0x00,
        .proc_id = 13,
    },
    [ITEM_ID_SASUKE_KNIFE] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 14, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_IGA_KNIFE] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 15, .evade = 10, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_KOGA_KNIFE] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 15, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_BROAD_SWORD] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power =  4, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_LONG_SWORD] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power =  5, .evade = 10, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_IRON_SWORD] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power =  6, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_MYTHRIL_SWORD] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power =  7, .evade =  8, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_BLOOD_SWORD] = {
        .range = 1, .flags = 0x8e, .formula = 6, ._unknown_03 = 0xff, .power =  8, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_CORAL_SWORD] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power =  8, .evade =  5, .element = 0x40,
        .proc_id =  0,
    },
    [ITEM_ID_ANCIENT_SWORD] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power =  9, .evade =  5, .element = 0x00,
        .proc_id = 14,
    },
    [ITEM_ID_SLEEP_SWORD] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power =  9, .evade =  5, .element = 0x00,
        .proc_id = 15,
    },
    [ITEM_ID_PLATINUM_SWORD] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 12, .evade = 10, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_DIAMOND_SWORD] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 10, .evade = 10, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_ICE_BRAND] = {
        .range = 1, .flags = 0x8e, .formula = 2, ._unknown_03 = 0xff, .power = 13, .evade = 10, .element = 0x20,
        .proc_id = 25,
    },
    [ITEM_ID_RUNE_BLADE] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 14, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_NAGRAROCK] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power =  1, .evade = 50, .element = 0x00,
        .proc_id = 16,
    },
    [ITEM_ID_MATERIA_BLADE] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 10, .evade = 10, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_DEFENDER] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 16, .evade = 60, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_SAVE_THE_QUEEN] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 18, .evade = 30, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_EXCALIBUR] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 21, .evade = 35, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_RAGNAROK] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 24, .evade = 20, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_CHAOS_BLADE] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 40, .evade = 20, .element = 0x00,
        .proc_id = 17,
    },
    [ITEM_ID_ASURA_KNIFE] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power =  7, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_KOUTETSU_KNIFE] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power =  8, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_BIZEN_BOAT] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power =  9, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_MURASAME] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 10, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_HEAVENS_CLOUD] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 11, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_KIYOMORI] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 12, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_MURAMASA] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 14, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_KIKUICHIMOJI] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 15, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_MASAMUNE] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 18, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_CHIRIJIRADEN] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 25, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_BATTLE_AXE] = {
        .range = 1, .flags = 0x87, .formula = 1, ._unknown_03 = 0xff, .power =  9, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_GIANT_AXE] = {
        .range = 1, .flags = 0x87, .formula = 1, ._unknown_03 = 0xff, .power = 12, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_SLASHER] = {
        .range = 1, .flags = 0x87, .formula = 1, ._unknown_03 = 0xff, .power = 16, .evade =  0, .element = 0x00,
        .proc_id = 18,
    },
    [ITEM_ID_ROD] = {
        .range = 1, .flags = 0x8c, .formula = 1, ._unknown_03 = 0xff, .power =  3, .evade = 20, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_THUNDER_ROD] = {
        .range = 1, .flags = 0x8c, .formula = 2, ._unknown_03 = 0xff, .power =  3, .evade = 20, .element = 0x40,
        .proc_id = 20,
    },
    [ITEM_ID_FLAME_ROD] = {
        .range = 1, .flags = 0x8c, .formula = 2, ._unknown_03 = 0xff, .power =  3, .evade = 20, .element = 0x80,
        .proc_id = 16,
    },
    [ITEM_ID_ICE_ROD] = {
        .range = 1, .flags = 0x8c, .formula = 2, ._unknown_03 = 0xff, .power =  3, .evade = 20, .element = 0x20,
        .proc_id = 24,
    },
    [ITEM_ID_POISON_ROD] = {
        .range = 1, .flags = 0x8c, .formula = 1, ._unknown_03 = 0xff, .power =  3, .evade = 20, .element = 0x00,
        .proc_id = 19,
    },
    [ITEM_ID_WIZARD_ROD] = {
        .range = 1, .flags = 0x8c, .formula = 1, ._unknown_03 = 0xff, .power =  4, .evade = 20, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_DRAGON_ROD] = {
        .range = 1, .flags = 0x8c, .formula = 1, ._unknown_03 = 0xff, .power =  5, .evade = 20, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_FAITH_ROD] = {
        .range = 1, .flags = 0x8c, .formula = 1, ._unknown_03 = 0xff, .power =  5, .evade = 20, .element = 0x00,
        .proc_id = 20,
    },
    [ITEM_ID_OAK_STAFF] = {
        .range = 1, .flags = 0x8c, .formula = 1, ._unknown_03 = 0xff, .power =  3, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_WHITE_STAFF] = {
        .range = 1, .flags = 0x8c, .formula = 1, ._unknown_03 = 0xff, .power =  3, .evade = 15, .element = 0x00,
        .proc_id = 28,
    },
    [ITEM_ID_HEALING_STAFF] = {
        .range = 1, .flags = 0x8c, .formula = 7, ._unknown_03 = 0xff, .power =  4, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_RAINBOW_STAFF] = {
        .range = 1, .flags = 0x8c, .formula = 1, ._unknown_03 = 0xff, .power =  5, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_WIZARD_STAFF] = {
        .range = 1, .flags = 0x8c, .formula = 1, ._unknown_03 = 0xff, .power =  4, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_GOLD_STAFF] = {
        .range = 1, .flags = 0x8c, .formula = 1, ._unknown_03 = 0xff, .power =  6, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_MACE_OF_ZEUS] = {
        .range = 1, .flags = 0x8c, .formula = 1, ._unknown_03 = 0xff, .power =  6, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_SAGE_STAFF] = {
        .range = 1, .flags = 0x8c, .formula = 1, ._unknown_03 = 0xff, .power =  7, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_FLAIL] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power =  9, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_FLAME_WHIP] = {
        .range = 1, .flags = 0x8e, .formula = 2, ._unknown_03 = 0xff, .power = 11, .evade =  0, .element = 0x80,
        .proc_id = 17,
    },
    [ITEM_ID_MORNING_STAR] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 16, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_SCORPION_TAIL] = {
        .range = 1, .flags = 0x8e, .formula = 1, ._unknown_03 = 0xff, .power = 23, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_ROMANDA_GUN] = {
        .range = 8, .flags = 0x20, .formula = 3, ._unknown_03 = 0xff, .power =  6, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_MYTHRIL_GUN] = {
        .range = 8, .flags = 0x20, .formula = 3, ._unknown_03 = 0xff, .power =  8, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_STONE_GUN] = {
        .range = 8, .flags = 0x20, .formula = 3, ._unknown_03 = 0xff, .power = 16, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_BLAZE_GUN] = {
        .range = 8, .flags = 0x20, .formula = 4, ._unknown_03 = 0xff, .power = 20, .evade =  5, .element = 0x20,
        .proc_id =  0,
    },
    [ITEM_ID_GLACIER_GUN] = {
        .range = 8, .flags = 0x20, .formula = 4, ._unknown_03 = 0xff, .power = 21, .evade =  5, .element = 0x80,
        .proc_id =  0,
    },
    [ITEM_ID_BLAST_GUN] = {
        .range = 8, .flags = 0x20, .formula = 4, ._unknown_03 = 0xff, .power = 22, .evade =  5, .element = 0x40,
        .proc_id =  0,
    },
    [ITEM_ID_BOW_GUN] = {
        .range = 4, .flags = 0x20, .formula = 1, ._unknown_03 = 0xff, .power =  3, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_NIGHT_KILLER] = {
        .range = 4, .flags = 0x20, .formula = 1, ._unknown_03 = 0xff, .power =  3, .evade =  5, .element = 0x00,
        .proc_id = 21,
    },
    [ITEM_ID_CROSS_BOW] = {
        .range = 4, .flags = 0x20, .formula = 1, ._unknown_03 = 0xff, .power =  4, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_POISON_BOW] = {
        .range = 4, .flags = 0x20, .formula = 1, ._unknown_03 = 0xff, .power =  4, .evade =  5, .element = 0x00,
        .proc_id = 22,
    },
    [ITEM_ID_HUNTING_BOW] = {
        .range = 4, .flags = 0x20, .formula = 1, ._unknown_03 = 0xff, .power =  6, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_GASTRAFITIS] = {
        .range = 4, .flags = 0x20, .formula = 1, ._unknown_03 = 0xff, .power = 10, .evade =  5, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_LONG_BOW] = {
        .range = 5, .flags = 0x15, .formula = 1, ._unknown_03 = 0xff, .power =  4, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_SILVER_BOW] = {
        .range = 5, .flags = 0x15, .formula = 1, ._unknown_03 = 0xff, .power =  5, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_ICE_BOW] = {
        .range = 5, .flags = 0x15, .formula = 1, ._unknown_03 = 0xff, .power =  5, .evade =  0, .element = 0x20,
        .proc_id =  0,
    },
    [ITEM_ID_LIGHTNING_BOW] = {
        .range = 5, .flags = 0x15, .formula = 2, ._unknown_03 = 0xff, .power =  6, .evade =  0, .element = 0x40,
        .proc_id = 21,
    },
    [ITEM_ID_WINDSLASH_BOW] = {
        .range = 5, .flags = 0x15, .formula = 1, ._unknown_03 = 0xff, .power =  8, .evade =  0, .element = 0x10,
        .proc_id =  0,
    },
    [ITEM_ID_MYTHRIL_BOW] = {
        .range = 5, .flags = 0x15, .formula = 1, ._unknown_03 = 0xff, .power =  7, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_ULTIMUS_BOW] = {
        .range = 5, .flags = 0x15, .formula = 1, ._unknown_03 = 0xff, .power = 10, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_YOICHI_BOW] = {
        .range = 5, .flags = 0x15, .formula = 1, ._unknown_03 = 0xff, .power = 12, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_PERSEUS_BOW] = {
        .range = 5, .flags = 0x15, .formula = 1, ._unknown_03 = 0xff, .power = 16, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_RAMIA_HARP] = {
        .range = 3, .flags = 0x20, .formula = 1, ._unknown_03 = 0xff, .power = 10, .evade = 10, .element = 0x00,
        .proc_id = 23,
    },
    [ITEM_ID_BLOODY_STRINGS] = {
        .range = 3, .flags = 0x20, .formula = 6, ._unknown_03 = 0xff, .power = 13, .evade = 10, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_FAIRY_HARP] = {
        .range = 3, .flags = 0x20, .formula = 1, ._unknown_03 = 0xff, .power = 15, .evade = 10, .element = 0x00,
        .proc_id = 24,
    },
    [ITEM_ID_BATTLE_DICT] = {
        .range = 3, .flags = 0x22, .formula = 1, ._unknown_03 = 0xff, .power =  7, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_MONSTER_DICT] = {
        .range = 3, .flags = 0x22, .formula = 1, ._unknown_03 = 0xff, .power =  8, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_PAPYRUS_PLATE] = {
        .range = 3, .flags = 0x22, .formula = 1, ._unknown_03 = 0xff, .power =  9, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_MADLEMGEN] = {
        .range = 3, .flags = 0x22, .formula = 1, ._unknown_03 = 0xff, .power = 11, .evade = 15, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_JAVELIN] = {
        .range = 2, .flags = 0x46, .formula = 1, ._unknown_03 = 0xff, .power =  8, .evade = 10, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_SPEAR] = {
        .range = 2, .flags = 0x46, .formula = 1, ._unknown_03 = 0xff, .power =  9, .evade = 10, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_MYTHRIL_SPEAR] = {
        .range = 2, .flags = 0x46, .formula = 1, ._unknown_03 = 0xff, .power = 10, .evade = 10, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_PARTISAN] = {
        .range = 2, .flags = 0x46, .formula = 1, ._unknown_03 = 0xff, .power = 11, .evade = 10, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_OBERISK] = {
        .range = 2, .flags = 0x46, .formula = 1, ._unknown_03 = 0xff, .power = 12, .evade = 10, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_HOLY_LANCE] = {
        .range = 2, .flags = 0x46, .formula = 2, ._unknown_03 = 0xff, .power = 14, .evade = 10, .element = 0x02,
        .proc_id = 15,
    },
    [ITEM_ID_DRAGON_WHISKER] = {
        .range = 2, .flags = 0x46, .formula = 1, ._unknown_03 = 0xff, .power = 17, .evade = 10, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_JAVELIN_RARE] = {
        .range = 2, .flags = 0x46, .formula = 1, ._unknown_03 = 0xff, .power = 30, .evade = 10, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_CYPRESS_ROD] = {
        .range = 2, .flags = 0x46, .formula = 1, ._unknown_03 = 0xff, .power =  6, .evade = 20, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_BATTLE_BAMBOO] = {
        .range = 2, .flags = 0x46, .formula = 1, ._unknown_03 = 0xff, .power =  7, .evade = 20, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_MUSK_ROD] = {
        .range = 2, .flags = 0x46, .formula = 1, ._unknown_03 = 0xff, .power =  8, .evade = 20, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_IRON_FAN] = {
        .range = 2, .flags = 0x46, .formula = 1, ._unknown_03 = 0xff, .power =  9, .evade = 20, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_GOKUU_ROD] = {
        .range = 2, .flags = 0x46, .formula = 1, ._unknown_03 = 0xff, .power = 10, .evade = 20, .element = 0x00,
        .proc_id = 25,
    },
    [ITEM_ID_IVORY_ROD] = {
        .range = 2, .flags = 0x46, .formula = 1, ._unknown_03 = 0xff, .power = 11, .evade = 20, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_OCTAGON_ROD] = {
        .range = 2, .flags = 0x46, .formula = 1, ._unknown_03 = 0xff, .power = 12, .evade = 20, .element = 0x00,
        .proc_id = 26,
    },
    [ITEM_ID_WHALE_WHISKER] = {
        .range = 2, .flags = 0x46, .formula = 1, ._unknown_03 = 0xff, .power = 16, .evade = 20, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_C_BAG] = {
        .range = 1, .flags = 0x80, .formula = 1, ._unknown_03 = 0xff, .power = 10, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_FS_BAG] = {
        .range = 1, .flags = 0x80, .formula = 1, ._unknown_03 = 0xff, .power = 20, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_P_BAG] = {
        .range = 1, .flags = 0x80, .formula = 1, ._unknown_03 = 0xff, .power = 12, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_H_BAG] = {
        .range = 1, .flags = 0x80, .formula = 1, ._unknown_03 = 0xff, .power = 14, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_PERSIA] = {
        .range = 2, .flags = 0x40, .formula = 1, ._unknown_03 = 0xff, .power =  8, .evade = 50, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_CASHMERE] = {
        .range = 2, .flags = 0x40, .formula = 1, ._unknown_03 = 0xff, .power = 10, .evade = 50, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_RYOZAN_SILK] = {
        .range = 2, .flags = 0x40, .formula = 1, ._unknown_03 = 0xff, .power = 15, .evade = 50, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_SHURIKEN] = {
        .range = 0, .flags = 0x22, .formula = 1, ._unknown_03 = 0xff, .power =  4, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_MAGIC_SHURIKEN] = {
        .range = 0, .flags = 0x22, .formula = 1, ._unknown_03 = 0xff, .power =  7, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_YAGYU_DARKNESS] = {
        .range = 0, .flags = 0x22, .formula = 1, ._unknown_03 = 0xff, .power = 10, .evade =  0, .element = 0x00,
        .proc_id =  0,
    },
    [ITEM_ID_FIRE_BALL] = {
        .range = 0, .flags = 0x22, .formula = 1, ._unknown_03 = 0xff, .power =  8, .evade =  0, .element = 0x80,
        .proc_id =  0,
    },
    [ITEM_ID_WATER_BALL] = {
        .range = 0, .flags = 0x22, .formula = 1, ._unknown_03 = 0xff, .power =  8, .evade =  0, .element = 0x04,
        .proc_id =  0,
    },
    [ITEM_ID_LIGHTNING_BALL] = {
        .range = 0, .flags = 0x22, .formula = 1, ._unknown_03 = 0xff, .power =  8, .evade =  0, .element = 0x40,
        .proc_id =  0,
    },
};
/* clang-format on */

/* clang-format off */
item_evade_t g_item_shield_data[ITEM_ID_HEADGEAR_FIRST - ITEM_ID_SHIELD_FIRST] = {
    [ITEM_ID_ESCUTCHEON - ITEM_ID_SHIELD_FIRST]      = { .physical_evade = 10, .magic_evade =  3 },
    [ITEM_ID_BUCKLER - ITEM_ID_SHIELD_FIRST]         = { .physical_evade = 13, .magic_evade =  3 },
    [ITEM_ID_BRONZE_SHIELD - ITEM_ID_SHIELD_FIRST]   = { .physical_evade = 16, .magic_evade =  0 },
    [ITEM_ID_ROUND_SHIELD - ITEM_ID_SHIELD_FIRST]    = { .physical_evade = 19, .magic_evade =  0 },
    [ITEM_ID_MYTHRIL_SHIELD - ITEM_ID_SHIELD_FIRST]  = { .physical_evade = 22, .magic_evade =  5 },
    [ITEM_ID_GOLD_SHIELD - ITEM_ID_SHIELD_FIRST]     = { .physical_evade = 25, .magic_evade =  0 },
    [ITEM_ID_ICE_SHIELD - ITEM_ID_SHIELD_FIRST]      = { .physical_evade = 28, .magic_evade =  0 },
    [ITEM_ID_FLAME_SHIELD - ITEM_ID_SHIELD_FIRST]    = { .physical_evade = 31, .magic_evade =  0 },
    [ITEM_ID_AEGIS_SHIELD - ITEM_ID_SHIELD_FIRST]    = { .physical_evade = 10, .magic_evade = 50 },
    [ITEM_ID_DIAMOND_SHIELD - ITEM_ID_SHIELD_FIRST]  = { .physical_evade = 34, .magic_evade = 15 },
    [ITEM_ID_PLATINA_SHIELD - ITEM_ID_SHIELD_FIRST]  = { .physical_evade = 37, .magic_evade = 10 },
    [ITEM_ID_CRYSTAL_SHIELD - ITEM_ID_SHIELD_FIRST]  = { .physical_evade = 40, .magic_evade = 15 },
    [ITEM_ID_GENJI_SHIELD - ITEM_ID_SHIELD_FIRST]    = { .physical_evade = 43, .magic_evade =  0 },
    [ITEM_ID_KAISER_PLATE - ITEM_ID_SHIELD_FIRST]    = { .physical_evade = 46, .magic_evade = 20 },
    [ITEM_ID_VENETIAN_SHIELD - ITEM_ID_SHIELD_FIRST] = { .physical_evade = 50, .magic_evade = 25 },
    [ITEM_ID_ESCUTCHEON_RARE - ITEM_ID_SHIELD_FIRST] = { .physical_evade = 75, .magic_evade = 50 },
};
/* clang-format on */

/* clang-format off */
armor_data_t g_item_helm_armor_secondary_data[ITEM_ID_ACCESSORY_FIRST - ITEM_ID_HEADGEAR_FIRST] = {
    [ITEM_ID_LEATHER_HELMET - ITEM_ID_HEADGEAR_FIRST] = { .hp_bonus =  10, .mp_bonus =  0 },
    [ITEM_ID_BRONZE_HELMET - ITEM_ID_HEADGEAR_FIRST]  = { .hp_bonus =  20, .mp_bonus =  0 },
    [ITEM_ID_IRON_HELMET - ITEM_ID_HEADGEAR_FIRST]    = { .hp_bonus =  30, .mp_bonus =  0 },
    [ITEM_ID_BARBUTA - ITEM_ID_HEADGEAR_FIRST]        = { .hp_bonus =  40, .mp_bonus =  0 },
    [ITEM_ID_MYTHRIL_HELMET - ITEM_ID_HEADGEAR_FIRST] = { .hp_bonus =  50, .mp_bonus =  0 },
    [ITEM_ID_GOLD_HELMET - ITEM_ID_HEADGEAR_FIRST]    = { .hp_bonus =  60, .mp_bonus =  0 },
    [ITEM_ID_CROSS_HELMET - ITEM_ID_HEADGEAR_FIRST]   = { .hp_bonus =  70, .mp_bonus =  0 },
    [ITEM_ID_DIAMOND_HELMET - ITEM_ID_HEADGEAR_FIRST] = { .hp_bonus =  80, .mp_bonus =  0 },
    [ITEM_ID_PLATINA_HELMET - ITEM_ID_HEADGEAR_FIRST] = { .hp_bonus =  90, .mp_bonus =  0 },
    [ITEM_ID_CIRCLET - ITEM_ID_HEADGEAR_FIRST]        = { .hp_bonus = 100, .mp_bonus =  0 },
    [ITEM_ID_CRYSTAL_HELMET - ITEM_ID_HEADGEAR_FIRST] = { .hp_bonus = 120, .mp_bonus =  0 },
    [ITEM_ID_GENJI_HELMET - ITEM_ID_HEADGEAR_FIRST]   = { .hp_bonus = 130, .mp_bonus =  0 },
    [ITEM_ID_GRAND_HELMET - ITEM_ID_HEADGEAR_FIRST]   = { .hp_bonus = 150, .mp_bonus =  0 },
    [ITEM_ID_LEATHER_HAT - ITEM_ID_HEADGEAR_FIRST]    = { .hp_bonus =   8, .mp_bonus =  0 },
    [ITEM_ID_FEATHER_HAT - ITEM_ID_HEADGEAR_FIRST]    = { .hp_bonus =  16, .mp_bonus =  5 },
    [ITEM_ID_RED_HOOD - ITEM_ID_HEADGEAR_FIRST]       = { .hp_bonus =  24, .mp_bonus =  8 },
    [ITEM_ID_HEADGEAR - ITEM_ID_HEADGEAR_FIRST]       = { .hp_bonus =  32, .mp_bonus =  0 },
    [ITEM_ID_TRIANGLE_HAT - ITEM_ID_HEADGEAR_FIRST]   = { .hp_bonus =  40, .mp_bonus = 12 },
    [ITEM_ID_GREEN_BERET - ITEM_ID_HEADGEAR_FIRST]    = { .hp_bonus =  48, .mp_bonus =  0 },
    [ITEM_ID_TWIST_HEADBAND - ITEM_ID_HEADGEAR_FIRST] = { .hp_bonus =  56, .mp_bonus =  0 },
    [ITEM_ID_HOLY_MITER - ITEM_ID_HEADGEAR_FIRST]     = { .hp_bonus =  64, .mp_bonus = 20 },
    [ITEM_ID_BLACK_HOOD - ITEM_ID_HEADGEAR_FIRST]     = { .hp_bonus =  72, .mp_bonus =  0 },
    [ITEM_ID_GOLDEN_HAIRPIN - ITEM_ID_HEADGEAR_FIRST] = { .hp_bonus =  80, .mp_bonus = 50 },
    [ITEM_ID_FLASH_HAT - ITEM_ID_HEADGEAR_FIRST]      = { .hp_bonus =  88, .mp_bonus = 15 },
    [ITEM_ID_THIEF_HAT - ITEM_ID_HEADGEAR_FIRST]      = { .hp_bonus = 100, .mp_bonus =  0 },
    [ITEM_ID_CACHUSHA - ITEM_ID_HEADGEAR_FIRST]       = { .hp_bonus =  20, .mp_bonus =  0 },
    [ITEM_ID_BARETTE - ITEM_ID_HEADGEAR_FIRST]        = { .hp_bonus =  20, .mp_bonus =  0 },
    [ITEM_ID_RIBBON - ITEM_ID_HEADGEAR_FIRST]         = { .hp_bonus =  10, .mp_bonus =  0 },
    [ITEM_ID_LEATHER_ARMOR - ITEM_ID_HEADGEAR_FIRST]  = { .hp_bonus =  10, .mp_bonus =  0 },
    [ITEM_ID_LINEN_CUIRASS - ITEM_ID_HEADGEAR_FIRST]  = { .hp_bonus =  20, .mp_bonus =  0 },
    [ITEM_ID_BRONZE_ARMOR - ITEM_ID_HEADGEAR_FIRST]   = { .hp_bonus =  30, .mp_bonus =  0 },
    [ITEM_ID_CHAIN_MAIL - ITEM_ID_HEADGEAR_FIRST]     = { .hp_bonus =  40, .mp_bonus =  0 },
    [ITEM_ID_MYTHRIL_ARMOR - ITEM_ID_HEADGEAR_FIRST]  = { .hp_bonus =  50, .mp_bonus =  0 },
    [ITEM_ID_PLATE_MAIL - ITEM_ID_HEADGEAR_FIRST]     = { .hp_bonus =  60, .mp_bonus =  0 },
    [ITEM_ID_GOLD_ARMOR - ITEM_ID_HEADGEAR_FIRST]     = { .hp_bonus =  70, .mp_bonus =  0 },
    [ITEM_ID_DIAMOND_ARMOR - ITEM_ID_HEADGEAR_FIRST]  = { .hp_bonus =  80, .mp_bonus =  0 },
    [ITEM_ID_PLATINA_ARMOR - ITEM_ID_HEADGEAR_FIRST]  = { .hp_bonus =  90, .mp_bonus =  0 },
    [ITEM_ID_CARABINI_MAIL - ITEM_ID_HEADGEAR_FIRST]  = { .hp_bonus = 100, .mp_bonus =  0 },
    [ITEM_ID_CRYSTAL_MAIL - ITEM_ID_HEADGEAR_FIRST]   = { .hp_bonus = 110, .mp_bonus =  0 },
    [ITEM_ID_GENJI_ARMOR - ITEM_ID_HEADGEAR_FIRST]    = { .hp_bonus = 150, .mp_bonus =  0 },
    [ITEM_ID_REFLECT_MAIL - ITEM_ID_HEADGEAR_FIRST]   = { .hp_bonus = 130, .mp_bonus =  0 },
    [ITEM_ID_MAXIMILLIAN - ITEM_ID_HEADGEAR_FIRST]    = { .hp_bonus = 200, .mp_bonus =  0 },
    [ITEM_ID_CLOTHES - ITEM_ID_HEADGEAR_FIRST]        = { .hp_bonus =   5, .mp_bonus =  0 },
    [ITEM_ID_LEATHER_OUTFIT - ITEM_ID_HEADGEAR_FIRST] = { .hp_bonus =  10, .mp_bonus =  0 },
    [ITEM_ID_LEATHER_VEST - ITEM_ID_HEADGEAR_FIRST]   = { .hp_bonus =  18, .mp_bonus =  0 },
    [ITEM_ID_CHAIN_VEST - ITEM_ID_HEADGEAR_FIRST]     = { .hp_bonus =  24, .mp_bonus =  0 },
    [ITEM_ID_MYTHRIL_VEST - ITEM_ID_HEADGEAR_FIRST]   = { .hp_bonus =  30, .mp_bonus =  0 },
    [ITEM_ID_ADAMAN_VEST - ITEM_ID_HEADGEAR_FIRST]    = { .hp_bonus =  36, .mp_bonus =  0 },
    [ITEM_ID_WIZARD_OUTFIT - ITEM_ID_HEADGEAR_FIRST]  = { .hp_bonus =  42, .mp_bonus = 15 },
    [ITEM_ID_BRIGANDINE - ITEM_ID_HEADGEAR_FIRST]     = { .hp_bonus =  50, .mp_bonus =  0 },
    [ITEM_ID_JUDO_OUTFIT - ITEM_ID_HEADGEAR_FIRST]    = { .hp_bonus =  60, .mp_bonus =  0 },
    [ITEM_ID_POWER_SLEEVE - ITEM_ID_HEADGEAR_FIRST]   = { .hp_bonus =  70, .mp_bonus =  0 },
    [ITEM_ID_EARTH_CLOTHES - ITEM_ID_HEADGEAR_FIRST]  = { .hp_bonus =  85, .mp_bonus = 10 },
    [ITEM_ID_SECRET_CLOTHES - ITEM_ID_HEADGEAR_FIRST] = { .hp_bonus =  20, .mp_bonus =  0 },
    [ITEM_ID_BLACK_COSTUME - ITEM_ID_HEADGEAR_FIRST]  = { .hp_bonus = 100, .mp_bonus =  0 },
    [ITEM_ID_RUBBER_COSTUME - ITEM_ID_HEADGEAR_FIRST] = { .hp_bonus = 150, .mp_bonus = 30 },
    [ITEM_ID_LINEN_ROBE - ITEM_ID_HEADGEAR_FIRST]     = { .hp_bonus =  10, .mp_bonus = 10 },
    [ITEM_ID_SILK_ROBE - ITEM_ID_HEADGEAR_FIRST]      = { .hp_bonus =  20, .mp_bonus = 16 },
    [ITEM_ID_WIZARD_ROBE - ITEM_ID_HEADGEAR_FIRST]    = { .hp_bonus =  30, .mp_bonus = 22 },
    [ITEM_ID_CHAMELEON_ROBE - ITEM_ID_HEADGEAR_FIRST] = { .hp_bonus =  40, .mp_bonus = 28 },
    [ITEM_ID_WHITE_ROBE - ITEM_ID_HEADGEAR_FIRST]     = { .hp_bonus =  50, .mp_bonus = 34 },
    [ITEM_ID_BLACK_ROBE - ITEM_ID_HEADGEAR_FIRST]     = { .hp_bonus =  60, .mp_bonus = 30 },
    [ITEM_ID_LIGHT_ROBE - ITEM_ID_HEADGEAR_FIRST]     = { .hp_bonus =  75, .mp_bonus = 50 },
    [ITEM_ID_ROBE_OF_LORDS - ITEM_ID_HEADGEAR_FIRST]  = { .hp_bonus = 100, .mp_bonus = 80 },
};
/* clang-format on */

/* clang-format off */
item_evade_t g_item_accessory_data[ITEM_ID_CONSUMABLE_FIRST - ITEM_ID_ACCESSORY_FIRST] = {
    [ITEM_ID_SMALL_MANTLE - ITEM_ID_ACCESSORY_FIRST]   = { .physical_evade = 10, .magic_evade = 10 },
    [ITEM_ID_LEATHER_MANTLE - ITEM_ID_ACCESSORY_FIRST] = { .physical_evade = 15, .magic_evade = 15 },
    [ITEM_ID_WIZARD_MANTLE - ITEM_ID_ACCESSORY_FIRST]  = { .physical_evade = 18, .magic_evade = 18 },
    [ITEM_ID_ELF_MANTLE - ITEM_ID_ACCESSORY_FIRST]     = { .physical_evade = 25, .magic_evade = 25 },
    [ITEM_ID_DRACULA_MANTLE - ITEM_ID_ACCESSORY_FIRST] = { .physical_evade = 28, .magic_evade = 28 },
    [ITEM_ID_FEATHER_MANTLE - ITEM_ID_ACCESSORY_FIRST] = { .physical_evade = 40, .magic_evade = 30 },
    [ITEM_ID_VANISH_MANTLE - ITEM_ID_ACCESSORY_FIRST]  = { .physical_evade = 35, .magic_evade =  0 },
};
/* clang-format on */

/* clang-format off */
item_secondary_data_t g_item_secondary_data[ITEM_ID_END - ITEM_ID_CONSUMABLE_FIRST] = {
    [ITEM_ID_POTION - ITEM_ID_CONSUMABLE_FIRST]       = { .formula = 72, .z =  3, .status_infliction_id = 0 },
    [ITEM_ID_HI_POTION - ITEM_ID_CONSUMABLE_FIRST]    = { .formula = 72, .z =  7, .status_infliction_id = 0 },
    [ITEM_ID_X_POTION - ITEM_ID_CONSUMABLE_FIRST]     = { .formula = 72, .z = 15, .status_infliction_id = 0 },
    [ITEM_ID_ETHER - ITEM_ID_CONSUMABLE_FIRST]        = { .formula = 73, .z =  2, .status_infliction_id = 0 },
    [ITEM_ID_HI_ETHER - ITEM_ID_CONSUMABLE_FIRST]     = { .formula = 73, .z =  5, .status_infliction_id = 0 },
    [ITEM_ID_ELIXIR - ITEM_ID_CONSUMABLE_FIRST]       = { .formula = 74, .z =  0, .status_infliction_id = 0 },
    [ITEM_ID_ANTIDOTE - ITEM_ID_CONSUMABLE_FIRST]     = { .formula = 56, .z =  0, .status_infliction_id = 1 },
    [ITEM_ID_EYE_DROP - ITEM_ID_CONSUMABLE_FIRST]     = { .formula = 56, .z =  0, .status_infliction_id = 2 },
    [ITEM_ID_ECHO_GRASS - ITEM_ID_CONSUMABLE_FIRST]   = { .formula = 56, .z =  0, .status_infliction_id = 3 },
    [ITEM_ID_MAIDENS_KISS - ITEM_ID_CONSUMABLE_FIRST] = { .formula = 56, .z =  0, .status_infliction_id = 4 },
    [ITEM_ID_SOFT - ITEM_ID_CONSUMABLE_FIRST]         = { .formula = 56, .z =  0, .status_infliction_id = 5 },
    [ITEM_ID_HOLY_WATER - ITEM_ID_CONSUMABLE_FIRST]   = { .formula = 56, .z =  0, .status_infliction_id = 6 },
    [ITEM_ID_REMEDY - ITEM_ID_CONSUMABLE_FIRST]       = { .formula = 56, .z =  0, .status_infliction_id = 7 },
    [ITEM_ID_PHOENIX_DOWN - ITEM_ID_CONSUMABLE_FIRST] = { .formula = 75, .z = 20, .status_infliction_id = 8 },
};
/* clang-format on */

/* clang-format off */
status_infliction_data_t g_status_infliction_data[128] = {
    [1]   = { .type = 0x10, .statuses = { 0x00, 0x00, 0x00, 0x80, 0x00 } },
    [2]   = { .type = 0x10, .statuses = { 0x00, 0x20, 0x00, 0x00, 0x00 } },
    [3]   = { .type = 0x10, .statuses = { 0x00, 0x08, 0x00, 0x00, 0x00 } },
    [4]   = { .type = 0x10, .statuses = { 0x00, 0x00, 0x02, 0x00, 0x00 } },
    [5]   = { .type = 0x10, .statuses = { 0x00, 0x80, 0x00, 0x00, 0x00 } },
    [6]   = { .type = 0x10, .statuses = { 0x10, 0x04, 0x00, 0x00, 0x00 } },
    [7]   = { .type = 0x10, .statuses = { 0x00, 0xb8, 0x82, 0x80, 0x10 } },
    [8]   = { .type = 0x10, .statuses = { 0x20, 0x00, 0x00, 0x00, 0x00 } },
    [9]   = { .type = 0x80, .statuses = { 0x00, 0x20, 0x00, 0x00, 0x00 } },
    [10]  = { .type = 0x80, .statuses = { 0x00, 0x08, 0x00, 0x00, 0x00 } },
    [11]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x01 } },
    [12]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x10 } },
    [13]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x04 } },
    [14]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x08 } },
    [15]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x10 } },
    [16]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x02, 0x00, 0x00 } },
    [17]  = { .type = 0x80, .statuses = { 0x00, 0x80, 0x00, 0x00, 0x00 } },
    [18]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x04, 0x00 } },
    [19]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x80, 0x00 } },
    [20]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x80 } },
    [21]  = { .type = 0x80, .statuses = { 0x00, 0x20, 0x00, 0x00, 0x00 } },
    [22]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x80, 0x00 } },
    [23]  = { .type = 0x80, .statuses = { 0x00, 0x10, 0x00, 0x00, 0x00 } },
    [24]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x20 } },
    [25]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x40 } },
    [26]  = { .type = 0x10, .statuses = { 0x00, 0x28, 0x82, 0x86, 0x0c } },
    [27]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x10 } },
    [28]  = { .type = 0x10, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x01 } },
    [32]  = { .type = 0x10, .statuses = { 0x20, 0x00, 0x00, 0x00, 0x00 } },
    [33]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x20, 0x00, 0x00 } },
    [34]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x40, 0x00 } },
    [35]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x20, 0x00 } },
    [36]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x10, 0x00 } },
    [37]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x30, 0x00 } },
    [38]  = { .type = 0x10, .statuses = { 0x00, 0xb8, 0x0a, 0x80, 0x1c } },
    [39]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x80, 0x00 } },
    [40]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x02, 0x00, 0x00 } },
    [41]  = { .type = 0x80, .statuses = { 0x20, 0x00, 0x00, 0x00, 0x00 } },
    [42]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x08, 0x00 } },
    [43]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x04, 0x00 } },
    [44]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x02, 0x00 } },
    [45]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x08 } },
    [46]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x40, 0x00, 0x00 } },
    [47]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x02 } },
    [48]  = { .type = 0x80, .statuses = { 0x00, 0x20, 0x00, 0x00, 0x00 } },
    [49]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x80 } },
    [50]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x40 } },
    [51]  = { .type = 0x80, .statuses = { 0x10, 0x00, 0x00, 0x00, 0x00 } },
    [52]  = { .type = 0x80, .statuses = { 0x00, 0x08, 0x00, 0x00, 0x00 } },
    [53]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x08, 0x00, 0x00 } },
    [54]  = { .type = 0x80, .statuses = { 0x00, 0x10, 0x00, 0x00, 0x00 } },
    [55]  = { .type = 0x10, .statuses = { 0x00, 0x00, 0x70, 0x78, 0x82 } },
    [56]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x04 } },
    [57]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x10 } },
    [58]  = { .type = 0x80, .statuses = { 0x00, 0x80, 0x00, 0x00, 0x00 } },
    [59]  = { .type = 0x40, .statuses = { 0x00, 0x00, 0x20, 0x78, 0x00 } },
    [60]  = { .type = 0x40, .statuses = { 0x00, 0x38, 0x02, 0x86, 0x10 } },
    [61]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x01 } },
    [62]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x20 } },
    [63]  = { .type = 0x80, .statuses = { 0x00, 0x40, 0x00, 0x00, 0x00 } },
    [64]  = { .type = 0x10, .statuses = { 0x00, 0x80, 0x80, 0x82, 0x00 } },
    [65]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x08 } },
    [66]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x02, 0x00, 0x00 } },
    [67]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x02, 0x00 } },
    [68]  = { .type = 0x80, .statuses = { 0x00, 0x80, 0x00, 0x00, 0x00 } },
    [69]  = { .type = 0x80, .statuses = { 0x00, 0x10, 0x00, 0x00, 0x00 } },
    [70]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x04 } },
    [71]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x10 } },
    [72]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x01 } },
    [73]  = { .type = 0x80, .statuses = { 0x00, 0x20, 0x00, 0x00, 0x00 } },
    [74]  = { .type = 0x80, .statuses = { 0x00, 0x08, 0x00, 0x00, 0x00 } },
    [75]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x04, 0x00 } },
    [76]  = { .type = 0x80, .statuses = { 0x20, 0x00, 0x00, 0x00, 0x00 } },
    [77]  = { .type = 0x40, .statuses = { 0x00, 0x10, 0x00, 0x00, 0x01 } },
    [78]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x48, 0x00 } },
    [79]  = { .type = 0x10, .statuses = { 0x00, 0x28, 0x00, 0x80, 0x00 } },
    [80]  = { .type = 0x10, .statuses = { 0x00, 0x9c, 0x02, 0x82, 0x1c } },
    [81]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x02, 0x0c } },
    [82]  = { .type = 0x40, .statuses = { 0x00, 0x38, 0x02, 0x84, 0x10 } },
    [83]  = { .type = 0x80, .statuses = { 0x00, 0x80, 0x00, 0x00, 0x00 } },
    [84]  = { .type = 0x40, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x11 } },
    [85]  = { .type = 0x80, .statuses = { 0x00, 0x04, 0x00, 0x00, 0x00 } },
    [86]  = { .type = 0x20, .statuses = { 0x00, 0x20, 0x00, 0x00, 0x00 } },
    [87]  = { .type = 0x20, .statuses = { 0x00, 0x00, 0x00, 0x80, 0x00 } },
    [88]  = { .type = 0x20, .statuses = { 0x00, 0x00, 0x80, 0x00, 0x00 } },
    [89]  = { .type = 0x20, .statuses = { 0x10, 0x00, 0x00, 0x00, 0x00 } },
    [90]  = { .type = 0x20, .statuses = { 0x20, 0x00, 0x00, 0x00, 0x00 } },
    [91]  = { .type = 0x20, .statuses = { 0x00, 0x80, 0x00, 0x00, 0x00 } },
    [92]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x20, 0x78, 0x00 } },
    [93]  = { .type = 0x80, .statuses = { 0x00, 0x80, 0x00, 0x00, 0x00 } },
    [94]  = { .type = 0x10, .statuses = { 0x00, 0x38, 0x8a, 0x82, 0x1c } },
    [95]  = { .type = 0x40, .statuses = { 0x20, 0x80, 0x00, 0x02, 0x00 } },
    [96]  = { .type = 0x80, .statuses = { 0x40, 0x00, 0x00, 0x00, 0x00 } },
    [97]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x02, 0x00, 0x00 } },
    [98]  = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x04, 0x00 } },
    [99]  = { .type = 0x80, .statuses = { 0x00, 0x08, 0x00, 0x00, 0x00 } },
    [100] = { .type = 0x10, .statuses = { 0x00, 0xa8, 0x00, 0x82, 0x0c } },
    [101] = { .type = 0x80, .statuses = { 0x00, 0x00, 0x80, 0x00, 0x00 } },
    [102] = { .type = 0x40, .statuses = { 0x00, 0x80, 0x00, 0x02, 0x00 } },
    [103] = { .type = 0x40, .statuses = { 0x00, 0x10, 0x08, 0x00, 0x00 } },
    [104] = { .type = 0x40, .statuses = { 0x00, 0x10, 0x00, 0x00, 0x10 } },
    [105] = { .type = 0x20, .statuses = { 0x00, 0xb8, 0x82, 0x80, 0x10 } },
    [106] = { .type = 0x20, .statuses = { 0x00, 0xb8, 0x0a, 0x84, 0x10 } },
    [107] = { .type = 0x20, .statuses = { 0x00, 0x04, 0x00, 0x00, 0x00 } },
    [108] = { .type = 0x80, .statuses = { 0x10, 0x00, 0x00, 0x00, 0x00 } },
    [109] = { .type = 0x80, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x10 } },
    [110] = { .type = 0x80, .statuses = { 0x00, 0x00, 0x80, 0x00, 0x00 } },
    [111] = { .type = 0x40, .statuses = { 0x00, 0xa8, 0x00, 0x00, 0x0c } },
    [112] = { .type = 0x80, .statuses = { 0x00, 0x80, 0x00, 0x00, 0x00 } },
    [113] = { .type = 0x20, .statuses = { 0x20, 0x00, 0x00, 0x00, 0x10 } },
    [114] = { .type = 0x80, .statuses = { 0x00, 0x80, 0x00, 0x00, 0x00 } },
    [115] = { .type = 0x80, .statuses = { 0x00, 0x00, 0x02, 0x00, 0x00 } },
    [116] = { .type = 0x80, .statuses = { 0x00, 0x00, 0x02, 0x80, 0x00 } },
    [117] = { .type = 0x20, .statuses = { 0x00, 0x00, 0x00, 0x02, 0x00 } },
    [118] = { .type = 0x20, .statuses = { 0x00, 0x00, 0x00, 0x00, 0x01 } },
    [119] = { .type = 0x20, .statuses = { 0x20, 0x00, 0x00, 0x00, 0x00 } },
    [120] = { .type = 0x20, .statuses = { 0x00, 0x08, 0x00, 0x00, 0x00 } },
    [121] = { .type = 0x20, .statuses = { 0x00, 0x10, 0x00, 0x00, 0x00 } },
};
/* clang-format on */

/* clang-format off */
item_attribute_t g_item_attributes[80] = {
    [1] = {
        .attributes = { 0x00, 0x02, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [2] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x20, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [3] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x08, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x02, 0x00, 0x00, 0x00, 0x02 },
    },
    [4] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x10, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [5] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x40, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [6] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x40 },
    },
    [7] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x80 },
    },
    [8] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x20 },
    },
    [9] = {
        .attributes = { 0x00, 0x02, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [10] = {
        .attributes = { 0x00, 0x01, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [11] = {
        .attributes = { 0x02, 0x01, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [12] = {
        .attributes = { 0x00, 0x01, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [13] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x40, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [14] = {
        .attributes = { 0x00, 0x00, 0x01 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [15] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x20, 0x00, 0x80, 0x40, 0x00 },
    },
    [16] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x80, 0x00, 0x20, 0x04, 0x00 },
    },
    [17] = {
        .attributes = { 0x00, 0x01, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [18] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0xe0 },
    },
    [19] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0xe0, 0x00, 0x00 },
    },
    [20] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x20, 0x00, 0x00, 0x10 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [21] = {
        .attributes = { 0x01, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [22] = {
        .attributes = { 0x00, 0x01, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [23] = {
        .attributes = { 0x00, 0x00, 0x01 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [24] = {
        .attributes = { 0x02, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [25] = {
        .attributes = { 0x00, 0x01, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [26] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x08, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [27] = {
        .attributes = { 0x00, 0x01, 0x01 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [28] = {
        .attributes = { 0x00, 0x00, 0x02 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x0c }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [29] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x02 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [30] = {
        .attributes = { 0x01, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x20, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [31] = {
        .attributes = { 0x02, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [32] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x08, 0x00, 0x00, 0x00, 0x08 },
    },
    [33] = {
        .attributes = { 0x00, 0x00, 0x02 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x10, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [34] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x02, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [35] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
    },
    [36] = {
        .attributes = { 0x00, 0x02, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [37] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x20, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x02, 0x00, 0x00, 0x00, 0x00 },
    },
    [38] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0xe0, 0x00, 0x00 },
    },
    [39] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0xe0 },
    },
    [41] = {
        .attributes = { 0x02, 0x01, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x30, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [42] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 1, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [43] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 1, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [44] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 1, .jump = 1, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [45] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x08 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x40, 0x00, 0x00, 0x00 },
    },
    [46] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x40, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [47] = {
        .attributes = { 0x00, 0x00, 0x01 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [48] = {
        .attributes = { 0x00, 0x01, 0x00 }, .move = 1, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [49] = {
        .attributes = { 0x01, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [50] = {
        .attributes = { 0x02, 0x02, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [51] = {
        .attributes = { 0x00, 0x02, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [52] = {
        .attributes = { 0x03, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [53] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x02 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [54] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x11 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [55] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x08, 0x08, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [56] = {
        .attributes = { 0x01, 0x01, 0x01 }, .move = 0, .jump = 0, .innate = { 0x10, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x40, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [57] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x20, 0x20, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x20, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [58] = {
        .attributes = { 0x01, 0x01, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x04, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [59] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x80, 0x00, 0x02, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [60] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x10, 0x04, 0x02, 0x80, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0xff },
    },
    [61] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x10, 0x00, 0x00, 0x20 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x01, 0x00, 0x00 },
    },
    [62] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x0c }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [63] = {
        .attributes = { 0x00, 0x01, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [64] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x10, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [65] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x20, 0x40, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [66] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x40, 0x00, 0x02 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [67] = {
        .attributes = { 0x00, 0x01, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x08, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x10, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [68] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x30, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [69] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x10, 0x28, 0x02, 0x84, 0x0d }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [70] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x20, 0xd4, 0x08, 0x02, 0x30 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [71] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x30, 0xfc, 0x0a, 0x86, 0x3d }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [72] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x80, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [73] = {
        .attributes = { 0x00, 0x00, 0x00 }, .move = 0, .jump = 0, .innate = { 0x00, 0x00, 0x00, 0x00, 0x80 },
        .immunity = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .starting = { 0x00, 0x00, 0x00, 0x00, 0x00 },
        .elemental_affinity = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
};
/* clang-format on */

/* ability_ids holds the low bytes of 16 action and 6 reaction, support and movement abilities;
 * high_id_bits holds their ninth bits, most significant bit first. */
/* clang-format off */
ability_human_skillset_t g_ability_human_skillset_abilities[SKILLSET_ID_MONSTER_FIRST] = {
    [SKILLSET_ID_BASIC_SKILL] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x92, 0x93, 0x94, 0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_ITEM] = {
        .high_id_bits = { 0xff, 0xfc, 0xf8 },
        .ability_ids = {
            0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x7b, 0x7c, 0x7d, 0x00, 0x00,
            0xb9, 0xda, 0xdb, 0xe0, 0xfd, 0x00,
        },
    },
    [SKILLSET_ID_BATTLE_SKILL] = {
        .high_id_bits = { 0x00, 0x00, 0xf0 },
        .ability_ids = {
            0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f, 0x90, 0x91, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xbf, 0xc6, 0xc7, 0xc8, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_CHARGE] = {
        .high_id_bits = { 0xff, 0x00, 0xf8 },
        .ability_ids = {
            0x96, 0x97, 0x98, 0x99, 0x9a, 0x9b, 0x9c, 0x9d, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xa8, 0xc4, 0xca, 0xd5, 0xe9, 0x00,
        },
    },
    [SKILLSET_ID_PUNCH_ART] = {
        .high_id_bits = { 0x00, 0x00, 0xf8 },
        .ability_ids = {
            0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x6b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xaf, 0xba, 0xc5, 0xd8, 0xed, 0x00,
        },
    },
    [SKILLSET_ID_WHITE_MAGIC] = {
        .high_id_bits = { 0x00, 0x00, 0xc0 },
        .ability_ids = {
            0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x00,
            0xac, 0xd4, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_BLACK_MAGIC] = {
        .high_id_bits = { 0x00, 0x00, 0xc0 },
        .ability_ids = {
            0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f,
            0xb3, 0xd3, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_TIME_MAGIC] = {
        .high_id_bits = { 0x00, 0x00, 0xf8 },
        .ability_ids = {
            0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x29, 0x2a, 0x2b, 0x2c, 0x00, 0x00, 0x00, 0x00,
            0xb1, 0xbd, 0xe2, 0xf2, 0xfa, 0x00,
        },
    },
    [SKILLSET_ID_SUMMON_MAGIC] = {
        .high_id_bits = { 0x00, 0x00, 0xc0 },
        .ability_ids = {
            0x3c, 0x3d, 0x3e, 0x3f, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b,
            0xb0, 0xce, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_STEAL] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x6c, 0x6d, 0x6e, 0x6f, 0x70, 0x71, 0x72, 0x73, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xaa, 0xb7, 0xc2, 0xd7, 0xe7, 0xea,
        },
    },
    [SKILLSET_ID_TALK_SKILL] = {
        .high_id_bits = { 0x00, 0x00, 0xf0 },
        .ability_ids = {
            0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x7b, 0x7c, 0x7d, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xc0, 0xcd, 0xd6, 0xd9, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_YIN_YANG_MAGIC] = {
        .high_id_bits = { 0x00, 0x00, 0xf0 },
        .ability_ids = {
            0x2e, 0x2f, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x00, 0x00,
            0xb6, 0xd2, 0xf4, 0xee, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_ELEMENTAL] = {
        .high_id_bits = { 0x00, 0x00, 0xf0 },
        .ability_ids = {
            0x7e, 0x7f, 0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x00, 0x00, 0x00, 0x00,
            0xb5, 0xd1, 0xf5, 0xf8, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_JUMP] = {
        .high_id_bits = { 0xff, 0xf0, 0xe0 },
        .ability_ids = {
            0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f, 0x90, 0x91, 0x92, 0x93, 0x94, 0x95, 0x00, 0x00, 0x00, 0x00,
            0xab, 0xcb, 0xec, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_DRAW_OUT] = {
        .high_id_bits = { 0x00, 0x00, 0xf8 },
        .ability_ids = {
            0x4c, 0x4d, 0x4e, 0x4f, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb2, 0xc3, 0xc9, 0xdc, 0xf7, 0x00,
        },
    },
    [SKILLSET_ID_THROW] = {
        .high_id_bits = { 0xff, 0xf0, 0xf0 },
        .ability_ids = {
            0x7e, 0x89, 0x7f, 0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x00, 0x00, 0x00, 0x00,
            0xa9, 0xc1, 0xdd, 0xf6, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_MATH_SKILL] = {
        .high_id_bits = { 0xff, 0x00, 0xf8 },
        .ability_ids = {
            0x9e, 0x9f, 0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xbc, 0xbe, 0xd0, 0xef, 0xf0, 0x00,
        },
    },
    [SKILLSET_ID_SING] = {
        .high_id_bits = { 0x00, 0x00, 0xf0 },
        .ability_ids = {
            0x56, 0x57, 0x58, 0x59, 0x5a, 0x5b, 0x5c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xa7, 0xae, 0xe8, 0xfb, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_DANCE] = {
        .high_id_bits = { 0x00, 0x00, 0xf0 },
        .ability_ids = {
            0x5d, 0x5e, 0x5f, 0x60, 0x61, 0x62, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xa6, 0xad, 0xeb, 0xfb, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_GUTS_RAMZA_CHAPTER_1] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x92, 0x93, 0x94, 0x95, 0x96, 0x98, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_GUTS_RAMZA_CHAPTER_2_3] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x92, 0x93, 0x94, 0x95, 0x96, 0x98, 0x97, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_GUTS_RAMZA_CHAPTER_4] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x92, 0x93, 0x94, 0x95, 0x96, 0x98, 0x97, 0x99, 0x9a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_GUTS_DELITA] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x92, 0x93, 0x94, 0x95, 0x98, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_HOLY_SWORD_DELITA] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x9b, 0x9c, 0x9d, 0x9e, 0x9f, 0x98, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_MIGHTY_SWORD_DELITA] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xa0, 0xa1, 0xa2, 0xa3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_BASIC_SKILL_ALGUS] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x92, 0x93, 0x94, 0x95, 0x8a, 0x8b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_DARK_SWORD_GAFGARION_GUEST] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xa5, 0xa4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_HOLY_SWORD_AGRIAS_GUEST] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x9b, 0x9c, 0x9d, 0x9e, 0x9f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_HOLY_SWORD_WIEGRAF_CHAPTER_1] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x9b, 0x9c, 0x9d, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_MAGIC] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0x01, 0x98, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_HOLY_MAGIC_OVELIA] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xd4, 0xa7, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_SNIPE_MUSTADIO_GUEST] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xd5, 0xd6, 0xd7, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_SNIPE_MUSTADIO_JOIN] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xd5, 0xd6, 0xd7, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_DARK_SWORD_GAFGARION_ENEMY] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xa5, 0xa4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_HOLY_SWORD_AGRIAS_JOIN] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x9b, 0x9c, 0x9d, 0x9e, 0x9f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_LIMIT] = {
        .high_id_bits = { 0xff, 0x00, 0xfc },
        .ability_ids = {
            0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_WHITE_AID] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x03, 0x02, 0xf3, 0xf6, 0xec, 0xf0, 0xf5, 0x06, 0x0e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_DRAGON] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_BREATH] = {
        .high_id_bits = { 0xe0, 0x00, 0x00 },
        .ability_ids = {
            0x51, 0x52, 0x53, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_TRUTH_RAFA_GUEST] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xa9, 0xaa, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_UN_TRUTH] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xaf, 0xb0, 0xb1, 0xb2, 0xb3, 0xb4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_STARRY_HEAVEN] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xa8, 0x92, 0x93, 0x94, 0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_HOLY_SWORD_WIEGRAF_CHAPTER_3] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x9b, 0x9c, 0x9d, 0x9e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_HOLY_MAGIC_ALMA] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xd4, 0xa7, 0x98, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_TRUTH_RAFA_JOIN] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xa9, 0xaa, 0xab, 0xac, 0xad, 0xae, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_BATTLE_SKILL_IZLUDE] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f, 0x90, 0x91, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_JUMP_IZLUDE] = {
        .high_id_bits = { 0xc0, 0x00, 0x00 },
        .ability_ids = {
            0x8e, 0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_PUNCH_SKILL] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0x66, 0x67, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_USE_HAND_CELIA] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xb5, 0xb6, 0xb7, 0x9a, 0xc9, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_USE_HAND_LEDE] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xb5, 0xb6, 0xb7, 0x9a, 0xc9, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_THROW_CELIA] = {
        .high_id_bits = { 0xe0, 0x00, 0x00 },
        .ability_ids = {
            0x7f, 0x83, 0x81, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_THROW_LEDE] = {
        .high_id_bits = { 0xc0, 0x00, 0x00 },
        .ability_ids = {
            0x7e, 0x89, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_HOLY_SWORD_WIEGRAF_LIGHTNING_STAB] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x9e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_SWORD_SPIRIT_ELMDOR] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x4c, 0x4d, 0x4e, 0x52, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_MIGHTY_SWORD_ROFEL] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xa0, 0xa1, 0xa2, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_ALL_MAGIC_ROFEL] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0x37, 0x3b, 0x34, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_SWORD_SPIRIT_ELMDOR_CHIRIJIRADEN] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x4c, 0x4d, 0x4e, 0x52, 0x53, 0x55, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_BLOOD_SUCK] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xc8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_MIGHTY_SWORD_VORMAV] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xa0, 0xa1, 0xa2, 0xa3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_ALL_MAGIC_VORMAV] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xda, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_MIGHTY_SWORD_MELIADOUL_ENEMY] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xa0, 0xa1, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_MIGHTY_SWORD_MELIADOUL_JOIN] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xa0, 0xa1, 0xa2, 0xa3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_SNIPE_BALK] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xd5, 0xd6, 0xd7, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_MAGIC_SWORD] = {
        .high_id_bits = { 0x00, 0x02, 0xfc },
        .ability_ids = {
            0xea, 0xeb, 0xec, 0xed, 0xee, 0xef, 0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_SWORD_SKILL_DYCEDARG] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x9b, 0x9c, 0x9d, 0x9e, 0x9f, 0xa0, 0xa1, 0xa2, 0xa3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_ALL_MAGIC_DYCEDARG] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0x12, 0x16, 0x1a, 0xd2, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_ALL_MAGIC_KLETIAN] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x0f, 0x1f, 0x2b, 0xa6, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_PHANTOM] = {
        .high_id_bits = { 0x80, 0x00, 0x00 },
        .ability_ids = {
            0x5b, 0x43, 0x44, 0x45, 0x46, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_ALL_SWORDSKILL] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x9b, 0x9c, 0x9d, 0x9e, 0x9f, 0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_DESTROY_SWORD] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xc4, 0xc5, 0xc6, 0xc7, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xba, 0xb4, 0xd5, 0xdb, 0xe2, 0xe6,
        },
    },
    [SKILLSET_ID_HOLY_MAGIC_ALMA_ULTIMA] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0xd4, 0xa7, 0x9a, 0x98, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xcf, 0xe6,
        },
    },
    [SKILLSET_ID_FEAR_VELIUS] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xbf, 0xbb, 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_WARLOCK_SUMMON] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0x40, 0x49, 0x4a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_FEAR_ZALERA] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xbe, 0xc1, 0xbc, 0xc2, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_JA_MAGIC] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xdd, 0xde, 0xdf, 0xe0, 0xe3, 0xe4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_FEAR_HASHMALUM] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xc5, 0xc1, 0xc3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_DIMENSION_MAGIC] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xd8, 0xd9, 0xda, 0x2c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_FEAR_QUEKLAIN] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xc2, 0xbc, 0xc3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_IMPURE] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xca, 0xcb, 0xcc, 0xcd, 0xce, 0xcf, 0xd0, 0xd1, 0xd2, 0xd3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_FEAR_ADRAMELK] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xbb, 0xbc, 0xbf, 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_ALL_MAGIC_ADRAMELK] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0x0f, 0x13, 0x17, 0x1b, 0x1f, 0x2b, 0x43, 0x44, 0x45, 0x46, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_ULTIMATE_MAGIC] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xe5, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_CHAOS] = {
        .high_id_bits = { 0x80, 0x00, 0x00 },
        .ability_ids = {
            0x5e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_COMPLETE_MAGIC] = {
        .high_id_bits = { 0x40, 0x00, 0x00 },
        .ability_ids = {
            0xe6, 0x5e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_SATURATION] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xe7, 0xe8, 0xe9, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [134] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xa6, 0xa7, 0xa8, 0xb5, 0xb6, 0xb7, 0xb9, 0xba, 0xc8, 0xc9, 0xd4, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [135] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xbb, 0xbc, 0xbd, 0xbe, 0xbf, 0xc0, 0xc1, 0xc2, 0xc3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [136] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xca, 0xcb, 0xcc, 0xcd, 0xce, 0xcf, 0xd0, 0xd1, 0xd2, 0xd3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [137] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xd8, 0xd9, 0xda, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [138] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xdd, 0xde, 0xdf, 0xe0, 0xe3, 0xe4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [139] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [140] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xea, 0xeb, 0xec, 0xed, 0xee, 0xef, 0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [141] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_SWORD_SKILL_UNDEAD] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f, 0x90, 0x91, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xe0, 0xe6,
        },
    },
    [SKILLSET_ID_CHARGE_UNDEAD] = {
        .high_id_bits = { 0xfe, 0x00, 0xfc },
        .ability_ids = {
            0x96, 0x97, 0x98, 0x99, 0x9a, 0x9b, 0x9c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xe0, 0xe6,
        },
    },
    [SKILLSET_ID_BLACK_MAGIC_UNDEAD] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x11, 0x12, 0x15, 0x16, 0x19, 0x1a, 0x1c, 0x1d, 0x1e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xe0, 0xe6,
        },
    },
    [SKILLSET_ID_TIME_MAGIC_UNDEAD] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x29, 0x2a, 0x2b, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xe0, 0xe6,
        },
    },
    [SKILLSET_ID_YIN_YANG_MAGIC_UNDEAD] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x2e, 0x2f, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xe0, 0xe6,
        },
    },
    [SKILLSET_ID_SUMMON_MAGIC_UNDEAD] = {
        .high_id_bits = { 0x00, 0x00, 0xfc },
        .ability_ids = {
            0x3d, 0x3e, 0x3f, 0x40, 0x42, 0x44, 0x45, 0x46, 0x49, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xb4, 0xcc, 0xde, 0xdf, 0xe0, 0xe6,
        },
    },
    [SKILLSET_ID_ITEM_NO_RSM] = {
        .high_id_bits = { 0xff, 0xfc, 0x00 },
        .ability_ids = {
            0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x7b, 0x7c, 0x7d, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_WHITE_MAGIC_NO_RSM] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_BLACK_MAGIC_NO_RSM] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0x10, 0x11, 0x14, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_YIN_YANG_MAGIC_NO_RSM] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0x2e, 0x2f, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_BLOOD_SUCK_STATUS] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xc8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [168] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0x1d, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_BYBLOS] = {
        .high_id_bits = { 0xc0, 0x00, 0x00 },
        .ability_ids = {
            0x63, 0x64, 0xb9, 0xba, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_WORK] = {
        .high_id_bits = { 0xf0, 0x00, 0x00 },
        .ability_ids = {
            0x5f, 0x60, 0x61, 0x62, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_BIO] = {
        .high_id_bits = { 0x00, 0x00, 0x00 },
        .ability_ids = {
            0xca, 0xcb, 0xcc, 0xcd, 0xce, 0xcf, 0xd0, 0xd1, 0xd2, 0xd3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_DARK_CLOUD] = {
        .high_id_bits = { 0xe0, 0x00, 0x00 },
        .ability_ids = {
            0x59, 0x5a, 0x5b, 0x4b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_DARK_MAGIC] = {
        .high_id_bits = { 0xa0, 0x00, 0x00 },
        .ability_ids = {
            0x5c, 0xa6, 0x4e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
    [SKILLSET_ID_NIGHT_MAGIC] = {
        .high_id_bits = { 0x98, 0x00, 0x00 },
        .ability_ids = {
            0x5d, 0xa6, 0x9a, 0x4c, 0x4d, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        },
    },
};
/* clang-format on */

/* clang-format off */
ability_monster_skillset_t g_ability_monster_skillset_abilities[SKILLSET_ID_END - SKILLSET_ID_MONSTER_FIRST] = {
    [SKILLSET_ID_MONSTER_CHOCOBO - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x09, 0x0d, 0x00, 0x0c },
    },
    [SKILLSET_ID_MONSTER_BLACK_CHOCOBO - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xf0, .ability_ids = { 0x09, 0x0a, 0x0c, 0x0b },
    },
    [SKILLSET_ID_MONSTER_RED_CHOCOBO - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xf0, .ability_ids = { 0x09, 0x0a, 0x0b, 0x0d },
    },
    [SKILLSET_ID_MONSTER_GOBLIN - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x0e, 0x11, 0x00, 0x0f },
    },
    [SKILLSET_ID_MONSTER_BLACK_GOBLIN - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x0e, 0x10, 0x00, 0x0f },
    },
    [SKILLSET_ID_MONSTER_GOBBLEDEGUCK - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xf0, .ability_ids = { 0x0e, 0x11, 0x0f, 0x12 },
    },
    [SKILLSET_ID_MONSTER_BOMB - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x13, 0x15, 0x00, 0x14 },
    },
    [SKILLSET_ID_MONSTER_GRENADE - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xb0, .ability_ids = { 0x13, 0xe1, 0x15, 0x16 },
    },
    [SKILLSET_ID_MONSTER_EXPLOSIVE - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xe0, .ability_ids = { 0x13, 0x15, 0x17, 0xe2 },
    },
    [SKILLSET_ID_MONSTER_RED_PANTHER - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x18, 0x1b, 0x00, 0x19 },
    },
    [SKILLSET_ID_MONSTER_CUAR - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xf0, .ability_ids = { 0x18, 0x19, 0x1b, 0x1a },
    },
    [SKILLSET_ID_MONSTER_VAMPIRE - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xf0, .ability_ids = { 0x18, 0x19, 0x1a, 0x1c },
    },
    [SKILLSET_ID_MONSTER_PISCO_DEMON - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0x90, .ability_ids = { 0x1d, 0x00, 0x00, 0x1e },
    },
    [SKILLSET_ID_MONSTER_SQUIDLARKIN - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xf0, .ability_ids = { 0x1d, 0x1e, 0x1f, 0x20 },
    },
    [SKILLSET_ID_MONSTER_MINDFLARE - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xf0, .ability_ids = { 0x1d, 0x1e, 0x20, 0x21 },
    },
    [SKILLSET_ID_MONSTER_SKELETON - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x22, 0x23, 0x00, 0x24 },
    },
    [SKILLSET_ID_MONSTER_BONE_SNATCH - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x22, 0x24, 0x00, 0x25 },
    },
    [SKILLSET_ID_MONSTER_LIVING_BONE - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x22, 0x25, 0x00, 0x26 },
    },
    [SKILLSET_ID_MONSTER_GHOUL - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x27, 0x29, 0x00, 0x2b },
    },
    [SKILLSET_ID_MONSTER_GUST - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x27, 0x2b, 0x00, 0x2a },
    },
    [SKILLSET_ID_MONSTER_REVNANT - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x27, 0x2a, 0x00, 0x28 },
    },
    [SKILLSET_ID_MONSTER_FLOTIBALL - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0x90, .ability_ids = { 0x2c, 0x00, 0x00, 0x2e },
    },
    [SKILLSET_ID_MONSTER_AHRIMAN - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xf0, .ability_ids = { 0x2c, 0x2d, 0x2e, 0x30 },
    },
    [SKILLSET_ID_MONSTER_PLAGUE - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xf0, .ability_ids = { 0x2c, 0x2d, 0x30, 0x2f },
    },
    [SKILLSET_ID_MONSTER_JURAVIS - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0x90, .ability_ids = { 0x31, 0x00, 0x00, 0x34 },
    },
    [SKILLSET_ID_MONSTER_STEEL_HAWK - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x31, 0x33, 0x00, 0x32 },
    },
    [SKILLSET_ID_MONSTER_COCATORIS - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xf0, .ability_ids = { 0x31, 0x32, 0x34, 0x35 },
    },
    [SKILLSET_ID_MONSTER_URIBO - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0x90, .ability_ids = { 0x36, 0x00, 0x00, 0x38 },
    },
    [SKILLSET_ID_MONSTER_PORKY - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x36, 0x39, 0x00, 0x37 },
    },
    [SKILLSET_ID_MONSTER_WILDBOW - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x36, 0x37, 0x00, 0x3a },
    },
    [SKILLSET_ID_MONSTER_WOODMAN - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0x90, .ability_ids = { 0x3b, 0x00, 0x00, 0x3c },
    },
    [SKILLSET_ID_MONSTER_TRENT - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x3b, 0x3e, 0x00, 0x3d },
    },
    [SKILLSET_ID_MONSTER_TAIJU - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xf0, .ability_ids = { 0x3b, 0x3c, 0x3d, 0x3f },
    },
    [SKILLSET_ID_MONSTER_BULL_DEMON - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0x90, .ability_ids = { 0x40, 0x00, 0x00, 0x43 },
    },
    [SKILLSET_ID_MONSTER_MINITAURUS - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x40, 0x41, 0x00, 0x44 },
    },
    [SKILLSET_ID_MONSTER_SACRED - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xf0, .ability_ids = { 0x40, 0x42, 0x43, 0x44 },
    },
    [SKILLSET_ID_MONSTER_MORBOL - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x45, 0x46, 0x00, 0x48 },
    },
    [SKILLSET_ID_MONSTER_OCHU - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x45, 0x47, 0x00, 0x46 },
    },
    [SKILLSET_ID_MONSTER_GREAT_MORBOL - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x45, 0x48, 0x00, 0x49 },
    },
    [SKILLSET_ID_MONSTER_BEHEMOTH - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x4a, 0x4b, 0x00, 0x4e },
    },
    [SKILLSET_ID_MONSTER_KING_BEHEMOTH - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x4a, 0x4b, 0x00, 0x4c },
    },
    [SKILLSET_ID_MONSTER_DARK_BEHEMOTH - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x4a, 0x4b, 0x00, 0x4d },
    },
    [SKILLSET_ID_MONSTER_DRAGON - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0x90, .ability_ids = { 0x4f, 0x00, 0x00, 0x50 },
    },
    [SKILLSET_ID_MONSTER_BLUE_DRAGON - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x4f, 0x51, 0x00, 0x53 },
    },
    [SKILLSET_ID_MONSTER_RED_DRAGON - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x4f, 0x53, 0x00, 0x52 },
    },
    [SKILLSET_ID_MONSTER_HYUDRA - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0x90, .ability_ids = { 0x54, 0x00, 0x00, 0x55 },
    },
    [SKILLSET_ID_MONSTER_HYDRA - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xd0, .ability_ids = { 0x54, 0x57, 0x00, 0x56 },
    },
    [SKILLSET_ID_MONSTER_TIAMAT - SKILLSET_ID_MONSTER_FIRST] = {
        .high_id_bits = 0xf0, .ability_ids = { 0x55, 0x56, 0x57, 0x58 },
    },
};
/* clang-format on */

/* ACTION_MENU_TYPE_DEFAULT for every skillset not listed. */
/* clang-format off */
u8 g_command_menu_types_by_skillset[SKILLSET_ID_END] = {
    [0]                                            = ACTION_MENU_TYPE_UNKNOWN_0F,
    [SKILLSET_ID_ATTACK]                           = ACTION_MENU_TYPE_ATTACK,
    [SKILLSET_ID_DEFEND]                           = ACTION_MENU_TYPE_DEFEND,
    [SKILLSET_ID_EQUIP_CHANGE]                     = ACTION_MENU_TYPE_CHANGE_EQUIPMENT,
    [SKILLSET_ID_BLANK_04]                         = ACTION_MENU_TYPE_UNKNOWN_0D,
    [SKILLSET_ID_ITEM]                             = ACTION_MENU_TYPE_ITEM_INVENTORY,
    [SKILLSET_ID_CHARGE]                           = ACTION_MENU_TYPE_CHARGE,
    [SKILLSET_ID_ELEMENTAL]                        = ACTION_MENU_TYPE_ELEMENTS,
    [SKILLSET_ID_JUMP]                             = ACTION_MENU_TYPE_JUMP,
    [SKILLSET_ID_DRAW_OUT]                         = ACTION_MENU_TYPE_KATANA_INVENTORY,
    [SKILLSET_ID_THROW]                            = ACTION_MENU_TYPE_WEAPON_INVENTORY,
    [SKILLSET_ID_MATH_SKILL]                       = ACTION_MENU_TYPE_MATH_SKILL,
    [SKILLSET_ID_JUMP_IZLUDE]                      = ACTION_MENU_TYPE_JUMP,
    [SKILLSET_ID_THROW_CELIA]                      = ACTION_MENU_TYPE_WEAPON_INVENTORY,
    [SKILLSET_ID_THROW_LEDE]                       = ACTION_MENU_TYPE_WEAPON_INVENTORY,
    [SKILLSET_ID_SWORD_SPIRIT_ELMDOR]              = ACTION_MENU_TYPE_KATANA_INVENTORY,
    [SKILLSET_ID_SWORD_SPIRIT_ELMDOR_CHIRIJIRADEN] = ACTION_MENU_TYPE_KATANA_INVENTORY,
    [SKILLSET_ID_CHARGE_UNDEAD]                    = ACTION_MENU_TYPE_CHARGE,
    [SKILLSET_ID_MONSTER_CHOCOBO]                  = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_BLACK_CHOCOBO]            = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_RED_CHOCOBO]              = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_GOBLIN]                   = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_BLACK_GOBLIN]             = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_GOBBLEDEGUCK]             = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_BOMB]                     = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_GRENADE]                  = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_EXPLOSIVE]                = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_RED_PANTHER]              = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_CUAR]                     = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_VAMPIRE]                  = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_PISCO_DEMON]              = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_SQUIDLARKIN]              = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_MINDFLARE]                = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_SKELETON]                 = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_BONE_SNATCH]              = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_LIVING_BONE]              = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_GHOUL]                    = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_GUST]                     = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_REVNANT]                  = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_FLOTIBALL]                = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_AHRIMAN]                  = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_PLAGUE]                   = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_JURAVIS]                  = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_STEEL_HAWK]               = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_COCATORIS]                = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_URIBO]                    = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_PORKY]                    = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_WILDBOW]                  = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_WOODMAN]                  = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_TRENT]                    = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_TAIJU]                    = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_BULL_DEMON]               = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_MINITAURUS]               = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_SACRED]                   = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_MORBOL]                   = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_OCHU]                     = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_GREAT_MORBOL]             = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_BEHEMOTH]                 = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_KING_BEHEMOTH]            = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_DARK_BEHEMOTH]            = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_DRAGON]                   = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_BLUE_DRAGON]              = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_RED_DRAGON]               = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_HYUDRA]                   = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_HYDRA]                    = ACTION_MENU_TYPE_MONSTER,
    [SKILLSET_ID_MONSTER_TIAMAT]                   = ACTION_MENU_TYPE_MONSTER,
};
/* clang-format on */

/* No code in any program reads these 80 bytes; the first 32 are zero. */
/* clang-format off */
static u8 s_unknown_80065d94[80] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x80, 0x00, 0x04, 0x40, 0x00, 0x40, 0x20, 0x10, 0x10, 0x10, 0x00, 0x00, 0x09, 0x00, 0x00,
    0x04, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x80, 0x01, 0x80, 0x21, 0x01, 0x40, 0x82, 0x00,
    0x20, 0x02, 0x01, 0x08, 0x02, 0x01, 0x02, 0x02, 0x01, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};
/* clang-format on */

/* The leading pair is _unused_00. */
/* clang-format off */
status_effect_data_t g_status_effect_data[STATUS_COUNT] = {
    [STATUS_ID_UNNAMED_00] = {
        { 0x00, 0x00 }, .order =  1, .ct =  0, .flags_1 = 0x00, .flags_2 = 0x00,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x00, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_CRYSTAL] = {
        { 0x00, 0x00 }, .order = 39, .ct =  0, .flags_1 = 0xc7, .flags_2 = 0xab,
        .cancels = { 0xbf, 0xff, 0xff, 0xff, 0xff }, .cant_stack = { 0x44, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_DEAD] = {
        { 0x00, 0x00 }, .order = 37, .ct =  0, .flags_1 = 0x01, .flags_2 = 0xab,
        .cancels = { 0x0f, 0x14, 0x59, 0xff, 0xff }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_UNDEAD] = {
        { 0x00, 0x00 }, .order = 22, .ct =  0, .flags_1 = 0x00, .flags_2 = 0x0b,
        .cancels = { 0x00, 0x00, 0x20, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x20, 0x00, 0x00 },
    },
    [STATUS_ID_CHARGING] = {
        { 0x00, 0x00 }, .order =  8, .ct =  0, .flags_1 = 0x00, .flags_2 = 0x00,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_JUMP] = {
        { 0x00, 0x00 }, .order =  7, .ct =  0, .flags_1 = 0x00, .flags_2 = 0xa8,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x80, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_DEFENDING] = {
        { 0x00, 0x00 }, .order =  6, .ct =  0, .flags_1 = 0x20, .flags_2 = 0x00,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_PERFORMING] = {
        { 0x00, 0x00 }, .order =  5, .ct =  0, .flags_1 = 0x20, .flags_2 = 0x00,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_PETRIFY] = {
        { 0x00, 0x00 }, .order = 36, .ct =  0, .flags_1 = 0x81, .flags_2 = 0xab,
        .cancels = { 0x0f, 0x00, 0x58, 0x02, 0x13 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_INVITE] = {
        { 0x00, 0x00 }, .order = 21, .ct =  0, .flags_1 = 0x03, .flags_2 = 0x0b,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_DARKNESS] = {
        { 0x00, 0x00 }, .order = 25, .ct =  0, .flags_1 = 0x00, .flags_2 = 0x04,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_CONFUSION] = {
        { 0x00, 0x00 }, .order = 31, .ct =  0, .flags_1 = 0x08, .flags_2 = 0x95,
        .cancels = { 0x0f, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_SILENCE] = {
        { 0x00, 0x00 }, .order = 33, .ct =  0, .flags_1 = 0x00, .flags_2 = 0x04,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_BLOOD_SUCK] = {
        { 0x00, 0x00 }, .order = 30, .ct =  0, .flags_1 = 0x01, .flags_2 = 0x83,
        .cancels = { 0x0f, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_TREASURE] = {
        { 0x00, 0x00 }, .order = 38, .ct =  0, .flags_1 = 0xc7, .flags_2 = 0xab,
        .cancels = { 0xff, 0xfe, 0xff, 0xff, 0xff }, .cant_stack = { 0x44, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_OIL] = {
        { 0x00, 0x00 }, .order = 23, .ct =  0, .flags_1 = 0x00, .flags_2 = 0x00,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_FLOAT] = {
        { 0x00, 0x00 }, .order = 15, .ct =  0, .flags_1 = 0x00, .flags_2 = 0x00,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_RERAISE] = {
        { 0x00, 0x00 }, .order = 14, .ct =  0, .flags_1 = 0x00, .flags_2 = 0x00,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x74, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_TRANSPARENT] = {
        { 0x00, 0x00 }, .order = 13, .ct =  0, .flags_1 = 0x08, .flags_2 = 0x04,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_BERSERK] = {
        { 0x00, 0x00 }, .order = 24, .ct =  0, .flags_1 = 0x00, .flags_2 = 0x94,
        .cancels = { 0x0f, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_CHICKEN] = {
        { 0x00, 0x00 }, .order =  4, .ct =  0, .flags_1 = 0x00, .flags_2 = 0x87,
        .cancels = { 0x0f, 0x00, 0x40, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_FROG] = {
        { 0x00, 0x00 }, .order = 32, .ct =  0, .flags_1 = 0x00, .flags_2 = 0x87,
        .cancels = { 0x07, 0x00, 0x40, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_CRITICAL] = {
        { 0x00, 0x00 }, .order =  3, .ct =  0, .flags_1 = 0x00, .flags_2 = 0x08,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x44, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_POISON] = {
        { 0x00, 0x00 }, .order = 26, .ct = 36, .flags_1 = 0x10, .flags_2 = 0x10,
        .cancels = { 0x00, 0x00, 0x00, 0x40, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_REGEN] = {
        { 0x00, 0x00 }, .order = 12, .ct = 36, .flags_1 = 0x10, .flags_2 = 0x00,
        .cancels = { 0x00, 0x00, 0x00, 0x80, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_PROTECT] = {
        { 0x00, 0x00 }, .order = 19, .ct = 32, .flags_1 = 0x00, .flags_2 = 0x00,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_SHELL] = {
        { 0x00, 0x00 }, .order = 18, .ct = 32, .flags_1 = 0x00, .flags_2 = 0x00,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_HASTE] = {
        { 0x00, 0x00 }, .order = 17, .ct = 32, .flags_1 = 0x00, .flags_2 = 0x00,
        .cancels = { 0x00, 0x00, 0x00, 0x04, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_SLOW] = {
        { 0x00, 0x00 }, .order = 27, .ct = 24, .flags_1 = 0x00, .flags_2 = 0x00,
        .cancels = { 0x00, 0x00, 0x00, 0x08, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_STOP] = {
        { 0x00, 0x00 }, .order = 34, .ct = 20, .flags_1 = 0x80, .flags_2 = 0x94,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_WALL] = {
        { 0x00, 0x00 }, .order =  2, .ct = 24, .flags_1 = 0x00, .flags_2 = 0x20,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_FAITH] = {
        { 0x00, 0x00 }, .order = 11, .ct = 32, .flags_1 = 0x00, .flags_2 = 0x00,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x40 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_INNOCENT] = {
        { 0x00, 0x00 }, .order = 10, .ct = 32, .flags_1 = 0x00, .flags_2 = 0x00,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x80 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_CHARM] = {
        { 0x00, 0x00 }, .order = 20, .ct = 32, .flags_1 = 0x08, .flags_2 = 0x07,
        .cancels = { 0x0f, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_SLEEP] = {
        { 0x00, 0x00 }, .order = 35, .ct = 60, .flags_1 = 0x88, .flags_2 = 0x95,
        .cancels = { 0x0f, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_DONT_MOVE] = {
        { 0x00, 0x00 }, .order = 28, .ct = 24, .flags_1 = 0x00, .flags_2 = 0x14,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_DONT_ACT] = {
        { 0x00, 0x00 }, .order = 29, .ct = 24, .flags_1 = 0x00, .flags_2 = 0x95,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_REFLECT] = {
        { 0x00, 0x00 }, .order = 16, .ct = 32, .flags_1 = 0x00, .flags_2 = 0x00,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x00 },
    },
    [STATUS_ID_DEATH_SENTENCE] = {
        { 0x00, 0x00 }, .order =  9, .ct =  3, .flags_1 = 0x00, .flags_2 = 0x13,
        .cancels = { 0x00, 0x00, 0x00, 0x00, 0x00 }, .cant_stack = { 0x64, 0x00, 0x00, 0x00, 0x01 },
    },
};
/* clang-format on */

/* clang-format off */
item_poach_t g_item_poach_table[JOB_ID_MONSTER_COUNT] = {
    [JOB_ID_CHOCOBO - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_PHOENIX_DOWN,   .rare_item = ITEM_ID_HI_POTION,
    },
    [JOB_ID_BLACK_CHOCOBO - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_EYE_DROP,       .rare_item = ITEM_ID_X_POTION,
    },
    [JOB_ID_RED_CHOCOBO - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_REMEDY,         .rare_item = ITEM_ID_BARETTE,
    },
    [JOB_ID_GOBLIN - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_POTION,         .rare_item = ITEM_ID_HI_POTION,
    },
    [JOB_ID_BLACK_GOBLIN - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_HI_POTION,      .rare_item = ITEM_ID_ANTIDOTE,
    },
    [JOB_ID_GOBBLEDEGUCK - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_MAGE_MASHER,    .rare_item = ITEM_ID_ANCIENT_SWORD,
    },
    [JOB_ID_BOMB - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_FIRE_BALL,      .rare_item = ITEM_ID_FLAME_ROD,
    },
    [JOB_ID_GRENADE - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_WATER_BALL,     .rare_item = ITEM_ID_FLAME_WHIP,
    },
    [JOB_ID_EXPLOSIVE - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_LIGHTNING_BALL, .rare_item = ITEM_ID_FLAME_SHIELD,
    },
    [JOB_ID_RED_PANTHER - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_ANTIDOTE,       .rare_item = ITEM_ID_BATTLE_BOOTS,
    },
    [JOB_ID_CUAR - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_SOFT,           .rare_item = ITEM_ID_GERMINAS_BOOTS,
    },
    [JOB_ID_VAMPIRE - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_HOLY_WATER,     .rare_item = ITEM_ID_C_BAG,
    },
    [JOB_ID_PISCO_DEMON - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_ECHO_GRASS,     .rare_item = ITEM_ID_HI_POTION,
    },
    [JOB_ID_SQUIDLARKIN - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_SMALL_MANTLE,   .rare_item = ITEM_ID_SLEEP_SWORD,
    },
    [JOB_ID_MINDFLARE - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_HI_ETHER,       .rare_item = ITEM_ID_DRACULA_MANTLE,
    },
    [JOB_ID_SKELETON - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_HOLY_WATER,     .rare_item = ITEM_ID_ETHER,
    },
    [JOB_ID_BONE_SNATCH - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_HI_POTION,      .rare_item = ITEM_ID_PARTISAN,
    },
    [JOB_ID_LIVING_BONE - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_WIZARD_MANTLE,  .rare_item = ITEM_ID_ELF_MANTLE,
    },
    [JOB_ID_GHOUL - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_ETHER,          .rare_item = ITEM_ID_NINJA_KNIFE,
    },
    [JOB_ID_GUST - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_HI_POTION,      .rare_item = ITEM_ID_MAIN_GAUCHE,
    },
    [JOB_ID_REVNANT - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_HI_ETHER,       .rare_item = ITEM_ID_MYTHRIL_GUN,
    },
    [JOB_ID_FLOTIBALL - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_SHURIKEN,       .rare_item = ITEM_ID_PLATINA_DAGGER,
    },
    [JOB_ID_AHRIMAN - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_MAGIC_SHURIKEN, .rare_item = ITEM_ID_AIR_KNIFE,
    },
    [JOB_ID_PLAGUE - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_YAGYU_DARKNESS, .rare_item = ITEM_ID_ZORLIN_SHAPE,
    },
    [JOB_ID_JURAVIS - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_POTION,         .rare_item = ITEM_ID_RUBBER_SHOES,
    },
    [JOB_ID_STEEL_HAWK - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_PHOENIX_DOWN,   .rare_item = ITEM_ID_HUNTING_BOW,
    },
    [JOB_ID_COCATORIS - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_SOFT,           .rare_item = ITEM_ID_FEATHER_MANTLE,
    },
    [JOB_ID_URIBO - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_MAIDENS_KISS,   .rare_item = ITEM_ID_CACHUSHA,
    },
    [JOB_ID_PORKY - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_CHANTAGE,       .rare_item = ITEM_ID_NAGRAROCK,
    },
    [JOB_ID_WILDBOW - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_RIBBON,         .rare_item = ITEM_ID_FS_BAG,
    },
    [JOB_ID_WOODMAN - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_EYE_DROP,       .rare_item = ITEM_ID_HEALING_STAFF,
    },
    [JOB_ID_TRENT - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_GOLD_STAFF,     .rare_item = ITEM_ID_FAIRY_HARP,
    },
    [JOB_ID_TAIJU - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_DEFENSE_RING,   .rare_item = ITEM_ID_DEFENDER,
    },
    [JOB_ID_BULL_DEMON - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_BATTLE_AXE,     .rare_item = ITEM_ID_GIANT_AXE,
    },
    [JOB_ID_MINITAURUS - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_CORAL_SWORD,    .rare_item = ITEM_ID_SLASHER,
    },
    [JOB_ID_SACRED - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_HOLY_LANCE,     .rare_item = ITEM_ID_IVORY_ROD,
    },
    [JOB_ID_MORBOL - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_PLATINA_DAGGER, .rare_item = ITEM_ID_ICE_SHIELD,
    },
    [JOB_ID_OCHU - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_N_KAI_ARMLET,   .rare_item = ITEM_ID_CHAMELEON_ROBE,
    },
    [JOB_ID_GREAT_MORBOL - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_ELIXIR,         .rare_item = ITEM_ID_MADLEMGEN,
    },
    [JOB_ID_BEHEMOTH - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_DEFENSE_ARMLET, .rare_item = ITEM_ID_P_BAG,
    },
    [JOB_ID_KING_BEHEMOTH - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_CHERCHE,        .rare_item = ITEM_ID_ULTIMUS_BOW,
    },
    [JOB_ID_DARK_BEHEMOTH - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_WIZARD_ROD,     .rare_item = ITEM_ID_STONE_GUN,
    },
    [JOB_ID_DRAGON - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_JADE_ARMLET,    .rare_item = ITEM_ID_H_BAG,
    },
    [JOB_ID_BLUE_DRAGON - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_CASHMERE,       .rare_item = ITEM_ID_DRAGON_ROD,
    },
    [JOB_ID_RED_DRAGON - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_SALTY_RAGE,     .rare_item = ITEM_ID_DRAGON_WHISKER,
    },
    [JOB_ID_HYUDRA - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_BLOOD_SWORD,    .rare_item = ITEM_ID_SCORPION_TAIL,
    },
    [JOB_ID_HYDRA - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_SETIEMSON,      .rare_item = ITEM_ID_RUBBER_COSTUME,
    },
    [JOB_ID_TIAMAT - JOB_ID_MONSTER_FIRST] = {
        .common_item = ITEM_ID_RYOZAN_SILK,    .rare_item = ITEM_ID_WHALE_WHISKER,
    },
};
/* clang-format on */

/* Job levels each generic job after Squire requires, two jobs per byte. */
/* clang-format off */
u8 g_job_unlock_requirements[UNIT_CAREER_JOB_COUNT - 1][UNIT_JOB_LEVEL_BYTE_COUNT] = {
    [JOB_ID_CHEMIST - JOB_ID_CHEMIST]    = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [JOB_ID_KNIGHT - JOB_ID_CHEMIST]     = { 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [JOB_ID_ARCHER - JOB_ID_CHEMIST]     = { 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [JOB_ID_MONK - JOB_ID_CHEMIST]       = { 0x20, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [JOB_ID_PRIEST - JOB_ID_CHEMIST]     = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [JOB_ID_WIZARD - JOB_ID_CHEMIST]     = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [JOB_ID_TIME_MAGE - JOB_ID_CHEMIST]  = { 0x02, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [JOB_ID_SUMMONER - JOB_ID_CHEMIST]   = { 0x02, 0x00, 0x00, 0x22, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [JOB_ID_THIEF - JOB_ID_CHEMIST]      = { 0x20, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [JOB_ID_MEDIATOR - JOB_ID_CHEMIST]   = { 0x02, 0x00, 0x02, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00 },
    [JOB_ID_ORACLE - JOB_ID_CHEMIST]     = { 0x02, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [JOB_ID_GEOMANCER - JOB_ID_CHEMIST]  = { 0x20, 0x20, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [JOB_ID_LANCER - JOB_ID_CHEMIST]     = { 0x20, 0x02, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [JOB_ID_SAMURAI - JOB_ID_CHEMIST]    = { 0x20, 0x32, 0x40, 0x00, 0x03, 0x00, 0x02, 0x00, 0x00, 0x00 },
    [JOB_ID_NINJA - JOB_ID_CHEMIST]      = { 0x20, 0x23, 0x30, 0x00, 0x04, 0x00, 0x20, 0x00, 0x00, 0x00 },
    [JOB_ID_CALCULATOR - JOB_ID_CHEMIST] = { 0x02, 0x00, 0x04, 0x43, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00 },
    [JOB_ID_BARD - JOB_ID_CHEMIST]       = { 0x02, 0x00, 0x02, 0x22, 0x40, 0x42, 0x00, 0x00, 0x00, 0x00 },
    [JOB_ID_DANCER - JOB_ID_CHEMIST]     = { 0x20, 0x22, 0x30, 0x00, 0x03, 0x00, 0x44, 0x00, 0x00, 0x00 },
    [JOB_ID_MIME - JOB_ID_CHEMIST]       = { 0x88, 0x22, 0x32, 0x22, 0x43, 0x42, 0x44, 0x00, 0x00, 0x00 },
};
/* clang-format on */

/* Readers index by level - 1; gcc folds the - 1 into the address, two bytes before the table. */
/* clang-format off */
u16 g_job_jp_requirements_by_level[UNIT_JOB_LEVEL_MAX] = {
     100,  200,  350,  550,  800, 1150, 1550, 2100,
};
/* clang-format on */

job_data_t* g_job_data_pointer = g_job_data;

/* clang-format off */
u8 g_ability_calculator_primes[CALCULATOR_PRIME_COUNT] = {
      2,   3,   5,   7,  11,  13,  17,  19,  23,  29,  31,  37,  41,  43,  47,  53,  59,  61,
     67,  71,  73,  79,  83,  89,  97, 101, 103, 107, 109, 113, 127, 131, 137, 139, 149, 151,
    157, 163, 167, 173, 179, 181, 191, 193, 197, 199, 211, 223, 227, 229, 233, 239, 241, 251,
};
/* clang-format on */

/* Indexed by month - 1, which also folds to an address two bytes early. */
/* clang-format off */
u16 g_calendar_month_start_day_offsets[12] = {
      0,  31,  59,  90, 120, 151, 181, 212, 243, 273, 304, 334,
};
/* clang-format on */

/* clang-format off */
u16 g_zodiac_day_limits[ZODIAC_SIGN_ORDINARY_COUNT] = {
     20,  50,  80, 110, 141, 173, 204, 235, 266, 297, 327, 357,
};
/* clang-format on */

/* Defined here, before the skillset scratch list, so the data keeps its retail order. */
static u32 s_names_use_world_text = 0;

/* Scratch list filled by skillset_build_ability_list. */
static u16 s_skillset_abilities[SKILLSET_ABILITY_LIST_COUNT] = { 0 };

/* Return the ability id in one slot of a skillset, or 0 for a slot or skillset
 * out of range.
 *
 * A human skillset (below SKILLSET_ID_MONSTER_FIRST) has 22 slots, a monster
 * skillset 4. Each record stores the low byte of every id; bit 8 of slot n comes
 * from the high_id_bits bytes, most significant bit first. */
s32 skillset_get_ability_id(s32 skillset_id, s32 ability_index) {
    if (skillset_id < SKILLSET_ID_MONSTER_FIRST) {
        ability_human_skillset_t* table_base;
        ability_human_skillset_t* skillset;
        s32 flag_byte_index;
        s32 high_id_bit;

        if (ability_index >= HUMAN_SKILLSET_ABILITY_COUNT) {
            return 0;
        }
        table_base = g_ability_human_skillset_abilities;
        skillset = table_base + skillset_id;
        flag_byte_index = ability_index / 8;
        high_id_bit = skillset->high_id_bits[flag_byte_index];
        high_id_bit <<= ability_index - flag_byte_index * 8 + 1;
        high_id_bit &= 0x100;
        return skillset->ability_ids[ability_index] | high_id_bit;
    }

    if (skillset_id < SKILLSET_ID_END) {
        ability_monster_skillset_t* table_base;
        ability_monster_skillset_t* skillset;
        s32 flag_byte_index;
        s32 high_id_bit;

        if (ability_index >= MONSTER_SKILLSET_ABILITY_COUNT) {
            return 0;
        }
        table_base = g_ability_monster_skillset_abilities - SKILLSET_ID_MONSTER_FIRST;
        skillset = table_base + skillset_id;
        flag_byte_index = ability_index / 8;
        high_id_bit = (&skillset->high_id_bits)[flag_byte_index];
        high_id_bit <<= ability_index - flag_byte_index * 8 + 1;
        high_id_bit &= 0x100;
        return skillset->ability_ids[ability_index] | high_id_bit;
    }

    return 0;
}

/* Fill g_skillset_abilities with the skillset's 24 ability ids and return
 * it. An id whose class (skillset_ability_filter_e) is not selected in filters
 * is written as 0. Skillset ids from 0x100 up read skillset 0. */
u16* skillset_build_ability_list(s32 skillset_id, s32 filters) {
    s32 output_count;
    s32 ability_index;
    u16 ability_id;
    s32 keep;

    if (skillset_id >= 0x100) {
        skillset_id = 0;
    }
    output_count = 0;
    for (ability_index = 0; ability_index < SKILLSET_ABILITY_LIST_COUNT; ability_index++) {
        ability_id = skillset_get_ability_id(skillset_id, ability_index);
        if (ability_id < ABILITY_ID_REACTION_FIRST) {
            keep = filters & SKILLSET_ABILITY_FILTER_ACTION;
        } else if (ability_id < ABILITY_ID_SUPPORT_FIRST) {
            keep = filters & SKILLSET_ABILITY_FILTER_REACTION;
        } else if (ability_id <= ABILITY_ID_MOVEMENT_FIRST) {
            /* One past ABILITY_ID_MOVEMENT_FIRST in the original. */
            keep = filters & SKILLSET_ABILITY_FILTER_SUPPORT;
        } else {
            keep = filters & SKILLSET_ABILITY_FILTER_MOVEMENT;
        }
        if (keep == 0) {
            ability_id = 0;
        }
        s_skillset_abilities[output_count++] = ability_id;
    }

    for (; output_count < SKILLSET_ABILITY_LIST_COUNT; output_count++) {
        s_skillset_abilities[output_count] = 0;
    }
    return s_skillset_abilities;
}

/* Classify an ability id and return pointers to its two table records.
 *
 * *out_ability_data always receives the common 8-byte record. *out_secondary_data
 * receives the record of the id's range: the range/effect record of an ordinary
 * ability, the item id of an Item ability, the item type of a Throw ability, the
 * Jump or Charge record, or the one-byte record shared by Math, reaction, support
 * and movement abilities. The result is the matching ability_type_e. */
ability_type_e ability_get_records(
    s32 ability_id, const ability_data_t** out_ability_data, ability_secondary_pointer_t* out_secondary_data) {
    ability_id &= ABILITY_ID_MASK;
    /* 0x8005ebf0: Ability Data 1, 8 bytes each. */
    *out_ability_data = &g_ability_data[ability_id];
    if (ability_id < ABILITY_ID_ITEM_FIRST) {
        out_secondary_data->range = &g_ability_range_data[ability_id];
        return ABILITY_TYPE_DEFAULT;
    }
    if (ability_id < ABILITY_ID_THROW_FIRST) {
        out_secondary_data->item_id = &g_item_ability_item_ids[ability_id - ABILITY_ID_ITEM_FIRST];
        return ABILITY_TYPE_ITEM;
    }
    if (ability_id < ABILITY_ID_JUMP_FIRST) {
        out_secondary_data->throw_item_type = &g_ability_throw_item_types[ability_id - ABILITY_ID_THROW_FIRST];
        return ABILITY_TYPE_THROW;
    }
    if (ability_id < ABILITY_ID_CHARGE_FIRST) {
        out_secondary_data->jump = &g_ability_jump_data[ability_id - ABILITY_ID_JUMP_FIRST];
        return ABILITY_TYPE_JUMP;
    }
    if (ability_id < ABILITY_ID_MATH_FIRST) {
        out_secondary_data->charge = &g_ability_charge_data[ability_id - ABILITY_ID_CHARGE_FIRST];
        return ABILITY_TYPE_CHARGE;
    }
    if (ability_id < ABILITY_ID_REACTION_FIRST) {
        out_secondary_data->math_rsm = &g_ability_math_rsm_data[ability_id - ABILITY_ID_MATH_FIRST];
        return ABILITY_TYPE_MATH;
    }
    if (ability_id < ABILITY_ID_SUPPORT_FIRST) {
        out_secondary_data->math_rsm = &g_ability_math_rsm_data[ability_id - ABILITY_ID_MATH_FIRST];
        return ABILITY_TYPE_REACTION;
    }
    if (ability_id < ABILITY_ID_MOVEMENT_FIRST) {
        out_secondary_data->math_rsm = &g_ability_math_rsm_data[ability_id - ABILITY_ID_MATH_FIRST];
        return ABILITY_TYPE_SUPPORT;
    }
    out_secondary_data->math_rsm = &g_ability_math_rsm_data[ability_id - ABILITY_ID_MATH_FIRST];
    return ABILITY_TYPE_MOVEMENT;
}

/* Return an item's primary data record; the id is masked to its low byte, so it never fails. */
const item_data_t* item_get_data(s32 item_id) {
    return &g_item_primary_data[item_id & ITEM_ID_MASK];
}

/* Return a job's data record, or NULL for ids at or past JOB_ID_COUNT. */
const job_data_t* job_get_data(s32 job_id) {
    if (job_id < JOB_ID_COUNT) {
        return &g_job_data[job_id];
    }
    return 0;
}

/* battle units */

static u8 s_party_highest_level;

/* building units */

/* Rebuild one map unit from its persistent party slot.
 *
 * use_world_text selects the name-text provider used by the shared final
 * setup. Returns -1 when the requested party slot is unavailable. */
s32 battle_unit_init_from_party_slot(battle_unit_t* unit, s32 slot, s32 use_world_text) {
    party_unit_t* party_unit;

    s_names_use_world_text = use_world_text;
    party_unit = party_unit_get(slot);
    if (party_unit == 0) {
        return -1;
    }
    if (party_unit->party_id == PARTY_ID_NONE) {
        return -1;
    }
    calculate_job_levels_from_jp(&party_unit->career.job_points.total, party_unit->career.job_levels);
    job_store_unlocks(party_unit->career.unlocked_jobs,
        job_calculate_unlocks(party_unit->career.job_levels, party_unit->gender_flags));
    reset_battle_state(unit);
    unit->formation_index = slot;
    copy_party_record(unit, party_unit);
    copy_job_data(unit);
    enable_rsm_flags(unit);
    calculate_base_stats(unit, 0);
    add_equippable_types(unit);
    finish_build(unit);
    return 0;
}

/* Build one map unit from an ENTD definition.
 *
 * use_world_text selects the WORLD name provider during the shared final
 * setup. A temporary formation index enables level growth for generated units.
 * UNIT_ENTD_INIT_TRANSFORM is the transformed-monster recalculation path
 * and preserves the existing runtime/ENTD-derived state. */
s32 battle_unit_init_from_encounter(battle_unit_t* unit, const entd_unit_t* entd, u32 use_world_text, s32 kind) {
    s_names_use_world_text = use_world_text;
    if (kind != UNIT_ENTD_INIT_TRANSFORM) {
        reset_battle_state(unit);
        if (set_encounter_data(unit, entd) != 0) {
            return -1;
        }
    }
    /* For a new unit, a load-formation unit and a Ramza without a birth month came whole
     * from the roster in set_encounter_data. */
    if (kind == UNIT_ENTD_INIT_NEW) {
        if (entd->unit_flags & UNIT_FLAG_LOAD_FORMATION) {
            return 0;
        }
        if (entd->sprite_set < CHARACTER_IDENTITY_RAMZA_END) {
            if (entd->birth_month == 0) {
                return 0;
            }
        }
    }
    set_encounter_jobs(unit, entd);
    set_encounter_abilities(unit, entd);
    enable_rsm_flags(unit);
    generate_unit_raw_stats(unit);
    copy_job_growths(unit);
    if (unit->formation_index == UNIT_FORMATION_INDEX_NONE) {
        unit->formation_index = UNIT_FORMATION_INDEX_GENERATED_UNIT;
    }
    calculate_base_stats(unit, 0);
    if (unit->formation_index == UNIT_FORMATION_INDEX_GENERATED_UNIT) {
        unit->formation_index = UNIT_FORMATION_INDEX_NONE;
    }
    add_equippable_types(unit);
    if (kind != UNIT_ENTD_INIT_TRANSFORM) {
        if (unit->formation_index >= PARTY_ROSTER_SLOT_COUNT) {
            set_encounter_equipment(unit, entd);
        }
    }
    finish_build(unit);
    set_ramza_identity(unit);
    return 0;
}

/* The shared last steps of building a unit from a party slot or from ENTD data: apply
 * its equipment stats and attributes, work out Move and Jump, and store its names. */
static void finish_build(battle_unit_t* unit) {
    set_equipment_stats(unit);
    set_equipment_attributes(unit, 1);
    apply_movement_bonuses(unit, 0);
    store_names(unit);
}

/* For a unit with one of Ramza's three identities, copy the name, birthday and
 * zodiac sign from the first roster record that has one of them. */
static void set_ramza_identity(battle_unit_t* unit) {
    s32 slot;
    party_unit_t* party;

    if (unit->character_identity > CHARACTER_IDENTITY_RAMZA_CHAPTER_4) {
        return;
    }
    for (slot = 0; slot < PARTY_ROSTER_SLOT_COUNT; slot++) {
        party = party_unit_get(slot);
        if (party->party_id == PARTY_ID_NONE) {
            continue;
        }
        if (party->sprite_set > CHARACTER_IDENTITY_RAMZA_CHAPTER_4) {
            continue;
        }
        unit->birthday.birthday = party->birthday_day + (party->zodiac << 8);
        unit->birthday.zodiac = party->zodiac >> PARTY_ZODIAC_SHIFT;
        mem_copy_byte_data_source_first(party->name, unit->name, sizeof(unit->name));
        return;
    }
}

/* Initialize the ENTD-controlled portion of a map unit.
 *
 * Formation-loading entries reuse their persistent party unit; other entries
 * derive identity, level, birthday, position, rewards, and AI fields from the
 * encounter definition. The AI-byte copy intentionally uses the global current
 * ENTD pointer, matching the target even if it differs from entd.
 *
 * Level 0 or 0xfe is random in [L - L / 8, L] for the highest party level L,
 * and 100 or more means L + (level - 100); the result is kept within 1..99. A
 * birthday whose month is outside 1..12 or day outside 1..31 becomes a random
 * day of the year. Brave and Faith above 100 are rolled in 45..74, and
 * experience of 100 or more in 0..99. */
static s32 set_encounter_data(battle_unit_t* unit, const entd_unit_t* entd) {
    const job_data_t* ramza_jobs;
    party_unit_t* party_unit;
    s32 party_slot;
    s32 party_index;
    s32 i;
    s32 pre_chapter_4_job;
    s32 level_range;
    s32 year_day;
    /* One temporary: the highest party level, then the birthday month. */
    u32 number;
    s32 level_base;
    s32 zodiac;
    u8 value;
    u8 sprite;
    u8 level;
    /* Pin required: unpinned, day is loaded into $a0 instead of $s0 (it does
     * not cross a call, and reusing `value` keeps its zero-extension). */
    register u8 day __asm__("$16");
    u8 skillset;
    u8 level_bonus;
    u16 birthday;

    unit->sprite_palette = entd->palette;
    unit->team_flags = entd->team_flags;
    unit->initial_team_flags = entd->team_flags;

    /* An ENTD Ramza without a birth month stands for the roster's Ramza: each roster Ramza
     * takes this chapter's identity, and its job too while that is his chapter 1 or 2-3
     * Squire job; a secondary skillset from one of his three Squire jobs becomes this
     * chapter job's skillset. He is then loaded from the roster like a load-formation
     * unit. */
    value = entd->unit_flags;
    if (value & UNIT_FLAG_LOAD_FORMATION) {
        party_slot = init_encounter_party_member(unit, entd);
    } else if (entd->sprite_set < CHARACTER_IDENTITY_RAMZA_END && entd->birth_month == 0) {
        for (party_index = 0, ramza_jobs = &g_job_data[1]; party_index < PARTY_ROSTER_SLOT_COUNT; party_index++) {
            party_unit = party_unit_get(party_index);
            if (party_unit->party_id == PARTY_ID_NONE) {
                continue;
            }
            if (party_unit->sprite_set >= CHARACTER_IDENTITY_RAMZA_END) {
                continue;
            }
            pre_chapter_4_job = party_unit->job_id < JOB_ID_SQUIRE_RAMZA_CHAPTER_4;
            party_unit->sprite_set = entd->sprite_set;
            skillset = party_unit->secondary_skillset;
            if (pre_chapter_4_job) {
                party_unit->job_id = entd->sprite_set;
            }
            if (skillset == ramza_jobs[0].skillset || skillset == ramza_jobs[1].skillset
                || skillset == ramza_jobs[2].skillset) {
                party_unit->secondary_skillset = g_job_data[entd->sprite_set].skillset;
            }
            party_slot = init_encounter_party_member(unit, entd);
            value = UNIT_FLAG_LOAD_FORMATION;
        }
    }

    for (i = 0; i < UNIT_AI_SETUP_BYTE_COUNT; i++) {
        unit->ai.bytes[i] = g_encounter_current_unit->ai.bytes[i];
    }
    if (value & UNIT_FLAG_LOAD_FORMATION) {
        return party_slot;
    }

    unit->unit_flags = value;
    sprite = entd->sprite_set;
    unit->formation_index = UNIT_FORMATION_INDEX_NONE;
    unit->character_identity = sprite;

    value = entd->level;
    if (value == 0 || value == ENTD_VALUE_RANDOM) {
        number = s_party_highest_level;
        level_range = (number >> 3) + 1;
        level_base = number - (number >> 3);
        value = level_base + (level_range * rand()) / 0x8000;
    } else if (value >= 100) {
        level_bonus = s_party_highest_level - 100;
        value += level_bonus;
    }
    level = value;
    if (level == 0) {
        level = 1;
    }
    value = level;
    if (value > UNIT_LEVEL_MAX) {
        value = UNIT_LEVEL_MAX;
    }
    unit->level = value;

    number = entd->birth_month;
    day = entd->birth_day;
    if (number == 0 || number >= 13 || day == 0 || day >= 32) {
        birthday = (365 * rand()) / 0x8000 + 1;
    } else {
        birthday = g_calendar_month_start_day_offsets[number - 1] + day;
    }
    year_day = birthday;
    unit->birthday.birthday = year_day;
    /* Preserve the target's explicit 16-bit normalization before packing the
     * zodiac nibble into the 16-bit birthday value. */
    zodiac = calculate_zodiac_sign(year_day) & 0xFFFF;
    unit->birthday.zodiac = zodiac;
    if (entd->job_id == JOB_ID_SERPENTARIUS) {
        unit->birthday.zodiac = ZODIAC_SIGN_SERPENTARIUS;
    }

    value = entd->brave;
    if (value >= 0x65) {
        value = (30 * rand()) / 0x8000 + 45;
    }
    unit->brave = value;
    unit->original_brave = value;
    value = entd->faith;
    if (value >= 0x65) {
        value = (30 * rand()) / 0x8000 + 45;
    }
    unit->faith = value;
    unit->original_faith = value;
    value = entd->experience;
    if (value >= UNIT_LEVEL_UP_EXPERIENCE) {
        value = (UNIT_LEVEL_UP_EXPERIENCE * rand()) / 0x8000;
    }
    unit->experience = value;
    unit->quote_name_id.value = entd->name_id;
    return 0;
}

/* Load the party unit selected by an ENTD sprite set.
 *
 * Preserve the party unit's kind flags while taking the ENTD persistence
 * controls and team assignment. Returns -1 when no matching party slot exists. */
static s32 init_encounter_party_member(battle_unit_t* unit, const entd_unit_t* entd_unit) {
    s32 slot = find_party_slot_by_sprite_set(entd_unit->sprite_set);

    if (slot != -1) {
        battle_unit_init_from_party_slot(unit, slot, s_names_use_world_text);
        /* Keep the party unit's kind flags and take the two persistence
         * controls from the ENTD definition. */
        unit->unit_flags &= ~(UNIT_FLAG_JOIN_AFTER_EVENT | UNIT_FLAG_SAVE_FORMATION);
        unit->unit_flags |= entd_unit->unit_flags & (UNIT_FLAG_JOIN_AFTER_EVENT | UNIT_FLAG_SAVE_FORMATION);
        unit->team_flags = entd_unit->team_flags;
        unit->initial_team_flags = entd_unit->team_flags;
        return 0;
    }
    return -1;
}

/*
 * Fills an in-battle unit record from its persistent party record. The unit
 * is a player-controlled blue unit; Ramza's identities also get importance 3
 * (the whole UNIT_TEAM_IMPORTANCE_MASK), so losing him decides the battle. A
 * roster member (slot below 16) gets palette 0, while a guest keeps its saved palette.
 */
static void copy_party_record(battle_unit_t* unit, const party_unit_t* party) {
    s32 team = UNIT_TEAM_BLUE | UNIT_TEAM_FLAG_PLAYER_CONTROLLED;
    s32 i;
    s32 value;

    if (party->sprite_set < CHARACTER_IDENTITY_RAMZA_END) {
        team = UNIT_TEAM_BLUE | UNIT_TEAM_FLAG_PLAYER_CONTROLLED | UNIT_TEAM_IMPORTANCE_MASK;
    }
    unit->team_flags = team;
    unit->initial_team_flags = team;
    unit->character_identity = party->sprite_set;
    unit->formation_index = party->party_id;
    unit->job_id = party->job_id;
    value = party->palette;
    if (party->party_id < PARTY_MEMBER_SLOT_COUNT) {
        value = 0;
    }
    unit->sprite_palette = value;
    unit->unit_flags = party->gender_flags;
    value = party->birthday_day + (party->zodiac << 8);
    unit->birthday.birthday = value;
    unit->birthday.zodiac = party->zodiac >> PARTY_ZODIAC_SHIFT;
    unit->secondary_skillset = party->secondary_skillset;
    unit->abilities.reaction = party->reaction_ability.low + (party->reaction_ability.high << 8);
    unit->abilities.support = party->support_ability.low + (party->support_ability.high << 8);
    unit->abilities.movement = party->movement_ability.low + (party->movement_ability.high << 8);
    mem_copy_byte_data_source_first(party->equipment, unit->equipment, UNIT_EQUIPMENT_SLOT_COUNT);
    unit->experience = party->experience;
    unit->level = party->level;
    unit->original_brave = unit->brave = party->brave;
    unit->original_faith = unit->faith = party->faith;
    mem_copy_byte_data_source_first(party->raw_stats, unit->raw_stats, sizeof(unit->raw_stats));
    for (i = 0; i < UNIT_UNLOCKED_JOB_BYTE_COUNT; i++) {
        unit->career.unlocked_jobs[i] = party->career.unlocked_jobs[i];
    }
    mem_copy_byte_data_source_first(
        party->career.learned_abilities, unit->career.learned_abilities, UNIT_LEARNED_ABILITY_BYTE_COUNT);
    mem_copy_byte_data_source_first(party->career.job_levels, unit->career.job_levels, UNIT_JOB_LEVEL_BYTE_COUNT);
    /* Copy the adjacent current/total JP tables as their 80 serialized bytes. */
    mem_copy_byte_data_source_first(
        &party->career.job_points, &unit->career.job_points, sizeof(unit->career.job_points));
    mem_copy_byte_data_source_first(party->name, unit->name, sizeof(unit->name));
    unit->quote_name_id.value = party->name_id.index + (party->name_id.name_class << 8);
    mem_zero(&unit->ai, sizeof(unit->ai));
}

/* Set an ENTD unit's job levels, unlocked jobs, job record and skillsets.
 *
 * A human gets job levels that meet the unlock requirements of its job_unlock
 * career job, that job at job_level, and at least level 1 in every job but the
 * Bard or Dancer its sex cannot take; its unlocked jobs follow from those
 * levels. A monster unlocks nothing. The ENTD primary skillset, unless 0 or
 * SKILLSET_ID_NONE, replaces the job's. A random secondary skillset
 * (ENTD_VALUE_RANDOM) is that of a random unlocked job, or none for a monster
 * or when it matches the primary. With a null entd the unit keeps its job
 * record, loses its secondary skillset and unlocked jobs, and becomes a
 * monster. */
static void set_encounter_jobs(battle_unit_t* unit, const entd_unit_t* entd) {
    s32 i;
    u32 unlocked;
    u32 flags;
    u8 selected;
    u16 skillset;
    u8 levels;

    mem_zero(unit->career.job_levels, UNIT_JOB_LEVEL_BYTE_COUNT);
    unlocked = 0;
    if (!entd) {
        copy_job_data(unit);
        unit->secondary_skillset = 0;
        unit->unit_flags = UNIT_FLAG_MONSTER;
        job_store_unlocks(unit->career.unlocked_jobs, 0);
    } else {
        flags = entd->unit_flags;
        if (!(flags & UNIT_FLAG_MONSTER)) {
            selected = entd->job_unlock;
            if (selected < UNIT_CAREER_JOB_COUNT) {
                levels = entd->job_level & UNIT_JOB_LEVEL_LOW_NIBBLE_MASK;
                if (!(selected & 1))
                    levels <<= 4;
                unit->career.job_levels[selected / UNIT_JOBS_PER_LEVEL_BYTE] = levels;
                for (i = 0; i < UNIT_JOB_LEVEL_BYTE_COUNT; i++) {
                    if (selected)
                        levels = g_job_unlock_requirements[selected - 1][i];
                    else {
                        levels = UNIT_JOB_LEVEL_ONE_LOW_NIBBLE;
                        if (i != 0)
                            levels = UNIT_JOB_LEVEL_ONE_BOTH_NIBBLES;
                    }
                    levels |= unit->career.job_levels[i];
                    if (!(levels & UNIT_JOB_LEVEL_LOW_NIBBLE_MASK))
                        levels |= UNIT_JOB_LEVEL_ONE_LOW_NIBBLE;
                    if (!(levels & UNIT_JOB_LEVEL_HIGH_NIBBLE_MASK))
                        levels |= UNIT_JOB_LEVEL_ONE_HIGH_NIBBLE;
                    unit->career.job_levels[i] = levels;
                }
                if (flags & UNIT_FLAG_FEMALE)
                    unit->career.job_levels[UNIT_JOB_LEVEL_BYTE_INDEX_CALCULATOR_BARD]
                        &= UNIT_JOB_LEVEL_HIGH_NIBBLE_MASK;
                if (flags & UNIT_FLAG_MALE)
                    unit->career.job_levels[UNIT_JOB_LEVEL_BYTE_INDEX_DANCER_MIME] &= UNIT_JOB_LEVEL_LOW_NIBBLE_MASK;
                unlocked = job_calculate_unlocks(unit->career.job_levels, flags);
            }
        }
        job_store_unlocks(unit->career.unlocked_jobs, unlocked);
        unit->job_id = entd->job_id;
        copy_job_data(unit);
        selected = entd->primary_skillset;
        if (selected != SKILLSET_ID_NONE && selected != 0) {
            unit->primary_skillset = selected;
            unit->ability_outcome = 0xff;
        }
        selected = entd->secondary_skillset;
        if (selected == ENTD_VALUE_RANDOM) {
            if (unit->unit_flags & UNIT_FLAG_MONSTER)
                unit->secondary_skillset = 0;
            else {
                /* The job-level temporary holds the random job id here. */
                levels = choose_unlocked_job(unit);
                if (levels)
                    skillset = g_job_data_pointer[levels].skillset;
                else
                    skillset = levels;
                if (skillset == unit->primary_skillset)
                    skillset = 0;
                unit->secondary_skillset = skillset;
            }
        } else
            unit->secondary_skillset = selected;
    }
}

enum { RANDOM_JOB_COUNT = JOB_ID_MIME - JOB_ID_GENERIC_FIRST };

/* Return a random unlocked generic job ID below Mime, or 0 when none are unlocked.
 *
 * The ENTD caller explicitly normalizes the zero-extended job byte. */
static s32 choose_unlocked_job(const battle_unit_t* unit) {
    u8 candidates[RANDOM_JOB_COUNT];
    s32 job_mask = UNIT_UNLOCKED_JOB_SQUIRE;
    s32 candidate_count = 0;
    s32 job_index;
    s32 unlocked_jobs
        = (unit->career.unlocked_jobs[0] << 16) + (unit->career.unlocked_jobs[1] << 8) + unit->career.unlocked_jobs[2];

    for (job_index = 0; job_index < RANDOM_JOB_COUNT; job_index++, job_mask /= 2) {
        if (unlocked_jobs & job_mask) {
            u8 job_id = job_index + JOB_ID_SQUIRE;

            if (job_index == 0) {
                job_id = unit->character_identity;
                if (job_id >= CHARACTER_IDENTITY_SELECTOR_FIRST) {
                    job_id = JOB_ID_SQUIRE;
                }
            }
            candidates[candidate_count] = job_id;
            candidate_count++;
        }
    }

    if (candidate_count != 0) {
        s32 scaled_random = rand() * candidate_count;
        u8 candidate_index = (u32)scaled_random >> 15;

        if (scaled_random < 0) {
            candidate_index = (u32)(scaled_random + 0x7fff) >> 15;
        }
        return candidates[candidate_index];
    }
    return 0;
}

/* Load a battle unit's job-derived fields from its job record: skillsets, innate
 * abilities, equippable types, growths and multipliers, Move, Jump, the innate,
 * immunity and starting status sets, elemental affinities and graphics ids.
 *
 * base_job_skillset is the skillset of the job whose id equals a special
 * character's identity, and 0 for a generic unit. The job's stepping-stone bit
 * moves from the Jump byte to the unit's position byte. An immortal unit that
 * also has a save- or load-formation flag gains the immunity check sets 5 and 6;
 * the tests inside that loop repeat the outer condition. The strengthened
 * elements are cleared. */
static void copy_job_data(battle_unit_t* unit) {
    job_data_t* job;
    s32 i;
    s32 immortal;
    s32 formation_flags;

    if (unit->character_identity < CHARACTER_IDENTITY_GENERIC_FIRST) {
        unit->base_job_skillset = g_job_data_pointer[unit->character_identity].skillset;
    } else {
        unit->base_job_skillset = 0;
    }

    job = g_job_data_pointer + unit->job_id;
    unit->primary_skillset = job->skillset;
    mem_copy_byte_data_source_first(job->innate_abilities, unit->innate_abilities, sizeof(unit->innate_abilities));
    mem_copy_byte_data_source_first(
        job->equipment_categories, unit->equipment_categories, sizeof(unit->equipment_categories));
    mem_copy_byte_data_source_first(job->stat_growths, unit->stat_growths, sizeof(unit->stat_growths));
    unit->move = job->move;
    unit->jump = job->jump & JOB_JUMP_VALUE_MASK;
    if (job->jump & JOB_JUMP_STEPPING_STONE) {
        unit->position.stepping_stone = 1;
    } else {
        unit->position.stepping_stone = 0;
    }
    mem_copy_byte_data_source_first(&job->status_sets, &unit->status_sets, sizeof(job->status_sets));

    immortal = unit->team_flags & UNIT_TEAM_FLAG_IMMORTAL;
    formation_flags = unit->unit_flags & (UNIT_FLAG_SAVE_FORMATION | UNIT_FLAG_LOAD_FORMATION);
    if (immortal != 0 && formation_flags != 0) {
        u8* statuses = unit->status_sets.immunity;
        for (i = 0; i < STATUS_BYTE_COUNT; i++) {
            if (immortal != 0) {
                statuses[i] |= g_status_check_sets[STATUS_CHECK_SET_IMMORTAL_IMMUNITY][i];
            }
            if (formation_flags != 0) {
                statuses[i] |= g_status_check_sets[STATUS_CHECK_SET_FORMATION_IMMUNITY][i];
            }
        }
    }

    mem_copy_byte_data_source_first(job->elemental_affinity, unit->elemental_affinity, sizeof(job->elemental_affinity));
    unit->elemental_affinity[ELEMENTAL_AFFINITY_STRENGTHEN] = 0;
    unit->spritesheet_id = job->spritesheet_id;
    unit->job_portrait_palette = job->job_portrait_palette;
    unit->monster_graphic = job->monster_graphic;
}

/* Rebuilds the unit's active reaction/support/movement bitfields
 * (0x8b..0x95) from its four innate abilities and equipped R/S/M
 * abilities. */
static void enable_rsm_flags(battle_unit_t* unit) {
    s32 i;

    mem_zero(&unit->ability_flags, sizeof(unit->ability_flags));
    for (i = 0; i < 4; i++) {
        set_rsm_flag(unit, unit->innate_abilities[i]);
    }
    set_rsm_flag(unit, unit->abilities.reaction);
    set_rsm_flag(unit, unit->abilities.support);
    set_rsm_flag(unit, unit->abilities.movement);
}

/* Mark an R/S/M ability active and select reaction abilities.
 *
 * IDs 0x1a6..0x1fd map contiguously into the unit's MSB-first active flags.
 * A reaction ID also becomes the unit's currently equipped reaction ability. */
static void set_rsm_flag(battle_unit_t* unit, u32 ability_id) {
    u16 index = ability_id - ABILITY_ID_REACTION_FIRST;
    u16 original_ability_id = ability_id;
    u8* rsm_flags;

    ability_id = index;
    if (index < ABILITY_ID_RANDOM_FIRST - ABILITY_ID_REACTION_FIRST) {
        if (original_ability_id < ABILITY_ID_SUPPORT_FIRST) {
            unit->abilities.reaction = original_ability_id;
        }
        rsm_flags = (u8*)&unit->ability_flags;
        rsm_flags += ability_id >> 3;
        *rsm_flags |= 0x80 >> (ability_id & 7);
    }
}

/* Derive max HP, max MP, Speed, PA and MA from the 24-bit raw stats: raw * job
 * multiplier / 1638400, at least 1; HP and MP at most 999, Speed at most 50,
 * PA and MA at most 99. An egg's HP and MP are ten times that, capped at
 * 0xffff.
 *
 * Mode 0 also fills HP and MP and, for a generated unit, first replays the
 * growth of levels 2 to its level (raw += raw / (growth + level - 1) for
 * each). A mode with bit 0 set leaves Speed, PA and MA as they are. */
static void calculate_base_stats(battle_unit_t* unit, s32 mode) {
    u32 value;
    u32 multiplier;
    s32 hp_mp_divisor = 100;
    s32 hp_mp_max = UNIT_HP_MP_MAX;
    s32 i;
    s32 j;
    u8 level;
    s32 keep_base_attributes = mode & 1;
    s32 divisor;
    s32 is_low;
    job_stat_growth_t* mult;
    unit_raw_stat_t* raw;

    if (unit->unit_flags & UNIT_FLAG_EGG) {
        hp_mp_divisor = 10;
        hp_mp_max = 0xffff;
    }
    mult = unit->stat_growths;
    level = unit->level;
    raw = unit->raw_stats;

    for (i = 0; i < UNIT_RAW_STAT_COUNT; i++) {
        value = raw[i].low + (raw[i].middle << 8) + (raw[i].high << 16);
        if (mode == 0 && unit->formation_index == UNIT_FORMATION_INDEX_GENERATED_UNIT) {
            divisor = mult[i].growth;
            divisor = divisor ? divisor : 1;
            for (j = 2; j <= level; j++) {
                value += value / (divisor + j - 1);
            }
        }
        divisor = 100;
        if (value > 0xffffff) {
            value = 0xffffff;
        }
        raw[i].middle = value >> 8;
        is_low = i < UNIT_RAW_STAT_SPEED;
        raw[i].low = value;
        raw[i].high = value >> 16;
        multiplier = mult[i].multiplier;
        if (is_low) {
            divisor = hp_mp_divisor;
        }
        value = (value * multiplier) / divisor >> 14;
        if (value == 0) {
            value = 1;
        }
        if (is_low) {
            if (value > hp_mp_max) {
                value = hp_mp_max;
            }
        }
        if (i == UNIT_RAW_STAT_SPEED && value > UNIT_SPEED_MAX) {
            value = UNIT_SPEED_MAX;
        }
        if (i >= UNIT_RAW_STAT_PHYSICAL_ATTACK && value > UNIT_ATTACK_STAT_MAX) {
            value = UNIT_ATTACK_STAT_MAX;
        }
        switch (i) {
        case UNIT_RAW_STAT_HP:
            unit->max_hp = value;
            if (mode == 0) {
                unit->hp = value;
            }
            break;
        case UNIT_RAW_STAT_MP:
            unit->max_mp = value;
            if (mode == 0) {
                unit->mp = value;
            }
            break;
        case UNIT_RAW_STAT_SPEED:
            if (keep_base_attributes == 0) {
                unit->base_attributes[UNIT_ATTRIBUTE_SPEED] = value;
            }
            break;
        case UNIT_RAW_STAT_PHYSICAL_ATTACK:
            if (keep_base_attributes == 0) {
                unit->base_attributes[UNIT_ATTRIBUTE_PHYSICAL_ATTACK] = value;
            }
            break;
        case UNIT_RAW_STAT_MAGIC_ATTACK:
            if (keep_base_attributes == 0) {
                unit->base_attributes[UNIT_ATTRIBUTE_MAGIC_ATTACK] = value;
            }
            break;
        }
    }
}

/* Fills a unit's ability data from its ENTD entry: primary skillset, random
 * JP and learned abilities for each generic job (humans only), the job's
 * innate abilities and equipment categories, and the R/S/M abilities.
 *
 * Random JP for a job level: the JP needed to reach it plus rand(0..99), or
 * 100 + rand(0..99) for level 0. */
static void set_encounter_abilities(battle_unit_t* unit, const entd_unit_t* entd) {
    u8 job_id = unit->job_id;
    u8 gender = unit->unit_flags;
    u8 byte;
    s32 i;
    s32 level;
    u16 value;

    if (entd == 0) {
        mem_zero(&unit->abilities, sizeof(unit->abilities));
        return;
    }

    byte = entd->primary_skillset;
    if (byte != 0xff && byte != 0) {
        unit->primary_skillset = byte;
    } else {
        unit->primary_skillset = g_job_data_pointer[job_id].skillset;
    }

    if (gender & (UNIT_FLAG_MALE | UNIT_FLAG_FEMALE)) {
        mem_zero(unit->career.learned_abilities, UNIT_LEARNED_ABILITY_BYTE_COUNT);
        for (i = 0; i < UNIT_JOB_LEVEL_BYTE_COUNT; i++) {
            byte = unit->career.job_levels[i];
            level = byte >> 4;
            if (i == UNIT_JOB_LEVEL_BYTE_COUNT - 1 && (gender & UNIT_FLAG_MALE)) {
                value = 0; /* Dancer is female only */
            } else if (level != 0) {
                value = g_job_jp_requirements_by_level[level - 1] + rand() * 100 / 0x8000;
            } else {
                value = rand() * 100 / 0x8000 + 100;
            }
            unit->career.job_points.total.values[i * 2] = value;
            unit->career.job_points.current.values[i * 2] = value;
            learn_job_abilities(unit, i * 2 + JOB_ID_SQUIRE, entd);

            level = byte & 0xf;
            if (i == UNIT_JOB_LEVEL_BYTE_COUNT - 2 && (gender & UNIT_FLAG_FEMALE)) {
                value = 0; /* Bard is male only */
            } else if (level != 0) {
                value = g_job_jp_requirements_by_level[level - 1] + rand() * 100 / 0x8000;
            } else {
                value = rand() * 100 / 0x8000 + 100;
            }
            unit->career.job_points.total.values[i * 2 + 1] = value;
            unit->career.job_points.current.values[i * 2 + 1] = value;
            if (i == UNIT_JOB_LEVEL_BYTE_COUNT - 1) {
                break; /* Mime's JP is initialized, but its learning call is skipped. */
            }
            learn_job_abilities(unit, i * 2 + JOB_ID_SQUIRE + 1, entd);
        }

        if (entd->primary_skillset != 0 && entd->primary_skillset != SKILLSET_ID_NONE) {
            unit->career.learned_abilities[0][0] = 0xff;
            unit->career.learned_abilities[0][1] = 0xff;
            unit->career.learned_abilities[0][2] = 0xff;
        }
    }

    for (i = 0; i < 4; i++) {
        s32 k = i * 2;

        unit->innate_abilities[i] = g_job_data_pointer[job_id].innate_abilities[k]
            + (g_job_data_pointer[job_id].innate_abilities[k + 1] << 8);
        unit->equipment_categories[i] = g_job_data_pointer[job_id].equipment_categories[i];
    }

    unit->abilities.reaction = select_rsm(unit, entd->abilities.reaction, RSM_ABILITY_FILTER_REACTION, entd);
    unit->abilities.support = select_rsm(unit, entd->abilities.support, RSM_ABILITY_FILTER_SUPPORT, entd);
    unit->abilities.movement = select_rsm(unit, entd->abilities.movement, RSM_ABILITY_FILTER_MOVEMENT, entd);
}

/* Map ENTD's five equipment bytes into the seven simulation slots. */
static void set_monster_equipment(battle_unit_t* unit, const entd_unit_t* entd) {
    unit->equipment[UNIT_EQUIPMENT_SLOT_RIGHT_HAND_WEAPON] = entd->equipment[ENTD_EQUIPMENT_SLOT_RIGHT_HAND];
    unit->equipment[UNIT_EQUIPMENT_SLOT_RIGHT_HAND_SHIELD] = ITEM_ID_NONE;
    unit->equipment[UNIT_EQUIPMENT_SLOT_LEFT_HAND_WEAPON] = entd->equipment[ENTD_EQUIPMENT_SLOT_LEFT_HAND];
    unit->equipment[UNIT_EQUIPMENT_SLOT_LEFT_HAND_SHIELD] = ITEM_ID_NONE;
    unit->equipment[UNIT_EQUIPMENT_SLOT_HEAD] = entd->equipment[ENTD_EQUIPMENT_SLOT_HEAD];
    unit->equipment[UNIT_EQUIPMENT_SLOT_BODY] = entd->equipment[ENTD_EQUIPMENT_SLOT_BODY];
    unit->equipment[UNIT_EQUIPMENT_SLOT_ACCESSORY] = entd->equipment[ENTD_EQUIPMENT_SLOT_ACCESSORY];
}

/* Fill a battle unit's seven equipment slots from its ENTD record, rolling a
 * random item for each slot the record marks ENTD_VALUE_RANDOM.
 *
 * A monster takes set_monster_equipment instead. The random right
 * hand tries, in order, a Two Hands weapon, a Two Swords weapon, then the type of
 * each Equip weapon support the unit has (sword, katana, crossbow, spear, axe,
 * gun), then any weapon. The left hand is emptied when the right-hand weapon
 * needs both hands or the unit has Two Hands; otherwise it rolls a Two Swords
 * weapon, then a shield if the unit can equip one. Either hand's item goes to
 * that hand's weapon or shield slot by its kind. Head and body prefer a helmet or
 * armor when the support test passes, then any headgear or body armor. A roll
 * that finds nothing leaves the slot empty, and item 0 is stored as ITEM_ID_NONE.
 *
 * The body-armor preference tests Equip Shield, not Equip Armor. */
static void set_encounter_equipment(battle_unit_t* unit, const entd_unit_t* entd) {
    u8 item;
    u8 flags;
    s32 i;
    u8 right_weapon;

    if (unit->unit_flags & UNIT_FLAG_MONSTER) {
        set_monster_equipment(unit, entd);
        return;
    }

    /* Right hand */
    item = entd->equipment[ENTD_EQUIPMENT_SLOT_RIGHT_HAND];
    flags = unit->ability_flags.support[2];
    if (item == ENTD_VALUE_RANDOM) {
        if (flags & UNIT_SUPPORT_SET_3_TWO_HANDS) {
            item = generate_random_equipment(
                unit, ITEM_TYPE_FLAG_WEAPON, WEAPON_FLAG_TWO_HANDS_COMPATIBLE, ITEM_TYPE_FILTER_ANY);
        }
        if (item == ENTD_VALUE_RANDOM && (flags & UNIT_SUPPORT_SET_3_TWO_SWORDS)) {
            item = generate_random_equipment(
                unit, ITEM_TYPE_FLAG_WEAPON, WEAPON_FLAG_TWO_SWORDS_COMPATIBLE, ITEM_TYPE_FILTER_ANY);
        }
    }

    /* Then each Equip weapon support in turn, then any weapon. */
    flags = unit->ability_flags.support[0];
    if (item == ENTD_VALUE_RANDOM) {
        if (flags & UNIT_SUPPORT_SET_1_EQUIP_SWORD) {
            item = generate_random_equipment(unit, ITEM_TYPE_FLAG_WEAPON, 0, ITEM_TYPE_SWORD);
        }
        if (item == ENTD_VALUE_RANDOM) {
            if (flags & UNIT_SUPPORT_SET_1_EQUIP_KATANA) {
                item = generate_random_equipment(unit, ITEM_TYPE_FLAG_WEAPON, 0, ITEM_TYPE_KATANA);
            }
            if (item == ENTD_VALUE_RANDOM) {
                if (flags & UNIT_SUPPORT_SET_1_EQUIP_CROSSBOW) {
                    item = generate_random_equipment(unit, ITEM_TYPE_FLAG_WEAPON, 0, ITEM_TYPE_CROSSBOW);
                }
                if (item == ENTD_VALUE_RANDOM) {
                    if (flags & UNIT_SUPPORT_SET_1_EQUIP_SPEAR) {
                        item = generate_random_equipment(unit, ITEM_TYPE_FLAG_WEAPON, 0, ITEM_TYPE_SPEAR);
                    }
                    if (item == ENTD_VALUE_RANDOM) {
                        if (flags & UNIT_SUPPORT_SET_1_EQUIP_AXE) {
                            item = generate_random_equipment(unit, ITEM_TYPE_FLAG_WEAPON, 0, ITEM_TYPE_AXE);
                        }
                        if (item == ENTD_VALUE_RANDOM) {
                            if (flags & UNIT_SUPPORT_SET_1_EQUIP_GUN) {
                                item = generate_random_equipment(unit, ITEM_TYPE_FLAG_WEAPON, 0, ITEM_TYPE_GUN);
                            }
                            if (item == ENTD_VALUE_RANDOM) {
                                item = generate_random_equipment(unit, ITEM_TYPE_FLAG_WEAPON, 0, ITEM_TYPE_FILTER_ANY);
                                if (item == ENTD_VALUE_RANDOM) {
                                    item = ITEM_ID_NONE;
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    if (g_item_primary_data[item].type_flags & ITEM_TYPE_FLAG_SHIELD) {
        unit->equipment[UNIT_EQUIPMENT_SLOT_RIGHT_HAND_SHIELD] = item;
        unit->equipment[UNIT_EQUIPMENT_SLOT_RIGHT_HAND_WEAPON] = ITEM_ID_NONE;
    } else {
        unit->equipment[UNIT_EQUIPMENT_SLOT_RIGHT_HAND_WEAPON] = item;
        unit->equipment[UNIT_EQUIPMENT_SLOT_RIGHT_HAND_SHIELD] = ITEM_ID_NONE;
    }

    /* Left hand: empty beside a weapon that needs both hands, or with Two Hands. */
    item = entd->equipment[ENTD_EQUIPMENT_SLOT_LEFT_HAND];
    right_weapon = unit->equipment[UNIT_EQUIPMENT_SLOT_RIGHT_HAND_WEAPON];
    if (right_weapon != ITEM_ID_NONE
        && ((g_item_weapon_data[g_item_primary_data[right_weapon].secondary_data_id].flags
                & WEAPON_FLAG_FORCED_TWO_HANDS)
            || (unit->ability_flags.support[2] & UNIT_SUPPORT_SET_3_TWO_HANDS))) {
        item = ITEM_ID_NONE;
    }

    flags = unit->ability_flags.support[2];
    if (item == ENTD_VALUE_RANDOM && (flags & UNIT_SUPPORT_SET_3_TWO_SWORDS)) {
        item = generate_random_equipment(
            unit, ITEM_TYPE_FLAG_WEAPON, WEAPON_FLAG_TWO_SWORDS_COMPATIBLE, ITEM_TYPE_FILTER_ANY);
    }
    flags = unit->equipment_categories[EQUIPPABLE_ITEM_TYPE_BYTE_INDEX(ITEM_TYPE_SHIELD)];
    if (item == ENTD_VALUE_RANDOM) {
        if (flags & EQUIPPABLE_ITEM_TYPE_BYTE_MASK(ITEM_TYPE_SHIELD)) {
            item = generate_random_equipment(unit, ITEM_TYPE_FLAG_SHIELD, 0, ITEM_TYPE_FILTER_ANY);
        } else {
            item = ITEM_ID_NONE;
        }
    }

    if (g_item_primary_data[item].type_flags & ITEM_TYPE_FLAG_WEAPON) {
        unit->equipment[UNIT_EQUIPMENT_SLOT_LEFT_HAND_WEAPON] = item;
        unit->equipment[UNIT_EQUIPMENT_SLOT_LEFT_HAND_SHIELD] = ITEM_ID_NONE;
    } else {
        unit->equipment[UNIT_EQUIPMENT_SLOT_LEFT_HAND_SHIELD] = item;
        unit->equipment[UNIT_EQUIPMENT_SLOT_LEFT_HAND_WEAPON] = ITEM_ID_NONE;
    }

    /* Head */
    item = entd->equipment[ENTD_EQUIPMENT_SLOT_HEAD];
    flags = unit->ability_flags.support[0];
    if (item == ENTD_VALUE_RANDOM) {
        if (flags & UNIT_SUPPORT_SET_1_EQUIP_ARMOR) {
            item = generate_random_equipment(unit, ITEM_TYPE_FLAG_HEADGEAR, 0, ITEM_TYPE_HELMET);
        }
        if (item == ENTD_VALUE_RANDOM) {
            item = generate_random_equipment(unit, ITEM_TYPE_FLAG_HEADGEAR, 0, ITEM_TYPE_FILTER_ANY);
            if (item == ENTD_VALUE_RANDOM) {
                item = ITEM_ID_NONE;
            }
        }
    }
    unit->equipment[UNIT_EQUIPMENT_SLOT_HEAD] = item;

    /* Body: flags still holds support set 1 from the head. */
    item = entd->equipment[ENTD_EQUIPMENT_SLOT_BODY];
    if (item == ENTD_VALUE_RANDOM) {
        /* The target reuses Equip Shield here while requesting random Armor;
         * preserve this native equipment-generation quirk. */
        if (flags & UNIT_SUPPORT_SET_1_EQUIP_SHIELD) {
            item = generate_random_equipment(unit, ITEM_TYPE_FLAG_BODY_ARMOR, 0, ITEM_TYPE_ARMOR);
        }
        if (item == ENTD_VALUE_RANDOM) {
            item = generate_random_equipment(unit, ITEM_TYPE_FLAG_BODY_ARMOR, 0, ITEM_TYPE_FILTER_ANY);
            if (item == ENTD_VALUE_RANDOM) {
                item = ITEM_ID_NONE;
            }
        }
    }
    unit->equipment[UNIT_EQUIPMENT_SLOT_BODY] = item;

    /* Accessory */
    item = entd->equipment[ENTD_EQUIPMENT_SLOT_ACCESSORY];
    if (item == ENTD_VALUE_RANDOM) {
        item = generate_random_equipment(unit, ITEM_TYPE_FLAG_ACCESSORY, 0, ITEM_TYPE_FILTER_ANY);
        if (item == ENTD_VALUE_RANDOM) {
            item = ITEM_ID_NONE;
        }
    }
    unit->equipment[UNIT_EQUIPMENT_SLOT_ACCESSORY] = item;

    /* An empty slot is ITEM_ID_NONE (255) in a battle unit, never item 0. */
    for (i = 0; i < UNIT_EQUIPMENT_SLOT_COUNT; i++) {
        if (unit->equipment[i] == ITEM_ID_NOTHING) {
            unit->equipment[i] = ITEM_ID_NONE;
        }
    }
}

/* Add to the unit's equippable item types those its Equip support abilities grant
 * (Equip Armor covers helmets and armor), and the ribbon, bag and perfume types
 * for a female unit. */
static void add_equippable_types(battle_unit_t* unit) {
    s32 support = unit->ability_flags.support[0];

    if (support & UNIT_SUPPORT_SET_1_EQUIP_ARMOR) {
        unit->equipment_categories[2] |= UNIT_EQUIPMENT_SET_3_HELM | UNIT_EQUIPMENT_SET_3_ARMOR;
    }
    if (support & UNIT_SUPPORT_SET_1_EQUIP_SHIELD) {
        unit->equipment_categories[2] |= UNIT_EQUIPMENT_SET_3_SHIELD;
    }
    if (support & UNIT_SUPPORT_SET_1_EQUIP_SWORD) {
        unit->equipment_categories[0] |= UNIT_EQUIPMENT_SET_1_SWORD;
    }
    if (support & UNIT_SUPPORT_SET_1_EQUIP_KATANA) {
        unit->equipment_categories[0] |= UNIT_EQUIPMENT_SET_1_KATANA;
    }
    if (support & UNIT_SUPPORT_SET_1_EQUIP_CROSSBOW) {
        unit->equipment_categories[1] |= UNIT_EQUIPMENT_SET_2_CROSSBOW;
    }
    if (support & UNIT_SUPPORT_SET_1_EQUIP_SPEAR) {
        unit->equipment_categories[1] |= UNIT_EQUIPMENT_SET_2_SPEAR;
    }
    if (support & UNIT_SUPPORT_SET_1_EQUIP_AXE) {
        unit->equipment_categories[0] |= UNIT_EQUIPMENT_SET_1_AXE;
    }
    if (support & UNIT_SUPPORT_SET_1_EQUIP_GUN) {
        unit->equipment_categories[1] |= UNIT_EQUIPMENT_SET_2_GUN;
    }
    support = unit->unit_flags;
    if (support & UNIT_FLAG_FEMALE) {
        unit->equipment_categories[2] |= UNIT_EQUIPMENT_SET_3_RIBBON | UNIT_EQUIPMENT_SET_3_BAG;
        unit->equipment_categories[3] |= UNIT_EQUIPMENT_SET_4_PERFUME;
    }
}

/* Fill unit->equipment_stats from the equipped items: the job's class evade, the
 * accessory's and each shield's physical and magic evade, and each weapon's power
 * and evade. A slot whose item is not of the expected kind leaves zeros, and a
 * monster gets only the class evade. */
static void set_equipment_stats(battle_unit_t* unit) {
    item_data_t* item;
    item_evade_t* shield;
    weapon_data_t* weapon;

    mem_zero(unit->equipment_stats, sizeof(unit->equipment_stats));
    unit->equipment_stats[UNIT_EQUIPMENT_STAT_CLASS_PHYSICAL_EVADE] = g_job_data_pointer[unit->job_id].class_evade;
    if (unit->unit_flags & UNIT_FLAG_MONSTER) {
        return;
    }

    /* Each secondary id is read by indexing g_item_primary_data again: reading it through `item`
     * folds both loads onto one base register. */
    item = &g_item_primary_data[unit->equipment[UNIT_EQUIPMENT_SLOT_ACCESSORY]];
    if (item->type_flags & ITEM_TYPE_FLAG_ACCESSORY) {
        item_evade_t* accessory
            = &g_item_accessory_data[g_item_primary_data[unit->equipment[UNIT_EQUIPMENT_SLOT_ACCESSORY]]
                    .secondary_data_id];
        unit->equipment_stats[UNIT_EQUIPMENT_STAT_ACCESSORY_PHYSICAL_EVADE] = accessory->physical_evade;
        unit->equipment_stats[UNIT_EQUIPMENT_STAT_ACCESSORY_MAGIC_EVADE] = accessory->magic_evade;
    }
    item = &g_item_primary_data[unit->equipment[UNIT_EQUIPMENT_SLOT_RIGHT_HAND_SHIELD]];
    if (item->type_flags & ITEM_TYPE_FLAG_SHIELD) {
        shield = &g_item_shield_data[g_item_primary_data[unit->equipment[UNIT_EQUIPMENT_SLOT_RIGHT_HAND_SHIELD]]
                .secondary_data_id];
        unit->equipment_stats[UNIT_EQUIPMENT_STAT_RIGHT_SHIELD_PHYSICAL_EVADE] = shield->physical_evade;
        unit->equipment_stats[UNIT_EQUIPMENT_STAT_RIGHT_SHIELD_MAGIC_EVADE] = shield->magic_evade;
    }
    item = &g_item_primary_data[unit->equipment[UNIT_EQUIPMENT_SLOT_LEFT_HAND_SHIELD]];
    if (item->type_flags & ITEM_TYPE_FLAG_SHIELD) {
        shield = &g_item_shield_data[g_item_primary_data[unit->equipment[UNIT_EQUIPMENT_SLOT_LEFT_HAND_SHIELD]]
                .secondary_data_id];
        unit->equipment_stats[UNIT_EQUIPMENT_STAT_LEFT_SHIELD_PHYSICAL_EVADE] = shield->physical_evade;
        unit->equipment_stats[UNIT_EQUIPMENT_STAT_LEFT_SHIELD_MAGIC_EVADE] = shield->magic_evade;
    }
    item = &g_item_primary_data[unit->equipment[UNIT_EQUIPMENT_SLOT_RIGHT_HAND_WEAPON]];
    if (item->type_flags & ITEM_TYPE_FLAG_WEAPON) {
        weapon = &g_item_weapon_data[unit->equipment[UNIT_EQUIPMENT_SLOT_RIGHT_HAND_WEAPON]];
        unit->equipment_stats[UNIT_EQUIPMENT_STAT_RIGHT_WEAPON_POWER] = weapon->power;
        unit->equipment_stats[UNIT_EQUIPMENT_STAT_RIGHT_WEAPON_EVADE] = weapon->evade;
    }
    item = &g_item_primary_data[unit->equipment[UNIT_EQUIPMENT_SLOT_LEFT_HAND_WEAPON]];
    if (item->type_flags & ITEM_TYPE_FLAG_WEAPON) {
        weapon = &g_item_weapon_data[unit->equipment[UNIT_EQUIPMENT_SLOT_LEFT_HAND_WEAPON]];
        unit->equipment_stats[UNIT_EQUIPMENT_STAT_LEFT_WEAPON_POWER] = weapon->power;
        unit->equipment_stats[UNIT_EQUIPMENT_STAT_LEFT_WEAPON_EVADE] = weapon->evade;
    }
}

/* Recompute a unit's stats with its equipment. Max HP and MP come from the raw
 * stats again (with level_up_check set, the base Speed, PA and MA too). Each
 * equipped item then adds its attribute record: PA, MA and Speed bonuses (each
 * total capped at 255), Move (capped at 0xfd) and Jump (at 7), its innate,
 * immunity and starting statuses to the unit's innate, immunity and current
 * sets, and its elemental affinities; headgear and body armor add their HP and
 * MP bonuses (max 999). A monster takes nothing from equipment. HP and MP are
 * clamped to the new maxima, and the actual PA and MA are base + bonus capped
 * at 99, Speed at 50. Also sets the Materia Blade and sword equipped flags. */
static void set_equipment_attributes(battle_unit_t* unit, s32 level_up_check) {
    s32 i;
    s32 j;
    u32 value;
    u32 cap;
    u8 item_id;
    u32 second_id;
    item_data_t* item;
    item_attribute_t* attribute;
    u8* bonus; /* equipment bonuses, later reused to walk the base/actual stats */
    u8* source;
    u8* target;

    mem_zero(unit->equipment_attributes, sizeof(unit->equipment_attributes));
    cap = UNIT_HP_MP_MAX;
    calculate_base_stats(unit, level_up_check + 1);
    unit->equipped_flags = 0;
    if (!(unit->unit_flags & UNIT_FLAG_MONSTER)) {
        bonus = unit->equipment_attributes;
        for (i = 0; i < UNIT_EQUIPMENT_SLOT_COUNT; i++) {
            item_id = unit->equipment[i];
            if (item_id == ITEM_ID_MATERIA_BLADE) {
                unit->equipped_flags |= UNIT_EQUIPPED_FLAG_MATERIA_BLADE;
            }
            if (item_id < ITEM_ID_SHIELD_FIRST) {
                if (g_item_primary_data[item_id].type == ITEM_TYPE_SWORD
                    || g_item_primary_data[item_id].type == ITEM_TYPE_KNIGHT_SWORD) {
                    unit->equipped_flags |= UNIT_EQUIPPED_FLAG_SWORD;
                }
            }
            if (item_id == ITEM_ID_NONE) {
                continue;
            }
            item = &g_item_primary_data[item_id];
            attribute = &g_item_attributes[item->attributes];
            source = attribute->attributes;
            for (j = 0; j < 3; j++) {
                value = source[j] + bonus[j];
                if (value >= 0x100) {
                    value = 0xff;
                }
                bonus[j] = value;
            }
            value = attribute->move + unit->move;
            if (value >= 0xfe) {
                value = 0xfd;
            }
            unit->move = value;
            value = attribute->jump + unit->jump;
            if (value >= 8) {
                value = 7;
            }
            unit->jump = value;
            /* One 15-byte pass covers all three status sets. */
            j = 0;
            target = (u8*)&unit->status_sets;
            for (; j < 15; j++) {
                *target = attribute->innate[j] | *target;
                target++;
            }
            j = 0;
            target = unit->elemental_affinity;
            for (; j < ELEMENTAL_AFFINITY_COUNT; j++) {
                *target = attribute->elemental_affinity[j] | *target;
                target++;
            }
            if (item->type_flags & (ITEM_TYPE_FLAG_HEADGEAR | ITEM_TYPE_FLAG_BODY_ARMOR)) {
                second_id = item->secondary_data_id;
                value = unit->max_hp + g_item_helm_armor_secondary_data[second_id].hp_bonus;
                if (value > cap) {
                    value = cap;
                }
                unit->max_hp = value;
                value = unit->max_mp + g_item_helm_armor_secondary_data[second_id].mp_bonus;
                if (value > cap) {
                    /* The original routes the cap through the loop scratch; a plain
                     * `value = cap` changes the register allocation. */
                    value = j = cap;
                }
                unit->max_mp = value;
            }
        }
    }
    if (unit->hp > unit->max_hp) {
        unit->hp = unit->max_hp;
    }
    if (unit->mp > unit->max_mp) {
        unit->mp = unit->max_mp;
    }
    /* base_attributes, equipment_attributes and attributes lie 3 bytes apart. */
    bonus = unit->base_attributes;
    for (j = 0; j < 3; j++) {
        value = bonus[j + 3] + bonus[j];
        if (j < 2) {
            if (value > UNIT_ATTACK_STAT_MAX) {
                value = UNIT_ATTACK_STAT_MAX;
            }
        } else {
            if ((u16)value > UNIT_SPEED_MAX) {
                value = UNIT_SPEED_MAX;
            }
        }
        bonus[j + 6] = value;
    }
}

/* Add the Move +1/+2/+3 and Jump +1/+2/+3 abilities to Move and Jump; Move is
 * capped at 0xFC and Jump at 7. With keep_hp_mp 0, HP and MP are refilled
 * first. */
static void apply_movement_bonuses(battle_unit_t* unit, s32 keep_hp_mp) {
    u16 move;
    u16 jump;
    u8 flags;

    if (keep_hp_mp == 0) {
        unit->hp = unit->max_hp;
        unit->mp = unit->max_mp;
    }
    move = unit->move;
    flags = unit->ability_flags.movement[0];
    jump = unit->jump;
    if (flags & UNIT_MOVEMENT_SET_1_MOVE_PLUS_1) {
        move += 1;
    }
    if (flags & UNIT_MOVEMENT_SET_1_MOVE_PLUS_2) {
        move += 2;
    }
    if (flags & UNIT_MOVEMENT_SET_1_MOVE_PLUS_3) {
        move += 3;
    }
    if (flags & UNIT_MOVEMENT_SET_1_JUMP_PLUS_1) {
        jump += 1;
    }
    if (flags & UNIT_MOVEMENT_SET_1_JUMP_PLUS_2) {
        jump += 2;
    }
    if (flags & UNIT_MOVEMENT_SET_1_JUMP_PLUS_3) {
        jump += 3;
    }
    if (move >= 0xFD) {
        move = 0xFC;
    }
    if (jump >= 8) {
        jump = 7;
    }
    unit->move = move;
    unit->jump = jump;
}

enum { NAME_GENDER_MASK = UNIT_FLAG_MALE | UNIT_FLAG_FEMALE | UNIT_FLAG_MONSTER };

/* Copy the unit's name, job name and skillset names into its battle record,
 * from BATTLE's or WORLD's text as g_names_use_world_text says. A
 * roster unit keeps its saved name. Any other unit takes the special-character
 * name quote_name_id selects, or, when that is 0xff, a random generic name of
 * its kind that no roster member or battle unit of the same kind has, drawn as
 * in generate_record (index 255 is never drawn). The action's
 * status changes are cleared too. */
static void store_names(battle_unit_t* unit) {
    /* Removing this unused array reduces the native stack frame by 0x100. */
    u8 unused[0x100];
    u8* (*prepare_text)(u32 text_id);
    u32 text_id;
    unit_name_id_t name_base;
    u8 gender;
    unit_name_id_t name_id;
    unit_name_id_t existing_name;
    u8 name_index;
    s32 name_available;
    s32 i;
    u8* text;
    party_unit_t* party;
    battle_unit_t* other;
    const unit_name_id_fields_t* name_id_record;

    prepare_text = text_find_battle_entry;
    if (s_names_use_world_text != 0) {
        prepare_text = text_find_world_entry;
    }
    if (unit->formation_index == PARTY_ID_NONE) {
        text_id = TEXT_ID_UNIT_NAME_SPECIAL_BASE;
        name_index = unit->quote_name_id.value;
        name_id.value = name_index;
        if (name_id.value == 0xff) {
            gender = unit->unit_flags & NAME_GENDER_MASK;
            if (unit->unit_flags & UNIT_FLAG_MALE) {
                text_id = TEXT_ID_UNIT_NAME_GENERIC_MALE_BASE;
                name_base.value = 0;
                name_base.fields.name_class = PARTY_NAME_CLASS_GENERIC_MALE;
            } else if (unit->unit_flags & UNIT_FLAG_FEMALE) {
                text_id = TEXT_ID_UNIT_NAME_GENERIC_FEMALE_BASE;
                name_base.value = 0;
                name_base.fields.name_class = PARTY_NAME_CLASS_GENERIC_FEMALE;
            } else {
                text_id = TEXT_ID_UNIT_NAME_GENERIC_MONSTER_BASE;
                name_base.value = 0;
                name_base.fields.name_class = PARTY_NAME_CLASS_GENERIC_MONSTER;
            }
            do {
                name_available = 1;
                name_id.value = name_base.value + (rand() * 255) / 0x8000;
                for (i = 0; i < PARTY_ROSTER_SLOT_COUNT; i++) {
                    party = &g_party_units[i];
                    if (party->party_id != PARTY_ID_NONE && gender == (party->gender_flags & NAME_GENDER_MASK)) {
                        name_id_record = &party->name_id;
                        existing_name.value = 0;
                        existing_name.fields.name_class = name_id_record->name_class;
                        existing_name.fields.index = name_id_record->index;
                        if (existing_name.value == name_id.value) {
                            name_available = 0;
                            break;
                        }
                    }
                }
                for (i = 0; i < BATTLE_UNIT_SLOT_COUNT; i++) {
                    other = &g_battle_units[i];
                    if (gender == (other->unit_flags & NAME_GENDER_MASK)
                        && other->quote_name_id.value == name_id.value) {
                        name_available = 0;
                        break;
                    }
                }
            } while (name_available == 0);
            unit->quote_name_id.value = name_id.value;
        }
        name_index = name_id.fields.index;
        text_id += name_index;
        text = prepare_text(text_id);
    } else {
        text = party_unit_get(unit->formation_index)->name;
    }
    copy_bytes_source_first(text, unit->name, sizeof(unit->name));
    text_id = unit->job_id | TEXT_ID_JOB_NAME_BASE;
    copy_bytes_source_first(prepare_text(text_id), unit->job_name, sizeof(unit->job_name));
    text_id = unit->primary_skillset | TEXT_ID_SKILLSET_NAME_BASE;
    copy_bytes_source_first(prepare_text(text_id), unit->primary_skillset_name, sizeof(unit->primary_skillset_name));
    text_id = unit->secondary_skillset | TEXT_ID_SKILLSET_NAME_BASE;
    copy_bytes_source_first(
        prepare_text(text_id), unit->secondary_skillset_name, sizeof(unit->secondary_skillset_name));
    mem_zero(&unit->action.status_changes, sizeof(unit->action.status_changes));
}

/* Return the highest level in the roster, capped at 99, and store it in
 * g_party_highest_level. */
u8 party_calculate_highest_level(void) {
    u8 highest = 0;
    s32 i;
    party_unit_t* unit;

    for (i = 0; i < PARTY_ROSTER_SLOT_COUNT; i++) {
        unit = party_unit_get(i);
        if (unit->party_id != PARTY_ID_NONE && highest < unit->level) {
            highest = unit->level;
        }
    }
    if (highest > UNIT_LEVEL_MAX) {
        highest = UNIT_LEVEL_MAX;
    }
    s_party_highest_level = highest;
    return highest;
}

/* equipment and ability generation */

/* Copy count bytes one at a time; the source comes first, unlike memcpy. */
static void copy_bytes_source_first(const void* source, void* destination, int count) {
    const u8* src = source;
    u8* dst = destination;
    int i;

    for (i = 0; i < count; i++) {
        *dst++ = *src++;
    }
}

/* Pick a random non-rare item for one equipment slot (item_type_flag) that the unit can equip at
 * its level, optionally limited to one item type and to weapons with a flag in weapon_flag_mask.
 * Returns ENTD_VALUE_RANDOM when nothing fits. The candidate list restarts only when an item with
 * a higher required level appears, so items scanned after it with a lower level still join it. */
static s32 generate_random_equipment(
    const battle_unit_t* unit, u8 item_type_flag, u8 weapon_flag_mask, u8 required_item_type) {
    u8 candidates[128];
    s32 first;
    s32 last;
    s32 i;
    u8 count;
    u8 best;
    u32 level;
    u8 value; /* item byte / candidate index scratch */
    u32 type;
    item_data_t* item;

    switch (item_type_flag) {
    case ITEM_TYPE_FLAG_WEAPON:
        first = ITEM_ID_DAGGER;
        last = ITEM_ID_SHIELD_FIRST;
        break;
    case ITEM_TYPE_FLAG_SHIELD:
        first = ITEM_ID_SHIELD_FIRST;
        last = ITEM_ID_HEADGEAR_FIRST;
        break;
    case ITEM_TYPE_FLAG_HEADGEAR:
        first = ITEM_ID_HEADGEAR_FIRST;
        last = ITEM_ID_BODY_ARMOR_FIRST;
        break;
    case ITEM_TYPE_FLAG_BODY_ARMOR:
        first = ITEM_ID_BODY_ARMOR_FIRST;
        last = ITEM_ID_ACCESSORY_FIRST;
        break;
    case ITEM_TYPE_FLAG_ACCESSORY:
        first = ITEM_ID_ACCESSORY_FIRST;
        last = ITEM_ID_CONSUMABLE_FIRST;
        break;
    default:
        first = ITEM_ID_NOTHING;
        last = ITEM_ID_COUNT;
        break;
    }

    count = 0;
    level = unit->level;
    best = 0;
    for (i = first; i < last; i++) {
        item = &g_item_primary_data[i];
        value = item->type_flags;
        if (value & ITEM_TYPE_FLAG_RARE) {
            continue;
        }
        value = item->type;
        if (required_item_type != ITEM_TYPE_FILTER_ANY && value != required_item_type) {
            continue;
        }
        type = value;
        if (!(unit->equipment_categories[EQUIPPABLE_ITEM_TYPE_BYTE_INDEX(type)]
                & EQUIPPABLE_ITEM_TYPE_BYTE_MASK(type))) {
            continue;
        }
        if (weapon_flag_mask != 0) {
            if (!(weapon_flag_mask & g_item_weapon_data[item->secondary_data_id].flags)) {
                continue;
            }
        }
        value = item->required_level;
        if (level < value) {
            continue;
        }
        if (best < value) {
            best = value;
            count = 0;
        }
        candidates[count++] = i;
    }

    if (count == 0) {
        return ENTD_VALUE_RANDOM;
    }
    value = (rand() * count) / 0x8000;
    return candidates[value];
}

/* Learns abilities for one job of a unit.
 * job_id 0x4a (Squire) stands for the unit's base job.  With an ENTD primary
 * skillset of 0 every ability of the unit's own job is learned; otherwise
 * each ability is rolled against its learn chance and bought with job JP.
 * Two scratch locals preserve the native register reuse: `i` doubles as the
 * unlocked-job mask and `scratch` holds both those bits and the learn chance;
 * separate locals change the register allocation. */
static void learn_job_abilities(battle_unit_t* unit, s32 job_id, const entd_unit_t* entd) {
    s32 job_index = job_id - JOB_ID_SQUIRE;
    s32 skillset;
    s32 auto_learn = 0;
    s32 learned;
    s32 i;
    u16 ability_id;
    s32 scratch;
    ability_data_t* ability;
    u8 character;
    s32 unit_flags;

    if (job_id == JOB_ID_SQUIRE) {
        character = unit->character_identity;
        if (character < CHARACTER_IDENTITY_SELECTOR_FIRST
            || character >= CHARACTER_IDENTITY_SELECTOR_FIRST + CHARACTER_IDENTITY_GENERIC_HUMAN_COUNT) {
            if (character == CHARACTER_IDENTITY_MONSTER) {
                job_id = unit->job_id;
            } else {
                job_id = unit->character_identity;
            }
        }
    } else {
        i = UNIT_UNLOCKED_JOB_SQUIRE >> job_index;
        scratch = (unit->career.unlocked_jobs[0] << 16) + (unit->career.unlocked_jobs[1] << 8)
            + unit->career.unlocked_jobs[2];
        if (!(scratch & i)) {
            return;
        }
    }

    unit_flags = unit->unit_flags;
    if (job_id == JOB_ID_BARD && (unit_flags & UNIT_FLAG_FEMALE)) {
        return;
    }
    if (job_id == JOB_ID_DANCER && (unit_flags & UNIT_FLAG_MALE)) {
        return;
    }

    if (job_id == unit->job_id) {
        skillset = unit->primary_skillset;
        if (entd->primary_skillset == 0) {
            auto_learn = 1;
        }
    } else {
        skillset = g_job_data_pointer[job_id].skillset;
    }
    for (i = 0; i < SKILLSET_ABILITY_LIST_COUNT; i++) {
        learned = 0;
        ability_id = skillset_get_ability_id(skillset, i);
        if (ability_id != 0) {
            ability = &g_ability_data[ability_id];
            scratch = ability->learn_rate;
            if (auto_learn != 0) {
                learned = 1;
            } else if (random_roll_pass_fail(100, scratch) == 0) {
                u16 cost = ability->jp_cost;
                if (unit->career.job_points.current.values[job_index] >= cost) {
                    unit->career.job_points.current.values[job_index] -= cost;
                    unit->career.learned_abilities[job_index][i / 8] |= 0x80 >> (i % 8);
                    learned = 1;
                }
            }
            if (learned != 0) {
                unit->career.learned_abilities[job_index][i / 8] |= 0x80 >> (i % 8);
            }
        }
    }
}

#define RSM_CANDIDATE_COUNT 480

/* Picks a random reaction/support/movement ability (selected by `flags` from
 * rsm_ability_filter_e) from the abilities the unit has learned
 * across its unlocked jobs, or returns `ability_id` when it is not random. */
static u16 select_rsm(const battle_unit_t* unit, u16 ability_id, s32 flags, const entd_unit_t* entd) {
    u16 candidates[RSM_CANDIDATE_COUNT];
    u16 innate[4];
    u8 known;
    s32 count;
    s32 i;
    s32 secondary_unchecked;
    s32 job;
    s32 j;
    s32 keep;
    u16 rel;
    u32 id;
    u16 checked_id;
    s32 checking;
    u8 skillset;
    u8 secondary;
    u8 job_id;
    s32 sprite;

    if (ability_id < ABILITY_ID_RANDOM_FIRST) {
        return ability_id;
    }
    if (unit->unit_flags & UNIT_FLAG_MONSTER) {
        return 0;
    }
    for (i = 0; i < 4; i++) {
        innate[i] = unit->innate_abilities[i];
    }
    count = 0;
    secondary_unchecked = 1;
    secondary = unit->secondary_skillset;
    for (i = 0; i < UNIT_CAREER_JOB_COUNT; i++) {
        skillset = 0;
        checking = 1;
        if (i == UNIT_CAREER_JOB_INDEX_MIME) {
            /* Mime slot: use the secondary skillset when no job provided it. */
            if (secondary_unchecked == 0) {
                continue;
            }
            skillset = secondary;
            if (skillset == 0) {
                continue;
            }
            checking = 0;
        } else {
            job = i + JOB_ID_SQUIRE;
            if (i == 0) {
                sprite = unit->character_identity;
                if ((u8)(sprite - CHARACTER_IDENTITY_SELECTOR_FIRST) >= CHARACTER_IDENTITY_GENERIC_HUMAN_COUNT) {
                    job = sprite;
                }
                if (entd->primary_skillset != 0 && entd->primary_skillset != SKILLSET_ID_NONE) {
                    skillset = entd->primary_skillset;
                }
            }
        }
        if (skillset == 0) {
            job_id = job;
            if (job_id == 0) {
                continue;
            }
            skillset = g_job_data_pointer[job_id].skillset;
        }
        if (skillset == secondary) {
            secondary_unchecked = 0;
        }
        if (checking) {
            known = unit->career.learned_abilities[i][2];
        }
        for (j = HUMAN_SKILLSET_ACTION_SLOT_COUNT; j < HUMAN_SKILLSET_ABILITY_COUNT; j++) {
            if (checking) {
                if (!(known & (0x80 >> (j % 8)))) {
                    continue;
                }
            }
            keep = 0;
            id = skillset_get_ability_id(skillset, j);
            checked_id = id;
            if (checked_id == ABILITY_ID_REACTION_SUNKEN_STATE)
                continue;
            if (checked_id == innate[0])
                continue;
            if (checked_id == innate[1])
                continue;
            if (checked_id == innate[2])
                continue;
            if (checked_id == innate[3])
                continue;
            if (flags & RSM_ABILITY_FILTER_REACTION) {
                rel = id - ABILITY_ID_REACTION_FIRST;
                keep = rel < ABILITY_ID_SUPPORT_FIRST - ABILITY_ID_REACTION_FIRST;
            }
            if (flags & RSM_ABILITY_FILTER_SUPPORT) {
                rel = id - ABILITY_ID_SUPPORT_FIRST;
                if (rel < ABILITY_ID_MOVEMENT_FIRST - ABILITY_ID_SUPPORT_FIRST) {
                    keep = 1;
                }
            }
            if (flags & RSM_ABILITY_FILTER_MOVEMENT) {
                u16 movement_id = id;
                if (movement_id >= ABILITY_ID_MOVEMENT_FIRST) {
                    keep = 1;
                }
            }
            if (keep) {
                candidates[count++] = id;
            }
        }
    }
    if (count == 0) {
        return 0;
    }
    return candidates[(rand() * count) / 0x8000];
}

/* Return the first job id below JOB_ID_COUNT - 1 whose job record has this
 * skillset. The result is 0 when none has, which is also job 0's id. Nothing
 * in the tree calls it. */
static s32 find_job_by_skillset(u8 skillset_id) {
    u8 job_id = 0;
    s32 result;

    for (; (result = job_id < JOB_ID_COUNT - 1) != 0; job_id++) {
        if (g_job_data_pointer[job_id].skillset == skillset_id) {
            return job_id;
        }
    }
    return result;
}

/* stats and level growth */

/* Seed inflicted_status with the current statuses the unit does not have
 * innately, then set up the status CTs (init_timers) and reconcile the
 * status flags. */
static void init_statuses(battle_unit_t* unit) {
    s32 status_set;

    for (status_set = 0; status_set < STATUS_BYTE_COUNT; status_set++) {
        unit->inflicted_status[status_set]
            = unit->status_sets.current[status_set] & ~unit->status_sets.innate[status_set];
    }
    init_timers(unit);
    reconcile_statuses(unit);
}

/* Clear the timed-status CTs and start the death counter at 3, or at 0xff for
 * an immortal unit and for one with a save- or load-formation flag. */
static void init_timers(battle_unit_t* unit) {
    mem_zero(unit->status_ct, sizeof(unit->status_ct));
    if ((unit->team_flags & UNIT_TEAM_FLAG_IMMORTAL)
        || (unit->unit_flags & (UNIT_FLAG_SAVE_FORMATION | UNIT_FLAG_LOAD_FORMATION))) {
        unit->death_counter = 0xff;
    } else {
        unit->death_counter = 3;
    }
}

/* Apply Float and reconcile the unit's status flags and status CT. */
static void reconcile_statuses(battle_unit_t* unit) {
    s32 status;
    u8 immunity;

    if (unit->ability_flags.movement[2] & UNIT_MOVEMENT_SET_3_FLOAT) {
        unit->status_sets.innate[STATUS_BYTE_INDEX(STATUS_ID_FLOAT)] |= STATUS_BYTE_MASK(STATUS_ID_FLOAT);
    }

    for (status = 0; status < STATUS_BYTE_COUNT; status++) {
        /* The bytes need the immunity byte staged through a local; `&=` schedules differently. */
        immunity = unit->status_sets.immunity[status];
        immunity &= ~unit->status_sets.innate[status];
        unit->status_sets.immunity[status] = immunity;
        unit->status_sets.current[status] = unit->status_sets.innate[status] | unit->inflicted_status[status];
    }

    for (status = STATUS_ID_POISON; status < STATUS_COUNT; status++) {
        s32 status_byte = status / 8;
        s32 status_bit = status & 7;

        if ((unit->inflicted_status[status_byte] & (0x80 >> status_bit))
            && unit->status_ct[STATUS_CT_INDEX(status)] == 0) {
            status_set_ct(unit, status, 0);
        }
    }
}

/* refresh_stats with skip_status_check set: stats
 * are re-derived without the critical and status notifications. */
void battle_unit_refresh_formation_stats(battle_unit_t* unit) {
    refresh_stats(unit, 1, 0);
}

/* refresh_stats with both flags clear: stats are
 * re-derived and the status notifications run. */
void battle_unit_refresh_stats(battle_unit_t* unit) {
    refresh_stats(unit, 0, 0);
}

/* refresh_stats in its initializing form: the
 * inflicted statuses are seeded from the current ones and their CTs cleared.
 * Nothing in the tree calls it. */
static void init_battle_unit(battle_unit_t* unit) {
    refresh_stats(unit, 0, 1);
}

/* Re-derives the job-dependent stats (move/jump, equippable categories,
 * innate/immune/starting statuses, elemental affinity, R/S/M flags and
 * equipment bonuses), then reconciles the status bits.  `skip_status_check`
 * leaves the critical/status notifications alone; `initializing` seeds the
 * inflicted statuses from the current ones and clears their CTs. */
static void refresh_stats(battle_unit_t* unit, s32 skip_status_check, s32 initializing) {
    u8 saved_inflicted[STATUS_BYTE_COUNT];
    u8 saved_current[STATUS_BYTE_COUNT];
    s32 i;
    s32 status_id;
    s32 mask;
    s32 byte_index;
    s32 current_bit;
    s32 battle_unit_id = unit->battle_unit_id;
    s32 saved_bit;
    u8 formation_index;
    job_data_t* job;

    status_refresh_current(unit);
    for (i = 0; i < STATUS_BYTE_COUNT; i++) {
        saved_current[i] = unit->status_sets.current[i];
        saved_inflicted[i] = unit->inflicted_status[i];
    }
    job = &g_job_data_pointer[unit->job_id];
    unit->move = job->move;
    unit->jump = job->jump & JOB_JUMP_VALUE_MASK;
    copy_bytes_source_first(job->equipment_categories, unit->equipment_categories, sizeof(job->equipment_categories));
    copy_bytes_source_first(&job->status_sets, &unit->status_sets, sizeof(job->status_sets));
    copy_bytes_source_first(job->elemental_affinity, unit->elemental_affinity, sizeof(job->elemental_affinity));
    unit->elemental_affinity[ELEMENTAL_AFFINITY_STRENGTHEN] = 0;
    enable_rsm_flags(unit);
    apply_movement_bonuses(unit, 1);
    set_equipment_stats(unit);
    set_equipment_attributes(unit, 0);
    add_equippable_types(unit);

    for (i = 0; i < STATUS_BYTE_COUNT; i++) {
        if (initializing) {
            unit->inflicted_status[i] = unit->status_sets.current[i];
        } else {
            unit->inflicted_status[i] = saved_inflicted[i];
        }
    }

    formation_index = unit->formation_index;
    unit->formation_index = UNIT_FORMATION_INDEX_NONE;
    reconcile_statuses(unit);
    unit->formation_index = formation_index;
    status_refresh_current(unit);

    if (skip_status_check != 0) {
        return;
    }
    if (unit->max_hp / 5 >= unit->hp) {
        unit->inflicted_status[STATUS_BYTE_INDEX(STATUS_ID_CRITICAL)] |= STATUS_BYTE_MASK(STATUS_ID_CRITICAL);
    } else {
        unit->inflicted_status[STATUS_BYTE_INDEX(STATUS_ID_CRITICAL)] &= ~STATUS_BYTE_MASK(STATUS_ID_CRITICAL);
    }
    status_refresh_current(unit);

    for (i = 0, status_id = STATUS_HANDLER_INDEX(STATUS_ID_UNNAMED_00); i < STATUS_COUNT; i++, status_id++) {
        byte_index = i / 8;
        mask = 0x80 >> (i & 7);
        saved_bit = saved_current[byte_index] & mask;
        current_bit = unit->status_sets.current[byte_index] & mask;
        if (initializing != 0 || saved_bit != current_bit) {
            if (current_bit != 0) {
                if (initializing != 0) {
                    status_set_ct(unit, i, 0);
                }
                status_queue_display_flag_change_if_executing(status_id, STATUS_DISPLAY_CHANGE_ADD, battle_unit_id);
            } else {
                status_queue_display_flag_change_if_executing(status_id, STATUS_DISPLAY_CHANGE_REMOVE, battle_unit_id);
            }
        }
    }
}

/* Level up at 100 EXP: one level of growth, and EXP goes back to 0 (the excess
 * is lost). At level 99 EXP is held at 99 instead. Returns 1 when the level
 * rose. */
s32 battle_unit_try_level_up(battle_unit_t* unit) {
    u8 level;

    if (unit->experience < UNIT_LEVEL_UP_EXPERIENCE) {
        return 0;
    }

    level = unit->level;
    if (level >= UNIT_LEVEL_MAX) {
        unit->experience = UNIT_LEVEL_EXPERIENCE_MAX;
        return 0;
    }

    battle_unit_apply_level_growth(unit, 0);
    unit->experience = 0;
    unit->level = level + 1;
    return 1;
}

/* Raises a roster unit by `level_delta` levels (capped at 99), growing each
 * 24-bit raw stat by raw / (level + growth) per level, and returns the new
 * level.  The growth table is the job's stat_growths pairs. */
u32 party_unit_gain_levels(party_unit_t* party_unit, s32 level_delta) {
    u32 current_level = party_unit->level;
    u32 level = current_level + level_delta;
    job_stat_growth_t* growth_table;
    unit_raw_stat_t* raw_stats;
    s32 levels_to_gain;
    s32 level_index;
    s32 i;
    u32 raw;
    u32 divisor;

    raw_stats = party_unit->raw_stats;
    growth_table = g_job_data_pointer[party_unit->job_id].stat_growths;
    if (level > UNIT_LEVEL_MAX) {
        level = UNIT_LEVEL_MAX;
    }
    levels_to_gain = level - current_level;
    if (levels_to_gain <= 0) {
        return level;
    }
    for (level_index = 0; level_index < levels_to_gain; level_index++) {
        for (i = 0; i < UNIT_RAW_STAT_COUNT; i++) {
            level = party_unit->level;
            raw = raw_stats[i].low + (raw_stats[i].middle << 8) + (raw_stats[i].high << 16);
            if (growth_table[i].growth == 0) {
                divisor = level + 1;
            } else {
                divisor = level + growth_table[i].growth;
            }
            raw += raw / divisor;
            if (raw > 0xffffff) {
                raw = 0xffffff;
            }
            raw_stats[i].low = raw;
            raw_stats[i].middle = raw >> 8;
            raw_stats[i].high = raw >> 16;
        }
        party_unit->level++;
    }
    return party_unit->level;
}

/* Applies one level of growth (or its inverse for a level down) to each
 * 24-bit raw stat: raw +/- raw / (growth + level), a zero growth counting as
 * 1, capped at 0xffffff; then refreshes the derived stats and clamps HP/MP. */
void battle_unit_apply_level_growth(battle_unit_t* unit, s32 level_down) {
    unit_raw_stat_t* raw_stats = unit->raw_stats;
    job_stat_growth_t* growth = unit->stat_growths;
    u32 value;
    u32 divisor;
    s32 level = unit->level;
    u32 minimum_growth;
    s32 i;

    for (i = 0; i < UNIT_RAW_STAT_COUNT; i++) {
        divisor = growth[i].growth;
        value = raw_stats[i].low + (raw_stats[i].middle << 8) + (raw_stats[i].high << 16);
        minimum_growth = divisor;
        if (divisor == 0) {
            minimum_growth = 1;
        }
        divisor = minimum_growth + level;
        /* Drawn and discarded: each stat's growth consumes one random number. */
        rand();
        if (level_down) {
            value -= value / divisor;
        } else {
            value += value / divisor;
        }
        if (value > 0x00ffffff) {
            value = 0x00ffffff;
        }
        raw_stats[i].low = value;
        raw_stats[i].middle = value >> 8;
        raw_stats[i].high = value >> 16;
    }

    battle_unit_refresh_stats(unit);
    if (unit->hp > unit->max_hp) {
        unit->hp = unit->max_hp;
    }
    if (unit->mp > unit->max_mp) {
        unit->mp = unit->max_mp;
    }
}

/* Start a timed status's CT from g_status_effect_data, or clear it when
 * removing. For Dead, in either case, the death counter is set to 3, or to
 * 0xff for an immortal unit and for one with a save- or load-formation flag.
 * Returns -1 when Death Sentence is already counting, so a second one does not
 * restart it; otherwise 0. */
s32 status_set_ct(battle_unit_t* unit, s32 status_id, s32 removing) {
    u32 ct_index;
    s32 stored_index;

    if (status_id == STATUS_ID_DEAD) {
        if ((unit->team_flags & UNIT_TEAM_FLAG_IMMORTAL)
            || (unit->unit_flags & (UNIT_FLAG_SAVE_FORMATION | UNIT_FLAG_LOAD_FORMATION))) {
            unit->death_counter = 0xff;
        } else {
            unit->death_counter = 3;
        }
    }

    ct_index = STATUS_CT_INDEX(status_id);
    if (ct_index >= STATUS_TIMED_COUNT) {
        return 0;
    }
    /* The bytes need this signed copy: indexing with the unsigned test value is 4 bytes shorter. */
    stored_index = ct_index;
    if (removing) {
        unit->status_ct[stored_index] = 0;
        return 0;
    }
    if (stored_index == STATUS_CT_INDEX(STATUS_ID_DEATH_SENTENCE)
        && unit->status_ct[STATUS_CT_INDEX(STATUS_ID_DEATH_SENTENCE)] != 0) {
        return -1;
    }
    unit->status_ct[stored_index] = g_status_effect_data[status_id].ct;
    return 0;
}

/* job progress */

/* Compute a unit's unlocked-job bitset (Squire in bit 23, always set) from its packed job levels:
 * a job unlocks when every level nibble meets its g_job_unlock_requirements row. The other
 * sex's Bard or Dancer level counts as maxed for the check, then that job is masked out; a monster
 * unlocks nothing. */
u32 job_calculate_unlocks(const u8* packed_job_levels, u32 gender_flags) {
    u8 levels[UNIT_CAREER_JOB_COUNT];
    s32 unlock_bit;
    s32 unlocked;
    s32 job;
    s32 i;
    s32 j;
    s32 blocked;

    for (i = 0; i < UNIT_JOB_LEVEL_BYTE_COUNT; i++) {
        levels[i] = packed_job_levels[i];
    }
    if (gender_flags & UNIT_FLAG_FEMALE) {
        levels[UNIT_JOB_LEVEL_BYTE_INDEX_CALCULATOR_BARD] |= UNIT_JOB_LEVEL_LOW_NIBBLE_MASK;
    }
    if (gender_flags & UNIT_FLAG_MALE) {
        levels[UNIT_JOB_LEVEL_BYTE_INDEX_DANCER_MIME] |= UNIT_JOB_LEVEL_HIGH_NIBBLE_MASK;
    }
    if (gender_flags & UNIT_FLAG_MONSTER) {
        return 0;
    }

    unlock_bit = UNIT_UNLOCKED_JOB_SQUIRE;
    unlocked = UNIT_UNLOCKED_JOB_SQUIRE;
    for (job = 0; job < UNIT_CAREER_JOB_COUNT - 1; job++) {
        unlock_bit /= 2;
        blocked = 0;
        for (j = 0; j < UNIT_JOB_LEVEL_BYTE_COUNT; j++) {
            if ((g_job_unlock_requirements[job][j] & UNIT_JOB_LEVEL_HIGH_NIBBLE_MASK)
                > (levels[j] & UNIT_JOB_LEVEL_HIGH_NIBBLE_MASK)) {
                blocked = 1;
                break;
            }
            if ((g_job_unlock_requirements[job][j] & UNIT_JOB_LEVEL_LOW_NIBBLE_MASK)
                > (levels[j] & UNIT_JOB_LEVEL_LOW_NIBBLE_MASK)) {
                blocked = 1;
                break;
            }
        }
        if (!blocked) {
            unlocked |= unlock_bit;
        }
    }

    if (gender_flags & UNIT_FLAG_MALE) {
        unlocked &= UNIT_UNLOCKED_JOB_MASK & ~UNIT_UNLOCKED_JOB_DANCER;
    }
    if (gender_flags & UNIT_FLAG_FEMALE) {
        unlocked &= UNIT_UNLOCKED_JOB_MASK & ~UNIT_UNLOCKED_JOB_BARD;
    }
    return unlocked;
}

/* Awards proposition JP to a roster unit's current generic job (special jobs
 * use slot 0), recomputes the job level nibble and the unlocked-job bitset.
 * Returns -1 when the unit or JP amount is invalid. */
s32 job_add_proposition_jp(u32 party_index, s32 jp) {
    s32 slot;
    party_unit_t* party;
    u8 job;
    s32 total;
    s32 level;
    s32 levels;
    u8 level_byte;
    u16 total_jp;

    if (jp < 0) {
        return -1;
    }
    if (party_index >= PARTY_ROSTER_SLOT_COUNT) {
        return -1;
    }
    party = party_unit_get(party_index);
    if (party->party_id == PARTY_ID_NONE) {
        return -1;
    }
    if (party->gender_flags & UNIT_FLAG_MONSTER) {
        return -1;
    }
    job = party->job_id;
    if (job >= JOB_ID_GENERIC_FIRST && job <= JOB_ID_GENERIC_LAST) {
        slot = job - JOB_ID_GENERIC_FIRST;
    } else {
        slot = 0;
    }

    /* Each serialized JP entry is a little-endian byte pair. */
    total = party->career.job_points.current.entries[slot].low
        + (party->career.job_points.current.entries[slot].high << 8) + jp;
    if (total > UNIT_JOB_POINT_MAX) {
        total = UNIT_JOB_POINT_MAX;
    }
    party->career.job_points.current.entries[slot].low = total;
    party->career.job_points.current.entries[slot].high = total / 256;

    total = party->career.job_points.total.entries[slot].low + (party->career.job_points.total.entries[slot].high << 8)
        + jp;
    if (total > UNIT_JOB_POINT_MAX) {
        total = UNIT_JOB_POINT_MAX;
    }
    party->career.job_points.total.entries[slot].low = total;
    party->career.job_points.total.entries[slot].high = total / 256;
    total_jp = total;
    level = job_calculate_level(total_jp);

    levels = party->career.job_levels[slot / 2];
    level_byte = level;
    if (slot & 1) {
        levels = level + (levels & 0xF0);
    } else {
        levels = (levels & 0xF) | (level_byte << 4);
    }
    party->career.job_levels[slot / 2] = levels;

    job_store_unlocks(
        party->career.unlocked_jobs, job_calculate_unlocks(party->career.job_levels, party->gender_flags));
    return 0;
}

/* Store the low 24 bits of unlocked_jobs as three bytes, most significant first. */
void job_store_unlocks(u8 destination[UNIT_UNLOCKED_JOB_BYTE_COUNT], u32 unlocked_jobs) {
    *destination++ = unlocked_jobs >> 16;
    *destination++ = unlocked_jobs >> 8;
    *destination = unlocked_jobs;
}

/* Job level: how many of the eight thresholds in
 * g_job_jp_requirements_by_level the given JP has reached (0..8). */
u32 job_calculate_level(u16 job_jp) {
    s32 job_level = 0;
    s32 level;

    for (level = 0; level < UNIT_JOB_LEVEL_MAX; level++) {
        if (job_jp >= g_job_jp_requirements_by_level[level]) {
            job_level++;
        }
    }
    return job_level;
}

/* Pack each pair of job levels from the jobs' total JP: the first job of a pair in the high
 * nibble, the second in the low. */
static void calculate_job_levels_from_jp(
    const unit_job_point_table_t* unit_job_jp, u8 unit_job_levels[UNIT_JOB_LEVEL_BYTE_COUNT]) {
    s32 i;
    s32 level;

    for (i = 0; i < UNIT_JOB_LEVEL_BYTE_COUNT; i++) {
        level = job_calculate_level(unit_job_jp->values[i * UNIT_JOBS_PER_LEVEL_BYTE]) << 4;
        unit_job_levels[i] = level | job_calculate_level(unit_job_jp->values[i * UNIT_JOBS_PER_LEVEL_BYTE + 1]);
    }
}

/* unit state and helpers */

/* Clear the per-battle unit state: manual auto-battle with no target, CT 0, no active turn or
 * ability outcome, no charging ability (0xff), not mounted and no KOs. */
static void reset_battle_state(battle_unit_t* unit) {
    unit->auto_battle_setting = AI_AUTOBATTLE_MANUAL;
    unit->auto_battle_target = 0;
    unit->ct = 0;
    unit->has_turn = 0;
    unit->ability_outcome = 0;
    unit->charged_ability_ct = 0xff;
    unit->mount_info = 0;
    unit->ko_count = 0;
}

/* Raise a Speed of 0 to 1, optionally clear the war trophy and bonus money, and
 * initialize the unit's status data (init_statuses). */
void battle_unit_init_status_and_rewards(battle_unit_t* unit, s32 clear_rewards) {
    if (unit->attributes[UNIT_ATTRIBUTE_SPEED] == 0) {
        unit->attributes[UNIT_ATTRIBUTE_SPEED] = 1;
    }
    if (clear_rewards != 0) {
        unit->war_trophy = ITEM_ID_NOTHING;
        unit->bonus_money_modifier = 0;
    }
    init_statuses(unit);
}

/* The range byte of an ordinary ability's range record; 0 for an id from
 * ABILITY_ID_ITEM_FIRST up, which has no such record. Nothing in the tree
 * calls it. */
static u32 get_ability_range(u32 ability_id) {
    u16 index = ability_id;

    return index < ABILITY_ID_ITEM_FIRST ? g_ability_range_data[index].range : 0;
}

/* The area-of-effect byte of an ordinary ability's range record; 0 for an id from
 * ABILITY_ID_ITEM_FIRST up, which has no such record. Nothing in the tree calls
 * it. */
static u32 get_ability_aoe(u32 ability_id) {
    u16 index = ability_id;

    return index < ABILITY_ID_ITEM_FIRST ? g_ability_range_data[index].aoe : 0;
}

/* Resolve the unit's spritesheet and palette (resolve_sprite_identity), store both in
 * the unit and return the spritesheet id. */
u8 battle_unit_set_sprite_identity(battle_unit_t* unit, u8* palette) {
    u8 spritesheet = resolve_sprite_identity(unit, palette);

    unit->spritesheet_id = spritesheet;
    unit->job_portrait_palette = *palette;
    return spritesheet;
}

/* Roll 0..maximum-1 and compare it with threshold: returns 0 when the roll is
 * below threshold and 1 otherwise. An event tested with `== 0` therefore has
 * threshold-in-maximum odds. */
s32 random_roll_pass_fail(s32 maximum, s32 threshold) {
    s32 roll = rand() * maximum / 0x8000;

    return roll >= threshold;
}

/* Resolve a unit's character identity to a spritesheet id; *palette is 0 except
 * for a monster.
 *
 * An identity below 0x80 is its own spritesheet. The generic male and female
 * selectors give the job's sheet, 0x60 + (job - JOB_ID_SQUIRE) * 2 plus one for a
 * female, with Dancer and Mime counted one job lower. The monster selector
 * returns the spritesheet and palette already in the unit (from its job record).
 * Any higher identity gives job_id + 0x28. */
static u8 resolve_sprite_identity(const battle_unit_t* unit, u8* palette) {
    u8 job_id;
    u8 sprite_set;

    *palette = 0;
    job_id = unit->job_id;
    sprite_set = unit->character_identity;
    if (job_id == JOB_ID_DANCER || job_id == JOB_ID_MIME) {
        job_id--;
    }
    if (sprite_set < CHARACTER_IDENTITY_SELECTOR_FIRST) {
        return sprite_set;
    }
    if (sprite_set == CHARACTER_IDENTITY_GENERIC_MALE) {
        sprite_set = job_id * 2 - (JOB_ID_SQUIRE * 2 - CHARACTER_IDENTITY_FIXED_MALE_SQUIRE);
        return sprite_set;
    }
    if (sprite_set == CHARACTER_IDENTITY_GENERIC_FEMALE) {
        sprite_set = job_id * 2 - (JOB_ID_SQUIRE * 2 - CHARACTER_IDENTITY_FIXED_FEMALE_SQUIRE);
        return sprite_set;
    }
    if (sprite_set == CHARACTER_IDENTITY_MONSTER) {
        *palette = unit->job_portrait_palette;
        return unit->spritesheet_id;
    }
    sprite_set = job_id + 0x28;
    return sprite_set;
}

/* Return 1 when the unit currently has any status in one row of g_status_check_sets, else 0. */
s32 status_has_any_in_check_set(const battle_unit_t* unit, status_check_set_e status_set_index) {
    const u8* status_set = g_status_check_sets[0];
    s32 index = 0;

    status_set += status_set_index * STATUS_BYTE_COUNT;

    for (; index < STATUS_BYTE_COUNT; index++) {
        if (unit->status_sets.current[index] & status_set[index]) {
            return 1;
        }
    }
    return 0;
}

/* Return the learned-ability bits of one job slot of career.learned_abilities
 * (0 = base job) as a 24-bit value, first byte most significant. */
u32 ability_get_learned(const battle_unit_t* unit, u32 job_index) {
    return (unit->career.learned_abilities[job_index][0] << 16) + (unit->career.learned_abilities[job_index][1] << 8)
        | unit->career.learned_abilities[job_index][2];
}

/* Copy one action command record byte by byte. An aggregate assignment would
 * replace the retail byte-copy loop. */
void action_command_copy(const action_command_t* source, action_command_t* destination) {
    const u8* from = (const u8*)source;
    u8* to = (u8*)destination;
    u32 index;

    for (index = 0; index < sizeof(*destination); index++) {
        *to++ = *from++;
    }
}

/* A second native entry with the same copy loop as copy_bytes_source_first. */
void mem_copy_byte_data_source_first(const void* source, void* destination, int count) {
    const u8* src = source;
    u8* dst = destination;
    int i;

    for (i = 0; i < count; i++) {
        *dst++ = *src++;
    }
}

/* Count the copies of an item the player owns: the inventory stock plus every roster human's
 * equipped copies. With include_battle set, roster humans deployed in the battle are counted from
 * their battle records instead, along with every other non-Mime human that started on the blue
 * team. */
s32 item_get_total_quantity(u8 item_id, s32 include_battle) {
    s32 total = g_item_quantities[item_id];
    s32 i;
    s32 j;
    party_unit_t* party;
    battle_unit_t* unit;
    s32 deployed;
    s32 party_id;

    for (i = 0; i < PARTY_ROSTER_SLOT_COUNT; i++) {
        party = party_unit_get(i);
        party_id = party->party_id;
        if (party_id == PARTY_ID_NONE) {
            continue;
        }
        if (party->gender_flags & UNIT_FLAG_MONSTER) {
            continue;
        }
        if (include_battle != 0) {
            deployed = 0;
            for (j = 0; j < BATTLE_UNIT_SLOT_COUNT; j++) {
                unit = &g_battle_units[j];
                if (unit->existence != UNIT_EXISTENCE_NONE && !(unit->unit_flags & UNIT_FLAG_MONSTER)
                    && unit->formation_index == party_id) {
                    deployed = 1;
                    break;
                }
            }
            if (deployed != 0) {
                continue;
            }
        }
        for (j = 0; j < UNIT_EQUIPMENT_SLOT_COUNT; j++) {
            if (party->equipment[j] == item_id) {
                total++;
            }
        }
    }

    if (include_battle == 0) {
        return total;
    }

    for (i = 0; i < BATTLE_UNIT_SLOT_COUNT; i++) {
        unit = &g_battle_units[i];
        if (unit->existence != UNIT_EXISTENCE_NONE && !(unit->unit_flags & UNIT_FLAG_MONSTER)
            && !(unit->initial_team_flags & UNIT_TEAM_MASK) && unit->job_id != JOB_ID_MIME) {
            for (j = 0; j < UNIT_EQUIPMENT_SLOT_COUNT; j++) {
                if (unit->equipment[j] == item_id) {
                    total++;
                }
            }
        }
    }
    return total;
}

/* Copy the ENTD unit's map X and Y, elevation, facing and spell-quote bits, war trophy and bonus
 * money into the battle unit. */
void battle_unit_init_position_and_rewards(battle_unit_t* unit, const entd_unit_t* entd) {
    unit->x = entd->x;
    unit->position.y = entd->position.y;
    unit->position.higher_elevation = entd->position.higher_elevation;
    unit->position.facing = entd->position.facing;
    unit->position.spell_quote_skillsets = entd->position.spell_quote_skillsets;

    unit->war_trophy = entd->war_trophy;
    unit->bonus_money_modifier = entd->bonus_money_modifier;
}

/*
 * Return the highest-order status changed by an action. Bits 0-6 encode the
 * one-based status index, 0x80 marks removal, and 0x100 reflects flags_2 bit 3.
 */
s32 status_find_action_priority(const action_data_t* action) {
    s32 highest_order = -1;
    s32 result = 0;
    s32 status_index;
    u8 mask;
    s32 byte_index;
    u8 current_order;

    for (status_index = 0; status_index < STATUS_COUNT; status_index++) {
        byte_index = status_index / 8;
        mask = 0x80 >> (status_index & 7);
        if (action->status_changes.removal[byte_index] & mask) {
            current_order = g_status_effect_data[status_index].order;
            if (current_order > highest_order) {
                highest_order = current_order;
                result = status_index + 1 + STATUS_ACTION_RESULT_REMOVAL;
                if (g_status_effect_data[status_index].flags_2 & STATUS_EFFECT_FLAG_2_SCRIPT_FILTER_EXCLUDED) {
                    result
                        = status_index + 1 + STATUS_ACTION_RESULT_REMOVAL + STATUS_ACTION_RESULT_SCRIPT_FILTER_EXCLUDED;
                }
            }
        }
        if (action->status_changes.infliction[byte_index] & mask) {
            current_order = g_status_effect_data[status_index].order;
            if (current_order > highest_order) {
                highest_order = current_order;
                result = status_index + 1;
                if (g_status_effect_data[status_index].flags_2 & STATUS_EFFECT_FLAG_2_SCRIPT_FILTER_EXCLUDED) {
                    result = status_index + 1 + STATUS_ACTION_RESULT_SCRIPT_FILTER_EXCLUDED;
                }
            }
        }
    }
    return result;
}

/* Return the zodiac sign for a day-of-year birthday.
 *
 * Counts the sign boundaries at or before the day, then rotates the count
 * into zodiac order with (count + 9) % 12. */
static s32 calculate_zodiac_sign(u16 birthday) {
    s32 zodiac = 0;
    s32 i;

    for (i = 0; i < ZODIAC_SIGN_ORDINARY_COUNT; i++) {
        zodiac += birthday >= g_zodiac_day_limits[i];
    }
    zodiac = (zodiac + 9) % ZODIAC_SIGN_ORDINARY_COUNT;
    return (u16)zodiac;
}

/* Clear count bytes one at a time; a count of 0 or less clears nothing. */
void mem_zero(void* destination, s32 count) {
    u8* dst = destination;
    s32 index = 0;

    while (index < count) {
        *dst++ = 0;
        index++;
    }
}

/* Count a KO in the script variables: a unit that started on the blue team adds to
 * SCRIPT_VAR_CASUALTIES, any other unit to SCRIPT_VAR_INJURED; both stop at 9999. */
void battle_unit_record_casualty(const battle_unit_t* unit) {
    s32 id;
    s32 count;

    id = (unit->initial_team_flags & UNIT_TEAM_MASK) != UNIT_TEAM_BLUE ? SCRIPT_VAR_INJURED : SCRIPT_VAR_CASUALTIES;
    count = script_variable_get(id);
    if (count < EVENT_CASUALTY_COUNT_MAX) {
        count++;
    }
    script_variable_set(id, count);
}

/* Add, remove, or replace a status-set flag and refresh the unit's current status. */
void status_change_unit_flag(battle_unit_t* unit, s32 status_byte_index, u8 status_flag, s32 change_type) {
    u8 updated;

    /* An enum selector removes the native signed range test. */
    switch (change_type) {
    case STATUS_ADD:
        updated = unit->inflicted_status[status_byte_index] | status_flag;
        break;
    case STATUS_REMOVE:
        updated = unit->inflicted_status[status_byte_index] & ~status_flag;
        break;
    case STATUS_REPLACE:
        updated = status_flag;
        break;
    }

    unit->inflicted_status[status_byte_index] = updated;
    unit->status_sets.current[status_byte_index] = updated | unit->status_sets.innate[status_byte_index];
}

/* Recompute the current status set as innate | inflicted. */
void status_refresh_current(battle_unit_t* unit) {
    s32 status_set;

    for (status_set = 0; status_set < STATUS_BYTE_COUNT; status_set++) {
        unit->status_sets.current[status_set]
            = unit->status_sets.innate[status_set] | unit->inflicted_status[status_set];
    }
}

/* Charge time of the unit's last ability: the low seven bits of the ability
 * record's CT byte. */
void battle_unit_set_ability_ct(battle_unit_t* unit) {
    unit->ability_ct = g_ability_range_data[unit->action_command.ability_id].ct & 0x7f;
}

/* Make Charging, Jump, Defending or Performing the unit's only action status, or clear all four
 * with STATUS_ACTION_STATE_NONE, and enable or disable the special flags of each status that
 * changed. NONE and DEFENDING also clear the charging ability CT; PERFORMING sets it from the last
 * ability's CT. KEEP_PERFORMING keeps Performing if the unit has it and otherwise acts as NONE. */
void status_set_action_state(battle_unit_t* unit, u8 action_state) {
    u8 old_status = unit->status_sets.current[STATUS_BYTE_INDEX(STATUS_ID_CHARGING)];
    s32 battle_unit_id = unit->battle_unit_id;
    u8 status;
    u8 cleared;
    s32 status_id;
    u8 mask;
    u8 changed;

    if (action_state == STATUS_ACTION_STATE_KEEP_PERFORMING) {
        /* The Performing bit (0x01) shifted left 3 is PERFORMING (8); without it, NONE (0). */
        action_state = (old_status & STATUS_BYTE_MASK(STATUS_ID_PERFORMING)) << 3;
    }
    switch (action_state) {
    case STATUS_ACTION_STATE_NONE:
        status = 0;
        unit->charged_ability_ct = 0xff;
        break;
    case STATUS_ACTION_STATE_CHARGING:
        status = STATUS_BYTE_MASK(STATUS_ID_CHARGING);
        break;
    case STATUS_ACTION_STATE_JUMPING:
        status = STATUS_BYTE_MASK(STATUS_ID_JUMP);
        break;
    case STATUS_ACTION_STATE_DEFENDING:
        status = STATUS_BYTE_MASK(STATUS_ID_DEFENDING);
        unit->charged_ability_ct = 0xff;
        break;
    case STATUS_ACTION_STATE_PERFORMING:
        status = STATUS_BYTE_MASK(STATUS_ID_PERFORMING);
        battle_unit_set_ability_ct(unit);
        unit->charged_ability_ct = unit->ability_ct;
        break;
    }
    cleared = status
        ^ (STATUS_BYTE_MASK(STATUS_ID_CHARGING) | STATUS_BYTE_MASK(STATUS_ID_JUMP)
            | STATUS_BYTE_MASK(STATUS_ID_DEFENDING) | STATUS_BYTE_MASK(STATUS_ID_PERFORMING));
    status_change_unit_flag(unit, STATUS_BYTE_INDEX(STATUS_ID_CHARGING), status, STATUS_ADD);
    status_change_unit_flag(unit, STATUS_BYTE_INDEX(STATUS_ID_CHARGING), cleared, STATUS_REMOVE);

    changed = old_status ^ unit->status_sets.current[STATUS_BYTE_INDEX(STATUS_ID_CHARGING)];
    mask = STATUS_BYTE_MASK(STATUS_ID_CHARGING);
    for (status_id = STATUS_HANDLER_INDEX(STATUS_ID_CHARGING); status_id <= STATUS_HANDLER_INDEX(STATUS_ID_PERFORMING);
        status_id++) {
        if (changed & mask) {
            if (old_status & mask) {
                status_queue_display_flag_change_if_executing(status_id, STATUS_DISPLAY_CHANGE_REMOVE, battle_unit_id);
            } else {
                status_queue_display_flag_change_if_executing(status_id, STATUS_DISPLAY_CHANGE_ADD, battle_unit_id);
            }
        }
        mask >>= 1;
    }
}

/* Pass a BATTLE.BIN unit-setup error (system_battle_load_exception_e) to the empty
 * system_report_error hook as source 3. */
void system_handle_battle_load_exception(s32 value) {
    system_report_error(3, value);
}
