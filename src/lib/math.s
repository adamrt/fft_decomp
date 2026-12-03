/* The 64-bit fixed-point helpers of camera fusion: a * b / c through a 64-round restoring
 * divide, and the Q12 difference of two products, both setting g_math_overflow when the
 * result leaves 32 bits.
 *
 * Why this is assembly, not C: both use trapping addi, hand-placed nops between mfhi and the
 * next mult, and fixed t0-t4/s0-s7 registers; the divide saves s0-s7 to the scratchpad instead
 * of the stack and keeps no frame. Across the 4627 game functions matched from C, gcc 2.x
 * never emits trapping arithmetic. Its global stores use the lui/addu $at, $at, $zero form of
 * the thread routines that surround it. WORLD and BATTLE hold identical copies.
 */
	.set	noreorder
	.set	noat
	.text
	.align	2

/* Return a * b / c, truncated toward zero, from the full 64-bit product. Retail slips (see
 * QUIRKS.md): negating a negative product carries into the remainder, not the product's high
 * word; a negative c is only inverted and its +1 goes to the product; the range check runs
 * only for a negative result. */
	.globl	math_mul_div_s64
	.ent	math_mul_div_s64
math_mul_div_s64:
	mult	$a0, $a1
	lui	$t0, 0x1f80			/* scratchpad save area */
	sw	$s0, 0($t0)
	sw	$s1, 4($t0)
	sw	$s2, 8($t0)
	sw	$s3, 12($t0)
	sw	$s4, 16($t0)
	sw	$s5, 20($t0)
	sw	$s6, 24($t0)
	sw	$s7, 28($t0)
	addi	$t8, $zero, -1
	mflo	$t0				/* t1:t0 = product */
	mfhi	$t1
	addu	$t2, $zero, $zero		/* remainder */
	addu	$t3, $zero, $zero		/* t4:t3 = quotient */
	addu	$t4, $zero, $zero
	srl	$s2, $t1, 31			/* s2 = product sign */
	beq	$s2, $zero, .Lproduct_positive
	sll	$zero, $zero, 0
	xor	$t0, $t0, $t8
	xor	$t1, $t1, $t8
	addiu	$t0, $t0, 1
	bne	$t0, $zero, .Lproduct_positive
	sll	$zero, $zero, 0
	addiu	$t2, $t2, 1			/* the carry lands in the remainder */
.Lproduct_positive:
	srl	$s3, $a2, 31			/* s3 = divisor sign */
	beq	$s3, $zero, .Ldivide
	sll	$zero, $zero, 0
	xor	$a2, $a2, $t8
	addiu	$t0, $t0, 1			/* the divisor's +1 lands in the product */
.Ldivide:
	addiu	$s7, $zero, 64
.Lnext_bit:
	/* shift remainder:product left one bit */
	srl	$s4, $t0, 31
	srl	$s5, $t1, 31
	sll	$t2, $t2, 1
	beq	$s5, $zero, .Lshift_high
	sll	$zero, $zero, 0
	ori	$t2, $t2, 0x1
.Lshift_high:
	sll	$t1, $t1, 1
	beq	$s4, $zero, .Lshift_low
	sll	$zero, $zero, 0
	ori	$t1, $t1, 0x1
.Lshift_low:
	sll	$t0, $t0, 1
	/* subtract the divisor when the remainder reaches it (signed compare) */
	addiu	$s6, $zero, 0
	slt	$at, $t2, $a2
	bne	$at, $zero, .Lshift_quotient
	sll	$zero, $zero, 0
	subu	$t2, $t2, $a2
	addiu	$s6, $zero, 1
.Lshift_quotient:
	srl	$s4, $t3, 31
	sll	$t4, $t4, 1
	beq	$s4, $zero, .Lquotient_low
	sll	$zero, $zero, 0
	ori	$t4, $t4, 0x1
.Lquotient_low:
	sll	$t3, $t3, 1
	or	$t3, $t3, $s6
	addi	$s7, $s7, -1
	bne	$s7, $zero, .Lnext_bit
	sll	$zero, $zero, 0
	/* negate a negative result; flag a quotient high word other than 0 or -1 */
	xor	$s2, $s3, $s2
	beq	$s2, $zero, .Lreturn
	sll	$zero, $zero, 0
	beq	$t4, $zero, .Lnegate
	sll	$zero, $zero, 0
	addiu	$t4, $t4, 1
	beq	$t4, $zero, .Lnegate
	sll	$zero, $zero, 0
	addi	$t4, $zero, 1
	lui	$at, %hi(g_math_overflow)
	addu	$at, $at, $zero
	sw	$t4, %lo(g_math_overflow)($at)
.Lnegate:
	xor	$t3, $t3, $t8
	addiu	$t3, $t3, 1
.Lreturn:
	addu	$v0, $zero, $t3
	lui	$t0, 0x1f80
	lw	$s0, 0($t0)
	lw	$s1, 4($t0)
	lw	$s2, 8($t0)
	lw	$s3, 12($t0)
	lw	$s4, 16($t0)
	lw	$s5, 20($t0)
	lw	$s6, 24($t0)
	lw	$s7, 28($t0)
	jr	$ra
	sll	$zero, $zero, 0
	.end	math_mul_div_s64
	.size	math_mul_div_s64, . - math_mul_div_s64

/* Return (a * b - c * d) >> 12 from the 64-bit difference; flag a difference whose high word
 * shifted right 12 is neither 0 nor -1. */
	.globl	math_cross_product_q12
	.ent	math_cross_product_q12
math_cross_product_q12:
	mult	$a0, $a1
	mflo	$a0				/* a1:a0 = a * b */
	mfhi	$a1
	sll	$zero, $zero, 0
	sll	$zero, $zero, 0
	mult	$a2, $a3
	mflo	$a2				/* a3:a2 = c * d */
	mfhi	$a3
	sltu	$t0, $a0, $a2			/* borrow */
	subu	$v0, $a0, $a2
	subu	$v1, $a1, $a3
	subu	$v1, $v1, $t0
	addu	$t0, $zero, $v1
	sra	$t0, $t0, 12
	beq	$t0, $zero, .Lin_range
	sll	$zero, $zero, 0
	addiu	$t0, $t0, 1
	beq	$t0, $zero, .Lin_range
	sll	$zero, $zero, 0
	addi	$t0, $zero, 1
	lui	$at, %hi(g_math_overflow)
	addu	$at, $at, $zero
	sw	$t0, %lo(g_math_overflow)($at)
.Lin_range:
	sll	$v1, $v1, 20
	srl	$v0, $v0, 12
	or	$v0, $v0, $v1
	jr	$ra
	sll	$zero, $zero, 0
	.end	math_cross_product_q12
	.size	math_cross_product_q12, . - math_cross_product_q12
