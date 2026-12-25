// Overlay of core/framework/gen-src/android/hardware/camera2/CameraCharacteristics.java, written by
// tools/compat/camera2-overlays.py from that generated stub (run it again rather than editing this file).
// It differs in having keys and values: a camera's characteristics as the phone's camera has them (CameraManager, the
// overlay's, fills them), which CameraX reads before it opens a camera.
package android.hardware.camera2;

@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public final class CameraCharacteristics extends android.hardware.camera2.CameraMetadata {
    private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
    // ---- Megler: the values, by their keys' names, and the keys themselves in the order they were set.
    private final java.util.LinkedHashMap<java.lang.String, java.lang.Object> mMeglerValues = new java.util.LinkedHashMap<>();
    private final java.util.LinkedHashMap<java.lang.String, Key> mMeglerKeys = new java.util.LinkedHashMap<>();
    /** This layer's: a key's value set (null takes it away). */
    public void meglerSet(Key key, java.lang.Object value) {
        if (key == null) return;
        if (value == null) {
            mMeglerValues.remove(key.getName());
            mMeglerKeys.remove(key.getName());
        } else {
            mMeglerValues.put(key.getName(), value);
            mMeglerKeys.put(key.getName(), key);
        }
    }
    /** This layer's: the value of the key of this name, or null. */
    public java.lang.Object meglerGet(java.lang.String name) { return meglerRead(name); }
    private Runnable mMeglerLoadDetails;
    /** These fields need the camera's stream capabilities; listing their keys need not open it. */
    public void meglerDeferDetails(Runnable load, Key... keys) {
        mMeglerLoadDetails = load;
        for (Key key : keys) mMeglerKeys.put(key.getName(), key);
    }
    private synchronized java.lang.Object meglerRead(java.lang.String name) {
        if (mMeglerLoadDetails != null && !mMeglerValues.containsKey(name) && mMeglerKeys.containsKey(name)) {
            mMeglerLoadDetails.run();
            mMeglerLoadDetails = null;
        }
        return mMeglerValues.get(name);
    }
    private java.util.List<CaptureRequest.Key> mMeglerRequestKeys = new java.util.ArrayList<>();
    private java.util.List<CaptureResult.Key> mMeglerResultKeys = new java.util.ArrayList<>();
    /** This layer's: the request and result keys the camera takes and says (getAvailableCaptureRequestKeys, ...ResultKeys). */
    public void meglerSetAvailableKeys(java.util.List<CaptureRequest.Key> request, java.util.List<CaptureResult.Key> result) {
        mMeglerRequestKeys = request;
        mMeglerResultKeys = result;
    }
    public static final android.hardware.camera2.CameraCharacteristics.Key AUTOMOTIVE_LENS_FACING = new android.hardware.camera2.CameraCharacteristics.Key("android.automotive.lensFacing", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key AUTOMOTIVE_LOCATION = new android.hardware.camera2.CameraCharacteristics.Key("android.automotive.location", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key COLOR_CORRECTION_AVAILABLE_ABERRATION_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.color.correctionAvailableAberrationModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key COLOR_CORRECTION_AVAILABLE_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.color.correctionAvailableModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key COLOR_CORRECTION_COLOR_TEMPERATURE_RANGE = new android.hardware.camera2.CameraCharacteristics.Key("android.color.correctionColorTemperatureRange", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AE_AVAILABLE_ANTIBANDING_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.control.aeAvailableAntibandingModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AE_AVAILABLE_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.control.aeAvailableModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AE_AVAILABLE_PRIORITY_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.control.aeAvailablePriorityModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES = new android.hardware.camera2.CameraCharacteristics.Key("android.control.aeAvailableTargetFpsRanges", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AE_COMPENSATION_RANGE = new android.hardware.camera2.CameraCharacteristics.Key("android.control.aeCompensationRange", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AE_COMPENSATION_STEP = new android.hardware.camera2.CameraCharacteristics.Key("android.control.aeCompensationStep", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AE_LOCK_AVAILABLE = new android.hardware.camera2.CameraCharacteristics.Key("android.control.aeLockAvailable", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AF_AVAILABLE_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.control.afAvailableModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AUTOFRAMING_AVAILABLE = new android.hardware.camera2.CameraCharacteristics.Key("android.control.autoframingAvailable", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AVAILABLE_EFFECTS = new android.hardware.camera2.CameraCharacteristics.Key("android.control.availableEffects", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AVAILABLE_EXTENDED_SCENE_MODE_CAPABILITIES = new android.hardware.camera2.CameraCharacteristics.Key("android.control.availableExtendedSceneModeCapabilities", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AVAILABLE_EXTENDED_SCENE_MODE_MAX_SIZES = new android.hardware.camera2.CameraCharacteristics.Key("android.control.availableExtendedSceneModeMaxSizes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AVAILABLE_EXTENDED_SCENE_MODE_ZOOM_RATIO_RANGES = new android.hardware.camera2.CameraCharacteristics.Key("android.control.availableExtendedSceneModeZoomRatioRanges", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AVAILABLE_HIGH_SPEED_VIDEO_CONFIGURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.control.availableHighSpeedVideoConfigurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AVAILABLE_HIGH_SPEED_VIDEO_CONFIGURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.control.availableHighSpeedVideoConfigurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AVAILABLE_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.control.availableModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AVAILABLE_SCENE_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.control.availableSceneModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AVAILABLE_SETTINGS_OVERRIDES = new android.hardware.camera2.CameraCharacteristics.Key("android.control.availableSettingsOverrides", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AVAILABLE_VIDEO_STABILIZATION_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.control.availableVideoStabilizationModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AWB_AVAILABLE_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.control.awbAvailableModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AWB_LOCK_AVAILABLE = new android.hardware.camera2.CameraCharacteristics.Key("android.control.awbLockAvailable", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_LOW_LIGHT_BOOST_INFO_LUMINANCE_RANGE = new android.hardware.camera2.CameraCharacteristics.Key("android.control.lowLightBoostInfoLuminanceRange", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_MAX_REGIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.control.maxRegions", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_MAX_REGIONS_AE = new android.hardware.camera2.CameraCharacteristics.Key("android.control.maxRegionsAe", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_MAX_REGIONS_AF = new android.hardware.camera2.CameraCharacteristics.Key("android.control.maxRegionsAf", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_MAX_REGIONS_AWB = new android.hardware.camera2.CameraCharacteristics.Key("android.control.maxRegionsAwb", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_POST_RAW_SENSITIVITY_BOOST_RANGE = new android.hardware.camera2.CameraCharacteristics.Key("android.control.postRawSensitivityBoostRange", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_ZOOM_RATIO_RANGE = new android.hardware.camera2.CameraCharacteristics.Key("android.control.zoomRatioRange", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key DEPTH_AVAILABLE_DEPTH_MIN_FRAME_DURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.depth.availableDepthMinFrameDurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key DEPTH_AVAILABLE_DEPTH_MIN_FRAME_DURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.depth.availableDepthMinFrameDurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key DEPTH_AVAILABLE_DEPTH_STALL_DURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.depth.availableDepthStallDurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key DEPTH_AVAILABLE_DEPTH_STALL_DURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.depth.availableDepthStallDurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key DEPTH_AVAILABLE_DEPTH_STREAM_CONFIGURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.depth.availableDepthStreamConfigurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key DEPTH_AVAILABLE_DEPTH_STREAM_CONFIGURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.depth.availableDepthStreamConfigurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key DEPTH_AVAILABLE_DYNAMIC_DEPTH_MIN_FRAME_DURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.depth.availableDynamicDepthMinFrameDurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key DEPTH_AVAILABLE_DYNAMIC_DEPTH_MIN_FRAME_DURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.depth.availableDynamicDepthMinFrameDurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key DEPTH_AVAILABLE_DYNAMIC_DEPTH_STALL_DURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.depth.availableDynamicDepthStallDurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key DEPTH_AVAILABLE_DYNAMIC_DEPTH_STALL_DURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.depth.availableDynamicDepthStallDurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key DEPTH_AVAILABLE_DYNAMIC_DEPTH_STREAM_CONFIGURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.depth.availableDynamicDepthStreamConfigurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key DEPTH_AVAILABLE_DYNAMIC_DEPTH_STREAM_CONFIGURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.depth.availableDynamicDepthStreamConfigurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key DEPTH_AVAILABLE_RECOMMENDED_DEPTH_STREAM_CONFIGURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.depth.availableRecommendedDepthStreamConfigurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key DEPTH_DEPTH_IS_EXCLUSIVE = new android.hardware.camera2.CameraCharacteristics.Key("android.depth.depthIsExclusive", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key DISTORTION_CORRECTION_AVAILABLE_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.distortion.correctionAvailableModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key EDGE_AVAILABLE_EDGE_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.edge.availableEdgeModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key FLASH_INFO_AVAILABLE = new android.hardware.camera2.CameraCharacteristics.Key("android.flash.info.available", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key FLASH_INFO_STRENGTH_DEFAULT_LEVEL = new android.hardware.camera2.CameraCharacteristics.Key("android.flash.info.strengthDefaultLevel", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key FLASH_INFO_STRENGTH_MAXIMUM_LEVEL = new android.hardware.camera2.CameraCharacteristics.Key("android.flash.info.strengthMaximumLevel", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key FLASH_SINGLE_STRENGTH_DEFAULT_LEVEL = new android.hardware.camera2.CameraCharacteristics.Key("android.flash.singleStrengthDefaultLevel", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key FLASH_SINGLE_STRENGTH_MAX_LEVEL = new android.hardware.camera2.CameraCharacteristics.Key("android.flash.singleStrengthMaxLevel", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key FLASH_TORCH_STRENGTH_DEFAULT_LEVEL = new android.hardware.camera2.CameraCharacteristics.Key("android.flash.torchStrengthDefaultLevel", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key FLASH_TORCH_STRENGTH_MAX_LEVEL = new android.hardware.camera2.CameraCharacteristics.Key("android.flash.torchStrengthMaxLevel", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key HEIC_AVAILABLE_HEIC_MIN_FRAME_DURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.heic.availableHeicMinFrameDurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key HEIC_AVAILABLE_HEIC_MIN_FRAME_DURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.heic.availableHeicMinFrameDurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key HEIC_AVAILABLE_HEIC_STALL_DURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.heic.availableHeicStallDurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key HEIC_AVAILABLE_HEIC_STALL_DURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.heic.availableHeicStallDurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key HEIC_AVAILABLE_HEIC_STREAM_CONFIGURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.heic.availableHeicStreamConfigurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key HEIC_AVAILABLE_HEIC_STREAM_CONFIGURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.heic.availableHeicStreamConfigurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key HEIC_AVAILABLE_HEIC_ULTRA_HDR_MIN_FRAME_DURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.heic.availableHeicUltraHdrMinFrameDurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key HEIC_AVAILABLE_HEIC_ULTRA_HDR_MIN_FRAME_DURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.heic.availableHeicUltraHdrMinFrameDurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key HEIC_AVAILABLE_HEIC_ULTRA_HDR_STALL_DURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.heic.availableHeicUltraHdrStallDurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key HEIC_AVAILABLE_HEIC_ULTRA_HDR_STALL_DURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.heic.availableHeicUltraHdrStallDurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key HEIC_AVAILABLE_HEIC_ULTRA_HDR_STREAM_CONFIGURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.heic.availableHeicUltraHdrStreamConfigurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key HEIC_AVAILABLE_HEIC_ULTRA_HDR_STREAM_CONFIGURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.heic.availableHeicUltraHdrStreamConfigurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key HOT_PIXEL_AVAILABLE_HOT_PIXEL_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.hot.pixelAvailableHotPixelModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key INFO_DEVICE_ID = new android.hardware.camera2.CameraCharacteristics.Key("android.info.deviceId", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key INFO_DEVICE_STATE_ORIENTATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.info.deviceStateOrientations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key INFO_DEVICE_STATE_SENSOR_ORIENTATION_MAP = new android.hardware.camera2.CameraCharacteristics.Key("android.info.deviceStateSensorOrientationMap", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key INFO_SESSION_CONFIGURATION_QUERY_VERSION = new android.hardware.camera2.CameraCharacteristics.Key("android.info.sessionConfigurationQueryVersion", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key INFO_SUPPORTED_HARDWARE_LEVEL = new android.hardware.camera2.CameraCharacteristics.Key("android.info.supportedHardwareLevel", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key INFO_VERSION = new android.hardware.camera2.CameraCharacteristics.Key("android.info.version", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key JPEGR_AVAILABLE_JPEG_R_MIN_FRAME_DURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.jpegr.availableJpegRMinFrameDurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key JPEGR_AVAILABLE_JPEG_R_MIN_FRAME_DURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.jpegr.availableJpegRMinFrameDurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key JPEGR_AVAILABLE_JPEG_R_STALL_DURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.jpegr.availableJpegRStallDurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key JPEGR_AVAILABLE_JPEG_R_STALL_DURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.jpegr.availableJpegRStallDurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key JPEGR_AVAILABLE_JPEG_R_STREAM_CONFIGURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.jpegr.availableJpegRStreamConfigurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key JPEGR_AVAILABLE_JPEG_R_STREAM_CONFIGURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.jpegr.availableJpegRStreamConfigurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key JPEG_AVAILABLE_THUMBNAIL_SIZES = new android.hardware.camera2.CameraCharacteristics.Key("android.jpeg.availableThumbnailSizes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LED_AVAILABLE_LEDS = new android.hardware.camera2.CameraCharacteristics.Key("android.led.availableLeds", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_DISTORTION = new android.hardware.camera2.CameraCharacteristics.Key("android.lens.distortion", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_DISTORTION_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.lens.distortionMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_FACING = new android.hardware.camera2.CameraCharacteristics.Key("android.lens.facing", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INFO_AVAILABLE_APERTURES = new android.hardware.camera2.CameraCharacteristics.Key("android.lens.info.availableApertures", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INFO_AVAILABLE_FILTER_DENSITIES = new android.hardware.camera2.CameraCharacteristics.Key("android.lens.info.availableFilterDensities", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INFO_AVAILABLE_FOCAL_LENGTHS = new android.hardware.camera2.CameraCharacteristics.Key("android.lens.info.availableFocalLengths", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INFO_AVAILABLE_OPTICAL_STABILIZATION = new android.hardware.camera2.CameraCharacteristics.Key("android.lens.info.availableOpticalStabilization", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INFO_FOCUS_DISTANCE_CALIBRATION = new android.hardware.camera2.CameraCharacteristics.Key("android.lens.info.focusDistanceCalibration", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INFO_HYPERFOCAL_DISTANCE = new android.hardware.camera2.CameraCharacteristics.Key("android.lens.info.hyperfocalDistance", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INFO_MINIMUM_FOCUS_DISTANCE = new android.hardware.camera2.CameraCharacteristics.Key("android.lens.info.minimumFocusDistance", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INFO_SHADING_MAP_SIZE = new android.hardware.camera2.CameraCharacteristics.Key("android.lens.info.shadingMapSize", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INTRINSIC_CALIBRATION = new android.hardware.camera2.CameraCharacteristics.Key("android.lens.intrinsicCalibration", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INTRINSIC_CALIBRATION_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.lens.intrinsicCalibrationMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_POSE_REFERENCE = new android.hardware.camera2.CameraCharacteristics.Key("android.lens.poseReference", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_POSE_ROTATION = new android.hardware.camera2.CameraCharacteristics.Key("android.lens.poseRotation", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_POSE_TRANSLATION = new android.hardware.camera2.CameraCharacteristics.Key("android.lens.poseTranslation", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_RADIAL_DISTORTION = new android.hardware.camera2.CameraCharacteristics.Key("android.lens.radialDistortion", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LOGICAL_MULTI_CAMERA_PHYSICAL_IDS = new android.hardware.camera2.CameraCharacteristics.Key("android.logical.multiCameraPhysicalIds", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key LOGICAL_MULTI_CAMERA_SENSOR_SYNC_TYPE = new android.hardware.camera2.CameraCharacteristics.Key("android.logical.multiCameraSensorSyncType", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key NOISE_REDUCTION_AVAILABLE_NOISE_REDUCTION_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.noise.reductionAvailableNoiseReductionModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key QUIRKS_USE_PARTIAL_RESULT = new android.hardware.camera2.CameraCharacteristics.Key("android.quirks.usePartialResult", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REPROCESS_MAX_CAPTURE_STALL = new android.hardware.camera2.CameraCharacteristics.Key("android.reprocess.maxCaptureStall", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_AVAILABLE_CAPABILITIES = new android.hardware.camera2.CameraCharacteristics.Key("android.request.availableCapabilities", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_AVAILABLE_CHARACTERISTICS_KEYS = new android.hardware.camera2.CameraCharacteristics.Key("android.request.availableCharacteristicsKeys", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_AVAILABLE_COLOR_SPACE_PROFILES = new android.hardware.camera2.CameraCharacteristics.Key("android.request.availableColorSpaceProfiles", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_AVAILABLE_COLOR_SPACE_PROFILES_MAP = new android.hardware.camera2.CameraCharacteristics.Key("android.request.availableColorSpaceProfilesMap", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_AVAILABLE_DYNAMIC_RANGE_PROFILES = new android.hardware.camera2.CameraCharacteristics.Key("android.request.availableDynamicRangeProfiles", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_AVAILABLE_DYNAMIC_RANGE_PROFILES_MAP = new android.hardware.camera2.CameraCharacteristics.Key("android.request.availableDynamicRangeProfilesMap", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_AVAILABLE_PHYSICAL_CAMERA_REQUEST_KEYS = new android.hardware.camera2.CameraCharacteristics.Key("android.request.availablePhysicalCameraRequestKeys", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_AVAILABLE_REQUEST_KEYS = new android.hardware.camera2.CameraCharacteristics.Key("android.request.availableRequestKeys", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_AVAILABLE_RESULT_KEYS = new android.hardware.camera2.CameraCharacteristics.Key("android.request.availableResultKeys", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_AVAILABLE_SESSION_KEYS = new android.hardware.camera2.CameraCharacteristics.Key("android.request.availableSessionKeys", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_CHARACTERISTIC_KEYS_NEEDING_PERMISSION = new android.hardware.camera2.CameraCharacteristics.Key("android.request.characteristicKeysNeedingPermission", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_MAX_NUM_INPUT_STREAMS = new android.hardware.camera2.CameraCharacteristics.Key("android.request.maxNumInputStreams", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_MAX_NUM_OUTPUT_PROC = new android.hardware.camera2.CameraCharacteristics.Key("android.request.maxNumOutputProc", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_MAX_NUM_OUTPUT_PROC_STALLING = new android.hardware.camera2.CameraCharacteristics.Key("android.request.maxNumOutputProcStalling", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_MAX_NUM_OUTPUT_RAW = new android.hardware.camera2.CameraCharacteristics.Key("android.request.maxNumOutputRaw", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_MAX_NUM_OUTPUT_STREAMS = new android.hardware.camera2.CameraCharacteristics.Key("android.request.maxNumOutputStreams", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_PARTIAL_RESULT_COUNT = new android.hardware.camera2.CameraCharacteristics.Key("android.request.partialResultCount", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_PIPELINE_MAX_DEPTH = new android.hardware.camera2.CameraCharacteristics.Key("android.request.pipelineMaxDepth", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_RECOMMENDED_TEN_BIT_DYNAMIC_RANGE_PROFILE = new android.hardware.camera2.CameraCharacteristics.Key("android.request.recommendedTenBitDynamicRangeProfile", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_FORMATS = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableFormats", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_INPUT_OUTPUT_FORMATS_MAP = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableInputOutputFormatsMap", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_INPUT_OUTPUT_FORMATS_MAP_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableInputOutputFormatsMapMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_JPEG_MIN_DURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableJpegMinDurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_JPEG_SIZES = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableJpegSizes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_MAX_DIGITAL_ZOOM = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableMaxDigitalZoom", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_MIN_FRAME_DURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableMinFrameDurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_MIN_FRAME_DURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableMinFrameDurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_PROCESSED_MIN_DURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableProcessedMinDurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_PROCESSED_SIZES = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableProcessedSizes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_RECOMMENDED_INPUT_OUTPUT_FORMATS_MAP = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableRecommendedInputOutputFormatsMap", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_RECOMMENDED_STREAM_CONFIGURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableRecommendedStreamConfigurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_ROTATE_AND_CROP_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableRotateAndCropModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_STALL_DURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableStallDurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_STALL_DURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableStallDurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_STREAM_CONFIGURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableStreamConfigurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_STREAM_CONFIGURATIONS_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableStreamConfigurationsMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_STREAM_USE_CASES = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.availableStreamUseCases", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_CROPPING_TYPE = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.croppingType", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_DEFAULT_SECURE_IMAGE_SIZE = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.defaultSecureImageSize", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_MANDATORY_CONCURRENT_STREAM_COMBINATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.mandatoryConcurrentStreamCombinations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_MANDATORY_MAXIMUM_RESOLUTION_STREAM_COMBINATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.mandatoryMaximumResolutionStreamCombinations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_MANDATORY_PREVIEW_STABILIZATION_OUTPUT_STREAM_COMBINATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.mandatoryPreviewStabilizationOutputStreamCombinations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_MANDATORY_STREAM_COMBINATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.mandatoryStreamCombinations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_MANDATORY_TEN_BIT_OUTPUT_STREAM_COMBINATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.mandatoryTenBitOutputStreamCombinations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_MANDATORY_USE_CASE_STREAM_COMBINATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.mandatoryUseCaseStreamCombinations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_MULTI_RESOLUTION_STREAM_CONFIGURATION_MAP = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.multiResolutionStreamConfigurationMap", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_MULTI_RESOLUTION_STREAM_SUPPORTED = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.multiResolutionStreamSupported", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_PHYSICAL_CAMERA_MULTI_RESOLUTION_STREAM_CONFIGURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.physicalCameraMultiResolutionStreamConfigurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_STREAM_CONFIGURATION_MAP = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.streamConfigurationMap", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_STREAM_CONFIGURATION_MAP_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.scaler.streamConfigurationMapMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_AVAILABLE_TEST_PATTERN_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.availableTestPatternModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_BLACK_LEVEL_PATTERN = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.blackLevelPattern", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_CALIBRATION_TRANSFORM1 = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.calibrationTransform1", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_CALIBRATION_TRANSFORM2 = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.calibrationTransform2", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_COLOR_TRANSFORM1 = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.colorTransform1", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_COLOR_TRANSFORM2 = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.colorTransform2", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_FORWARD_MATRIX1 = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.forwardMatrix1", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_FORWARD_MATRIX2 = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.forwardMatrix2", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_ACTIVE_ARRAY_SIZE = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.info.activeArraySize", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_ACTIVE_ARRAY_SIZE_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.info.activeArraySizeMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_BINNING_FACTOR = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.info.binningFactor", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_COLOR_FILTER_ARRANGEMENT = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.info.colorFilterArrangement", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_EXPOSURE_TIME_RANGE = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.info.exposureTimeRange", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_LENS_SHADING_APPLIED = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.info.lensShadingApplied", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_MAX_FRAME_DURATION = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.info.maxFrameDuration", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_PHYSICAL_SIZE = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.info.physicalSize", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_PIXEL_ARRAY_SIZE = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.info.pixelArraySize", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_PIXEL_ARRAY_SIZE_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.info.pixelArraySizeMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_PRE_CORRECTION_ACTIVE_ARRAY_SIZE = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.info.preCorrectionActiveArraySize", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_PRE_CORRECTION_ACTIVE_ARRAY_SIZE_MAXIMUM_RESOLUTION = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.info.preCorrectionActiveArraySizeMaximumResolution", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_SENSITIVITY_RANGE = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.info.sensitivityRange", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_TIMESTAMP_SOURCE = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.info.timestampSource", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_WHITE_LEVEL = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.info.whiteLevel", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_MAX_ANALOG_SENSITIVITY = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.maxAnalogSensitivity", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_OPTICAL_BLACK_REGIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.opticalBlackRegions", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_ORIENTATION = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.orientation", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_READOUT_TIMESTAMP = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.readoutTimestamp", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_REFERENCE_ILLUMINANT1 = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.referenceIlluminant1", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_REFERENCE_ILLUMINANT2 = new android.hardware.camera2.CameraCharacteristics.Key("android.sensor.referenceIlluminant2", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SHADING_AVAILABLE_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.shading.availableModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SHARED_SESSION_COLOR_SPACE = new android.hardware.camera2.CameraCharacteristics.Key("android.shared.sessionColorSpace", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SHARED_SESSION_CONFIGURATION = new android.hardware.camera2.CameraCharacteristics.Key("android.shared.sessionConfiguration", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SHARED_SESSION_OUTPUT_CONFIGURATIONS = new android.hardware.camera2.CameraCharacteristics.Key("android.shared.sessionOutputConfigurations", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key STATISTICS_INFO_AVAILABLE_FACE_DETECT_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.statistics.info.availableFaceDetectModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key STATISTICS_INFO_AVAILABLE_HOT_PIXEL_MAP_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.statistics.info.availableHotPixelMapModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key STATISTICS_INFO_AVAILABLE_LENS_SHADING_MAP_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.statistics.info.availableLensShadingMapModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key STATISTICS_INFO_AVAILABLE_OIS_DATA_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.statistics.info.availableOisDataModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key STATISTICS_INFO_MAX_FACE_COUNT = new android.hardware.camera2.CameraCharacteristics.Key("android.statistics.info.maxFaceCount", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key SYNC_MAX_LATENCY = new android.hardware.camera2.CameraCharacteristics.Key("android.sync.maxLatency", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key TONEMAP_AVAILABLE_TONE_MAP_MODES = new android.hardware.camera2.CameraCharacteristics.Key("android.tonemap.availableToneMapModes", java.lang.Object.class);
    public static final android.hardware.camera2.CameraCharacteristics.Key TONEMAP_MAX_CURVE_POINTS = new android.hardware.camera2.CameraCharacteristics.Key("android.tonemap.maxCurvePoints", java.lang.Object.class);
    public CameraCharacteristics(android.hardware.camera2.impl.CameraMetadataNative p0) { super(); }
    public java.lang.Object get(android.hardware.camera2.CameraCharacteristics.Key p0) { return p0 == null ? null : meglerRead(p0.getName()); }
    public java.util.List getAvailableCaptureRequestKeys() { return java.util.Collections.unmodifiableList(mMeglerRequestKeys); }
    public java.util.List getAvailableCaptureResultKeys() { return java.util.Collections.unmodifiableList(mMeglerResultKeys); }
    public java.util.List getAvailablePhysicalCameraRequestKeys() { return (meglerProps.get("AvailablePhysicalCameraRequestKeys") != null ? (java.util.List) meglerProps.get("AvailablePhysicalCameraRequestKeys") : new java.util.ArrayList()); }
    public java.util.List getAvailableSessionCharacteristicsKeys() { return (meglerProps.get("AvailableSessionCharacteristicsKeys") != null ? (java.util.List) meglerProps.get("AvailableSessionCharacteristicsKeys") : new java.util.ArrayList()); }
    public java.util.List getAvailableSessionKeys() { return java.util.Collections.emptyList(); }
    public java.lang.Class getKeyClass() { return Key.class; }
    public synchronized java.util.List getKeys() { return java.util.Collections.unmodifiableList(new java.util.ArrayList<>(mMeglerKeys.values())); }
    public java.util.List getKeysNeedingPermission() { return (meglerProps.get("KeysNeedingPermission") != null ? (java.util.List) meglerProps.get("KeysNeedingPermission") : new java.util.ArrayList()); }
    public android.hardware.camera2.impl.CameraMetadataNative getNativeCopy() { return (android.hardware.camera2.impl.CameraMetadataNative) meglerProps.get("NativeCopy"); }
    public java.util.Set getPhysicalCameraIds() { return (meglerProps.get("PhysicalCameraIds") != null ? (java.util.Set) meglerProps.get("PhysicalCameraIds") : new java.util.HashSet()); }
    protected java.lang.Object getProtected(android.hardware.camera2.CameraCharacteristics.Key p0) { return get(p0); }
    public java.lang.Object getProtected(java.lang.Object p0) { return p0 instanceof Key ? get((Key) p0) : null; }
    public android.hardware.camera2.params.RecommendedStreamConfigurationMap getRecommendedStreamConfigurationMap(int p0) { return null; }
    CameraCharacteristics() { this((android.hardware.camera2.impl.CameraMetadataNative) null); }
    public static final class Builder {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public Builder() {}
        public Builder(android.hardware.camera2.CameraCharacteristics p0) {}
        public android.hardware.camera2.CameraCharacteristics build() { android.hardware.camera2.CameraCharacteristics x = new android.hardware.camera2.CameraCharacteristics(); x.meglerProps.putAll(meglerProps); return x; }
        public android.hardware.camera2.CameraCharacteristics.Builder set(android.hardware.camera2.CameraCharacteristics.Key p0, java.lang.Object p1) { return this; }
        public android.hardware.camera2.CameraCharacteristics.Builder setAvailableCaptureRequestKeys(java.util.List p0) { meglerProps.put("AvailableCaptureRequestKeys", p0); return this; }
        public android.hardware.camera2.CameraCharacteristics.Builder setAvailableCaptureResultKeys(java.util.List p0) { meglerProps.put("AvailableCaptureResultKeys", p0); return this; }
        public android.hardware.camera2.CameraCharacteristics.Builder setAvailableCharacteristicsKeys(java.util.List p0) { meglerProps.put("AvailableCharacteristicsKeys", p0); return this; }
        public android.hardware.camera2.CameraCharacteristics.Builder setAvailableSessionKeys(java.util.List p0) { meglerProps.put("AvailableSessionKeys", p0); return this; }
    }
    /** A key: its name is what it is (two keys of one name are the same key); its type is said for the reader. */
    public static final class Key<T> {
        private final java.lang.String mName;
        private final java.lang.Class<T> mType;
        public Key(java.lang.String name, android.hardware.camera2.utils.TypeReference type) { mName = name; mType = (java.lang.Class) java.lang.Object.class; }
        public Key(java.lang.String name, java.lang.Class<T> type) { mName = name; mType = type; }
        public Key(java.lang.String name, java.lang.Class<T> type, long vendorId) { mName = name; mType = type; }
        public Key(java.lang.String name, java.lang.String fallbackName, java.lang.Class<T> type) { mName = name; mType = type; }
        public java.lang.String getName() { return mName; }
        public android.hardware.camera2.impl.CameraMetadataNative.Key getNativeKey() { return null; }
        public long getVendorId() { return 0L; }
        @Override public boolean equals(java.lang.Object o) { return o instanceof Key && ((Key) o).mName.equals(mName); }
        @Override public int hashCode() { return mName.hashCode(); }
        @Override public java.lang.String toString() { return "CameraCharacteristics.Key(" + mName + ")"; }
    }
}
