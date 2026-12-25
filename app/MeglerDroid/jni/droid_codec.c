/*
 * megler_codec_host on an Android device: an app's AAC and MP3 decoded by the device's own MediaCodec (HostCodec.java).
 * The core hands a decoder a packet at a time and takes blocks of 16-bit sound back; each decoder here is a
 * HostCodec.Codec and a buffer of its own for what pull_sound hands out (valid until that decoder's next call, as the
 * contract asks). Pictures are not done yet: H.264 and H.265 are not listed, and pull_picture has none.
 */
#include "droid_shell.h"

#include <stdlib.h>
#include <string.h>

typedef struct dcodec {
    jobject codec;      /* HostCodec.Codec, a global reference */
    jbyteArray packet;  /* the packets' buffer, a global reference */
    int packet_size;
    int16_t *samples;   /* what pull_sound handed out last */
    size_t samples_cap;
} dcodec;

static jclass g_codec_class, g_codec_obj_class;
static jmethodID m_supports, m_open, m_push, m_drain, m_pull, m_flush, m_close;
static jfieldID f_samples, f_frames, f_rate, f_channels, f_time;
static int g_kinds[8] = { -1, -1, -1, -1, -1, -1, -1, -1 }; /* supports(), asked once a kind */

bool droid_codec_init(JNIEnv *env)
{
    jclass c = (*env)->FindClass(env, "org/megler/droid/HostCodec");
    jclass k = (*env)->FindClass(env, "org/megler/droid/HostCodec$Codec");
    if (!c || !k) {
        (*env)->ExceptionClear(env);
        droid_err("codec: no HostCodec class: apps' sound decoders are the core's own");
        return false;
    }
    g_codec_class = (jclass)(*env)->NewGlobalRef(env, c);
    g_codec_obj_class = (jclass)(*env)->NewGlobalRef(env, k);
    m_supports = (*env)->GetStaticMethodID(env, c, "supports", "(I)Z");
    m_open = (*env)->GetStaticMethodID(env, c, "open", "(III[B)Lorg/megler/droid/HostCodec$Codec;");
    m_push = (*env)->GetStaticMethodID(env, c, "push", "(Lorg/megler/droid/HostCodec$Codec;[BIJ)Z");
    m_drain = (*env)->GetStaticMethodID(env, c, "drain", "(Lorg/megler/droid/HostCodec$Codec;)V");
    m_pull = (*env)->GetStaticMethodID(env, c, "pull", "(Lorg/megler/droid/HostCodec$Codec;)Z");
    m_flush = (*env)->GetStaticMethodID(env, c, "flush", "(Lorg/megler/droid/HostCodec$Codec;)V");
    m_close = (*env)->GetStaticMethodID(env, c, "close", "(Lorg/megler/droid/HostCodec$Codec;)V");
    f_samples = (*env)->GetFieldID(env, k, "samples", "[S");
    f_frames = (*env)->GetFieldID(env, k, "frames", "I");
    f_rate = (*env)->GetFieldID(env, k, "outRate", "I");
    f_channels = (*env)->GetFieldID(env, k, "outChannels", "I");
    f_time = (*env)->GetFieldID(env, k, "timeUs", "J");
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        droid_err("codec: HostCodec is incomplete");
        return false;
    }
    return m_supports && m_open && m_push && m_drain && m_pull && m_flush && m_close && f_samples && f_frames && f_rate && f_channels && f_time;
}

static bool sound_kind(int kind) { return kind == MEGLER_CODEC_AAC || kind == MEGLER_CODEC_MP3; }

static bool MEGLER_CB supports(void *user, int kind)
{
    JNIEnv *env;
    (void)user;
    if (!sound_kind(kind)) return false;
    if (g_kinds[kind] < 0) {
        env = droid_env();
        if (!env) return false;
        g_kinds[kind] = (*env)->CallStaticBooleanMethod(env, g_codec_class, m_supports, (jint)kind) ? 1 : 0;
        if (droid_check(env, "HostCodec.supports")) g_kinds[kind] = 0;
        droid_info("codec: the device's %s decoder: %s", kind == MEGLER_CODEC_AAC ? "AAC" : "MP3", g_kinds[kind] ? "there" : "none");
    }
    return g_kinds[kind] == 1;
}

static void *MEGLER_CB codec_open(void *user, int kind, const megler_codec_format *format)
{
    JNIEnv *env = droid_env();
    jbyteArray config = NULL;
    jobject k;
    dcodec *d;
    (void)user;
    if (!env || !sound_kind(kind) || !supports(user, kind)) return NULL;
    if (format->config && format->config_size) {
        config = (*env)->NewByteArray(env, (jsize)format->config_size);
        if (config) (*env)->SetByteArrayRegion(env, config, 0, (jsize)format->config_size, (const jbyte *)format->config);
    }
    k = (*env)->CallStaticObjectMethod(env, g_codec_class, m_open, (jint)kind, (jint)format->sample_rate, (jint)format->channels, config);
    if (config) (*env)->DeleteLocalRef(env, config);
    if (droid_check(env, "HostCodec.open") || !k) return NULL;
    d = (dcodec *)calloc(1, sizeof(*d));
    if (!d) {
        (*env)->CallStaticVoidMethod(env, g_codec_class, m_close, k);
        droid_check(env, "HostCodec.close");
        (*env)->DeleteLocalRef(env, k);
        return NULL;
    }
    d->codec = (*env)->NewGlobalRef(env, k);
    (*env)->DeleteLocalRef(env, k);
    return d;
}

static bool MEGLER_CB push(void *user, void *codec, const uint8_t *data, size_t size, int64_t time_us)
{
    JNIEnv *env = droid_env();
    dcodec *d = (dcodec *)codec;
    jboolean ok;
    (void)user;
    if (!env || !d || size > 0x7fffffff) return false;
    if (!d->packet || d->packet_size < (int)size) {
        int n = size < 4096 ? 4096 : (int)size * 2;
        jbyteArray a = (*env)->NewByteArray(env, n);
        if (!a) {
            (*env)->ExceptionClear(env);
            return false;
        }
        if (d->packet) (*env)->DeleteGlobalRef(env, d->packet);
        d->packet = (jbyteArray)(*env)->NewGlobalRef(env, a);
        (*env)->DeleteLocalRef(env, a);
        d->packet_size = n;
    }
    if (size) (*env)->SetByteArrayRegion(env, d->packet, 0, (jsize)size, (const jbyte *)data);
    ok = (*env)->CallStaticBooleanMethod(env, g_codec_class, m_push, d->codec, d->packet, (jint)size, (jlong)time_us);
    return !droid_check(env, "HostCodec.push") && ok;
}

static void MEGLER_CB drain(void *user, void *codec)
{
    JNIEnv *env = droid_env();
    dcodec *d = (dcodec *)codec;
    (void)user;
    if (!env || !d) return;
    (*env)->CallStaticVoidMethod(env, g_codec_class, m_drain, d->codec);
    droid_check(env, "HostCodec.drain");
}

static bool MEGLER_CB pull_sound(void *user, void *codec, megler_codec_sound *sound)
{
    JNIEnv *env = droid_env();
    dcodec *d = (dcodec *)codec;
    jshortArray a;
    jint frames, channels;
    size_t count;
    (void)user;
    if (!env || !d) return false;
    if (!(*env)->CallStaticBooleanMethod(env, g_codec_class, m_pull, d->codec) || droid_check(env, "HostCodec.pull")) return false;
    frames = (*env)->GetIntField(env, d->codec, f_frames);
    channels = (*env)->GetIntField(env, d->codec, f_channels);
    a = (jshortArray)(*env)->GetObjectField(env, d->codec, f_samples);
    if (!a || frames <= 0 || channels < 1 || channels > 2) {
        if (a) (*env)->DeleteLocalRef(env, a);
        return false;
    }
    count = (size_t)frames * (size_t)channels;
    if (count > (size_t)(*env)->GetArrayLength(env, a)) count = (size_t)(*env)->GetArrayLength(env, a);
    if (count > d->samples_cap) {
        int16_t *p = (int16_t *)realloc(d->samples, count * sizeof(int16_t));
        if (!p) {
            (*env)->DeleteLocalRef(env, a);
            return false;
        }
        d->samples = p;
        d->samples_cap = count;
    }
    (*env)->GetShortArrayRegion(env, a, 0, (jsize)count, (jshort *)d->samples);
    (*env)->DeleteLocalRef(env, a);
    memset(sound, 0, sizeof(*sound));
    sound->samples = d->samples;
    sound->frames = (int)(count / (size_t)channels);
    sound->channels = channels;
    sound->sample_rate = (*env)->GetIntField(env, d->codec, f_rate);
    sound->time_us = (int64_t)(*env)->GetLongField(env, d->codec, f_time);
    return sound->frames > 0 && sound->sample_rate > 0;
}

static void *MEGLER_CB pull_picture(void *user, void *codec, megler_codec_picture *picture)
{
    (void)user;
    (void)codec;
    (void)picture;
    return NULL;
}

static void MEGLER_CB release_picture(void *user, void *picture)
{
    (void)user;
    (void)picture;
}

static void MEGLER_CB flush(void *user, void *codec)
{
    JNIEnv *env = droid_env();
    dcodec *d = (dcodec *)codec;
    (void)user;
    if (!env || !d) return;
    (*env)->CallStaticVoidMethod(env, g_codec_class, m_flush, d->codec);
    droid_check(env, "HostCodec.flush");
}

static void MEGLER_CB codec_close(void *user, void *codec)
{
    JNIEnv *env = droid_env();
    dcodec *d = (dcodec *)codec;
    (void)user;
    if (!d) return;
    if (env) {
        (*env)->CallStaticVoidMethod(env, g_codec_class, m_close, d->codec);
        droid_check(env, "HostCodec.close");
        (*env)->DeleteGlobalRef(env, d->codec);
        if (d->packet) (*env)->DeleteGlobalRef(env, d->packet);
    }
    free(d->samples);
    free(d);
}

megler_codec_host droid_codec_host(void)
{
    megler_codec_host h;
    memset(&h, 0, sizeof(h));
    if (!g_codec_class) return h; /* (No HostCodec: the core's own AAC alone, as before.) */
    h.supports = supports;
    h.open = codec_open;
    h.push = push;
    h.drain = drain;
    h.pull_picture = pull_picture;
    h.release_picture = release_picture;
    h.pull_sound = pull_sound;
    h.flush = flush;
    h.close = codec_close;
    return h;
}
