/* Skipping forward through packed text to a numbered entry.
 *
 * Why this is assembly, not C: it uses trapping addi and add, fixed t0-t2 scratch registers,
 * empty branch delay slots and bgez $zero as its unconditional branch. Across the 4627 game
 * functions matched from C, gcc 2.x emits neither the trapping forms nor that branch. WORLD
 * and BATTLE place it between the hand-written fixed-point multiply and coroutine dispatcher.
 */
	.set	noreorder
	.set	noat
	.text
	.align	2

/* Return a pointer to entry entry_index of a packed text section: entries follow one
 * another, each ended by a 0xFE or 0xFF byte, and the scan counts those terminators. */
	.globl	text_skip_to_entry
	.ent	text_skip_to_entry
text_skip_to_entry:
	addi	$t1, $zero, 0			/* entries passed */
	addi	$t2, $zero, 0xfe
.Lnext_byte:
	lbu	$t0, 0($a0)
	beq	$a1, $t1, .Lfound
	sll	$zero, $zero, 0
	andi	$t0, $t0, 0xfe			/* 0xFE and 0xFF both end an entry */
	bne	$t0, $t2, .Ladvance
	sll	$zero, $zero, 0
	addi	$t1, $t1, 1
.Ladvance:
	addi	$a0, $a0, 1
	bgez	$zero, .Lnext_byte
	sll	$zero, $zero, 0
.Lfound:
	add	$v0, $zero, $a0
	jr	$ra
	sll	$zero, $zero, 0
	.end	text_skip_to_entry
	.size	text_skip_to_entry, . - text_skip_to_entry
