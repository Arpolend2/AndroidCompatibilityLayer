/*
 * The code of Megler's libart.so that is not a stub of tools/libc-so.py's (its art mode): ART 9's DEX file loading entry
 * points, art::DexFileLoader::OpenCommon and art::ArtDexFileLoader::Open, in C++ with ART's signatures -- std::string
 * const& (libc++'s, std::__1), the result a std::unique_ptr returned through the hidden pointer, error_msg a std::string* --
 * so that a hook there (AppGuard, Ark ReCode's protection) sees what ART would give it; and the runtime's own call of them,
 * megler_art_open_dex, which the core makes for each DEX file the app opens (dvm/mg_dvm_artdex.c). Each entry has its
 * hookable start in art.S under ART's name, which jumps here.
 *
 * OpenCommon's work is the core's (megler_core_art_open_common: the art::DexFile of the bytes it is given, made as
 * dvm/mg_dvm_artdex.c makes one); ArtDexFileLoader::Open goes through OpenCommon, as ART 9's does, and so does the
 * runtime's call, as ART 9's ArtDexFileLoader does for DexFile_createCookieWithDirectBuffer and DexFile_openDexFileNative:
 * a hook on OpenCommon sees the bytes, location and checksum of each DEX file the app opens, and the art::DexFile it hands
 * back -- whose begin_ may be bytes of the hook's own -- is the one the runtime loads.
 *
 * tools/build-libc.sh compiles this with the NDK's clang++ for each ABI: freestanding, no exceptions, no RTTI, no library;
 * the types below are declared as libc++ and ART declare them, so the names come out as theirs.
 */

typedef unsigned char uint8_t;
typedef unsigned int uint32_t;
typedef __SIZE_TYPE__ size_t;

namespace std {
inline namespace __1 {
template <class C> struct char_traits;
template <class T> class allocator;
/* libc++'s std::string, its long form (capacity | 1, size, data) and its short one (size << 1, the characters). */
template <class C, class Tr, class A> class basic_string {
 public:
    size_t words[3];
};
typedef basic_string<char, char_traits<char>, allocator<char> > string;
template <class T> struct default_delete {};
/* A pointer that owns its object: non-trivial to copy and destroy, so returned and passed through a hidden pointer, as libc++'s. */
template <class T, class D = default_delete<T> > class unique_ptr {
 public:
    T *p;
    unique_ptr() : p(0) {}
    explicit unique_ptr(T *q) : p(q) {}
    unique_ptr(unique_ptr &&o) : p(o.p) { o.p = 0; }
    ~unique_ptr() {}
    T *release() { T *q = p; p = 0; return q; }
};
}  // namespace __1
}  // namespace std

namespace art {
class DexFile;
class OatDexFile;
class DexFileContainer;
class DexFileLoader {
 public:
    enum class VerifyResult { kVerifyNotAttempted, kVerifySucceeded, kVerifyFailed };
    static std::unique_ptr<DexFile> OpenCommon(const uint8_t *base, size_t size, const uint8_t *data_base, size_t data_size,
                                               const std::string &location, uint32_t location_checksum, const OatDexFile *oat_dex_file,
                                               bool verify, bool verify_checksum, std::string *error_msg,
                                               std::unique_ptr<DexFileContainer> container, VerifyResult *verify_result);
};
class ArtDexFileLoader : public DexFileLoader {
 public:
    std::unique_ptr<const DexFile> Open(const uint8_t *base, size_t size, const std::string &location, uint32_t location_checksum,
                                        const OatDexFile *oat_dex_file, bool verify, bool verify_checksum, std::string *error_msg) const;
};
}  // namespace art

extern "C" {
/* The core's: the art::DexFile of `size` bytes at `base`, named `location` (`length` bytes), with `checksum`; NULL where they are no DEX file. */
void *megler_core_art_open_common(const uint8_t *base, size_t size, const char *location, size_t length, uint32_t checksum);
}

/* A std::string's characters and length, long form or short. */
static const char *string_data(const std::string &s, size_t *length)
{
    if (s.words[0] & 1) {
        *length = s.words[1];
        return (const char *)s.words[2];
    }
    *length = (size_t)((const unsigned char *)&s)[0] >> 1;
    return (const char *)&s + 1;
}

/* The entries' work, under names of their own: art.S's entries under ART's names jump here, the arguments as they were. */
std::unique_ptr<art::DexFile> megler_art_open_common(const uint8_t *base, size_t size, const uint8_t *data_base, size_t data_size,
                                                     const std::string &location, uint32_t location_checksum,
                                                     const art::OatDexFile *oat_dex_file, bool verify, bool verify_checksum,
                                                     std::string *error_msg, std::unique_ptr<art::DexFileContainer> container,
                                                     art::DexFileLoader::VerifyResult *verify_result) __asm__("megler_art_open_common");
std::unique_ptr<art::DexFile> megler_art_open_common(const uint8_t *base, size_t size, const uint8_t *data_base, size_t data_size,
                                                     const std::string &location, uint32_t location_checksum,
                                                     const art::OatDexFile *oat_dex_file, bool verify, bool verify_checksum,
                                                     std::string *error_msg, std::unique_ptr<art::DexFileContainer> container,
                                                     art::DexFileLoader::VerifyResult *verify_result)
{
    size_t length = 0;
    const char *name = string_data(location, &length);
    (void)data_base;
    (void)data_size;
    (void)oat_dex_file;
    (void)verify;
    (void)verify_checksum;
    (void)error_msg;
    (void)container;
    if (verify_result) *verify_result = art::DexFileLoader::VerifyResult::kVerifyNotAttempted;
    return std::unique_ptr<art::DexFile>((art::DexFile *)megler_core_art_open_common(base, size, name, length, location_checksum));
}

std::unique_ptr<const art::DexFile> megler_art_loader_open(const art::ArtDexFileLoader *self, const uint8_t *base, size_t size,
                                                           const std::string &location, uint32_t location_checksum,
                                                           const art::OatDexFile *oat_dex_file, bool verify, bool verify_checksum,
                                                           std::string *error_msg) __asm__("megler_art_loader_open");
std::unique_ptr<const art::DexFile> megler_art_loader_open(const art::ArtDexFileLoader *self, const uint8_t *base, size_t size,
                                                           const std::string &location, uint32_t location_checksum,
                                                           const art::OatDexFile *oat_dex_file, bool verify, bool verify_checksum,
                                                           std::string *error_msg)
{
    (void)self;
    /* (As ART 9's: no data section of its own for a standard DEX file, no container, no verify result asked.) */
    std::unique_ptr<art::DexFile> d = art::DexFileLoader::OpenCommon(base, size, 0, 0, location, location_checksum, oat_dex_file, verify,
                                                                     verify_checksum, error_msg, std::unique_ptr<art::DexFileContainer>(), 0);
    return std::unique_ptr<const art::DexFile>(d.release());
}

/*
 * The runtime's open of a DEX file the app opens (the core's, dvm/mg_dvm_artdex.c): through DexFileLoader::OpenCommon, as
 * ART 9's ArtDexFileLoader opens one from memory or a file -- OpenCommon(base, size, no data section, location, checksum,
 * no oat file, verify, verify the checksum, error_msg, a container, no verify result). The art::DexFile it gave, or NULL.
 */
extern "C" __attribute__((visibility("hidden"))) void *megler_art_open_dex(const uint8_t *base, size_t size, const char *location,
                                                                           size_t length, uint32_t checksum)
{
    std::string name;
    std::string error;
    name.words[0] = (length + 16) | 1;
    name.words[1] = length;
    name.words[2] = (size_t)location;
    error.words[0] = error.words[1] = error.words[2] = 0;
    return (void *)art::DexFileLoader::OpenCommon(base, size, 0, 0, name, checksum, 0, true, true, &error,
                                                  std::unique_ptr<art::DexFileContainer>(), 0)
        .release();
}
