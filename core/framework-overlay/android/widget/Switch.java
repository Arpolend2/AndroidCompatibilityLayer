// Overlay of core/framework/src/android/widget/Switch.java (tools/build-framework.sh).
// It differs in how wide a switch with a thumb and a track drawable is, and where the two are then drawn: onMeasure and the
// first branch of onDraw, which are Android's sums now.
//
// Why. Android's Switch is as wide as two thumbs and the track's padding (Switch.onMeasure: "switchWidth = Math.max(
// mSwitchMinWidth, 2 * mThumbWidth + paddingLeft + paddingRight)", the thumb's width being its drawable's less that
// drawable's own padding), and as high as the taller of the two. The original took the track drawable's intrinsic width.
// Android's track is a nine-patch a few pixels wide that is meant to be stretched (switch_track_material: 13 pixels at 280
// dpi), so a switch measured 13 pixels wide, its parent gave it that, and the thumb, drawn at its own size from the left of
// those 13 pixels, hung out over the edge: in a preference row, whose switch is the last thing in it, off the edge of the
// screen. Apktool M's preference screens showed a sliver of each switch. The platform Switch's own fallback drawing
// also follows AuroraControlStyle.
package android.widget;

import android.content.Context;
import android.content.res.ColorStateList;
import android.content.res.TypedArray;
import android.graphics.*;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;
import android.view.MotionEvent;

/** A switch: its track and thumb drawn, or a styled fallback, dragged or tapped. */
public class Switch extends CompoundButton {
    private Drawable mThumb, mTrack;
    private CharSequence mTextOn, mTextOff;
    private int mSwitchMinWidth, mSwitchWidth, mSwitchHeight;
    private float mPos;
    private boolean mShowText;
    private final Paint mPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private ColorStateList mThumbTint, mTrackTint;
    private static boolean sAuroraFallbackLogged;
    private static boolean sAuroraPlatformLogged;
    private static boolean sAuroraSubclassLogged;
    private static boolean sAuroraGeometryLogged;
    private boolean mAuroraPlatformDrawables;
    public Switch(Context c) { this(c, null); }
    public Switch(Context c, AttributeSet a) { this(c, a, android.R.attr.switchStyle); }
    public Switch(Context c, AttributeSet a, int s) { this(c, a, s, 0); }
    public Switch(Context c, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(c, attrs, defStyleAttr, defStyleRes);
        TypedArray a = c.obtainStyledAttributes(attrs, megler.S.Switch, defStyleAttr, defStyleRes);
        mThumb = a.getDrawable(megler.S.Switch_thumb); mTrack = a.getDrawable(megler.S.Switch_track);
        mAuroraPlatformDrawables = defStyleAttr == android.R.attr.switchStyle && mThumb != null && mTrack != null
                && a.meglerIsPlatformDefault(megler.S.Switch_thumb)
                && a.meglerIsPlatformDefault(megler.S.Switch_track);
        mTextOn = a.getText(megler.S.Switch_textOn); mTextOff = a.getText(megler.S.Switch_textOff);
        mShowText = a.getBoolean(megler.S.Switch_showText, false);
        mSwitchMinWidth = a.getDimensionPixelSize(megler.S.Switch_switchMinWidth, 0);
        mThumbTint = a.getColorStateList(megler.S.Switch_thumbTint); mTrackTint = a.getColorStateList(megler.S.Switch_trackTint);
        a.recycle();
        if (mAuroraPlatformDrawables) {
            TypedArray modes = c.obtainStyledAttributes(attrs,
                    new int[] { android.R.attr.thumbTintMode, android.R.attr.trackTintMode }, defStyleAttr, defStyleRes);
            try { mAuroraPlatformDrawables = !modes.hasValue(0) && !modes.hasValue(1); }
            finally { modes.recycle(); }
        }
        if (mThumb != null) mThumb.setCallback(this);
        if (mTrack != null) mTrack.setCallback(this);
        mPos = isChecked() ? 1 : 0;
    }
    private void stopAuroraPlatformDrawing() {
        if (mAuroraPlatformDrawables) { mAuroraPlatformDrawables = false; invalidate(); }
    }
    public void setThumbDrawable(Drawable d) { stopAuroraPlatformDrawing(); mThumb = d; requestLayout(); } public Drawable getThumbDrawable() { stopAuroraPlatformDrawing(); return mThumb; }
    public void setThumbResource(int r) { setThumbDrawable(getContext().getDrawable(r)); }
    public void setTrackDrawable(Drawable d) { stopAuroraPlatformDrawing(); mTrack = d; requestLayout(); } public Drawable getTrackDrawable() { stopAuroraPlatformDrawing(); return mTrack; }
    public void setTrackResource(int r) { setTrackDrawable(getContext().getDrawable(r)); }
    public void setThumbTintList(ColorStateList t) { stopAuroraPlatformDrawing(); mThumbTint = t; invalidate(); } public void setTrackTintList(ColorStateList t) { stopAuroraPlatformDrawing(); mTrackTint = t; invalidate(); }
    public void setTextOn(CharSequence t) { mTextOn = t; } public void setTextOff(CharSequence t) { mTextOff = t; } public CharSequence getTextOn() { return mTextOn; } public CharSequence getTextOff() { return mTextOff; }
    public void setShowText(boolean s) { mShowText = s; } public boolean getShowText() { return mShowText; }
    public void setSwitchMinWidth(int w) { mSwitchMinWidth = w; requestLayout(); } public int getSwitchMinWidth() { return mSwitchMinWidth; }
    public void setSwitchPadding(int p) {} public int getSwitchPadding() { return 0; } public void setThumbTextPadding(int p) {} public void setSplitTrack(boolean s) {}
    public void setSwitchTextAppearance(Context c, int r) {} public void setSwitchTypeface(Typeface t) {}
    private float dp(float v) { return v * getResources().getDisplayMetrics().density; }
    private static void logAuroraGeometry() {
        if (!sAuroraGeometryLogged) {
            sAuroraGeometryLogged = true;
            android.util.Log.i("AuroraStyle", "ACL aurora-style: switch silica geometry");
        }
    }
    /** The thumb as Android measures it: its drawable's width without that drawable's padding. */
    private int mThumbWidth;
    private final android.graphics.Rect mPad = new android.graphics.Rect();
    @Override protected void onMeasure(int ws, int hs) {
        if (mThumb != null && mTrack != null) {
            /* Android's Switch.onMeasure: two thumbs and the track's padding wide, the taller of the two high. */
            mThumb.getPadding(mPad);
            mThumbWidth = Math.max(0, mThumb.getIntrinsicWidth() - mPad.left - mPad.right);
            mTrack.getPadding(mPad);
            mSwitchWidth = Math.max(mSwitchMinWidth, 2 * mThumbWidth + mPad.left + mPad.right);
            mSwitchHeight = Math.max(mTrack.getIntrinsicHeight(), mThumb.getIntrinsicHeight());
        } else {
            /* The switch this class draws by itself when the theme gives it no drawables. */
            mSwitchWidth = Math.max(mSwitchMinWidth, mTrack != null && mTrack.getIntrinsicWidth() > 0 ? mTrack.getIntrinsicWidth() : (int) dp(52));
            mSwitchHeight = Math.max(mThumb != null && mThumb.getIntrinsicHeight() > 0 ? mThumb.getIntrinsicHeight() : 0, (int) dp(32));
        }
        super.onMeasure(ws, hs);
        if (getMeasuredHeight() < mSwitchHeight && MeasureSpec.getMode(hs) != MeasureSpec.EXACTLY)
            setMeasuredDimension(getMeasuredWidthAndState(), resolveSizeAndState(mSwitchHeight, hs, 0));
    }
    private int switchSpace() { return mSwitchWidth + (getText() != null && getText().length() > 0 ? (int) dp(16) : 0); }
    @Override public int getCompoundPaddingRight() {
        return super.getCompoundPaddingRight() + (getLayoutDirection() == LAYOUT_DIRECTION_RTL ? 0 : switchSpace());
    }
    @Override public int getCompoundPaddingLeft() {
        return super.getCompoundPaddingLeft() + (getLayoutDirection() == LAYOUT_DIRECTION_RTL ? switchSpace() : 0);
    }
    @Override public void setChecked(boolean c) { super.setChecked(c); mPos = c ? 1 : 0; invalidate(); }
    @Override protected void drawableStateChanged() {
        super.drawableStateChanged();
        if (getClass() != Switch.class) invalidate();
    }
    private int switchLeft() {
        int left = getLayoutDirection() == LAYOUT_DIRECTION_RTL ? getPaddingLeft()
                : getWidth() - getPaddingRight() - mSwitchWidth;
        return Math.max(0, Math.min(getWidth(), left));
    }
    private int switchRight() {
        int left = getLayoutDirection() == LAYOUT_DIRECTION_RTL ? getPaddingLeft()
                : getWidth() - getPaddingRight() - mSwitchWidth;
        return Math.max(switchLeft(), Math.min(getWidth(), left + mSwitchWidth));
    }
    private boolean mDragging; private float mDownX;
    @Override public boolean onTouchEvent(MotionEvent e) {
        if (!isEnabled()) {
            if (mDragging) { mDragging = false; mPos = isChecked() ? 1 : 0; invalidate(); }
            return super.onTouchEvent(e);
        }
        boolean rtl = getLayoutDirection() == LAYOUT_DIRECTION_RTL;
        int left = switchLeft(), width = switchRight() - left;
        switch (e.getActionMasked()) {
        case MotionEvent.ACTION_DOWN: mDownX = e.getX(); mDragging = false; break;
        case MotionEvent.ACTION_MOVE: if (Math.abs(e.getX() - mDownX) > dp(8) && width > 0) { mDragging = true; float pos = Math.max(0, Math.min(1, (e.getX() - left) / (float) width)); mPos = rtl ? 1 - pos : pos; if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(true); invalidate(); return true; } break;
        case MotionEvent.ACTION_UP: if (mDragging) { mDragging = false; boolean on = mPos > 0.5f; setPressed(false); if (on != isChecked()) setChecked(on); else { mPos = on ? 1 : 0; invalidate(); } return true; } break;
        case MotionEvent.ACTION_CANCEL: if (mDragging) { mDragging = false; mPos = isChecked() ? 1 : 0; setPressed(false); invalidate(); return true; } break;
        }
        return super.onTouchEvent(e);
    }
    @Override protected void onDraw(Canvas c) {
        super.onDraw(c);
        boolean rtl = getLayoutDirection() == LAYOUT_DIRECTION_RTL;
        int left = switchLeft(), right = switchRight(), width = right - left, cy = getHeight() / 2;
        if (width <= 0 || getHeight() <= 0) return;
        int[] state = getDrawableState();
        boolean subclass = getClass() != Switch.class;
        if (subclass && !mDragging
                && ((mTrack != null && mThumb != null) || (mTrack == null && mThumb == null))
                && AuroraControlStyle.drawSwitch(c, mPaint, left, 0, width, getHeight(),
                    getResources().getDisplayMetrics().density, mPos, isEnabled(), isPressed() || isFocused(),
                    AuroraControlStyle.accent(getContext()), getCurrentTextColor())) {
            logAuroraGeometry();
            if (!sAuroraSubclassLogged) {
                sAuroraSubclassLogged = true;
                android.util.Log.i("AuroraStyle", "ACL aurora-style: switch subclass override");
            }
            return;
        }
        if (mTrack != null && mThumb != null) {
            if (getClass() == Switch.class && mAuroraPlatformDrawables && mTrackTint == null && mThumbTint == null
                    && mTrack.getColorFilter() == null && mThumb.getColorFilter() == null
                    && mTrack.meglerTintList() == null && mThumb.meglerTintList() == null
                    && mTrack.getAlpha() == 255 && mThumb.getAlpha() == 255) {
                if (AuroraControlStyle.drawSwitch(c, mPaint, left, 0, width, getHeight(),
                        getResources().getDisplayMetrics().density, mPos, isEnabled(), isPressed() || isFocused(),
                        AuroraControlStyle.accent(getContext()), getCurrentTextColor())) {
                    logAuroraGeometry();
                    if (!sAuroraPlatformLogged) {
                        sAuroraPlatformLogged = true;
                        android.util.Log.i("AuroraStyle", "ACL aurora-style: switch platform drawn");
                    }
                    return;
                }
            }
            /* Android's Switch.onLayout and draw: the track over the whole switch; the thumb inside the track's padding, moved over what is left of it, its own padding outside its place. */
            int height = Math.min(mSwitchHeight, getHeight());
            int top = cy - height / 2, bottom = top + height;
            mTrack.setBounds(left, top, right, bottom);
            if (mTrackTint != null) mTrack.setTintList(mTrackTint);
            mTrack.setState(state); mTrack.draw(c);
            mTrack.getPadding(mPad);
            int trackLeft = Math.min(right, left + mPad.left);
            int thumbWidth = Math.min(mThumbWidth, Math.max(0, width - mPad.left - mPad.right));
            int range = Math.max(0, width - thumbWidth - mPad.left - mPad.right);
            int tx = trackLeft + (int) (range * (rtl ? 1 - mPos : mPos) + 0.5f);
            mThumb.getPadding(mPad);
            mThumb.setBounds(Math.max(left, tx - mPad.left), top, Math.min(right, tx + thumbWidth + mPad.right), bottom);
            if (mThumbTint != null) mThumb.setTintList(mThumbTint);
            mThumb.setState(state); mThumb.draw(c);
            return;
        }
        // Material 3 switch, drawn
        int accent = 0xFF6750A4;
        android.util.TypedValue v = new android.util.TypedValue();
        if (getContext().getTheme().resolveAttribute(android.R.attr.colorAccent, v, true) && v.type >= android.util.TypedValue.TYPE_FIRST_INT) accent = v.data;
        if (getClass() == Switch.class && mTrack == null && mThumb == null && mTrackTint == null && mThumbTint == null
                && AuroraControlStyle.drawSwitch(c, mPaint, left, 0, width, getHeight(),
                        getResources().getDisplayMetrics().density, mPos, isEnabled(), isPressed() || isFocused(),
                        accent, getCurrentTextColor())) {
            logAuroraGeometry();
            if (!sAuroraFallbackLogged) {
                sAuroraFallbackLogged = true;
                android.util.Log.i("AuroraStyle", "ACL aurora-style: switch fallback drawn");
            }
            return;
        }
        float h = Math.min(dp(32), getHeight()), w = width, r = Math.min(h, w) / 2;
        RectF track = new RectF(left, cy - h / 2, left + w, cy + h / 2);
        mPaint.setStyle(Paint.Style.FILL);
        mPaint.setColor(isChecked() ? accent : 0xFFE6E0E9);
        c.drawRoundRect(track, r, r, mPaint);
        if (!isChecked()) { mPaint.setStyle(Paint.Style.STROKE); mPaint.setStrokeWidth(dp(2)); mPaint.setColor(0xFF79747E); c.drawRoundRect(new RectF(track.left + dp(1), track.top + dp(1), track.right - dp(1), track.bottom - dp(1)), r, r, mPaint); mPaint.setStyle(Paint.Style.FILL); }
        float tr = Math.min(isChecked() ? dp(12) : dp(8), r);
        float cx = left + r + (w - 2 * r) * (rtl ? 1 - mPos : mPos);
        mPaint.setColor(isChecked() ? 0xFFFFFFFF : 0xFF79747E);
        c.drawCircle(cx, cy, tr, mPaint);
    }
    @Override public CharSequence getAccessibilityClassName() { return Switch.class.getName(); }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    protected java.lang.CharSequence getButtonStateDescription() { return null; }
    public boolean getSplitTrack() { return false; }
    public int getThumbTextPadding() { return 0; }
    public android.graphics.BlendMode getThumbTintBlendMode() { return (android.graphics.BlendMode) megler.Fill.get(meglerFill, "ThumbTintBlendMode"); }
    public android.content.res.ColorStateList getThumbTintList() { return null; }
    public android.graphics.PorterDuff.Mode getThumbTintMode() { return (android.graphics.PorterDuff.Mode) megler.Fill.get(meglerFill, "ThumbTintMode"); }
    public android.graphics.BlendMode getTrackTintBlendMode() { return (android.graphics.BlendMode) megler.Fill.get(meglerFill, "TrackTintBlendMode"); }
    public android.content.res.ColorStateList getTrackTintList() { return null; }
    public android.graphics.PorterDuff.Mode getTrackTintMode() { return (android.graphics.PorterDuff.Mode) megler.Fill.get(meglerFill, "TrackTintMode"); }
    public void onPopulateAccessibilityEventInternal(android.view.accessibility.AccessibilityEvent p0) {}
    protected void onProvideStructure(android.view.ViewStructure p0, int p1, int p2) {}
    public void setSwitchTypeface(android.graphics.Typeface p0, int p1) {}
    public void setThumbIcon(android.graphics.drawable.Icon p0) {}
    public java.lang.Runnable setThumbIconAsync(android.graphics.drawable.Icon p0) { return null; }
    public java.lang.Runnable setThumbResourceAsync(int p0) { return null; }
    public void setThumbTintBlendMode(android.graphics.BlendMode p0) { stopAuroraPlatformDrawing(); meglerFill = megler.Fill.put(meglerFill, "ThumbTintBlendMode", p0); }
    public void setThumbTintMode(android.graphics.PorterDuff.Mode p0) { stopAuroraPlatformDrawing(); meglerFill = megler.Fill.put(meglerFill, "ThumbTintMode", p0); }
    public void setTrackIcon(android.graphics.drawable.Icon p0) {}
    public java.lang.Runnable setTrackIconAsync(android.graphics.drawable.Icon p0) { return null; }
    public java.lang.Runnable setTrackResourceAsync(int p0) { return null; }
    public void setTrackTintBlendMode(android.graphics.BlendMode p0) { stopAuroraPlatformDrawing(); meglerFill = megler.Fill.put(meglerFill, "TrackTintBlendMode", p0); }
    public void setTrackTintMode(android.graphics.PorterDuff.Mode p0) { stopAuroraPlatformDrawing(); meglerFill = megler.Fill.put(meglerFill, "TrackTintMode", p0); }
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static final class InspectionCompanion implements android.view.inspector.InspectionCompanion {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public InspectionCompanion() {}
        public void mapProperties(android.view.inspector.PropertyMapper p0) {}
        public void readProperties(android.widget.Switch p0, android.view.inspector.PropertyReader p1) {}
        public void readProperties(java.lang.Object p0, android.view.inspector.PropertyReader p1) {}
    }
    // ---- end of generated nested classes
}
