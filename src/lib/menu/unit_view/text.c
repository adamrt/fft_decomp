/* Status panel primitive colors and signed decimal value rendering. */

#include "fft/text/text.h"
#include "fft/gfx/gfx.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_gfx.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_text.h"
#include "fft/party/unit_panel.h"
#include "psx/libgpu.h"
#include "psx/types.h"

static glyph_blit_t s_menu_decimal_glyph = { { 0, 16, 6, 10 }, 256, 0 };

static void render_decimal_value(s32 value, s32 flags, u8* pixels, glyph_blit_t* position);

/* Set the status panel's sprite CLUTs and the tint of its last five sprites: the dimmed
 * set with a blue tint for style 1 or while menu input lock mode 1 is on, otherwise the
 * normal set with a neutral 0x80 tint. */
void unit_panel_set_colors(unit_panel_frame_t* primitives, const unit_panel_thread_t* state) {
    s32 i;
    s32 clut;

    if (state->style == 1 || g_menu_input_lock_mode == 1) {
        clut = getClut(960, 503);
        for (i = 11; i >= 0; i--) {
            primitives->sprites[i].clut = clut;
        }
        for (i = 12; i < 19; i++) {
            primitives->sprites[i].clut = MENU_CLUT_DIMMED;
        }
        primitives->sprites[0].clut = getClut(960, 497);
        primitives->sprites[1].clut = getClut(960, 497);
        /* The tints address `sprites + i + 19`: indexing sprites[i + 19] changes the bytes. */
        for (i = 0; i < 5; i++) {
            SetShadeTex(&primitives->sprites[i + 19], 0);
            (primitives->sprites + i + 19)->r0 = 0x40;
            (primitives->sprites + i + 19)->g0 = 0x40;
            (primitives->sprites + i + 19)->b0 = 0x80;
        }
    } else {
        clut = getClut(960, 501);
        for (i = 11; i >= 0; i--) {
            primitives->sprites[i].clut = clut;
        }
        for (i = 12; i < 19; i++) {
            primitives->sprites[i].clut = MENU_CLUT_NORMAL;
        }
        primitives->sprites[0].clut = getClut(960, 498);
        primitives->sprites[1].clut = getClut(960, 498);
        for (i = 0; i < 5; i++) {
            SetShadeTex(&primitives->sprites[i + 19], 0);
            (primitives->sprites + i + 19)->r0 = 0x80;
            (primitives->sprites + i + 19)->g0 = 0x80;
            (primitives->sprites + i + 19)->b0 = 0x80;
        }
    }
}

/* Select the menu primitives' normal or dimmed colors: dimmed for panel style 1 or while menu
 * input lock mode 1 is on. The palette initializer receives `primitives` unchanged in $a0. */
void unit_panel_set_numeric_frame_colors(unit_panel_numeric_frame_t* primitives, const unit_panel_thread_t* thread) {
    if (thread->style == 1 || g_menu_input_lock_mode == 1) {
        unit_panel_set_numeric_frame_dimmed_colors(primitives);
    } else {
        unit_panel_set_numeric_frame_normal_colors(primitives);
    }
}

/* Draw each entry's value as a signed change: a negative value with a minus sign over background
 * color 8, a positive one with a plus sign over color 0xC, and zero as a lone minus sign. The
 * entries' format sign flags are rewritten to match. */
void menu_text_render_signed_decimal_entries(u8* pixels, menu_number_entry_t* entries, glyph_blit_t* out, s32 count) {
    s32 i;
    s32 amount;

    for (i = 0; i < count; entries++, i++) {
        amount = *entries->value;
        out->rect.x = entries->x;
        out->rect.y = entries->y;
        entries->format &= MENU_DECIMAL_SIGN_CLEAR_MASK;
        if (amount < 0) {
            out->color = 0x88888888;
            amount = -amount;
            entries->format |= MENU_DECIMAL_SIGN_MINUS;
        } else if (amount > 0) {
            out->color = 0xcccccccc;
            entries->format |= MENU_DECIMAL_SIGN_PLUS;
        } else {
            out->color = 0;
            entries->format |= MENU_DECIMAL_SIGN_MINUS;
        }
        render_decimal_value(amount, entries->format, pixels, out);
        out->color = 0;
    }
}

/* Draw each entry's value as menu_text_render_signed_decimal_entries does, with background colors
 * 7 and 0xB, leaving the entries unchanged and drawing a zero as the placeholder format. */
void menu_text_render_decimal_entry_list(u8* pixels, const menu_number_entry_t* entries, glyph_blit_t* out, s32 count) {
    s32 i;

    for (i = 0; i < count; entries++, i++, out->color = 0) {
        s32 amount = *entries->value;
        s32 flags;

        out->rect.x = entries->x;
        out->rect.y = entries->y;
        flags = entries->format;
        flags &= MENU_DECIMAL_SIGN_CLEAR_MASK;
        if (amount < 0) {
            amount = -amount;
            flags |= MENU_DECIMAL_SIGN_MINUS;
            out->color = 0x77777777;
        } else if (amount > 0) {
            flags |= MENU_DECIMAL_SIGN_PLUS;
            out->color = 0xbbbbbbbb;
        } else {
            out->color = 0;
            flags &= MENU_DECIMAL_FIELD_WIDTH_CLEAR_MASK;
            flags |= MENU_DECIMAL_ZERO_PLACEHOLDER_FLAGS;
        }
        render_decimal_value(amount, flags, pixels, out);
    }
}

/* Render a decimal value into a text image at `position`.
 *
 * The low nibble of `flags` is the field width in digit columns of 5 pixels;
 * the MENU_DECIMAL_* bits add a slash or dotted prefix glyph, a minus or plus
 * sign and leading zeros, and widen the field for the value 100. A zero with
 * the minus flag draws only the sign glyph. Digits are drawn right to left,
 * at most the low byte of `flags` of them. */
static void render_decimal_value(s32 value, s32 flags, u8* pixels, glyph_blit_t* position) {
    s32 saved_color = position->color;
    s32 plus;
    s32 digits;
    s32 min_digits;
    s32 i;

    position->color = 0;
    if ((flags & MENU_DECIMAL_WIDEN_FOR_100) && value == 100) {
        flags = (flags & 0xff00) + 3;
    }
    if (flags & MENU_DECIMAL_SLASH_PREFIX) {
        position->rect.x -= 2;
        s_menu_decimal_glyph.rect.x = 180;
        text_blit_glyph(g_menu_glyph_sheet->pixels, pixels, &s_menu_decimal_glyph, position);
        position->rect.x += 7;
    }
    if (flags & MENU_DECIMAL_DOTS_PREFIX) {
        s_menu_decimal_glyph.rect.x = 120;
        s_menu_decimal_glyph.rect.y = 26;
        s_menu_decimal_glyph.rect.h = 4;
        position->rect.y += 3;
        text_blit_glyph(g_menu_glyph_sheet->pixels, pixels, &s_menu_decimal_glyph, position);
        position->rect.x += 7;
        position->rect.y -= 3;
        s_menu_decimal_glyph.rect.y = 16;
        s_menu_decimal_glyph.rect.h = 10;
    }
    position->color = saved_color;
    if (flags & MENU_DECIMAL_SIGN_MINUS) {
        s_menu_decimal_glyph.rect.x = 186;
        if (value == 0) {
            if ((flags & MENU_DECIMAL_FIELD_WIDTH_MASK) == 4) {
                position->rect.x += 10;
            } else {
                position->rect.x += 5;
            }
        }
        text_blit_glyph(g_menu_glyph_sheet->pixels, pixels, &s_menu_decimal_glyph, position);
        position->rect.x += 5;
        if (value == 0) {
            return;
        }
    }
    plus = flags & MENU_DECIMAL_SIGN_PLUS;
    if (plus) {
        s_menu_decimal_glyph.rect.x = 200;
        text_blit_glyph(g_menu_glyph_sheet->pixels, pixels, &s_menu_decimal_glyph, position);
        position->rect.x += 5;
    }
    digits = flags & MENU_DECIMAL_FIELD_WIDTH_MASK;
    if (flags & MENU_DECIMAL_THREE_COLUMN_FIELD) {
        digits = 3;
    }
    if (plus) {
        digits--;
    }
    if (flags & MENU_DECIMAL_SIGN_MINUS) {
        digits--;
    }
    /* Retail gives every rung the same width, so the value is always placed as one digit; the
     * bytes keep the comparisons. */
    if (value < 10) {
        min_digits = 1;
    } else if (value < 100) {
        min_digits = 1;
    } else {
        min_digits = 1;
    }
    if ((flags & MENU_DECIMAL_FIELD_WIDTH_MASK) != 1) {
        position->rect.x += (digits - min_digits) * 5;
    }
    for (i = 0; i < (flags & 0xff); i++) {
        s_menu_decimal_glyph.rect.x = value % 10 * 6 + 120;
        text_blit_glyph(g_menu_glyph_sheet->pixels, pixels, &s_menu_decimal_glyph, position);
        position->rect.x -= 5;
        value /= 10;
        if (!(flags & MENU_DECIMAL_LEADING_ZEROS) && value == 0) {
            break;
        }
    }
    position->color = 0;
}
