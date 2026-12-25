// The two things ART takes from bionic's private bionic_tls.h and __get_tls.h (android-9.0.0_r47): the slot it keeps
// Thread::Current() in and the inline read of the thread pointer. Megler's guest thread pointer has 16 slots
// (core/src/ld/mg_ld_internal.h, MG_TCB_SLOTS) and its loader turns this mrc into a read of it (core/src/arm/mg_patch.c),
// so ART's slot is slot 7, as on Android 9. Megler uses 0, 1 and 5 as bionic does and 13 to 15 for itself.
#pragma once

enum {
  TLS_SLOT_SELF = 0,
  TLS_SLOT_THREAD_ID,
  TLS_SLOT_ERRNO,
  TLS_SLOT_OPENGL_API = 3,
  TLS_SLOT_OPENGL = 4,
  TLS_SLOT_BIONIC_PREINIT = TLS_SLOT_OPENGL_API,
  TLS_SLOT_STACK_GUARD = 5,
  TLS_SLOT_DLERROR,
  TLS_SLOT_ART_THREAD_SELF,
  TLS_SLOT_TSAN,
  BIONIC_TLS_SLOTS
};
static_assert(TLS_SLOT_ART_THREAD_SELF == 7, "Android 9's slot for ART's Thread::Current()");

#if defined(__arm__)
#define __get_tls() ({ void** __val; __asm__("mrc p15, 0, %0, c13, c0, 3" : "=r"(__val)); __val; })
#else
#error "Megler's ART is built for 32-bit ARM"
#endif
