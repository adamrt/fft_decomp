#ifndef ELEMENT_H
#define ELEMENT_H

/* Elements: the element bits of abilities, weapons, items and jobs, and the order of a unit's affinity sets. */

/* elements */
/* Element bits shared by abilities, equipment, jobs and unit affinity sets. */
typedef enum element_flags {
    ELEMENT_DARK = 0x01,
    ELEMENT_HOLY = 0x02,
    ELEMENT_WATER = 0x04,
    ELEMENT_EARTH = 0x08,
    ELEMENT_WIND = 0x10,
    ELEMENT_ICE = 0x20,
    ELEMENT_LIGHTNING = 0x40,
    ELEMENT_FIRE = 0x80
} element_flags_e;

/* affinities */
/* Shared ordering for job, item-attribute and battle unit affinity arrays,
 * each entry a set of element_flags_e. Job records contain only the first four
 * entries; item and battle unit records also contain Strengthen. */
typedef enum elemental_affinity_index {
    ELEMENTAL_AFFINITY_ABSORB = 0,
    ELEMENTAL_AFFINITY_NULLIFY = 1,
    ELEMENTAL_AFFINITY_HALF = 2,
    ELEMENTAL_AFFINITY_WEAK = 3,
    ELEMENTAL_AFFINITY_STRENGTHEN = 4
} elemental_affinity_index_e;

enum { ELEMENTAL_AFFINITY_COUNT = 5, ELEMENTAL_AFFINITY_JOB_COUNT = 4 };

#endif
