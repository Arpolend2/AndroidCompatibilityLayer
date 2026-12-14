/*
 * libcamera2ndk's camera manager (NdkCameraManager.h) and its cameras' characteristics (NdkCameraMetadata.h), for an app's
 * native code: the cameras the Java framework's camera2 has (android/hardware/camera2/impl/MeglerCameras.java, the overlay's,
 * over mg_java_camera.c and the shell's megler_camera_host: Windows.Media.Capture on a phone), by the same ids -- a camera's
 * index as text, "0" the first -- and with the same characteristics, those of a LEGACY camera: which way it faces and how far
 * its picture is turned, whether it focuses and has a light, as the camera says them without being opened, and the rest as
 * MeglerCameras sets them. What only an open camera says -- its sizes and frame rates, hence its stream configurations and
 * its sensor's array -- is not among them: Android's camera service answers characteristics with no camera opened, and
 * opening one here asks Windows for it, which lights the camera's lamp and may ask the user, for an app that only wanted to
 * know what cameras there are.
 *
 * These names were not loaded before, and a call of one fell to the loader's stub, which answers 0: T-Bank's libi.so (8.7.0,
 * the function at +0x13ce5c, on a thread of its own some 20 s after the start) took that 0 from
 * ACameraManager_getCameraIdList for ACAMERA_OK, read the list it was to be given, which nothing had written, and ended the
 * app reading through null (+0x13cf98, the HP Elite x3 on 0.1.0.799, twice). It asks each camera's ACAMERA_LENS_FACING and
 * ACAMERA_INFO_SUPPORTED_HARDWARE_LEVEL and whether it is a logical multi-camera; its Executor.exec4 asks the same.
 *
 * Not here: opening a camera (ACameraManager_openCamera, ACameraDevice_*, capture sessions) and the availability callbacks.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../bionic/mg_bionic.h"
#include "mg_java.h"

/* NdkCameraError.h's camera_status_t, those answered here. */
enum { G_ACAMERA_OK = 0, G_ACAMERA_ERROR_INVALID_PARAMETER = -10001, G_ACAMERA_ERROR_METADATA_NOT_FOUND = -10004 };

/* NdkCameraMetadata.h's types of an entry's values. */
enum { G_TYPE_BYTE = 0, G_TYPE_INT32 = 1, G_TYPE_FLOAT = 2, G_TYPE_RATIONAL = 5 };

/* NdkCameraMetadataTags.h's tags: the section's number << 16, and the tag's place in it. */
#define TAG(section, n) ((u32)(section) << 16 | (u32)(n))
enum {
    S_COLOR_CORRECTION = 0, S_CONTROL = 1, S_EDGE = 3, S_FLASH_INFO = 5, S_HOT_PIXEL = 6, S_LENS = 8, S_LENS_INFO = 9,
    S_NOISE_REDUCTION = 10, S_REQUEST = 12, S_SCALER = 13, S_SENSOR = 14, S_SENSOR_INFO = 15, S_STATISTICS_INFO = 18,
    S_TONEMAP = 19, S_INFO = 21, S_SYNC = 23
};

/* NdkCameraManager.h's ACameraIdList, as native code reads it. */
typedef struct g_id_list {
    int numCameras;
    const char **cameraIds;
} g_id_list;

/* NdkCameraMetadata.h's ACameraMetadata_const_entry: the values are the metadata's, read where they lie. */
typedef struct g_const_entry {
    u32 tag;
    u8 type;
    u32 count;
    const void *data;
} g_const_entry;

#define MAX_ENTRIES 48

typedef struct md_entry {
    u32 tag;
    u8 type;
    u32 count;
    union {
        u8 b[16];
        i32 i[4];
        float f[4];
    } v;
} md_entry;

/* An ACameraMetadata: a camera's characteristics, its tags in the order they were set (ACameraMetadata_getAllTags). */
typedef struct g_metadata {
    u32 n;
    u32 tags[MAX_ENTRIES];
    md_entry e[MAX_ENTRIES];
} g_metadata;

/* An ACameraManager: nothing of its own, the cameras are the core's. */
typedef struct g_manager {
    int unused;
} g_manager;

static md_entry *put(g_metadata *md, u32 tag, u8 type, u32 count)
{
    md_entry *e;
    if (md->n >= MAX_ENTRIES) return NULL;
    md->tags[md->n] = tag;
    e = &md->e[md->n++];
    e->tag = tag;
    e->type = type;
    e->count = count;
    return e;
}

static void put_bytes(g_metadata *md, u32 tag, const u8 *b, u32 count)
{
    md_entry *e = put(md, tag, G_TYPE_BYTE, count);
    if (e) memcpy(e->v.b, b, count);
}

static void put_byte(g_metadata *md, u32 tag, u8 b) { put_bytes(md, tag, &b, 1); }

static void put_ints(g_metadata *md, u32 tag, const i32 *v, u32 count)
{
    md_entry *e = put(md, tag, G_TYPE_INT32, count);
    if (e) memcpy(e->v.i, v, count * sizeof(i32));
}

static void put_int(g_metadata *md, u32 tag, i32 v) { put_ints(md, tag, &v, 1); }

static void put_floats(g_metadata *md, u32 tag, const float *v, u32 count)
{
    md_entry *e = put(md, tag, G_TYPE_FLOAT, count);
    if (e) memcpy(e->v.f, v, count * sizeof(float));
}

static void put_float(g_metadata *md, u32 tag, float v) { put_floats(md, tag, &v, 1); }

/* A camera's index from its id: the index as text, nothing else; -1 for an id that is no camera's. */
static int camera_index(const char *id)
{
    int i = 0, n;
    const char *p;
    if (!id || !*id || strlen(id) > 4) return -1;
    for (p = id; *p; p++) {
        if (*p < '0' || *p > '9') return -1;
        i = i * 10 + (*p - '0');
    }
    if (id[0] == '0' && id[1]) return -1;
    n = mg_jcamera_count();
    return i < n ? i : -1;
}

/* The characteristics of camera `index`, as MeglerCameras.characteristics has those it knows without opening the camera. */
static g_metadata *characteristics(int index)
{
    static const u8 af_modes[] = { 0 /* OFF */, 1 /* AUTO */, 3 /* CONTINUOUS_VIDEO */, 4 /* CONTINUOUS_PICTURE */ };
    static const u8 ae_modes[] = { 1 /* ON */, 2 /* ON_AUTO_FLASH */, 3 /* ON_ALWAYS_FLASH */ };
    static const i32 compensation[] = { 0, 0 }, regions[] = { 0, 0, 0 }, streams[] = { 0, 3, 1 };
    static const float physical[] = { 4.8f, 3.6f };
    megler_camera_info info;
    g_metadata *md;
    bool front, focus, torch;
    md_entry *e;
    /* (As MeglerCameras.info: a camera that says nothing is a back one turned 90 degrees.) */
    if (!mg_jcamera_info(index, &info)) {
        memset(&info, 0, sizeof(info));
        info.orientation = 90;
    }
    front = info.facing == MEGLER_CAMERA_FRONT;
    focus = info.focus != 0;
    torch = info.light > 0;
    md = (g_metadata *)mg_alloc(sizeof(*md));
    put_byte(md, TAG(S_LENS, 5) /* LENS_FACING */, front ? 0 /* FRONT */ : 1 /* BACK */);
    put_int(md, TAG(S_SENSOR, 14) /* SENSOR_ORIENTATION */, ((info.orientation % 360) + 360) % 360);
    put_byte(md, TAG(S_INFO, 0) /* INFO_SUPPORTED_HARDWARE_LEVEL */, 2 /* LEGACY */);
    put_byte(md, TAG(S_REQUEST, 12) /* REQUEST_AVAILABLE_CAPABILITIES */, 0 /* BACKWARD_COMPATIBLE */);
    put_bytes(md, TAG(S_CONTROL, 23) /* CONTROL_AF_AVAILABLE_MODES */, af_modes, focus ? 4 : 1);
    put_bytes(md, TAG(S_CONTROL, 19) /* CONTROL_AE_AVAILABLE_MODES */, ae_modes, torch ? 3 : 1);
    put_byte(md, TAG(S_CONTROL, 27) /* CONTROL_AWB_AVAILABLE_MODES */, 1 /* AUTO */);
    put_byte(md, TAG(S_CONTROL, 38) /* CONTROL_AVAILABLE_MODES */, 1 /* AUTO */);
    put_byte(md, TAG(S_CONTROL, 25) /* CONTROL_AVAILABLE_SCENE_MODES */, 0 /* DISABLED */);
    put_byte(md, TAG(S_CONTROL, 24) /* CONTROL_AVAILABLE_EFFECTS */, 0 /* OFF */);
    put_byte(md, TAG(S_CONTROL, 26) /* CONTROL_AVAILABLE_VIDEO_STABILIZATION_MODES */, 0 /* OFF */);
    put_ints(md, TAG(S_CONTROL, 21) /* CONTROL_AE_COMPENSATION_RANGE */, compensation, 2);
    e = put(md, TAG(S_CONTROL, 22) /* CONTROL_AE_COMPENSATION_STEP */, G_TYPE_RATIONAL, 1);
    if (e) {
        e->v.i[0] = 1;
        e->v.i[1] = 2;
    }
    put_byte(md, TAG(S_CONTROL, 36) /* CONTROL_AE_LOCK_AVAILABLE */, 0);
    put_byte(md, TAG(S_CONTROL, 37) /* CONTROL_AWB_LOCK_AVAILABLE */, 0);
    put_ints(md, TAG(S_CONTROL, 28) /* CONTROL_MAX_REGIONS: AE, AWB, AF */, regions, 3);
    put_byte(md, TAG(S_FLASH_INFO, 0) /* FLASH_INFO_AVAILABLE */, torch ? 1 : 0);
    put_float(md, TAG(S_LENS_INFO, 5) /* LENS_INFO_MINIMUM_FOCUS_DISTANCE */, focus ? 10.0f : 0.0f);
    put_float(md, TAG(S_LENS_INFO, 4) /* LENS_INFO_HYPERFOCAL_DISTANCE */, 0.0f);
    put_byte(md, TAG(S_LENS_INFO, 7) /* LENS_INFO_FOCUS_DISTANCE_CALIBRATION */, 0 /* UNCALIBRATED */);
    put_float(md, TAG(S_LENS_INFO, 2) /* LENS_INFO_AVAILABLE_FOCAL_LENGTHS */, 4.0f);
    put_float(md, TAG(S_LENS_INFO, 0) /* LENS_INFO_AVAILABLE_APERTURES */, 2.0f);
    put_float(md, TAG(S_LENS_INFO, 1) /* LENS_INFO_AVAILABLE_FILTER_DENSITIES */, 0.0f);
    put_byte(md, TAG(S_LENS_INFO, 3) /* LENS_INFO_AVAILABLE_OPTICAL_STABILIZATION */, 0 /* OFF */);
    put_floats(md, TAG(S_SENSOR_INFO, 5) /* SENSOR_INFO_PHYSICAL_SIZE */, physical, 2);
    put_byte(md, TAG(S_SENSOR_INFO, 8) /* SENSOR_INFO_TIMESTAMP_SOURCE */, 0 /* UNKNOWN */);
    put_float(md, TAG(S_SCALER, 4) /* SCALER_AVAILABLE_MAX_DIGITAL_ZOOM */, 1.0f);
    put_byte(md, TAG(S_SCALER, 13) /* SCALER_CROPPING_TYPE */, 0 /* CENTER_ONLY */);
    put_int(md, TAG(S_REQUEST, 11) /* REQUEST_PARTIAL_RESULT_COUNT */, 1);
    put_byte(md, TAG(S_REQUEST, 10) /* REQUEST_PIPELINE_MAX_DEPTH */, 3);
    put_ints(md, TAG(S_REQUEST, 6) /* REQUEST_MAX_NUM_OUTPUT_STREAMS */, streams, 3);
    put_int(md, TAG(S_SYNC, 1) /* SYNC_MAX_LATENCY */, -1 /* UNKNOWN */);
    put_byte(md, TAG(S_STATISTICS_INFO, 0) /* STATISTICS_INFO_AVAILABLE_FACE_DETECT_MODES */, 0 /* OFF */);
    put_int(md, TAG(S_STATISTICS_INFO, 2) /* STATISTICS_INFO_MAX_FACE_COUNT */, 0);
    put_byte(md, TAG(S_EDGE, 2) /* EDGE_AVAILABLE_EDGE_MODES */, 0 /* OFF */);
    put_byte(md, TAG(S_NOISE_REDUCTION, 2) /* NOISE_REDUCTION_AVAILABLE_NOISE_REDUCTION_MODES */, 0 /* OFF */);
    put_byte(md, TAG(S_COLOR_CORRECTION, 4) /* COLOR_CORRECTION_AVAILABLE_ABERRATION_MODES */, 0 /* OFF */);
    put_byte(md, TAG(S_HOT_PIXEL, 1) /* HOT_PIXEL_AVAILABLE_HOT_PIXEL_MODES */, 0 /* OFF */);
    put_byte(md, TAG(S_TONEMAP, 5) /* TONEMAP_AVAILABLE_TONE_MAP_MODES */, 1 /* FAST */);
    return md;
}

static g_manager *g_ACameraManager_create(void) { return (g_manager *)mg_alloc(sizeof(g_manager)); }

static void g_ACameraManager_delete(g_manager *m) { free(m); }

/* The cameras' ids, "0" to "n-1", in one block that ACameraManager_deleteCameraIdList frees; none on a phone without cameras. */
static int g_ACameraManager_getCameraIdList(g_manager *m, g_id_list **out)
{
    static volatile i32 said;
    int n, i;
    g_id_list *l;
    char *text;
    if (!m || !out) return G_ACAMERA_ERROR_INVALID_PARAMETER;
    n = mg_jcamera_count();
    if (n > 99) n = 99;
    l = (g_id_list *)mg_alloc(sizeof(*l) + (size_t)(n ? n : 1) * (sizeof(char *) + 4));
    l->numCameras = n;
    l->cameraIds = (const char **)(l + 1);
    text = (char *)(l->cameraIds + (n ? n : 1));
    for (i = 0; i < n; i++) {
        snprintf(text + i * 4, 4, "%d", i);
        l->cameraIds[i] = text + i * 4;
    }
    *out = l;
    if (mg_atomic_add(&said, 1) == 1) mg_info("camera2ndk: the app's native code asked for the cameras: %d", n);
    return G_ACAMERA_OK;
}

static void g_ACameraManager_deleteCameraIdList(g_id_list *l) { free(l); }

static int g_ACameraManager_getCameraCharacteristics(g_manager *m, const char *id, g_metadata **out)
{
    int index;
    if (!m || !id || !out) return G_ACAMERA_ERROR_INVALID_PARAMETER;
    index = camera_index(id);
    /* (Android's camera service: "Camera ID %s does not exist!", and the NDK answers so.) */
    if (index < 0) return G_ACAMERA_ERROR_INVALID_PARAMETER;
    *out = characteristics(index);
    return G_ACAMERA_OK;
}

static int g_ACameraMetadata_getConstEntry(const g_metadata *md, u32 tag, g_const_entry *out)
{
    u32 i;
    if (!md || !out) return G_ACAMERA_ERROR_INVALID_PARAMETER;
    for (i = 0; i < md->n; i++)
        if (md->e[i].tag == tag) {
            out->tag = tag;
            out->type = md->e[i].type;
            out->count = md->e[i].count;
            out->data = &md->e[i].v;
            return G_ACAMERA_OK;
        }
    return G_ACAMERA_ERROR_METADATA_NOT_FOUND;
}

static int g_ACameraMetadata_getAllTags(const g_metadata *md, i32 *n, const u32 **tags)
{
    if (!md || !n || !tags) return G_ACAMERA_ERROR_INVALID_PARAMETER;
    *n = (i32)md->n;
    *tags = md->tags;
    return G_ACAMERA_OK;
}

static g_metadata *g_ACameraMetadata_copy(const g_metadata *md)
{
    g_metadata *copy;
    if (!md) return NULL;
    copy = (g_metadata *)mg_alloc(sizeof(*copy));
    memcpy(copy, md, sizeof(*copy));
    return copy;
}

static void g_ACameraMetadata_free(g_metadata *md) { free(md); }

/* None of the phone's cameras is several cameras in one (a logical multi-camera): false, and nothing written, as Android. */
static bool g_ACameraMetadata_isLogicalMultiCamera(const g_metadata *md, size_t *n, const char *const **ids)
{
    (void)md;
    (void)n;
    (void)ids;
    return false;
}

#define N(n, f) MG_WRAP(n, f)

static const mg_sym k_camera_ndk[] = {
    N("ACameraManager_create", g_ACameraManager_create),
    N("ACameraManager_delete", g_ACameraManager_delete),
    N("ACameraManager_getCameraIdList", g_ACameraManager_getCameraIdList),
    N("ACameraManager_deleteCameraIdList", g_ACameraManager_deleteCameraIdList),
    N("ACameraManager_getCameraCharacteristics", g_ACameraManager_getCameraCharacteristics),
    N("ACameraMetadata_getConstEntry", g_ACameraMetadata_getConstEntry),
    N("ACameraMetadata_getAllTags", g_ACameraMetadata_getAllTags),
    N("ACameraMetadata_copy", g_ACameraMetadata_copy),
    N("ACameraMetadata_free", g_ACameraMetadata_free),
    N("ACameraMetadata_isLogicalMultiCamera", g_ACameraMetadata_isLogicalMultiCamera),
    MG_END
};

const mg_sym *mg_camera_ndk_table(void) { return k_camera_ndk; }
