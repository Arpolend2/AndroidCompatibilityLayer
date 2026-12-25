#include <aaudio/AAudio.h>
#include <android/log.h>
#include <android/native_activity.h>

static AAudioStream* stream;

static aaudio_data_callback_result_t fill(AAudioStream* active, void* user, void* data, int32_t frames)
{
    static unsigned phase;
    int16_t* samples = data;
    (void)active;
    (void)user;

    for (int32_t frame = 0; frame < frames; ++frame) {
        const int polarity = phase < 50 ? 1 : -1;
        samples[2 * frame] = (int16_t)(12000 * polarity);
        samples[2 * frame + 1] = (int16_t)(-6000 * polarity);
        if (++phase == 100) phase = 0;
    }
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

static void start(ANativeActivity* activity)
{
    AAudioStreamBuilder* builder = NULL;
    aaudio_result_t status = AAudio_createStreamBuilder(&builder);
    if (status == AAUDIO_OK) {
        AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
        AAudioStreamBuilder_setChannelCount(builder, 2);
        AAudioStreamBuilder_setSampleRate(builder, 44100);
        AAudioStreamBuilder_setDataCallback(builder, fill, NULL);
        status = AAudioStreamBuilder_openStream(builder, &stream);
        AAudioStreamBuilder_delete(builder);
        if (status == AAUDIO_OK)
            status = AAudioStream_requestStart(stream);
    }
    if (status == AAUDIO_OK) {
        __android_log_write(ANDROID_LOG_INFO, "MeglerArm64Probe", "ARM64 AAudio stream started");
    } else {
        __android_log_print(ANDROID_LOG_ERROR, "MeglerArm64Probe", "ARM64 AAudio start failed: %d", status);
        ANativeActivity_finish(activity);
    }
}

static void destroy(ANativeActivity* activity)
{
    (void)activity;
    if (stream && AAudioStream_close(stream) == AAUDIO_OK)
        __android_log_write(ANDROID_LOG_INFO, "MeglerArm64Probe", "ARM64 AAudio stream closed");
}

void ANativeActivity_onCreate(ANativeActivity* activity, void* saved_state, size_t saved_size)
{
    (void)saved_state;
    (void)saved_size;
    activity->callbacks->onStart = start;
    activity->callbacks->onDestroy = destroy;
}
