/* Appending a flat-colored menu rectangle to an ordering-table entry. */

#include "fft/gfx/gfx.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/menu/menu_gfx.h"
#include "fft/world/save.h"
#include "psx/libgpu.h"
#include "psx/types.h"

/* Takes the next TILE packet from the pool, fills it from the rectangle
 * (x moved 128 pixels right) and the RGB triple and links it into
 * ordering-table entry otag_index. */
void gfx_enqueue_tile(const RECT* rect, const rgb24_t* color, u8 semitrans, s32 otag_index) {
    TILE* tile = &g_menu_gfx_context->tiles[g_gfx_tile_count++];

    setRGB0(tile, color->r, color->g, color->b);
    SetSemiTrans(tile, semitrans);
    tile->x0 = rect->x + 128;
    tile->y0 = rect->y;
    tile->w = rect->w;
    tile->h = rect->h;
    addPrim(&g_menu_gfx_context->otag[otag_index], tile);
}
