/* Overlay screen fade state and steps. */

#include "fft/gfx/fade.h"
#include "fft/gfx/gfx.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_gfx.h"
#include "psx/libgpu.h"
#include "psx/types.h"

extern s16 g_gfx_fade_intensity;
extern RECT g_gfx_fade_rect;
extern rgb24_t g_gfx_fade_color;
static u8 s_gfx_decreasing_fade_active = 0;
static u8 s_gfx_increasing_fade_active = 0;

/* Return the active screen fades as bits: 1 while fading in (decreasing), 2 while fading out
 * (increasing), 0 when neither runs. */
s32 fade_menu_get_state(void) {
    return s_gfx_decreasing_fade_active + s_gfx_increasing_fade_active * 2;
}

/* Start the fade from intensity 0xf0 down to zero (the screen fades in). */
void fade_menu_start_in(void) {
    s_gfx_decreasing_fade_active = 1;
    g_gfx_fade_intensity = 0xf0;
}

/* Start the fade from intensity 0 up to full (the screen fades out). */
void fade_menu_start_out(void) {
    s_gfx_increasing_fade_active = 1;
    g_gfx_fade_intensity = 0;
}

/* Step the fade toward zero intensity by 8 per event-speed step and draw the
 * fade tile over the screen. Returns 0 on the call that reaches zero and
 * ends the fade, 1 otherwise (also when no fade is active). */
s32 fade_menu_update_in(void) {
    s32 result = 1;
    s32 speed = menu_get_event_speed();

    if (s_gfx_decreasing_fade_active != 0) {
        g_gfx_fade_intensity -= speed * 8;
        if (g_gfx_fade_intensity <= 0) {
            s_gfx_decreasing_fade_active = 0;
            result = 0;
        }
        menu_gfx_enqueue_draw_mode(0, 0, GetTPage(0, 2, 0x100, 0), 0, g_gfx_otag_count - 2);
        /* The block's color pointer is required by the bytes; direct stores differ. */
        {
            rgb24_t* color = &g_gfx_fade_color;

            color->b = g_gfx_fade_intensity;
            color->g = g_gfx_fade_intensity;
            color->r = g_gfx_fade_intensity;
            gfx_enqueue_tile(&g_gfx_fade_rect, color, 1, g_gfx_otag_count - 1);
        }
    }
    return result;
}

/* Step the fade to full intensity by 8 per event-speed step and draw the fade
 * tile over the screen. Returns 0 on the call that reaches 0xff and ends the
 * fade, 1 otherwise (also when no fade is active). */
s32 fade_menu_update_out(void) {
    u32 stack_padding[4]; /* never touched; keeps the original stack frame */
    s32 result = 1;
    s32 speed = menu_get_event_speed();

    if (s_gfx_increasing_fade_active != 0) {
        g_gfx_fade_intensity += speed * 8;
        if (g_gfx_fade_intensity >= 0x100) {
            result = 0;
            s_gfx_increasing_fade_active = 0;
            g_gfx_fade_intensity = 0xff;
        }
        menu_gfx_enqueue_draw_mode(0, 0, GetTPage(0, 2, 0x100, 0), 0, g_gfx_otag_count - 2);
        /* The block's color pointer is required by the bytes; direct stores differ. */
        {
            rgb24_t* color = &g_gfx_fade_color;

            color->b = g_gfx_fade_intensity;
            color->g = g_gfx_fade_intensity;
            color->r = g_gfx_fade_intensity;
            gfx_enqueue_tile(&g_gfx_fade_rect, color, 1, g_gfx_otag_count - 1);
        }
    }
    return result;
}
