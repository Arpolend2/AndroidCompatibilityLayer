extern const unsigned char *glGetString(unsigned int name);
extern void *eglGetProcAddress(const char *name);

const unsigned char *t_gpu_string(unsigned int name, int by_address)
{
    const unsigned char *(*get)(unsigned int) = by_address ? eglGetProcAddress("glGetString") : glGetString;
    const unsigned char *volatile value = get ? get(name) : 0;
    return value;
}
