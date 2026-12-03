/* Remember menu cursor values and initialize or replace them when a list opens. */

#include "fft/menu/menu_selection.h"
#include "psx/types.h"

/* Clear every saved menu selection value. The table has
 * VARIANT_MENU_SELECTION_VALUE_COUNT entries: 16 in BUNIT and WORLD, 4 in
 * EQUIP, 8 in JOBSTTS. */
void menu_selection_clear_values(void) {
    s32 index;

    for (index = VARIANT_MENU_SELECTION_VALUE_COUNT - 1; index >= 0; index--) {
        g_menu_selection_values[index] = 0;
    }
}

#if defined(FFT_EVENT_BUNIT) || defined(FFT_EVENT_EQUIP)
/* Store a menu selection value and return it. Only BUNIT and EQUIP carry this setter. */
s32 menu_selection_set_value(u8 index, s16 value) {
    return g_menu_selection_values[index] = value;
}
#endif

#if defined(FFT_WORLD) || defined(FFT_EVENT_EQUIP)
/* The same routine as menu_selection_set_value under a second name, carried by WORLD and EQUIP.
 * item_list_update calls this copy as the menu opens and keeps the result as the selected slot. */
s32 menu_selection_init_value(u8 index, s16 value) {
    g_menu_selection_values[index] = value;
    return value;
}
#endif
