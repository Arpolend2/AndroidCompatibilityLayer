/*
 * What a library's code is told of the graphics processor by glGetString through its import of libGLESv2.so's, as a game's
 * engine asks (core/src/ndk/mg_gpuname.c; core/tests/mg_tests.c, test_gpu_name_guest). Built twice by tools/build-guest.sh:
 * libt_gpuname.so, an app's, which is told Android's name of it, and libwebviewchromium_t.so, which stands for the
 * WebView's Chromium and is told the host's as before.
 */
const unsigned char *glGetString(unsigned name);

/* (Kept after the call, so that the call is no tail call: the core tells whose code asked by where the call returns to.) */
const char *volatile t_gl_last;

const char *t_gl_string(unsigned name)
{
    const char *s = (const char *)glGetString(name);
    t_gl_last = s;
    return s;
}
