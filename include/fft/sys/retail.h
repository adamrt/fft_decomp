#ifndef RETAIL_H
#define RETAIL_H

/* Retail code that depends on a value its C never supplies: a pointer read through while NULL,
 * or a local, argument or return value left in a register; or that writes past a local into
 * stack padding. */

/* Each mark expands here to the C that compiles to the original bytes, and its ps1_value argument,
 * what the PS1 finds in that register, documents and is not compiled. A build that does not run
 * on the PS1 defines the marks before this header (with -include) to supply what the PS1 found:
 * low kernel RAM for RETAIL_READS_NULL, ps1_value for the others. */

/* The original reads through p without testing it, and p can be NULL: the PS1 then reads its
 * kernel RAM at the bottom of the address space. */
#ifndef RETAIL_READS_NULL
#    define RETAIL_READS_NULL(p) (p)
#endif

/* Declares a local the original never sets (or a struct local with a member it never sets): it
 * reads whatever its register or stack slot held, ps1_value. */
#ifndef RETAIL_UNSET_LOCAL
#    define RETAIL_UNSET_LOCAL(type, name, ps1_value) type name
#endif

/* Marks, where a path starts to fill it, a local that RETAIL_UNSET_LOCAL cannot declare there
 * because other paths share it: the members the path never sets read ps1_value. */
#ifndef RETAIL_STALE_LOCAL
#    define RETAIL_STALE_LOCAL(name, ps1_value) ((void)0)
#endif

/* Calls function with no argument: the callee reads whatever $a0 held, ps1_value. */
#ifndef RETAIL_CALL_UNSET_ARG
#    define RETAIL_CALL_UNSET_ARG(function, ps1_value) ((void (*)(void))(function))()
#endif

/* Ends a path that returns nothing from a function whose caller uses the result: it gets whatever
 * $v0 held, ps1_value. */
#ifndef RETAIL_UNSET_RETURN
#    define RETAIL_UNSET_RETURN(ps1_value)
#endif

/* Runs call, which writes past a local into stack padding the PS1 never reads. Another compiler
 * may put a live local there, so a build that does not run on the PS1 leaves the call out. */
#ifndef RETAIL_WRITES_STACK_PADDING
#    define RETAIL_WRITES_STACK_PADDING(call) (call)
#endif

#endif
