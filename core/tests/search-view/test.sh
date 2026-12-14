#!/bin/sh
set -eu
root="$(CDPATH= cd -- "$(dirname "$0")/../../.." && pwd)"
out="${1:?Pass a new test output directory}"
if [ -e "$out" ]; then echo "Test output already exists: $out" >&2; exit 1; fi
mkdir -p "$out/src/android/content/res" "$out/src/android/content" "$out/src/android/util" \
    "$out/src/android/text" "$out/src/android/view/inputmethod" "$out/src/android/view/inspector" \
    "$out/src/android/view" "$out/src/android/graphics" "$out/src/android/os" "$out/src/android/app" \
    "$out/src/android/widget" "$out/classes"
printf '%s\n' 'package android; public final class R { public static final class attr { public static final int searchViewStyle=1; } public static final class drawable { public static final int ic_menu_search=1, ic_menu_close_clear_cancel=2; } }' > "$out/src/android/R.java"
printf '%s\n' 'package android.util; public interface AttributeSet {}' > "$out/src/android/util/AttributeSet.java"
printf '%s\n' 'package android.util; public class DisplayMetrics { public float density=1; }' > "$out/src/android/util/DisplayMetrics.java"
printf '%s\n' 'package android.util; public class Log { public static String last; public static int i(String tag,String text) { last=text; return 0; } }' > "$out/src/android/util/Log.java"
printf '%s\n' 'package android.content.res; public class Resources { public int query,close; public int getIdentifier(String n,String t,String p) { if (!"id".equals(t) || !"android".equals(p)) throw new AssertionError(); return "search_src_text".equals(n) ? query : "search_close_btn".equals(n) ? close : 0; } public android.util.DisplayMetrics getDisplayMetrics() { return new android.util.DisplayMetrics(); } }' > "$out/src/android/content/res/Resources.java"
printf '%s\n' 'package android.content; public class Context { public static final String INPUT_METHOD_SERVICE="input_method"; public final android.content.res.Resources resources=new android.content.res.Resources(); public android.content.res.Resources getResources() { return resources; } public Object getSystemService(String n) { return null; } }' > "$out/src/android/content/Context.java"
printf '%s\n' 'package android.graphics; public class Rect {}' > "$out/src/android/graphics/Rect.java"
printf '%s\n' 'package android.os; public class Bundle {}' > "$out/src/android/os/Bundle.java"
printf '%s\n' 'package android.app; public class SearchableInfo {}' > "$out/src/android/app/SearchableInfo.java"
printf '%s\n' 'package android.text; public interface Editable extends CharSequence {}' > "$out/src/android/text/Editable.java"
printf '%s\n' 'package android.text; public interface TextWatcher { void beforeTextChanged(CharSequence s,int a,int b,int c); void onTextChanged(CharSequence s,int a,int b,int c); void afterTextChanged(Editable s); }' > "$out/src/android/text/TextWatcher.java"
printf '%s\n' 'package android.view; public class KeyEvent { public static final int KEYCODE_ENTER=66; public int getKeyCode() { return 0; } }' > "$out/src/android/view/KeyEvent.java"
printf '%s\n' 'package android.view; public class Gravity { public static final int CENTER_VERTICAL=16; }' > "$out/src/android/view/Gravity.java"
printf '%s\n' 'package android.view.inputmethod; public class EditorInfo { public static final int IME_ACTION_SEARCH=3, IME_ACTION_DONE=6, IME_FLAG_NO_EXTRACT_UI=0x10000000; }' > "$out/src/android/view/inputmethod/EditorInfo.java"
printf '%s\n' 'package android.view.inputmethod; public interface InputConnection {}' > "$out/src/android/view/inputmethod/InputConnection.java"
printf '%s\n' 'package android.view.inputmethod; public class InputMethodManager { public boolean hideSoftInputFromWindow(Object token,int flags) { return true; } }' > "$out/src/android/view/inputmethod/InputMethodManager.java"
for type in InspectionCompanion PropertyMapper PropertyReader; do printf 'package android.view.inspector; public interface %s {}\n' "$type" > "$out/src/android/view/inspector/$type.java"; done
cat > "$out/src/android/view/View.java" <<'EOF'
package android.view;
import android.content.Context;
public class View {
    public static final int NO_ID=-1, VISIBLE=0, GONE=8;
    protected final Context context; private int id=NO_ID; private OnClickListener click; private OnFocusChangeListener focus;
    public View(Context c) { context=c; }
    public interface OnClickListener { void onClick(View v); }
    public interface OnFocusChangeListener { void onFocusChange(View v,boolean focused); }
    public void setId(int i) { id=i; } public int getId() { return id; }
    public View findViewById(int i) { return id == i && i != NO_ID ? this : null; }
    public void setOnClickListener(OnClickListener l) { click=l; }
    public void performClick() { if (click!=null) click.onClick(this); }
    public void setOnFocusChangeListener(OnFocusChangeListener l) { focus=l; }
    public boolean requestFocus() { if (focus!=null) focus.onFocusChange(this,true); return true; }
    public void clearFocus() {} public void setVisibility(int v) {} public void setClickable(boolean v) {}
    public void setFocusable(boolean v) {} public void setBackground(Object b) {}
    public void setMinimumWidth(int w) {} public void setMinimumHeight(int h) {} public void requestLayout() {}
    public Context getContext() { return context; } public android.content.res.Resources getResources() { return context.getResources(); }
    public Object getWindowToken() { return null; }
    protected void onMeasure(int w,int h) {}
    public static class MeasureSpec { public static int getSize(int n) { return n; } public static int getMode(int n) { return 0; } public static int makeMeasureSpec(int n,int m) { return n; } }
}
EOF
cat > "$out/src/android/widget/LinearLayout.java" <<'EOF'
package android.widget;
import android.content.Context; import android.util.AttributeSet; import android.view.View;
public class LinearLayout extends View {
    public static final int HORIZONTAL=0;
    private final java.util.List<View> children=new java.util.ArrayList<>();
    public LinearLayout(Context c,AttributeSet a,int s,int r) { super(c); }
    public void setOrientation(int o) {} public void setGravity(int g) {}
    public void addView(View v,LayoutParams p) { children.add(v); }
    @Override public View findViewById(int id) { View v=super.findViewById(id); if (v!=null) return v; for (View child:children) { v=child.findViewById(id); if (v!=null) return v; } return null; }
    public static class LayoutParams { public static final int MATCH_PARENT=-1, WRAP_CONTENT=-2; public LayoutParams(int w,int h) {} public LayoutParams(int w,int h,float weight) {} }
}
EOF
cat > "$out/src/android/widget/EditText.java" <<'EOF'
package android.widget;
import android.content.Context; import android.text.Editable; import android.text.TextWatcher; import android.view.View; import android.view.KeyEvent;
public class EditText extends View {
    public interface OnEditorActionListener { boolean onEditorAction(EditText v,int action,KeyEvent e); }
    private String text=""; private int ime,inputType; private TextWatcher watcher;
    public EditText(Context c) { super(c); }
    public void setSingleLine(boolean b) {} public void setImeOptions(int v) { ime=v; } public int getImeOptions() { return ime; }
    public void setInputType(int v) { inputType=v; } public int getInputType() { return inputType; }
    public void addTextChangedListener(TextWatcher w) { watcher=w; }
    public void setOnEditorActionListener(OnEditorActionListener l) {}
    public void setText(CharSequence s) { text=s==null ? "" : s.toString(); if (watcher!=null) watcher.onTextChanged(text,0,0,text.length()); }
    public Editable getText() { final String value=text; return new Editable() { public int length(){return value.length();} public char charAt(int i){return value.charAt(i);} public CharSequence subSequence(int a,int b){return value.subSequence(a,b);} public String toString(){return value;} }; }
    public void setSelection(int i) {} public void setHint(CharSequence h) {}
    public android.view.inputmethod.InputConnection onCreateInputConnection(android.view.inputmethod.EditorInfo e) { return new android.view.inputmethod.InputConnection() {}; }
}
EOF
cat > "$out/src/android/widget/AutoCompleteTextView.java" <<'EOF'
package android.widget;
import android.content.Context; import android.util.AttributeSet; import android.graphics.Rect;
public class AutoCompleteTextView extends EditText {
    public AutoCompleteTextView(Context c) { super(c); }
    public AutoCompleteTextView(Context c,AttributeSet a) { super(c); }
    public AutoCompleteTextView(Context c,AttributeSet a,int s) { super(c); }
    public AutoCompleteTextView(Context c,AttributeSet a,int s,int r) { super(c); }
    protected void onFocusChanged(boolean focused,int direction,Rect previous) {}
    public boolean enoughToFilter() { return true; }
}
EOF
printf '%s\n' 'package android.widget; import android.content.Context; import android.view.View; public class ImageView extends View { public enum ScaleType { CENTER_INSIDE } public ImageView(Context c) { super(c); } public void setImageResource(int id) {} public void setScaleType(ScaleType s) {} }' > "$out/src/android/widget/ImageView.java"
printf '%s\n' 'package android.widget; import android.content.Context; import android.util.AttributeSet; public class ImageButton extends ImageView { public ImageButton(Context c,AttributeSet a,int s) { super(c); } }' > "$out/src/android/widget/ImageButton.java"
printf '%s\n' 'package android.widget; public class CursorAdapter {}' > "$out/src/android/widget/CursorAdapter.java"
find "$out/src" -name '*.java' -print > "$out/sources"
printf '%s\n' "$root/core/framework/src/android/widget/SearchView.java" "$root/core/tests/search-view/SearchViewTest.java" >> "$out/sources"
javac -source 8 -target 8 -d "$out/classes" @"$out/sources"
java -cp "$out/classes" SearchViewTest
