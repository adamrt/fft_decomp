/* The empty stub the add unit instruction calls before looking the unit up. */

#include "fft/script/script.h"

/* SCRIPT_OPCODE_ADD_UNIT (0x45)
 * Empty. The interpreter's ADD_UNIT branch calls it before looking the unit up. */
void script_opcode_add_unit(void) {
}
