/*
 * Fibers: C functions that run on stacks of their own and hand the thread to
 * one another explicitly, so that one may stop in the middle of its work and
 * be resumed later from where it stopped.
 *
 * The routines rewritten in C run so when they replace the translated code
 * (see native/rewrite.h): a rewrite that has to let time pass (a wait, a long
 * piece of work the interrupts must be able to cut) hands the thread back to
 * the emulation loop, and is resumed when the CPU reaches it again.
 *
 * All the fibers of a thread belong to it: v2_fiber_thread() makes the
 * calling thread's own fiber, the one the others hand the thread back to.
 */
#ifndef V2_NATIVE_FIBER_H
#define V2_NATIVE_FIBER_H

#include <stdbool.h>
#include <stddef.h>

typedef struct v2_fiber v2_fiber;

/* The calling thread's fiber (made on the first call); NULL when it cannot be made. */
v2_fiber *v2_fiber_thread(void);
/* Gives the thread back its plain state once no other fiber is needed (no effect otherwise). */
void v2_fiber_thread_done(void);

/*
 * A new fiber that will run entry(param) on a stack of stack_size bytes when
 * it is first switched to; entry must never return (it switches away for
 * good instead). NULL when out of memory.
 */
v2_fiber *v2_fiber_create(size_t stack_size, void (*entry)(void *param), void *param);
/* Frees a fiber that is not running (whatever it was doing is abandoned). */
void v2_fiber_destroy(v2_fiber *f);

/* Stops the fiber from (the one running) and runs to, from where it stopped. */
void v2_fiber_switch(v2_fiber *from, v2_fiber *to);

#endif
