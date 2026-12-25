/*
 * Weak imports and where the loader looks for them, as bionic's linker looks (tools/build-guest.sh builds this five
 * times; mg_tests.c, test_weak_imports): the global group (RTLD_GLOBAL), then the library's local group -- the closure
 * of the library its load began with -- and nowhere else; a library neither holds leaves the import 0.
 *
 * libt_weakdef.so (DEF) is React Native's libreactnative.so as Discord Phoenix has it: folly's sdallocx, a variable (a
 * pointer to jemalloc's function, 0 where there is none) in its .bss, and two functions.
 * libt_weakglob.so (GLOB) is opened with RTLD_GLOBAL; libt_weaksib.so (SIB) is needed by the root beside the user.
 * libt_weakuse.so (USE), liblibdiscord_wasm_host.so's part: folly's weak sdallocx, called for a sized free when it is
 * there; weak imports of the others' functions; and a strong one of libt_weakdef.so's. It needs none of them.
 * libt_weakroot.so (ROOT) needs libt_weaksib.so and then libt_weakuse.so.
 */
#include <stddef.h>

#if defined(DEF)
void (*sdallocx)(void *, size_t, int) = 0;
int t_weakdef_target(void) { return 5; }
int t_weakdef_strong(void) { return 77; }
#elif defined(GLOB)
int t_weak_from_global(void) { return 42; }
#elif defined(SIB)
int t_weak_sibling(void) { return 9; }
#elif defined(USE)
extern void free(void *p);
extern void sdallocx(void *p, size_t n, int flags) __attribute__((weak));
extern int t_weakdef_target(void) __attribute__((weak));
extern int t_weak_from_global(void) __attribute__((weak));
extern int t_weak_sibling(void) __attribute__((weak));
extern int t_weakdef_strong(void);

/* What the import was bound to: 0 when nothing in its groups has it. */
void *t_weakuse_sdallocx(void) { return (void *)sdallocx; }
/* folly's sizedFree: jemalloc's sized free when it is there, else free. 1 when it took sdallocx. */
int t_weakuse_sized_free(void *p, size_t n)
{
    if (sdallocx) {
        sdallocx(p, n, 0);
        return 1;
    }
    free(p);
    return 0;
}
int t_weakuse_target(void) { return t_weakdef_target ? t_weakdef_target() : -1; }
int t_weakuse_global(void) { return t_weak_from_global ? t_weak_from_global() : -1; }
int t_weakuse_sibling(void) { return t_weak_sibling ? t_weak_sibling() : -1; }
int t_weakuse_strong(void) { return t_weakdef_strong(); }
#else
int t_weakroot_here(void) { return 1; }
#endif
