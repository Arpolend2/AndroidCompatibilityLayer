package android.widget;

import android.content.Context;
import android.content.res.TypedArray;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;

public class CheckedTextView extends TextView implements Checkable {
    private static final int[] CHECKED_STATE_SET = { android.R.attr.state_checked };
    private boolean mChecked;
    private Drawable mCheckMark;
    private int mAuroraPlatformChoice;
    private int mAuroraPlatformCompoundChoice;
    private final Paint mAuroraChoicePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private static boolean sAuroraChoiceLogged, sAuroraDialogChoiceLogged, sAuroraCheckedItemLogged, sAuroraSpinnerItemLogged;
    private static boolean sAuroraSubclassLogged;
    public CheckedTextView(Context c) { this(c, null); }
    public CheckedTextView(Context c, AttributeSet a) { this(c, a, android.R.attr.checkedTextViewStyle); }
    public CheckedTextView(Context c, AttributeSet a, int s) { this(c, a, s, 0); }
    public CheckedTextView(Context c, AttributeSet attrs, int s, int r) {
        super(c, attrs, s, r);
        TypedArray a = c.obtainStyledAttributes(attrs, megler.S.CheckedTextView, s, r);
        Drawable d = a.getDrawable(megler.S.CheckedTextView_checkMark);
        if (d != null) setCheckMarkDrawable(d);
        if (getClass() == CheckedTextView.class && s == android.R.attr.checkedTextViewStyle && r == 0 && d != null)
            mAuroraPlatformChoice = c.getTheme().meglerPlatformChoiceIndicator(attrs, a, megler.S.CheckedTextView_checkMark, android.R.attr.checkMark);
        if (mAuroraPlatformChoice != 0) {
            TypedArray tints = c.obtainStyledAttributes(attrs, new int[] {
                    android.R.attr.checkMarkTint, android.R.attr.checkMarkTintMode
            }, s, r);
            try { if (tints.hasValue(0) || tints.hasValue(1)) mAuroraPlatformChoice = 0; }
            finally { tints.recycle(); }
        }
        if (getClass() == CheckedTextView.class && s == android.R.attr.checkedTextViewStyle && r == 0
                && attrs instanceof android.content.res.XmlBlock.Parser) {
            TypedArray compound = c.obtainStyledAttributes(attrs, new int[] {
                    android.R.attr.drawableStart, android.R.attr.drawableTint, android.R.attr.drawableTintMode
            }, s, r);
            try {
                if (!compound.hasValue(1) && !compound.hasValue(2) && super.getCompoundDrawables()[0] != null)
                    mAuroraPlatformCompoundChoice = c.getTheme().meglerPlatformChoiceIndicator(
                            attrs, compound, 0, android.R.attr.drawableStart);
            } finally { compound.recycle(); }
        }
        setChecked(a.getBoolean(megler.S.CheckedTextView_checked, false));
        a.recycle();
    }
    public void toggle() { setChecked(!mChecked); }
    public boolean isChecked() { return mChecked; }
    public void setChecked(boolean c) { if (mChecked != c) { mChecked = c; refreshDrawableState(); } }
    public void setCheckMarkDrawable(int r) { setCheckMarkDrawable(r != 0 ? getContext().getDrawable(r) : null); }
    private void stopAuroraChoice() { if (mAuroraPlatformChoice != 0) { mAuroraPlatformChoice = 0; invalidate(); } }
    private void stopAuroraCompoundChoice() { if (mAuroraPlatformCompoundChoice != 0) { mAuroraPlatformCompoundChoice = 0; invalidate(); } }
    @Override public void setCompoundDrawables(Drawable l, Drawable t, Drawable r, Drawable b) {
        stopAuroraCompoundChoice(); super.setCompoundDrawables(l, t, r, b);
    }
    @Override public Drawable[] getCompoundDrawables() { stopAuroraCompoundChoice(); return super.getCompoundDrawables(); }
    @Override public Drawable[] getCompoundDrawablesRelative() { stopAuroraCompoundChoice(); return super.getCompoundDrawablesRelative(); }
    @Override public void setCompoundDrawableTintList(android.content.res.ColorStateList t) { stopAuroraCompoundChoice(); super.setCompoundDrawableTintList(t); }
    @Override public void setCompoundDrawableTintMode(android.graphics.PorterDuff.Mode m) { stopAuroraCompoundChoice(); super.setCompoundDrawableTintMode(m); }
    @Override public void setCompoundDrawableTintBlendMode(android.graphics.BlendMode m) { stopAuroraCompoundChoice(); super.setCompoundDrawableTintBlendMode(m); }
    public void setCheckMarkDrawable(Drawable d) { stopAuroraChoice(); if (mCheckMark != null) mCheckMark.setCallback(null); mCheckMark = d; if (d != null) { d.setCallback(this); if (d.isStateful()) d.setState(getDrawableState()); } requestLayout(); }
    public Drawable getCheckMarkDrawable() { stopAuroraChoice(); return mCheckMark; }
    public void setCheckMarkTintList(android.content.res.ColorStateList t) { stopAuroraChoice(); if (mCheckMark != null) mCheckMark.setTintList(t); }
    @Override public int getCompoundPaddingRight() { return super.getCompoundPaddingRight() + (mCheckMark != null ? mCheckMark.getIntrinsicWidth() : 0); }
    @Override protected int[] onCreateDrawableState(int extra) { int[] s = super.onCreateDrawableState(extra + 1); if (isChecked()) mergeDrawableStates(s, CHECKED_STATE_SET); return s; }
    @Override protected void drawableStateChanged() { super.drawableStateChanged(); if (mCheckMark != null && mCheckMark.isStateful()) mCheckMark.setState(getDrawableState()); invalidate(); }
    @Override protected boolean verifyDrawable(Drawable who) { return who == mCheckMark || super.verifyDrawable(who); }
    @Override boolean meglerDrawCompoundStart(Canvas c, Drawable d) {
        if (mAuroraPlatformCompoundChoice == 0 || d.getColorFilter() != null
                || d.meglerTintList() != null || d.getAlpha() != 255) return false;
        android.graphics.Rect bounds = d.getBounds();
        float density = getResources().getDisplayMetrics().density;
        boolean styled = (mAuroraPlatformCompoundChoice & 1) != 0
                ? AuroraControlStyle.drawRadio(c, mAuroraChoicePaint, bounds.left, bounds.top, bounds.width(), bounds.height(), density,
                        isChecked(), isEnabled(), isPressed() || isFocused(), AuroraControlStyle.accent(getContext()), getCurrentTextColor())
                : AuroraControlStyle.drawSwitch(c, mAuroraChoicePaint, bounds.left, bounds.top, bounds.width(), bounds.height(), density,
                        isChecked() ? 1 : 0, isEnabled(), isPressed() || isFocused(), AuroraControlStyle.accent(getContext()), getCurrentTextColor());
        if (styled && !sAuroraDialogChoiceLogged) {
            sAuroraDialogChoiceLogged = true;
            android.util.Log.i("AuroraStyle", "ACL aurora-style: dialog choice platform drawn");
        }
        return styled;
    }
    @Override protected void onDraw(Canvas c) {
        super.onDraw(c);
        if (mCheckMark != null) {
            int h = mCheckMark.getIntrinsicHeight(), w = mCheckMark.getIntrinsicWidth(), top = (getHeight() - h) / 2, right = getWidth() - getPaddingRight();
            mCheckMark.setBounds(right - w + getScrollX(), top, right + getScrollX(), top + h);
            boolean styled = false;
            if (getClass() != CheckedTextView.class) {
                styled = AuroraControlStyle.drawCheckMark(c, mAuroraChoicePaint, right - w + getScrollX(), top, w, h,
                        getResources().getDisplayMetrics().density, isChecked(), isEnabled(),
                        AuroraControlStyle.accent(getContext()), getCurrentTextColor());
                if (styled && !sAuroraSubclassLogged) {
                    sAuroraSubclassLogged = true;
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: checked text subclass override");
                }
            } else if (mAuroraPlatformChoice != 0 && mCheckMark.getColorFilter() == null
                    && mCheckMark.meglerTintList() == null && mCheckMark.getAlpha() == 255) {
                float d = getResources().getDisplayMetrics().density;
                int left = right - w + getScrollX();
                styled = mAuroraPlatformChoice == 5
                        ? AuroraControlStyle.drawCheckMark(c, mAuroraChoicePaint, left, top, w, h, d, isChecked(),
                                isEnabled(), AuroraControlStyle.accent(getContext()), getCurrentTextColor())
                        : (mAuroraPlatformChoice & 1) != 0 || mAuroraPlatformChoice == 6
                        ? AuroraControlStyle.drawRadio(c, mAuroraChoicePaint, left, top, w, h, d, isChecked(),
                                isEnabled(), isPressed() || isFocused(), AuroraControlStyle.accent(getContext()), getCurrentTextColor())
                        : AuroraControlStyle.drawSwitch(c, mAuroraChoicePaint, left, top, w, h, d, isChecked() ? 1 : 0,
                                isEnabled(), isPressed() || isFocused(), AuroraControlStyle.accent(getContext()), getCurrentTextColor());
                if (styled && mAuroraPlatformChoice == 5 && !sAuroraCheckedItemLogged) {
                    sAuroraCheckedItemLogged = true;
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: checked list item platform drawn");
                } else if (styled && mAuroraPlatformChoice == 6 && !sAuroraSpinnerItemLogged) {
                    sAuroraSpinnerItemLogged = true;
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: spinner list item platform drawn");
                } else if (styled && (mAuroraPlatformChoice == 3 || mAuroraPlatformChoice == 4) && !sAuroraDialogChoiceLogged) {
                    sAuroraDialogChoiceLogged = true;
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: dialog choice platform drawn");
                } else if (styled && mAuroraPlatformChoice < 3 && !sAuroraChoiceLogged) {
                    sAuroraChoiceLogged = true;
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: list choice platform drawn");
                }
            }
            if (!styled) mCheckMark.draw(c);
        }
    }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    protected void encodeProperties(android.view.ViewHierarchyEncoder p0) {}
    public android.graphics.BlendMode getCheckMarkTintBlendMode() { return (android.graphics.BlendMode) megler.Fill.get(meglerFill, "CheckMarkTintBlendMode"); }
    public android.content.res.ColorStateList getCheckMarkTintList() { return null; }
    public android.graphics.PorterDuff.Mode getCheckMarkTintMode() { return (android.graphics.PorterDuff.Mode) megler.Fill.get(meglerFill, "CheckMarkTintMode"); }
    protected void internalSetPadding(int p0, int p1, int p2, int p3) {}
    public void onInitializeAccessibilityEventInternal(android.view.accessibility.AccessibilityEvent p0) {}
    public void onInitializeAccessibilityNodeInfoInternal(android.view.accessibility.AccessibilityNodeInfo p0) {}
    public void setCheckMarkTintBlendMode(android.graphics.BlendMode p0) { stopAuroraChoice(); meglerFill = megler.Fill.put(meglerFill, "CheckMarkTintBlendMode", p0); }
    public void setCheckMarkTintMode(android.graphics.PorterDuff.Mode p0) { stopAuroraChoice(); meglerFill = megler.Fill.put(meglerFill, "CheckMarkTintMode", p0); }
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static final class InspectionCompanion implements android.view.inspector.InspectionCompanion {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public InspectionCompanion() {}
        public void mapProperties(android.view.inspector.PropertyMapper p0) {}
        public void readProperties(android.widget.CheckedTextView p0, android.view.inspector.PropertyReader p1) {}
        public void readProperties(java.lang.Object p0, android.view.inspector.PropertyReader p1) {}
    }
    // ---- end of generated nested classes
}
