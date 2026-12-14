/*
 * A stand-in for the shell's speech synthesis (megler_speech_host) in the tests' runs of a Java app: two voices, "Test Voice
 * English" (en-US, female, Windows' default) and "Test Voice Russian" (ru-RU, male), and a speak that makes a 440 Hz tone at
 * 16 kHz, mono, 30 ms for each character of the SSML's text (an entity is one) divided by the <prosody> rate's multiplier,
 * each <mark> handed over at the frame its place in the text falls at. What it was last asked -- the voice's id and the
 * SSML -- and how many times, for the test to check (mg_speech_standin_heard).
 */
#ifndef MG_SPEECH_STANDIN_H
#define MG_SPEECH_STANDIN_H

#include "../include/megler.h"

#include <stddef.h>

const megler_speech_host *mg_speech_standin(void);
/* The voice's id and the SSML of the last speak, as "<id>|<ssml>", into `out`; how many speaks there have been. */
int mg_speech_standin_heard(char *out, size_t size);

#endif
