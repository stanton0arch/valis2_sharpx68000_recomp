/*
 * Fibers: the system's fibers on Windows, ucontext elsewhere.
 */
#if !defined(_WIN32) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700 /* ucontext */
#endif

#include "native/fiber.h"

#include <stdint.h>
#include <stdlib.h>

#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

struct v2_fiber {
    void *handle;
    void (*entry)(void *param);
    void *param;
};

static v2_fiber g_thread;
static bool g_thread_converted; /* the thread was made a fiber here */

static VOID CALLBACK fiber_start(LPVOID param)
{
    v2_fiber *f = param;

    f->entry(f->param);
    abort(); /* an entry never returns */
}

v2_fiber *v2_fiber_thread(void)
{
    if (g_thread.handle != NULL) {
        return &g_thread;
    }
    if (IsThreadAFiber()) {
        g_thread.handle = GetCurrentFiber();
    } else {
        g_thread.handle = ConvertThreadToFiberEx(NULL, FIBER_FLAG_FLOAT_SWITCH);
        g_thread_converted = g_thread.handle != NULL;
    }
    return g_thread.handle != NULL ? &g_thread : NULL;
}

void v2_fiber_thread_done(void)
{
    if (g_thread_converted) {
        ConvertFiberToThread();
        g_thread_converted = false;
    }
    g_thread.handle = NULL;
}

v2_fiber *v2_fiber_create(size_t stack_size, void (*entry)(void *param), void *param)
{
    v2_fiber *f = calloc(1, sizeof *f);

    if (f == NULL) {
        return NULL;
    }
    f->entry = entry;
    f->param = param;
    /* The stack is reserved whole and committed as it grows. */
    f->handle = CreateFiberEx(64 * 1024, stack_size, FIBER_FLAG_FLOAT_SWITCH, fiber_start, f);
    if (f->handle == NULL) {
        free(f);
        return NULL;
    }
    return f;
}

void v2_fiber_destroy(v2_fiber *f)
{
    if (f != NULL && f != &g_thread) {
        DeleteFiber(f->handle);
        free(f);
    }
}

void v2_fiber_switch(v2_fiber *from, v2_fiber *to)
{
    (void)from;
    SwitchToFiber(to->handle);
}

#else

#if defined(__clang__)
#pragma clang diagnostic ignored "-Wdeprecated-declarations" /* ucontext, on macOS */
#endif

#include <ucontext.h>

struct v2_fiber {
    ucontext_t context;
    void *stack;
    void (*entry)(void *param);
    void *param;
};

static v2_fiber g_thread; /* its context is saved there when it switches away */

/* makecontext passes int arguments: the fiber's address in two halves. */
static void fiber_start(unsigned high, unsigned low)
{
    v2_fiber *f = (v2_fiber *)(((uintptr_t)high << 16 << 16) | (uintptr_t)low);

    f->entry(f->param);
    abort(); /* an entry never returns */
}

v2_fiber *v2_fiber_thread(void)
{
    return &g_thread;
}

void v2_fiber_thread_done(void)
{
}

v2_fiber *v2_fiber_create(size_t stack_size, void (*entry)(void *param), void *param)
{
    v2_fiber *f = calloc(1, sizeof *f);
    const uintptr_t self = (uintptr_t)f;

    if (f == NULL) {
        return NULL;
    }
    f->stack = malloc(stack_size);
    if (f->stack == NULL || getcontext(&f->context) != 0) {
        free(f->stack);
        free(f);
        return NULL;
    }
    f->entry = entry;
    f->param = param;
    f->context.uc_stack.ss_sp = f->stack;
    f->context.uc_stack.ss_size = stack_size;
    f->context.uc_link = NULL;
    makecontext(&f->context, (void (*)(void))fiber_start, 2, (unsigned)(self >> 16 >> 16),
                (unsigned)(self & 0xFFFFFFFFu));
    return f;
}

void v2_fiber_destroy(v2_fiber *f)
{
    if (f != NULL && f != &g_thread) {
        free(f->stack);
        free(f);
    }
}

void v2_fiber_switch(v2_fiber *from, v2_fiber *to)
{
    swapcontext(&from->context, &to->context);
}

#endif
