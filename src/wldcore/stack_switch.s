/* Moving WLDCORE's world map work onto the scratchpad stack and back. entry.c switches to the
 * top of the scratchpad (getScratchAddr(255)) around its per-frame calls.
 *
 * Why this is assembly, not C: both routines assign sp, which C cannot express, and keep no
 * frame. They are two routines, each ending in jr ra, that entry.c calls separately.
 */
	.set	noreorder
	.set	noat
	.text
	.align	2

/* Save sp at *block and continue on a stack starting just below block. */
	.globl	world_map_switch_to_stack
	.ent	world_map_switch_to_stack
world_map_switch_to_stack:
	addu	$t0, $a0, $zero
	sw	$sp, 0($t0)
	addiu	$t0, $t0, -4
	addu	$sp, $t0, $zero
	jr	$ra
	sll	$zero, $zero, 0
	.end	world_map_switch_to_stack
	.size	world_map_switch_to_stack, . - world_map_switch_to_stack

/* Return to the stack world_map_switch_to_stack saved; sp must be back where the switch
 * left it. */
	.globl	world_map_restore_previous_stack
	.ent	world_map_restore_previous_stack
world_map_restore_previous_stack:
	addiu	$sp, $sp, 4
	lw	$sp, 0($sp)
	jr	$ra
	sll	$zero, $zero, 0
	.end	world_map_restore_previous_stack
	.size	world_map_restore_previous_stack, . - world_map_restore_previous_stack
