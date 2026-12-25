/*
 * Megler's own adb daemon (docs/ADB.md): adb's protocol over TCP, its RSA key authorization with the user's answer, and
 * the services a developer uses -- a shell of Megler's own commands, logcat, and the file sync of `adb push` and `pull` --
 * done by the core of the app's process. Every app process starts it, and it listens while USB debugging is on (Android's
 * Settings, Developer options: Settings.Global's adb_enabled, kept for every app in the shared apps folder); the first
 * process to bind the port holds it, the others try again every two seconds and take it over when the holder's ends.
 */
#ifndef MG_ADBD_H
#define MG_ADBD_H

#include "../mg_base.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The user's answer to a host's key: refused, allowed for this connection, or allowed always (kept). */
enum { MG_ADBD_KEY_REFUSED = 0, MG_ADBD_KEY_ALLOWED_ONCE = 1, MG_ADBD_KEY_ALLOWED = 2 };

typedef struct mg_adbd_options {
    /* The TCP port to hold: 5555 where 0. -1: one of the system's choosing (the tests'), which mg_adbd_port then says. */
    int port;
    /* 127.0.0.1 alone (the `usb` setting: IP over USB and a PC's own adb), or every interface. */
    bool loopback_only;
    /* The file of the allowed keys, adb_keys's lines; NULL: <shared folder>/adb/adb_keys. */
    const char *keys_path;
    /*
     * The user asked whether a host whose key is not allowed yet may debug: the key's fingerprint (MD5 of the key as
     * Android shows it, "AB:CD:..."), and the name the host gave with it ("user@host"). Called on a thread of the
     * daemon's, which waits for the answer; one question at a time. NULL: every new key is refused.
     */
    int (*ask_key)(void *user, const char *fingerprint, const char *comment);
    void *ask_user;
    /* The Android package the process runs, for the shell's prompt, `ps`, `pm path`; NULL where none runs (the tests). */
    const char *package;
    /* The folder of the phone's apps (megler_run_config.apps_dir: apps.txt), for `pm list packages`; may be NULL. */
    const char *apps_dir;
    /*
     * The file whose line adb_enabled=1 has the daemon listen: the phone's settings every app shares, Settings.Global's
     * among them, defaults.ini of the apps folder (android/provider/Settings.java), looked at every half second; while it says otherwise (or is not
     * there) nothing listens, and a connection there was is ended. NULL: always on (the tests).
     */
    const char *enabled_file;
    /*
     * The shell's installer (megler_system_host.install_apk): an APK at a host path, by its name, for `pm install` (adb
     * install). True when the shell took it; the app is installed when apps.txt has it at the APK's version, or not when
     * installs/<name>.txt of the apps folder says why. NULL: pm install says there is no installer.
     */
    bool (*install_apk)(void *user, const char *host_path, const char *name);
    void *install_user;
} mg_adbd_options;

/* Starts the daemon with these options (copied). False when it runs already or could not start a thread. */
bool mg_adbd_start(const mg_adbd_options *options);
/*
 * For megler_run (run/mg_run.c): starts the daemon for the app that runs in this process where debugging is on -- the
 * file adb/enabled in the shared folder (its text `usb` for loopback alone), or the app's flag `adbd` -- with the shell's
 * question for a new key (megler_system_host.adb_key). Nothing where it is off.
 */
void mg_adbd_start_for_app(const char *package, const char *apps_dir, int (*ask_key)(void *user, const char *fingerprint, const char *comment), void *ask_user,
                           bool (*install_apk)(void *user, const char *host_path, const char *name), void *install_user);
/* adb_enabled was written in this process (megler.Native.adbSettingsChanged): looked at again at once. */
void mg_adbd_setting_changed(void);
/* "Revoke USB debugging authorizations": the allowed keys forgotten, every connection ended. */
void mg_adbd_clear_keys(void);
/* The port this process holds: 0 while another process holds it, or the daemon does not run. */
int mg_adbd_port(void);
/* Stops listening and ends every connection, waiting for their threads (the tests'). */
void mg_adbd_stop(void);

/* ----------------------------------------------------------------- keys and signatures (mg_adb_rsa.c) */

#define MG_ADB_RSA_WORDS 64            /* 2048 bits, the one size adb's keys have */

typedef struct mg_adb_rsa_key {
    u32 n[MG_ADB_RSA_WORDS];           /* the modulus, least significant word first */
    u32 n0inv;                         /* -1/n[0] mod 2^32 */
    u32 rr[MG_ADB_RSA_WORDS];          /* R^2 mod n, R = 2^2048 */
    u32 e;
} mg_adb_rsa_key;

/*
 * A key from adb's public key format: base64 of its 524 bytes (the modulus' length in words, n0inv, the modulus, R^2 mod
 * n, the exponent; little-endian words), as `adbkey.pub` and AUTH RSAPUBLICKEY have it, up to the first space or the end.
 * n0inv and R^2 are worked out here, not taken from the key. False for anything else.
 */
bool mg_adb_rsa_parse(const char *text, size_t len, mg_adb_rsa_key *out);
/* The key in that format, base64, NUL-terminated, into `out` (at least 704 bytes). */
void mg_adb_rsa_format(const mg_adb_rsa_key *k, char *out);
/* A key from its modulus (big-endian bytes, 256 of them) and exponent: n0inv and R^2 worked out. */
void mg_adb_rsa_from_modulus(const u8 n_be[256], u32 e, mg_adb_rsa_key *out);
/*
 * Whether `sig` (256 bytes, big-endian) is the key's signature of the 20 bytes of `token` as adb's host makes it:
 * RSA_sign(NID_sha1) of the token as the digest -- PKCS#1 v1.5 with SHA-1's DigestInfo around the token itself.
 */
bool mg_adb_rsa_verify(const mg_adb_rsa_key *k, const u8 *token, size_t token_len, const u8 *sig, size_t sig_len);
/* base ^ exp mod n, all big-endian bytes of 256 (exp's too): the tests' signing with a private exponent. */
void mg_adb_rsa_modexp(const mg_adb_rsa_key *k, const u8 base_be[256], const u8 exp_be[256], u8 out_be[256]);
/* The fingerprint Android shows for a key: MD5 of the decoded key, its 16 bytes in hex with colons. `out` 48 bytes. */
bool mg_adb_key_fingerprint(const char *text, size_t len, char *out);
/* Base64 (RFC 4648 with padding): the bytes written, or -1 for what is not base64. */
int mg_adb_base64_decode(const char *in, size_t len, u8 *out, size_t cap);
size_t mg_adb_base64_encode(const u8 *in, size_t len, char *out);
void mg_adb_md5(const void *data, size_t len, u8 out[16]);

#ifdef __cplusplus
}
#endif

#endif
