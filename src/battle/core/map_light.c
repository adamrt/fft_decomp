/* Save and adjust the battle map ambient light color. */

#include "fft/map/map_light.h"
#include "fft/gfx/gfx.h"
#include "psx/types.h"

static rgb24_t s_map_light_back_color_backup;

static rgb24_t s_map_light_back_color = { 128, 128, 128 };

/* Save the map's ambient (GTE back) color for map_light_restore_back_color. No retail code calls it. */
void map_light_save_back_color(void) {
    /* Component copies retain the original byte loads and separate addresses. */
    s_map_light_back_color_backup.r = s_map_light_back_color.r;
    s_map_light_back_color_backup.g = s_map_light_back_color.g;
    s_map_light_back_color_backup.b = s_map_light_back_color.b;
}

/* Reload the saved ambient color and load it into the GTE back color. No retail code calls it. */
void map_light_restore_back_color(void) {
    s_map_light_back_color.r = s_map_light_back_color_backup.r;
    s_map_light_back_color.g = s_map_light_back_color_backup.g;
    s_map_light_back_color.b = s_map_light_back_color_backup.b;
    map_light_dispatch_back_color_command(
        MAP_LIGHT_BACK_COLOR_SET, s_map_light_back_color.r, s_map_light_back_color.g, s_map_light_back_color.b);
}

/* The map's ambient color. No retail code calls it. */
rgb24_t* map_light_get_back_color(void) {
    return &s_map_light_back_color;
}

/* Set the map's ambient color and load it into the GTE back color; the GTE load is skipped while
 * the back color is disabled. No retail code calls it. */
void map_light_set_back_color(s32 red, s32 green, s32 blue) {
    s_map_light_back_color.r = red;
    s_map_light_back_color.g = green;
    s_map_light_back_color.b = blue;
    map_light_dispatch_back_color_command(
        MAP_LIGHT_BACK_COLOR_SET, s_map_light_back_color.r, s_map_light_back_color.g, s_map_light_back_color.b);
}

/* Add per-component deltas to the map ambient color and apply it. No retail
 * code calls it.
 *
 * The overflow test (`current + delta < current`) is done in int, so it never
 * fires for a positive delta (a component past 0xff wraps) and fires for every
 * negative one, setting the component to 0xff. The retail routine tests green
 * with red_delta. */
void map_light_adjust_back_color(s16 red_delta, s16 green_delta, s16 blue_delta) {
    if (s_map_light_back_color.r + red_delta < s_map_light_back_color.r) {
        s_map_light_back_color.r = 0xff;
    } else {
        s_map_light_back_color.r += red_delta;
    }
    if (s_map_light_back_color.g + red_delta < s_map_light_back_color.g) {
        s_map_light_back_color.g = 0xff;
    } else {
        s_map_light_back_color.g += green_delta;
    }
    if (s_map_light_back_color.b + blue_delta < s_map_light_back_color.b) {
        s_map_light_back_color.b = 0xff;
    } else {
        s_map_light_back_color.b += blue_delta;
    }
    map_light_dispatch_back_color_command(
        MAP_LIGHT_BACK_COLOR_SET, s_map_light_back_color.r, s_map_light_back_color.g, s_map_light_back_color.b);
}
