// Valgrind's client requests, as valgrind.h defines them when built with NVALGRIND: nothing runs under
// Valgrind in Megler. ART (libartbase/base/memory_tool.h) includes this on a build without ASan.
#pragma once
#define RUNNING_ON_VALGRIND 0U
#define VALGRIND_DISCARD_TRANSLATIONS(addr, len) do { (void)(addr); (void)(len); } while (0)
