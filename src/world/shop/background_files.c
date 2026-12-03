/* The shop backdrops' file table. WORLD links it ahead of the resident text banks in the
 * menu resource object's data, apart from that object's other tables. */

#include "fft/party/shop.h"
#include "psx/types.h"

s32 g_shop_background_tim_files[9 * 2] = { 72000, 67584, 72033, 67584, 72066, 67584, 72099, 67584, 72132, 67584, 72165,
    67584, 72198, 67584, 72231, 67584, 72264, 67584 };
