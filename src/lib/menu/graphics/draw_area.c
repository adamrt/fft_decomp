/* Queuing a drawing area primitive, moved to the back buffer when needed. */

#include "fft/menu/menu_gfx.h"
#include "fft/party/status_screen.h"
#include "psx/libgpu.h"
#include "psx/types.h"

/* Queue a drawing-area primitive, moving rect 240 lines down into the lower buffer while the
 * current draw environment is the upper one (y below 100). */
void menu_gfx_enqueue_draw_area(RECT* rect, s32 otag_index) {
    DR_AREA* area;

    if (g_menu_gfx_drawenv_y < 100) {
        rect->y += 240;
    }

    area = &g_menu_gfx_context->draw_areas[g_menu_gfx_draw_area_count++];
    SetDrawArea(area, rect);
    addPrim(&g_menu_gfx_context->otag[otag_index], area);
}
