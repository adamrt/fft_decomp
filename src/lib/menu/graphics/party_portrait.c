/* Texture coordinates, page and CLUT of a formation portrait quad. */

#include "fft/gfx/portrait.h"
#include "psx/libgpu.h"
#include "psx/types.h"

/* Texture a quad with formation portrait `index`: a 31x48 cell from the 7
 * column sheet on the texture page at (256, 0), starting at v 40, with
 * the CLUT at x 256 + 16 * (index % 3), y index / 3. */
void portrait_build_party_poly(POLY_FT4* poly, s32 index) {
    s32 u = (index % 7) * 32;
    s32 v = (index / 7) * 48;

    setUV4(poly, u, v + 40, u + 31, v + 40, u, v + 88, u + 31, v + 88);
    poly->tpage = GetTPage(0, 0, 256, 0);
    poly->clut = GetClut(((index % 3) << 4) + 256, index / 3);
}
