/* The hide flags of a location menu's battle-map choices. WLDCORE links this table as a data object of its own,
 * between the sound novel's data and the window renderer's; location_build_menu_entries reads it. */

#include "fft/world/location.h"
#include "psx/types.h"

/* By map id less one: the script variable that hides the map's choice, as an offset from
 * SCRIPT_VAR_LOCATION_CHOICE_HIDDEN_FIRST. The maps at 0 share the first variable. */
// clang-format off
u8 g_location_choice_hidden_offsets[92] = {
     1,  2,  3,  4,  5,  6,  7,  8,  9, 10, 11, 12, /* maps 1-12 */
    13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23,  0, /* maps 13-24 */
    24, 25, 26, 27, 28, 29, 30, 31,  0, 32, 33, 34, /* maps 25-36 */
    35, 36, 37, 38,  0, 39, 40, 41, 42, 43, 44, 45, /* maps 37-48 */
     0, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, /* maps 49-60 */
    57,  0,  0, 58, 59, 60, 61, 62,  0,  0,  0,  0, /* maps 61-72 */
     0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0, /* maps 73-84 */
     0,  0,  0,  0,  0,  0, 100, 0,                 /* maps 85-92 */
};
// clang-format on
