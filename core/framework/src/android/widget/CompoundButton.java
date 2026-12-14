package android.widget;

import android.content.Context;
import android.content.res.ColorStateList;
import android.content.res.TypedArray;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.PorterDuff;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;
import android.view.Gravity;

/** A button with a checked state, its check mark (the button drawable) at its start. */
public abstract class CompoundButton extends Button implements Checkable {
    public interface OnCheckedChangeListener { void onCheckedChanged(CompoundButton b, boolean checked); }
    private static final int[] CHECKED_STATE_SET = { android.R.attr.state_checked };
    private boolean mChecked, mBroadcasting;
    private Drawable mButtonDrawable;
    private ColorStateList mButtonTint;
    private PorterDuff.Mode mButtonTintMode;
    private boolean mAuroraPlatformButton;
    private final Paint mAuroraPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private static boolean sAuroraCheckboxLogged, sAuroraRadioLogged;
    private static boolean sAuroraSubclassLogged;
    private static boolean sAuroraGeometryLogged;
    private static boolean sAuroraSwitchCompatLogged;
    private OnCheckedChangeListener mOnChecked, mOnCheckedInternal;
    public CompoundButton(Context c) { this(c, null); }
    public CompoundButton(Context c, AttributeSet a) { this(c, a, 0); }
    public CompoundButton(Context c, AttributeSet a, int defStyleAttr) { this(c, a, defStyleAttr, 0); }
    public CompoundButton(Context c, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(c, attrs, defStyleAttr, defStyleRes);
        TypedArray a = c.obtainStyledAttributes(attrs, megler.S.CompoundButton, defStyleAttr, defStyleRes);
        Drawable d = a.getDrawable(megler.S.CompoundButton_button);
        if (d != null) setButtonDrawable(d);
        mAuroraPlatformButton = d != null
                && (getClass() == CheckBox.class && defStyleAttr == android.R.attr.checkboxStyle
                    || getClass() == RadioButton.class && defStyleAttr == android.R.attr.radioButtonStyle)
                && a.meglerIsPlatformDefault(megler.S.CompoundButton_button)
                && !a.hasValue(megler.S.CompoundButton_buttonTintMode);
        if (a.hasValue(megler.S.CompoundButton_buttonTint)) mButtonTint = a.getColorStateList(megler.S.CompoundButton_buttonTint);
        boolean checked = a.getBoolean(megler.S.CompoundButton_checked, false);
        a.recycle();
        setChecked(checked);
        applyButtonTint();
    }
    public void toggle() { setChecked(!mChecked); }
    @Override public boolean performClick() { toggle(); boolean h = super.performClick(); if (!h) playSoundEffect(android.view.SoundEffectConstants.CLICK); return h; }
    public boolean isChecked() { return mChecked; }
    public void setChecked(boolean checked) {
        if (mChecked != checked) {
            mChecked = checked;
            refreshDrawableState();
            if (mBroadcasting) return;
            mBroadcasting = true;
            if (mOnChecked != null) mOnChecked.onCheckedChanged(this, mChecked);
            if (mOnCheckedInternal != null) mOnCheckedInternal.onCheckedChanged(this, mChecked);
            mBroadcasting = false;
        }
    }
    public void setOnCheckedChangeListener(OnCheckedChangeListener l) { mOnChecked = l; }
    void setOnCheckedChangeWidgetListener(OnCheckedChangeListener l) { mOnCheckedInternal = l; }
    public void setButtonDrawable(int resId) { setButtonDrawable(resId != 0 ? getContext().getDrawable(resId) : null); }
    public void setButtonDrawable(Drawable d) {
        stopAuroraPlatformDrawing();
        if (mButtonDrawable != d) {
            if (mButtonDrawable != null) { mButtonDrawable.setCallback(null); unscheduleDrawable(mButtonDrawable); }
            mButtonDrawable = d;
            if (d != null) { d.setCallback(this); if (d.isStateful()) d.setState(getDrawableState()); d.setVisible(getVisibility() == VISIBLE, false); setMinHeight(d.getIntrinsicHeight()); applyButtonTint(); }
            requestLayout();
        }
    }
    public void setButtonIcon(android.graphics.drawable.Icon i) { setButtonDrawable(i == null ? null : i.loadDrawable(getContext())); }
    private void stopAuroraPlatformDrawing() {
        if (mAuroraPlatformButton) { mAuroraPlatformButton = false; requestLayout(); invalidate(); }
    }
    public Drawable getButtonDrawable() { stopAuroraPlatformDrawing(); return mButtonDrawable; }
    public void setButtonTintList(ColorStateList t) { stopAuroraPlatformDrawing(); mButtonTint = t; applyButtonTint(); }
    public ColorStateList getButtonTintList() { return mButtonTint; }
    public void setButtonTintMode(PorterDuff.Mode m) { stopAuroraPlatformDrawing(); mButtonTintMode = m; applyButtonTint(); }
    public PorterDuff.Mode getButtonTintMode() { return mButtonTintMode; }
    private void applyButtonTint() {
        if (mButtonDrawable != null && (mButtonTint != null || mButtonTintMode != null)) {
            mButtonDrawable = mButtonDrawable.mutate();
            if (mButtonTint != null) mButtonDrawable.setTintList(mButtonTint);
            if (mButtonTintMode != null) mButtonDrawable.setTintMode(mButtonTintMode);
            if (mButtonDrawable.isStateful()) mButtonDrawable.setState(getDrawableState());
        }
    }
    private boolean auroraChoiceEligible() {
        Drawable d = mButtonDrawable;
        if (d == null || !megler.NativeUi.enabled()) return false;
        boolean checkbox = this instanceof CheckBox, radio = this instanceof RadioButton;
        boolean subclass = checkbox && getClass() != CheckBox.class || radio && getClass() != RadioButton.class;
        return (checkbox || radio) && (subclass || mAuroraPlatformButton && mButtonTint == null
                && mButtonTintMode == null && d.getColorFilter() == null
                && d.meglerTintList() == null && d.getAlpha() == 255);
    }
    private int choiceSlotWidth() {
        if (mButtonDrawable == null) return 0;
        int width = Math.max(0, mButtonDrawable.getIntrinsicWidth());
        return auroraChoiceEligible()
                ? Math.max(width, (int) Math.ceil(32 * getResources().getDisplayMetrics().density)) : width;
    }
    @Override public int getCompoundPaddingLeft() {
        return super.getCompoundPaddingLeft()
                + (auroraChoiceEligible() && getLayoutDirection() == LAYOUT_DIRECTION_RTL ? 0 : choiceSlotWidth());
    }
    @Override public int getCompoundPaddingRight() {
        return super.getCompoundPaddingRight()
                + (auroraChoiceEligible() && getLayoutDirection() == LAYOUT_DIRECTION_RTL ? choiceSlotWidth() : 0);
    }
    @Override protected void onDraw(Canvas c) { drawCompound(c); }
    /**
     * Megler: an AppCompat or Material switch (a subclass drawing its own track and thumb after this class's onDraw, as
     * SwitchCompat does) drawn as Aurora's Switch over the drawables' place, the text and button by this class. The
     * position comes from where the subclass put its thumb in its track (a drag or an animation included), else from
     * the checked state. False, with nothing drawn, when the drawables do not give the switch a place.
     */
    public final boolean meglerDrawNativeSwitch(Canvas c, Drawable first, Drawable second) {
        if (!megler.NativeUi.enabled()) return false;
        android.graphics.Rect a = first != null && !first.getBounds().isEmpty() ? first.getBounds() : null;
        android.graphics.Rect b = second != null && !second.getBounds().isEmpty() ? second.getBounds() : null;
        if (a == null && b == null) return false;
        int left = Math.max(0, Math.min(a != null ? a.left : b.left, b != null ? b.left : a.left));
        int right = Math.min(getWidth(), Math.max(a != null ? a.right : b.right, b != null ? b.right : a.right));
        float density = getResources().getDisplayMetrics().density;
        if (right <= left || getHeight() <= 0 || !(density > 0)) return false;
        float position = isChecked() ? 1 : 0;
        if (a != null && b != null && a.width() != b.width()) {
            android.graphics.Rect track = a.width() > b.width() ? a : b, thumb = track == a ? b : a;
            float fraction = (thumb.left - track.left) / (float) (track.width() - thumb.width());
            fraction = Math.max(0, Math.min(1, fraction));
            position = getLayoutDirection() == LAYOUT_DIRECTION_RTL ? 1 - fraction : fraction;
        }
        drawCompound(c);
        AuroraControlStyle.drawSwitch(c, mAuroraPaint, left, 0, right - left, getHeight(), density, position,
                isEnabled(), isPressed() || isFocused(), AuroraControlStyle.accent(getContext()), getCurrentTextColor());
        if (!sAuroraSwitchCompatLogged) {
            sAuroraSwitchCompatLogged = true;
            android.util.Log.i("AuroraStyle", "ACL aurora-style: switchcompat native");
        }
        return true;
    }
    private void drawCompound(Canvas c) {
        Drawable d = mButtonDrawable;
        if (d != null) {
            int vg = getGravity() & Gravity.VERTICAL_GRAVITY_MASK, h = d.getIntrinsicHeight(), w = d.getIntrinsicWidth();
            boolean eligible = auroraChoiceEligible();
            if (eligible) {
                w = Math.min(choiceSlotWidth(), Math.max(0, getWidth() - getPaddingLeft() - getPaddingRight()));
                h = Math.min(choiceSlotWidth(), Math.max(0, getHeight() - getPaddingTop() - getPaddingBottom()));
            }
            int top = vg == Gravity.BOTTOM ? getHeight() - h - (eligible ? getPaddingBottom() : 0)
                    : vg == Gravity.CENTER_VERTICAL ? (getHeight() + (eligible ? getPaddingTop() - getPaddingBottom() : 0) - h) / 2
                    : eligible ? getPaddingTop() : 0;
            int left = eligible && getLayoutDirection() == LAYOUT_DIRECTION_RTL
                    ? getWidth() - getPaddingRight() - w : getPaddingLeft();
            d.setBounds(left, top, left + w, top + h);
            int sx = getScrollX(), sy = getScrollY();
            if (sx != 0 || sy != 0) c.translate(sx, sy);
            boolean styled = false;
            boolean checkbox = this instanceof CheckBox, radio = this instanceof RadioButton;
            boolean subclass = checkbox && getClass() != CheckBox.class || radio && getClass() != RadioButton.class;
            if (eligible) {
                int accent = AuroraControlStyle.accent(getContext());
                float density = getResources().getDisplayMetrics().density;
                styled = checkbox
                        ? AuroraControlStyle.drawSwitch(c, mAuroraPaint, left, top, w, h, density, isChecked() ? 1 : 0,
                                isEnabled(), isPressed() || isFocused(), accent, getCurrentTextColor())
                        : AuroraControlStyle.drawRadio(c, mAuroraPaint, left, top, w, h, density, isChecked(),
                                isEnabled(), isPressed() || isFocused(), accent, getCurrentTextColor());
                if (styled && !sAuroraGeometryLogged) {
                    sAuroraGeometryLogged = true;
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: choice silica geometry");
                }
                if (styled && subclass && !sAuroraSubclassLogged) {
                    sAuroraSubclassLogged = true;
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: compound button subclass override");
                } else if (styled && !subclass && checkbox && !sAuroraCheckboxLogged) {
                    sAuroraCheckboxLogged = true;
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: checkbox platform drawn");
                } else if (styled && !subclass && radio && !sAuroraRadioLogged) {
                    sAuroraRadioLogged = true;
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: radio platform drawn");
                }
            }
            if (!styled) d.draw(c);
            if (sx != 0 || sy != 0) c.translate(-sx, -sy);
        }
        super.onDraw(c);
    }
    @Override protected int[] onCreateDrawableState(int extra) { int[] s = super.onCreateDrawableState(extra + 1); if (isChecked()) mergeDrawableStates(s, CHECKED_STATE_SET); return s; }
    @Override protected void drawableStateChanged() {
        super.drawableStateChanged();
        if (mButtonDrawable != null && mButtonDrawable.isStateful() && mButtonDrawable.setState(getDrawableState())) invalidate();
        if (this instanceof CheckBox && getClass() != CheckBox.class
                || this instanceof RadioButton && getClass() != RadioButton.class) invalidate();
    }
    @Override protected boolean verifyDrawable(android.graphics.drawable.Drawable who) { return super.verifyDrawable(who) || who == mButtonDrawable; }
    @Override public void jumpDrawablesToCurrentState() { super.jumpDrawablesToCurrentState(); if (mButtonDrawable != null) mButtonDrawable.jumpToCurrentState(); }
    @Override public CharSequence getAccessibilityClassName() { return CompoundButton.class.getName(); }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    protected void encodeProperties(android.view.ViewHierarchyEncoder p0) {}
    public android.view.autofill.AutofillValue getAutofillValue() { return null; }
    protected java.lang.CharSequence getButtonStateDescription() { return null; }
    public android.graphics.BlendMode getButtonTintBlendMode() { return (android.graphics.BlendMode) megler.Fill.get(meglerFill, "ButtonTintBlendMode"); }
    public int getHorizontalOffsetForDrawables() { return 0; }
    public void onInitializeAccessibilityEventInternal(android.view.accessibility.AccessibilityEvent p0) {}
    public void onInitializeAccessibilityNodeInfoInternal(android.view.accessibility.AccessibilityNodeInfo p0) {}
    protected void onProvideStructure(android.view.ViewStructure p0, int p1, int p2) {}
    public void onResolveDrawables(int p0) {}
    public java.lang.Runnable setButtonDrawableAsync(int p0) { return null; }
    public java.lang.Runnable setButtonIconAsync(android.graphics.drawable.Icon p0) { return null; }
    public void setButtonTintBlendMode(android.graphics.BlendMode p0) { stopAuroraPlatformDrawing(); meglerFill = megler.Fill.put(meglerFill, "ButtonTintBlendMode", p0); }
    protected void setDefaultStateDescription() {}
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static final class InspectionCompanion implements android.view.inspector.InspectionCompanion {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public InspectionCompanion() {}
        public void mapProperties(android.view.inspector.PropertyMapper p0) {}
        public void readProperties(android.widget.CompoundButton p0, android.view.inspector.PropertyReader p1) {}
        public void readProperties(java.lang.Object p0, android.view.inspector.PropertyReader p1) {}
    }
    // ---- end of generated nested classes
}
