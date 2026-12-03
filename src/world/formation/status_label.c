/* Where the formation screen's status label strip goes in VRAM. The record follows the strip's
 * image (an address label) at the end of the formation screen object's data. */

#include "fft/party/formation.h"
#include "psx/libgpu.h"
#include "psx/types.h"

RECT g_formation_status_label_rect = { 384, 245, 64, 11 };
