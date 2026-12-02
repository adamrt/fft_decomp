/* The secondary-effect tables BATTLE links as their own data object, after the projectile code's data rather than
 * with the secondary-effect handlers: the spell-charge line, zodiac-poof and summon-ring parameters, and the
 * handler of each secondary effect function id. */

#include "fft/effect/effect_secondary.h"
#include "psx/types.h"

/* speed, spread_range, spread_offset, duration, radius, spawn_interval, (unused), max_trails, fade_row */
charge_params_t g_effect_charge_line_params[2] = {
    { 0, 512, 128, 32, 256, 2, 7, 10, 0 },
    { 0, 512, 128, 32, 256, 2, 1, 10, 0 },
};

// clang-format off
s16 g_effect_charge_line_direction_offsets[18] = {
     1,  0,
     1,  1,
     0,  1,
    -1,  1,
    -1,  0,
    -1, -1,
     0, -1,
     1, -1,
     1,  0,
};

u8 g_effect_charge_line_fade_levels[4 * EFFECT_CHARGE_LINE_FADE_STEPS] = {
      0,  25,  50,  75, 100, 125, 255,
      0,  42,  84, 126, 168, 210, 255,
    255, 125, 100,  75,  50,  25,   0,
    255, 210, 168, 126,  84,  42,   0,
};
// clang-format on

u8 g_effect_zodiac_poof_clut_indices[24]
    = { 10, 11, 12, 13, 14, 0, 0, 0, 5, 14, 4, 9, 10, 22, 14, 13, 3, 4, 16, 17, 17, 4, 15, 0 };

u8 g_effect_summon_ring_brightness[10] = { 128, 2, 6, 8, 10, 12, 16, 20, 24, 28 };

effect_secondary_callback_t g_effect_secondary_handlers[23] = {
    effect_secondary_none_handler,
    effect_secondary_arrow_arc_handler,
    effect_secondary_weapon_hit_handler,
    effect_secondary_golem_handler,
    effect_secondary_spell_charge_handler,
    effect_secondary_ending_handler,
    effect_secondary_red_orbs_handler,
    effect_secondary_unused_07_handler,
    effect_secondary_fall_dust_handler,
    effect_secondary_splash_handler,
    effect_secondary_unused_0a_handler,
    effect_secondary_unused_0b_handler,
    effect_secondary_trap_handler,
    effect_secondary_level_up_handler,
    effect_secondary_unused_0e_handler,
    effect_secondary_death_poof_handler,
    effect_secondary_unused_10_handler,
    effect_secondary_zodiac_poof_handler,
    effect_secondary_reflect_handler,
    effect_secondary_teleport_handler,
    effect_secondary_linear_projectile_handler,
    effect_secondary_equip_break_handler,
    effect_secondary_summon_charge_handler,
};
