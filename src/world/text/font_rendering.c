/* Text id list rendering to image rows, kerning into the command buffer, glyph image upload and entry advance by
 * character count. */

#include "fft/gfx/gfx_image.h"
#include "fft/menu/menu_screen.h"
#include "fft/menu/menu_text.h"
#include "fft/text/text.h"
#include "psx/libc.h"
#include "psx/libgpu.h"
#include "psx/types.h"

static u8 s_text_row_image[2048];

/* Renders each text id of a -1 terminated list into its own 16 pixel line of
 * `destination`, uploading one line at a time through the scratch image at
 * s_text_row_image. */
void text_render_id_rows_to_vram(const u8* text_table, const s16* text_ids, const RECT* destination, s32 flags) {
    text_image_bounds_t bounds;
    RECT destination_row;
    s16 row_text_ids[4];

    bounds.x = 0;
    bounds.y = 0;
    bounds.row_stride = destination->w;
    bounds.line_height = 16;
    destination_row.x = destination->x;
    destination_row.y = destination->y;
    destination_row.w = destination->w;
    destination_row.h = 16;
    for (; *text_ids != -1; text_ids++) {
        row_text_ids[0] = *text_ids;
        row_text_ids[1] = -1;
        memset(s_text_row_image, 0, sizeof(s_text_row_image));
        /* Flagged rows draw glyph 0xE7, the bars BUNIT's copy of this routine also uses. */
        menu_text_render_encoded_ids_to_image(
            s_text_row_image, &bounds, 10, 100, text_table, row_text_ids, 100, 0xE7, flags);
        gfx_load_image_and_wait(&destination_row, s_text_row_image);
        destination_row.y += 16;
    }
}

/* Builds a text command buffer that places every glyph explicitly: each glyph
 * is written as an 0xE7 (set pen x) code and its x, then the glyph, and every
 * character (a space too) is followed by another 0xE7 with the advanced x.
 * The pen advances by the glyph's width plus kerning pads chosen by that
 * width (2: two pixels before and after, 3: one before and two after, 4: one
 * each); 0xFA is a 6-pixel space and 0xFE terminates. The buffer then serves
 * as the text table for text_render_id_rows_to_vram, with the
 * caller's text ids, destination and flags passed through unchanged. */
void menu_screen_render_kerned_text(const u8* text, const s16* text_ids, const RECT* destination, s32 flags) {
    u8 buf[0x78];
    u8* out;
    s32 len;
    s32 x;
    s32 pre;
    s32 post;
    s32 glyph;
    u8 character;
    u8 second;
    u8 code;

    len = 0;
    x = 0;
    glyph = *text++;
    character = glyph;
    if (glyph != TEXT_END_WAIT_FOR_CONFIRM) {
        code = TEXT_SET_X_POSITION;
        out = buf;
        do {
            if (character == TEXT_SPACE) {
                x += 6;
            } else {
                if (character >= TEXT_EXTENDED_GLYPH_PREFIX_FIRST) {
                    glyph = character & 0xF;
                    second = *text++;
                    glyph = second + glyph * TEXT_GLYPHS_PER_PREFIX;
                }
                glyph = g_text_glyph_widths[glyph];
                if (glyph == 2) {
                    pre = 2;
                    post = 2;
                } else if (glyph == 4) {
                    pre = 1;
                    post = 1;
                } else if (glyph == 3) {
                    pre = 1;
                    post = 2;
                } else {
                    post = 0;
                    pre = 0;
                }
                x += pre;
                *out++ = code;
                len++;
                *out++ = x;
                len++;
                *out++ = character;
                len++;
                if (character >= TEXT_EXTENDED_GLYPH_PREFIX_FIRST) {
                    *out++ = second;
                    len++;
                }
                x += glyph;
                x += post;
            }
            *out++ = code;
            len++;
            *out++ = x;
            len++;
            glyph = *text++;
            character = glyph;
        } while (glyph != TEXT_END_WAIT_FOR_CONFIRM);
    }
    buf[len] = TEXT_END_WAIT_FOR_CONFIRM;
    text_render_id_rows_to_vram(buf, text_ids, destination, flags);
}

/* Renders one encoded glyph (either a direct id or a 0xD?-prefixed
 * two-byte code) into a 0x78-byte 4bpp image and uploads it at (x, y).
 * Single-byte codes from 0xD0 up (prefixes and control codes) draw nothing. */
void menu_screen_upload_font_glyph(u16 code, s32 x, s32 y, s32 style) {
    u8 image[0x78];
    RECT rect;
    u32 glyph;

    memset(image, 0, sizeof(image));
    rect.x = 0;
    rect.y = 0;
    rect.w = 3;
    rect.h = 16;
    if (code > 0xCFFF) {
        glyph = (code >> 8) & 0xF;
        glyph = glyph * TEXT_GLYPHS_PER_PREFIX + (code & 0xFF);
    } else {
        if (code >= TEXT_EXTENDED_GLYPH_PREFIX_FIRST) {
            return;
        }
        glyph = code;
    }
    /* The rect doubles as the glyph's image position: x and y 0, a row stride of w. */
    menu_text_render_glyph_to_4bpp_image(glyph, image, (const text_image_position_t*)&rect, style);
    rect.x = x;
    rect.y = y;
    LoadImage(&rect, image);
    while (DrawSync(1)) { }
}

/* Advance over count characters of a 0xFE-terminated text entry; bytes
 * TEXT_EXTENDED_GLYPH_PREFIX_FIRST..TEXT_EXTENDED_GLYPH_PREFIX_LAST carry a one-byte operand. */
const u8* menu_screen_text_advance_chars(const u8* text, s32 count) {
    s32 i;
    s32 offset = 0;
    const u8* cursor;

    for (i = 0; i < count; i++) {
        cursor = &text[offset];
        if (*cursor == TEXT_END_WAIT_FOR_CONFIRM) {
            break;
        }
        if (*cursor >= TEXT_EXTENDED_GLYPH_PREFIX_FIRST && *cursor <= TEXT_EXTENDED_GLYPH_PREFIX_LAST) {
            offset += 2;
        } else {
            offset += 1;
        }
    }
    return text + offset;
}
