#include "ak_normal_extender.h"

/* Deliberately unresolved: no schematic, no pin assignment, no fixed replay
 * token. Replace this translation unit with a reviewed board implementation.
 * Keeping it in the vendor compile gate proves that the complete real driver
 * compiles while the default executable fails closed before touching pins.
 */
const ak_normal_extender_board_t ak_normal_extender_board = {0};
uint32_t ak_normal_extender_boot_session(void) { return 0u; }
