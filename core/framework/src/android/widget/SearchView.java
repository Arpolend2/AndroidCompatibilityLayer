package android.widget;

import android.content.Context;
import android.text.Editable;
import android.text.TextWatcher;
import android.util.AttributeSet;
import android.view.KeyEvent;
import android.view.View;
import android.view.inputmethod.EditorInfo;

/** A search field: query text, submit from the keyboard, a close button that clears it. */
public class SearchView extends LinearLayout {
    public interface OnQueryTextListener { boolean onQueryTextSubmit(String query); boolean onQueryTextChange(String newText); }
    public interface OnCloseListener { boolean onClose(); }
    public interface OnSuggestionListener { boolean onSuggestionSelect(int position); boolean onSuggestionClick(int position); }
    private final EditText mQuery;
    private final ImageView mSearchIcon;
    private final ImageButton mClose;
    private OnQueryTextListener mOnQuery;
    private OnCloseListener mOnClose;
    private OnClickListener mOnSearchClick;
    private OnFocusChangeListener mOnQueryFocus;
    private boolean mIconified = true, mIconifiedByDefault = true, mSubmitEnabled;
    private CharSequence mQueryHint;
    private int mMaxWidth;
    private static boolean sAuroraSearchFocusLogged;
    public SearchView(Context c) { this(c, null); }
    public SearchView(Context c, AttributeSet a) { this(c, a, android.R.attr.searchViewStyle); }
    public SearchView(Context c, AttributeSet a, int s) { this(c, a, s, 0); }
    public SearchView(Context c, AttributeSet a, int s, int r) {
        super(c, a, s, r);
        setOrientation(HORIZONTAL);
        setGravity(android.view.Gravity.CENTER_VERTICAL);
        mSearchIcon = new ImageView(c);
        mSearchIcon.setImageResource(android.R.drawable.ic_menu_search);
        mSearchIcon.setScaleType(ImageView.ScaleType.CENTER_INSIDE);
        mSearchIcon.setClickable(false);
        mSearchIcon.setFocusable(false);
        mQuery = new EditText(c);
        mQuery.setSingleLine(true);
        mQuery.setImeOptions(EditorInfo.IME_ACTION_SEARCH);
        mQuery.addTextChangedListener(new TextWatcher() {
            public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
            public void onTextChanged(CharSequence s, int a, int b, int c) { if (mOnQuery != null) mOnQuery.onQueryTextChange(s.toString()); mClose.setVisibility(s.length() > 0 || !mIconifiedByDefault ? VISIBLE : GONE); }
            public void afterTextChanged(Editable s) {}
        });
        mQuery.setOnEditorActionListener((v, actionId, e) -> { if (actionId == EditorInfo.IME_ACTION_SEARCH || actionId == EditorInfo.IME_ACTION_DONE || (e != null && e.getKeyCode() == KeyEvent.KEYCODE_ENTER)) { submit(); return true; } return false; });
        mQuery.setOnFocusChangeListener((v, f) -> {
            if (f && !sAuroraSearchFocusLogged) {
                sAuroraSearchFocusLogged = true;
                android.util.Log.i("AuroraStyle", "ACL aurora-style: search field focused");
            }
            if (mOnQueryFocus != null) mOnQueryFocus.onFocusChange(this, f);
        });
        mClose = new ImageButton(c, null, 0);
        mClose.setBackground(null);
        mClose.setImageResource(android.R.drawable.ic_menu_close_clear_cancel);
        mClose.setOnClickListener(v -> { if (mQuery.getText().length() > 0) mQuery.setText(""); else if (mIconifiedByDefault) { if (mOnClose == null || !mOnClose.onClose()) setIconified(true); } });
        int iconSize = (int) (48 * c.getResources().getDisplayMetrics().density);
        addView(mSearchIcon, new LayoutParams(iconSize, LayoutParams.MATCH_PARENT));
        addView(mQuery, new LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f));
        addView(mClose, new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT));
        mClose.setVisibility(GONE);
        setIconified(true);
    }
    private void submit() { String q = mQuery.getText().toString(); if (mOnQuery == null || !mOnQuery.onQueryTextSubmit(q)) { android.view.inputmethod.InputMethodManager imm = (android.view.inputmethod.InputMethodManager) getContext().getSystemService(Context.INPUT_METHOD_SERVICE); if (imm != null) imm.hideSoftInputFromWindow(getWindowToken(), 0); } }
    public void setSearchableInfo(android.app.SearchableInfo info) {}
    public void setImeOptions(int o) { mQuery.setImeOptions(o); } public int getImeOptions() { return mQuery.getImeOptions(); }
    public void setInputType(int t) { mQuery.setInputType(t); } public int getInputType() { return mQuery.getInputType(); }
    public void setOnQueryTextListener(OnQueryTextListener l) { mOnQuery = l; }
    public void setOnCloseListener(OnCloseListener l) { mOnClose = l; }
    public void setOnQueryTextFocusChangeListener(OnFocusChangeListener l) { mOnQueryFocus = l; }
    public void setOnSuggestionListener(OnSuggestionListener l) {}
    public void setOnSearchClickListener(OnClickListener l) { mOnSearchClick = l; }
    public CharSequence getQuery() { return mQuery.getText(); }
    public void setQuery(CharSequence q, boolean submit) { mQuery.setText(q); if (q != null) mQuery.setSelection(q.length()); if (submit && q != null && q.length() > 0) submit(); }
    public void setQueryHint(CharSequence h) { mQueryHint = h; mQuery.setHint(h); } public CharSequence getQueryHint() { return mQueryHint; }
    public void setIconifiedByDefault(boolean i) { mIconifiedByDefault = i; setIconified(i); } public boolean isIconfiedByDefault() { return mIconifiedByDefault; } public boolean isIconifiedByDefault() { return mIconifiedByDefault; }
    public void setIconified(boolean i) {
        mIconified = i;
        mSearchIcon.setVisibility(i ? VISIBLE : GONE);
        mQuery.setVisibility(i ? GONE : VISIBLE);
        mClose.setVisibility(i ? GONE : (mQuery.getText().length() > 0 || !mIconifiedByDefault ? VISIBLE : VISIBLE));
        if (i) setOnClickListener(v -> { setIconified(false); if (mOnSearchClick != null) mOnSearchClick.onClick(this); mQuery.requestFocus(); }); else setOnClickListener(null);
        setClickable(i);
        setMinimumWidth(i ? (int) (48 * getResources().getDisplayMetrics().density) : 0);
        setMinimumHeight((int) (48 * getResources().getDisplayMetrics().density));
    }
    public boolean isIconified() { return mIconified; }
    public void setSubmitButtonEnabled(boolean e) { mSubmitEnabled = e; } public boolean isSubmitButtonEnabled() { return mSubmitEnabled; }
    public void setQueryRefinementEnabled(boolean e) {} public boolean isQueryRefinementEnabled() { return false; }
    public void setSuggestionsAdapter(CursorAdapter a) {} public CursorAdapter getSuggestionsAdapter() { return null; }
    public void setMaxWidth(int w) { mMaxWidth = w; requestLayout(); } public int getMaxWidth() { return mMaxWidth; }
    public void onActionViewExpanded() { setIconified(false); mQuery.requestFocus(); }
    public void onActionViewCollapsed() { setQuery("", false); clearFocus(); setIconified(true); }
    @Override protected void onMeasure(int ws, int hs) { if (mMaxWidth > 0 && MeasureSpec.getSize(ws) > mMaxWidth) ws = MeasureSpec.makeMeasureSpec(mMaxWidth, MeasureSpec.getMode(ws)); super.onMeasure(ws, hs); }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public void setAppSearchData(android.os.Bundle p0) {}
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static final class InspectionCompanion implements android.view.inspector.InspectionCompanion {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public InspectionCompanion() {}
        public void mapProperties(android.view.inspector.PropertyMapper p0) {}
        public void readProperties(android.widget.SearchView p0, android.view.inspector.PropertyReader p1) {}
        public void readProperties(java.lang.Object p0, android.view.inspector.PropertyReader p1) {}
    }
    public static class SearchAutoComplete extends android.widget.AutoCompleteTextView {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public SearchAutoComplete(android.content.Context p0) { super(p0); }
        public SearchAutoComplete(android.content.Context p0, android.util.AttributeSet p1) { super(p0, p1); }
        public SearchAutoComplete(android.content.Context p0, android.util.AttributeSet p1, int p2) { super(p0, p1, p2); }
        public SearchAutoComplete(android.content.Context p0, android.util.AttributeSet p1, int p2, int p3) { super(p0, p1, p2, p3); }
        public boolean checkInputConnectionProxy(android.view.View p0) { return false; }
        public boolean enoughToFilter() { return false; }
        public android.view.inputmethod.InputConnection onCreateInputConnection(android.view.inputmethod.EditorInfo p0) { return null; }
        public void onFinishInflate() {}
        public void onFocusChanged(boolean p0, int p1, android.graphics.Rect p2) {}
        public boolean onKeyPreIme(int p0, android.view.KeyEvent p1) { return false; }
        public void onWindowFocusChanged(boolean p0) {}
        public void performCompletion() {}
        public void replaceText(java.lang.CharSequence p0) {}
        public void setThreshold(int p0) { meglerProps.put("Threshold", Integer.valueOf(p0)); }
        SearchAutoComplete() { this((android.content.Context) null); }
    }
    // ---- end of generated nested classes
}
