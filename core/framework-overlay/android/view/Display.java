// Overlay of core/framework/src/android/view/Display.java (tools/build-framework.sh). It differs in getRotation and
// getOrientation: which way up the screen is drawn now, Surface.ROTATION_0 to _270, as the shell says it with the surface's
// size (megler_set_surface; megler.Native.displayRotation), where the original said 0 always. A camera preview, a video
// player or a game that turns its picture by the display's rotation turned it wrong once the phone was turned. Its sizes
// were the surface's now already (megler.Native.screenWidth and screenHeight). And in getType: TYPE_INTERNAL, the phone's own
// screen, where the original said TYPE_UNKNOWN (YouTube counts the internal screens to tell a phone from a tablet). Everything
// else is the original's, unchanged.
package android.view;

import android.util.DisplayMetrics;

public class Display {
    private static boolean sTypeReported;
    public static final int DEFAULT_DISPLAY = 0, INVALID_DISPLAY = -1, STATE_UNKNOWN = 0, STATE_OFF = 1, STATE_ON = 2, FLAG_SECURE = 2, FLAG_ROUND = 16;
    public void getMetrics(DisplayMetrics m) { m.setToDefaults(); }
    public void getRealMetrics(DisplayMetrics m) { m.setToDefaults(); }
    public void getSize(android.graphics.Point p) { p.x = megler.Native.screenWidth(); p.y = megler.Native.screenHeight(); }
    public void getRealSize(android.graphics.Point p) { getSize(p); }
    public void getRectSize(android.graphics.Rect r) { r.set(0, 0, megler.Native.screenWidth(), megler.Native.screenHeight()); }
    public void getCurrentSizeRange(android.graphics.Point small, android.graphics.Point large) { int w = megler.Native.screenWidth(), h = megler.Native.screenHeight(); small.set(Math.min(w, h), Math.min(w, h)); large.set(Math.max(w, h), Math.max(w, h)); }
    public int getWidth() { return megler.Native.screenWidth(); }
    public int getHeight() { return megler.Native.screenHeight(); }
    public int getRotation() { return megler.Native.displayRotation(); }
    @Deprecated public int getOrientation() { return getRotation(); }
    public float getRefreshRate() { return 60f; }
    public float[] getSupportedRefreshRates() { return new float[] { 60f }; }
    public int getDisplayId() { return 0; }
    public String getName() { return "Built-in Screen"; }
    public int getState() { return STATE_ON; }
    public int getFlags() { return 0; }
    public boolean isValid() { return true; }
    public boolean isHdr() { return false; }
    public boolean isWideColorGamut() { return false; }
    public int getPixelFormat() { return android.graphics.PixelFormat.RGBA_8888; }
    public long getAppVsyncOffsetNanos() { return 0; }
    public long getPresentationDeadlineNanos() { return 16_666_667L; }
    public DisplayCutout getCutout() { return megler.ViewRoot.cutout(); }
    // HdrCapabilities and Mode are values, as Android's: what they say is taken when they are made, two of the same are
    // equal, and their arrays are empty where there is nothing to list, never null. Moonlight V+ turned
    // Mode.getSupportedHdrTypes() into a list as it chose a display mode for its stream and ended on the null (issue #55).
    // The screen has no HDR type; its one mode is the surface's size at 60 frames a second.
    public HdrCapabilities getHdrCapabilities() { return new HdrCapabilities(); }
    public static final class HdrCapabilities {
        public static final int HDR_TYPE_INVALID = -1, HDR_TYPE_DOLBY_VISION = 1, HDR_TYPE_HDR10 = 2, HDR_TYPE_HLG = 3, HDR_TYPE_HDR10_PLUS = 4;
        public static final float INVALID_LUMINANCE = -1.0f;
        public static int[] HDR_TYPES = { HDR_TYPE_DOLBY_VISION, HDR_TYPE_HDR10, HDR_TYPE_HLG, HDR_TYPE_HDR10_PLUS };
        private int[] mSupportedHdrTypes = new int[0];
        private float mMaxLuminance = INVALID_LUMINANCE, mMaxAverageLuminance = INVALID_LUMINANCE, mMinLuminance = INVALID_LUMINANCE;
        public HdrCapabilities() {}
        public HdrCapabilities(int[] supportedHdrTypes, float maxLuminance, float maxAverageLuminance, float minLuminance) {
            mSupportedHdrTypes = supportedHdrTypes == null ? new int[0] : supportedHdrTypes.clone();
            mMaxLuminance = maxLuminance; mMaxAverageLuminance = maxAverageLuminance; mMinLuminance = minLuminance;
        }
        public int[] getSupportedHdrTypes() { return mSupportedHdrTypes.clone(); }
        public float getDesiredMaxLuminance() { return mMaxLuminance; }
        public float getDesiredMaxAverageLuminance() { return mMaxAverageLuminance; }
        public float getDesiredMinLuminance() { return mMinLuminance; }
        public static String hdrTypeToString(int type) {
            switch (type) {
                case HDR_TYPE_DOLBY_VISION: return "DOLBY_VISION";
                case HDR_TYPE_HDR10: return "HDR10";
                case HDR_TYPE_HLG: return "HLG";
                case HDR_TYPE_HDR10_PLUS: return "HDR10_PLUS";
                case HDR_TYPE_INVALID: return "INVALID";
                default: return "UNKNOWN";
            }
        }
        @Override public boolean equals(Object o) {
            if (this == o) return true;
            if (!(o instanceof HdrCapabilities)) return false;
            HdrCapabilities h = (HdrCapabilities) o;
            return java.util.Arrays.equals(mSupportedHdrTypes, h.mSupportedHdrTypes) && mMaxLuminance == h.mMaxLuminance
                && mMaxAverageLuminance == h.mMaxAverageLuminance && mMinLuminance == h.mMinLuminance;
        }
        @Override public int hashCode() { return java.util.Arrays.hashCode(mSupportedHdrTypes) * 31 + Float.floatToIntBits(mMaxLuminance); }
        @Override public String toString() {
            return "HdrCapabilities{mSupportedHdrTypes=" + java.util.Arrays.toString(mSupportedHdrTypes) + ", mMaxLuminance=" + mMaxLuminance
                + ", mMaxAverageLuminance=" + mMaxAverageLuminance + ", mMinLuminance=" + mMinLuminance + "}";
        }
        // ---- generated by tools/compat/fillmembers.py (HdrCapabilities): the platform's members this class does not write (signatures only)
        public static final android.os.Parcelable.Creator CREATOR = megler.Parcels.kept(android.view.Display.HdrCapabilities.class);
        public int describeContents() { return 0; }
        public void readFromParcel(android.os.Parcel p0) {}
        public void writeToParcel(android.os.Parcel p0, int p1) { megler.Parcels.write(p0, this); }
        // ---- end of generated members (HdrCapabilities)
    }
    public Mode getMode() { return new Mode(1, megler.Native.screenWidth(), megler.Native.screenHeight(), 60f); }
    public Mode[] getSupportedModes() { return new Mode[] { getMode() }; }
    public static final class Mode {
        public static final int INVALID_MODE_ID = -1;
        public static final int FLAG_ARR_RENDER_RATE = 1, FLAG_SIZE_OVERRIDE = 2, FLAG_ANISOTROPY_CORRECTION = 4;
        public static android.view.Display.Mode[] EMPTY_ARRAY = new Mode[0];
        private final int mModeId, mParentModeId, mFlags, mWidth, mHeight;
        private final float mRefreshRate, mVsyncRate;
        private final float[] mAlternativeRefreshRates;
        private final int[] mSupportedHdrTypes;
        public Mode() { this(INVALID_MODE_ID, INVALID_DISPLAY_WIDTH, INVALID_DISPLAY_HEIGHT, INVALID_DISPLAY_REFRESH_RATE); }
        public Mode(int width, int height, float refreshRate) { this(INVALID_MODE_ID, width, height, refreshRate); }
        public Mode(int modeId, int width, int height, float refreshRate) { this(modeId, width, height, refreshRate, refreshRate, new float[0], new int[0]); }
        public Mode(int modeId, int width, int height, float refreshRate, float[] alternativeRefreshRates, int[] supportedHdrTypes) {
            this(modeId, width, height, refreshRate, refreshRate, alternativeRefreshRates, supportedHdrTypes);
        }
        public Mode(int modeId, int width, int height, float refreshRate, float vsyncRate, float[] alternativeRefreshRates, int[] supportedHdrTypes) {
            this(modeId, modeId, 0, width, height, refreshRate, vsyncRate, alternativeRefreshRates, supportedHdrTypes);
        }
        public Mode(int modeId, int parentModeId, int flags, int width, int height, float refreshRate, float vsyncRate,
                float[] alternativeRefreshRates, int[] supportedHdrTypes) {
            mModeId = modeId; mParentModeId = parentModeId; mFlags = flags; mWidth = width; mHeight = height;
            mRefreshRate = refreshRate; mVsyncRate = vsyncRate;
            mAlternativeRefreshRates = alternativeRefreshRates == null ? new float[0] : alternativeRefreshRates.clone();
            mSupportedHdrTypes = supportedHdrTypes == null ? new int[0] : supportedHdrTypes.clone();
        }
        public int getModeId() { return mModeId; }
        public int getParentModeId() { return mParentModeId; }
        public int getFlags() { return mFlags; }
        public int getPhysicalWidth() { return mWidth; }
        public int getPhysicalHeight() { return mHeight; }
        public float getRefreshRate() { return mRefreshRate; }
        public float getVsyncRate() { return mVsyncRate; }
        public float[] getAlternativeRefreshRates() { return mAlternativeRefreshRates.clone(); }
        public int[] getSupportedHdrTypes() { return mSupportedHdrTypes.clone(); }
        public boolean isSynthetic() { return false; }
        public boolean isRefreshRateSet() { return mRefreshRate != INVALID_DISPLAY_REFRESH_RATE; }
        public boolean isResolutionSet() { return mWidth != INVALID_DISPLAY_WIDTH && mHeight != INVALID_DISPLAY_HEIGHT; }
        public boolean matches(int width, int height, float refreshRate) {
            return mWidth == width && mHeight == height && Float.floatToIntBits(mRefreshRate) == Float.floatToIntBits(refreshRate);
        }
        public boolean matchesIfValid(int width, int height, float refreshRate) {
            if (!isWidthValid(width) && !isHeightValid(height) && !isRefreshRateValid(refreshRate)) return false;
            return (!isWidthValid(width) || mWidth == width) && (!isHeightValid(height) || mHeight == height)
                && (!isRefreshRateValid(refreshRate) || Float.floatToIntBits(mRefreshRate) == Float.floatToIntBits(refreshRate));
        }
        public boolean equalsExceptRefreshRate(android.view.Display.Mode other) { return other != null && mWidth == other.mWidth && mHeight == other.mHeight; }
        @Override public boolean equals(Object o) {
            if (this == o) return true;
            if (!(o instanceof Mode)) return false;
            Mode m = (Mode) o;
            return mModeId == m.mModeId && matches(m.mWidth, m.mHeight, m.mRefreshRate)
                && Float.floatToIntBits(mVsyncRate) == Float.floatToIntBits(m.mVsyncRate)
                && java.util.Arrays.equals(mAlternativeRefreshRates, m.mAlternativeRefreshRates)
                && java.util.Arrays.equals(mSupportedHdrTypes, m.mSupportedHdrTypes);
        }
        @Override public int hashCode() {
            int h = 1;
            h = h * 17 + mModeId; h = h * 17 + mWidth; h = h * 17 + mHeight;
            h = h * 17 + Float.floatToIntBits(mRefreshRate); h = h * 17 + Float.floatToIntBits(mVsyncRate);
            h = h * 17 + java.util.Arrays.hashCode(mAlternativeRefreshRates); h = h * 17 + java.util.Arrays.hashCode(mSupportedHdrTypes);
            return h;
        }
        @Override public String toString() {
            return "{id=" + mModeId + ", width=" + mWidth + ", height=" + mHeight + ", fps=" + mRefreshRate + ", vsync=" + mVsyncRate
                + ", synthetic=false, alternativeRefreshRates=" + java.util.Arrays.toString(mAlternativeRefreshRates)
                + ", supportedHdrTypes=" + java.util.Arrays.toString(mSupportedHdrTypes) + "}";
        }
        // ---- generated by tools/compat/fillmembers.py (Mode): the platform's members this class does not write (signatures only)
        public static final android.os.Parcelable.Creator CREATOR = megler.Parcels.kept(android.view.Display.Mode.class);
        public int describeContents() { return 0; }
        public void writeToParcel(android.os.Parcel p0, int p1) { megler.Parcels.write(p0, this); }
        // ---- end of generated members (Mode)
    }
    // What Android answers for a screen without HDR, wide colour or other modes: its own mode, empty lists and a ratio of 1,
    // where the generated signatures said null or 0.
    public Mode getDefaultMode() { return getMode(); }
    public Mode[] getSystemSupportedModes() { return getSupportedModes(); }
    public int[] getReportedHdrTypes() { return new int[0]; }
    public int[] getSupportedColorModes() { return new int[] { COLOR_MODE_DEFAULT }; }
    public float[] getSupportedRefreshRatesLegacy() { return getSupportedRefreshRates(); }
    public android.graphics.ColorSpace[] getSupportedWideColorGamut() { return new android.graphics.ColorSpace[0]; }
    public float getHdrSdrRatio() { return 1f; }
    public float getHighestHdrSdrRatio() { return 1f; }
    public int getCommittedState() { return getState(); }
    public android.hardware.OverlayProperties getOverlaySupport() { return android.hardware.OverlayProperties.getDefault(); }
    public android.view.DisplayShape getShape() { return android.view.DisplayShape.createDefaultDisplayShape(getWidth(), getHeight(), false); }
    public static boolean isWidthValid(int width) { return width > 0; }
    public static boolean isHeightValid(int height) { return height > 0; }
    public static boolean isRefreshRateValid(float refreshRate) { return refreshRate > 0.0f; }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    public static final int COLOR_MODE_ADOBE_RGB = 8;
    public static final int COLOR_MODE_BT601_525 = 3;
    public static final int COLOR_MODE_BT601_525_UNADJUSTED = 4;
    public static final int COLOR_MODE_BT601_625 = 1;
    public static final int COLOR_MODE_BT601_625_UNADJUSTED = 2;
    public static final int COLOR_MODE_BT709 = 5;
    public static final int COLOR_MODE_DCI_P3 = 6;
    public static final int COLOR_MODE_DEFAULT = 0;
    public static final int COLOR_MODE_DISPLAY_P3 = 9;
    public static final int COLOR_MODE_INVALID = -1;
    public static final int COLOR_MODE_SRGB = 7;
    public static final int DEFAULT_DISPLAY_GROUP = 0;
    public static final int DISPLAY_MODE_ID_FOR_FRAME_RATE_OVERRIDE = 255;
    public static final int FLAG_ALLOWS_CONTENT_MODE_SWITCH = 32768;
    public static final int FLAG_ALWAYS_UNLOCKED = 512;
    public static final int FLAG_CAN_SHOW_WITH_INSECURE_KEYGUARD = 32;
    public static final int FLAG_OWN_DISPLAY_GROUP = 256;
    public static final int FLAG_OWN_FOCUS = 2048;
    public static final int FLAG_PRESENTATION = 8;
    public static final int FLAG_PRIVATE = 4;
    public static final int FLAG_REAR = 8192;
    public static final int FLAG_ROTATES_WITH_CONTENT = 16384;
    public static final int FLAG_SCALING_DISABLED = 1073741824;
    public static final int FLAG_SHOULD_SHOW_SYSTEM_DECORATIONS = 64;
    public static final int FLAG_STEAL_TOP_FOCUS_DISABLED = 4096;
    public static final int FLAG_SUPPORTS_PROTECTED_BUFFERS = 1;
    public static final int FLAG_TOUCH_FEEDBACK_DISABLED = 1024;
    public static final int FLAG_TRUSTED = 128;
    public static final int FRAME_RATE_CATEGORY_HIGH = 1;
    public static final int FRAME_RATE_CATEGORY_NORMAL = 0;
    public static final int INVALID_DISPLAY_GROUP = -1;
    public static final int INVALID_DISPLAY_HEIGHT = -1;
    public static final float INVALID_DISPLAY_REFRESH_RATE = 0.0f;
    public static final int INVALID_DISPLAY_WIDTH = -1;
    public static final int REMOVE_MODE_DESTROY_CONTENT = 1;
    public static final int REMOVE_MODE_MOVE_CONTENT_TO_PRIMARY = 0;
    public static final int STATE_DOZE = 3;
    public static final int STATE_DOZE_SUSPEND = 4;
    public static final int STATE_ON_SUSPEND = 6;
    public static final int STATE_REASON_DEFAULT_POLICY = 1;
    public static final int STATE_REASON_DRAW_WAKE_LOCK = 2;
    public static final int STATE_REASON_DREAM_MANAGER = 5;
    public static final int STATE_REASON_KEY = 6;
    public static final int STATE_REASON_MOTION = 7;
    public static final int STATE_REASON_OFFLOAD = 3;
    public static final int STATE_REASON_TILT = 4;
    public static final int STATE_REASON_UNKNOWN = 0;
    public static final int STATE_VR = 5;
    public static final int TYPE_EXTERNAL = 2;
    public static final int TYPE_INTERNAL = 1;
    public static final int TYPE_MAX = 5;
    public static final int TYPE_OVERLAY = 4;
    public static final int TYPE_UNKNOWN = 0;
    public static final int TYPE_VIRTUAL = 5;
    public static final int TYPE_WIFI = 3;
    public static boolean hasAccess(int p0, int p1, int p2, int p3) { return false; }
    public static boolean isActiveState(int p0) { return false; }
    public static boolean isDozeState(int p0) { return false; }
    public static boolean isOffState(int p0) { return false; }
    public static boolean isOnState(int p0) { return false; }
    public static boolean isSuspendedState(int p0) { return false; }
    public static java.lang.String stateReasonToString(int p0) { return null; }
    public static java.lang.String stateToString(int p0) { return null; }
    public static java.lang.String typeToString(int p0) { return null; }
    public boolean canHostTasks() { return false; }
    public boolean canStealTopFocus() { return false; }
    public void clearUserPreferredDisplayMode() {}
    public float getBrightnessDefault() { return 0f; }
    public int getColorMode() { return 0; }
    public android.hardware.display.DeviceProductInfo getDeviceProductInfo() { return null; }
    public int getInstallOrientation() { return 0; }
    public int getLayerStack() { return 0; }
    public int getMaximumSizeDimension() { return 0; }
    public float getMinSizeDimensionDp() { return 0f; }
    public java.lang.String getOwnerPackageName() { return null; }
    public int getOwnerUid() { return 0; }
    public android.graphics.ColorSpace getPreferredWideGamutColorSpace() { return null; }
    public int getRemoveMode() { return 0; }
    public android.view.RoundedCorner getRoundedCorner(int p0) { return null; }
    public float getSuggestedFrameRate(int p0) { return 0f; }
    public android.view.Display.Mode getSystemPreferredDisplayMode() { return null; }
    public int getType() {
        if (!sTypeReported) {
            sTypeReported = true;
            android.util.Log.i("Megler", "ACL display: main display type is internal");
        }
        return TYPE_INTERNAL;
    }
    public java.lang.String getUniqueId() { return null; }
    public android.view.Display.Mode getUserPreferredDisplayMode() { return (android.view.Display.Mode) megler.Fill.get(meglerFill, "UserPreferredDisplayMode"); }
    public boolean hasAccess(int p0) { return false; }
    public boolean hasArrSupport() { return false; }
    public boolean isHdrSdrRatioAvailable() { return false; }
    public boolean isInternal() { return false; }
    public boolean isMinimalPostProcessingSupported() { return false; }
    public boolean isPublicPresentation() { return false; }
    public boolean isTrusted() { return false; }
    public void registerHdrSdrRatioChangedListener(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public void requestColorMode(int p0) {}
    public void resetUserPreferredDisplayMode() {}
    public void setUserPreferredDisplayMode(android.view.Display.Mode p0) { meglerFill = megler.Fill.put(meglerFill, "UserPreferredDisplayMode", p0); }
    public void setUserPreferredDisplayMode(android.view.Display.Mode p0, boolean p1) {}
    public void unregisterHdrSdrRatioChangedListener(java.util.function.Consumer p0) {}
    // ---- end of generated members
}
