/* Scaled 8bpp POLY_FT4 setup and the zodiac primitives. */

#include "fft/gfx/gfx.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/gfx/zodiac.h"
#include "fft/menu/menu.h"
#include "psx/libgpu.h"
#include "psx/libgte.h"
#include "psx/types.h"

/* MAIN, WORLD, ATTACK, CARD, DEBUGCHR and REQUIRE each link this 29-sprite catalog. */
extern const point16_t g_zodiac_texture_page_origin;

/* The zodiac sign's 29 sprite pieces: source cell and screen offset, then each piece's x/y scale. */
static sprite_sheet_frame_t s_zodiac_sprite_frames[29] = {
    { { 0, 8, 120, 8 }, { -56, -104 } },
    { { 0, 16, 128, 8 }, { -72, -96 } },
    { { 88, 0, 16, 8 }, { 56, -96 } },
    { { 0, 248, 128, 6 }, { -64, 104 } },
    { { 0, 24, 128, 192 }, { -64, -88 } },
    { { 184, 128, 56, 120 }, { 64, -48 } },
    { { 128, 128, 56, 112 }, { -120, -48 } },
    { { 8, 0, 80, 8 }, { -40, -112 } },
    { { 240, 128, 8, 72 }, { -128, -24 } },
    { { 240, 128, 8, 72 }, { 120, -32 } },
    { { 48, 216, 40, 32 }, { 64, 72 } },
    { { 88, 216, 24, 32 }, { 64, -80 } },
    { { 112, 216, 16, 32 }, { -80, -80 } },
    { { 0, 216, 48, 24 }, { -112, 64 } },
    { { 128, 248, 32, 6 }, { -96, 104 } },
    { { 104, 0, 24, 8 }, { 64, -88 } },
    { { 240, 200, 8, 32 }, { -88, -80 } },
    { { 168, 248, 32, 6 }, { 64, 104 } },
    { { 0, 240, 40, 8 }, { -104, 88 } },
    { { 128, 240, 32, 8 }, { -96, 96 } },
    { { 200, 112, 16, 16 }, { -104, -64 } },
    { { 216, 112, 16, 16 }, { 88, -64 } },
    { { 168, 240, 16, 8 }, { -80, -88 } },
    { { 120, 8, 8, 8 }, { -96, -72 } },
    { { 40, 240, 8, 8 }, { -112, -56 } },
    { { 240, 232, 8, 16 }, { 104, 72 } },
    { { 232, 112, 16, 16 }, { 88, -80 } },
    { { 160, 240, 8, 8 }, { 104, -56 } },
    { { 160, 240, 8, 8 }, { 104, -56 } },
};
static point16_t s_zodiac_sprite_scales[29] = {
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { -ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
    { ONE, ONE },
};
/* Nothing reads this byte. */
static u8 s_zodiac_unread_byte = 0;
static u8 s_zodiac_sprite_count = 29;

#if defined(FFT_EVENT_CARD) || defined(FFT_EVENT_DEBUGCHR) || defined(FFT_EVENT_REQUIRE) || defined(FFT_WORLD)
/* Build an 8bpp sprite quad, rounding positive fixed-point remainders at half a pixel. */
void gfx_set_scaled_poly_ft4_8bpp(POLY_FT4* poly, const point16_t* texture, const RECT* position,
    const sprite_sheet_frame_t* uv_rect, const point16_t* scale, const sprite_draw_offset_t* offset) {
    s32 xoff = uv_rect->offset.x * scale->x;
    s32 yoff = uv_rect->offset.y * scale->y;
    s32 width = uv_rect->source.w * scale->x;
    s32 height = uv_rect->source.h * scale->y;
    s32 round_xoff = 0;
    s32 round_yoff = 0;
    s32 round_width = 0;
    s32 round_height = 0;
    s32 xoff_quotient;
    s32 yoff_quotient;
    s32 width_quotient;
    s32 height_quotient;

    xoff_quotient = xoff / ONE;
    if (xoff % ONE >= ONE / 2) {
        round_xoff = 1;
    }
    yoff_quotient = yoff / ONE;
    if (yoff % ONE >= ONE / 2) {
        round_yoff = 1;
    }
    width_quotient = width / ONE;
    if (width % ONE >= ONE / 2) {
        round_width = 1;
    }
    height_quotient = height / ONE;
    if (height % ONE >= ONE / 2) {
        round_height = 1;
    }
    xoff = xoff_quotient + round_xoff;
    yoff = yoff_quotient + round_yoff;
    width = width_quotient + round_width;
    height = height_quotient + round_height;
    if (width < 0) {
        width = -width;
    }
    if (height < 0)
        height = -height;

    poly->tpage = GetTPage(1, 0, texture->x, texture->y & 0xf00);
    setUV4(poly, uv_rect->source.x, uv_rect->source.y, uv_rect->source.x + uv_rect->source.w, uv_rect->source.y,
        uv_rect->source.x, uv_rect->source.y + uv_rect->source.h, uv_rect->source.x + uv_rect->source.w,
        uv_rect->source.y + uv_rect->source.h);
    setXY4(poly, position->x + xoff + offset->position.x, position->y + yoff + offset->position.y,
        position->x + xoff + offset->position.x + width, position->y + yoff + offset->position.y,
        position->x + xoff + offset->position.x, position->y + yoff + offset->position.y + height,
        position->x + xoff + offset->position.x + width, position->y + yoff + offset->position.y + height);
}
#endif

/* Build the zodiac sprites, each scaled by the context's Q12 scale (rounded) and shaded by its
 * brightness, and the dark 255 x 255 backdrop behind them. The sprites are linked into
 * context->ot only when link_primitives is set; otherwise each one is built into the same packet,
 * which the backdrop then overwrites. */
void zodiac_build_primitives(zodiac_draw_context_t* context, POLY_FT4* poly) {
    s32 i;
    s32 x;
    s32 y;
    point16_t scale;

    for (i = 0; i < s_zodiac_sprite_count; i++) {
        SetPolyFT4(poly);
        poly->clut = GetClut(0, 0x1fd);
        setRGB0(poly, context->brightness, context->brightness, context->brightness);
        SetSemiTrans(poly, 1);
        SetShadeTex(poly, 0);
        x = s_zodiac_sprite_scales[i].x;
        x *= context->scale_x;
        y = s_zodiac_sprite_scales[i].y;
        y *= context->scale_y;
        if (x % ONE >= ONE / 2) {
            x++;
        }
        if (y % ONE >= ONE / 2) {
            y++;
        }
        x /= ONE;
        y /= ONE;
        scale.x = x;
        scale.y = y;
        gfx_set_scaled_poly_ft4_8bpp(poly, &g_zodiac_texture_page_origin, &g_menu_draw_area_template,
            &s_zodiac_sprite_frames[i], &scale, &context->offset);
        if (context->link_primitives != 0) {
            addPrim(context->ot, poly);
            poly++;
        }
    }
    /* The backdrop is built as a POLY_F4 but its vertices are stored through
     * the POLY_FT4 layout (x1 at 0x10, x2 at 0x18, x3 at 0x20), as the target does. */
    SetPolyF4((POLY_F4*)poly);
    setRGB0(poly, 8, 8, 8);
    SetSemiTrans(poly, 1);
    SetShadeTex(poly, 0);
    setXY4(poly, 0, 0, 255, 0, 0, 255, 255, 255);
    addPrim(context->ot, poly);
}
