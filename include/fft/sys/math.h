#ifndef MATH_H
#define MATH_H

/* Math helpers: the random number generator and small vector and fixed-point helpers. */

#include "psx/libc.h"
#include "psx/libgte.h"
#include "psx/types.h"

/* random numbers */
/* Includes the lower bound and excludes the upper, in either argument order;
 * equal bounds return that value without drawing a random number. Spelled
 * with rand() first, unlike the effect ribbon's local RAND_BETWEEN. */
#define RANDOM_BETWEEN(min, max)                                                                                       \
    ((min) == (max) ? (min) : (max) < (min) ? rand() % ((min) - (max)) + (max) : rand() % ((max) - (min)) + (min))

/* Zero means the roll is below threshold; one means it failed. */
s32 random_roll_pass_fail(s32 maximum, s32 threshold);

/* vectors */
/* Resident coordinate setters for the SDK's short and full-width vectors. */
void vector_set_short(SVECTOR* vector, s32 x, s32 y, s32 z);
void vector_set_long(VECTOR* vector, s32 x, s32 y, s32 z);

/* fixed-point math */
/* Hand-written (src/lib/math.s): a 64-round signed divide of a 64-bit product and a Q12 product difference. Both set
 * g_math_overflow when the result leaves 32 bits; QUIRKS.md records their carry bugs. */
extern s32 g_math_overflow;
s32 math_mul_div_s64(s32 a, s32 b, s32 c);
s32 math_cross_product_q12(s32 a, s32 b, s32 c, s32 d);

#endif
