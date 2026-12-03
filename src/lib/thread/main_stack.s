/* Calling g_thread_call_target on the main loop's stack. A thread's own stack is under 1 KB;
 * this dispatch lets a thread run deep callbacks on the stack of thread 0 instead.
 *
 * Why this is assembly, not C: it assigns sp, keeps the caller's ra in a word inside .text
 * rather than on a stack, and calls through a register with a0-a3 untouched, none of which C
 * can express. That word (g_thread_call_return_address) is the second of two zero words after
 * the routine; nothing reads the first. Its symbol loads use the lui/addu $at, $at, $zero form
 * of the thread context switch and accessors, which no compiled function in the game
 * contains. WORLD and BATTLE hold identical copies at the end of their run of hand-written
 * routines.
 */
	.set	noreorder
	.set	noat
	.text
	.align	2

/* Call g_thread_call_target with this call's a0-a3. From thread 0 it calls directly; from
 * another thread it moves sp to 16 bytes below thread 0's saved stack pointer for the call.
 * Arguments beyond a0-a3 are not copied across. ra is saved first in
 * g_thread_call_return_address on both paths, but only the direct path restores it from
 * there, so a nested direct call overwrites it. */
	.globl	thread_call_on_main_stack
	.ent	thread_call_on_main_stack
thread_call_on_main_stack:
	lui	$at, %hi(g_thread_call_return_address)
	addu	$at, $at, $zero
	sw	$ra, %lo(g_thread_call_return_address)($at)
	lui	$at, %hi(g_thread_current_id)
	addu	$at, $at, $zero
	lw	$t0, %lo(g_thread_current_id)($at)
	sll	$zero, $zero, 0
	beq	$t0, $zero, .Lcall_directly
	sll	$zero, $zero, 0
	lui	$at, %hi(g_threads)
	addu	$at, $at, $zero
	lw	$t0, %lo(g_threads)($at)
	sll	$zero, $zero, 0
	lw	$t0, 60($t0)			/* thread 0's stack_pointer */
	sll	$zero, $zero, 0
	addi	$t0, $t0, -16
	sw	$sp, 4($t0)
	sw	$ra, 8($t0)
	addu	$sp, $t0, $zero
	lui	$at, %hi(g_thread_call_target)
	addu	$at, $at, $zero
	lw	$t0, %lo(g_thread_call_target)($at)
	sll	$zero, $zero, 0
	jalr	$t0
	sll	$zero, $zero, 0
	lw	$ra, 8($sp)
	lw	$sp, 4($sp)
	jr	$ra
	sll	$zero, $zero, 0
.Lcall_directly:
	lui	$at, %hi(g_thread_call_target)
	addu	$at, $at, $zero
	lw	$t0, %lo(g_thread_call_target)($at)
	sll	$zero, $zero, 0
	jalr	$t0
	sll	$zero, $zero, 0
	lui	$at, %hi(g_thread_call_return_address)
	addu	$at, $at, $zero
	lw	$ra, %lo(g_thread_call_return_address)($at)
	sll	$zero, $zero, 0
	jr	$ra
	sll	$zero, $zero, 0
	.end	thread_call_on_main_stack
	.size	thread_call_on_main_stack, . - thread_call_on_main_stack

