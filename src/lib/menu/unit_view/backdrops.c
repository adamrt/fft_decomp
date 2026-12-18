/* The two fading translucent letterbox panels of the event dialog overlay. */

#include "fft/gfx/gfx_primitive.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_list.h"
#include "fft/party/unit_panel.h"
#include "fft/sys/retail.h"
#include "fft/sys/thread.h"
#include "psx/libgpu.h"
#include "psx/types.h"

static menu_gradient_panel_prims_t s_menu_panel_backdrop_packets[2][2];

static s32 s_menu_panel_backdrop_packet_index[2] = { 0 };
static s32 s_menu_panel_backdrop_brightness[2] = { 0 };
static s32 s_menu_panel_backdrop_fade_work[2] = { 0 };
static s32 s_menu_panel_backdrop_state[2] = { 0 };

/* Build and submit the two translucent letterbox panels of the event dialogue
 * overlay.
 *
 * Banner tasks in slots 8 and 7 request a panel when display->position.x is zero;
 * display->position.y selects which of the two opens. Each panel fades its
 * gradient in by 12 per frame up to 120 and back out again, alternating
 * between two primitive buffers so the previous frame stays queued. The
 * EQUIP twin watches threads 13 and 14.
 *
 * Retail bug: a banner that thread_set_parameters(slot, 0, 0, 1) told to stop
 * still runs for a frame with a NULL record, so position.x is read from kernel
 * RAM address 0 (nonzero, so no panel opens).
 */
void unit_panel_draw_backdrops(void) {
    menu_gradient_panel_prims_t* prims;
    unit_panel_thread_t* display;
    unit_panel_thread_t* descriptor;
    s32 active = 0;
    s32 i;
    s32 j;
    s32 k;
    s32 flip;
    s16 y;

    if (menu_thread_is_running(THREAD_SCREEN_SLOT_UNIT_STATUS) != 0) {
        if (g_threads[THREAD_SCREEN_SLOT_UNIT_STATUS].task_id == THREAD_TASK_UNIT_STATUS_BANNER) {
            display = (unit_panel_thread_t*)g_threads[THREAD_SCREEN_SLOT_UNIT_STATUS].function_parameter_1;
            active = RETAIL_READS_NULL(display)->position.x == 0 ? 8 : 0;
        }
    }
    if (menu_thread_is_running(THREAD_SCREEN_SLOT_COMPARISON_STATUS) != 0) {
        if (g_threads[THREAD_SCREEN_SLOT_COMPARISON_STATUS].task_id == THREAD_TASK_UNIT_STATUS_BANNER) {
            descriptor = (unit_panel_thread_t*)g_threads[THREAD_SCREEN_SLOT_COMPARISON_STATUS].function_parameter_1;
            if (RETAIL_READS_NULL(descriptor)->position.x == 0) {
                active = 7;
                display = descriptor;
            }
        }
    }
    /* Both requests jump past the fade-out updates; an if/else-if/else form adds two instructions. */
    if (active != 0) {
        if ((display->position.y == 144) && !(display->flags & MENU_STATUS_PANEL_HIDDEN)) {
            s_menu_panel_backdrop_state[0] = MENU_INDICATOR_STATE_FADING_OUT;
            s_menu_panel_backdrop_state[1] = MENU_INDICATOR_STATE_FADING_IN;
            goto draw_panels;
        } else if ((display->position.y == 0) && !(display->flags & MENU_STATUS_PANEL_HIDDEN)) {
            s_menu_panel_backdrop_state[0] = MENU_INDICATOR_STATE_FADING_IN;
            s_menu_panel_backdrop_state[1] = MENU_INDICATOR_STATE_FADING_OUT;
            goto draw_panels;
        }
    }
    if (s_menu_panel_backdrop_state[0] == MENU_INDICATOR_STATE_FADING_IN) {
        s_menu_panel_backdrop_state[0] = MENU_INDICATOR_STATE_FADING_OUT;
    }
    if (s_menu_panel_backdrop_state[1] == MENU_INDICATOR_STATE_FADING_IN) {
        s_menu_panel_backdrop_state[1] = MENU_INDICATOR_STATE_FADING_OUT;
    }
draw_panels:
    for (i = 0; i < 2; i++) {
        flip = s_menu_panel_backdrop_packet_index[i] ^ 1;
        s_menu_panel_backdrop_packet_index[i] = flip;
        prims = &s_menu_panel_backdrop_packets[i][flip];
        SetDrawMode(&prims->draw_mode, 0, 0, GetTPage(0, 2, 960, 256), &g_menu_draw_area_template);
        SetTile(&prims->center);
        setRGB0(&prims->center, 0, 0, 0);
        SetSemiTrans(&prims->center, 1);
        y = 178;
        if (i == 0) {
            y = 35;
        }
        setXY0(&prims->center, 128, y);
        setWH(&prims->center, 256, 50);
        for (j = 0; j < 9; j++) {
            SetTile(&prims->top[j]);
            setRGB0(&prims->top[j], 0, 0, 0);
            SetSemiTrans(&prims->top[j], 1);
            y = 169;
            setWH(&prims->top[j], 256, 1);
            if (i == 0) {
                y = 26;
            }
            setXY0(&prims->top[j], 128, y + j);
            SetTile(&prims->bottom[j]);
            setRGB0(&prims->bottom[j], 0, 0, 0);
            SetSemiTrans(&prims->bottom[j], 1);
            y = 228;
            setWH(&prims->bottom[j], 256, 1);
            if (i == 0) {
                y = 85;
            }
            setXY0(&prims->bottom[j], 128, y + j);
        }
        if (s_menu_panel_backdrop_state[i] == MENU_INDICATOR_STATE_HIDDEN) {
            setRGB0(&prims->center, 0, 0, 0);
        } else {
            if (s_menu_panel_backdrop_state[i] == MENU_INDICATOR_STATE_FADING_IN) {
                if (s_menu_panel_backdrop_brightness[i] < 120) {
                    s_menu_panel_backdrop_brightness[i] += 12;
                }
            }
            if (s_menu_panel_backdrop_state[i] == MENU_INDICATOR_STATE_FADING_OUT) {
                if (s_menu_panel_backdrop_brightness[i] != 0) {
                    s_menu_panel_backdrop_brightness[i] -= 12;
                } else {
                    s_menu_panel_backdrop_state[i] = MENU_INDICATOR_STATE_HIDDEN;
                }
            }
            setRGB0(&prims->center, s_menu_panel_backdrop_brightness[i], s_menu_panel_backdrop_brightness[i],
                s_menu_panel_backdrop_brightness[i]);
            /* fade_work holds the edge brightness that steps down across the gradient. */
            s_menu_panel_backdrop_fade_work[i] = s_menu_panel_backdrop_brightness[i];
            for (j = 0; j < 9; j++) {
                if (s_menu_panel_backdrop_fade_work[i] != 0) {
                    s_menu_panel_backdrop_fade_work[i] -= 12;
                }
                k = 8 - j;
                setRGB0(&prims->top[k], s_menu_panel_backdrop_fade_work[i], s_menu_panel_backdrop_fade_work[i],
                    s_menu_panel_backdrop_fade_work[i]);
                setRGB0(&prims->bottom[j], s_menu_panel_backdrop_fade_work[i], s_menu_panel_backdrop_fade_work[i],
                    s_menu_panel_backdrop_fade_work[i]);
                gfx_draw_or_append_gpu_primitive(&prims->top[k]);
                gfx_draw_or_append_gpu_primitive(&prims->bottom[j]);
            }
            gfx_draw_or_append_gpu_primitive(&prims->center);
            gfx_draw_or_append_gpu_primitive(&prims->draw_mode);
        }
    }
}
