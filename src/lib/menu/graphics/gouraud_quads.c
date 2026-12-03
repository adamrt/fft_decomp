/* Appending a four-color menu quad to an ordering-table entry. */

#include "fft/gfx/gfx.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/menu/menu_gfx.h"
#include "psx/libgpu.h"
#include "psx/types.h"

/* Append a four-color menu quad to ordering-table entry otag_index: `corners` holds the four
 * corners, each x moved 128 pixels right, and `color` their four RGB triples. */
void gfx_enqueue_gouraud_quad(const upoint16_t* corners, const rgb24_t* color, s32 semitrans, s32 otag_index) {
    POLY_G4* poly = &g_menu_gfx_context->gouraud_quads[g_gfx_poly_g4_count++];

    SetSemiTrans(poly, semitrans);
    setXY4(poly, corners[0].x + 128, corners[0].y, corners[1].x + 128, corners[1].y, corners[2].x + 128, corners[2].y,
        corners[3].x + 128, corners[3].y);
    setRGB0(poly, color[0].r, color[0].g, color[0].b);
    setRGB1(poly, color[1].r, color[1].g, color[1].b);
    setRGB2(poly, color[2].r, color[2].g, color[2].b);
    setRGB3(poly, color[3].r, color[3].g, color[3].b);
    addPrim(&g_menu_gfx_context->otag[otag_index], poly);
}
