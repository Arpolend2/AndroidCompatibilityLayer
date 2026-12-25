// Overlay of core/framework/src/android/widget/TextView.java (tools/build-framework.sh).
// Long press, keyboard shortcuts and IME commands share the text context menu actions.
// It differs in the cursor's and the selection handles' drawables (API 29): getTextCursorDrawable gives what the style
// or setTextCursorDrawable set, else a stand-in made once, 2 dp wide in the text's colour; getTextSelectHandle, Left and
// Right give what was set, else a stand-in 22 dp square in the text's colour; their setters keep what they are given
// (setTextSelectHandle and the Drawable forms did nothing, and the int forms of Left and Right put an Integer where the
// getters cast it to a Drawable). Nothing draws them here: the cursor is drawn as it was.
//
// Why. The getters returned null, which on Android they do not for an EditText of a platform theme. Chromium's omnibox
// (Brave 1.97) tints all four with Drawable.mutate().setTint(...) when it styles the URL bar, and the browser's main
// activity ended with a NullPointerException there.
//
// And setInputType makes the text editable only when the key listener it sets is another than before, as Android's
// setKeyListenerOnly does. It did each time: MAX's text field sets its input type in its own setText, before the text is
// editable, and the two called each other until the stack ran out.
//
// And onSelectionChanged is called once a selection has moved, with its new ends, and not for the intermediate change of
// its start (Selection.setSelection), as Android's spanChange calls it; a tap of a text field shows its cursor at once even
// where the cursor stays. It was called for each end set, the first time with the old end: with WhatsApp's MentionableEntry,
// which sets its selection again in its onSelectionChanged, that never ended.
//
// And onMeasure makes the layout again for another width where the text has an ellipsis, as Android's does when the width
// it ellipsizes at changes. A single line scrolls horizontally, so a layout wider than the view was kept as good enough;
// but one with an ellipsis has it where that wider width ended. A LinearLayout not given an exact width measures a weighted
// child at its own width first and at its share after: Transit's search cards' single-line titles kept the layout of the
// first measure, and the line was cut at the view's edge with no ellipsis ("<color|1e212d/f0f0f1>Ch", 0.1.0.684).
//
// And the text metrics parameters (PrecomputedText.Params) are this view's: setTextMetricsParams takes the paint, the
// break strategy and the hyphenation frequency it is given, getTextMetricsParams gives the view's with a paint of its
// own, getTextDirectionHeuristic names a direction (it was null), and setPrecomputedText sets the text it is given with
// its spans. The first did nothing, the second gave the view's own paint with a Builder's defaults, the last set a plain
// string (android/text/PrecomputedText.java here has why they matter).
// The left compound drawable has a hook for confirmed platform choice rows; other drawables remain unchanged.
//
// And setAllCaps sets the text again only when the transformation changes, and a text appearance's textAllCaps="false"
// changes nothing, as on Android (the comment at setAllCaps has why).
//
// And the selection's spans put on the text are told to onSelectionChanged, as Android's spanChange tells them.
//
// And the layout is of the text as it is now whenever it is asked for (getLayout, getLineCount, getLineBounds,
// getOffsetForPosition, getBaseline): an edit, or a text set, has it made again at the width it had, as Android's
// DynamicLayout reflows within the edit, before the field's watchers hear of it. It was made again at the next measure
// only. YouTube's comment field (alox, 21.13.164) works out what its first line shows in its watcher's onTextChanged,
// text.substring(0, getLayout().getLineVisibleEnd(0)), and the layout was still the one of the text before the edit: a
// Backspace at the end of a comment of one line ended YouTube with "length=1; index=2" (an HP Elite x3, 0.1.0.734).
//
// And the text's watchers added by addTextChangedListener are the view's, told by its ChangeWatcher, as Android's
// TextView tells them (sendBeforeTextChanged, sendOnTextChanged, sendAfterTextChanged): before the view's own
// onTextChanged, which a subclass hears after them, and no spans of the text. And a text set from another view's has that
// view's ChangeWatcher taken off, as Android's setText takes it, or that view's watchers would hear of this one's edits.
// They were spans of the text, which getSpans found, told after the view's own onTextChanged.
//
// And a paste, and an Enter of a field of lines, over a selection make the selection a cursor at its end first, as
// Android's paste and its key listeners do: an edit keeps a cursor at the very start of the text it replaces where it is,
// as Android's SpannableStringBuilder does, and the selection's start would stay before what went in.
//
// And the custom selection and insertion action mode callbacks are kept and given back, and getFontVariationSettings is the
// paint's, as Android's: their getters answered null to AppCompat's and Material's text views.
// Everything else is the original's, unchanged.
package android.widget;

import android.content.Context;
import android.content.res.ColorStateList;
import android.content.res.TypedArray;
import android.graphics.*;
import android.graphics.drawable.Drawable;
import android.os.Bundle;
import android.text.*;
import android.text.method.*;
import android.text.style.ClickableSpan;
import android.util.AttributeSet;
import android.util.TypedValue;
import android.view.*;
import android.view.inputmethod.*;
import java.util.ArrayList;
import java.util.Locale;

/** Text on screen, and when editable, text being typed: laid out with a StaticLayout, drawn with its spans, a cursor when focused. */
public class TextView extends View implements ViewTreeObserver.OnPreDrawListener {
    public enum BufferType { NORMAL, SPANNABLE, EDITABLE }
    public interface OnEditorActionListener { boolean onEditorAction(TextView v, int actionId, KeyEvent event); }
    public static final int AUTO_SIZE_TEXT_TYPE_NONE = 0, AUTO_SIZE_TEXT_TYPE_UNIFORM = 1, FOCUSED_SEARCH_RESULT_INDEX_NONE = -1;
    public static class SavedState extends BaseSavedState {
        CharSequence text; int selStart, selEnd;
        SavedState(android.os.Parcelable superState) { super(superState); }
        private static final java.util.concurrent.atomic.AtomicBoolean sReported = new java.util.concurrent.atomic.AtomicBoolean();
        private SavedState(android.os.Parcel in, ClassLoader loader) {
            super(in, loader);
            selStart = in.readInt();
            selEnd = in.readInt();
            text = in.readCharSequence();
            if (sReported.compareAndSet(false, true))
                android.util.Log.i("Megler", "ACL state: restored TextView parcel");
        }
        @Override public void writeToParcel(android.os.Parcel out, int flags) {
            super.writeToParcel(out, flags);
            out.writeInt(selStart);
            out.writeInt(selEnd);
            out.writeCharSequence(text);
        }
        public static final android.os.Parcelable.Creator<SavedState> CREATOR =
                new android.os.Parcelable.ClassLoaderCreator<SavedState>() {
            public SavedState createFromParcel(android.os.Parcel in) { return new SavedState(in, null); }
            public SavedState createFromParcel(android.os.Parcel in, ClassLoader loader) { return new SavedState(in, loader); }
            public SavedState[] newArray(int n) { return new SavedState[n]; }
        };
        // ---- generated by tools/compat/fillmembers.py (SavedState): the platform's members this class does not write (signatures only)
        // ---- end of generated members (SavedState)
    }

    private CharSequence mText = "", mTransformed = "", mHint;
    private BufferType mBufferType = BufferType.NORMAL;
    final TextPaint mTextPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG);
    private ColorStateList mTextColor = ColorStateList.valueOf(0xFF000000), mHintTextColor, mLinkTextColor;
    private int mCurTextColor = 0xFF000000, mCurHintTextColor = 0x80000000;
    private int mGravity = Gravity.TOP | Gravity.START;
    private Layout mLayout, mHintLayout;
    private int mMaxLines = Integer.MAX_VALUE, mMinLines = 0, mMaxMode, mMinMode, mMaxWidth = Integer.MAX_VALUE, mMinWidth = 0, mMaxWidthMode = 2, mMinWidthMode = 2, mMaximum = Integer.MAX_VALUE, mMinimum;
    private static final int LINES = 1, EMS = LINES, PIXELS = 2;
    private boolean mSingleLine, mIncludePad = true, mAllCaps, mHorizontallyScrolling, mCursorVisible = true, mSelectAllOnFocus, mTextIsSelectable, mFreezesText, mLinksClickable = true;
    private TextUtils.TruncateAt mEllipsize;
    private float mSpacingMult = 1, mSpacingAdd;
    private int mLineHeight = -1;
    private Drawable[] mDrawables = new Drawable[4];   /* left top right bottom */
    private int mDrawablePadding;
    private ColorStateList mDrawableTint;
    private PorterDuff.Mode mDrawableTintMode;
    private ArrayList<TextWatcher> mListeners;
    private OnEditorActionListener mEditorAction;
    private int mInputType = EditorInfo.TYPE_NULL, mImeOptions = EditorInfo.IME_NULL, mImeActionId;
    private CharSequence mImeActionLabel;
    private String mPrivateImeOptions;
    private android.os.Bundle mInputExtras;
    private KeyListener mKeyListener;
    private MovementMethod mMovement;
    private TransformationMethod mTransformation;
    private InputFilter[] mFilters = new InputFilter[0];
    private CharSequence mError;
    private int mAutoLinkMask;
    private boolean mLayoutDirty = true;
    /* The text changed since the layout was made (an edit, a text set): the layout is made again, at the width it was made
       for (mLayoutWidth), when it is asked for before the next measure (currentLayout()). And whether something besides the
       text has the next measure make it again all the same (relayout: the paint, the lines, the gravity...). */
    private boolean mLayoutStale, mLayoutDirtyOther = true;
    private int mLayoutWidth = -1;
    private long mBlinkStart;
    private final Paint mHighlightPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private int mHighlightColor = 0x6633B5E5;
    private ColorStateList mCursorColor;
    private Drawable mCursorDrawable;
    private int mShadowColor;
    private float mShadowRadius, mShadowDx, mShadowDy;
    private int mBreakStrategy, mHyphenation, mJustification;
    private Locale mLocale;
    private int mAutoSizeType;
    private float mAutoMin = -1, mAutoMax = -1, mAutoStep = -1;
    private int[] mAutoSizes;                       /* the sizes autosizing chooses from, ascending, px */
    private float mLetterSpacing;
    private ChangeWatcher mChangeWatcher;

    public TextView(Context c) { this(c, null); }
    public TextView(Context c, AttributeSet a) { this(c, a, android.R.attr.textViewStyle); }
    public TextView(Context c, AttributeSet a, int defStyleAttr) { this(c, a, defStyleAttr, 0); }
    public TextView(Context c, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(c, attrs, defStyleAttr, defStyleRes);
        mTextPaint.density = getResources().getDisplayMetrics().density;
        mTextPaint.setTextSize(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 14, getResources().getDisplayMetrics()));
        // text appearance from the theme, then the style's own, then the attributes in the XML
        TypedArray ta = c.obtainStyledAttributes(attrs, megler.S.TextView, defStyleAttr, defStyleRes);
        int appearance = ta.getResourceId(megler.S.TextView_textAppearance, -1);
        if (appearance == -1) { TypedValue v = new TypedValue(); if (c.getTheme().resolveAttribute(android.R.attr.textAppearance, v, true) && v.resourceId != 0) appearance = v.resourceId; }
        if (appearance != -1 && appearance != 0) applyTextAppearance(getContext(), appearance);   // not the overridable setter: a subclass is not constructed yet
        CharSequence text = "", hint = null;
        int inputType = EditorInfo.TYPE_NULL, ellipsize = -1, lines = -1, maxLines = -1, minLines = -1, ems = -1, maxEms = -1, minEms = -1, maxLength = -1;
        boolean singleLine = false, password = false, editable = false, phone = false, hasNumeric = false;
        int numeric = 0;
        String digits = null, family = null;
        int typefaceIndex = -1, styleIndex = -1, weight = -1;
        Drawable dl = null, dt = null, dr = null, db = null, ds = null, de = null;
        for (int i = 0, n = ta.getIndexCount(); i < n; i++) {
            int at = ta.getIndex(i);
            switch (at) {
            case megler.S.TextView_text: text = ta.getText(at); break;
            case megler.S.TextView_hint: hint = ta.getText(at); break;
            case megler.S.TextView_textSize: setRawTextSize(ta.getDimensionPixelSize(at, (int) mTextPaint.getTextSize())); break;
            case megler.S.TextView_textColor: mTextColor = ta.getColorStateList(at); break;
            case megler.S.TextView_textColorHint: mHintTextColor = ta.getColorStateList(at); break;
            case megler.S.TextView_textColorLink: mLinkTextColor = ta.getColorStateList(at); break;
            case megler.S.TextView_textStyle: styleIndex = ta.getInt(at, -1); break;
            case megler.S.TextView_typeface: typefaceIndex = ta.getInt(at, -1); break;
            case megler.S.TextView_fontFamily: { Typeface tf = null; try { tf = ta.getFont(at); } catch (Exception e) {} if (tf != null) mTextPaint.setTypeface(tf); else family = ta.getString(at); break; }
            case megler.S.TextView_textFontWeight: weight = ta.getInt(at, -1); break;
            case megler.S.TextView_gravity: mGravity = ta.getInt(at, mGravity); break;
            case megler.S.TextView_singleLine: singleLine = ta.getBoolean(at, false); break;
            case megler.S.TextView_maxLines: maxLines = ta.getInt(at, -1); break;
            case megler.S.TextView_minLines: minLines = ta.getInt(at, -1); break;
            case megler.S.TextView_lines: lines = ta.getInt(at, -1); break;
            case megler.S.TextView_ellipsize: ellipsize = ta.getInt(at, -1); break;
            case megler.S.TextView_inputType: inputType = ta.getInt(at, EditorInfo.TYPE_NULL); break;
            case megler.S.TextView_imeOptions: mImeOptions = ta.getInt(at, mImeOptions); break;
            case megler.S.TextView_imeActionLabel: mImeActionLabel = ta.getText(at); break;
            case megler.S.TextView_imeActionId: mImeActionId = ta.getInt(at, 0); break;
            case megler.S.TextView_privateImeOptions: mPrivateImeOptions = ta.getString(at); break;
            case megler.S.TextView_drawableLeft: dl = ta.getDrawable(at); break;
            case megler.S.TextView_drawableTop: dt = ta.getDrawable(at); break;
            case megler.S.TextView_drawableRight: dr = ta.getDrawable(at); break;
            case megler.S.TextView_drawableBottom: db = ta.getDrawable(at); break;
            case megler.S.TextView_drawableStart: ds = ta.getDrawable(at); break;
            case megler.S.TextView_drawableEnd: de = ta.getDrawable(at); break;
            case megler.S.TextView_drawablePadding: mDrawablePadding = ta.getDimensionPixelSize(at, 0); break;
            case megler.S.TextView_drawableTint: mDrawableTint = ta.getColorStateList(at); break;
            case megler.S.TextView_lineSpacingExtra: mSpacingAdd = ta.getDimensionPixelSize(at, 0); break;
            case megler.S.TextView_lineSpacingMultiplier: mSpacingMult = ta.getFloat(at, 1); break;
            case megler.S.TextView_lineHeight: mLineHeight = ta.getDimensionPixelSize(at, -1); break;
            case megler.S.TextView_includeFontPadding: mIncludePad = ta.getBoolean(at, true); break;
            case megler.S.TextView_textAllCaps: mAllCaps = ta.getBoolean(at, false); break;
            case megler.S.TextView_letterSpacing: setLetterSpacing(ta.getFloat(at, 0)); break;
            case megler.S.TextView_shadowColor: mShadowColor = ta.getInt(at, 0); break;
            case megler.S.TextView_shadowDx: mShadowDx = ta.getFloat(at, 0); break;
            case megler.S.TextView_shadowDy: mShadowDy = ta.getFloat(at, 0); break;
            case megler.S.TextView_shadowRadius: mShadowRadius = ta.getFloat(at, 0); break;
            case megler.S.TextView_maxWidth: mMaxWidth = ta.getDimensionPixelSize(at, Integer.MAX_VALUE); mMaxWidthMode = PIXELS; break;
            case megler.S.TextView_minWidth: mMinWidth = ta.getDimensionPixelSize(at, 0); mMinWidthMode = PIXELS; break;
            case megler.S.TextView_maxHeight: mMaximum = ta.getDimensionPixelSize(at, Integer.MAX_VALUE); mMaxMode = PIXELS; break;
            case megler.S.TextView_minHeight: mMinimum = ta.getDimensionPixelSize(at, 0); mMinMode = PIXELS; break;
            case megler.S.TextView_ems: ems = ta.getInt(at, -1); break;
            case megler.S.TextView_maxEms: maxEms = ta.getInt(at, -1); break;
            case megler.S.TextView_minEms: minEms = ta.getInt(at, -1); break;
            case megler.S.TextView_editable: editable = ta.getBoolean(at, false); break;
            case megler.S.TextView_password: password = ta.getBoolean(at, false); break;
            case megler.S.TextView_digits: digits = ta.getString(at); break;
            case megler.S.TextView_numeric: numeric = ta.getInt(at, 0); hasNumeric = true; break;
            case megler.S.TextView_phoneNumber: phone = ta.getBoolean(at, false); break;
            case megler.S.TextView_autoLink: mAutoLinkMask = ta.getInt(at, 0); break;
            case megler.S.TextView_linksClickable: mLinksClickable = ta.getBoolean(at, true); break;
            case megler.S.TextView_textIsSelectable: mTextIsSelectable = ta.getBoolean(at, false); break;
            case megler.S.TextView_cursorVisible: mCursorVisible = ta.getBoolean(at, true); break;
            case megler.S.TextView_selectAllOnFocus: mSelectAllOnFocus = ta.getBoolean(at, false); break;
            case megler.S.TextView_scrollHorizontally: mHorizontallyScrolling = ta.getBoolean(at, false); break;
            case megler.S.TextView_maxLength: maxLength = ta.getInt(at, -1); break;
            case megler.S.TextView_breakStrategy: mBreakStrategy = ta.getInt(at, 0); break;
            case megler.S.TextView_autoSizeTextType: mAutoSizeType = ta.getInt(at, 0); break;
            case megler.S.TextView_textScaleX: mTextPaint.setTextScaleX(ta.getFloat(at, 1)); break;
            case megler.S.TextView_freezesText: mFreezesText = ta.getBoolean(at, false); break;
            case megler.S.TextView_textCursorDrawable: try { mCursorDrawable = ta.getDrawable(at); } catch (Exception e) {} break;
            }
        }
        ta.recycle();
        if (mAutoSizeType == AUTO_SIZE_TEXT_TYPE_UNIFORM) {
            TypedArray aa = c.obtainStyledAttributes(attrs, new int[] { android.R.attr.autoSizeStepGranularity, android.R.attr.autoSizePresetSizes, android.R.attr.autoSizeMinTextSize, android.R.attr.autoSizeMaxTextSize }, defStyleAttr, defStyleRes);
            float step = aa.getDimension(0, -1), min = aa.getDimension(2, -1), max = aa.getDimension(3, -1);
            int presets = aa.getResourceId(1, 0);
            aa.recycle();
            int[] ps = null;
            if (presets != 0) {
                TypedArray pa = getResources().obtainTypedArray(presets);
                ps = new int[pa.length()];
                for (int i = 0; i < ps.length; i++) ps[i] = pa.getDimensionPixelSize(i, -1);
                pa.recycle();
            }
            if (ps != null && ps.length > 0) setAutoSizePresetsPx(ps); else setAutoSizeRangePx(min, max, step);
        }
        if (family != null || typefaceIndex >= 0 || styleIndex >= 0 || weight >= 0) setTypefaceFromAttrs(family, typefaceIndex, styleIndex >= 0 ? styleIndex : (mTextPaint.getTypeface() != null ? mTextPaint.getTypeface().getStyle() : 0), weight);
        if (ds != null) dl = ds;
        if (de != null) dr = de;
        if (dl != null || dt != null || dr != null || db != null) setCompoundDrawablesWithIntrinsicBounds(dl, dt, dr, db);
        if (password && inputType == EditorInfo.TYPE_NULL) inputType = EditorInfo.TYPE_CLASS_TEXT | EditorInfo.TYPE_TEXT_VARIATION_PASSWORD;
        if (phone && inputType == EditorInfo.TYPE_NULL) inputType = EditorInfo.TYPE_CLASS_PHONE;
        if (hasNumeric && inputType == EditorInfo.TYPE_NULL) inputType = EditorInfo.TYPE_CLASS_NUMBER | ((numeric & 2) != 0 ? EditorInfo.TYPE_NUMBER_FLAG_SIGNED : 0) | ((numeric & 4) != 0 ? EditorInfo.TYPE_NUMBER_FLAG_DECIMAL : 0);
        if (editable && inputType == EditorInfo.TYPE_NULL) inputType = EditorInfo.TYPE_CLASS_TEXT;
        BufferType bt = BufferType.NORMAL;
        if (inputType != EditorInfo.TYPE_NULL || getDefaultEditable()) {
            mInputType = inputType != EditorInfo.TYPE_NULL ? inputType : EditorInfo.TYPE_CLASS_TEXT;
            if (digits != null) mKeyListener = DigitsKeyListener.getInstance(digits);
            else if ((mInputType & EditorInfo.TYPE_MASK_CLASS) == EditorInfo.TYPE_CLASS_NUMBER) mKeyListener = DigitsKeyListener.getInstance((mInputType & EditorInfo.TYPE_NUMBER_FLAG_SIGNED) != 0, (mInputType & EditorInfo.TYPE_NUMBER_FLAG_DECIMAL) != 0);
            else if ((mInputType & EditorInfo.TYPE_MASK_CLASS) == EditorInfo.TYPE_CLASS_PHONE) mKeyListener = DialerKeyListener.getInstance();
            else mKeyListener = TextKeyListener.getInstance();
            bt = BufferType.EDITABLE;
            if (getDefaultMovementMethod() != null) mMovement = getDefaultMovementMethod();
            if ((mInputType & EditorInfo.TYPE_TEXT_FLAG_MULTI_LINE) == 0 && (mInputType & EditorInfo.TYPE_MASK_CLASS) == EditorInfo.TYPE_CLASS_TEXT) singleLine = singleLine || false;
            if (isPasswordInputType(mInputType)) mTransformation = PasswordTransformationMethod.getInstance();
            if ((mInputType & EditorInfo.TYPE_MASK_CLASS) != EditorInfo.TYPE_CLASS_TEXT || (mInputType & EditorInfo.TYPE_TEXT_FLAG_MULTI_LINE) == 0) { if (lines < 0 && maxLines < 0 && (mInputType & EditorInfo.TYPE_TEXT_FLAG_MULTI_LINE) == 0) singleLine = true; }
        } else if (mTextIsSelectable) { bt = BufferType.SPANNABLE; mMovement = ArrowKeyMovementMethod.getInstance(); }
        if (mAutoLinkMask != 0) bt = bt == BufferType.EDITABLE ? bt : BufferType.SPANNABLE;
        // textAllCaps from the layout or style: as Android, an all-caps transformation unless one is set already (password)
        if (mAllCaps && mTransformation == null) mTransformation = new AllCapsTransformation();
        if (singleLine) applySingleLine(true, mTransformation == null);
        if (lines >= 0) setLines(lines);
        else { if (maxLines >= 0) setMaxLines(maxLines); if (minLines >= 0) setMinLines(minLines); }
        if (ems >= 0) setEms(ems); else { if (maxEms >= 0) setMaxEms(maxEms); if (minEms >= 0) setMinEms(minEms); }
        if (ellipsize >= 1 && ellipsize <= 4) mEllipsize = new TextUtils.TruncateAt[] { null, TextUtils.TruncateAt.START, TextUtils.TruncateAt.MIDDLE, TextUtils.TruncateAt.END, TextUtils.TruncateAt.MARQUEE }[ellipsize];
        if (maxLength >= 0) mFilters = new InputFilter[] { new InputFilter.LengthFilter(maxLength) };
        if (mShadowRadius > 0) mTextPaint.setShadowLayer(mShadowRadius, mShadowDx, mShadowDy, mShadowColor);
        if (mTextColor == null) mTextColor = ColorStateList.valueOf(0xFF000000);
        setText(text, bt);
        if (hint != null) setHint(hint);
        updateTextColors();
        if (bt == BufferType.EDITABLE || mTextIsSelectable) { setFocusable(true); setFocusableInTouchMode(true); setClickable(true); setLongClickable(true); }
    }
    private void setTypefaceFromAttrs(String family, int typefaceIndex, int style, int weight) {
        Typeface tf = null;
        if (family != null) tf = Typeface.create(family, style);
        else if (typefaceIndex == 1) tf = Typeface.SANS_SERIF; else if (typefaceIndex == 2) tf = Typeface.SERIF; else if (typefaceIndex == 3) tf = Typeface.MONOSPACE;
        if (weight >= 0) tf = Typeface.create(tf != null ? tf : mTextPaint.getTypeface(), weight, (style & Typeface.ITALIC) != 0);
        setTypeface(tf, style);
    }

    // ---- appearance
    public void setTextAppearance(int resId) { setTextAppearance(getContext(), resId); }
    @Deprecated public void setTextAppearance(Context c, int resId) { applyTextAppearance(c, resId); }
    private void applyTextAppearance(Context c, int resId) {
        TypedArray a = c.obtainStyledAttributes(resId, megler.S.TextAppearance);
        ColorStateList col = a.getColorStateList(megler.S.TextAppearance_textColor);
        if (col != null) mTextColor = col;
        ColorStateList hint = a.getColorStateList(megler.S.TextAppearance_textColorHint);
        if (hint != null) mHintTextColor = hint;
        ColorStateList link = a.getColorStateList(megler.S.TextAppearance_textColorLink);
        if (link != null) mLinkTextColor = link;
        int size = a.getDimensionPixelSize(megler.S.TextAppearance_textSize, 0);
        if (size != 0) setRawTextSize(size);
        String family = a.getString(megler.S.TextAppearance_fontFamily);
        Typeface font = null;
        try { if (a.peekValue(megler.S.TextAppearance_fontFamily) != null && a.peekValue(megler.S.TextAppearance_fontFamily).resourceId != 0) font = a.getFont(megler.S.TextAppearance_fontFamily); } catch (Exception e) {}
        int tfi = a.getInt(megler.S.TextAppearance_typeface, -1), st = a.getInt(megler.S.TextAppearance_textStyle, -1), w = a.getInt(megler.S.TextAppearance_textFontWeight, -1);
        if (font != null) mTextPaint.setTypeface(font);
        else if (family != null || tfi >= 0 || st >= 0 || w >= 0) setTypefaceFromAttrs(font == null ? family : null, tfi, st >= 0 ? st : 0, w);
        // As Android's applyTextAppearance: an appearance turns all caps on, and its textAllCaps="false" changes nothing.
        if (a.getBoolean(megler.S.TextAppearance_textAllCaps, false)) setAllCaps(true);
        if (a.hasValue(megler.S.TextAppearance_letterSpacing)) setLetterSpacing(a.getFloat(megler.S.TextAppearance_letterSpacing, 0));
        if (a.hasValue(megler.S.TextAppearance_shadowColor)) { mShadowColor = a.getInt(megler.S.TextAppearance_shadowColor, 0); mShadowRadius = a.getFloat(megler.S.TextAppearance_shadowRadius, 0); mShadowDx = a.getFloat(megler.S.TextAppearance_shadowDx, 0); mShadowDy = a.getFloat(megler.S.TextAppearance_shadowDy, 0); if (mShadowRadius > 0) mTextPaint.setShadowLayer(mShadowRadius, mShadowDx, mShadowDy, mShadowColor); }
        int hl = a.getColor(megler.S.TextAppearance_textColorHighlight, 0);
        if (hl != 0) mHighlightColor = hl;
        a.recycle();
        updateTextColors();
        relayout();
    }
    public void setTextSize(float size) { setTextSize(TypedValue.COMPLEX_UNIT_SP, size); }
    public void setTextSize(int unit, float size) { setRawTextSize(TypedValue.applyDimension(unit, size, getResources().getDisplayMetrics())); }
    private void setRawTextSize(float size) { if (size != mTextPaint.getTextSize()) { mTextPaint.setTextSize(size); relayout(); } }
    public float getTextSize() { return mTextPaint.getTextSize(); }
    public int getTextSizeUnit() { return TypedValue.COMPLEX_UNIT_PX; }
    public float getTextScaleX() { return mTextPaint.getTextScaleX(); }
    public void setTextScaleX(float s) { mTextPaint.setTextScaleX(s); relayout(); }
    public void setTypeface(Typeface tf) { if (mTextPaint.getTypeface() != tf) { mTextPaint.setTypeface(tf); relayout(); } }
    public void setTypeface(Typeface tf, int style) {
        if (style > 0) {
            tf = tf == null ? Typeface.defaultFromStyle(style) : Typeface.create(tf, style);
            setTypeface(tf);
            int need = style & ~(tf != null ? tf.getStyle() : 0);
            mTextPaint.setFakeBoldText((need & Typeface.BOLD) != 0);
            mTextPaint.setTextSkewX((need & Typeface.ITALIC) != 0 ? -0.25f : 0);
        } else { mTextPaint.setFakeBoldText(false); mTextPaint.setTextSkewX(0); setTypeface(tf); }
    }
    public Typeface getTypeface() { return mTextPaint.getTypeface(); }
    public void setLetterSpacing(float s) { mLetterSpacing = s; mTextPaint.setLetterSpacing(s); relayout(); }
    public float getLetterSpacing() { return mLetterSpacing; }
    public void setFontFeatureSettings(String s) { mTextPaint.setFontFeatureSettings(s); }
    public String getFontFeatureSettings() { return mTextPaint.getFontFeatureSettings(); }
    public boolean setFontVariationSettings(String s) { return mTextPaint.setFontVariationSettings(s); }
    public String getFontVariationSettings() { return mTextPaint.getFontVariationSettings(); }
    public void setElegantTextHeight(boolean b) {}
    public boolean isElegantTextHeight() { return false; }
    public void setFallbackLineSpacing(boolean b) {}
    public boolean isFallbackLineSpacing() { return false; }
    public void setTextColor(int c) { mTextColor = ColorStateList.valueOf(c); updateTextColors(); }
    public void setTextColor(ColorStateList c) { if (c == null) throw new NullPointerException(); mTextColor = c; updateTextColors(); }
    public final ColorStateList getTextColors() { return mTextColor; }
    public final int getCurrentTextColor() { return mCurTextColor; }
    public final void setHintTextColor(int c) { mHintTextColor = ColorStateList.valueOf(c); updateTextColors(); }
    public final void setHintTextColor(ColorStateList c) { mHintTextColor = c; updateTextColors(); }
    public final ColorStateList getHintTextColors() { return mHintTextColor; }
    public final int getCurrentHintTextColor() { return mCurHintTextColor; }
    public final void setLinkTextColor(int c) { mLinkTextColor = ColorStateList.valueOf(c); updateTextColors(); }
    public final void setLinkTextColor(ColorStateList c) { mLinkTextColor = c; updateTextColors(); }
    public final ColorStateList getLinkTextColors() { return mLinkTextColor; }
    public void setHighlightColor(int c) { mHighlightColor = c; invalidate(); }
    public int getHighlightColor() { return mHighlightColor; }
    public void setTextCursorDrawable(Drawable d) { mCursorDrawable = d; invalidate(); }
    public void setTextCursorDrawable(int r) { setTextCursorDrawable(r != 0 ? getContext().getDrawable(r) : null); }
    public Drawable getTextCursorDrawable() { if (mCursorDrawable == null) mCursorDrawable = meglerStandIn(2, 0); return mCursorDrawable; }
    /* The selection handles: what was set, else a stand-in made once (Android's come from the theme and are never null). */
    private Drawable mMeglerHandle, mMeglerHandleLeft, mMeglerHandleRight;
    public void setTextSelectHandle(Drawable d) { mMeglerHandle = d; }
    public void setTextSelectHandle(int r) { setTextSelectHandle(r != 0 ? getContext().getDrawable(r) : null); }
    public void setTextSelectHandleLeft(Drawable d) { mMeglerHandleLeft = d; }
    public void setTextSelectHandleRight(Drawable d) { mMeglerHandleRight = d; }
    public Drawable getTextSelectHandle() { if (mMeglerHandle == null) mMeglerHandle = meglerStandIn(22, 22); return mMeglerHandle; }
    public Drawable getTextSelectHandleLeft() { if (mMeglerHandleLeft == null) mMeglerHandleLeft = meglerStandIn(22, 22); return mMeglerHandleLeft; }
    public Drawable getTextSelectHandleRight() { if (mMeglerHandleRight == null) mMeglerHandleRight = meglerStandIn(22, 22); return mMeglerHandleRight; }
    /** A drawable of width x height dp (0: as tall as it is drawn) in the text's colour, for a cursor or a handle the theme did not give. */
    private Drawable meglerStandIn(int widthDp, int heightDp) {
        float dp = getResources().getDisplayMetrics().density;
        android.graphics.drawable.GradientDrawable g = new android.graphics.drawable.GradientDrawable();
        g.setColor(getCurrentTextColor());
        g.setSize(Math.round(widthDp * dp), heightDp > 0 ? Math.round(heightDp * dp) : -1);
        return g;
    }
    public void setShadowLayer(float radius, float dx, float dy, int color) { mShadowRadius = radius; mShadowDx = dx; mShadowDy = dy; mShadowColor = color; mTextPaint.setShadowLayer(radius, dx, dy, color); invalidate(); }
    public float getShadowRadius() { return mShadowRadius; } public float getShadowDx() { return mShadowDx; } public float getShadowDy() { return mShadowDy; } public int getShadowColor() { return mShadowColor; }
    public TextPaint getPaint() { return mTextPaint; }
    public void setPaintFlags(int f) { if (mTextPaint.getFlags() != f) { mTextPaint.setFlags(f); relayout(); } }
    public int getPaintFlags() { return mTextPaint.getFlags(); }
    /*
     * Through setTransformationMethod, as Android's: the text is set again only when the transformation changes. It was set
     * again every time, with the cursor put back at the start: setTextAppearance called setAllCaps(false) for an appearance
     * with textAllCaps="false" (AppCompat's calls it for its own textAllCaps too), and the Google app's Gemini field
     * (17.6.63) sets its text appearance after every character typed, so the next character went in before the others.
     */
    public void setAllCaps(boolean caps) {
        mAllCaps = caps;
        TransformationMethod m = mTransformation;
        if (caps && m == null) m = new AllCapsTransformation();
        else if (!caps && m instanceof AllCapsTransformation) m = null;
        setTransformationMethod(m);
    }
    public boolean isAllCaps() { return mAllCaps; }
    private static final class AllCapsTransformation implements TransformationMethod {
        public CharSequence getTransformation(CharSequence s, View v) { if (s == null) return null; String up = s.toString().toUpperCase(Locale.getDefault()); if (s instanceof Spanned && up.length() == s.length()) { SpannableString ss = new SpannableString(up); TextUtils.copySpansFrom((Spanned) s, 0, s.length(), null, ss, 0); return ss; } return up; }
        public void onFocusChanged(View v, CharSequence s, boolean f, int d, Rect p) {}
    }
    @Override protected void drawableStateChanged() { super.drawableStateChanged(); updateTextColors(); for (Drawable d : mDrawables) if (d != null && d.isStateful()) d.setState(getDrawableState()); }
    private void updateTextColors() {
        boolean inval = false;
        int[] st = getDrawableState();
        int c = mTextColor.getColorForState(st, mTextColor.getDefaultColor());
        if (c != mCurTextColor) { mCurTextColor = c; inval = true; }
        if (mHintTextColor != null) { int h = mHintTextColor.getColorForState(st, mHintTextColor.getDefaultColor()); if (h != mCurHintTextColor) { mCurHintTextColor = h; inval = true; } }
        else { int h = (mCurTextColor & 0xFFFFFF) | (((mCurTextColor >>> 24) * 0x61 / 0xFF) << 24); if (h != mCurHintTextColor) { mCurHintTextColor = h; inval = true; } }
        if (mLinkTextColor != null) { int l = mLinkTextColor.getColorForState(st, 0); if (l != mTextPaint.linkColor) { mTextPaint.linkColor = l; inval = true; } }
        else if (mTextPaint.linkColor == 0) mTextPaint.linkColor = 0xFF1A73E8;
        if (inval) invalidate();
    }

    // ---- text
    public CharSequence getText() { return mText; }
    public int length() { return mText.length(); }
    public Editable getEditableText() { return mText instanceof Editable ? (Editable) mText : null; }
    public CharSequence getTransformed() { return mTransformed; }
    protected boolean getDefaultEditable() { return false; }
    protected MovementMethod getDefaultMovementMethod() { return null; }
    public final void setText(CharSequence text) { setText(text, mBufferType); }
    public final void setText(int resid) { setText(getContext().getResources().getText(resid)); }
    public final void setText(int resid, BufferType type) { setText(getContext().getResources().getText(resid), type); }
    public final void setText(char[] text, int start, int len) { setText(new String(text, start, len)); }
    public final void setTextKeepState(CharSequence text) { setTextKeepState(text, mBufferType); }
    public final void setTextKeepState(CharSequence text, BufferType type) {
        int s = getSelectionStart(), e = getSelectionEnd(), len = text == null ? 0 : text.length();
        setText(text, type);
        if ((s >= 0 || e >= 0) && mText instanceof Spannable) Selection.setSelection((Spannable) mText, Math.max(0, Math.min(s, len)), Math.max(0, Math.min(e, len)));
    }
    public void setText(CharSequence text, BufferType type) {
        if (text == null) text = "";
        if (!(text instanceof Spanned) && mAutoLinkMask != 0 && type == BufferType.NORMAL) type = BufferType.SPANNABLE;
        int oldLen = mText.length();
        sendBeforeTextChanged(mText, 0, oldLen, text.length());
        if (type == BufferType.EDITABLE || mKeyListener != null) {
            Editable t = Editable.Factory.getInstance().newEditable(text);
            if (mFilters.length > 0) { InputFilter[] f = mFilters; t.setFilters(new InputFilter[0]); CharSequence filtered = text; for (InputFilter fi : f) { CharSequence r = fi.filter(filtered, 0, filtered.length(), new SpannedString(""), 0, 0); if (r != null) filtered = r; } if (filtered != text) t = Editable.Factory.getInstance().newEditable(filtered); t.setFilters(f); }
            text = t;
            type = BufferType.EDITABLE;
        } else if (type == BufferType.SPANNABLE || mMovement != null) {
            text = Spannable.Factory.getInstance().newSpannable(text);
            type = BufferType.SPANNABLE;
        } else if (!(text instanceof Spanned)) {
            text = text.toString();
        }
        if (mAutoLinkMask != 0 && text instanceof Spannable && android.text.util.Linkify.addLinks((Spannable) text, mAutoLinkMask)) { if (mLinksClickable && mMovement == null) mMovement = LinkMovementMethod.getInstance(); }
        mBufferType = type;
        mText = text;
        if (text instanceof Spannable) {
            Spannable sp = (Spannable) text;
            // As Android's: the ChangeWatchers a text copied from another view's brought along are taken off, or that view
            // and its watchers would hear of this one's edits.
            for (ChangeWatcher w : sp.getSpans(0, sp.length(), ChangeWatcher.class)) sp.removeSpan(w);
            if (mChangeWatcher == null) mChangeWatcher = new ChangeWatcher();
            sp.setSpan(mChangeWatcher, 0, text.length(), Spanned.SPAN_INCLUSIVE_INCLUSIVE | (100 << Spanned.SPAN_PRIORITY_SHIFT));
            if (mMovement != null) { mMovement.initialize(this, sp); if (mText instanceof Editable && Selection.getSelectionStart(sp) < 0) Selection.setSelection(sp, text.length()); }
        }
        mTransformed = mTransformation == null ? text : mTransformation.getTransformation(text, this);
        if (mTransformed == null) mTransformed = text;
        relayoutText();
        sendOnTextChanged(text, 0, oldLen, text.length());
        onTextChanged(text, 0, oldLen, text.length());
        sendAfterTextChanged(text instanceof Editable ? (Editable) text : null);
        if (megler.InputMethods.focused() == this) megler.InputMethods.restart(this);
    }
    /**
     * Edits to an Editable buffer, as they happen: relayout and the watchers' callbacks. As Android's: the view's watchers
     * (addTextChangedListener) told of each, then the view's own onTextChanged; of an edit of a copy of the text too (the
     * copy has this watcher, as on Android), whose layout is not the view's.
     */
    private final class ChangeWatcher implements TextWatcher, SpanWatcher {
        public void beforeTextChanged(CharSequence s, int st, int c, int a) { sendBeforeTextChanged(s, st, c, a); }
        public void onTextChanged(CharSequence s, int st, int b, int c) {
            if (s == mText) {
                mTransformed = mTransformation == null ? mText : mTransformation.getTransformation(mText, TextView.this);
                relayoutText();
                mBlinkStart = android.os.SystemClock.uptimeMillis();
            }
            sendOnTextChanged(s, st, b, c);
            TextView.this.onTextChanged(s, st, b, c);
        }
        public void afterTextChanged(Editable s) { sendAfterTextChanged(s); }
        // A selection's end put on a text is told too, as Android's spanChange tells it (from -1): a text set or set again
        // has its cursor put at the start by the movement method, and a view that keeps its cursor as onSelectionChanged
        // says (the Google app's Gemini field) heard nothing of it.
        public void onSpanAdded(Spannable t, Object w, int s, int e) {
            if (w == Selection.SELECTION_END || w == Selection.SELECTION_START) {
                mBlinkStart = android.os.SystemClock.uptimeMillis(); invalidate();
                if (t == mText && (t.getSpanFlags(w) & Spanned.SPAN_INTERMEDIATE) == 0)
                    onSelectionChanged(w == Selection.SELECTION_START ? s : Selection.getSelectionStart(t), w == Selection.SELECTION_END ? s : Selection.getSelectionEnd(t));
            }
            else if (w instanceof android.text.style.UpdateAppearance) relayout();
        }
        public void onSpanRemoved(Spannable t, Object w, int s, int e) { if (w instanceof android.text.style.UpdateAppearance) relayout(); }
        public void onSpanChanged(Spannable t, Object w, int os, int oe, int ns, int ne) {
            if (w == Selection.SELECTION_END || w == Selection.SELECTION_START) {
                mBlinkStart = android.os.SystemClock.uptimeMillis(); invalidate();
                // As Android's spanChange: told once the change is whole, not of an intermediate one (Selection.setSelection's
                // start), with the end that moved where it now is.
                if ((t.getSpanFlags(w) & Spanned.SPAN_INTERMEDIATE) == 0)
                    onSelectionChanged(w == Selection.SELECTION_START ? ns : Selection.getSelectionStart(t), w == Selection.SELECTION_END ? ns : Selection.getSelectionEnd(t));
            }
            else if (w instanceof android.text.style.UpdateAppearance) relayout();
        }
    }
    protected void onTextChanged(CharSequence text, int start, int before, int after) {}
    protected void onSelectionChanged(int start, int end) {}
    public void addTextChangedListener(TextWatcher w) {
        if (mListeners == null) mListeners = new ArrayList<>();
        mListeners.add(w);
    }
    public void removeTextChangedListener(TextWatcher w) { if (mListeners != null) mListeners.remove(w); }
    private void sendBeforeTextChanged(CharSequence t, int s, int b, int a) { if (mListeners != null) for (TextWatcher w : new ArrayList<>(mListeners)) w.beforeTextChanged(t, s, b, a); }
    private void sendOnTextChanged(CharSequence t, int s, int b, int a) { if (mListeners != null) for (TextWatcher w : new ArrayList<>(mListeners)) w.onTextChanged(t, s, b, a); }
    private void sendAfterTextChanged(Editable e) { if (mListeners != null) for (TextWatcher w : new ArrayList<>(mListeners)) w.afterTextChanged(e != null ? e : new SpannableStringBuilder(mText)); }
    public void append(CharSequence text) { append(text, 0, text.length()); }
    public void append(CharSequence text, int start, int end) {
        if (!(mText instanceof Editable)) setText(mText, BufferType.EDITABLE);
        ((Editable) mText).append(text, start, end);
    }
    public CharSequence getHint() { return mHint; }
    public final void setHint(CharSequence hint) { mHint = hint; mHintLayout = null; if (mText.length() == 0) relayout(); invalidate(); }
    public final void setHint(int resid) { setHint(getContext().getResources().getText(resid)); }
    public void setError(CharSequence e) { mError = e; invalidate(); }
    public void setError(CharSequence e, Drawable icon) { setError(e); }
    public CharSequence getError() { return mError; }
    public final void setTransformationMethod(TransformationMethod m) { if (m == mTransformation) return; mTransformation = m; setText(mText, mBufferType); }
    public final TransformationMethod getTransformationMethod() { return mTransformation; }
    public final void setMovementMethod(MovementMethod m) {
        if (mMovement != m) {
            mMovement = m;
            if (m != null && !(mText instanceof Spannable)) setText(mText, BufferType.SPANNABLE);
            if (m != null && mText instanceof Spannable) m.initialize(this, (Spannable) mText);
            setFocusable(true); setClickable(true); setLongClickable(true);
        }
    }
    public final MovementMethod getMovementMethod() { return mMovement; }
    public final void setLinksClickable(boolean w) { mLinksClickable = w; }
    public final boolean getLinksClickable() { return mLinksClickable; }
    public final void setAutoLinkMask(int m) { mAutoLinkMask = m; }
    public final int getAutoLinkMask() { return mAutoLinkMask; }
    public android.text.style.URLSpan[] getUrls() { return mText instanceof Spanned ? ((Spanned) mText).getSpans(0, mText.length(), android.text.style.URLSpan.class) : new android.text.style.URLSpan[0]; }
    public void setKeyListener(KeyListener k) { mKeyListener = k; if (k != null && !(mText instanceof Editable)) setText(mText, BufferType.EDITABLE); if (k != null) { mInputType = k.getInputType(); setFocusable(true); setFocusableInTouchMode(true); } else mInputType = EditorInfo.TYPE_NULL; }
    public final KeyListener getKeyListener() { return mKeyListener; }
    public void setFilters(InputFilter[] f) { mFilters = f == null ? new InputFilter[0] : f; if (mText instanceof Editable) ((Editable) mText).setFilters(mFilters); }
    public InputFilter[] getFilters() { return mFilters; }
    /* Nothing changes when the view already is, or is not, selectable, as on Android (its Editor's flag is compared first):
       Viber's boxes of an activation code, EditTexts, are each told setTextIsSelectable(false), which left them neither
       focusable nor clickable -- a tap of one took no focus and brought no keyboard. */
    public void setTextIsSelectable(boolean s) { if (s == mTextIsSelectable) return; mTextIsSelectable = s; setFocusableInTouchMode(s); setFocusable(s); setClickable(s); setLongClickable(s); if (s) { setMovementMethod(ArrowKeyMovementMethod.getInstance()); setText(mText, BufferType.SPANNABLE); } }
    public boolean isTextSelectable() { return mTextIsSelectable; }
    public boolean isTextEditable() { return mText instanceof Editable && onCheckIsTextEditor() && isEnabled(); }
    public void setFreezesText(boolean f) { mFreezesText = f; }
    public boolean getFreezesText() { return mFreezesText; }
    public void setSpannableFactory(Spannable.Factory f) {}
    public void setEditableFactory(Editable.Factory f) {}

    // ---- selection
    public int getSelectionStart() { return Selection.getSelectionStart(mText); }
    public int getSelectionEnd() { return Selection.getSelectionEnd(mText); }
    public boolean hasSelection() { int s = getSelectionStart(), e = getSelectionEnd(); return s >= 0 && s != e; }
    public void setSelection(int start, int stop) { if (mText instanceof Spannable) Selection.setSelection((Spannable) mText, start, stop); else throw new IllegalStateException("not spannable"); }
    public void setSelection(int index) { setSelection(index, index); }
    public void selectAll() { if (mText instanceof Spannable) Selection.selectAll((Spannable) mText); }
    public void extendSelection(int index) { if (mText instanceof Spannable) Selection.extendSelection((Spannable) mText, index); }
    public void setSelectAllOnFocus(boolean s) { mSelectAllOnFocus = s; }
    public void setCursorVisible(boolean v) { mCursorVisible = v; invalidate(); }
    public boolean isCursorVisible() { return mCursorVisible; }
    public int getOffsetForPosition(float x, float y) {
        Layout l = currentLayout();
        if (l == null) return -1;
        int line = l.getLineForVertical((int) (y - getTotalPaddingTop() + getScrollY()));
        return l.getOffsetForHorizontal(line, x - getTotalPaddingLeft() + getScrollX());
    }

    // ---- lines and sizes
    public void setSingleLine() { setSingleLine(true); }
    public void setSingleLine(boolean s) { if (s) mInputType &= ~EditorInfo.TYPE_TEXT_FLAG_MULTI_LINE; else if ((mInputType & EditorInfo.TYPE_MASK_CLASS) == EditorInfo.TYPE_CLASS_TEXT) mInputType |= EditorInfo.TYPE_TEXT_FLAG_MULTI_LINE; applySingleLine(s, true); }
    private void applySingleLine(boolean single, boolean applyTransformation) {
        mSingleLine = single;
        if (single) { setLines(1); setHorizontallyScrolling(true); if (applyTransformation) setTransformationMethod(SingleLineTransformationMethod.getInstance()); }
        else { setMaxLines(Integer.MAX_VALUE); setMinLines(0); setHorizontallyScrolling(false); if (applyTransformation && mTransformation instanceof SingleLineTransformationMethod) setTransformationMethod(null); }
    }
    public boolean isSingleLine() { return mSingleLine; }
    public void setHorizontallyScrolling(boolean w) { mHorizontallyScrolling = w; relayout(); }
    public boolean isHorizontallyScrollable() { return mHorizontallyScrolling; }
    public void setLines(int n) { mMaxLines = mMinLines = n; mMaxMode = mMinMode = LINES; relayout(); }
    public void setMaxLines(int n) { mMaxLines = n; mMaxMode = LINES; relayout(); }
    public int getMaxLines() { return mMaxMode == LINES ? mMaxLines : -1; }
    public void setMinLines(int n) { mMinLines = n; mMinMode = LINES; relayout(); }
    public int getMinLines() { return mMinMode == LINES ? mMinLines : -1; }
    public void setMaxHeight(int px) { mMaximum = px; mMaxMode = PIXELS; relayout(); }
    public int getMaxHeight() { return mMaxMode == PIXELS ? mMaximum : -1; }
    public void setMinHeight(int px) { mMinimum = px; mMinMode = PIXELS; relayout(); }
    public int getMinHeight() { return mMinMode == PIXELS ? mMinimum : -1; }
    public void setHeight(int px) { mMaximum = mMinimum = px; mMaxMode = mMinMode = PIXELS; relayout(); }
    public void setMaxWidth(int px) { mMaxWidth = px; mMaxWidthMode = PIXELS; relayout(); }
    public int getMaxWidth() { return mMaxWidthMode == PIXELS ? mMaxWidth : -1; }
    public void setMinWidth(int px) { mMinWidth = px; mMinWidthMode = PIXELS; relayout(); }
    public int getMinWidth() { return mMinWidthMode == PIXELS ? mMinWidth : -1; }
    public void setWidth(int px) { mMaxWidth = mMinWidth = px; mMaxWidthMode = mMinWidthMode = PIXELS; relayout(); }
    public void setEms(int ems) { mMaxWidth = mMinWidth = ems; mMaxWidthMode = mMinWidthMode = EMS; relayout(); }
    public void setMaxEms(int ems) { mMaxWidth = ems; mMaxWidthMode = EMS; relayout(); }
    public void setMinEms(int ems) { mMinWidth = ems; mMinWidthMode = EMS; relayout(); }
    public int getMaxEms() { return mMaxWidthMode == EMS ? mMaxWidth : -1; }
    public int getMinEms() { return mMinWidthMode == EMS ? mMinWidth : -1; }
    public void setLineSpacing(float add, float mult) { mSpacingAdd = add; mSpacingMult = mult; relayout(); }
    public float getLineSpacingExtra() { return mSpacingAdd; }
    public float getLineSpacingMultiplier() { return mSpacingMult; }
    public void setLineHeight(int px) { mLineHeight = px; relayout(); }
    public void setLineHeight(int unit, float h) { setLineHeight((int) TypedValue.applyDimension(unit, h, getResources().getDisplayMetrics())); }
    public int getLineHeight() { return Math.round(mTextPaint.getFontMetricsInt(null) * mSpacingMult + mSpacingAdd); }
    public void setFirstBaselineToTopHeight(int h) {}
    public void setLastBaselineToBottomHeight(int h) {}
    public int getFirstBaselineToTopHeight() { return 0; }
    public int getLastBaselineToBottomHeight() { return 0; }
    public void setIncludeFontPadding(boolean p) { mIncludePad = p; relayout(); }
    public boolean getIncludeFontPadding() { return mIncludePad; }
    public void setEllipsize(TextUtils.TruncateAt w) { mEllipsize = w; relayout(); }
    public TextUtils.TruncateAt getEllipsize() { return mEllipsize; }
    public void setMarqueeRepeatLimit(int n) {}
    public void setBreakStrategy(int s) { mBreakStrategy = s; }
    public int getBreakStrategy() { return mBreakStrategy; }
    public void setHyphenationFrequency(int f) { mHyphenation = f; }
    public int getHyphenationFrequency() { return mHyphenation; }
    public void setJustificationMode(int m) { mJustification = m; }
    public int getJustificationMode() { return mJustification; }
    public void setLineBreakStyle(int s) {}
    public void setLineBreakWordStyle(int s) {}
    public void setTextLocale(Locale l) { mLocale = l; mTextPaint.setTextLocale(l); }
    public Locale getTextLocale() { return mLocale != null ? mLocale : Locale.getDefault(); }
    public void setTextLocales(android.os.LocaleList l) {}
    public void setAutoSizeTextTypeWithDefaults(int t) {
        mAutoSizeType = t;
        if (t == AUTO_SIZE_TEXT_TYPE_UNIFORM) setAutoSizeRangePx(-1, -1, -1); else { mAutoSizes = null; mAutoMin = mAutoMax = mAutoStep = -1; }
        relayout();
    }
    public void setAutoSizeTextTypeUniformWithConfiguration(int min, int max, int step, int unit) {
        android.util.DisplayMetrics dm = getResources().getDisplayMetrics();
        float mn = TypedValue.applyDimension(unit, min, dm), mx = TypedValue.applyDimension(unit, max, dm), st = TypedValue.applyDimension(unit, step, dm);
        if (mn <= 0 || mx <= mn || st <= 0) throw new IllegalArgumentException("invalid autosize configuration: " + min + ".." + max + " step " + step);
        mAutoSizeType = AUTO_SIZE_TEXT_TYPE_UNIFORM; setAutoSizeRangePx(mn, mx, st); relayout();
    }
    public void setAutoSizeTextTypeUniformWithPresetSizes(int[] sizes, int unit) {
        android.util.DisplayMetrics dm = getResources().getDisplayMetrics();
        int[] px = new int[sizes.length];
        for (int i = 0; i < sizes.length; i++) px[i] = Math.round(TypedValue.applyDimension(unit, sizes[i], dm));
        mAutoSizeType = AUTO_SIZE_TEXT_TYPE_UNIFORM; setAutoSizePresetsPx(px); relayout();
    }
    /* Android's defaults: 12sp to 112sp in 1px steps */
    private void setAutoSizeRangePx(float min, float max, float step) {
        android.util.DisplayMetrics dm = getResources().getDisplayMetrics();
        if (min <= 0) min = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 12, dm);
        if (max <= 0) max = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 112, dm);
        if (step <= 0) step = 1;
        if (max < min) max = min;
        mAutoMin = min; mAutoMax = max; mAutoStep = step;
        int n = (int) Math.floor((max - min) / step) + 1;
        mAutoSizes = new int[n];
        for (int i = 0; i < n; i++) mAutoSizes[i] = Math.round(min + i * step);
    }
    private void setAutoSizePresetsPx(int[] px) {
        java.util.TreeSet<Integer> set = new java.util.TreeSet<>();
        for (int v : px) if (v > 0) set.add(v);
        mAutoSizes = new int[set.size()]; int i = 0; for (int v : set) mAutoSizes[i++] = v;
        if (mAutoSizes.length > 0) { mAutoMin = mAutoSizes[0]; mAutoMax = mAutoSizes[mAutoSizes.length - 1]; mAutoStep = -1; }
    }
    /* the largest size whose layout fits the box (and the line limit), as TextView.findLargestTextSizeWhichFits */
    private void autoSizeText(int availW, int availH) {
        if (mAutoSizeType != AUTO_SIZE_TEXT_TYPE_UNIFORM || mAutoSizes == null || mAutoSizes.length == 0 || availW <= 0 || availH <= 0 || mTransformed == null) return;
        float orig = mTextPaint.getTextSize();
        int lo = 0, hi = mAutoSizes.length - 1, best = 0;
        while (lo <= hi) {
            int mid = (lo + hi) >>> 1;
            mTextPaint.setTextSize(mAutoSizes[mid]);
            if (fits(availW, availH)) { best = mid; lo = mid + 1; } else hi = mid - 1;
        }
        float size = mAutoSizes[best];
        mTextPaint.setTextSize(size);
        if (size != orig || mLayout == null || mLayout.getWidth() != availW) { makeTextLayout(availW); mHintLayout = null; }
    }
    private boolean fits(int availW, int availH) {
        CharSequence t = mTransformed;
        Layout l = StaticLayout.Builder.obtain(t, 0, t.length(), mTextPaint, availW).setAlignment(alignment()).setLineSpacing(mSpacingAdd, mSpacingMult).setIncludePad(mIncludePad).build();
        int max = mMaxMode == LINES ? mMaxLines : -1;
        if (max != -1 && max != Integer.MAX_VALUE && (l.getLineCount() > max || l.getLineEnd(l.getLineCount() - 1) != t.length())) return false;
        if (max == 1 && Layout.getDesiredWidth(t, mTextPaint) > availW) return false;
        return l.getHeight() <= availH;
    }
    public int getAutoSizeTextType() { return mAutoSizeType; }
    public void setGravity(int g) {
        if ((g & Gravity.RELATIVE_HORIZONTAL_GRAVITY_MASK) == 0) g |= Gravity.START;
        if ((g & Gravity.VERTICAL_GRAVITY_MASK) == 0) g |= Gravity.TOP;
        if (g != mGravity) { mGravity = g; relayout(); }
    }
    public int getGravity() { return mGravity; }
    public final Layout getLayout() { return currentLayout(); }
    public final Layout getHintLayout() { return mHintLayout; }
    public int getLineCount() { Layout l = currentLayout(); return l != null ? l.getLineCount() : 0; }
    public int getLineBounds(int line, Rect bounds) { Layout l = currentLayout(); if (l == null) { if (bounds != null) bounds.set(0, 0, 0, 0); return 0; } int b = l.getLineBounds(line, bounds); int dx = getTotalPaddingLeft(), dy = getTotalPaddingTop() + verticalOffset(); if (bounds != null) bounds.offset(dx, dy); return b + dy; }
    @Override public int getBaseline() { Layout l = currentLayout(); if (l == null) return super.getBaseline(); return getExtendedPaddingTop() + verticalOffset() + l.getLineBaseline(0); }

    // ---- compound drawables
    public void setCompoundDrawables(Drawable l, Drawable t, Drawable r, Drawable b) {
        Drawable[] d = { l, t, r, b };
        for (Drawable o : mDrawables) if (o != null) o.setCallback(null);
        for (Drawable x : d) if (x != null) { x.setCallback(this); if (x.isStateful()) x.setState(getDrawableState()); if (mDrawableTint != null) x.setTintList(mDrawableTint); }
        mDrawables = d;
        relayout();
    }
    public void setCompoundDrawablesWithIntrinsicBounds(Drawable l, Drawable t, Drawable r, Drawable b) {
        for (Drawable d : new Drawable[] { l, t, r, b }) if (d != null) d.setBounds(0, 0, d.getIntrinsicWidth(), d.getIntrinsicHeight());
        setCompoundDrawables(l, t, r, b);
    }
    public void setCompoundDrawablesWithIntrinsicBounds(int l, int t, int r, int b) {
        Context c = getContext();
        setCompoundDrawablesWithIntrinsicBounds(l != 0 ? c.getDrawable(l) : null, t != 0 ? c.getDrawable(t) : null, r != 0 ? c.getDrawable(r) : null, b != 0 ? c.getDrawable(b) : null);
    }
    public void setCompoundDrawablesRelative(Drawable s, Drawable t, Drawable e, Drawable b) { setCompoundDrawables(s, t, e, b); }
    public void setCompoundDrawablesRelativeWithIntrinsicBounds(Drawable s, Drawable t, Drawable e, Drawable b) { setCompoundDrawablesWithIntrinsicBounds(s, t, e, b); }
    public void setCompoundDrawablesRelativeWithIntrinsicBounds(int s, int t, int e, int b) { setCompoundDrawablesWithIntrinsicBounds(s, t, e, b); }
    public Drawable[] getCompoundDrawables() { return mDrawables.clone(); }
    public Drawable[] getCompoundDrawablesRelative() { return mDrawables.clone(); }
    public void setCompoundDrawablePadding(int p) { mDrawablePadding = p; relayout(); }
    public int getCompoundDrawablePadding() { return mDrawablePadding; }
    public void setCompoundDrawableTintList(ColorStateList t) { mDrawableTint = t; for (Drawable d : mDrawables) if (d != null) d.setTintList(t); invalidate(); }
    public ColorStateList getCompoundDrawableTintList() { return mDrawableTint; }
    public void setCompoundDrawableTintMode(PorterDuff.Mode m) { mDrawableTintMode = m; for (Drawable d : mDrawables) if (d != null) d.setTintMode(m); }
    public PorterDuff.Mode getCompoundDrawableTintMode() { return mDrawableTintMode; }
    /* called from View's constructor too (a tinted background invalidates itself) before this class's fields are set */
    @Override protected boolean verifyDrawable(Drawable who) { if (mDrawables != null) for (Drawable d : mDrawables) if (d == who) return true; return super.verifyDrawable(who); }
    private int dw(int i) { Drawable d = mDrawables[i]; return d == null ? 0 : d.getBounds().width(); }
    private int dh(int i) { Drawable d = mDrawables[i]; return d == null ? 0 : d.getBounds().height(); }
    public int getCompoundPaddingLeft() { return getPaddingLeft() + (mDrawables[0] != null ? dw(0) + mDrawablePadding : 0); }
    public int getCompoundPaddingRight() { return getPaddingRight() + (mDrawables[2] != null ? dw(2) + mDrawablePadding : 0); }
    public int getCompoundPaddingTop() { return getPaddingTop() + (mDrawables[1] != null ? dh(1) + mDrawablePadding : 0); }
    public int getCompoundPaddingBottom() { return getPaddingBottom() + (mDrawables[3] != null ? dh(3) + mDrawablePadding : 0); }
    public int getCompoundPaddingStart() { return getCompoundPaddingLeft(); }
    public int getCompoundPaddingEnd() { return getCompoundPaddingRight(); }
    public int getExtendedPaddingTop() { return getCompoundPaddingTop(); }
    public int getExtendedPaddingBottom() { return getCompoundPaddingBottom(); }
    public int getTotalPaddingLeft() { return getCompoundPaddingLeft(); }
    public int getTotalPaddingRight() { return getCompoundPaddingRight(); }
    public int getTotalPaddingStart() { return getCompoundPaddingLeft(); }
    public int getTotalPaddingEnd() { return getCompoundPaddingRight(); }
    public int getTotalPaddingTop() { return getExtendedPaddingTop() + verticalOffset(); }
    public int getTotalPaddingBottom() { return getExtendedPaddingBottom() + bottomVerticalOffset(); }

    // ---- layout
    private void relayout() { mLayoutDirty = true; mLayoutDirtyOther = true; mHintLayout = null; requestLayout(); invalidate(); }
    /** The text changed (an edit, a text set): its layout is made again when it is asked for (currentLayout()), else at the next measure. */
    private void relayoutText() { mLayoutDirty = true; mLayoutStale = true; mHintLayout = null; requestLayout(); invalidate(); }
    /**
     * The layout of the text as it is now, as Android's is between two measures: made again at the width it was made for
     * where the text changed since (an EditText's DynamicLayout reflows within the edit, before the watchers hear of it;
     * setText makes a new one at once where the view's width is fixed). The next measure leaves it be unless something
     * besides the text asks for another, or the width is another.
     */
    private Layout currentLayout() {
        if (mLayoutStale && mLayout != null && mLayoutWidth >= 0) {
            mLayout = makeLayout(mTransformed, mLayoutWidth, false);
            mLayoutStale = false;
            if (!mLayoutDirtyOther) mLayoutDirty = false;
        }
        return mLayout;
    }
    /** The text's layout made for this width: what the next measure would make, and what currentLayout() makes again. */
    private void makeTextLayout(int width) {
        mLayout = makeLayout(mTransformed, width, false);
        mLayoutWidth = width;
        mLayoutDirty = mLayoutStale = mLayoutDirtyOther = false;
    }
    /** How the layout is ellipsized: as Android's makeNewLayout (shouldEllipsize), never while the text is editable (it has a
        key listener) -- Chrome's address bar asks END of an EditText -- and a marquee as an end ellipsis. */
    private TextUtils.TruncateAt ellipsized() {
        if (mEllipsize == null || mKeyListener != null) return null;
        return mEllipsize == TextUtils.TruncateAt.MARQUEE ? TextUtils.TruncateAt.END : mEllipsize;
    }
    private int desiredWidth(CharSequence t) { return t == null ? 0 : (int) Math.ceil(Layout.getDesiredWidth(t, mTextPaint)); }
    private Layout makeLayout(CharSequence text, int width, boolean hint) {
        if (width < 0) width = 0;
        int max = mMaxMode == LINES ? mMaxLines : Integer.MAX_VALUE;
        TextUtils.TruncateAt ell = ellipsized();
        Layout.Alignment align = alignment();
        float add = mSpacingAdd, mult = mSpacingMult;
        if (mLineHeight > 0) { int fh = mTextPaint.getFontMetricsInt(null); add = mLineHeight - fh; mult = 1; }
        boolean single = mSingleLine || max == 1;
        // A view that scrolls horizontally is laid out as wide as its text whether it has one line or more, as Android's
        // makeNewLayout does (VERY_WIDE): Chrome 158's address bar is a field of up to 5 lines (setSingleLine(false),
        // setMaxLines) that scrolls horizontally while it shows the page's address, and a long address took two lines here.
        int w = mHorizontallyScrolling && ell == null ? Math.max(width, desiredWidth(text)) : width;
        StaticLayout.Builder b = StaticLayout.Builder.obtain(text, 0, text.length(), mTextPaint, Math.max(0, w)).setAlignment(align).setLineSpacing(add, mult).setIncludePad(mIncludePad);
        if (ell != null && (single || max < Integer.MAX_VALUE)) b.setEllipsize(ell).setEllipsizedWidth(width).setMaxLines(max);
        else if (max < Integer.MAX_VALUE) b.setMaxLines(max);
        return b.build();
    }
    private Layout.Alignment alignment() {
        int ta = getTextAlignment();
        if (ta == TEXT_ALIGNMENT_CENTER) return Layout.Alignment.ALIGN_CENTER;
        if (ta == TEXT_ALIGNMENT_TEXT_END || ta == TEXT_ALIGNMENT_VIEW_END) return Layout.Alignment.ALIGN_OPPOSITE;
        if (ta == TEXT_ALIGNMENT_TEXT_START || ta == TEXT_ALIGNMENT_VIEW_START) return Layout.Alignment.ALIGN_NORMAL;
        int h = Gravity.getAbsoluteGravity(mGravity, 0) & Gravity.HORIZONTAL_GRAVITY_MASK;
        return h == Gravity.CENTER_HORIZONTAL ? Layout.Alignment.ALIGN_CENTER : h == Gravity.RIGHT ? Layout.Alignment.ALIGN_OPPOSITE : Layout.Alignment.ALIGN_NORMAL;
    }
    @Override protected void onMeasure(int ws, int hs) {
        int wm = MeasureSpec.getMode(ws), hm = MeasureSpec.getMode(hs), wsz = MeasureSpec.getSize(ws), hsz = MeasureSpec.getSize(hs);
        int padH = getCompoundPaddingLeft() + getCompoundPaddingRight(), padV = getCompoundPaddingTop() + getCompoundPaddingBottom();
        int width;
        if (wm == MeasureSpec.EXACTLY) width = wsz;
        else {
            int des = Math.max(desiredWidth(mTransformed), mHint != null && mText.length() == 0 ? desiredWidth(mHint) : 0);
            width = des + padH;
            if (mMaxWidthMode == EMS) width = Math.min(width, mMaxWidth * getLineHeight() + padH); else width = Math.min(width, mMaxWidth);
            if (mMinWidthMode == EMS) width = Math.max(width, mMinWidth * getLineHeight() + padH); else width = Math.max(width, mMinWidth);
            width = Math.max(width, getSuggestedMinimumWidth());
            if (mDrawables[1] != null) width = Math.max(width, dw(1) + getPaddingLeft() + getPaddingRight());
            if (mDrawables[3] != null) width = Math.max(width, dw(3) + getPaddingLeft() + getPaddingRight());
            if (wm == MeasureSpec.AT_MOST) width = Math.min(wsz, width);
        }
        int avail = width - padH;
        if (mLayoutDirty || mLayout == null || mLayout.getWidth() != avail && !(mHorizontallyScrolling && ellipsized() == null && mLayout.getWidth() >= avail)) {
            makeTextLayout(avail);
            mHintLayout = null;
        }
        if (mHint != null && mText.length() == 0 && (mHintLayout == null || mHintLayout.getWidth() != avail)) mHintLayout = makeLayout(mHint, avail, true);
        int height;
        if (hm == MeasureSpec.EXACTLY) height = hsz;
        else {
            Layout l = mText.length() == 0 && mHintLayout != null ? mHintLayout : mLayout;
            int lines = l.getLineCount();
            int h = l.getLineTop(lines);
            if (mMinMode == LINES && lines < mMinLines) h += (mMinLines - lines) * getLineHeight();
            if (mMaxMode == LINES && lines > mMaxLines) h = l.getLineTop(mMaxLines);
            height = h + padV;
            if (mMaxMode == PIXELS) height = Math.min(height, mMaximum);
            if (mMinMode == PIXELS) height = Math.max(height, mMinimum);
            height = Math.max(height, getSuggestedMinimumHeight());
            if (mDrawables[0] != null) height = Math.max(height, dh(0) + getPaddingTop() + getPaddingBottom());
            if (mDrawables[2] != null) height = Math.max(height, dh(2) + getPaddingTop() + getPaddingBottom());
            if (hm == MeasureSpec.AT_MOST) height = Math.min(hsz, height);
        }
        setMeasuredDimension(width, height);
        autoSizeText(width - padH, height - padV);
    }
    @Override protected void onSizeChanged(int w, int h, int ow, int oh) { super.onSizeChanged(w, h, ow, oh); }
    private int verticalOffset() {
        Layout l = mText.length() == 0 && mHintLayout != null ? mHintLayout : mLayout;
        if (l == null) return 0;
        int g = mGravity & Gravity.VERTICAL_GRAVITY_MASK;
        if (g == Gravity.TOP) return 0;
        int box = getMeasuredHeight() - getExtendedPaddingTop() - getExtendedPaddingBottom(), th = l.getHeight();
        if (th >= box) return 0;
        return g == Gravity.BOTTOM ? box - th : (box - th) >> 1;
    }
    private int bottomVerticalOffset() {
        Layout l = mText.length() == 0 && mHintLayout != null ? mHintLayout : mLayout;
        if (l == null) return 0;
        int g = mGravity & Gravity.VERTICAL_GRAVITY_MASK;
        if (g == Gravity.BOTTOM) return 0;
        int box = getMeasuredHeight() - getExtendedPaddingTop() - getExtendedPaddingBottom(), th = l.getHeight();
        if (th >= box) return 0;
        return g == Gravity.TOP ? box - th : (box - th) >> 1;
    }

    // ---- drawing
    @Override protected void onDraw(Canvas c) {
        int w = getWidth(), h = getHeight();
        int cl = getCompoundPaddingLeft(), cr = getCompoundPaddingRight(), ct = getExtendedPaddingTop(), cb = getExtendedPaddingBottom();
        int vspace = h - cb - ct, hspace = w - cr - cl;
        // compound drawables, centered on their side
        int sx = getScrollX(), sy = getScrollY();
        if (mDrawables[0] != null) { c.save(); c.translate(sx + getPaddingLeft(), sy + ct + (vspace - dh(0)) / 2); if (!meglerDrawCompoundStart(c, mDrawables[0])) mDrawables[0].draw(c); c.restore(); }
        if (mDrawables[2] != null) { c.save(); c.translate(sx + w - getPaddingRight() - dw(2), sy + ct + (vspace - dh(2)) / 2); mDrawables[2].draw(c); c.restore(); }
        if (mDrawables[1] != null) { c.save(); c.translate(sx + cl + (hspace - dw(1)) / 2, sy + getPaddingTop()); mDrawables[1].draw(c); c.restore(); }
        if (mDrawables[3] != null) { c.save(); c.translate(sx + cl + (hspace - dw(3)) / 2, sy + h - getPaddingBottom() - dh(3)); mDrawables[3].draw(c); c.restore(); }
        if (megler.NativeTextOverlay.hidesText(this)) return;
        if (mLayout == null || mLayoutDirty) { if (hspace > 0) makeTextLayout(hspace); else return; }
        Layout layout = mLayout;
        boolean hint = mText.length() == 0 && mHint != null;
        if (hint) { if (mHintLayout == null) mHintLayout = makeLayout(mHint, hspace, true); layout = mHintLayout; }
        mTextPaint.setColor(hint ? mCurHintTextColor : mCurTextColor);
        mTextPaint.drawableState = getDrawableState();
        c.save();
        int voffset = verticalOffset();
        /*
         * The clip as Android's onDraw makes it: from the view's top while it is not scrolled, to its bottom while it is
         * scrolled to the end, not the box inside the paddings. A field whose paddings are more than its height has its text
         * drawn in them on Android: VK's sign-in field, 48 px high with 28 above and below (its row's own paddings leave it
         * no more), showed no text and no hint.
         */
        int maxScrollY = mLayout.getHeight() - (h - getCompoundPaddingTop() - getCompoundPaddingBottom());
        c.clipRect(cl + sx, sy == 0 ? 0 : ct + sy, w - cr + sx, h + sy - (sy == maxScrollY ? 0 : cb));
        c.translate(cl, ct + voffset);
        // the selection, then the text, then the cursor
        int ss = getSelectionStart(), se = getSelectionEnd();
        boolean focusedEditor = isFocused() && (mText instanceof Editable || mTextIsSelectable);
        if (focusedEditor && ss >= 0 && ss != se) {
            Path sel = new Path();
            layout.getSelectionPath(ss, se, sel);
            mHighlightPaint.setColor(mHighlightColor);
            c.drawPath(sel, mHighlightPaint);
        }
        layout.draw(c);
        if (focusedEditor && mCursorVisible && ss >= 0 && ss == se && mText instanceof Editable) {
            long t = android.os.SystemClock.uptimeMillis() - mBlinkStart;
            if ((t % 1000) < 500) {
                int line = mLayout.getLineForOffset(ss);
                float x = mLayout.getPrimaryHorizontal(ss);
                int top = mLayout.getLineTop(line), bottom = mLayout.getLineBottom(line);
                mHighlightPaint.setColor(mCursorColor != null ? mCursorColor.getDefaultColor() : accentColor());
                float cw = Math.max(2, getResources().getDisplayMetrics().density * 2);
                c.drawRect(x - cw / 2, top, x + cw / 2, bottom, mHighlightPaint);
            }
            postInvalidateDelayed(500 - (t % 500));
        }
        c.restore();
        if (mError != null) {
            mHighlightPaint.setColor(0xFFD32F2F);
            c.drawRect(sx, sy + h - Math.max(2, getResources().getDisplayMetrics().density * 2), sx + w, sy + h, mHighlightPaint);
        }
    }
    boolean meglerDrawCompoundStart(Canvas c, Drawable drawable) { return false; }
    private int accentColor() {
        TypedValue v = new TypedValue();
        if (getContext().getTheme().resolveAttribute(android.R.attr.colorAccent, v, true) && v.type >= TypedValue.TYPE_FIRST_INT) return v.data;
        return 0xFF1A73E8;
    }
    public boolean onPreDraw() { return true; }

    // ---- editing
    @Override public boolean onCheckIsTextEditor() { return mInputType != EditorInfo.TYPE_NULL && mText instanceof Editable; }
    @Override public InputConnection onCreateInputConnection(EditorInfo out) {
        if (!onCheckIsTextEditor() || !isEnabled()) return null;
        out.inputType = getInputType();
        out.imeOptions = mImeOptions;
        out.privateImeOptions = mPrivateImeOptions;
        out.actionLabel = mImeActionLabel;
        out.actionId = mImeActionId;
        out.extras = mInputExtras;
        if ((out.imeOptions & EditorInfo.IME_MASK_ACTION) == EditorInfo.IME_ACTION_UNSPECIFIED) {
            View next = focusSearch(FOCUS_DOWN);
            out.imeOptions |= next != null && next != this && next.onCheckIsTextEditor() ? EditorInfo.IME_ACTION_NEXT : EditorInfo.IME_ACTION_DONE;
        }
        if (isMultiline()) out.imeOptions |= EditorInfo.IME_FLAG_NO_ENTER_ACTION;
        out.hintText = mHint;
        out.initialSelStart = getSelectionStart(); out.initialSelEnd = getSelectionEnd();
        out.initialCapsMode = getInputType() & (EditorInfo.TYPE_TEXT_FLAG_CAP_CHARACTERS | EditorInfo.TYPE_TEXT_FLAG_CAP_WORDS | EditorInfo.TYPE_TEXT_FLAG_CAP_SENTENCES);
        return new EditableInputConnection(this);
    }
    private boolean isMultiline() { return (mInputType & (EditorInfo.TYPE_MASK_CLASS | EditorInfo.TYPE_TEXT_FLAG_MULTI_LINE)) == (EditorInfo.TYPE_CLASS_TEXT | EditorInfo.TYPE_TEXT_FLAG_MULTI_LINE); }
    static final class EditableInputConnection extends BaseInputConnection {
        private final TextView mView;
        EditableInputConnection(TextView v) { super(v, true); mView = v; }
        @Override public Editable getEditable() { return mView.getEditableText(); }
        @Override public boolean performContextMenuAction(int id) { return mView.onTextContextMenuItem(id); }
        @Override public boolean performEditorAction(int action) { mView.onEditorAction(action); return true; }
        @Override public boolean commitText(CharSequence t, int pos) { if (mView.getEditableText() == null) return false; return super.commitText(t, pos); }
    }
    public void onEditorAction(int action) {
        if (mEditorAction != null && mEditorAction.onEditorAction(this, action, null)) return;
        if (action == EditorInfo.IME_ACTION_NEXT) { View v = focusSearch(FOCUS_FORWARD); if (v != null && v.requestFocus(FOCUS_FORWARD)) return; }
        if (action == EditorInfo.IME_ACTION_PREVIOUS) { View v = focusSearch(FOCUS_BACKWARD); if (v != null && v.requestFocus(FOCUS_BACKWARD)) return; }
        if (action == EditorInfo.IME_ACTION_DONE || action == EditorInfo.IME_ACTION_GO || action == EditorInfo.IME_ACTION_SEND || action == EditorInfo.IME_ACTION_SEARCH || action == EditorInfo.IME_ACTION_NEXT) {
            megler.InputMethods.hide(this);
            if (action != EditorInfo.IME_ACTION_DONE) {
                long t = android.os.SystemClock.uptimeMillis();
                // The Enter key the action stands for, as Android sends it: marked as an editor action's
                // (FLAG_EDITOR_ACTION), which onKeyDown never types into the text.
                int flags = KeyEvent.FLAG_SOFT_KEYBOARD | KeyEvent.FLAG_KEEP_TOUCH_MODE | KeyEvent.FLAG_EDITOR_ACTION;
                dispatchKeyEvent(new KeyEvent(t, t, KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_ENTER, 0, 0, android.view.KeyCharacterMap.VIRTUAL_KEYBOARD, 0, flags));
                dispatchKeyEvent(new KeyEvent(t, t, KeyEvent.ACTION_UP, KeyEvent.KEYCODE_ENTER, 0, 0, android.view.KeyCharacterMap.VIRTUAL_KEYBOARD, 0, flags));
            }
        }
    }
    public void setOnEditorActionListener(OnEditorActionListener l) { mEditorAction = l; }
    public void setInputType(int type) {
        mInputType = type;
        KeyListener before = mKeyListener;
        boolean multi = (type & (EditorInfo.TYPE_MASK_CLASS | EditorInfo.TYPE_TEXT_FLAG_MULTI_LINE)) == (EditorInfo.TYPE_CLASS_TEXT | EditorInfo.TYPE_TEXT_FLAG_MULTI_LINE);
        if (isPasswordInputType(type)) setTransformationMethod(PasswordTransformationMethod.getInstance());
        else if (mTransformation instanceof PasswordTransformationMethod) setTransformationMethod(null);
        if (type != EditorInfo.TYPE_NULL) {
            if ((type & EditorInfo.TYPE_MASK_CLASS) == EditorInfo.TYPE_CLASS_NUMBER) mKeyListener = DigitsKeyListener.getInstance((type & EditorInfo.TYPE_NUMBER_FLAG_SIGNED) != 0, (type & EditorInfo.TYPE_NUMBER_FLAG_DECIMAL) != 0);
            else if ((type & EditorInfo.TYPE_MASK_CLASS) == EditorInfo.TYPE_CLASS_PHONE) mKeyListener = DialerKeyListener.getInstance();
            else if (mKeyListener == null) mKeyListener = TextKeyListener.getInstance();
            // As Android's setKeyListenerOnly: the text made editable when the listener is another. An app's own setText that
            // sets the input type again (MAX's) gets the same listener and stops there; called each time, it never ended.
            if (mKeyListener != before && !(mText instanceof Editable)) setText(mText, BufferType.EDITABLE);
            if (!multi && !mSingleLine && (type & EditorInfo.TYPE_MASK_CLASS) != EditorInfo.TYPE_CLASS_TEXT) applySingleLine(true, false);
        }
        megler.InputMethods.restart(this);
    }
    public void setRawInputType(int type) { mInputType = type; }
    public int getInputType() { return mInputType; }
    private static boolean isPasswordInputType(int t) {
        int v = t & (EditorInfo.TYPE_MASK_CLASS | EditorInfo.TYPE_MASK_VARIATION);
        return v == (EditorInfo.TYPE_CLASS_TEXT | EditorInfo.TYPE_TEXT_VARIATION_PASSWORD) || v == (EditorInfo.TYPE_CLASS_TEXT | EditorInfo.TYPE_TEXT_VARIATION_WEB_PASSWORD) || v == (EditorInfo.TYPE_CLASS_NUMBER | EditorInfo.TYPE_NUMBER_VARIATION_PASSWORD);
    }
    public void setImeOptions(int o) { mImeOptions = o; }
    public int getImeOptions() { return mImeOptions; }
    public void setImeActionLabel(CharSequence l, int id) { mImeActionLabel = l; mImeActionId = id; }
    public CharSequence getImeActionLabel() { return mImeActionLabel; }
    public int getImeActionId() { return mImeActionId; }
    public void setPrivateImeOptions(String t) { mPrivateImeOptions = t; }
    public String getPrivateImeOptions() { return mPrivateImeOptions; }
    public Bundle getInputExtras(boolean create) { if (mInputExtras == null && create) mInputExtras = new Bundle(); return mInputExtras; }
    public void setImeHintLocales(android.os.LocaleList l) {}
    public void setShowSoftInputOnFocus(boolean s) {}
    public boolean getShowSoftInputOnFocus() { return true; }
    private static final java.util.concurrent.atomic.AtomicBoolean sLoggedActionModeCallback =
            new java.util.concurrent.atomic.AtomicBoolean();
    private ActionMode.Callback mCustomSelectionCallback, mCustomInsertionCallback;
    public void setCustomSelectionActionModeCallback(ActionMode.Callback cb) {
        mCustomSelectionCallback = cb;
        logActionModeCallback(cb);
    }
    public void setCustomInsertionActionModeCallback(ActionMode.Callback cb) {
        mCustomInsertionCallback = cb;
        logActionModeCallback(cb);
    }
    public ActionMode.Callback getCustomSelectionActionModeCallback() { return mCustomSelectionCallback; }
    public ActionMode.Callback getCustomInsertionActionModeCallback() { return mCustomInsertionCallback; }
    private static void logActionModeCallback(ActionMode.Callback cb) {
        if (cb != null && sLoggedActionModeCallback.compareAndSet(false, true))
            android.util.Log.i("Megler", "ACL text widget: retained a custom action mode callback");
    }
    public boolean isInputMethodTarget() { return megler.InputMethods.focused() == this; }
    public boolean didTouchFocusSelect() { return false; }
    public void beginBatchEdit() {}
    public void endBatchEdit() {}
    public void onBeginBatchEdit() {}
    public void onEndBatchEdit() {}
    public boolean onPrivateIMECommand(String a, Bundle d) { return false; }
    private android.content.ClipboardManager clipboard() {
        return (android.content.ClipboardManager) getContext().getSystemService(Context.CLIPBOARD_SERVICE);
    }
    public boolean canCopy() {
        return isEnabled() && hasSelection() && getSelectionEnd() >= 0
                && !(mTransformation instanceof PasswordTransformationMethod) && !isPasswordInputType(mInputType);
    }
    public boolean canCut() { return isTextEditable() && canCopy(); }
    public boolean canPaste() { return isTextEditable() && clipboard().hasText(); }
    public boolean canPasteAsPlainText() { return canPaste(); }
    public boolean canSelectAllText() {
        return isEnabled() && mText instanceof Spannable && mText.length() > 0
                && Math.abs(getSelectionEnd() - getSelectionStart()) != mText.length();
    }
    public boolean onTextContextMenuItem(int id) {
        int s = Math.max(0, Math.min(getSelectionStart(), getSelectionEnd()));
        int e = Math.max(0, Math.max(getSelectionStart(), getSelectionEnd()));
        if (id == android.R.id.selectAll && canSelectAllText()) {
            selectAll();
        } else if (id == android.R.id.copy && canCopy() || id == android.R.id.cut && canCut()) {
            clipboard().setPrimaryClip(android.content.ClipData.newPlainText(null, mText.subSequence(s, e).toString()));
            if (id == android.R.id.cut) ((Editable) mText).delete(s, e);
        } else if ((id == android.R.id.paste || id == android.R.id.pasteAsPlainText) && isTextEditable()) {
            CharSequence t = clipboard().getText();
            if (t == null || t.length() == 0) return false;
            // Collapse at the end first so the cursor follows the replacement.
            Selection.setSelection((Editable) mText, e);
            ((Editable) mText).replace(s, e, t.toString());
        } else return false;
        invalidate();
        return true;
    }
    @Override public boolean onKeyShortcut(int code, KeyEvent e) {
        if (e.hasModifiers(KeyEvent.META_CTRL_ON)) {
            switch (code) {
            case KeyEvent.KEYCODE_A: code = android.R.id.selectAll; break;
            case KeyEvent.KEYCODE_C: code = android.R.id.copy; break;
            case KeyEvent.KEYCODE_X: code = android.R.id.cut; break;
            case KeyEvent.KEYCODE_V: code = android.R.id.paste; break;
            default: return super.onKeyShortcut(code, e);
            }
            // Consume even an unavailable operation: an empty clipboard must never type "v".
            if (e.getAction() == KeyEvent.ACTION_DOWN) onTextContextMenuItem(code);
            return true;
        }
        return super.onKeyShortcut(code, e);
    }
    @Override public boolean onKeyDown(int code, KeyEvent e) {
        if (e.isCtrlPressed() && onKeyShortcut(code, e)) return true;
        if (code == KeyEvent.KEYCODE_COPY) return onTextContextMenuItem(android.R.id.copy);
        if (code == KeyEvent.KEYCODE_CUT) return onTextContextMenuItem(android.R.id.cut);
        if (code == KeyEvent.KEYCODE_PASTE) return onTextContextMenuItem(android.R.id.paste);
        boolean editorAction = (e.getFlags() & KeyEvent.FLAG_EDITOR_ACTION) != 0;
        if (code == KeyEvent.KEYCODE_ENTER && onCheckIsTextEditor() && (!isMultiline() || editorAction)) {
            if (mEditorAction != null && mEditorAction.onEditorAction(this, EditorInfo.IME_NULL, e)) return true;
            // The Enter an editor action stands for (onEditorAction) goes into no text, as on Android (TextView.doKeyDown),
            // and is no click unless the view has a click listener: a field of several lines whose Enter is Search searches
            // and takes no line end.
            if (editorAction && !hasOnClickListeners()) return true;
            return super.onKeyDown(code, e);
        }
        if (mKeyListener != null && mText instanceof Editable && mKeyListener.onKeyDown(this, (Editable) mText, code, e)) return true;
        if (mMovement != null && mText instanceof Spannable && mMovement.onKeyDown(this, (Spannable) mText, code, e)) return true;
        if (code == KeyEvent.KEYCODE_ENTER && isMultiline() && mText instanceof Editable) { int s = Math.max(0, getSelectionStart()), en = Math.max(0, getSelectionEnd()); Selection.setSelection((Editable) mText, Math.max(s, en)); ((Editable) mText).replace(Math.min(s, en), Math.max(s, en), "\n"); return true; }
        return super.onKeyDown(code, e);
    }
    @Override public boolean onKeyUp(int code, KeyEvent e) {
        if (mKeyListener != null && mText instanceof Editable && mKeyListener.onKeyUp(this, (Editable) mText, code, e)) return true;
        if (mMovement != null && mText instanceof Spannable && mMovement.onKeyUp(this, (Spannable) mText, code, e)) return true;
        return super.onKeyUp(code, e);
    }
    @Override protected void onFocusChanged(boolean focused, int dir, Rect prev) {
        super.onFocusChanged(focused, dir, prev);
        if (focused) {
            mBlinkStart = android.os.SystemClock.uptimeMillis();
            if (mText instanceof Spannable) {
                if (mSelectAllOnFocus) selectAll();
                else if (getSelectionStart() < 0) Selection.setSelection((Spannable) mText, mText.length());
                if (mMovement != null) mMovement.onTakeFocus(this, (Spannable) mText, dir);
            }
        }
        if (mTransformation != null) mTransformation.onFocusChanged(this, mText, focused, dir, prev);
        invalidate();
    }
    private boolean mTextLongPress;
    private float mDownX, mDownY;
    @Override public boolean onTouchEvent(MotionEvent e) {
        int a = e.getActionMasked();
        if (a == MotionEvent.ACTION_DOWN) {
            mTextLongPress = false;
            mDownX = e.getX();
            mDownY = e.getY();
        }
        boolean superResult = super.onTouchEvent(e);
        // ArrowKeyMovementMethod would otherwise collapse the selection on release.
        if (mTextLongPress && a == MotionEvent.ACTION_UP) return true;
        if ((mMovement != null || onCheckIsTextEditor()) && isEnabled() && mText instanceof Spannable && mLayout != null) {
            boolean handled = false;
            if (mMovement != null) handled |= mMovement.onTouchEvent(this, (Spannable) mText, e);
            if (a == MotionEvent.ACTION_UP && isFocused() && onCheckIsTextEditor()) {
                if (!(mMovement instanceof ArrowKeyMovementMethod)) { int off = getOffsetForPosition(e.getX(), e.getY()); if (off >= 0) Selection.setSelection((Spannable) mText, off); }
                mBlinkStart = android.os.SystemClock.uptimeMillis(); invalidate();   // the cursor shown at once, where it stays too
                megler.InputMethods.show(this);
                handled = true;
            }
            if (handled) return true;
        }
        return superResult;
    }
    @Override public boolean performClick() {
        boolean r = super.performClick();
        if (onCheckIsTextEditor()) { if (!isFocused()) requestFocus(); megler.InputMethods.show(this); }
        return r;
    }
    @Override public boolean performLongClick() {
        if (super.performLongClick()) return true;
        if (!isEnabled() || !(mText instanceof Spannable) || !(isTextEditable() || mTextIsSelectable)) return false;
        requestFocus();
        if (!hasSelection() && mText.length() > 0) {
            int offset = getOffsetForPosition(mDownX, mDownY);
            if (offset < 0) selectAll();
            else if (offset == mText.length() || Character.isWhitespace(mText.charAt(offset))) {
                Selection.setSelection((Spannable) mText, offset);
            } else {
                java.text.BreakIterator words = java.text.BreakIterator.getWordInstance();
                words.setText(mText.toString());
                Selection.setSelection((Spannable) mText, words.preceding(offset + 1), words.following(offset));
            }
        }
        invalidate();
        mTextLongPress = showTextMenu();
        if (mTextLongPress) performHapticFeedback(HapticFeedbackConstants.LONG_PRESS);
        return mTextLongPress;
    }
    private boolean showTextMenu() {
        PopupMenu popup = new PopupMenu(getContext(), this);
        Menu menu = popup.getMenu();
        if (canCut()) menu.add(0, android.R.id.cut, 0, android.R.string.cut);
        if (canCopy()) menu.add(0, android.R.id.copy, 0, android.R.string.copy);
        if (canPaste()) menu.add(0, android.R.id.paste, 0, android.R.string.paste);
        if (canSelectAllText()) menu.add(0, android.R.id.selectAll, 0, android.R.string.selectAll);
        if (menu.size() == 0) return false;
        popup.setOnMenuItemClickListener(item -> {
            boolean handled = onTextContextMenuItem(item.getItemId());
            if (handled && item.getItemId() == android.R.id.selectAll) post(this::showTextMenu);
            return handled;
        });
        popup.show();
        return true;
    }

    // ---- state
    @Override protected android.os.Parcelable onSaveInstanceState() {
        android.os.Parcelable s = super.onSaveInstanceState();
        if (!mFreezesText && !(mText instanceof Editable)) return s;
        SavedState ss = new SavedState(s);
        ss.text = mText.toString(); ss.selStart = getSelectionStart(); ss.selEnd = getSelectionEnd();
        return ss;
    }
    @Override protected void onRestoreInstanceState(android.os.Parcelable s) {
        if (!(s instanceof SavedState)) { super.onRestoreInstanceState(s); return; }
        SavedState ss = (SavedState) s;
        super.onRestoreInstanceState(ss.getSuperState());
        if (ss.text != null) setText(ss.text);
        if (ss.selStart >= 0 && mText instanceof Spannable) Selection.setSelection((Spannable) mText, Math.min(ss.selStart, mText.length()), Math.min(ss.selEnd, mText.length()));
    }
    @Override public CharSequence getAccessibilityClassName() { return TextView.class.getName(); }
    public static int getTextColor(Context c, TypedArray a, int def) { return def; }
    public void setRawTextSizeMegler(float s) { setRawTextSize(s); }
    public int getMarqueeRepeatLimit() { return 0; }
    public boolean bringPointIntoView(int offset) { return false; }
    public boolean moveCursorToVisibleOffset() { return false; }
    public void cancelLongPress() {}
    public void clearComposingText() {}
    public boolean isSuggestionsEnabled() { return false; }
    public void setTextClassifier(android.view.textclassifier.TextClassifier c) {}
    public android.view.textclassifier.TextClassifier getTextClassifier() { return android.view.textclassifier.TextClassifier.NO_OP; }
    /** The paint, the direction and the line breaking a text was measured with (PrecomputedText), taken as this view's. */
    public void setTextMetricsParams(android.text.PrecomputedText.Params p) {
        mTextPaint.set(p.getTextPaint());
        mLetterSpacing = mTextPaint.getLetterSpacing();
        mBreakStrategy = p.getBreakStrategy();
        mHyphenation = p.getHyphenationFrequency();
        relayout();
    }
    /** This view's, with a paint of its own: what a text measured for this view is made with. */
    public android.text.PrecomputedText.Params getTextMetricsParams() {
        return new android.text.PrecomputedText.Params.Builder(new TextPaint(mTextPaint)).setTextDirection(getTextDirectionHeuristic())
            .setBreakStrategy(mBreakStrategy).setHyphenationFrequency(mHyphenation).build();
    }
    public void setPrecomputedText(Object p) { setText(p instanceof CharSequence ? (CharSequence) p : String.valueOf(p)); }
    public float getLineSpacingExtraMegler() { return mSpacingAdd; }
    public void setEnabled(boolean e) { super.setEnabled(e); if (!e && megler.InputMethods.focused() == this) megler.InputMethods.hide(this); }
    public boolean extractText(ExtractedTextRequest r, ExtractedText out) { out.text = mText; out.selectionStart = getSelectionStart(); out.selectionEnd = getSelectionEnd(); return true; }
    public void setExtractedText(ExtractedText t) { setText(t.text); }
    public void setTextAppearanceMegler(int r) { setTextAppearance(r); }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    public static final long BORINGLAYOUT_FALLBACK_LINESPACING = 210923482L;
    public static final int PROCESS_TEXT_REQUEST_CODE = 100;
    public static final long STATICLAYOUT_FALLBACK_LINESPACING = 37756858L;
    public static android.text.BoringLayout.Metrics UNKNOWN_BORING;
    public static final long USE_BOUNDS_FOR_WIDTH = 63938206L;
    public static android.content.res.ColorStateList getTextColors(android.content.Context p0, android.content.res.TypedArray p1) { return null; }
    public static void preloadFontCache() {}
    public void addExtraDataToAccessibilityNodeInfo(android.view.accessibility.AccessibilityNodeInfo p0, java.lang.String p1, android.os.Bundle p2) {}
    public boolean bringPointIntoView(int p0, boolean p1) { return false; }
    public boolean canRedo() { return false; }
    public boolean canRequestAutofill() { return false; }
    public boolean canShare() { return false; }
    public boolean canUndo() { return false; }
    public void debug(int p0) {}
    protected void encodeProperties(android.view.ViewHierarchyEncoder p0) {}
    public int getAccessibilitySelectionEnd() { return 0; }
    public int getAccessibilitySelectionStart() { return 0; }
    public int getAutoSizeMaxTextSize() { return Math.round(mAutoMax); }
    public int getAutoSizeMinTextSize() { return Math.round(mAutoMin); }
    public int getAutoSizeStepGranularity() { return Math.round(mAutoStep); }
    public int[] getAutoSizeTextAvailableSizes() { return mAutoSizes != null ? mAutoSizes.clone() : new int[0]; }
    public java.lang.String[] getAutofillHints() { return null; }
    public android.view.autofill.AutofillValue getAutofillValue() { return null; }
    protected int getBottomPaddingOffset() { return 0; }
    public android.graphics.BlendMode getCompoundDrawableTintBlendMode() { return (android.graphics.BlendMode) megler.Fill.get(meglerFill, "CompoundDrawableTintBlendMode"); }
    public android.view.inputmethod.CursorAnchorInfo getCursorAnchorInfo(int p0, android.view.inputmethod.CursorAnchorInfo.Builder p1, android.graphics.Matrix p2) { return null; }
    protected int getFadeHeight(boolean p0) { return 0; }
    protected int getFadeTop(boolean p0) { return 0; }
    public void getFocusedRect(android.graphics.Rect p0) {}
    public int getFocusedSearchResultHighlightColor() { return (megler.Fill.get(meglerFill, "FocusedSearchResultHighlightColor") instanceof Integer ? (Integer) megler.Fill.get(meglerFill, "FocusedSearchResultHighlightColor") : 0); }
    public int getFocusedSearchResultIndex() { return (megler.Fill.get(meglerFill, "FocusedSearchResultIndex") instanceof Integer ? (Integer) megler.Fill.get(meglerFill, "FocusedSearchResultIndex") : 0); }
    public android.text.Highlights getHighlights() { return (android.text.Highlights) megler.Fill.get(meglerFill, "Highlights"); }
    public int getHorizontalOffsetForDrawables() { return 0; }
    public boolean getHorizontallyScrolling() { return false; }
    public android.os.LocaleList getImeHintLocales() { return null; }
    public java.lang.CharSequence getIterableTextForAccessibility() { return null; }
    protected float getLeftFadingEdgeStrength() { return 0f; }
    protected int getLeftPaddingOffset() { return 0; }
    public int getLineAtCoordinate(float p0) { return 0; }
    public int getLineBreakStyle() { return 0; }
    public int getLineBreakWordStyle() { return 0; }
    public android.graphics.Paint.FontMetrics getMinimumFontMetrics() { return (android.graphics.Paint.FontMetrics) megler.Fill.get(meglerFill, "MinimumFontMetrics"); }
    protected float getRightFadingEdgeStrength() { return 0f; }
    protected int getRightPaddingOffset() { return 0; }
    public float getScaledTextSize() { return 0f; }
    public int getSearchResultHighlightColor() { return (megler.Fill.get(meglerFill, "SearchResultHighlightColor") instanceof Integer ? (Integer) megler.Fill.get(meglerFill, "SearchResultHighlightColor") : 0); }
    public int[] getSearchResultHighlights() { return (int[]) megler.Fill.get(meglerFill, "SearchResultHighlights"); }
    public java.lang.String getSelectedText() { return null; }
    public void getSelection(int p0, int p1, android.text.Layout.SelectionRectangleConsumer p2) {}
    public boolean getShiftDrawingOffsetForStartOverhang() { return (megler.Fill.get(meglerFill, "ShiftDrawingOffsetForStartOverhang") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "ShiftDrawingOffsetForStartOverhang") : false); }
    public java.util.Locale getSpellCheckerLocale() { return null; }
    public android.view.inputmethod.TextBoundsInfo getTextBoundsInfo(android.graphics.RectF p0) { return null; }
    public android.text.TextDirectionHeuristic getTextDirectionHeuristic() { return android.text.TextDirectionHeuristics.FIRSTSTRONG_LTR; }
    public android.os.LocaleList getTextLocales() { return null; }
    public java.util.Locale getTextServicesLocale() { return null; }
    protected int getTopPaddingOffset() { return 0; }
    public int getTypefaceStyle() { return 0; }
    public boolean getUseBoundsForWidth() { return (megler.Fill.get(meglerFill, "UseBoundsForWidth") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "UseBoundsForWidth") : false); }
    public android.text.method.WordIterator getWordIterator() { return null; }
    public boolean handleBackInTextActionModeIfNeeded(android.view.KeyEvent p0) { return false; }
    public boolean handleClick(android.view.textclassifier.TextLinks.TextLinkSpan p0) { return false; }
    public void hideErrorIfUnchanged() {}
    public void hideFloatingToolbar(int p0) {}
    public void hideHint() {}
    public boolean isAccessibilitySelectionExtendable() { return false; }
    public boolean isAnyPasswordInputType() { return false; }
    public boolean isAutoHandwritingEnabled() { return false; }
    public boolean isCursorVisibleFromAttr() { return false; }
    public boolean isLocalePreferredLineHeightForMinimumUsed() { return (megler.Fill.get(meglerFill, "LocalePreferredLineHeightForMinimumUsed") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "LocalePreferredLineHeightForMinimumUsed") : false); }
    public boolean isOffsetMappingAvailable() { return false; }
    protected boolean isPaddingOffsetRequired() { return false; }
    public boolean isPositionVisible(float p0, float p1) { return false; }
    public boolean isStylusHandwritingAvailable() { return false; }
    public void makeNewLayout(int p0, int p1, android.text.BoringLayout.Metrics p2, android.text.BoringLayout.Metrics p3, int p4, boolean p5) {}
    protected android.text.Layout makeSingleLayout(int p0, android.text.BoringLayout.Metrics p1, int p2, android.text.Layout.Alignment p3, boolean p4, android.text.TextUtils.TruncateAt p5, boolean p6) { return null; }
    public void notifyContentCaptureTextChanged() {}
    public void nullLayouts() {}
    public void onActivityResult(int p0, int p1, android.content.Intent p2) {}
    public void onCommitCompletion(android.view.inputmethod.CompletionInfo p0) {}
    public void onCommitCorrection(android.view.inputmethod.CorrectionInfo p0) {}
    protected void onCreateContextMenu(android.view.ContextMenu p0) {}
    public void onCreateViewTranslationRequest(int[] p0, java.util.function.Consumer p1) {}
    protected void onDetachedFromWindowInternal() {}
    public void onInitializeAccessibilityEventInternal(android.view.accessibility.AccessibilityEvent p0) {}
    public void onInitializeAccessibilityNodeInfoInternal(android.view.accessibility.AccessibilityNodeInfo p0) {}
    public void onInputConnectionClosedInternal() {}
    public void onInputConnectionOpenedInternal(android.view.inputmethod.InputConnection p0, android.view.inputmethod.EditorInfo p1, android.os.Handler p2) {}
    public void onPerformSpellCheck() {}
    public void onPopulateAccessibilityEventInternal(android.view.accessibility.AccessibilityEvent p0) {}
    protected void onProvideStructure(android.view.ViewStructure p0, int p1, int p2) {}
    public void onRequestCursorUpdatesInternal(int p0, int p1) {}
    public void onResolveDrawables(int p0) {}
    public void onScreenStateChanged(int p0) {}
    public int originalToTransformed(int p0, int p1) { return 0; }
    public boolean performAccessibilityActionInternal(int p0, android.os.Bundle p1) { return false; }
    public int performHandwritingDeleteGesture(android.view.inputmethod.DeleteGesture p0) { return 0; }
    public int performHandwritingDeleteRangeGesture(android.view.inputmethod.DeleteRangeGesture p0) { return 0; }
    public int performHandwritingInsertGesture(android.view.inputmethod.InsertGesture p0) { return 0; }
    public int performHandwritingInsertModeGesture(android.view.inputmethod.InsertModeGesture p0) { return 0; }
    public int performHandwritingJoinOrSplitGesture(android.view.inputmethod.JoinOrSplitGesture p0) { return 0; }
    public int performHandwritingRemoveSpaceGesture(android.view.inputmethod.RemoveSpaceGesture p0) { return 0; }
    public int performHandwritingSelectGesture(android.view.inputmethod.SelectGesture p0) { return 0; }
    public int performHandwritingSelectRangeGesture(android.view.inputmethod.SelectRangeGesture p0) { return 0; }
    public void populateCharacterBounds(android.view.inputmethod.CursorAnchorInfo.Builder p0, int p1, int p2, float p3, float p4) {}
    public void prepareForExtendedAccessibilitySelection() {}
    public boolean previewHandwritingGesture(android.view.inputmethod.PreviewableHandwritingGesture p0, android.os.CancellationSignal p1) { return false; }
    public boolean requestActionMode(android.view.textclassifier.TextLinks.TextLinkSpan p0) { return false; }
    public void resetErrorChangedFlag() {}
    protected void resetResolvedDrawables() {}
    public void sendAccessibilityEventInternal(int p0) {}
    public void setAccessibilitySelection(int p0, int p1) {}
    public void setCompoundDrawableTintBlendMode(android.graphics.BlendMode p0) { meglerFill = megler.Fill.put(meglerFill, "CompoundDrawableTintBlendMode", p0); }
    public void setEnforceImePolicyUser(android.os.UserHandle p0) {}
    public void setExtracting(android.view.inputmethod.ExtractedTextRequest p0) {}
    public void setFocusedSearchResultHighlightColor(int p0) { meglerFill = megler.Fill.put(meglerFill, "FocusedSearchResultHighlightColor", Integer.valueOf(p0)); }
    public void setFocusedSearchResultIndex(int p0) { meglerFill = megler.Fill.put(meglerFill, "FocusedSearchResultIndex", Integer.valueOf(p0)); }
    public void setHighlights(android.text.Highlights p0) { meglerFill = megler.Fill.put(meglerFill, "Highlights", p0); }
    public void setImeConsumesInput(boolean p0) {}
    public void setInputExtras(int p0) {}
    public void setLocalePreferredLineHeightForMinimumUsed(boolean p0) { meglerFill = megler.Fill.put(meglerFill, "LocalePreferredLineHeightForMinimumUsed", Boolean.valueOf(p0)); }
    public void setMinimumFontMetrics(android.graphics.Paint.FontMetrics p0) { meglerFill = megler.Fill.put(meglerFill, "MinimumFontMetrics", p0); }
    public void setScroller(android.widget.Scroller p0) {}
    public void setSearchResultHighlightColor(int p0) { meglerFill = megler.Fill.put(meglerFill, "SearchResultHighlightColor", Integer.valueOf(p0)); }
    public void setSearchResultHighlights(int[] p0) { meglerFill = megler.Fill.put(meglerFill, "SearchResultHighlights", p0); }
    public void setShiftDrawingOffsetForStartOverhang(boolean p0) { meglerFill = megler.Fill.put(meglerFill, "ShiftDrawingOffsetForStartOverhang", Boolean.valueOf(p0)); }
    public java.lang.Runnable setTextAsync(java.lang.CharSequence p0) { return null; }
    public void setTextOperationUser(android.os.UserHandle p0) {}
    public void setTextSelectHandleLeft(int p0) { setTextSelectHandleLeft(p0 != 0 ? getContext().getDrawable(p0) : null); }
    public void setTextSelectHandleRight(int p0) { setTextSelectHandleRight(p0 != 0 ? getContext().getDrawable(p0) : null); }
    public void setUseBoundsForWidth(boolean p0) { meglerFill = megler.Fill.put(meglerFill, "UseBoundsForWidth", Boolean.valueOf(p0)); }
    public boolean shouldTrackHandwritingArea() { return false; }
    public boolean showUIForTouchScreen() { return false; }
    protected void startMarquee() {}
    protected void stopMarquee() {}
    protected void stopTextActionMode() {}
    protected boolean supportsAutoSizeText() { return false; }
    public int transformedToOriginal(int p0, int p1) { return 0; }
    public boolean useDynamicLayout() { return false; }
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static final class InspectionCompanion implements android.view.inspector.InspectionCompanion {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public InspectionCompanion() {}
        public void mapProperties(android.view.inspector.PropertyMapper p0) {}
        public void readProperties(android.widget.TextView p0, android.view.inspector.PropertyReader p1) {}
        public void readProperties(java.lang.Object p0, android.view.inspector.PropertyReader p1) {}
    }
    // ---- end of generated nested classes
}
