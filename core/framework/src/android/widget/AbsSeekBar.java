package android.widget;

import android.content.Context;
import android.content.res.ColorStateList;
import android.content.res.TypedArray;
import android.graphics.*;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;
import android.view.KeyEvent;
import android.view.MotionEvent;

public abstract class AbsSeekBar extends ProgressBar {
    private Drawable mThumb;
    private ColorStateList mThumbTint;
    private int mThumbOffset, mKeyProgressIncrement = 1;
    private boolean mIsDragging;
    float mTouchProgressOffset;
    boolean mIsUserSeekable = true;
    private final Paint mP = new Paint(Paint.ANTI_ALIAS_FLAG);
    private boolean mAuroraPlatformThumb;
    private static boolean sAuroraPlatformLogged, sAuroraSubclassLogged, sAuroraGeometryLogged;
    public AbsSeekBar(Context c) { this(c, null); }
    public AbsSeekBar(Context c, AttributeSet a) { this(c, a, 0); }
    public AbsSeekBar(Context c, AttributeSet a, int s) { this(c, a, s, 0); }
    public AbsSeekBar(Context c, AttributeSet attrs, int s, int r) {
        super(c, attrs, s, r);
        TypedArray a = c.obtainStyledAttributes(attrs, megler.S.AbsSeekBar, s, r);
        Drawable t = null;
        try { t = a.getDrawable(megler.S.AbsSeekBar_thumb); } catch (RuntimeException e) {}
        if (t != null && !(t instanceof android.graphics.drawable.StateListDrawable && t.getIntrinsicWidth() <= 0)) setThumb(t);
        mAuroraPlatformThumb = s == android.R.attr.seekBarStyle && mThumb != null
                && a.meglerIsPlatformDefault(megler.S.AbsSeekBar_thumb);
        mThumbTint = a.getColorStateList(megler.S.AbsSeekBar_thumbTint);
        mThumbOffset = a.getDimensionPixelOffset(megler.S.AbsSeekBar_thumbOffset, mThumb != null ? mThumb.getIntrinsicWidth() / 2 : (int) (10 * c.getResources().getDisplayMetrics().density));
        a.recycle();
        if (mAuroraPlatformThumb) {
            TypedArray extra = c.obtainStyledAttributes(attrs, new int[] {
                    android.R.attr.thumbTint, android.R.attr.thumbTintMode, android.R.attr.splitTrack, android.R.attr.tickMark,
                    android.R.attr.tickMarkTint, android.R.attr.tickMarkTintMode
            }, s, r);
            try {
                for (int i = 0; i < extra.length(); i++)
                    if (extra.hasValue(i) && (i != 2 || !extra.meglerIsPlatformDefault(i))) {
                        mAuroraPlatformThumb = false; break;
                    }
            } finally { extra.recycle(); }
        }
        setFocusable(true);
        setMinHeight((int) (32 * c.getResources().getDisplayMetrics().density));
    }
    private void stopAuroraPlatformThumb() {
        if (mAuroraPlatformThumb) { mAuroraPlatformThumb = false; invalidate(); }
    }
    public void setThumb(Drawable t) { stopAuroraPlatformThumb(); if (mThumb != null) mThumb.setCallback(null); mThumb = t; if (t != null) { t.setCallback(this); mThumbOffset = t.getIntrinsicWidth() / 2; } invalidate(); }
    public Drawable getThumb() { stopAuroraPlatformThumb(); return mThumb; }
    public void setThumbTintList(ColorStateList t) { stopAuroraPlatformThumb(); mThumbTint = t; invalidate(); }
    public ColorStateList getThumbTintList() { return mThumbTint; }
    public void setThumbTintMode(PorterDuff.Mode m) { stopAuroraPlatformThumb(); }
    public int getThumbOffset() { return mThumbOffset; }
    public void setThumbOffset(int o) { mThumbOffset = o; invalidate(); }
    public void setSplitTrack(boolean s) { stopAuroraPlatformThumb(); }
    public boolean getSplitTrack() { return false; }
    public void setTickMark(Drawable d) { stopAuroraPlatformThumb(); }
    public Drawable getTickMark() { return null; }
    public void setKeyProgressIncrement(int i) { mKeyProgressIncrement = i < 0 ? -i : i; }
    public int getKeyProgressIncrement() { return mKeyProgressIncrement; }
    @Override public synchronized void setMax(int m) { super.setMax(m); int range = getMax() - getMin(); if (mKeyProgressIncrement == 0 || range / mKeyProgressIncrement > 20) setKeyProgressIncrement(Math.max(1, Math.round((float) range / 20))); }
    @Override protected boolean verifyDrawable(Drawable who) { return who == mThumb || super.verifyDrawable(who); }
    @Override protected void drawableStateChanged() {
        super.drawableStateChanged();
        if (mThumb != null && mThumb.isStateful()) mThumb.setState(getDrawableState());
        if (this instanceof SeekBar && getClass() != SeekBar.class) invalidate();
    }
    private float trackLeft() { return getPaddingLeft() + mThumbOffset; }
    private float trackWidth() { return getWidth() - getPaddingLeft() - getPaddingRight() - 2 * mThumbOffset; }
    private boolean auroraSeekBarEligible() {
        boolean subclass = this instanceof SeekBar && getClass() != SeekBar.class;
        return megler.NativeUi.enabled() && (getClass() == SeekBar.class || subclass) && !isIndeterminate()
                && getLayoutDirection() != LAYOUT_DIRECTION_RTL && mThumb != null
                && (subclass || mAuroraPlatformThumb && meglerPlatformProgressUsable()
                    && mThumbTint == null && mThumb.getColorFilter() == null
                    && mThumb.meglerTintList() == null && mThumb.getAlpha() == 255);
    }
    private float auroraThumbRadius() {
        float width = getWidth() - getPaddingLeft() - getPaddingRight();
        float height = getHeight() - getPaddingTop() - getPaddingBottom();
        return Math.max(0, Math.min(18 * getResources().getDisplayMetrics().density, Math.min(width, height) / 2));
    }
    private float auroraTrackInset() { return Math.max(Math.max(0, mThumbOffset), auroraThumbRadius()); }
    private float auroraTrackLeft() { return getPaddingLeft() + auroraTrackInset(); }
    private float auroraTrackWidth() {
        return getWidth() - getPaddingLeft() - getPaddingRight() - 2 * auroraTrackInset();
    }
    @Override protected synchronized void onDraw(Canvas c) {
        int save = c.save();
        float d = getResources().getDisplayMetrics().density;
        int h = getHeight(), cy = h / 2;
        float left = trackLeft(), w = trackWidth(), x = left + w * getScale();
        boolean subclass = this instanceof SeekBar && getClass() != SeekBar.class;
        if (auroraSeekBarEligible() && auroraThumbRadius() > 0 && auroraTrackWidth() > 0) {
            TypedArray colors = getContext().obtainStyledAttributes(new int[] { android.R.attr.textColorPrimary });
            int fallback = (getResources().getConfiguration().uiMode & android.content.res.Configuration.UI_MODE_NIGHT_MASK)
                    == android.content.res.Configuration.UI_MODE_NIGHT_YES ? 0xffffffff : 0xff000000;
            int foreground;
            try { foreground = colors.getColor(0, fallback); } finally { colors.recycle(); }
            int range = getMax() - getMin();
            float secondary = range > 0 ? (getSecondaryProgress() - getMin()) / (float) range : 0;
            float radius = auroraThumbRadius();
            float centerY = getPaddingTop() + (getHeight() - getPaddingTop() - getPaddingBottom()) / 2f;
            if (AuroraControlStyle.drawSeekBar(c, mP, auroraTrackLeft(), auroraTrackWidth(), centerY, 2 * radius,
                    2 * radius, d, getScale(), secondary, isEnabled(), isPressed() || isFocused(),
                    AuroraControlStyle.accent(getContext()), foreground)) {
                if (!sAuroraGeometryLogged) {
                    sAuroraGeometryLogged = true;
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: seekbar silica geometry");
                }
                if (subclass && !sAuroraSubclassLogged) {
                    sAuroraSubclassLogged = true;
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: seekbar subclass override");
                } else if (!subclass && !sAuroraPlatformLogged) {
                    sAuroraPlatformLogged = true;
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: seekbar platform drawn");
                }
                c.restoreToCount(save);
                return;
            }
        }
        int accent = 0xFF6750A4;
        android.util.TypedValue v = new android.util.TypedValue();
        if (getContext().getTheme().resolveAttribute(android.R.attr.colorAccent, v, true) && v.type >= android.util.TypedValue.TYPE_FIRST_COLOR_INT && v.type <= android.util.TypedValue.TYPE_LAST_COLOR_INT) accent = v.data;
        if (getProgressDrawable() != null) {
            Drawable pd = getProgressDrawable();
            int th = Math.min(pd.getIntrinsicHeight() > 0 ? pd.getIntrinsicHeight() : (int) (4 * d), h);
            pd.setBounds((int) left, cy - th / 2, (int) (left + w), cy + th / 2);
            pd.draw(c);
        } else {
            int col = getProgressTintList() != null ? getProgressTintList().getColorForState(getDrawableState(), accent) : accent;
            mP.setStyle(Paint.Style.FILL);
            mP.setColor((col & 0xFFFFFF) | 0x40000000); c.drawRect(left, cy - 2 * d, left + w, cy + 2 * d, mP);
            mP.setColor(col); c.drawRect(left, cy - 2 * d, x, cy + 2 * d, mP);
        }
        if (mThumb != null) {
            int tw = mThumb.getIntrinsicWidth(), th = mThumb.getIntrinsicHeight();
            if (mThumbTint != null) mThumb.setTintList(mThumbTint);
            mThumb.setBounds((int) (x - tw / 2f), cy - th / 2, (int) (x + tw / 2f), cy + th / 2);
            mThumb.draw(c);
        } else {
            int col = mThumbTint != null ? mThumbTint.getColorForState(getDrawableState(), accent) : accent;
            mP.setColor(col);
            c.drawCircle(x, cy, (mIsDragging ? 12 : 10) * d, mP);
        }
        c.restoreToCount(save);
    }
    @Override protected synchronized void onMeasure(int ws, int hs) {
        float d = getResources().getDisplayMetrics().density;
        int contentHeight = Math.max(getMinHeight(), mThumb != null ? mThumb.getIntrinsicHeight() : (int) (24 * d));
        if (auroraSeekBarEligible()) contentHeight = Math.max(contentHeight, (int) Math.ceil(48 * d));
        int dh = contentHeight + getPaddingTop() + getPaddingBottom();
        int dw = (int) (64 * d) + getPaddingLeft() + getPaddingRight();
        setMeasuredDimension(resolveSizeAndState(dw, ws, 0), resolveSizeAndState(dh, hs, 0));
    }
    @Override public boolean onTouchEvent(MotionEvent e) {
        if (!mIsUserSeekable || !isEnabled()) return false;
        switch (e.getAction()) {
        case MotionEvent.ACTION_DOWN: setPressed(true); onStartTrackingTouch(); trackTouchEvent(e); if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(true); break;
        case MotionEvent.ACTION_MOVE: if (mIsDragging) trackTouchEvent(e); break;
        case MotionEvent.ACTION_UP: if (mIsDragging) { trackTouchEvent(e); onStopTrackingTouch(); setPressed(false); } invalidate(); break;
        case MotionEvent.ACTION_CANCEL: if (mIsDragging) { onStopTrackingTouch(); setPressed(false); } invalidate(); break;
        }
        return true;
    }
    private void trackTouchEvent(MotionEvent e) {
        boolean styled = auroraSeekBarEligible() && auroraThumbRadius() > 0 && auroraTrackWidth() > 0;
        float w = styled ? auroraTrackWidth() : trackWidth();
        float x = e.getX() - (styled ? auroraTrackLeft() : trackLeft());
        float scale = w <= 0 ? 0 : Math.max(0, Math.min(1, x / w));
        int range = getMax() - getMin();
        setProgressInternal(Math.round(scale * range + getMin()), true, false);
    }
    void onStartTrackingTouch() { mIsDragging = true; }
    void onStopTrackingTouch() { mIsDragging = false; }
    void onKeyChange() {}
    @Override public boolean onKeyDown(int keyCode, KeyEvent e) {
        if (isEnabled()) {
            int inc = mKeyProgressIncrement;
            if (keyCode == KeyEvent.KEYCODE_DPAD_LEFT || keyCode == KeyEvent.KEYCODE_MINUS) inc = -inc;
            else if (!(keyCode == KeyEvent.KEYCODE_DPAD_RIGHT || keyCode == KeyEvent.KEYCODE_PLUS || keyCode == KeyEvent.KEYCODE_EQUALS)) return super.onKeyDown(keyCode, e);
            if (setProgressInternal(getProgress() + inc, true, true)) { onKeyChange(); return true; }
        }
        return super.onKeyDown(keyCode, e);
    }
    @Override public CharSequence getAccessibilityClassName() { return AbsSeekBar.class.getName(); }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    protected void drawTickMarks(android.graphics.Canvas p0) {}
    public android.graphics.BlendMode getThumbTintBlendMode() { return (android.graphics.BlendMode) megler.Fill.get(meglerFill, "ThumbTintBlendMode"); }
    public android.graphics.PorterDuff.Mode getThumbTintMode() { return null; }
    public android.graphics.BlendMode getTickMarkTintBlendMode() { return (android.graphics.BlendMode) megler.Fill.get(meglerFill, "TickMarkTintBlendMode"); }
    public android.content.res.ColorStateList getTickMarkTintList() { return (android.content.res.ColorStateList) megler.Fill.get(meglerFill, "TickMarkTintList"); }
    public android.graphics.PorterDuff.Mode getTickMarkTintMode() { return (android.graphics.PorterDuff.Mode) megler.Fill.get(meglerFill, "TickMarkTintMode"); }
    public void growRectTo(android.graphics.Rect p0, int p1) {}
    public void onInitializeAccessibilityNodeInfoInternal(android.view.accessibility.AccessibilityNodeInfo p0) {}
    public void onResolveDrawables(int p0) {}
    public boolean performAccessibilityActionInternal(int p0, android.os.Bundle p1) { return false; }
    public void setThumbTintBlendMode(android.graphics.BlendMode p0) { stopAuroraPlatformThumb(); meglerFill = megler.Fill.put(meglerFill, "ThumbTintBlendMode", p0); }
    public void setTickMarkTintBlendMode(android.graphics.BlendMode p0) { stopAuroraPlatformThumb(); meglerFill = megler.Fill.put(meglerFill, "TickMarkTintBlendMode", p0); }
    public void setTickMarkTintList(android.content.res.ColorStateList p0) { stopAuroraPlatformThumb(); meglerFill = megler.Fill.put(meglerFill, "TickMarkTintList", p0); }
    public void setTickMarkTintMode(android.graphics.PorterDuff.Mode p0) { stopAuroraPlatformThumb(); meglerFill = megler.Fill.put(meglerFill, "TickMarkTintMode", p0); }
    protected int updateTouchProgress(int p0, int p1) { return 0; }
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static final class InspectionCompanion implements android.view.inspector.InspectionCompanion {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public InspectionCompanion() {}
        public void mapProperties(android.view.inspector.PropertyMapper p0) {}
        public void readProperties(android.widget.AbsSeekBar p0, android.view.inspector.PropertyReader p1) {}
        public void readProperties(java.lang.Object p0, android.view.inspector.PropertyReader p1) {}
    }
    // ---- end of generated nested classes
}
