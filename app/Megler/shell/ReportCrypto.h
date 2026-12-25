// The compatibility reports' cryptography (docs/REPORTS.md, protocol v1), all of it Windows' own CNG (BCrypt), which
// Windows 10 Mobile 15254 has as a PC has it: SHA-256, the random bytes, AES-256-GCM, RSA-OAEP with SHA-256 for the key's
// wrapping under the project's public key, and RSA PKCS #1 v1.5 signatures with SHA-256 (a software key's: the tests' device
// key, and what verifies a Windows Hello key's signature). Keys come as DER, out of PEM: a public key as X.509's
// SubjectPublicKeyInfo, a private key (the tests' alone: Megler never holds the project's) as PKCS #8 or PKCS #1.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace megler::app::reports::crypto {

/// SHA-256 of `data`, its 32 bytes.
std::string sha256(std::string_view data);
/// Lower-case hex of `bytes`.
std::string hex(std::string_view bytes);
/// `n` bytes from the system's preferred generator; empty where it gave none.
std::string randomBytes(size_t n);

/// Standard base64, padded.
std::string base64(std::string_view bytes);
/// Base64 read back, white space ignored; false for anything else that is not base64.
bool unbase64(std::string_view text, std::string& out);

/// The DER inside a PEM block whose label is `label` ("PUBLIC KEY", "PRIVATE KEY", "RSA PRIVATE KEY"); false where there is
/// none.
bool pemToDer(std::string_view pem, std::string_view label, std::string& der);

struct RsaPublic {
    std::string modulus, exponent; // big-endian, no leading zeros
    unsigned bits() const;
};
struct RsaPrivate {
    RsaPublic pub;
    std::string prime1, prime2; // big-endian, no leading zeros
};

/// An RSA key's public half from X.509's SubjectPublicKeyInfo (rsaEncryption), or from PKCS #1's RSAPublicKey.
bool parsePublicKey(std::string_view der, RsaPublic& out, std::string& error);
/// A public key's SubjectPublicKeyInfo, DER (rsaEncryption, NULL parameters).
std::string subjectPublicKeyInfo(const RsaPublic& key);
/// An RSA private key from PKCS #8 (PrivateKeyInfo, rsaEncryption) or PKCS #1 (RSAPrivateKey).
bool parsePrivateKey(std::string_view der, RsaPrivate& out, std::string& error);

/// RSA-OAEP, SHA-256 for its hash and MGF1, no label: `data` (a 32-byte key) wrapped under `key`.
bool rsaOaepEncrypt(const RsaPublic& key, std::string_view data, std::string& out, std::string& error);
bool rsaOaepDecrypt(const RsaPrivate& key, std::string_view data, std::string& out, std::string& error);

/// AES-256-GCM with a 12-byte nonce and a 16-byte tag: `out` is the ciphertext with the tag after it.
bool aesGcmEncrypt(std::string_view key, std::string_view nonce, std::string_view plaintext, std::string& out, std::string& error);
/// The same undone; false where the tag does not match.
bool aesGcmDecrypt(std::string_view key, std::string_view nonce, std::string_view ciphertextAndTag, std::string& out, std::string& error);

/// RSASSA-PKCS1-v1_5 with SHA-256 over `data` (hashed here).
bool rsaSign(const RsaPrivate& key, std::string_view data, std::string& signature, std::string& error);
bool rsaVerify(const RsaPublic& key, std::string_view data, std::string_view signature);
/// A new RSA key pair of `bits` (the tests' software device key).
bool rsaGenerate(unsigned bits, RsaPrivate& out, std::string& error);

} // namespace megler::app::reports::crypto
