#ifndef ONLOAD_CONSUMER
static int calls;

int JNI_OnLoad(void *vm, void *reserved)
{
    (void)reserved;
    if (!vm) return -1;
    calls++;
    return 0x10006;
}

int t_onload_calls(void) { return calls; }
#else
extern int t_onload_calls(void);
int t_onload_dependency_calls(void) { return t_onload_calls(); }
#endif
