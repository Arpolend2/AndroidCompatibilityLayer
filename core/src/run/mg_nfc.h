/*
 * The phone's NFC between the shell and the framework (megler.h's megler_nfc_host; docs/NFC.md): the controller's state,
 * the tags held to the phone while the app wants them, the bytes sent to them and their answers, and host card emulation's
 * AID groups and APDUs. One queue of what the controller did, which the framework's thread for NFC reads
 * (drivers/mg_java_nfc.c, megler.Nfc); a transceive's or a write's answer is waited for by the thread that asked, as
 * Android's IsoDep.transceive blocks its caller.
 */
#ifndef MG_NFC_H
#define MG_NFC_H

#include "../../include/megler.h"
#include "../mg_base.h"

/* The run's controller (mg_run.c), or NULL for none: what was there before is forgotten. */
void mg_nfc_set_host(const megler_nfc_host *host);
/* The app has ended: tags no longer read, what waits dropped, every transceive waiting failed. */
void mg_nfc_end(void);
void mg_nfc_set_allowed(bool allowed);
bool mg_nfc_allowed(void);
bool mg_nfc_alive(void);

/* MEGLER_NFC_NONE, OFF or ON, and MEGLER_NFC_FEATURE_* into `features` (may be NULL). The shell is asked once; changes come as events. */
int mg_nfc_state(int *features);
/* Tags wanted (an activity reads them) or not. False when there is no NFC. */
bool mg_nfc_reader(bool on);
/*
 * Bytes to a tag held to the phone (MEGLER_NFC_TX_*), its answer waited for up to `timeout_ms`: 0 and the response
 * (malloc'd, `*out` and `*out_size`), or MEGLER_NFC_ERROR_* -- LOST at once for a tag that has gone, IO when no answer came.
 */
int mg_nfc_transceive(int tag, int kind, const u8 *data, int size, int timeout_ms, u8 **out, int *out_size);
/* An NDEF message written to the tag: 0 or MEGLER_NFC_ERROR_*. */
int mg_nfc_write_ndef(int tag, const u8 *data, int size, int timeout_ms);
/* Whether a tag the shell numbered is still held to the phone. */
bool mg_nfc_tag_present(int tag);

/* An AID group of the app's (megler.h's register_group): `count` AIDs of `sizes[i]` bytes each, one after the other. */
bool mg_nfc_register_group(const char *group, int category, const u8 *aids, const int *sizes, int count, const char *description);
/* MEGLER_NFC_GROUP_* asked for: the answer comes as a GROUP event. */
bool mg_nfc_activate(const char *group, int policy);
/* What a group is, as the shell last said (MEGLER_NFC_GROUP_*), or -2 when it has said nothing of it. */
int mg_nfc_group_policy(const char *group);
/* The response to connection `conn`'s last command APDU. */
bool mg_nfc_respond(int conn, const u8 *data, int size);
/* The phone's NFC settings or its tap-to-pay ones (MEGLER_NFC_SETTINGS_*). False with no shell to show them. */
bool mg_nfc_settings(int which);

/*
 * The next thing the controller did, for the framework: waited for up to `wait_ms` (0: not at all, -1: for ever). A copy,
 * which mg_nfc_free gives back; NULL when nothing came. TRANSCEIVED and WRITTEN are not among them: their callers have them.
 */
megler_nfc_event *mg_nfc_next(int wait_ms);
void mg_nfc_free(megler_nfc_event *e);

#endif /* MG_NFC_H */
