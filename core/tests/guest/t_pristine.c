/* The ARM syscall and PLT call of a library whose instructions must stay as they are. */
extern int getpid(void);
extern long syscall(long nr, ...);
extern void _exit(int status) __attribute__((noreturn));

/* Match DroidGuard's two ELF exports. The fixture has a name of its own. */
void Java_com_google_ccc_abuse_droidguard_DroidGuard_initNative(void) {}
void Java_com_google_ccc_abuse_droidguard_DroidGuard_closeNative(void) {}

__attribute__((naked)) int t_pristine_pid(void)
{
    __asm__("push {r7, lr}\n"
            "mov r7, #20\n"
            "svc #0\n"
            "pop {r7, pc}\n");
}

int t_pristine_libc_pid(void)
{
    return getpid();
}

/*
 * A thread-pointer read whose value is only the base of the load after it (arm/mg_patch.c, "at its use"): where the host
 * has hardware breakpoints the loader leaves it as it is with none on it, the read gives the host's register and the
 * load's fault is answered; elsewhere it is patched as in any other library. Either way the thread pointer's slot 0, the
 * thread pointer itself.
 */
__attribute__((naked)) void *t_pristine_tp_self(void)
{
    __asm__("mrc p15, 0, r0, c13, c0, 3\n"
            "ldr r0, [r0, #0]\n"
            "bx lr\n");
}

/*
 * Such a use as the host leaves it, without the read: r0 a processor's number (2), the load through it at +4 (ARM) or +2
 * (Thumb), which the tests record as a read's use (mg_patch_record_tp_at_use).
 */
__attribute__((naked)) void *t_pristine_tp_use(void)
{
    __asm__("mov r0, #2\n"
            "ldr r0, [r0, #0]\n"
            "bx lr\n");
}

__attribute__((naked, target("thumb"))) void *t_pristine_tp_use_thumb(void)
{
    __asm__("movs r0, #2\n"
            "ldr r0, [r0, #0]\n"
            "bx lr\n");
}

/*
 * DroidGuard's syscall() (libd4B1BB84DDE6C.so's +0x2dfc, and libd794F4D46EB14.so's +0x1f7c): the number in r0, the
 * arguments in r1 to r3 and on the stack, as bionic's syscall() takes them, and its one svc 0, left as the file has it
 * and stopped at a hardware breakpoint on a phone. And what its VM writes into memory of its own and calls to end its
 * process: exit_group by that stub, and data after the call (0x59616d61 on the Lumia 930), which a return runs.
 */
__attribute__((visibility("hidden"))) long t_pristine_syscall(long nr, ...);
__attribute__((visibility("hidden"))) void t_pristine_exit_thunk(int status);
__asm__(".text\n"
        ".arm\n"
        ".p2align 2\n"
        ".globl t_pristine_syscall\n"
        ".hidden t_pristine_syscall\n"
        ".type t_pristine_syscall, %function\n"
        "t_pristine_syscall:\n"
        "1:\n"
        "mov ip, sp\n"
        "push {r4, r5, r6, r7}\n"
        "mov r7, r0\n"
        "mov r0, r1\n"
        "mov r1, r2\n"
        "mov r2, r3\n"
        "ldm ip, {r3, r4, r5, r6}\n"
        "svc #0\n"
        "pop {r4, r5, r6, r7}\n"
        "bx lr\n"
        ".size t_pristine_syscall, .-t_pristine_syscall\n"
        ".globl t_pristine_exit_thunk\n"
        ".hidden t_pristine_exit_thunk\n"
        ".type t_pristine_exit_thunk, %function\n"
        "t_pristine_exit_thunk:\n"
        "push {r4, lr}\n"
        "mov r1, r0\n"
        "adr r4, 1b\n"
        "mov r0, #248\n"
        "blx r4\n"
        ".word 0x59616d61\n"
        ".word 0\n"
        ".size t_pristine_exit_thunk, .-t_pristine_exit_thunk\n");

/*
 * The process's end three ways, each as a native method of DroidGuard's class is called (its JNIEnv and class first: the
 * core's guarded call, mg_tests.c): exit_group by that stub, as its VM makes it; exit_group by libc's syscall(); _exit.
 */
void t_pristine_exit_group(void *env, void *cls, int status)
{
    (void)env;
    (void)cls;
    t_pristine_exit_thunk(status);
}

void t_pristine_syscall_exit(void *env, void *cls, int status)
{
    (void)env;
    (void)cls;
    syscall(248, status);
}

void t_pristine_libc_exit(void *env, void *cls, int status)
{
    (void)env;
    (void)cls;
    _exit(status);
}
