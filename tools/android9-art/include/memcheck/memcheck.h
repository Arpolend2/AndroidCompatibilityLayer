// Memcheck's client requests, as memcheck.h defines them when built with NVALGRIND (see ../valgrind.h).
#pragma once
#include <valgrind.h>
#define VALGRIND_MAKE_MEM_NOACCESS(p, s) ((void)(p), (void)(s), 0)
#define VALGRIND_MAKE_MEM_UNDEFINED(p, s) ((void)(p), (void)(s), 0)
#define VALGRIND_MAKE_MEM_DEFINED(p, s) ((void)(p), (void)(s), 0)
#define VALGRIND_COUNT_LEAKS(l, d, r, s) do { (l) = (d) = (r) = (s) = 0; } while (0)
#define VALGRIND_DO_LEAK_CHECK do { } while (0)
