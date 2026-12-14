int JNI_OnLoad(void ***vm, void *reserved)
{
    void ***env;
    int (*get_env)(void ***, void ****, int) = (int (*)(void ***, void ****, int))(*vm)[6];
    void *(*find_class)(void ***, const char *);
    (void)reserved;
    if (get_env(vm, &env, 0x10006) != 0 || !env) return -1;
    find_class = (void *(*)(void ***, const char *))(*env)[6];
    return find_class(env, "t/Refuse") && find_class(env, "u/Sub") ? 0x10006 : -1;
}
