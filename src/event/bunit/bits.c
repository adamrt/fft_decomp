/* BUNIT reads the packed job and ability bitfields most-significant bit first. */

#include "fft/sys/bits.h"
#include "psx/types.h"

/* bit reader */
static const u8* s_unit_list_bits_cursor;
extern s32 g_unit_list_bits_index;
static u8 s_unit_list_bits_reader_reset = 0;

/* Start the bit reader on a new data stream. */
void bits_primary_init(u8* data) {
    s_unit_list_bits_reader_reset = 1;
    s_unit_list_bits_cursor = data;
}

/* Reads a `bit_count`-bit value (taken modulo 32), most significant bit
 * first, from the bitstream at s_unit_list_bits_cursor. The first read after a
 * reset starts at bit 7 of the current byte. */
u32 bits_primary_read(s32 bit_count) {
    u32 accumulator;

    if (bit_count == 0) {
        return 0;
    }

    bit_count &= 0x1f;
    if (s_unit_list_bits_reader_reset != 0) {
        g_unit_list_bits_index = 7;
        s_unit_list_bits_reader_reset = 0;
    }

    accumulator = 0;
    for (bit_count--; bit_count != -1; bit_count--) {
        if ((*s_unit_list_bits_cursor >> g_unit_list_bits_index--) & 1) {
            accumulator |= 1 << bit_count;
        }
        if (g_unit_list_bits_index < 0) {
            g_unit_list_bits_index = 7;
            s_unit_list_bits_cursor++;
        }
    }
    return accumulator;
}
