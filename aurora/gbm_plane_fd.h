#ifndef ANDROID_COMPATIBILITY_LAYER_GBM_PLANE_FD_H
#define ANDROID_COMPATIBILITY_LAYER_GBM_PLANE_FD_H

struct gbm_bo;

inline int auroraGbmPlaneFd(gbm_bo *buffer, int plane, int planes,
                            int (*perPlane)(gbm_bo *, int), int (*singlePlane)(gbm_bo *))
{
    if (!buffer || plane < 0 || plane >= planes) return -1;
    if (perPlane) return perPlane(buffer, plane);
    if (planes == 1 && plane == 0 && singlePlane) return singlePlane(buffer);
    return -1;
}

#endif
