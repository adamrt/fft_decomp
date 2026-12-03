#ifndef CRYSTAL_H
#define CRYSTAL_H

/* The crystal or treasure chest a fallen unit leaves: what picking it up yields, the panel that offers the choice, and
 * applying the choice. */

#include "fft/game/battle_unit.h"
#include "psx/types.h"

/* pickup result */
/* crystal_pickup_result_t.result. BATTLE leaves NONE, TREASURE or CRYSTAL, the last with LEARNED added when
 * the mover learned abilities from the crystal; the crystal pickup panels also handle NOTHING and a lone LEARNED. */
typedef enum crystal_pickup_kind {
    CRYSTAL_PICKUP_NONE = -1, /* no crystal or treasure on the tile */
    CRYSTAL_PICKUP_NOTHING = 0,
    CRYSTAL_PICKUP_LEARNED = 0x1,
    CRYSTAL_PICKUP_CRYSTAL = 0x2,
    CRYSTAL_PICKUP_TREASURE = 0x4
} crystal_pickup_kind_e;

/* Crystal/treasure pickup result (g_crystal_pickup_result) that crystal_pickup_build_result
 * builds on the main thread stack and returns; each program keeps the pointer in g_crystal_pickup_context. The
 * crystal pickup panels pick their variant from `result` and show `treasure_item`. */
typedef struct crystal_pickup_result {
    s32 result;                 /* 0x00; crystal_pickup_kind_e */
    u8 _unused_04[0x14];        /* 0x04 */
    u8 learned[19][3];          /* 0x18 */
    u8 unit_index;              /* 0x51 */
    u8 treasure_item;           /* 0x52; the roster/item id the panels show */
    u8 learned_abilities[0x40]; /* 0x53 */
} crystal_pickup_result_t;
typedef char crystal_pickup_result_size_must_be_148[sizeof(crystal_pickup_result_t) == 148 ? 1 : -1];

/* The choices crystal_pickup_apply_choice applies, as flags; the pickup panel resolves to one of
 * them (g_crystal_pickup_action). */
typedef enum crystal_pickup_choice_flag {
    CRYSTAL_PICKUP_CHOICE_NONE = 0x0, /* nothing found, or the menus closed without a choice */
    CRYSTAL_PICKUP_CHOICE_LEARN_ABILITIES = 0x1,
    CRYSTAL_PICKUP_CHOICE_RESTORE_HP_MP = 0x2,
    CRYSTAL_PICKUP_CHOICE_TAKE_TREASURE = 0x4 /* add the treasure's item instead */
} crystal_pickup_choice_flag_e;

extern crystal_pickup_result_t* g_crystal_pickup_context;

crystal_pickup_result_t* crystal_pickup_build_result(battle_unit_t* mover);
s32 crystal_pickup_apply_choice(battle_unit_t* unit, s32 flags);

/* Runs crystal_pickup_build_result for the unit on the main stack, keeps the result in
 * g_crystal_pickup_context and returns the treasure item when there is one, otherwise -1. */
s32 crystal_pickup_resolve(s32 battle_unit_id);

/* pickup panel */
/* The crystal_pickup_choice_flag_e the panel resolves to, and the treasure item. */
extern s32 g_crystal_pickup_action;
extern s32 g_crystal_pickup_item;

void crystal_pickup_panel_thread(void);

/* Runs the crystal/treasure result panel and its list and choice threads. */
void crystal_pickup_run_menus(void);

#endif
