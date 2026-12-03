/* SCUS_942.21 0x80010ba8..0x80011baf: 4096 bytes of zero words, then a return. The zero words
 * run as nops, so calling system_zero_padding only spends time; MAIN's load_battle_overlay
 * calls it once, through call_padding, after loading BATTLE.BIN.
 *
 * Why this is assembly, not C: no compiler emits a kilobyte run of zero instructions inside a
 * function. It sits between the PsyQ C start-up and the hand-written stack save and restore.
 */
	.set	noreorder
	.set	noat
	.text
	.align	2
	.globl	system_zero_padding
	.ent	system_zero_padding
system_zero_padding:
	.space	4096
	jr	$ra
	sll	$zero, $zero, 0
	.end	system_zero_padding
	.size	system_zero_padding, . - system_zero_padding
