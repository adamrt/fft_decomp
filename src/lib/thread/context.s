/* The resident thread switch and its accessors. thread_yield saves the callee-saved registers,
 * k0, k1, gp, sp, fp and ra into the current thread record and resumes the next running slot;
 * the accessors return the current $gp for a new thread's saved context, the current thread's
 * parameters 1 to 3, and the running flags of the previous and a given slot. Records are 1024
 * bytes (thread id << 10) from g_threads.
 *
 * Why this is assembly, not C: thread_yield loads sp, gp, fp, k0 and k1, which C cannot
 * assign. Every symbol load is lui $at / addu $at, $at, $zero / lw, a shape no compiled or
 * PsyQ function in the game contains; $at is named directly under noat and t0/t1 are fixed
 * scratch registers. WORLD's accessors index records with trapping add and addi, which gcc
 * 2.x never emits in the game's C. Both programs place this code in an unbroken run of
 * hand-written routines after the C scheduler. WORLD adds the record offset with add and
 * BATTLE with addu; the previous-slot check keeps addi in both, so slot 0 reads the record
 * before g_threads.
 */
	.set	noreorder
	.set	noat
	.text
	.align	2

/* Save this thread's context, step to the next slot whose is_running is set and resume it.
 * WORLD scans 17 slots and BATTLE 16; wrapping past the last resumes slot 0 (the main loop)
 * without testing its flag. Each switch first runs the event input hook. */
	.globl	thread_yield
	.ent	thread_yield
thread_yield:
	lui	$at, %hi(g_thread_current_id)
	addu	$at, $at, $zero
	lw	$t0, %lo(g_thread_current_id)($at)
	sll	$zero, $zero, 0
	sll	$t0, $t0, 10
	lui	$at, %hi(g_threads)
	addu	$at, $at, $zero
	lw	$t1, %lo(g_threads)($at)
	sll	$zero, $zero, 0
	addu	$t0, $t0, $t1
	sw	$s0, 16($t0)			/* saved_s0 .. saved_s7 */
	sw	$s1, 20($t0)
	sw	$s2, 24($t0)
	sw	$s3, 28($t0)
	sw	$s4, 32($t0)
	sw	$s5, 36($t0)
	sw	$s6, 40($t0)
	sw	$s7, 44($t0)
	sw	$k0, 48($t0)
	sw	$k1, 52($t0)
	sw	$gp, 56($t0)			/* global_pointer */
	sw	$sp, 60($t0)			/* stack_pointer */
	sw	$fp, 64($t0)			/* frame_pointer */
	sw	$ra, 68($t0)			/* code_pointer */
.Lnext_slot:
	addiu	$t0, $t0, 1024
	lui	$at, %hi(g_thread_current_id)
	addu	$at, $at, $zero
	lw	$t2, %lo(g_thread_current_id)($at)
	sll	$zero, $zero, 0
	addiu	$t2, $t2, 1
	lui	$at, %hi(g_thread_current_id)
	addu	$at, $at, $zero
	sw	$t2, %lo(g_thread_current_id)($at)
	.ifdef	FFT_WORLD
	ori	$t3, $zero, 17
	.else
	ori	$t3, $zero, 16
	.endif
	beq	$t2, $t3, .Lwrap
	sll	$zero, $zero, 0
	lw	$t3, 72($t0)			/* is_running */
	sll	$zero, $zero, 0
	bne	$zero, $t3, .Lresume
	sll	$zero, $zero, 0
	j	.Lnext_slot
	sll	$zero, $zero, 0
.Lwrap:
	lui	$at, %hi(g_threads)
	addu	$at, $at, $zero
	lw	$t0, %lo(g_threads)($at)
	lui	$at, %hi(g_thread_current_id)
	addu	$at, $at, $zero
	sw	$zero, %lo(g_thread_current_id)($at)
.Lresume:
	jal	script_route_event_input
	sll	$zero, $zero, 0
	lui	$at, %hi(g_thread_current_id)
	addu	$at, $at, $zero
	lw	$t0, %lo(g_thread_current_id)($at)
	sll	$zero, $zero, 0
	sll	$t0, $t0, 10
	lui	$at, %hi(g_threads)
	addu	$at, $at, $zero
	lw	$t1, %lo(g_threads)($at)
	sll	$zero, $zero, 0
	addu	$t0, $t0, $t1
	lw	$s0, 16($t0)
	lw	$s1, 20($t0)
	lw	$s2, 24($t0)
	lw	$s3, 28($t0)
	lw	$s4, 32($t0)
	lw	$s5, 36($t0)
	lw	$s6, 40($t0)
	lw	$s7, 44($t0)
	lw	$k0, 48($t0)
	lw	$k1, 52($t0)
	lw	$gp, 56($t0)
	lw	$sp, 60($t0)
	lw	$fp, 64($t0)
	lw	$ra, 68($t0)
	sll	$zero, $zero, 0
	jr	$ra
	sll	$zero, $zero, 0
	.end	thread_yield
	.size	thread_yield, . - thread_yield

	.globl	thread_current_get_global_pointer
	.ent	thread_current_get_global_pointer
thread_current_get_global_pointer:
	addu	$v0, $gp, $zero
	jr	$ra
	sll	$zero, $zero, 0
	.end	thread_current_get_global_pointer
	.size	thread_current_get_global_pointer, . - thread_current_get_global_pointer

	.globl	thread_current_get_parameter_1
	.ent	thread_current_get_parameter_1
thread_current_get_parameter_1:
	lui	$at, %hi(g_thread_current_id)
	addu	$at, $at, $zero
	lw	$t0, %lo(g_thread_current_id)($at)
	sll	$zero, $zero, 0
	sll	$t0, $t0, 10
	lui	$at, %hi(g_threads)
	addu	$at, $at, $zero
	lw	$t1, %lo(g_threads)($at)
	sll	$zero, $zero, 0
	.ifdef	FFT_WORLD
	add	$t0, $t0, $t1
	.else
	addu	$t0, $t0, $t1
	.endif
	lw	$v0, 0($t0)		/* function_parameter_1 */
	jr	$ra
	sll	$zero, $zero, 0
	.end	thread_current_get_parameter_1
	.size	thread_current_get_parameter_1, . - thread_current_get_parameter_1

	.globl	thread_current_get_parameter_2
	.ent	thread_current_get_parameter_2
thread_current_get_parameter_2:
	lui	$at, %hi(g_thread_current_id)
	addu	$at, $at, $zero
	lw	$t0, %lo(g_thread_current_id)($at)
	sll	$zero, $zero, 0
	sll	$t0, $t0, 10
	lui	$at, %hi(g_threads)
	addu	$at, $at, $zero
	lw	$t1, %lo(g_threads)($at)
	sll	$zero, $zero, 0
	.ifdef	FFT_WORLD
	add	$t0, $t0, $t1
	.else
	addu	$t0, $t0, $t1
	.endif
	lw	$v0, 4($t0)		/* function_parameter_2 */
	jr	$ra
	sll	$zero, $zero, 0
	.end	thread_current_get_parameter_2
	.size	thread_current_get_parameter_2, . - thread_current_get_parameter_2

	.globl	thread_current_get_parameter_3
	.ent	thread_current_get_parameter_3
thread_current_get_parameter_3:
	lui	$at, %hi(g_thread_current_id)
	addu	$at, $at, $zero
	lw	$t0, %lo(g_thread_current_id)($at)
	sll	$zero, $zero, 0
	sll	$t0, $t0, 10
	lui	$at, %hi(g_threads)
	addu	$at, $at, $zero
	lw	$t1, %lo(g_threads)($at)
	sll	$zero, $zero, 0
	.ifdef	FFT_WORLD
	add	$t0, $t0, $t1
	.else
	addu	$t0, $t0, $t1
	.endif
	lw	$v0, 8($t0)		/* function_parameter_3 */
	jr	$ra
	sll	$zero, $zero, 0
	.end	thread_current_get_parameter_3
	.size	thread_current_get_parameter_3, . - thread_current_get_parameter_3

	.globl	thread_is_previous_running
	.ent	thread_is_previous_running
thread_is_previous_running:
	lui	$at, %hi(g_thread_current_id)
	addu	$at, $at, $zero
	lw	$t0, %lo(g_thread_current_id)($at)
	sll	$zero, $zero, 0
	addi	$t0, $t0, -1
	sll	$t0, $t0, 10
	lui	$at, %hi(g_threads)
	addu	$at, $at, $zero
	lw	$t1, %lo(g_threads)($at)
	sll	$zero, $zero, 0
	.ifdef	FFT_WORLD
	add	$t0, $t0, $t1
	.else
	addu	$t0, $t0, $t1
	.endif
	lw	$v0, 72($t0)		/* is_running */
	jr	$ra
	sll	$zero, $zero, 0
	.end	thread_is_previous_running
	.size	thread_is_previous_running, . - thread_is_previous_running

	.globl	thread_is_running_asm
	.ent	thread_is_running_asm
thread_is_running_asm:
	sll	$t0, $a0, 10
	lui	$at, %hi(g_threads)
	addu	$at, $at, $zero
	lw	$t1, %lo(g_threads)($at)
	sll	$zero, $zero, 0
	.ifdef	FFT_WORLD
	add	$t0, $t0, $t1
	.else
	addu	$t0, $t0, $t1
	.endif
	lw	$v0, 72($t0)		/* is_running */
	jr	$ra
	sll	$zero, $zero, 0
	.end	thread_is_running_asm
	.size	thread_is_running_asm, . - thread_is_running_asm
