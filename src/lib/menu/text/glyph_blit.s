/* The two glyph blitters behind menu text: copying a glyph's 4bpp pixels from the glyph sheet
 * into a window image, and expanding a 2bpp 10x14 font glyph into a 4bpp image.
 *
 * Why this is assembly, not C: both save s0-s7, v0 and v1 (the first also fp) in the
 * scratchpad instead of a stack frame, use trapping add/addi/sub throughout and bgez $zero as
 * their unconditional branch. Across the 4627 game functions matched from C, gcc 2.x emits
 * neither form. The second's global loads use the lui/addu $at, $at, $zero form of the thread
 * routines. WORLD and BATTLE place them, then mem_zero_words and mem_copy_bytes_nonempty, in
 * one run of hand-written code.
 */
	.set	noreorder
	.set	noat
	.text
	.align	2

/* Copy the source rectangle `glyph` of the 4bpp sheet at source into pixels at `position`,
 * skipping zero (transparent) pixels and adding position->color to each copied one. Rows
 * and the 8-pixel words of both images are walked with shifting nibble masks; a zero source
 * word is skipped 8 pixels at a time. Scratchpad words 0x20-0x3c hold the row start words and
 * nibble shifts. BATTLE returns at once when position->rect.x is 256 or more. */
	.globl	text_blit_glyph
	.ent	text_blit_glyph
text_blit_glyph:
	lui	$t0, 0x1f80
	sw	$s0, 0($t0)
	sw	$s1, 4($t0)
	sw	$s2, 8($t0)
	sw	$s3, 12($t0)
	sw	$s4, 16($t0)
	sw	$s5, 20($t0)
	sw	$s6, 24($t0)
	sw	$s7, 28($t0)
	sw	$v0, 80($t0)
	sw	$v1, 84($t0)
	sw	$fp, 88($t0)
	addi	$s0, $zero, 15
	lhu	$s7, 0($a2)
	lhu	$t1, 2($a2)
	lhu	$s2, 8($a2)
	lhu	$t8, 0($a3)			/* destination x */
	.ifndef	FFT_WORLD
	sll	$zero, $zero, 0
	slti	$at, $t8, 256			/* BATTLE draws nothing at x >= 256 */
	beq	$at, $zero, .Lblit_done
	sll	$zero, $zero, 0
	.endif
	lhu	$t9, 2($a3)
	lhu	$s4, 8($a3)
	lw	$fp, 12($a3)
	sll	$v1, $s2, 2
	sw	$v1, 48($t0)
	srl	$s2, $s2, 1
	multu	$s2, $t1
	lhu	$v0, 4($a2)
	lhu	$v1, 6($a2)
	sw	$v0, 72($t0)
	sw	$v1, 76($t0)
	andi	$v0, $s7, 0x1
	sll	$v0, $v0, 2
	srl	$s7, $s7, 1
	mflo	$s2
	sll	$v1, $s4, 2
	sw	$v1, 52($t0)
	srl	$s4, $s4, 1
	multu	$s4, $t9
	add	$s2, $s2, $s7
	add	$s2, $s2, $a0
	andi	$v1, $s2, 0x3
	sll	$v1, $v1, 3
	add	$v1, $v1, $v0
	sw	$v1, 56($t0)
	add	$t6, $zero, $v1
	sllv	$t4, $s0, $v1
	addi	$v0, $zero, -4
	and	$s2, $s2, $v0
	sw	$s2, 32($t0)
	lw	$s3, 0($s2)
	mflo	$s4
	andi	$v0, $t8, 0x1
	sll	$v0, $v0, 2
	srl	$t8, $t8, 1
	add	$s4, $s4, $t8
	add	$s4, $s4, $a1
	andi	$v1, $s4, 0x3
	sll	$v1, $v1, 3
	add	$v1, $v1, $v0
	sw	$v1, 60($t0)
	add	$t7, $zero, $v1
	sllv	$t5, $s0, $v1
	addi	$v0, $zero, -4
	and	$s4, $s4, $v0
	sw	$s4, 36($t0)
	lw	$s5, 0($s4)
	lw	$t2, 76($t0)
.Lnext_row:
	lw	$t3, 72($t0)
.Lnext_pixel:
	bne	$s3, $zero, .Lcopy_pixel
	sll	$zero, $zero, 0
	slti	$at, $t3, 8
	bne	$at, $zero, .Lcopy_pixel
	sll	$zero, $zero, 0
	ori	$at, $zero, 0x8
	beq	$t3, $at, .Lend_row
	sll	$zero, $zero, 0
	sw	$s5, 0($s4)
	addi	$s2, $s2, 4
	addi	$s4, $s4, 4
	lw	$s5, 0($s4)
	lw	$s3, 0($s2)
	addi	$t3, $t3, -7
	bgez	$zero, .Lcount_pixel
	sll	$zero, $zero, 0
.Lcopy_pixel:
	and	$v0, $s3, $t4
	beq	$v0, $zero, .Lnext_source_nibble
	sll	$zero, $zero, 0
	addu	$v0, $v0, $fp			/* add the color */
	and	$v0, $v0, $t4
	nor	$v1, $zero, $t5
	and	$s5, $s5, $v1
	slt	$at, $t6, $t7
	bne	$at, $zero, .Lshift_left
	sll	$zero, $zero, 0
	sub	$s1, $t6, $t7
	srlv	$v0, $v0, $s1
	bgez	$zero, .Lmerge_pixel
	sll	$zero, $zero, 0
.Lshift_left:
	sub	$s1, $t7, $t6
	sllv	$v0, $v0, $s1
.Lmerge_pixel:
	or	$s5, $s5, $v0
.Lnext_source_nibble:
	addi	$t6, $t6, 4
	sll	$t4, $t4, 4
	bne	$t4, $zero, .Lnext_destination_nibble
	sll	$zero, $zero, 0
	addi	$s2, $s2, 4
	addi	$t4, $zero, 15
	addi	$t6, $zero, 0
	lw	$s3, 0($s2)
.Lnext_destination_nibble:
	addi	$t7, $t7, 4
	sll	$t5, $t5, 4
	bne	$t5, $zero, .Lcount_pixel
	sll	$zero, $zero, 0
	sw	$s5, 0($s4)
	addi	$s4, $s4, 4
	addi	$t5, $zero, 15
	addi	$t7, $zero, 0
	lw	$s5, 0($s4)
.Lcount_pixel:
	addi	$t3, $t3, -1
	bne	$t3, $zero, .Lnext_pixel
	sll	$zero, $zero, 0
.Lend_row:
	sw	$s5, 0($s4)
	lw	$s4, 36($t0)
	lw	$v0, 52($t0)
	lw	$v1, 60($t0)
	sll	$zero, $zero, 0
	add	$v0, $v0, $v1
	srl	$v1, $v0, 5
	sll	$v1, $v1, 2
	add	$s4, $s4, $v1
	sw	$s4, 36($t0)
	andi	$v0, $v0, 0x1f
	sw	$v0, 60($t0)
	sllv	$t5, $s0, $v0
	add	$t7, $zero, $v0
	lw	$s5, 0($s4)
	lw	$s2, 32($t0)
	lw	$v0, 48($t0)
	lw	$v1, 56($t0)
	sll	$zero, $zero, 0
	add	$v0, $v0, $v1
	srl	$v1, $v0, 5
	sll	$v1, $v1, 2
	add	$s2, $s2, $v1
	sw	$s2, 32($t0)
	andi	$v0, $v0, 0x1f
	sw	$v0, 56($t0)
	sllv	$t4, $s0, $v0
	add	$t6, $zero, $v0
	lw	$s3, 0($s2)
	addi	$t2, $t2, -1
	bne	$t2, $zero, .Lnext_row
	sll	$zero, $zero, 0
	.ifndef	FFT_WORLD
.Lblit_done:
	.endif
	lui	$t0, 0x1f80
	lw	$s0, 0($t0)
	lw	$s1, 4($t0)
	lw	$s2, 8($t0)
	lw	$s3, 12($t0)
	lw	$s4, 16($t0)
	lw	$s5, 20($t0)
	lw	$s6, 24($t0)
	lw	$s7, 28($t0)
	lw	$v0, 80($t0)
	lw	$v1, 84($t0)
	lw	$fp, 88($t0)
	jr	$ra
	sll	$zero, $zero, 0
	.end	text_blit_glyph
	.size	text_blit_glyph, . - text_blit_glyph

/* Draw the 10x14 2bpp glyph_bitmap into the 4bpp image at origin (x, y in pixels, stride in
 * pixels), adding palette_offset to each nonzero pixel; rows outside [g_text_glyph_first_row,
 * g_text_glyph_row_limit) are not drawn. WORLD tests the first row before reading the row's
 * bits, so a glyph clipped at the top is drawn lower (QUIRKS.md); BATTLE reads
 * each pixel pair and then skips it. Even pixels take the low nibble. */
	.globl	text_render_glyph_to_4bpp_image
	.ent	text_render_glyph_to_4bpp_image
text_render_glyph_to_4bpp_image:
	lui	$t0, 0x1f80
	sw	$s0, 0($t0)
	sw	$s1, 4($t0)
	sw	$s2, 8($t0)
	sw	$s3, 12($t0)
	sw	$s4, 16($t0)
	sw	$s5, 20($t0)
	sw	$s6, 24($t0)
	sw	$s7, 28($t0)
	sw	$v0, 32($t0)
	sw	$v1, 36($t0)
	lui	$at, %hi(g_text_glyph_first_row)
	addu	$at, $at, $zero
	lw	$v0, %lo(g_text_glyph_first_row)($at)
	lui	$at, %hi(g_text_glyph_row_limit)
	addu	$at, $at, $zero
	lw	$v1, %lo(g_text_glyph_row_limit)($at)
	lhu	$t8, 0($a2)
	lhu	$t9, 2($a2)
	lhu	$s1, 8($a2)
	sll	$zero, $zero, 0
	srl	$s1, $s1, 1
	multu	$s1, $t9
	addi	$s0, $zero, 10
	addi	$s7, $zero, 14
	addi	$t6, $zero, 4
	lbu	$t7, 0($a0)
	mflo	$t5
	add	$t5, $t5, $a1
	addu	$t2, $zero, $zero
.Lrender_row:
	.ifdef	FFT_WORLD
	slt	$at, $t2, $v0			/* WORLD skips the row unread */
	bne	$at, $zero, .Lend_render_row
	sll	$zero, $zero, 0
	.endif
	slt	$at, $t2, $v1
	beq	$at, $zero, .Lend_render_row
	sll	$zero, $zero, 0
	addu	$t3, $zero, $zero
.Lrender_pixel:
	andi	$s3, $t7, 0xc0
	srl	$s3, $s3, 6
	beq	$s3, $zero, .Lnext_bit_pair
	sll	$zero, $zero, 0
	add	$s3, $s3, $a3
	add	$t4, $t3, $t8
	andi	$t4, $t4, 0x1
	add	$s4, $t3, $t8
	srl	$s4, $s4, 1
	add	$s4, $s4, $t5
	.ifndef	FFT_WORLD
	slt	$at, $t2, $v0			/* BATTLE reads the pair, then skips the pixel */
	bne	$at, $zero, .Lnext_bit_pair
	sll	$zero, $zero, 0
	.endif
	lbu	$s5, 0($s4)
	bne	$t4, $zero, .Lodd_pixel
	sll	$zero, $zero, 0
	andi	$s5, $s5, 0xf0
	bgez	$zero, .Lstore_pixel
	sll	$zero, $zero, 0
.Lodd_pixel:
	andi	$s5, $s5, 0xf
	sll	$s3, $s3, 4
.Lstore_pixel:
	or	$s5, $s5, $s3
	sb	$s5, 0($s4)
.Lnext_bit_pair:
	sll	$t7, $t7, 2
	addi	$t6, $t6, -1
	bne	$t6, $zero, .Lcount_render_pixel
	sll	$zero, $zero, 0
	addi	$t6, $zero, 4
	addi	$a0, $a0, 1
	lbu	$t7, 0($a0)
.Lcount_render_pixel:
	addi	$t3, $t3, 1
	bne	$t3, $s0, .Lrender_pixel
	sll	$zero, $zero, 0
.Lend_render_row:
	add	$t5, $t5, $s1
	addi	$t2, $t2, 1
	bne	$t2, $s7, .Lrender_row
	sll	$zero, $zero, 0
	lui	$t0, 0x1f80
	lw	$s0, 0($t0)
	lw	$s1, 4($t0)
	lw	$s2, 8($t0)
	lw	$s3, 12($t0)
	lw	$s4, 16($t0)
	lw	$s5, 20($t0)
	lw	$s6, 24($t0)
	lw	$s7, 28($t0)
	lw	$v0, 32($t0)
	lw	$v1, 36($t0)
	jr	$ra
	sll	$zero, $zero, 0
	.end	text_render_glyph_to_4bpp_image
	.size	text_render_glyph_to_4bpp_image, . - text_render_glyph_to_4bpp_image
