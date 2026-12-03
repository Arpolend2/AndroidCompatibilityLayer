#ifndef ANDROID_COMPATIBILITY_LAYER_NATIVE_GPU_METRICS_H
#define ANDROID_COMPATIBILITY_LAYER_NATIVE_GPU_METRICS_H

#include <stdint.h>

struct AuroraGpuFrameMetrics {
    uint64_t calls = 0;
    uint64_t draws = 0;
    uint64_t stateCalls = 0;
    uint64_t uploads = 0;
    uint64_t uploadBytes = 0;
    uint64_t unknownUploads = 0;
};

void auroraGpuFrameBegin();
AuroraGpuFrameMetrics auroraGpuFrameEnd();

#endif
