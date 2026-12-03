/* Appending a textured menu quad, given by its four corners, to an ordering-table entry. */

#include "fft/gfx/gfx.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/menu/menu_gfx.h"
#include "fft/party/status_screen.h"
#include "psx/libgpu.h"
#include "psx/types.h"

/* Append a textured menu quad, given by its four corners, to ordering-table entry otag_index,
 * each x moved 128 pixels right. With `color` the quad is shaded with that color; otherwise
 * texture shading is disabled. */
void gfx_enqueue_textured_quad_corners(
    const textured_quad_source_t* source, const rgb24_t* color, s32 semitrans, s32 otag_index) {
    POLY_FT4* poly = &g_menu_gfx_context->textured_quads[g_menu_gfx_poly_ft4_count++];

    if (color != 0) {
        SetShadeTex(poly, 0);
        setRGB0(poly, color->r, color->g, color->b);
    } else {
        SetShadeTex(poly, 1);
    }
    SetSemiTrans(poly, semitrans);
    setXY4(poly, source->x0 + 128, source->y0, source->x1 + 128, source->y1, source->x2 + 128, source->y2,
        source->x3 + 128, source->y3);
    setUV4(poly, source->u0, source->v0, source->u1, source->v1, source->u2, source->v2, source->u3, source->v3);
    poly->clut = source->clut;
    poly->tpage = source->tpage;
    addPrim(&g_menu_gfx_context->otag[otag_index], poly);
}
