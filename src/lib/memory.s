/* The word zero-fill and the nonempty byte copy that menus and image builders use on VRAM
 * staging buffers and window images.
 *
 * Why this is assembly, not C: both use trapping addi for pointer and count updates and
 * bgez $zero as their unconditional branch. Across the 4627 game functions matched from C,
 * gcc 2.x emits neither. Every branch delay slot is an explicit nop. WORLD and BATTLE hold
 * byte-identical copies, between the hand-written glyph blitters and the C image mirror.
 */
	.set	noreorder
	.set	noat
	.text
	.align	2

/* Zero `bytes` bytes from buffer: single bytes up to a word boundary, then words, then the
 * trailing bytes. Retail bug: the prologue clears (buffer & 3) bytes, not 4 - (buffer & 3),
 * so a buffer at an odd address reaches the sw loop misaligned and raises an address error.
 * Every caller passes a word-aligned buffer. */
	.globl	mem_zero_words
	.ent	mem_zero_words
mem_zero_words:
	andi	$t0, $a0, 0x3
	beq	$t0, $zero, .Lzero_words
	sll	$zero, $zero, 0
.Lzero_leading_byte:
	beq	$a1, $zero, .Lzero_done
	sll	$zero, $zero, 0
	beq	$t0, $zero, .Lzero_words
	sll	$zero, $zero, 0
	sb	$zero, 0($a0)
	addi	$a0, $a0, 1
	addi	$t0, $t0, -1
	addi	$a1, $a1, -1
	bgez	$zero, .Lzero_leading_byte
	sll	$zero, $zero, 0
.Lzero_words:
	andi	$t1, $a1, 0x3
	srl	$a1, $a1, 2
.Lzero_word:
	beq	$a1, $zero, .Lzero_trailing_byte
	sll	$zero, $zero, 0
	sw	$zero, 0($a0)
	addi	$a0, $a0, 4
	addi	$a1, $a1, -1
	bgez	$zero, .Lzero_word
	sll	$zero, $zero, 0
.Lzero_trailing_byte:
	beq	$t1, $zero, .Lzero_done
	sll	$zero, $zero, 0
	sb	$zero, 0($a0)
	addi	$a0, $a0, 1
	addi	$t1, $t1, -1
	bgez	$zero, .Lzero_trailing_byte
	sll	$zero, $zero, 0
.Lzero_done:
	jr	$ra
	sll	$zero, $zero, 0
	.end	mem_zero_words
	.size	mem_zero_words, . - mem_zero_words

/* Copy count bytes from source to destination. The first byte is copied before the count is
 * tested, so count must be positive. */
	.globl	mem_copy_bytes_nonempty
	.ent	mem_copy_bytes_nonempty
mem_copy_bytes_nonempty:
	lbu	$a3, 0($a1)
	sll	$zero, $zero, 0
	sb	$a3, 0($a0)
	addi	$a0, $a0, 1
	addi	$a1, $a1, 1
	addi	$a2, $a2, -1
	bne	$a2, $zero, mem_copy_bytes_nonempty
	sll	$zero, $zero, 0
	jr	$ra
	sll	$zero, $zero, 0
	.end	mem_copy_bytes_nonempty
	.size	mem_copy_bytes_nonempty, . - mem_copy_bytes_nonempty
