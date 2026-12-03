/* Entry pixel width and the encoded character at a position. */

#include "fft/menu/menu_screen.h"
#include "fft/menu/menu_text.h"
#include "fft/text/text.h"
#include "psx/types.h"

/* Sum the pixel widths of a 0xFE-terminated text entry. Bytes 0xD0..0xDF
 * introduce a two-byte glyph index; 0xFA advances a fixed four pixels and
 * 0xE7 (set pen x) has its operand counted as an advance. Other format
 * codes add nothing. */
s32 menu_screen_text_measure_width(const u8* text) {
    s32 width = 0;
    s32 code;

    while (*text != TEXT_END_WAIT_FOR_CONFIRM) {
        code = *text;
        if (code < TEXT_FORMAT_FIRST) {
            if (code >= TEXT_EXTENDED_GLYPH_PREFIX_FIRST) {
                text++;
                code = ((code & 0xF) * TEXT_GLYPHS_PER_PREFIX) + *text;
            }
            width += g_text_glyph_widths[code];
        } else if (code == TEXT_SPACE) {
            width += 4;
        } else if (code == TEXT_SET_X_POSITION) {
            text++;
            width += *text;
        }
        text++;
    }
    return width;
}

/* Return the encoded character at character `position` of entry `index` in a text table.
 *
 * A lead byte 0xD0..0xDF and its glyph byte come back together as one 16-bit code (lead
 * byte high); everything else is a single byte. */
s16 menu_screen_text_get_char_at(const u8* table, s16 index, s32 position) {
    const u8* cursor = menu_screen_text_advance_chars(menu_text_find_entry_by_index(table, index, 2), position);
    s32 code = *cursor++;

    if (code >= TEXT_EXTENDED_GLYPH_PREFIX_FIRST && code <= TEXT_EXTENDED_GLYPH_PREFIX_LAST) {
        code = *cursor | (code << 8);
    }
    return code;
}
