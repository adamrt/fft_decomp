#ifndef UNIT_RAW_STAT_H
#define UNIT_RAW_STAT_H

/* Raw stats: the order of a unit's five raw stats, which job growth pairs share, and their 24-bit save format. */

#include "psx/types.h"

/* Five 24-bit raw values serialized in HP, MP, Speed, PA, MA order. */
typedef enum unit_raw_stat_index {
    UNIT_RAW_STAT_HP = 0,
    UNIT_RAW_STAT_MP = 1,
    UNIT_RAW_STAT_SPEED = 2,
    UNIT_RAW_STAT_PHYSICAL_ATTACK = 3,
    UNIT_RAW_STAT_MAGIC_ATTACK = 4,
    UNIT_RAW_STAT_COUNT = 5
} unit_raw_stat_index_e;

/* The save format stores each unsigned 24-bit value in three bytes. */
typedef struct unit_raw_stat {
    u8 low;
    u8 middle;
    u8 high;
} unit_raw_stat_t;
typedef char unit_raw_stat_size_must_be_3[(sizeof(unit_raw_stat_t) == 3) ? 1 : -1];

/* HP, MP, speed, physical attack and magic attack in UNIT_RAW_STAT_* order.
 * Generation, growth and derived-stat calculation select all five entries by index;
 * saved and battle units copy the complete record. */
typedef unit_raw_stat_t unit_raw_stats_t[UNIT_RAW_STAT_COUNT];
typedef char unit_raw_stats_size_must_be_15[(sizeof(unit_raw_stats_t) == 15) ? 1 : -1];

#endif
