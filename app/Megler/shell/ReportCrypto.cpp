#include "pch.h"

#include "shell/ReportCrypto.h"

#include "shell/Strings.h"

#include <bcrypt.h>

#include <algorithm>
#include <cstring>
#include <vector>

// (bcrypt.h names it, ntstatus.h defines it; Megler.exe's headers have no ntstatus.h.)
#ifndef STATUS_AUTH_TAG_MISMATCH
#define STATUS_AUTH_TAG_MISMATCH ((NTSTATUS)0xC000A002L)
#endif

namespace megler::app::reports::crypto {

namespace {

bool ok(NTSTATUS s) { return s >= 0; }

std::string status(const char* what, NTSTATUS s) { return format("%s failed (NTSTATUS 0x%08X)", what, unsigned(s)); }

/// An algorithm provider, closed with it.
struct Provider {
    BCRYPT_ALG_HANDLE h = nullptr;
    NTSTATUS s = 0;
    explicit Provider(const wchar_t* id) { s = BCryptOpenAlgorithmProvider(&h, id, nullptr, 0); }
    ~Provider() {
        if (h) BCryptCloseAlgorithmProvider(h, 0);
    }
    Provider(const Provider&) = delete;
    Provider& operator=(const Provider&) = delete;
};

struct Key {
    BCRYPT_KEY_HANDLE h = nullptr;
    ~Key() {
        if (h) BCryptDestroyKey(h);
    }
};

std::string stripZeros(std::string_view v) {
    size_t i = 0;
    while (i + 1 < v.size() && v[i] == 0) i++;
    return std::string(v.substr(i));
}

/// Big-endian `v` padded at its front to `n` bytes.
std::string padded(const std::string& v, size_t n) { return v.size() >= n ? v : std::string(n - v.size(), '\0') + v; }

// MARK: DER

struct Der {
    std::string_view s;
    size_t at = 0;
    bool bad = false;

    /// The next element of `tag`: its contents. Empty and `bad` where it is not that element.
    std::string_view take(unsigned char tag) {
        if (bad || at + 2 > s.size() || (unsigned char)s[at] != tag) return bad = true, std::string_view();
        size_t len = (unsigned char)s[at + 1];
        size_t head = 2;
        if (len & 0x80) {
            const size_t bytes = len & 0x7F;
            if (!bytes || bytes > 4 || at + 2 + bytes > s.size()) return bad = true, std::string_view();
            len = 0;
            for (size_t k = 0; k < bytes; k++) len = (len << 8) | (unsigned char)s[at + 2 + k];
            head += bytes;
        }
        if (at + head + len > s.size()) return bad = true, std::string_view();
        const std::string_view out = s.substr(at + head, len);
        at += head + len;
        return out;
    }
    bool done() const { return at >= s.size(); }
};

std::string derLength(size_t n) {
    if (n < 0x80) return std::string(1, char(n));
    std::string bytes;
    for (size_t v = n; v; v >>= 8) bytes.insert(bytes.begin(), char(v & 0xFF));
    return std::string(1, char(0x80 | bytes.size())) + bytes;
}

std::string derElement(unsigned char tag, std::string_view content) {
    return std::string(1, char(tag)) + derLength(content.size()) + std::string(content);
}

std::string derInteger(const std::string& bigEndian) {
    std::string v = stripZeros(bigEndian);
    if (v.empty()) v = std::string(1, '\0');
    if ((unsigned char)v[0] & 0x80) v.insert(v.begin(), '\0');
    return derElement(0x02, v);
}

const char rsaEncryptionOid[] = "\x2A\x86\x48\x86\xF7\x0D\x01\x01\x01";

/// PKCS #1's RSAPublicKey: SEQUENCE { modulus, publicExponent }.
bool parseRsaPublicKey(std::string_view der, RsaPublic& out) {
    Der outer{der};
    Der seq{outer.take(0x30)};
    out.modulus = stripZeros(seq.take(0x02));
    out.exponent = stripZeros(seq.take(0x02));
    return !outer.bad && !seq.bad && !out.modulus.empty() && !out.exponent.empty();
}

/// PKCS #1's RSAPrivateKey: SEQUENCE { version, n, e, d, p, q, dp, dq, qinv }.
bool parseRsaPrivateKey(std::string_view der, RsaPrivate& out) {
    Der outer{der};
    Der seq{outer.take(0x30)};
    seq.take(0x02); // version
    out.pub.modulus = stripZeros(seq.take(0x02));
    out.pub.exponent = stripZeros(seq.take(0x02));
    seq.take(0x02); // d
    out.prime1 = stripZeros(seq.take(0x02));
    out.prime2 = stripZeros(seq.take(0x02));
    return !outer.bad && !seq.bad && !out.pub.modulus.empty() && !out.prime1.empty() && !out.prime2.empty();
}

bool importPublic(BCRYPT_ALG_HANDLE alg, const RsaPublic& key, Key& out, std::string& error) {
    std::string blob(sizeof(BCRYPT_RSAKEY_BLOB), '\0');
    BCRYPT_RSAKEY_BLOB head{};
    head.Magic = BCRYPT_RSAPUBLIC_MAGIC;
    head.BitLength = key.bits();
    head.cbPublicExp = ULONG(key.exponent.size());
    head.cbModulus = ULONG(key.modulus.size());
    memcpy(&blob[0], &head, sizeof(head));
    blob += key.exponent + key.modulus;
    const NTSTATUS s = BCryptImportKeyPair(alg, nullptr, BCRYPT_RSAPUBLIC_BLOB, &out.h, (PUCHAR)blob.data(), ULONG(blob.size()), 0);
    if (!ok(s)) error = status("importing the RSA public key", s);
    return ok(s);
}

bool importPrivate(BCRYPT_ALG_HANDLE alg, const RsaPrivate& key, Key& out, std::string& error) {
    // (BCRYPT_RSAPRIVATE_BLOB: the primes as long as half the modulus, as Windows exports them.)
    const size_t half = (key.pub.modulus.size() + 1) / 2;
    const std::string p = padded(key.prime1, half), q = padded(key.prime2, half);
    std::string blob(sizeof(BCRYPT_RSAKEY_BLOB), '\0');
    BCRYPT_RSAKEY_BLOB head{};
    head.Magic = BCRYPT_RSAPRIVATE_MAGIC;
    head.BitLength = key.pub.bits();
    head.cbPublicExp = ULONG(key.pub.exponent.size());
    head.cbModulus = ULONG(key.pub.modulus.size());
    head.cbPrime1 = ULONG(p.size());
    head.cbPrime2 = ULONG(q.size());
    memcpy(&blob[0], &head, sizeof(head));
    blob += key.pub.exponent + key.pub.modulus + p + q;
    const NTSTATUS s = BCryptImportKeyPair(alg, nullptr, BCRYPT_RSAPRIVATE_BLOB, &out.h, (PUCHAR)blob.data(), ULONG(blob.size()), 0);
    if (!ok(s)) error = status("importing the RSA private key", s);
    return ok(s);
}

bool aesKey(Provider& alg, std::string_view key, Key& out, std::string& error) {
    if (!ok(alg.s)) return error = status("opening AES", alg.s), false;
    if (key.size() != 32) return error = "an AES-256 key is 32 bytes", false;
    NTSTATUS s = BCryptSetProperty(alg.h, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_GCM, ULONG(sizeof(BCRYPT_CHAIN_MODE_GCM)), 0);
    if (!ok(s)) return error = status("setting AES to GCM", s), false;
    s = BCryptGenerateSymmetricKey(alg.h, &out.h, nullptr, 0, (PUCHAR)key.data(), ULONG(key.size()), 0);
    if (!ok(s)) return error = status("making the AES key", s), false;
    return true;
}

} // namespace

unsigned RsaPublic::bits() const {
    if (modulus.empty()) return 0;
    unsigned top = (unsigned char)modulus[0], bits = 0;
    while (top) top >>= 1, bits++;
    return unsigned(modulus.size() - 1) * 8 + bits;
}

std::string sha256(std::string_view data) {
    Provider alg(BCRYPT_SHA256_ALGORITHM);
    BCRYPT_HASH_HANDLE h = nullptr;
    std::string out(32, '\0');
    if (!ok(alg.s) || !ok(BCryptCreateHash(alg.h, &h, nullptr, 0, nullptr, 0, 0))) return std::string();
    bool good = true;
    // (In pieces of 1 GB at the most: a ULONG's count.)
    for (size_t at = 0; at < data.size() && good;) {
        const size_t n = std::min<size_t>(data.size() - at, 1u << 30);
        good = ok(BCryptHashData(h, (PUCHAR)data.data() + at, ULONG(n), 0));
        at += n;
    }
    good = good && ok(BCryptFinishHash(h, (PUCHAR)&out[0], 32, 0));
    BCryptDestroyHash(h);
    return good ? out : std::string();
}

std::string hex(std::string_view bytes) {
    static const char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (unsigned char c : bytes) {
        out += digits[c >> 4];
        out += digits[c & 15];
    }
    return out;
}

std::string randomBytes(size_t n) {
    std::string out(n, '\0');
    if (n && !ok(BCryptGenRandom(nullptr, (PUCHAR)&out[0], ULONG(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG))) return std::string();
    return out;
}

std::string base64(std::string_view bytes) {
    static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    size_t i = 0;
    for (; i + 3 <= bytes.size(); i += 3) {
        const uint32_t v = (uint32_t((unsigned char)bytes[i]) << 16) | (uint32_t((unsigned char)bytes[i + 1]) << 8) | (unsigned char)bytes[i + 2];
        out += table[v >> 18];
        out += table[(v >> 12) & 63];
        out += table[(v >> 6) & 63];
        out += table[v & 63];
    }
    if (i < bytes.size()) {
        uint32_t v = uint32_t((unsigned char)bytes[i]) << 16;
        if (i + 1 < bytes.size()) v |= uint32_t((unsigned char)bytes[i + 1]) << 8;
        out += table[v >> 18];
        out += table[(v >> 12) & 63];
        out += i + 1 < bytes.size() ? table[(v >> 6) & 63] : '=';
        out += '=';
    }
    return out;
}

bool unbase64(std::string_view text, std::string& out) {
    out.clear();
    out.reserve(text.size() / 4 * 3);
    uint32_t acc = 0;
    int bits = 0, pad = 0;
    for (char c : text) {
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+') v = 62;
        else if (c == '/') v = 63;
        else if (c == '=') {
            pad++;
            continue;
        } else if (c == ' ' || c == '\r' || c == '\n' || c == '\t') continue;
        else return false;
        if (pad) return false; // a character after the padding
        acc = (acc << 6) | uint32_t(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out += char((acc >> bits) & 0xFF);
        }
    }
    return pad <= 2;
}

bool pemToDer(std::string_view pem, std::string_view label, std::string& der) {
    const std::string begin = "-----BEGIN " + std::string(label) + "-----", end = "-----END " + std::string(label) + "-----";
    const size_t b = pem.find(begin);
    if (b == std::string_view::npos) return false;
    const size_t from = b + begin.size(), e = pem.find(end, from);
    if (e == std::string_view::npos) return false;
    return unbase64(pem.substr(from, e - from), der) && !der.empty();
}

bool parsePublicKey(std::string_view der, RsaPublic& out, std::string& error) {
    out = RsaPublic();
    Der outer{der};
    Der spki{outer.take(0x30)};
    Der algorithm{spki.take(0x30)};
    const std::string_view oid = algorithm.take(0x06);
    const std::string_view bits = spki.take(0x03);
    if (!outer.bad && !spki.bad && !algorithm.bad) {
        if (oid != std::string_view(rsaEncryptionOid, sizeof(rsaEncryptionOid) - 1)) return error = "the public key is no RSA key", false;
        if (bits.empty() || bits[0] != 0) return error = "the public key's bits are not whole bytes", false;
        if (parseRsaPublicKey(bits.substr(1), out)) return true;
        return error = "the public key's RSAPublicKey could not be read", false;
    }
    // PKCS #1's RSAPublicKey alone.
    if (parseRsaPublicKey(der, out)) return true;
    error = "the public key is neither a SubjectPublicKeyInfo nor an RSAPublicKey";
    return false;
}

std::string subjectPublicKeyInfo(const RsaPublic& key) {
    const std::string algorithm = derElement(0x30, derElement(0x06, std::string(rsaEncryptionOid, sizeof(rsaEncryptionOid) - 1)) + std::string("\x05\x00", 2));
    const std::string rsa = derElement(0x30, derInteger(key.modulus) + derInteger(key.exponent));
    return derElement(0x30, algorithm + derElement(0x03, std::string(1, '\0') + rsa));
}

bool parsePrivateKey(std::string_view der, RsaPrivate& out, std::string& error) {
    out = RsaPrivate();
    // PKCS #8: SEQUENCE { version, AlgorithmIdentifier, OCTET STRING { RSAPrivateKey } }.
    Der outer{der};
    Der info{outer.take(0x30)};
    info.take(0x02);
    Der algorithm{info.take(0x30)};
    const std::string_view oid = algorithm.take(0x06);
    const std::string_view inner = info.take(0x04);
    if (!outer.bad && !info.bad && !algorithm.bad) {
        if (oid != std::string_view(rsaEncryptionOid, sizeof(rsaEncryptionOid) - 1)) return error = "the private key is no RSA key", false;
        if (parseRsaPrivateKey(inner, out)) return true;
        return error = "the PKCS #8 key's RSAPrivateKey could not be read", false;
    }
    if (parseRsaPrivateKey(der, out)) return true;
    error = "the private key is neither PKCS #8 nor PKCS #1";
    return false;
}

bool rsaOaepEncrypt(const RsaPublic& key, std::string_view data, std::string& out, std::string& error) {
    Provider alg(BCRYPT_RSA_ALGORITHM);
    if (!ok(alg.s)) return error = status("opening RSA", alg.s), false;
    Key k;
    if (!importPublic(alg.h, key, k, error)) return false;
    BCRYPT_OAEP_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM, nullptr, 0};
    ULONG n = 0;
    NTSTATUS s = BCryptEncrypt(k.h, (PUCHAR)data.data(), ULONG(data.size()), &padding, nullptr, 0, nullptr, 0, &n, BCRYPT_PAD_OAEP);
    if (!ok(s)) return error = status("RSA-OAEP's size", s), false;
    out.assign(n, '\0');
    s = BCryptEncrypt(k.h, (PUCHAR)data.data(), ULONG(data.size()), &padding, nullptr, 0, (PUCHAR)&out[0], n, &n, BCRYPT_PAD_OAEP);
    if (!ok(s)) return error = status("RSA-OAEP", s), false;
    out.resize(n);
    return true;
}

bool rsaOaepDecrypt(const RsaPrivate& key, std::string_view data, std::string& out, std::string& error) {
    Provider alg(BCRYPT_RSA_ALGORITHM);
    if (!ok(alg.s)) return error = status("opening RSA", alg.s), false;
    Key k;
    if (!importPrivate(alg.h, key, k, error)) return false;
    BCRYPT_OAEP_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM, nullptr, 0};
    ULONG n = 0;
    NTSTATUS s = BCryptDecrypt(k.h, (PUCHAR)data.data(), ULONG(data.size()), &padding, nullptr, 0, nullptr, 0, &n, BCRYPT_PAD_OAEP);
    if (!ok(s)) return error = status("RSA-OAEP's size", s), false;
    out.assign(n, '\0');
    s = BCryptDecrypt(k.h, (PUCHAR)data.data(), ULONG(data.size()), &padding, nullptr, 0, (PUCHAR)&out[0], n, &n, BCRYPT_PAD_OAEP);
    if (!ok(s)) return error = status("RSA-OAEP's decryption", s), false;
    out.resize(n);
    return true;
}

bool aesGcmEncrypt(std::string_view key, std::string_view nonce, std::string_view plaintext, std::string& out, std::string& error) {
    Provider alg(BCRYPT_AES_ALGORITHM);
    Key k;
    if (!aesKey(alg, key, k, error)) return false;
    if (nonce.size() != 12) return error = "the nonce is 12 bytes", false;
    if (plaintext.size() > 0x7FFFFFFF) return error = "too much to encrypt at once", false;
    unsigned char tag[16] = {};
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce = (PUCHAR)nonce.data();
    info.cbNonce = ULONG(nonce.size());
    info.pbTag = tag;
    info.cbTag = sizeof(tag);
    out.assign(plaintext.size() + sizeof(tag), '\0');
    ULONG n = 0;
    // (An empty plaintext still has its tag: BCrypt wants a buffer, which out has.)
    const NTSTATUS s = BCryptEncrypt(k.h, (PUCHAR)plaintext.data(), ULONG(plaintext.size()), &info, nullptr, 0, (PUCHAR)&out[0],
                                     ULONG(plaintext.size()), &n, 0);
    if (!ok(s)) return error = status("AES-GCM", s), false;
    memcpy(&out[plaintext.size()], tag, sizeof(tag));
    return true;
}

bool aesGcmDecrypt(std::string_view key, std::string_view nonce, std::string_view data, std::string& out, std::string& error) {
    Provider alg(BCRYPT_AES_ALGORITHM);
    Key k;
    if (!aesKey(alg, key, k, error)) return false;
    if (nonce.size() != 12) return error = "the nonce is 12 bytes", false;
    if (data.size() < 16) return error = "the ciphertext is shorter than its tag", false;
    const size_t n = data.size() - 16;
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce = (PUCHAR)nonce.data();
    info.cbNonce = ULONG(nonce.size());
    info.pbTag = (PUCHAR)data.data() + n;
    info.cbTag = 16;
    out.assign(n ? n : 1, '\0');
    ULONG done = 0;
    const NTSTATUS s = BCryptDecrypt(k.h, (PUCHAR)data.data(), ULONG(n), &info, nullptr, 0, (PUCHAR)&out[0], ULONG(n), &done, 0);
    out.resize(n);
    if (!ok(s)) return error = s == STATUS_AUTH_TAG_MISMATCH ? "the AES-GCM tag does not match" : status("AES-GCM's decryption", s), false;
    return true;
}

bool rsaSign(const RsaPrivate& key, std::string_view data, std::string& signature, std::string& error) {
    Provider alg(BCRYPT_RSA_ALGORITHM);
    if (!ok(alg.s)) return error = status("opening RSA", alg.s), false;
    Key k;
    if (!importPrivate(alg.h, key, k, error)) return false;
    const std::string digest = sha256(data);
    BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};
    ULONG n = 0;
    NTSTATUS s = BCryptSignHash(k.h, &padding, (PUCHAR)digest.data(), ULONG(digest.size()), nullptr, 0, &n, BCRYPT_PAD_PKCS1);
    if (!ok(s)) return error = status("the signature's size", s), false;
    signature.assign(n, '\0');
    s = BCryptSignHash(k.h, &padding, (PUCHAR)digest.data(), ULONG(digest.size()), (PUCHAR)&signature[0], n, &n, BCRYPT_PAD_PKCS1);
    if (!ok(s)) return error = status("signing", s), false;
    signature.resize(n);
    return true;
}

bool rsaVerify(const RsaPublic& key, std::string_view data, std::string_view signature) {
    Provider alg(BCRYPT_RSA_ALGORITHM);
    std::string error;
    Key k;
    if (!ok(alg.s) || !importPublic(alg.h, key, k, error)) return false;
    const std::string digest = sha256(data);
    BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};
    return ok(BCryptVerifySignature(k.h, &padding, (PUCHAR)digest.data(), ULONG(digest.size()), (PUCHAR)signature.data(), ULONG(signature.size()),
                                    BCRYPT_PAD_PKCS1));
}

bool rsaGenerate(unsigned bits, RsaPrivate& out, std::string& error) {
    Provider alg(BCRYPT_RSA_ALGORITHM);
    if (!ok(alg.s)) return error = status("opening RSA", alg.s), false;
    Key k;
    NTSTATUS s = BCryptGenerateKeyPair(alg.h, &k.h, bits, 0);
    if (ok(s)) s = BCryptFinalizeKeyPair(k.h, 0);
    if (!ok(s)) return error = status("making an RSA key", s), false;
    ULONG n = 0;
    s = BCryptExportKey(k.h, nullptr, BCRYPT_RSAPRIVATE_BLOB, nullptr, 0, &n, 0);
    std::string blob(n, '\0');
    if (ok(s)) s = BCryptExportKey(k.h, nullptr, BCRYPT_RSAPRIVATE_BLOB, (PUCHAR)&blob[0], n, &n, 0);
    if (!ok(s) || n < sizeof(BCRYPT_RSAKEY_BLOB)) return error = status("exporting the RSA key", s), false;
    BCRYPT_RSAKEY_BLOB head;
    memcpy(&head, blob.data(), sizeof(head));
    size_t at = sizeof(head);
    out.pub.exponent = stripZeros(blob.substr(at, head.cbPublicExp));
    at += head.cbPublicExp;
    out.pub.modulus = stripZeros(blob.substr(at, head.cbModulus));
    at += head.cbModulus;
    out.prime1 = stripZeros(blob.substr(at, head.cbPrime1));
    at += head.cbPrime1;
    out.prime2 = stripZeros(blob.substr(at, head.cbPrime2));
    return true;
}

} // namespace megler::app::reports::crypto
