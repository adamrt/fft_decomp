#ifndef EFFECT_SECONDARY_H
#define EFFECT_SECONDARY_H

/* BATTLE secondary effects: their records, animations, handlers, particle groups and effect slots. */

#include "fft/effect/effect.h"
#include "fft/effect/effect_file.h"
#include "fft/game/battle_unit.h"
#include "fft/gfx/gfx.h"
#include "psx/libgpu.h"
#include "psx/libgte.h"
#include "psx/types.h"

/* secondary effects */
/* Sixteen secondary effects and 32 billboard slots; each pool adds record zero as its chain sentinel. */
enum {
    EFFECT_SECONDARY_SLOT_COUNT = 16,
    EFFECT_SECONDARY_RECORD_COUNT = EFFECT_SECONDARY_SLOT_COUNT + 1,
    EFFECT_SLOT_COUNT = 32,
    EFFECT_SLOT_RECORD_COUNT = EFFECT_SLOT_COUNT + 1
};

/* The stage a secondary effect's handler runs (effect_secondary_data_t.phase). */
typedef enum effect_secondary_phase {
    EFFECT_SECONDARY_PHASE_ENDED = 0, /* the slot is free */
    EFFECT_SECONDARY_PHASE_INITIALIZING = 1,
    EFFECT_SECONDARY_PHASE_EXECUTING = 2,
    EFFECT_SECONDARY_PHASE_FINALIZING = 3
} effect_secondary_phase_e;

/* One running secondary effect: a 0x54-byte record of
 * g_effect_secondary_data, ids 1-16 with record 0 the
 * sentinel. The secondary effects are the ones resident in BATTLE.BIN (weapon
 * hits, projectiles, the charges, the level-up and so on): each is an
 * animation id run by its handler of g_effect_secondary_handlers
 * through the phases of effect_secondary_phase_e. Records chain by id.
 * The particles a handler draws are effect slots (effect_slot_t), a
 * separate pool, whose ids it keeps in slot_ids or in its own state. */
typedef struct effect_secondary_data {
    u8 previous_slot_id; /* 0x00; the record before it on the active chain, or the next free record */
    u8 next_slot_id;     /* 0x01 */
    u8 own_slot_id;      /* 0x02; index of this record in g_effect_secondary_data */
    u8 function_id;      /* 0x03; index of its handler in g_effect_secondary_handlers */
    u16 animation_id;    /* 0x04; effect_secondary_animation_id_e */
    /* 0x06; the animation's own: the charge's element mask, then its effect_element_index_e; the
     * weapon hit's element index; the caster's sprite palette; the frames a reflect shield stays */
    u16 parameter;
    effect_secondary_phase_e phase; /* 0x08 */
    s16 timer;                      /* 0x0c; frames the handler has run */
    u8 _unused_0e[2];
    effect_target_t caster; /* 0x10; copied from the init record's caster */
    union {
        effect_target_t record; /* from the init record's target */
        struct {
            s16 _unused_00;
            s16 x; /* 0x1c; fall-dust position, 1/16 of the real coordinate */
            s16 z; /* 0x1e */
            s16 y; /* 0x20 */
        } position;
    } target;           /* 0x1a */
    s32 used_weapon_id; /* 0x24; init record used_weapon_id */
    s32 target_count;   /* 0x28; init record target_count (projectile setup) */
    /* 0x2c; live effect slots of its particle group: spawn_particle_group counts them up and
     * update_particle_group down; the handlers finish at 0. */
    s16 active_count;
    s16 finish_timer;               /* 0x2e; counts frames after the last slot finished */
    u8 slot_ids[EFFECT_SLOT_COUNT]; /* 0x30; its effect slots, 0 for none; cleared when the record is allocated */
    void* allocation;               /* 0x50; the handler's work block; freed when the record is removed */
} effect_secondary_data_t;
typedef char effect_secondary_data_size_must_be_84[(sizeof(effect_secondary_data_t) == 84) ? 1 : -1];

/* The secondary record pool and the tail of its active chain. */
extern effect_secondary_data_t g_effect_secondary_data[EFFECT_SECONDARY_RECORD_COUNT];
extern u16 g_effect_secondary_active_tail;
extern effect_secondary_data_t* g_effect_secondary_current;

/* Set by effect_secondary_update each frame: the ordering table the secondary effects add their primitives to, and
 * the display buffer (0 or 1) whose primitives they fill. */
extern u32* g_effect_polygon_depth_data;
extern s32 g_effect_buffer_index;

s32 effect_secondary_init_animation(s32 animation_id, s32 parameter, const effect_context_t* source);
s32 effect_secondary_update(void);
effect_secondary_phase_e effect_secondary_get_phase(u8 secondary_id);
void effect_secondary_finalize(u8 secondary_id);
s32 effect_secondary_init_ending(void);
void effect_secondary_remove(u8 id);

/* animations */
/* Index into g_effect_secondary_animations: the secondary effects resident in BATTLE.BIN. Those
 * the code does not start by number come from two tables: the weapon type's projectile
 * (g_weapon_projectile_animations) and the ability's charge animation set
 * (g_effect_secondary_by_charge_animation). */
typedef enum effect_secondary_animation_id {
    EFFECT_SECONDARY_ANIMATION_NONE = 0,
    EFFECT_SECONDARY_ANIMATION_BOW_ARROW = 1,       /* bows: the arrow model on an arc */
    EFFECT_SECONDARY_ANIMATION_SPELL_CHARGE = 2,    /* charge animation set 1 */
    EFFECT_SECONDARY_ANIMATION_CROSSBOW_BOLT = 3,   /* crossbows: the arrow model on a straight line */
    EFFECT_SECONDARY_ANIMATION_SPELL_CHARGE_04 = 4, /* the charge with parameter row 1; no table names it */
    EFFECT_SECONDARY_ANIMATION_SUMMON_CHARGE = 5,   /* charge animation set 2 */
    EFFECT_SECONDARY_ANIMATION_THROWN_STONE = 6,
    EFFECT_SECONDARY_ANIMATION_WEAPON_HIT = 7,
    EFFECT_SECONDARY_ANIMATION_WEAPON_HIT_08 = 8, /* the weapon hit handler again; nothing starts it */
    EFFECT_SECONDARY_ANIMATION_FALL_DUST = 9,
    EFFECT_SECONDARY_ANIMATION_REFLECT = 10,
    EFFECT_SECONDARY_ANIMATION_ZODIAC_POOF = 11,
    EFFECT_SECONDARY_ANIMATION_DEATH_SMOKE = 12,
    EFFECT_SECONDARY_ANIMATION_LEVEL_UP = 13,
    EFFECT_SECONDARY_ANIMATION_TRAP = 14,
    EFFECT_SECONDARY_ANIMATION_SPLASH = 15,
    EFFECT_SECONDARY_ANIMATION_THROWN_ITEM = 16, /* Item and Throw: the item's graphic or the shuriken model */
    EFFECT_SECONDARY_ANIMATION_RED_ORBS = 17,    /* the Charge abilities and Accumulate */
    EFFECT_SECONDARY_ANIMATION_EQUIP_BREAK = 18, /* abilities 0x8a-0x91 */
    EFFECT_SECONDARY_ANIMATION_TELEPORT = 19,
    EFFECT_SECONDARY_ANIMATION_GOLEM = 20,
    /* the null handler */
    EFFECT_SECONDARY_ANIMATION_ENDING = 21
} effect_secondary_animation_id_e;

enum { EFFECT_SECONDARY_ANIMATION_COUNT = 22 };

/* Resident animation table: handler id and that handler's parameter. */
typedef struct effect_secondary_animation {
    u8 function_id; /* 0x00 */
    u8 _padding_01; /* 0x01; aligns parameter */
    /* 0x02; the projectile handlers: effect_model_e in the low byte, or
     * EFFECT_SECONDARY_PARAMETER_ITEM_GRAPHIC; the charge handler: its parameter row */
    s16 parameter;
} effect_secondary_animation_t;
typedef char effect_secondary_animation_size_must_be_4[(sizeof(effect_secondary_animation_t) == 4) ? 1 : -1];

/* The secondary animation parameter that makes the projectile handler draw the thrown item's own
 * graphic instead of a model. */
enum { EFFECT_SECONDARY_PARAMETER_ITEM_GRAPHIC = -1 };

/* Secondary animation parameters and particle resources. */
extern effect_secondary_animation_t g_effect_secondary_animations[EFFECT_SECONDARY_ANIMATION_COUNT];

/* elements */
/* What effect_get_element_index makes of an element mask: the position of its first element in
 * g_effect_element_masks, 0 for no element. It picks the CLUT of the weapon hit and
 * spell charge particles and the effect of a thrown ball. */
typedef enum effect_element_index {
    EFFECT_ELEMENT_INDEX_NONE = 0,
    EFFECT_ELEMENT_INDEX_FIRE = 1,
    EFFECT_ELEMENT_INDEX_WATER = 2,
    EFFECT_ELEMENT_INDEX_EARTH = 3,
    EFFECT_ELEMENT_INDEX_WIND = 4,
    EFFECT_ELEMENT_INDEX_HOLY = 5,
    EFFECT_ELEMENT_INDEX_DARK = 6,
    EFFECT_ELEMENT_INDEX_ICE = 7,
    EFFECT_ELEMENT_INDEX_LIGHTNING = 8,
    EFFECT_ELEMENT_INDEX_COUNT = 9
} effect_element_index_e;

s32 effect_get_element_index(s32 elements);

/* particle groups */
/* One particle group of the secondary effects: a 0x2e-byte record of
 * s_secondary_particle_configs. Its leading bytes schedule the
 * group's effect slots (spawn_particle_group); the rest is a fixed
 * emitter, from which effect_slot_init_motion draws each slot's
 * motion as the effect file emitter does a particle's. */
typedef struct effect_emitter_values {
    u8 animation_id;        /* 0x00; secondary groups: index into g_effect_secondary_particle_animation_data */
    u8 _unused_01;          /* 0x01 */
    u8 spawn_start_frame;   /* 0x02; secondary groups */
    u8 spawn_end_frame;     /* 0x03; secondary groups */
    u8 count;               /* 0x04; secondary groups: slots the group owns */
    u8 _unused_05;          /* 0x05 */
    u16 anchor_flags;       /* 0x06; effect_emitter_origin_e: CASTER and TARGET are honored */
    u16 motion_flags;       /* 0x08; effect_emitter_velocity_e */
    vec3s16_t position;     /* 0x0a */
    vec3s16_t spread;       /* 0x10 */
    vec3s16_t angle;        /* 0x16 */
    vec3s16_t angle_spread; /* 0x1c */
    ranges16_t weight;      /* 0x22 */
    s16 speed_min;          /* 0x26; Q9 */
    s16 speed_max;          /* 0x28; Q9 */
    u8 spawns_per_frame;    /* 0x2a; secondary groups: slots one frame may start */
    u8 _unused_2b;          /* 0x2b */
    s8 lifetime_min;        /* 0x2c */
    s8 lifetime_max;        /* 0x2d */
} effect_emitter_values_t;
typedef char effect_emitter_values_size_must_be_46[(sizeof(effect_emitter_values_t) == 46) ? 1 : -1];

/* The inertia threshold every secondary effect handler runs its slots under, with a gravity of
 * (0, ONE, 0); an effect file's script sets its own pair (opcode 27). */
enum { EFFECT_SECONDARY_INERTIA_THRESHOLD = 560 };

s32 effect_slot_init_motion(const effect_emitter_values_t* values, effect_motion_t* motion);

/* effect slots */
/* One playback step of the animation script referenced by an effect slot:
 * a hold count and the frame id written to the slot. */
typedef struct effect_anim_step {
    u8 hold;  /* 0x00 */
    u8 frame; /* 0x01 */
} effect_anim_step_t;
typedef char effect_anim_step_size_must_be_2[sizeof(effect_anim_step_t) == 2 ? 1 : -1];

typedef struct effect_anim_script {
    s16 count;                  /* 0x00 */
    effect_anim_step_t step[0]; /* 0x02; count steps follow */
} effect_anim_script_t;
typedef char effect_anim_script_size_must_be_2[sizeof(effect_anim_script_t) == 2 ? 1 : -1];

/* 0xcc-byte effect slots of g_effect_slots, chained through the leading next/prev
 * byte pair; slot 0 is the null sentinel. g_effect_slot_active_head heads the active chain
 * and g_effect_slot_free_head the free chain. RGB and the frame byte
 * are copied together by the billboard renderer; init_slot_particle_animation resets
 * the color and writes the 16-bit values at 0x88 and 0x8e. */
typedef struct effect_slot {
    u8 next;                            /* 0x00 */
    u8 prev;                            /* 0x01 */
    u8 _padding_02[2];                  /* aligns modes */
    DR_MODE modes[2][2];                /* 0x04; two draw modes per buffer */
    POLY_FT4 quads[2];                  /* 0x34; one quad per buffer */
    rgb24_t color;                      /* 0x84 */
    u8 frame;                           /* 0x87 */
    u16 clut;                           /* 0x88 */
    s16 step_index;                     /* 0x8a */
    s16 hold;                           /* 0x8c */
    s16 angle;                          /* 0x8e; billboard quad rotation */
    const effect_anim_script_t* script; /* 0x90 */
    s16 life;                           /* 0x94: negative runs until the script wraps */
    u8 _padding_96[0x02];               /* aligns motion */
    effect_motion_t motion;             /* 0x98 */
} effect_slot_t;
typedef char effect_slot_size_must_be_204[sizeof(effect_slot_t) == 204 ? 1 : -1];

extern effect_slot_t g_effect_slots[EFFECT_SLOT_RECORD_COUNT];
extern effect_sprite_section_t g_effect_secondary_particle_frame_data;

s32 effect_slot_update(s32 id);
void effect_slot_free(u8 id);
s32 effect_slot_alloc(void);

/* starting secondary effects */
s32 effect_secondary_init_projectile(s32 animation, const effect_context_t* source);
s32 effect_secondary_init_weapon_hit(s32 elements, const effect_context_t* source, s32 unused_is_bow);
void effect_secondary_build_self_context(map_unit_t* unit, effect_context_t* effect);
void effect_secondary_start_weapon_hit(map_unit_t* unit, s32 is_bow);
void effect_secondary_start_projectile(map_unit_t* unit);
void effect_secondary_start_zodiac_poof(map_unit_t* unit);
void effect_secondary_start_death_smoke(map_unit_t* unit);
void effect_secondary_start_level_up(map_unit_t* unit);
void effect_secondary_start_trap(map_unit_t* unit);
void effect_secondary_start_splash(map_unit_t* unit);
void effect_secondary_start_fall_dust(map_unit_t* unit);
void effect_secondary_start_teleport(map_unit_t* unit);
s32 effect_secondary_map_unit_start_teleport(u32 map_unit_id);

/* secondary effect tables */
/* A secondary effect's handler, run once a frame for its slot; selected by function_id. */
typedef s32 (*effect_secondary_callback_t)(void);

/* One 14-byte parameter row for the spell-charge secondary effect. */
typedef struct charge_params {
    s16 speed;
    s16 spread_range;
    s16 spread_offset;
    s16 duration;
    s16 radius;
    u8 spawn_interval;
    u8 _unused_0b;
    u8 max_trails;
    u8 fade_row;
} charge_params_t;
typedef char charge_params_size_must_be_14[sizeof(charge_params_t) == 14 ? 1 : -1];

/* g_effect_charge_line_fade_levels holds rows of seven fade steps,
 * indexed flat (row * 7 + step) as the original does. */
enum { EFFECT_CHARGE_LINE_FADE_STEPS = 7 };

extern charge_params_t g_effect_charge_line_params[2];

/* Interleaved x/y offsets for eight direction sectors, then the first pair again. */
extern s16 g_effect_charge_line_direction_offsets[18];
extern u8 g_effect_charge_line_fade_levels[4 * EFFECT_CHARGE_LINE_FADE_STEPS];

/* CLUT of the zodiac poof's particles, an index in the weapons row, for each
 * sprite palette (the secondary effect's parameter). */
extern u8 g_effect_zodiac_poof_clut_indices[24];

/* Brightness (out of 128) of each of a summon-charge ring's ten slots, newest point first. */
extern u8 g_effect_summon_ring_brightness[10];

extern effect_secondary_callback_t g_effect_secondary_handlers[23];

s32 effect_secondary_none_handler(void);
s32 effect_secondary_arrow_arc_handler(void);
s32 effect_secondary_weapon_hit_handler(void);
s32 effect_secondary_golem_handler(void);
s32 effect_secondary_spell_charge_handler(void);
s32 effect_secondary_ending_handler(void);
s32 effect_secondary_red_orbs_handler(void);
s32 effect_secondary_unused_07_handler(void);
s32 effect_secondary_fall_dust_handler(void);
s32 effect_secondary_splash_handler(void);
s32 effect_secondary_unused_0a_handler(void);
s32 effect_secondary_unused_0b_handler(void);
s32 effect_secondary_trap_handler(void);
s32 effect_secondary_level_up_handler(void);
s32 effect_secondary_unused_0e_handler(void);
s32 effect_secondary_death_poof_handler(void);
s32 effect_secondary_unused_10_handler(void);
s32 effect_secondary_zodiac_poof_handler(void);
s32 effect_secondary_reflect_handler(void);
s32 effect_secondary_teleport_handler(void);
s32 effect_secondary_linear_projectile_handler(void);
s32 effect_secondary_equip_break_handler(void);
s32 effect_secondary_summon_charge_handler(void);

#endif
