#!/usr/bin/env python3
"""
Megler's changes to Android 9's ART sources, made in place before the build (tools/android9-art.sh). Each is found by
the text it goes after, made once (a marker comment says it is there), and refused loudly when that text is not found.

class_linker.cc: what an app built for a later Android names that Android 9's boot classes lack, found as Megler's own
runtime finds it (core/src/dvm/mg_dvm_class.c):
  - java.nio's covariant returns: ByteBuffer.position(I)Ljava/nio/ByteBuffer; is Buffer's position(I)Ljava/nio/Buffer;
    (Java 9 gave the buffers their own; Android 9's libcore has only Buffer's, which returns the same buffer);
  - a static method or static field a boot class lacks is megler.members.<the class>'s of the same name and signature,
    the class's or one of its superclasses' (core/framework-overlay/megler/members), for app code only.

native/java_lang_Class.cc: Class.forName from the framework finds the app's classes. Megler's runtime has the app, the
framework and libcore in one namespace, and its framework names the app's classes by name alone (megler.ResInflate's
drawables, Fragment.instantiate, megler.AppRunner's components). A name the boot class loader or the framework's (the
system class loader) does not have is looked for in the app's class loader as well, the one Megler says
(MeglerSetAppLoader, artvm/mg_artvm.c).
"""
import sys
from pathlib import Path

art = Path(sys.argv[1])
MARK = '// MEGLER: '

def patch(rel, edits):
    p = art / rel
    s = p.read_text(encoding='utf-8')
    changed = False
    for tag, anchor, text, where in edits:
        if MARK + tag in s:
            continue
        if s.count(anchor) != 1:
            sys.exit(f'patch-art: {rel}: the text for {tag} is there {s.count(anchor)} times, not once')
        s = s.replace(anchor, text + anchor if where == 'before' else text if where == 'replace' else anchor + text)
        changed = True
    if changed:
        p.write_text(s, encoding='utf-8')
        print(f'patch-art: patched {rel}')


def unpatch(rel, edits):
    """Edits made here once and taken back since: where a tree still has one (its marker is there), the text it put in is
    made the text it replaced again. A tree fetched since never had them; one patched before has them taken out."""
    p = art / rel
    s = p.read_text(encoding='utf-8')
    changed = False
    for tag, anchor, text, where in edits:
        if MARK + tag not in s:
            continue
        made = text + anchor if where == 'before' else text if where == 'replace' else anchor + text
        if s.count(made) != 1:
            sys.exit(f'patch-art: {rel}: the retired edit {tag} is there, not as it was made: take it out by hand')
        s = s.replace(made, anchor)
        changed = True
    if changed:
        p.write_text(s, encoding='utf-8')
        print(f'patch-art: retired edits taken out of {rel}')

HELPERS = '''
// MEGLER: fallbacks (tools/android9-art/patch-art.py)
// What an app built for a later Android names that Android 9's boot classes lack, found as Megler's runtime finds it.
// MEGLER: platform (the boot class path's loader, or the system class loader, which has Megler's framework)
static bool MeglerIsPlatform(ObjPtr<mirror::ClassLoader> l) REQUIRES_SHARED(Locks::mutator_lock_) {
  if (l == nullptr) {
    return true;
  }
  jobject system = Runtime::Current()->GetSystemClassLoader();
  return system != nullptr && l.Ptr() == Thread::Current()->DecodeJObject(system).Ptr();
}

static ObjPtr<mirror::Class> MeglerMembersOf(ClassLinker* linker,
                                             ObjPtr<mirror::Class> k,
                                             ObjPtr<mirror::ClassLoader> class_loader)
    REQUIRES_SHARED(Locks::mutator_lock_) {
  std::string storage;
  std::string members = std::string("Lmegler/members/") + (k->GetDescriptor(&storage) + 1);
  Thread* self = Thread::Current();
  StackHandleScope<1> hs(self);
  Handle<mirror::ClassLoader> loader(hs.NewHandle(class_loader));
  ObjPtr<mirror::Class> found = linker->FindClass(self, members.c_str(), loader);
  if (found == nullptr) {
    self->ClearException();
  }
  return found;
}

static ArtMethod* MeglerFallbackMethod(ClassLinker* linker,
                                       ObjPtr<mirror::Class> klass,
                                       ObjPtr<mirror::DexCache> dex_cache,
                                       ObjPtr<mirror::ClassLoader> class_loader,
                                       uint32_t method_idx,
                                       PointerSize pointer_size)
    REQUIRES_SHARED(Locks::mutator_lock_) {
  const DexFile& dex_file = *dex_cache->GetDexFile();
  const DexFile::MethodId& id = dex_file.GetMethodId(method_idx);
  const char* name = dex_file.GetMethodName(id);
  std::string sig = dex_file.GetMethodSignature(id).ToString();
  std::string storage;
  const char* descriptor = klass->GetDescriptor(&storage);
  if (strncmp(descriptor, "Ljava/nio/", 10) == 0) {
    static const char* const kNames[] = { "position", "limit", "mark", "reset", "clear", "flip", "rewind" };
    size_t close = sig.find(')');
    if (close != std::string::npos && sig.compare(close + 1, std::string::npos, descriptor) == 0) {
      for (const char* n : kNames) {
        if (strcmp(name, n) == 0) {
          std::string want = sig.substr(0, close + 1) + "Ljava/nio/Buffer;";
          ArtMethod* m = klass->FindClassMethod(name, want, pointer_size);
          if (m != nullptr) {
            return m;
          }
        }
      }
    }
  }
  if (class_loader == nullptr || !MeglerIsPlatform(klass->GetClassLoader()) || klass->IsInterface()) {
    return nullptr;
  }
  for (ObjPtr<mirror::Class> k = klass; k != nullptr && MeglerIsPlatform(k->GetClassLoader()); k = k->GetSuperClass()) {
    ObjPtr<mirror::Class> members = MeglerMembersOf(linker, k, class_loader);
    if (members != nullptr) {
      ArtMethod* m = members->FindClassMethod(name, sig, pointer_size);
      // (An instance method the members class has as a static one with the object first: an invoke-virtual of it calls
      // that, as MeglerMembersStatic lets it, art_method-inl.h.)
      if (m == nullptr && sig.size() > 1 && sig[0] == '(') {
        std::string k_storage;
        m = members->FindClassMethod(name, "(" + std::string(k->GetDescriptor(&k_storage)) + sig.substr(1), pointer_size);
      }
      if (m != nullptr && m->IsStatic() && m->GetDeclaringClass() == members) {
        return m;
      }
    }
  }
  return nullptr;
}

static ArtField* MeglerFallbackStaticField(ClassLinker* linker,
                                           ObjPtr<mirror::Class> klass,
                                           const char* name,
                                           const char* type,
                                           ObjPtr<mirror::ClassLoader> class_loader)
    REQUIRES_SHARED(Locks::mutator_lock_) {
  if (class_loader == nullptr || !MeglerIsPlatform(klass->GetClassLoader())) {
    return nullptr;
  }
  for (ObjPtr<mirror::Class> k = klass; k != nullptr && MeglerIsPlatform(k->GetClassLoader()); k = k->GetSuperClass()) {
    ObjPtr<mirror::Class> members = MeglerMembersOf(linker, k, class_loader);
    if (members != nullptr) {
      ArtField* f = members->FindDeclaredStaticField(name, type);
      if (f != nullptr) {
        return f;
      }
    }
  }
  return nullptr;
}

'''

patch('runtime/class_linker.cc', [
    ('fallbacks', 'ArtMethod* ClassLinker::FindResolvedMethod(ObjPtr<mirror::Class> klass,', HELPERS, 'before'),
    ('method', '''    resolved = klass->FindClassMethod(dex_cache, method_idx, image_pointer_size_);
  }
  DCHECK(resolved == nullptr || resolved->GetDeclaringClassUnchecked() != nullptr);''', '''
  // MEGLER: method
  if (resolved == nullptr) {
    resolved = MeglerFallbackMethod(this, klass, dex_cache, class_loader, method_idx, image_pointer_size_);
  }''', 'after'),
    ('field', '''    resolved = is_static ? mirror::Class::FindStaticField(self, klass, name, type)
                         : klass->FindInstanceField(name, type);
  }
''', '''  // MEGLER: field
  if (resolved == nullptr && is_static) {
    const DexFile::FieldId& field_id = dex_file.GetFieldId(field_idx);
    resolved = MeglerFallbackStaticField(this, klass, dex_file.GetFieldName(field_id),
                                         dex_file.GetFieldTypeDescriptor(field_id), class_loader);
  }
''', 'after'),
    ('fieldjls', '''  resolved = mirror::Class::FindField(self, klass, name, type);
''', '''  // MEGLER: fieldjls
  if (resolved == nullptr) {
    resolved = MeglerFallbackStaticField(this, klass, name, type, class_loader);
  }
''', 'after'),
])

APP_LOADER = r'''// MEGLER: apploader
static jobject g_megler_app_loader = nullptr;

extern "C" void MeglerSetAppLoader(JNIEnv* env, jobject loader) {
  jobject old = g_megler_app_loader;
  g_megler_app_loader = loader != nullptr ? env->NewGlobalRef(loader) : nullptr;
  if (old != nullptr) {
    env->DeleteGlobalRef(old);
  }
}

'''

FIND = r'''  Handle<mirror::Class> c(
      hs.NewHandle(class_linker->FindClass(soa.Self(), descriptor.c_str(), class_loader)));
'''

FORNAME = r'''  // MEGLER: forname
  MutableHandle<mirror::Class> c(
      hs.NewHandle(class_linker->FindClass(soa.Self(), descriptor.c_str(), class_loader)));
  if (c == nullptr && g_megler_app_loader != nullptr) {
    ObjPtr<mirror::ClassLoader> app = soa.Decode<mirror::ClassLoader>(g_megler_app_loader);
    jobject system = Runtime::Current()->GetSystemClassLoader();
    if (app != class_loader.Get() &&
        (class_loader == nullptr ||
         (system != nullptr && class_loader.Get() == soa.Decode<mirror::ClassLoader>(system)))) {
      soa.Self()->ClearException();
      StackHandleScope<1> hs2(soa.Self());
      Handle<mirror::ClassLoader> app_loader(hs2.NewHandle(app));
      c.Assign(class_linker->FindClass(soa.Self(), descriptor.c_str(), app_loader));
    }
  }
'''

# Megler's framework is not Android's: some of its methods and classes are final where Android's are open,
# and an app that overrides one is refused (LinkageError) where it runs on a phone. TikTok Lite met five
# such in a row (Handler.sendMessageAtTime, Bitmap's, SpannableStringInternal.charAt...). A final of the
# framework's, on the system class loader, is let be overridden; libcore's, on the boot class path, are
# still enforced as on Android. tools/framework-finals.py still finds the public ones at build time.
FINAL_HELPER = '''
// MEGLER: frameworkfinal
static bool MeglerFrameworkFinal(ObjPtr<mirror::Class> c) REQUIRES_SHARED(Locks::mutator_lock_) {
  ObjPtr<mirror::ClassLoader> l = c->GetClassLoader();
  if (l == nullptr) return false;
  jobject sys = Runtime::Current()->GetSystemClassLoader();
  return sys != nullptr && Thread::Current()->DecodeJObject(sys) == l;
}

'''
patch('runtime/class_linker.cc', [
    ('frameworkfinal', 'bool ClassLinker::LoadSuperAndInterfaces(Handle<mirror::Class> klass, const DexFile& dex_file) {', FINAL_HELPER, 'before'),
    ('finalclassopen', '''  if (super->IsFinal()) {
    ThrowVerifyError(klass.Get(),
                     "Superclass %s of %s is declared final",''', '''  if (super->IsFinal() && MeglerFrameworkFinal(super)) {  // MEGLER: finalclassopen
    LOG(WARNING) << "Megler: " << klass->PrettyDescriptor() << " extends the framework's final " << super->PrettyDescriptor();
  } else
''', 'before'),
    ('finalmethodopen', '''        if (super_method->IsFinal()) {
          ThrowLinkageError(klass.Get(), "Method %s overrides final method in class %s",''', '''        if (super_method->IsFinal() && MeglerFrameworkFinal(super_method->GetDeclaringClass())) {  // MEGLER: finalmethodopen
          LOG(WARNING) << "Megler: " << virtual_method->PrettyMethod() << " overrides the framework's final " << super_method->PrettyMethod();
        } else
''', 'before'),
])

# A string constant of the app's DEX files given to its code as another: Megler's flag string-swap-<old>=<new>, or a
# compatibility profile's (core/src/dvm/mg_dvm_object.c, mg_dvm_string_swap_add; core/src/drivers/mg_java_compat.c), as
# Megler's runtime does in mg_dvm_const_string. Megler tells them before the runtime is made (MeglerStringSwapAdd,
# core/src/artvm/mg_artvm.c) and is told the first time each is given (MeglerStringSwapped), for its log.
#   - "swaphelpers", "swapresolve", "swaplookup": where the class linker makes a DEX file's string an object
#     (ResolveString, LookupString), the one way every kind of code takes a string constant: the interpreter's
#     const-string, compiled code's .bss entry and its
#     runtime call (ResolveStringFromCode), the JIT's lookup as it compiles (HSharpening: the object it finds is the one it
#     puts in its code). Exactly the old text, of printable ASCII; only in DEX files that are not the system's (/system/:
#     the boot class path, the framework, the platform's libraries, Google Play services); never inside dex2oat.
#   - "stringbss": dex2oat compiling an app's DEX file (not /system/'s) takes even the boot image's strings through the
#     oat's .bss, resolved at run time by the class linker, not straight from the boot image's intern table (Android 9's
#     kBootImageInternTable). So the code compiled ahead of time holds none of the app's strings, the swap reaches it, and
#     the oat is the same with the flag or without (and is not compiled again when it changes). Each boot image string the
#     app's code uses costs a slot of its .bss and one lookup at its first use. (An oat compiled before this patch keeps
#     its boot image strings: only a constant that is also one of the boot image's own would not be given there.)
STRING_SWAP = r'''// MEGLER: swaphelpers (tools/android9-art/patch-art.py)
namespace {
struct MeglerStringSwap {
  char from[96];
  char to[96];
  uint32_t from_length;
  uint32_t to_length;
  std::atomic<int> said;
};
MeglerStringSwap g_megler_string_swaps[4];
std::atomic<int> g_megler_string_swap_count(0);

bool MeglerSwapTextOk(const char* s, size_t n) {
  if (n == 0 || n >= sizeof(g_megler_string_swaps[0].from)) {
    return false;
  }
  for (size_t i = 0; i < n; ++i) {
    if (static_cast<unsigned char>(s[i]) < 0x20 || static_cast<unsigned char>(s[i]) > 0x7e) {
      return false;
    }
  }
  return true;
}
}  // namespace

extern "C" {
// Called the first time each swap is given, with its index (MeglerStringSwapAdd's answer) and the DEX file's location.
__attribute__((visibility("default"))) void (*MeglerStringSwapped)(int index, const char* location) = nullptr;

// Before the runtime is made: `from` (exactly) given as `to`, both printable ASCII under 96 characters. Its index, or -1.
__attribute__((visibility("default"))) int MeglerStringSwapAdd(const char* from, const char* to) {
  int n = g_megler_string_swap_count.load(std::memory_order_relaxed);
  size_t from_length = strlen(from);
  size_t to_length = strlen(to);
  if (n >= 4 || !MeglerSwapTextOk(from, from_length) || !MeglerSwapTextOk(to, to_length)) {
    return -1;
  }
  memcpy(g_megler_string_swaps[n].from, from, from_length + 1);
  memcpy(g_megler_string_swaps[n].to, to, to_length + 1);
  g_megler_string_swaps[n].from_length = static_cast<uint32_t>(from_length);
  g_megler_string_swaps[n].to_length = static_cast<uint32_t>(to_length);
  g_megler_string_swaps[n].said.store(0, std::memory_order_relaxed);
  g_megler_string_swap_count.store(n + 1, std::memory_order_release);
  return n;
}
}

// The text the code of `dex_file` is given for its string `*utf8` (modified UTF-8, `*utf16_length` units).
static void MeglerSwapString(const DexFile& dex_file, const char** utf8, uint32_t* utf16_length) {
  const int n = g_megler_string_swap_count.load(std::memory_order_acquire);
  if (LIKELY(n == 0)) {
    return;
  }
  for (int i = 0; i < n; ++i) {
    MeglerStringSwap& s = g_megler_string_swaps[i];
    // (Of ASCII alone, its units are its bytes: the same length and the same bytes are the same string.)
    if (*utf16_length != s.from_length || strcmp(*utf8, s.from) != 0) {
      continue;
    }
    if (Runtime::Current()->IsAotCompiler() || dex_file.GetLocation().compare(0, 8, "/system/") == 0) {
      return;
    }
    if (s.said.exchange(1) == 0) {
      if (MeglerStringSwapped != nullptr) {
        MeglerStringSwapped(i, dex_file.GetLocation().c_str());
      } else {
        LOG(INFO) << "Megler: the string constant \"" << s.from << "\" of " << dex_file.GetLocation() << " given as \""
                  << s.to << "\"";
      }
    }
    *utf8 = s.to;
    *utf16_length = s.to_length;
    return;
  }
}

'''

patch('runtime/class_linker.cc', [
    ('swapincludes', '#include <algorithm>\n', '#include <atomic>  // MEGLER: swapincludes\n#include <cstring>\n', 'before'),
    ('swaphelpers', '''ObjPtr<mirror::String> ClassLinker::ResolveString(dex::StringIndex string_idx,
                                                  Handle<mirror::DexCache> dex_cache) {''', STRING_SWAP, 'before'),
    ('swapresolve', '''  ObjPtr<mirror::String> string = intern_table_->InternStrong(utf16_length, utf8_data);
''', '''  MeglerSwapString(dex_file, &utf8_data, &utf16_length);  // MEGLER: swapresolve
''', 'before'),
    ('swaplookup', '''  ObjPtr<mirror::String> string =
      intern_table_->LookupStrong(Thread::Current(), utf16_length, utf8_data);
''', '''  MeglerSwapString(dex_file, &utf8_data, &utf16_length);  // MEGLER: swaplookup
''', 'before'),
])

patch('compiler/optimizing/sharpening.cc', [
    ('stringbss', '''      // AOT app compilation. Try to lookup the string without allocating if not found.
      string = class_linker->LookupString(string_index, dex_cache.Get());
      if (string != nullptr && runtime->GetHeap()->ObjectIsInBootImageSpace(string)) {''', '''      // AOT app compilation. Try to lookup the string without allocating if not found.
      string = class_linker->LookupString(string_index, dex_cache.Get());
      // MEGLER: stringbss -- an app's DEX file takes even the boot image's strings through its .bss (patch-art.py).
      if (string != nullptr && runtime->GetHeap()->ObjectIsInBootImageSpace(string) &&
          dex_file.GetLocation().compare(0, 8, "/system/") == 0) {''', 'replace'),
])

patch('runtime/native/java_lang_Class.cc', [
    ('apploader', 'static jclass Class_classForName(JNIEnv* env, jclass, jstring javaName, jboolean initialize,', APP_LOADER, 'before'),
    ('forname', FIND, FORNAME, 'replace'),
])

# Not for libcore's BootClassLoader: its findClass asks Class.classForName(name, false, null) for every class any loader
# delegates to it, and the boot class loader is not to find the app's classes (Megler's runtime leaves it out the same
# way). The first caller that is not java.lang.Class says who asks.
FROM_BOOT = r'''// MEGLER: fromboot
static bool MeglerFromBootLoader(Thread* self) REQUIRES_SHARED(Locks::mutator_lock_) {
  for (size_t n = 1; n < 8; ++n) {
    NthCallerVisitor visitor(self, n);
    visitor.WalkStack();
    if (visitor.caller == nullptr) {
      return false;
    }
    std::string storage;
    const char* descriptor = visitor.caller->GetDeclaringClass()->GetDescriptor(&storage);
    if (strcmp(descriptor, "Ljava/lang/Class;") != 0) {
      return strcmp(descriptor, "Ljava/lang/BootClassLoader;") == 0;
    }
  }
  return false;
}

'''

patch('runtime/native/java_lang_Class.cc', [
    ('fromboot', 'static jclass Class_classForName(JNIEnv* env, jclass, jstring javaName, jboolean initialize,', FROM_BOOT, 'before'),
    ('notboot', '  if (c == nullptr && g_megler_app_loader != nullptr) {\n',
     '  // MEGLER: notboot\n  if (c == nullptr && g_megler_app_loader != nullptr && !MeglerFromBootLoader(soa.Self())) {\n', 'replace'),
])

# The collector's totals for Megler's reports, read straight from the heap: asked from any thread, attached to ART or
# not, and as the process ends (artvm/mg_artvm.c, mg_artvm_gc_totals). Zeros when no runtime runs.
GC_TOTALS = r'''// MEGLER: gctotals
extern "C" void MeglerGcTotals(uint64_t* count, uint64_t* ns) {
  Runtime* runtime = Runtime::Current();
  // (Only once the runtime has started: before, its heap is being made, its collectors' list among it.)
  gc::Heap* heap = runtime != nullptr && runtime->IsStarted() ? runtime->GetHeap() : nullptr;
  *count = heap != nullptr ? heap->GetGcCount() : 0;
  *ns = heap != nullptr ? heap->GetGcTime() : 0;
}

'''

patch('runtime/native/dalvik_system_VMDebug.cc', [
    ('gctotals', 'static jlong VMDebug_countInstancesOfClass(', GC_TOTALS, 'before'),
])

# A method that verified without a failure runs without the interpreter's access checks, though its class had soft failures
# elsewhere, as later ARTs mark each method by its own verification: Android 9 left every method of such a class to the
# checking interpreter (the switch interpreter, not mterp), slower and with a native frame of some 900 bytes a call, so an app's
# big classes ran slowly and deep calls overflowed (the data app's thread-stack: 2000 calls on a thread of 1 MB). On Android
# such methods are compiled ahead of time or by the JIT, which this ART does not do yet.
PER_METHOD = r'''      if ((verifier.encountered_failure_types_ & VerifyError::VERIFY_ERROR_LOCKING) != 0) {
        method->SetMustCountLocks();
      }
      // MEGLER: permethod
      // (Not on a native method: there the same flag bit is kAccFastNative, ART's "no state change around the call".)
      if (!method->IsNative() && verifier.failures_.size() == 0 && !Runtime::Current()->IsAotCompiler() &&
          !Runtime::Current()->IsVerificationSoftFail()) {
        method->SetSkipAccessChecks();
      }
'''

patch('runtime/verifier/method_verifier.cc', [
    ('permethod', '''      if ((verifier.encountered_failure_types_ & VerifyError::VERIFY_ERROR_LOCKING) != 0) {
        method->SetMustCountLocks();
      }
''', PER_METHOD, 'replace'),
])

# The hooks Megler sets for ART's opening of a class loader's native library (tools/android9-art/stubs.cc, OpenNativeLibrary:
# the linker's scope of that loader's process around the dlopen). Here, in libart's own code, to be exported: the stubs'
# archive is linked with its symbols kept local.
LIB_SCOPE = r'''// MEGLER: libscope
extern "C" {
__attribute__((visibility("default"))) int (*MeglerLibraryScopeEnter)(JNIEnv*, jobject) = nullptr;
__attribute__((visibility("default"))) void (*MeglerLibraryScopeLeave)(int) = nullptr;
}

'''

patch('runtime/native/dalvik_system_VMDebug.cc', [
    ('libscope', '// MEGLER: gctotals', LIB_SCOPE, 'before'),
])

# The linker's scope around every native method's call, by the process of its class's loader, as Megler's runtime sets it
# (dvm/mg_dvm_interp.c): a native of one of the app's other processes runs in that process's copy of its libraries, and
# getpid, exit and a fault there say that process. ART calls Megler's MeglerNativeScopeEnter with the loader's object (its
# address: the collector here never moves objects) as a native method starts, and MeglerNativeScopeLeave as it ends
# (every end pops the local references: PopLocalReferences). @CriticalNative methods have neither, as they have no JNIEnv.
JNI_SCOPE_DEFS = r'''// MEGLER: jniscopedefs
extern "C" {
__attribute__((visibility("default"))) void (*MeglerNativeScopeEnter)(void* loader) = nullptr;
__attribute__((visibility("default"))) void (*MeglerNativeScopeLeave)() = nullptr;
// A loader's object by its reference, for Megler to know it at MeglerNativeScopeEnter.
__attribute__((visibility("default"))) void* MeglerObjectAddress(JNIEnv* env, jobject o) {
  ScopedObjectAccess soa(env);
  return soa.Decode<mirror::Object>(o).Ptr();
}
}

'''
JNI_SCOPE = r'''// MEGLER: jniscope
extern "C" void (*MeglerNativeScopeEnter)(void* loader);
extern "C" void (*MeglerNativeScopeLeave)();
static inline void MeglerScopeEnter(Thread* self) REQUIRES_SHARED(Locks::mutator_lock_) {
  if (MeglerNativeScopeEnter == nullptr) return;
  ArtMethod* native_method = *self->GetManagedStack()->GetTopQuickFrame();
  MeglerNativeScopeEnter(native_method->GetDeclaringClass()->GetClassLoader());
}
static inline void MeglerScopeLeave() {
  if (MeglerNativeScopeLeave != nullptr) MeglerNativeScopeLeave();
}

'''

patch('runtime/native/dalvik_system_VMDebug.cc', [
    ('jniscopedefs', '// MEGLER: gctotals', JNI_SCOPE_DEFS, 'before'),
])
patch('runtime/entrypoints/quick/quick_jni_entrypoints.cc', [
    ('jniscope', 'extern uint32_t JniMethodFastStart(Thread* self) {', JNI_SCOPE, 'before'),
    ('jnifaststart', '''  if (kIsDebugBuild) {
    ArtMethod* native_method = *self->GetManagedStack()->GetTopQuickFrame();
    CHECK(native_method->IsFastNative()) << native_method->PrettyMethod();
  }

  return saved_local_ref_cookie;''', '''  if (kIsDebugBuild) {
    ArtMethod* native_method = *self->GetManagedStack()->GetTopQuickFrame();
    CHECK(native_method->IsFastNative()) << native_method->PrettyMethod();
  }
  MeglerScopeEnter(self);  // MEGLER: jnifaststart

  return saved_local_ref_cookie;''', 'replace'),
    ('jnistart', '''  DCHECK(!native_method->IsFastNative() || native_method->IsSynchronized());
  if (!native_method->IsFastNative()) {''', '''  DCHECK(!native_method->IsFastNative() || native_method->IsSynchronized());
  MeglerScopeEnter(self);  // MEGLER: jnistart
  if (!native_method->IsFastNative()) {''', 'replace'),
    ('jnileave', '''  env->SetLocalRefCookie(bit_cast<IRTSegmentState>(saved_local_ref_cookie));
  self->PopHandleScope();''', '''  env->SetLocalRefCookie(bit_cast<IRTSegmentState>(saved_local_ref_cookie));
  self->PopHandleScope();
  MeglerScopeLeave();  // MEGLER: jnileave''', 'replace'),
])

# Every Java thread's stack, now and then (Megler's flag trace-stacks under ART, artvm/mg_artvm.c): a thread of ART's own,
# attached to the runtime, writes ART's dump of its threads (as SIGQUIT's, ThreadList::Dump) to the log every `seconds`,
# `times` times. For a stand-still: which thread waits for what, in which method.
DUMPER = r'''// MEGLER: threaddump
extern "C" __attribute__((visibility("default"))) void MeglerStartThreadDumper(int seconds, int times) {
  std::thread([seconds, times]() {
    Runtime* runtime = Runtime::Current();
    if (runtime == nullptr || !runtime->AttachCurrentThread("Megler stacks", true, nullptr, false)) return;
    // (Attached, the thread is in native code, as Dump wants it: it takes the mutator lock itself.)
    for (int k = 0; k < times; k++) {
      sleep(seconds);
      // Each thread's state and the method at its top, read without stopping it (ThreadList::Dump runs a checkpoint on
      // every thread, which one that never checks for it holds up for good -- the stand-still itself, often).
      std::ostringstream os;
      {
        MutexLock mu(Thread::Current(), *Locks::thread_list_lock_);
        for (Thread* t : runtime->GetThreadList()->GetList()) {
          t->ShortDump(os);
          os << " state " << t->GetState();
          const ManagedStack* stack = t->GetManagedStack();
          ShadowFrame* shadow = stack != nullptr ? stack->GetTopShadowFrame() : nullptr;
          ArtMethod** quick = stack != nullptr ? stack->GetTopQuickFrame() : nullptr;
          if (shadow != nullptr && shadow->GetMethod() != nullptr) os << ", interpreting " << shadow->GetMethod()->PrettyMethod() << " at dex pc " << shadow->GetDexPC();
          if (quick != nullptr && *quick != nullptr) os << ", in " << (*quick)->PrettyMethod();
          os << "\n";
        }
      }
      std::istringstream in(os.str());
      std::string line;
      LOG(WARNING) << "stacks: ART's threads, round " << (k + 1);
      while (std::getline(in, line)) LOG(WARNING) << "stacks: " << line;
    }
    runtime->DetachCurrentThread();
  }).detach();
}

'''

patch('runtime/native/dalvik_system_VMDebug.cc', [
    ('threadinclude', '#include <sstream>\n', '#include <sstream>\n#include <thread>  // MEGLER: threadinclude\n#include "thread_list.h"\n', 'replace'),
    ('threaddump', '// MEGLER: gctotals', DUMPER, 'before'),
])

# One library per app process (class scope): Android loads a library into one class loader, each process its own copy; under
# Megler an app's processes are scopes of one runtime, whose loaders each load the same path into their own copy (the
# linker's scope). So a path that another loader already has is kept under a name of its own for this loader.
LIBKEY = r'''// MEGLER: libkey
static std::string MeglerLibraryKey(const std::string& path, void* allocator) {
  return path + "#" + std::to_string(reinterpret_cast<uintptr_t>(allocator));
}

'''

patch('runtime/java_vm_ext.cc', [
    ('libkey', 'class Libraries {', LIBKEY, 'before'),
    ('libperloader', '''  if (library != nullptr) {
    // Use the allocator pointers for class loader equality''', '''  // MEGLER: libperloader
  if (library != nullptr && library->GetClassLoaderAllocator() != class_loader_allocator) {
    MutexLock mu(self, *Locks::jni_libraries_lock_);
    library = libraries_->Get(MeglerLibraryKey(path, class_loader_allocator));
  }
''', 'before'),
    ('libput', '''    library = libraries_->Get(path);
    if (library == nullptr) {  // We won race to get libraries_lock.
      library = new_library.release();
      libraries_->Put(path, library);''', '''    library = libraries_->Get(path);
    std::string megler_key = path;  // MEGLER: libput
    if (library != nullptr && library->GetClassLoaderAllocator() != class_loader_allocator) {
      megler_key = MeglerLibraryKey(path, class_loader_allocator);
      library = libraries_->Get(megler_key);
    }
    if (library == nullptr) {  // We won race to get libraries_lock.
      library = new_library.release();
      libraries_->Put(megler_key, library);''', 'replace'),
])

# An instance method of a boot class that Megler's framework gives apps as a static one of its megler.members class, the
# object first (MeglerFallbackMethod): invoke-virtual calls it with the same registers, the receiver its first argument.
MEMBERS_STATIC = r'''// MEGLER: membersstatic
inline bool MeglerMembersStatic(ArtMethod* m) REQUIRES_SHARED(Locks::mutator_lock_) {
  if (m == nullptr || !m->IsStatic()) {
    return false;
  }
  std::string storage;
  return strncmp(m->GetDeclaringClass()->GetDescriptor(&storage), "Lmegler/members/", 16) == 0;
}

'''

patch('runtime/art_method-inl.h', [
    ('membersstatic', 'inline bool ArtMethod::CheckIncompatibleClassChange(InvokeType type) {', MEMBERS_STATIC, 'before'),
    ('membersicce', '      return IsDirect() || (methods_class->IsInterface() && !IsCopied());',
     '      return (IsDirect() && !MeglerMembersStatic(this)) || (methods_class->IsInterface() && !IsCopied());  // MEGLER: membersicce', 'replace'),
])

patch('runtime/entrypoints/entrypoint_utils-inl.h', [
    ('membersinvoke', '''    case kVirtual: {
      ObjPtr<mirror::Class> klass = (*this_object)->GetClass();
      uint16_t vtable_index = resolved_method->GetMethodIndex();''', '''    case kVirtual: {
      if (MeglerMembersStatic(resolved_method)) {  // MEGLER: membersinvoke
        return resolved_method;
      }
      ObjPtr<mirror::Class> klass = (*this_object)->GetClass();
      uint16_t vtable_index = resolved_method->GetMethodIndex();''', 'replace'),
])

patch('runtime/verifier/method_verifier.cc', [
    ('membersverify', '''  if ((method_type == METHOD_DIRECT && (!res_method->IsDirect() || res_method->IsStatic())) ||''', '''  // MEGLER: membersverify (checked as the call site has it, as an unresolved method is)
  if (method_type == METHOD_VIRTUAL && MeglerMembersStatic(res_method)) {
    return nullptr;
  }
''', 'before'),
])

# The closest user class loader on the stack is the app's or one of its processes' (megler.Processes.current, code_scope):
# Megler's framework is on ART's class path, so its classes' loader, the system class loader, is no user's here (on Megler's
# runtime the framework is the boot class path's).
patch('runtime/native/dalvik_system_VMStack.cc', [
    ('closestuser', '''        ObjPtr<mirror::Object> cl = c->GetClassLoader();
        if (cl != nullptr) {
          class_loader = cl;''', '''        ObjPtr<mirror::Object> cl = c->GetClassLoader();
        // MEGLER: closestuser
        if (cl != nullptr && system_loader != nullptr && cl == system_loader) {
          return true;
        }
        if (cl != nullptr) {
          class_loader = cl;''', 'replace'),
    ('closestfield', '''    ObjPtr<mirror::Object> class_loader;
  };
  ScopedFastNativeObjectAccess soa(env);
  ClosestUserClassLoaderVisitor visitor(soa.Self());''', '''    ObjPtr<mirror::Object> class_loader;
    ObjPtr<mirror::Object> system_loader;  // MEGLER: closestfield
  };
  ScopedFastNativeObjectAccess soa(env);
  ClosestUserClassLoaderVisitor visitor(soa.Self());
  jobject system = Runtime::Current()->GetSystemClassLoader();
  visitor.system_loader = system != nullptr ? soa.Decode<mirror::Object>(system) : nullptr;''', 'replace'),
])
patch('runtime/native/dalvik_system_VMStack.cc', [
    ('vmstackruntime', '#include "native_util.h"\n', '#include "native_util.h"\n#include "runtime.h"  // MEGLER: vmstackruntime\n', 'replace'),
])

# Whose code an uncaught exception came from (megler.Native.thrownInService under ART, dvm/mg_dvm_art.c): the loader of the
# outermost frame of its backtrace whose class is an app's or a service's (not the boot class path's, not the framework's
# system class loader), as Megler's runtime reads its own backtraces. Null once libcore has made the frames
# StackTraceElements and dropped the backtrace.
THROWN = r'''// MEGLER: thrownloader
extern "C" __attribute__((visibility("default"))) jobject MeglerThrowableLoader(JNIEnv* env, jobject throwable) {
  if (throwable == nullptr) {
    return nullptr;
  }
  // (Throwable's backtrace field by JNI: mirror::Throwable keeps it to itself.)
  ScopedLocalRef<jclass> c(env, env->FindClass("java/lang/Throwable"));
  jfieldID f = c.get() != nullptr ? env->GetFieldID(c.get(), "backtrace", "Ljava/lang/Object;") : nullptr;
  if (f == nullptr) {
    env->ExceptionClear();
    return nullptr;
  }
  ScopedLocalRef<jobject> backtrace(env, env->GetObjectField(throwable, f));
  ScopedObjectAccess soa(env);
  ObjPtr<mirror::Object> state = soa.Decode<mirror::Object>(backtrace.get());
  if (state == nullptr || !state->IsObjectArray()) {
    return nullptr;
  }
  ObjPtr<mirror::ObjectArray<mirror::Object>> parts = state->AsObjectArray<mirror::Object>();
  if (parts->GetLength() == 0 || parts->Get(0) == nullptr) {
    return nullptr;
  }
  ObjPtr<mirror::PointerArray> trace = ObjPtr<mirror::PointerArray>::DownCast(ObjPtr<mirror::Object>(parts->Get(0)));
  const int32_t depth = trace->GetLength() / 2;
  const PointerSize size = Runtime::Current()->GetClassLinker()->GetImagePointerSize();
  jobject system = Runtime::Current()->GetSystemClassLoader();
  ObjPtr<mirror::Object> system_loader = system != nullptr ? soa.Decode<mirror::Object>(system) : nullptr;
  for (int32_t i = depth - 1; i >= 0; --i) {
    ArtMethod* m = trace->GetElementPtrSize<ArtMethod*>(i, size);
    if (m == nullptr || m->GetDeclaringClass() == nullptr) {
      continue;
    }
    ObjPtr<mirror::Object> loader = m->GetDeclaringClass()->GetClassLoader();
    if (loader != nullptr && loader != system_loader) {
      return soa.AddLocalReference<jobject>(loader);
    }
  }
  return nullptr;
}

'''

patch('runtime/native/dalvik_system_VMDebug.cc', [
    ('thrownincludes', '#include "mirror/object_array-inl.h"\n', '#include "mirror/object_array-inl.h"\n#include "mirror/array-inl.h"  // MEGLER: thrownincludes\n#include "art_method-inl.h"\n#include "scoped_thread_state_change-inl.h"\n', 'replace'),
    ('thrownloader', '// MEGLER: gctotals', THROWN, 'before'),
])

# A native method of a class no table of Megler's could bind by name ahead of time, as one in a loader of its own (the
# WebView's com.android.webview.chromium.DrawFunctor, in the WebView provider's loader): when no library has it, ART asks
# Megler (MeglerFindNative, set by core/src/artvm/mg_artvm.c), which answers from its tables of host natives.
FINDNATIVE = r'''// MEGLER: findnativehook
extern "C" {
__attribute__((visibility("default"))) void* (*MeglerFindNative)(const char* cls, const char* name, const char* sig,
                                                                   int is_static) = nullptr;
}

'''

patch('runtime/java_vm_ext.cc', [
    ('findnativehook', 'void* JavaVMExt::FindCodeForNativeMethod(ArtMethod* m) {', FINDNATIVE, 'before'),
    ('findnativecall', '''    native_method = FindCodeForNativeMethodInAgents(m);
  }''', '''    native_method = FindCodeForNativeMethodInAgents(m);
  }
  if (native_method == nullptr && MeglerFindNative != nullptr) {  // MEGLER: findnativecall
    std::string storage;
    const char* descriptor = c->GetDescriptor(&storage);
    std::string cls(descriptor[0] == 'L' ? descriptor + 1 : descriptor);
    if (!cls.empty() && cls.back() == ';') {
      cls.pop_back();
    }
    native_method = MeglerFindNative(cls.c_str(), m->GetName(), m->GetSignature().ToString().c_str(),
                                     m->IsStatic() ? 1 : 0);
  }''', 'replace'),
])

# dex2oat as a library (libdex2oat.so, tools/android9-art.sh) that Megler's loader loads and mg_tests --dex2oat calls
# (core/tests/mg_art_mode.c): its main, exported under a name of its own, returning instead of _exit.
patch('dex2oat/dex2oat.cc', [
    ('dex2oatmain', '''int main(int argc, char** argv) {
  int result = static_cast<int>(art::Dex2oat(argc, argv));''', '''extern "C" __attribute__((visibility("default"))) int MeglerDex2oat(int argc, char** argv) {  // MEGLER: dex2oatmain
  return static_cast<int>(art::Dex2oat(argc, argv));
}

int main(int argc, char** argv) {
  int result = static_cast<int>(art::Dex2oat(argc, argv));''', 'replace'),
])

# Mini debug info (--generate-mini-debug-info, off in Megler's runs) is the one user of xz (liblzma): not built here.
patch('compiler/debug/elf_gnu_debugdata_writer.h', [
    ('xzheaders', '''#include "7zCrc.h"
#include "XzCrc64.h"
#include "XzEnc.h"''', '''// MEGLER: xzheaders -- no liblzma here; XzCompress leaves its output empty.''', 'replace'),
    ('noxzbody', '''static void XzCompress(const std::vector<uint8_t>* src, std::vector<uint8_t>* dst) {''', '''static void XzCompress(const std::vector<uint8_t>* src, std::vector<uint8_t>* dst) {  // MEGLER: noxzbody
  (void)src;
  dst->clear();
}
#if 0
static void XzCompressUnused(const std::vector<uint8_t>* src, std::vector<uint8_t>* dst) {''', 'replace'),
    ('noxzend', '''  CHECK_EQ(res, SZ_OK);
}''', '''  CHECK_EQ(res, SZ_OK);
}
#endif  // MEGLER: noxzend''', 'replace'),
])

# The boot image's oat file at the next 64 KB after the image, not the next page: on Windows a reservation starts on a
# 64 KB boundary (Megler's mmap follows an address only there, core/src/bionic/mg_libc_mem.c), and the runtime maps the
# oat file at the address the image's header names (ImageHeader::GetOatFileBegin), which need not touch the image.
patch('dex2oat/linker/image_writer.cc', [
    ('oat64k', '''  cur_image_info.oat_file_begin_ = images_end + cur_image_info.oat_offset_;''',
     '''  cur_image_info.oat_file_begin_ = AlignUp(images_end, 64 * KB) + cur_image_info.oat_offset_;  // MEGLER: oat64k''',
     'replace'),
])

# An odex compiled against the boot image is never taken without it: Megler always has the DEX files themselves, and
# ART 9 "grudgingly" ran the framework's odex when the image had failed to map on a phone (0.1.0.238), whose compiled
# code then read the image's classes at addresses with nothing there.
patch('runtime/oat_file_assistant.cc', [
    ('noimageodex', '''      if (HasOriginalDexFiles()) {
        return kOatBootImageOutOfDate;
      }
''', '''      return kOatBootImageOutOfDate;  // MEGLER: noimageodex
''', 'replace'),
    ('noimagegrudge', '''      // If we do not accept the oat file, we may not have access to dex bytecode at all. Grudgingly
      // go forward.
      FALLTHROUGH_INTENDED;
''', '''      break;  // MEGLER: noimagegrudge
''', 'replace'),
])

# ------------------------------------------------------------------ the JIT (milestone 6)
# The JIT's compiler is the one libdex2oat.so already holds (libart-compiler's objects are in it, jit_load and the rest
# exported): Megler ships no libart-compiler.so of its own.
patch('runtime/jit/jit.cc', [
    ('jitlibrary', '''      kIsDebugBuild ? "libartd-compiler.so" : "libart-compiler.so", RTLD_NOW);''',
     '''      "libdex2oat.so", RTLD_NOW);  // MEGLER: jitlibrary''', 'replace'),
])
# What ART compiles for ARM -- the boot image, the framework's odex, the apps' code and the JIT's -- checks null and the
# stack's end ART's own implicit way, as on Android: the object's first access, and a load 16 KB below sp at a frame's entry
# (ART_STACK_OVERFLOW_GAP_arm, tools/android9-art.sh), fault where the check fails, and ART's fault manager turns the fault
# into NullPointerException or StackOverflowError. Megler's layer hands it such a fault when none of the layer's own
# repairs was for it (tools/android9-art/sigchain.cc, MeglerHandleFault; core/src/bionic/mg_libc_misc.c,
# mg_signal_runtime_fault) and makes the page ART protects at the bottom of each thread's stack no-access (mg_libc_mem.c,
# mprotect). Until 2026-12-20 the faults were not handed on, and five edits here made the compiled code check explicitly
# (explicitchecks, explicitsetter, jitexplicit, nosodcheck, explicitso): an explicit check's code is a load of the
# thread's stack end, a compare and a branch at each frame's entry, and a compare and branch to a slow path of its own
# for each null check.
# Those five, retired: taken out of a tree patched with them before (unpatch).
unpatch('dex2oat/dex2oat.cc', [
    ('explicitchecks', '''      case InstructionSet::kArm:
      case InstructionSet::kThumb2:
      case InstructionSet::kArm64:
      case InstructionSet::kX86:''', '''      case InstructionSet::kArm:
      case InstructionSet::kThumb2:
        // MEGLER: explicitchecks
        compiler_options_->implicit_null_checks_ = false;
        compiler_options_->implicit_so_checks_ = false;
        break;
      case InstructionSet::kArm64:
      case InstructionSet::kX86:''', 'replace'),
])
unpatch('compiler/driver/compiler_options.h', [
    ('explicitsetter', '''  void SetNonPic() {''', '''  void MeglerExplicitChecks() {  // MEGLER: explicitsetter
    implicit_null_checks_ = false;
    implicit_so_checks_ = false;
    implicit_suspend_checks_ = false;
  }

  void SetNonPic() {''', 'replace'),
])
unpatch('compiler/jit/jit_compiler.cc', [
    ('jitexplicit', '''  compiler_options_->SetNonPic();
''', '''  compiler_options_->SetNonPic();
  compiler_options_->MeglerExplicitChecks();  // MEGLER: jitexplicit
''', 'replace'),
])
unpatch('compiler/optimizing/code_generator_arm_vixl.cc', [
    ('nosodcheck', '''  DCHECK(GetCompilerOptions().GetImplicitStackOverflowChecks());
  __ Bind(&frame_entry_label_);''', '''  __ Bind(&frame_entry_label_);  // MEGLER: nosodcheck''', 'replace'),
    ('explicitso', '''  if (!skip_overflow_check) {
    // Using r4 instead of IP saves 2 bytes.''', '''  if (!skip_overflow_check && !GetCompilerOptions().GetImplicitStackOverflowChecks()) {  // MEGLER: explicitso
    UseScratchRegisterScope temps(GetVIXLAssembler());
    vixl32::Register temp = temps.Acquire();
    vixl32::Label enough;
    __ Ldr(temp, MemOperand(tr, Thread::StackEndOffset<kArmPointerSize>().Int32Value()));
    __ Add(temp, temp, Operand::From(GetStackOverflowReservedBytes(InstructionSet::kArm)));
    __ Cmp(sp, temp);
    __ B(hs, &enough, /* far_target */ false);
    {
      ExactAssemblyScope aas(GetVIXLAssembler(),
                             vixl32::kMaxInstructionSizeInBytes,
                             CodeBufferCheckScope::kMaximumSize);
      __ ldr(pc, MemOperand(tr, QUICK_ENTRY_POINT(pThrowStackOverflow)));
    }
    __ Bind(&enough);
  } else if (!skip_overflow_check) {
    // Using r4 instead of IP saves 2 bytes.''', 'replace'),
])

# dex2oat run by Megler inside the app's own process, at its first launch, before the app's runtime starts
# (core/src/artvm/mg_artvm.c, compile_app): its runtime is brought down in order, as ART's own tests do, not left for
# _exit, so that the app's runtime can be made after it. MeglerDex2oatInProcess is MeglerDex2oat so.
patch('dex2oat/dex2oat.cc', [
    ('orderlyflag', 'class Dex2Oat FINAL {', '''static bool g_megler_dex2oat_orderly = false;  // MEGLER: orderlyflag

class Dex2Oat FINAL {''', 'replace'),
    ('orderlydtor', '''    if (!kIsDebugBuild && !(RUNNING_ON_MEMORY_TOOL && kMemoryToolDetectsLeaks)) {
      // We want to just exit on non-debug builds, not bringing the runtime down''', '''    if (!kIsDebugBuild && !g_megler_dex2oat_orderly && !(RUNNING_ON_MEMORY_TOOL && kMemoryToolDetectsLeaks)) {  // MEGLER: orderlydtor
      // We want to just exit on non-debug builds, not bringing the runtime down''', 'replace'),
    ('inprocess', '''extern "C" __attribute__((visibility("default"))) int MeglerDex2oat(int argc, char** argv) {''',
     '''extern "C" __attribute__((visibility("default"))) int MeglerDex2oatInProcess(int argc, char** argv) {  // MEGLER: inprocess
  art::g_megler_dex2oat_orderly = true;
  int result = static_cast<int>(art::Dex2oat(argc, argv));
  art::g_megler_dex2oat_orderly = false;
  return result;
}

extern "C" __attribute__((visibility("default"))) int MeglerDex2oat(int argc, char** argv) {''', 'replace'),
])

# An app's own profile (the baseline profile in its APK, assets/dexopt/baseline.prof, Android 9's format) names its DEX
# files as the build had them, "classes.dex", "classes2.dex", not by the path dex2oat opens them by: as installd has
# profman do for an app's profile (--copy-and-update-profile-key), the keys are made the opened files' own, each matched
# by its checksum and its number of methods (ProfileCompilationInfo::UpdateProfileKeys), before anything reads them.
patch('dex2oat/dex2oat.cc', [
    ('profilekeys', '''    dex_files_ = MakeNonOwningPointerVector(opened_dex_files_);

    // If we need to downgrade the compiler-filter for size reasons.''', '''    dex_files_ = MakeNonOwningPointerVector(opened_dex_files_);

    if (profile_compilation_info_ != nullptr && !profile_compilation_info_->IsEmpty()) {  // MEGLER: profilekeys
      if (!profile_compilation_info_->UpdateProfileKeys(opened_dex_files_)) {
        LOG(WARNING) << "Megler: the profile's DEX files could not be named as the dex files opened";
      }
    }

    // If we need to downgrade the compiler-filter for size reasons.''', 'replace'),
])

# Memory ART gives back with madvise(MADV_DONTNEED) and uses again soon after. On Linux a page so given back costs a minor
# fault when touched again; on Windows the layer decommits it (bionic/mg_libc_mem.c, g_madvise), and the touch is an access
# violation, a commit of its 64 KB and the system's zero fill of each page: TikTok Lite, Facebook and Spotify on 934 gave
# back 64 MB every 4-5 s and touched about 60 MB of it again, 110-300 such faults a second. Two of ART's own habits:
#   - the JIT gives its compiler's arenas back after every method it compiles (JitCompiler::CompileMethod, TrimMaps, "TODO:
#     move this to an idle phase"), and the next method takes them again: given back now only once the arenas it holds
#     have more than 4 MB used (an arena taken again is zeroed as it is, Arena::Reset);
#   - a collector's stack (the allocation and live stacks, a slot per object allocated, and the mark stack) is given back
#     whole at each Reset and filled again by the next cycle: the part used (its slots up to the top) zeroed in place, the
#     rest given back as before, so that what is read past the top is zero as madvise left it.
patch('compiler/jit/jit_compiler.cc', [
    ('jittrim', '''  {
    TimingLogger::ScopedTiming t2("TrimMaps", &logger);
    runtime->GetJitArenaPool()->TrimMaps();
  }''', '''  {
    TimingLogger::ScopedTiming t2("TrimMaps", &logger);
    if (runtime->GetJitArenaPool()->GetBytesAllocated() > 4 * MB) {  // MEGLER: jittrim
      runtime->GetJitArenaPool()->TrimMaps();
    }
  }''', 'replace'),
])
patch('runtime/gc/accounting/atomic_stack.h', [
    ('stackreset', '''  void Reset() {
    DCHECK(mem_map_.get() != nullptr);
    DCHECK(begin_ != nullptr);
    front_index_.StoreRelaxed(0);
    back_index_.StoreRelaxed(0);
    debug_is_sorted_ = true;
    mem_map_->MadviseDontNeedAndZero();
  }''', '''  void Reset() {
    DCHECK(mem_map_.get() != nullptr);
    DCHECK(begin_ != nullptr);
    // MEGLER: stackreset (tools/android9-art/patch-art.py)
    const size_t used =
        std::min(static_cast<size_t>(back_index_.LoadRelaxed()), capacity_) * sizeof(StackReference<T>);
    front_index_.StoreRelaxed(0);
    back_index_.StoreRelaxed(0);
    debug_is_sorted_ = true;
    uint8_t* const begin = mem_map_->Begin();
    const size_t size = mem_map_->Size();
    std::fill(begin, begin + std::min(used, size), 0);
    if (used < size) {
      ZeroAndReleasePages(begin + used, size - used);
    }
  }''', 'replace'),
])

# A Java thread's stack: ART adds 1 MB to what is asked for ("Dalvik used the bionic pthread default stack size for native
# threads", Thread::FixStackSize), and Megler commits a stack whole: Facebook's 243 threads held 213 MB of its 2 GB under
# ART on 0.1.0.938 (110 MB under Megler's own runtime) and it ran out of addresses. The deepest any Java thread went on
# 0.1.0.939 (the stacks' census, by the pages touched): Facebook 100 KB (ExoPlayer), TikTok Lite 72 KB, Spotify 100 KB,
# of some 600 threads none past 128 KB; the natives test's deep-callbacks (native and Java calling each other 150 levels
# deep, as Meta's FlexLayout does) takes 3008 bytes a level, 451 KB. The extra is Megler's to say (MeglerSetNativeStackExtra,
# artvm/mg_artvm.c: 768 KB, the flags art-stack-kb-<N> and art-stack-1m); a thread the app asked a size for, and
# GLSurfaceView's and a render thread (their GL drivers' native code), keep the 1 MB.
patch('runtime/thread.cc', [
    ('stackextradef', '''static size_t FixStackSize(size_t stack_size) {''', '''static size_t g_megler_native_stack_extra = 1 * MB;  // MEGLER: stackextradef (patch-art.py)

extern "C" __attribute__((visibility("default"))) void MeglerSetNativeStackExtra(size_t bytes) {
  g_megler_native_stack_extra = bytes;
}

static size_t FixStackSize(size_t stack_size) {''', 'replace'),
    ('stackextrause', '''  // Dalvik used the bionic pthread default stack size for native threads,
  // so include that here to support apps that expect large native stacks.
  stack_size += 1 * MB;''', '''  // Dalvik used the bionic pthread default stack size for native threads,
  // so include that here to support apps that expect large native stacks.
  stack_size += g_megler_native_stack_extra;  // MEGLER: stackextrause''', 'replace'),
    ('stackextrakeep', '''  child_thread->tlsPtr_.jpeer = env->NewGlobalRef(java_peer);
  stack_size = FixStackSize(stack_size);''', '''  child_thread->tlsPtr_.jpeer = env->NewGlobalRef(java_peer);
  const size_t megler_asked = stack_size;  // MEGLER: stackextrakeep
  stack_size = FixStackSize(stack_size);
  if (g_megler_native_stack_extra < 1 * MB) {
    // The whole 1 MB for a size the app asked for, and for the GL and render threads, whose drivers' code is deep.
    bool full = megler_asked != 0;
    if (!full) {
      ScopedObjectAccess soa(env);
      ArtField* f = jni::DecodeArtField(WellKnownClasses::java_lang_Thread_name);
      ObjPtr<mirror::Object> name = f->GetObject(soa.Decode<mirror::Object>(java_peer));
      if (name != nullptr && name->IsString()) {
        std::string n = name->AsString()->ToModifiedUtf8();
        full = n.compare(0, 8, "GLThread") == 0 || n.find("RenderThread") != std::string::npos ||
            n.compare(0, 2, "GL") == 0;
      }
    }
    if (full) {
      stack_size += 1 * MB - g_megler_native_stack_extra;
    }
  }''', 'replace'),
])

# The JIT's code cache stays writable and executable for good, as Android 10's JIT has it where it cannot have two views.
# Android 9 makes the whole cache (16 MB of -Xjitmaxsize:32m) writable for each method it commits and executable again
# after, by mprotect: under Megler each such pair committed the cache's every page, set its access twice, walked it for
# system calls written there (bionic/mg_libc_mem.c, mprotect to executable: mg_patch_code_written) and flushed it, on the
# JIT's thread while the app's threads ran. Writable and executable at once is how the layer has it where the phone
# allows (mg_mem_rwx; the HP Elite x3 does); elsewhere the layer turns each page by its faults, only the pages being
# written. The cross-core barrier ART takes from a one-page mprotect (only_for_tlb_shootdown) is kept so: that page
# executable alone and writable again.
patch('runtime/jit/jit_code_cache.cc', [
    ('jitrwxcreate', '''  CheckedCall(mprotect,
              "mprotect jit code cache",
              code_map_->Begin(),
              code_map_->Size(),
              memmap_flags_prot_code_);''', '''  CheckedCall(mprotect,
              "mprotect jit code cache",
              code_map_->Begin(),
              code_map_->Size(),
              memmap_flags_prot_code_ | PROT_WRITE);  // MEGLER: jitrwxcreate''', 'replace'),
    ('jitrwxscope', '''    ScopedTrace trace("mprotect all");
    CheckedCall(
        mprotect,
        "make code writable",
        code_cache_->code_map_->Begin(),
        only_for_tlb_shootdown_ ? kPageSize : code_cache_->code_map_->Size(),
        code_cache_->memmap_flags_prot_code_ | PROT_WRITE);
  }

  ~ScopedCodeCacheWrite() {
    ScopedTrace trace("mprotect code");
    CheckedCall(
        mprotect,
        "make code protected",
        code_cache_->code_map_->Begin(),
        only_for_tlb_shootdown_ ? kPageSize : code_cache_->code_map_->Size(),
        code_cache_->memmap_flags_prot_code_);
  }''', '''    // MEGLER: jitrwxscope -- the cache is writable and executable for good (above); a barrier alone where one was asked.
    if (only_for_tlb_shootdown_) {
      ScopedTrace trace("mprotect barrier");
      CheckedCall(mprotect, "make a page executable alone", code_cache_->code_map_->Begin(), kPageSize,
                  code_cache_->memmap_flags_prot_code_);
    }
  }

  ~ScopedCodeCacheWrite() {
    if (only_for_tlb_shootdown_) {
      CheckedCall(mprotect, "make the page writable again", code_cache_->code_map_->Begin(), kPageSize,
                  code_cache_->memmap_flags_prot_code_ | PROT_WRITE);
    }
  }''', 'replace'),
])

# dex2oat run more than once in one process (compile_app: an app's base, then each of its splits, as installd runs one
# dex2oat for each): the compiler's tables of what it may run before the runtime is started are made once and kept, not
# made again by the second run, which ART took for a bug (Check failed: !tables_initialized_, the process aborted).
patch('runtime/interpreter/unstarted_runtime.cc', [
    ('unstartedonce', '''void UnstartedRuntime::Initialize() {
  CHECK(!tables_initialized_);
''', '''void UnstartedRuntime::Initialize() {
  if (tables_initialized_) {  // MEGLER: unstartedonce
    return;
  }
''', 'replace'),
])
