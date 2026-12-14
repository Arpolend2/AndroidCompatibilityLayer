#if defined(SCOPE_PROVIDER)
int t_scope_export(void) { return 73; }
#elif defined(SCOPE_FLAG_GLOBAL)
static int t_scope_flag_impl(void) { return 91; }
static int (*t_scope_flag_resolve(void))(void) { return t_scope_flag_impl; }
int t_scope_flag_export(void) __attribute__((ifunc("t_scope_flag_resolve")));
#elif defined(SCOPE_FLAG_PROBE)
extern int t_scope_flag_export(void) __attribute__((weak));
int t_scope_probe(void) { return t_scope_flag_export ? t_scope_flag_export() : 0; }
#elif defined(SCOPE_ROOT)
int t_scope_root(void) { return 1; }
#elif defined(SCOPE_STRONG)
extern int t_scope_export(void);
int t_scope_probe(void) { return t_scope_export(); }
#else
extern int t_scope_export(void) __attribute__((weak));
int t_scope_probe(void) { return t_scope_export ? t_scope_export() : 0; }
#endif
