/* Thread accessors: the current $gp for a new thread's saved context, the current thread's
 * parameters 1 to 3, and the running flags of the previous and a given thread slot. Records
 * are 1024 bytes (thread id << 10) from g_threads.
 *
 * Why this is assembly, not C: every symbol load is lui $at / addu $at, $at, $zero / lw, a
 * shape no other function in the game contains, compiled or PsyQ. $at is named directly
 * under noat, t0/t1 are fixed scratch registers, and WORLD's copy indexes the record with
 * trapping add and addi, which gcc 2.x never emits in the game's C. Both programs place these
 * in an unbroken run of hand-written code between the thread context switch and the 64-round
 * divide. WORLD adds the record offset with add and BATTLE with addu; the previous-slot
 * check keeps addi in both, so slot 0 reads the record before g_threads.
 */
	.set	noreorder
	.set	noat
	.text
	.align	2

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
