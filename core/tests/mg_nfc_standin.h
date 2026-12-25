/*
 * A stand-in for the shell's NFC controller (megler_nfc_host) in the tests: a controller that is on, reads tags and emulates
 * cards, and:
 *
 *   a tag, each time tags are wanted (reader on): an ISO-DEP card of NFC-A (ATQA 44 00, SAK 20, historical bytes 80), UID
 *   04 A1 B2 C3 D4 E5 F6, numbered anew each time (7, 8 ...), with an NDEF message of one URI record,
 *   https://megler.example/nfc, on a type 4 tag of 2048 bytes that can be written. Its APDUs: any SELECT 9000, READ BINARY
 *   (00 B0) CA FE 90 00, anything else 6D 00; NFC-A's READ (30) the 16 bytes of four pages, any other frame refused
 *   (MEGLER_NFC_ERROR_UNSUPPORTED). It leaves when tags are no longer wanted.
 *
 *   a reader, the first time each of the app's AID groups is enabled -- the user, asked, always says yes: for a group of the
 *   category other, a visit on connection 1 (SELECT F0010203040506, the GET DATA 80 CA 9F 7F 00, a SELECT of an AID nobody
 *   registered, A0000000999999, then the field lost); for a payment group, one on connection 2 (SELECT of the PPSE,
 *   2PAY.SYS.DDF01, then the field lost). Each command waits for the response before the next is sent, as a reader does;
 *   the responses are kept (mg_nfc_standin_get).
 *
 * Its answers come from a thread of its own a few milliseconds after it is asked, as a controller's do.
 */
#ifndef MG_NFC_STANDIN_H
#define MG_NFC_STANDIN_H

#include "../include/megler.h"

typedef struct mg_nfc_standin_counts {
    int readers_on, readers_off;   /* reader(true), reader(false) */
    int transceives, written;      /* transceives asked, NDEF messages written */
    int groups;                    /* register_group calls */
    int enabled, foreground, disabled;  /* activate() asked for each */
    int settings;                  /* settings() shown */
    char responses[400];           /* what the app's card answered the readers: "<conn>:<hex> ..." */
} mg_nfc_standin_counts;

const megler_nfc_host *mg_nfc_standin(void);
void mg_nfc_standin_reset(void);
void mg_nfc_standin_get(mg_nfc_standin_counts *out);

#endif
