/* Appending a flat-colored menu line to an ordering-table entry. */

#include "fft/gfx/gfx.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/menu/menu_gfx.h"
#include "psx/libgpu.h"
#include "psx/types.h"

/* Queue a flat line between the two endpoints, each moved 128 pixels right. */
void gfx_enqueue_line_f2(const point16_t endpoints[2], const rgb24_t* color, u8 semitrans, s32 otag_index) {
    LINE_F2* line = &g_menu_gfx_context->flat_lines[g_gfx_line_f2_count++];

    setRGB0(line, color->r, color->g, color->b);
    SetSemiTrans(line, semitrans);
    setXY2(line, endpoints[0].x + 128, endpoints[0].y, endpoints[1].x + 128, endpoints[1].y);
    addPrim(&g_menu_gfx_context->otag[otag_index], line);
}
