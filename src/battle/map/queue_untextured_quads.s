/* BATTLE 0x8012d568..0x8012d877: map_queue_untextured_quads, hand-written.
 *
 * Queues one mesh part's untextured quads (POLY_F4) like map_queue_untextured_triangles, with
 * AVSZ4. Inputs: g_map_part_untextured_quad_positions/_count. The call-counter word
 * g_map_queue_call_count follows this routine in the original image.
 *
 * Why this is assembly, not C: across the 4627 game functions matched from C, gcc 2.x never
 * emits trapping add/addi/sub or a jr ra before a function's end. This routine has 20 trapping
 * instructions and returns at word 43 of 196, with its loop body after the return; the four
 * queues also share a call-counter word inside .text (g_map_queue_call_count), the triangle
 * queues save s0/s1/s3 around an empty s2 slot, and all four reuse argument registers as
 * locals. PsyQ's hand-written library routines show the same marks; Square wrote these four
 * as one family, one per primitive type.
 */
	.set	noreorder
	.set	noat
	.text
	.align	2
	.globl	map_queue_untextured_quads
	.ent	map_queue_untextured_quads
map_queue_untextured_quads:
	addiu	$sp, $sp, -64
	sw	$s0, 60($sp)
	sw	$s1, 56($sp)
	sw	$s2, 52($sp)
	sw	$s3, 48($sp)
	sw	$s4, 44($sp)
	sw	$s5, 40($sp)
	lui	$t0, %hi(g_map_queue_call_count)
	addiu	$t0, $t0, %lo(g_map_queue_call_count)
	lw	$t1, 0($t0)
	lui	$s2, %hi(g_map_current_darkness_color)
	lw	$s2, %lo(g_map_current_darkness_color)($s2)
	lui	$s4, %hi(g_map_untextured_otz_mask)
	lw	$s4, %lo(g_map_untextured_otz_mask)($s4)
	lui	$s5, %hi(g_map_untextured_fixed_ot_index)
	lw	$s5, %lo(g_map_untextured_fixed_ot_index)($s5)
	addi	$s3, $a2, -1
	andi	$s3, $s3, 0xe00
	srl	$s3, $s3, 9
	addi	$s0, $a2, 512
	andi	$s0, $s0, 0x3ff
	andi	$a2, $a2, 0xc00
	srl	$a2, $a2, 10
	beq	$s0, $zero, .Lcount_call
	sll	$zero, $zero, 0
	ori	$a2, $zero, 0x4
.Lcount_call:
	addi	$t1, $t1, 1
	sw	$t1, 0($t0)
	lui	$s1, %hi(g_map_part_untextured_quad_positions)
	lw	$s1, %lo(g_map_part_untextured_quad_positions)($s1)
	lui	$t6, %hi(g_map_part_untextured_quad_count)
	lw	$t6, %lo(g_map_part_untextured_quad_count)($t6)
	addi	$a1, $a1, -24
.Lnext_quad:
	addi	$t6, $t6, -1
	bgez	$t6, .Ltransform
	sll	$zero, $zero, 0
	lw	$s5, 40($sp)
	lw	$s4, 44($sp)
	lw	$s3, 48($sp)
	lw	$s2, 52($sp)
	lw	$s1, 56($sp)
	lw	$s0, 60($sp)
	addiu	$sp, $sp, 64
	jr	$ra
	sll	$zero, $zero, 0
.Ltransform:
	lwc2	$0, 0($s1)
	lwc2	$1, 4($s1)
	addi	$s1, $s1, 8
	addi	$a1, $a1, 24
	.word	0x4a480012		/* MVMVA sf=1 RT*V0+TR */
	lh	$a3, 6($s1)
	sb	$s2, 4($a1)
	srl	$t0, $s2, 8
	sb	$t0, 5($a1)
	srl	$t0, $s2, 16
	sb	$t0, 6($a1)
	mfc2	$t0, $25
	mfc2	$t1, $26
	mfc2	$t9, $27
	lwc2	$0, 0($s1)
	lwc2	$1, 4($s1)
	addi	$s1, $s1, 8
	sll	$t8, $t1, 16
	.word	0x4a480012		/* MVMVA sf=1 RT*V0+TR */
	sh	$t0, 8($a1)
	sh	$t1, 10($a1)
	or	$t8, $t0, $t8
	mtc2	$t8, $12
	mtc2	$t9, $16
	mfc2	$t2, $25
	mfc2	$t3, $26
	mfc2	$t9, $27
	lwc2	$0, 0($s1)
	lwc2	$1, 4($s1)
	addi	$s1, $s1, 8
	sll	$t8, $t3, 16
	.word	0x4a480012		/* MVMVA sf=1 RT*V0+TR */
	sh	$t2, 12($a1)
	sh	$t3, 14($a1)
	or	$t8, $t2, $t8
	mtc2	$t8, $13
	mtc2	$t9, $17
	mfc2	$t4, $25
	mfc2	$t5, $26
	mfc2	$t9, $27
	lwc2	$0, 0($s1)
	lwc2	$1, 4($s1)
	sll	$t8, $t5, 16
	addi	$s1, $s1, 8
	.word	0x4a480012		/* MVMVA sf=1 RT*V0+TR */
	sh	$t4, 16($a1)
	sh	$t5, 18($a1)
	or	$t8, $t4, $t8
	mtc2	$t8, $14
	mtc2	$t9, $18
	mfc2	$v0, $25
	mfc2	$v1, $26
	mfc2	$t9, $27
	sll	$t8, $t5, 16
	or	$t8, $t4, $t8
	sh	$v0, 20($a1)
	sh	$v1, 22($a1)
	mtc2	$t8, $14
	mtc2	$t9, $19
	andi	$t7, $a3, 0x3ffc
	srlv	$t8, $t7, $s3
	andi	$t8, $t8, 0x4
	bne	$t8, $zero, .Lnext_quad
	srlv	$t7, $t7, $a2
	andi	$t7, $t7, 0x400
	bne	$t7, $zero, .Lnext_quad
	sll	$zero, $zero, 0
	sll	$zero, $zero, 0
	.word	0x4b400006		/* NCLIP */
	bgez	$t0, .Ltest_top
	sll	$zero, $zero, 0
	bgez	$t2, .Ltest_top
	sll	$zero, $zero, 0
	bgez	$t4, .Ltest_top
	sll	$zero, $zero, 0
	bgez	$v0, .Ltest_top
	sll	$zero, $zero, 0
	j	.Lnext_quad
	sll	$zero, $zero, 0
.Ltest_top:
	bgez	$t1, .Ltest_right
	sll	$zero, $zero, 0
	bgez	$t3, .Ltest_right
	sll	$zero, $zero, 0
	bgez	$t5, .Ltest_right
	sll	$zero, $zero, 0
	bgez	$v1, .Ltest_right
	sll	$zero, $zero, 0
	j	.Lnext_quad
	sll	$zero, $zero, 0
.Ltest_right:
	addi	$t0, $t0, -640
	bltz	$t0, .Ltest_back_face
	addi	$t2, $t2, -640
	bltz	$t2, .Ltest_back_face
	addi	$t4, $t4, -640
	bltz	$t4, .Ltest_back_face
	addi	$v0, $v0, -640
	bltz	$v0, .Ltest_back_face
	sll	$zero, $zero, 0
	j	.Lnext_quad
	sll	$zero, $zero, 0
.Ltest_back_face:
	mfc2	$t8, $24
	addi	$t1, $t1, -480
	bltz	$t8, .Lnext_quad
	addi	$t3, $t3, -480
	bltz	$t1, .Ldepth
	addi	$t5, $t5, -480
	bltz	$t3, .Ldepth
	addi	$v1, $v1, -480
	bltz	$t5, .Ldepth
	sll	$zero, $zero, 0
	bltz	$v1, .Ldepth
	sll	$zero, $zero, 0
	j	.Lnext_quad
	sll	$zero, $zero, 0
.Ldepth:
	sll	$zero, $zero, 0
	sll	$zero, $zero, 0
	.word	0x4b68002e		/* AVSZ4 */
	mfc2	$t9, $7
	sll	$zero, $zero, 0
	bltz	$t9, .Lnext_quad
	sll	$zero, $zero, 0
	addu	$t8, $t9, $zero
	addi	$t9, $t9, -384
	bgez	$t9, .Lnext_quad
	sll	$zero, $zero, 0
	and	$t8, $t8, $s4
	or	$t8, $t8, $s5
	sll	$t8, $t8, 2
	addu	$t0, $a0, $zero
	add	$a0, $a0, $t8
	j	.Llink
	sll	$zero, $zero, 0
	j	.Llink
	sll	$zero, $zero, 0
.Llink:
	lui	$t8, 0xff
	ori	$t8, $t8, 0xffff
	lui	$t9, 0xff00
	lw	$v1, 0($a1)
	lw	$v0, 0($a0)
	and	$v1, $v1, $t9
	and	$v0, $v0, $t8
	or	$v1, $v1, $v0
	sw	$v1, 0($a1)
	lw	$v0, 0($a0)
	and	$t1, $a1, $t8
	and	$v0, $v0, $t9
	or	$v0, $v0, $t1
	sw	$v0, 0($a0)
	addu	$a0, $t0, $zero
	j	.Lnext_quad
	sll	$zero, $zero, 0
	.end	map_queue_untextured_quads
	.size	map_queue_untextured_quads, . - map_queue_untextured_quads
