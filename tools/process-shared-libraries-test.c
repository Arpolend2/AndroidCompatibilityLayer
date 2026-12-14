#include "../core/src/dvm/mg_dvm_internal.h"
#include "../core/src/host/mg_host.h"
#include <stdio.h>
#include <string.h>

static int check(bool value, const char *what)
{
    if (!value) fprintf(stderr, "FAIL: %s\n", what);
    return value ? 0 : 1;
}

int main(int argc, char **argv)
{
    int failed = 0;
    size_t size = 0;
    u8 *duplicate;
    mg_dvm_class *app, *first, *second;
    if (argc != 2) return 2;
    failed += check(mg_dvm_start(NULL, 0), "start DVM");
    mg_dvm_app_follows();
    failed += check(!mg_dvm_add_app_library_file("missing-library.dex"), "reject missing library");
    failed += check(mg_dvm_add_app_libraries_scope(21) == 0, "missing library not inherited");
    failed += check(mg_dvm_add_app_library_file(argv[1]), "add app library");
    failed += check(mg_dvm_add_app_libraries_scope(0) == -1, "reject app scope");
    failed += check(mg_dvm_add_app_libraries_scope(21) == 1, "inherit in first process");
    failed += check(mg_dvm_add_app_libraries_scope(22) == 1, "inherit in second process");
    failed += check(!mg_dvm_class_exists_scope("junit/framework/Assert", 23), "foreign scope remains isolated");
    duplicate = mg_file_read_all(argv[1], &size);
    failed += check(duplicate && mg_dvm_add_dex_scope(duplicate, size, "app-duplicate.dex", 21),
                    "add duplicate app definition");
    app = mg_dvm_find_class("junit/framework/Assert");
    first = mg_dvm_find_class_scope("junit/framework/Assert", 21);
    second = mg_dvm_find_class_scope("junit/framework/Assert", 22);
    failed += check(app && first && second && app != first && first != second && app != second,
                    "each process has its own class");
    failed += check(first && first->dex && strstr(first->dex->name, "android.test.base.dex"),
                    "shared library takes precedence over app definition");
    if (!failed) puts("Process shared-library host tests passed");
    return failed ? 1 : 0;
}
