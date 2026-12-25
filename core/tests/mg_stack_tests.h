/* The tests of the threads' stacks' region and of a stack told to the host as a thread's (mg_stack_tests.c). */
#ifndef MG_STACK_TESTS_H
#define MG_STACK_TESTS_H

#include "mg_tests.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The threads' stacks' region (mg_base.c) on any host: stacks given out from pieces of 16 MB best fit, laid out as a thread's
 * stack is for Android code, reused by size, the region grown a piece at a time to its most and its empty pieces released,
 * and taken and given back by eight threads at once. And on Windows, a stack of the region told to the host as the
 * calling thread's (mg_thread_stack_tell): what Windows says of the thread's stack then and after, and on x64 a function
 * run there -- Windows' calls, an exception caught by a frame's handler, and its guard page's first touch, which is
 * STATUS_STACK_OVERFLOW while the stack is told (and a plain guard page's violation while it is not). Returns the number of
 * failed checks and adds the number made to *checks.
 */
int mg_stack_tests_run(mg_test_sink sink, void *user, int *checks);

#ifdef __cplusplus
}
#endif

#endif
