/* BATTLE 0x8012cc54..0x8012cf43: map_queue_textured_triangles, hand-written.
 *
 * Queues one mesh part's textured triangles into the ordering table. map.c's
 * draw_map points g_map_part_textured_triangle_positions/_normals/_count at the
 * part, loads the camera rotation and translation into the GTE, and calls
 *   map_queue_textured_triangles(otag, &gt3[part start], yaw, &unused)
 * The POLY_GT3 packets were filled with uv, clut and tpage when the mesh was
 * loaded; this routine writes only screen positions, link words and (for lit
 * polygons) colors.
 *
 * Per triangle (positions record: three {x, y, z, pad} vertices, the second
 * vertex's pad holding polygon_flags; normals record: three SVECTORs):
 *   - MVMVA RT*V+TR for each vertex. The projection is orthographic: MAC1/MAC2
 *     are the screen x/y and MAC3 the depth. They are copied to SXY0-2/SZ1-3 by
 *     hand so NCLIP and AVSZ3 can run on them.
 *   - skip when polygon_flags hides it at this yaw (yaw band and resting-yaw
 *     bits), when all three x or all three y are negative, when no x is below
 *     640 or no y below 480, when NCLIP is negative (back face), or when OTZ is
 *     negative or 384 or more;
 *   - NCT from the normals (loaded only when polygon_flags bit 0 is set), link
 *     the packet into otag[OTZ], and store the three colors when bit 0 is set.
 *
 * Retail behavior kept (see QUIRKS.md):
 *   - xy0 and xy1 are stored before the hide test and xy2 after it, so a hidden
 *     triangle's packet keeps a stale xy2.
 *   - NCT runs for unlit triangles too, on whatever V0-V2 hold; only the color
 *     stores are skipped, and later code sees the GTE state it leaves.
 *   - The fourth argument is never read (a3 is reused for polygon_flags), and
 *     the routine counts its calls in g_map_queue_call_count, which nothing
 *     reads.
 *   - The arithmetic uses trapping addi. The body sits after the jr ra: the
 *     loop test branches forward into it.
 *
 * Why this is assembly, not C: across the 4627 game functions matched from C, gcc 2.x never
 * emits trapping add/addi/sub or a jr ra before a function's end. This routine has 19 trapping
 * instructions and returns at word 35 of 188, with its loop body after the return; the four
 * queues also share a call-counter word inside .text (g_map_queue_call_count), the triangle
 * queues save s0/s1/s3 around an empty s2 slot, and all four reuse argument registers as
 * locals. PsyQ's hand-written library routines show the same marks; Square wrote these four
 * as one family, one per primitive type.
 *
 * Registers across the loop:
 *   a0 otag (a0 + OTZ*4 while linking, t0 holds the base)
 *   a1 current POLY_GT3 packet       s0 current positions vertex
 *   s1 current normals record        t6 triangles left
 *   a2 resting-yaw diagonal (0-3, or 4 when the camera is between diagonals)
 *   s3 yaw band (0-7)                a3 polygon_flags, then t7 a copy
 *   t0-t5 vertex screen x/y          t9/t8 depth and packed SXY scratch
 */
	.set	noreorder
	.set	noat
	.text
	.align	2
	.globl	map_queue_textured_triangles
	.ent	map_queue_textured_triangles
map_queue_textured_triangles:
	addiu	$sp, $sp, -64
	sw	$s0, 60($sp)
	sw	$s1, 56($sp)
	sw	$s3, 48($sp)
	lui	$s1, %hi(g_map_part_textured_triangle_normals)
	lw	$s1, %lo(g_map_part_textured_triangle_normals)($s1)
	lui	$t0, %hi(g_map_queue_call_count)
	addiu	$t0, $t0, %lo(g_map_queue_call_count)
	lw	$t1, 0($t0)
	/* s3 = yaw band ((yaw - 1) & 0xe00) >> 9; a2 = resting diagonal yaw >> 10,
	 * or 4 (bit 14, which no mesh sets) unless (yaw + 0x200) & 0x3ff is 0 */
	addi	$s3, $a2, -1
	andi	$s3, $s3, 0xe00
	srl	$s3, $s3, 9
	addi	$s0, $a2, 512
	andi	$s0, $s0, 0x3ff
	andi	$a2, $a2, 0xc00
	srl	$a2, $a2, 10
	beq	$s0, $zero, .Lcount_call
	sll	$zero, $zero, 0
	ori	$a2, $zero, 4
.Lcount_call:
	addi	$t1, $t1, 1
	sw	$t1, 0($t0)
	addu	$s0, $zero, $zero
	lui	$t6, %hi(g_map_part_textured_triangle_count)
	lw	$t6, %lo(g_map_part_textured_triangle_count)($t6)
	lui	$s0, %hi(g_map_part_textured_triangle_positions)
	lw	$s0, %lo(g_map_part_textured_triangle_positions)($s0)
	/* the loop advances both pointers before use */
	addi	$s1, $s1, -24
	addi	$a1, $a1, -40
.Lnext_triangle:
	addi	$t6, $t6, -1
	bgez	$t6, .Ltransform
	sll	$zero, $zero, 0
	lw	$s3, 48($sp)
	lw	$s1, 56($sp)
	lw	$s0, 60($sp)
	addiu	$sp, $sp, 64
	jr	$ra
	sll	$zero, $zero, 0

.Ltransform:
	/* vertex 0 */
	lwc2	$0, 0($s0)		/* VXY0 */
	lwc2	$1, 4($s0)		/* VZ0 */
	addi	$s0, $s0, 8
	addi	$a1, $a1, 40
	.word	0x4a480012		/* MVMVA sf=1: RT * V0 + TR */
	lh	$a3, 6($s0)		/* polygon_flags (vertex 1's pad) */
	addi	$s1, $s1, 24
	mfc2	$t0, $25		/* MAC1: x0 */
	mfc2	$t1, $26		/* MAC2: y0 */
	mfc2	$t9, $27		/* MAC3: z0 */
	/* vertex 1 */
	lwc2	$0, 0($s0)
	lwc2	$1, 4($s0)
	addi	$s0, $s0, 8
	sll	$t8, $t1, 16
	.word	0x4a480012		/* MVMVA sf=1: RT * V0 + TR */
	or	$t8, $t0, $t8
	mtc2	$t8, $12		/* SXY0 */
	mtc2	$t9, $17		/* SZ1 */
	sh	$t0, 8($a1)		/* xy0 */
	sh	$t1, 10($a1)
	mfc2	$t2, $25		/* x1 */
	mfc2	$t3, $26		/* y1 */
	mfc2	$t9, $27		/* z1 */
	/* vertex 2 */
	lwc2	$0, 0($s0)
	lwc2	$1, 4($s0)
	sll	$t8, $t3, 16
	addi	$s0, $s0, 8
	.word	0x4a480012		/* MVMVA sf=1: RT * V0 + TR */
	sh	$t2, 20($a1)		/* xy1 */
	sh	$t3, 22($a1)
	or	$t8, $t2, $t8
	mtc2	$t8, $13		/* SXY1 */
	mtc2	$t9, $18		/* SZ2 */
	mfc2	$t4, $25		/* x2 */
	mfc2	$t5, $26		/* y2 */
	mfc2	$t9, $27		/* z2 */
	sll	$t8, $t5, 16
	or	$t8, $t4, $t8
	mtc2	$t8, $14		/* SXY2 */
	mtc2	$t9, $19		/* SZ3 */

	/* hidden in this yaw band (bit 2 + s3) or at this resting diagonal (bit 10 + a2) */
	andi	$t7, $a3, 0x3ffc
	srlv	$t8, $t7, $s3
	andi	$t8, $t8, 0x4
	bne	$t8, $zero, .Lnext_triangle
	srlv	$t7, $t7, $a2
	andi	$t7, $t7, 0x400
	bne	$t7, $zero, .Lnext_triangle
	sll	$zero, $zero, 0
	sh	$t4, 32($a1)		/* xy2, only for a shown triangle */
	sh	$t5, 34($a1)
	.word	0x4b400006		/* NCLIP */

	/* reject when every x is negative */
	bgez	$t0, .Ltest_top
	sll	$zero, $zero, 0
	bgez	$t2, .Ltest_top
	sll	$zero, $zero, 0
	bgez	$t4, .Ltest_top
	sll	$zero, $zero, 0
	j	.Lnext_triangle
	sll	$zero, $zero, 0
.Ltest_top:
	/* reject when every y is negative */
	bgez	$t1, .Ltest_right
	sll	$zero, $zero, 0
	bgez	$t3, .Ltest_right
	sll	$zero, $zero, 0
	bgez	$t5, .Ltest_right
	sll	$zero, $zero, 0
	j	.Lnext_triangle
	sll	$zero, $zero, 0
.Ltest_right:
	/* reject when no x is below 640 */
	addi	$t0, $t0, -640
	bltz	$t0, .Ltest_back_face
	addi	$t2, $t2, -640
	bltz	$t2, .Ltest_back_face
	addi	$t4, $t4, -640
	bltz	$t4, .Ltest_back_face
	sll	$zero, $zero, 0
	j	.Lnext_triangle
	sll	$zero, $zero, 0
.Ltest_back_face:
	/* reject a back face (MAC0 < 0), then when no y is below 480 */
	mfc2	$t8, $24		/* MAC0: NCLIP */
	addi	$t1, $t1, -480
	bltz	$t8, .Lnext_triangle
	addi	$t3, $t3, -480
	bltz	$t1, .Ldepth
	addi	$t5, $t5, -480
	bltz	$t3, .Ldepth
	sll	$zero, $zero, 0
	bltz	$t5, .Ldepth
	sll	$zero, $zero, 0
	j	.Lnext_triangle
	sll	$zero, $zero, 0
.Ldepth:
	sll	$zero, $zero, 0
	sll	$zero, $zero, 0
	.word	0x4b58002d		/* AVSZ3 */
	mfc2	$t9, $7			/* OTZ */
	sll	$zero, $zero, 0
	/* reject OTZ < 0 or OTZ >= 384 */
	bltz	$t9, .Lnext_triangle
	sll	$zero, $zero, 0
	addu	$t8, $t9, $zero
	addi	$t9, $t9, -384
	bgez	$t9, .Lnext_triangle
	sll	$zero, $zero, 0

	/* lit (polygon_flags bit 0): load the three normals for NCT */
	addu	$t7, $a3, $zero
	andi	$v1, $t7, 0x1
	beq	$v1, $zero, .Llight
	sll	$zero, $zero, 0
	lwc2	$2, 8($s1)		/* VXY1 */
	lwc2	$3, 12($s1)		/* VZ1 */
	lwc2	$4, 16($s1)		/* VXY2 */
	lwc2	$5, 20($s1)		/* VZ2 */
	lwc2	$0, 0($s1)		/* VXY0 */
	lwc2	$1, 4($s1)		/* VZ0 */
.Llight:
	/* NCT runs whether or not the normals were loaded */
	addu	$t0, $a0, $zero
	sll	$t8, $t8, 2
	.word	0x4ad80420		/* NCT */
	add	$a0, $a0, $t8		/* &otag[OTZ] */
	j	.Llink
	sll	$zero, $zero, 0
	/* unreachable */
	j	.Llink
	sll	$zero, $zero, 0
.Llink:
	/* addPrim: packet tag takes otag[OTZ]'s link, otag[OTZ] points at the packet */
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

	/* lit: store RGB0-2 as the vertex colors, keeping the packet's code byte */
	andi	$v1, $t7, 0x1
	beq	$v1, $zero, .Lcontinue
	sll	$zero, $zero, 0
	mfc2	$t0, $20		/* RGB0 */
	mfc2	$t1, $21		/* RGB1 */
	mfc2	$t2, $22		/* RGB2 */
	sh	$t0, 4($a1)		/* r0 g0 */
	sh	$t1, 16($a1)		/* r1 g1 */
	sh	$t2, 28($a1)		/* r2 g2 */
	srl	$t0, $t0, 16
	srl	$t1, $t1, 16
	srl	$t2, $t2, 16
	sb	$t0, 6($a1)		/* b0 */
	sb	$t1, 18($a1)		/* b1 */
	sb	$t2, 30($a1)		/* b2 */
	j	.Lcontinue
	sll	$zero, $zero, 0
.Lcontinue:
	j	.Lnext_triangle
	sll	$zero, $zero, 0
	.end	map_queue_textured_triangles
	.size	map_queue_textured_triangles, . - map_queue_textured_triangles
