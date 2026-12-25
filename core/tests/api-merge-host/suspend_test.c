#include "../../include/megler.h"
#include "../../src/host/mg_host.h"
#include <assert.h>
#include <stdio.h>

static int sequence[8], length, timeout;
static u64 deadline;
static bool settle_result;

void mg_dvm_gc_app_frozen(bool frozen) { sequence[length++] = frozen ? 1 : 3; }
bool mg_sqlite_settle(int ms) { sequence[length++] = 2; timeout = ms; return settle_result; }
void mg_sqlite_resume(void) { sequence[length++] = 4; }
u64 mg_time_monotonic_ns(void) { return 123; }
bool mg_mem_write_back_all_until(u64 until) { sequence[length++] = 5; deadline = until; return false; }
void mg_java_suspending(void) { sequence[length++] = 6; }

int main(void)
{
    settle_result = false;
    assert(!megler_settle_databases(27));
    assert(timeout == 27 && length == 2 && sequence[0] == 1 && sequence[1] == 2);
    megler_resume_databases();
    assert(length == 4 && sequence[2] == 3 && sequence[3] == 4);

    length = 0;
    settle_result = true;
    assert(megler_settle_databases(0));
    assert(timeout == 0 && length == 2 && sequence[0] == 1 && sequence[1] == 2);
    megler_resume_databases();
    assert(length == 4 && sequence[2] == 3 && sequence[3] == 4);

    length = 0;
    megler_settle_files();
    assert(length == 2 && sequence[0] == 5 && sequence[1] == 6);
    assert(deadline == 1000000123ull);
    puts("Suspend API checks passed");
    return 0;
}
