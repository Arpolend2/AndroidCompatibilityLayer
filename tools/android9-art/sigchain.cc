// libsigchain's three functions (art/sigchainlib/sigchain.h), for ART as Megler loads it: a library, not the main
// executable. Android's libsigchain.so interposes sigaction(), signal() and sigprocmask() for the whole process, so that
// ART's handlers stay first whatever an app installs; that needs it ahead of libc in every library's lookup, which a
// library Megler loads is not. Here ART's special handlers are kept, in the order given, and one handler of this file's
// is installed for each signal they are for: it calls them in turn and, when none claims the signal, does what the
// handler that was there before would have (or the default). EnsureFrontOfChain installs it again.
//
// A fault does not come through sigaction's handler under Megler: Megler's layer takes every fault first and repairs
// what is its own (pages it flips, gives back, fills), and an app's own handler never sees one. What it does not repair
// it hands to MeglerHandleFault below (core/src/bionic/mg_libc_misc.c, mg_signal_runtime_fault), which runs ART's special
// handlers for the signal -- the fault manager's, whose implicit null and stack-overflow checks are faults -- and says
// whether one claimed it.

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <string.h>

#include "sigchain.h"

namespace art {

namespace {

constexpr int kMaxSignal = 65;
constexpr int kMaxSpecial = 4;

struct Chain {
  bool installed;
  struct sigaction previous;
  SigchainAction special[kMaxSpecial];
  int count;
};

Chain chains[kMaxSignal];
pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

void Handler(int signo, siginfo_t* info, void* context) {
  if (signo <= 0 || signo >= kMaxSignal) return;
  Chain& c = chains[signo];
  for (int i = 0; i < c.count; i++) {
    sigset_t previous_mask;
    pthread_sigmask(SIG_SETMASK, &c.special[i].sc_mask, &previous_mask);
    bool handled = c.special[i].sc_sigaction(signo, info, context);
    pthread_sigmask(SIG_SETMASK, &previous_mask, nullptr);
    if (handled) return;
  }
  // None claimed it: the handler that was there before, or the signal's default.
  if (c.previous.sa_flags & SA_SIGINFO) {
    if (c.previous.sa_sigaction != nullptr) {
      c.previous.sa_sigaction(signo, info, context);
      return;
    }
  } else if (c.previous.sa_handler != SIG_IGN && c.previous.sa_handler != SIG_DFL) {
    c.previous.sa_handler(signo);
    return;
  } else if (c.previous.sa_handler == SIG_IGN) {
    return;
  }
  struct sigaction dfl;
  memset(&dfl, 0, sizeof(dfl));
  dfl.sa_handler = SIG_DFL;
  sigaction(signo, &dfl, nullptr);
}

void Install(int signo) {
  Chain& c = chains[signo];
  struct sigaction sa, old;
  memset(&sa, 0, sizeof(sa));
  sa.sa_sigaction = Handler;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESTART;
  sigfillset(&sa.sa_mask);
  if (sigaction(signo, &sa, &old) == 0 && !(old.sa_flags & SA_SIGINFO && old.sa_sigaction == Handler)) {
    c.previous = old;
  }
  c.installed = true;
}

}  // namespace

extern "C" void AddSpecialSignalHandlerFn(int signal, SigchainAction* sa) {
  if (signal <= 0 || signal >= kMaxSignal || sa == nullptr) return;
  pthread_mutex_lock(&lock);
  Chain& c = chains[signal];
  if (c.count < kMaxSpecial) c.special[c.count++] = *sa;
  if (!c.installed) Install(signal);
  pthread_mutex_unlock(&lock);
}

extern "C" void RemoveSpecialSignalHandlerFn(int signal, bool (*fn)(int, siginfo_t*, void*)) {
  if (signal <= 0 || signal >= kMaxSignal) return;
  pthread_mutex_lock(&lock);
  Chain& c = chains[signal];
  for (int i = 0; i < c.count; i++) {
    if (c.special[i].sc_sigaction == fn) {
      for (int j = i + 1; j < c.count; j++) c.special[j - 1] = c.special[j];
      c.count--;
      break;
    }
  }
  pthread_mutex_unlock(&lock);
}

// A fault Megler's layer did not repair, for ART's special handlers of `signal` (the fault manager's for SIGSEGV), with
// the siginfo and the ucontext as Linux's kernel lays them out: nonzero when one claimed it, and the thread goes on with
// the registers the ucontext holds then. Called on the faulting thread, inside the layer's fault handler; the masks the
// handlers asked for are not set (no signal of the layer's is taken there). Exported from libart.so for the layer
// (artvm/mg_artvm.c looks it up), as libsigchain's own handler is what calls them on Android.
extern "C" __attribute__((visibility("default"))) int MeglerHandleFault(int signal, siginfo_t* info, void* context) {
  if (signal <= 0 || signal >= kMaxSignal) return 0;
  Chain& c = chains[signal];
  for (int i = 0; i < c.count; i++) {
    if (c.special[i].sc_sigaction(signal, info, context)) return 1;
  }
  return 0;
}

extern "C" void EnsureFrontOfChain(int signal) {
  if (signal <= 0 || signal >= kMaxSignal) return;
  pthread_mutex_lock(&lock);
  Install(signal);
  pthread_mutex_unlock(&lock);
}

}  // namespace art
