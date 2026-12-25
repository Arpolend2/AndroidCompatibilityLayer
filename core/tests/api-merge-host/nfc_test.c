#include "../../include/megler.h"
#include "../../src/host/mg_host.h"
#include "../../src/run/mg_nfc.h"
#include <assert.h>
#include <stdio.h>

void mg_lock_acquire(mg_lock *lock) { (void)lock; }
void mg_lock_release(mg_lock *lock) { (void)lock; }
void mg_cond_init(mg_cond *cond) { (void)cond; }
void mg_cond_broadcast(mg_cond *cond) { (void)cond; }
void mg_log(int level, const char *format, ...) { (void)level; (void)format; }

static int reader_starts, reader_stops;

static int host_state(void *user, int *features)
{
    *features = MEGLER_NFC_FEATURE_READER;
    return *(int *)user;
}

static void host_reader(void *user, bool on)
{
    assert(*(int *)user == MEGLER_NFC_ON);
    if (on) reader_starts++;
    else reader_stops++;
}

int main(void)
{
    int on = MEGLER_NFC_ON, off = MEGLER_NFC_OFF, features;
    megler_nfc_host first = {0}, second = {0}, empty = {0};
    first.user = &on;
    first.state = host_state;
    first.reader = host_reader;
    second.user = &off;
    second.state = host_state;

    megler_nfc_set_host(&first);
    assert(!mg_nfc_alive());
    first.state = NULL;
    mg_nfc_start(&empty, true);
    assert(mg_nfc_allowed());
    assert(mg_nfc_state(&features) == MEGLER_NFC_ON);
    assert(features == MEGLER_NFC_FEATURE_READER);
    assert(mg_nfc_reader(true));
    assert(reader_starts == 1 && reader_stops == 0);
    mg_nfc_end();
    assert(reader_stops == 1);
    assert(!mg_nfc_allowed());

    mg_nfc_start(&empty, false);
    assert(!mg_nfc_allowed());
    assert(mg_nfc_state(&features) == MEGLER_NFC_NONE);
    assert(features == 0);
    assert(!mg_nfc_reader(true));
    mg_nfc_end();

    mg_nfc_start(&second, false);
    assert(!mg_nfc_allowed());
    assert(mg_nfc_state(&features) == MEGLER_NFC_OFF);
    mg_nfc_end();

    first.state = host_state;
    megler_nfc_set_host(&first);
    mg_nfc_start(&second, true);
    assert(mg_nfc_state(&features) == MEGLER_NFC_OFF);
    mg_nfc_end();
    mg_nfc_start(&empty, false);
    assert(mg_nfc_state(&features) == MEGLER_NFC_NONE);
    mg_nfc_end();

    megler_nfc_set_host(&first);
    megler_nfc_set_host(NULL);
    mg_nfc_start(&empty, false);
    assert(mg_nfc_state(&features) == MEGLER_NFC_NONE);
    mg_nfc_end();
    puts("NFC host registration checks passed");
    return 0;
}
