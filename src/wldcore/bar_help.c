/* The bar menu's help messages, which WLDCORE links as a data object of its own between the world map menus' data
 * and the proposition results'. */

#include "fft/world/bar.h"
#include "psx/types.h"

/* The last three bytes lie past the five rows. */
u8 g_bar_row_help_text_ids[8] = { 94, 95, 97, 98, 99, 0, 128, 201 };
