package androidx.appcompat.widget;

import android.content.Context;
import android.view.ViewGroup;
import android.widget.TextView;

public class Toolbar extends ViewGroup {
    private TextView q;

    public Toolbar(Context context) { super(context); }
    public void setTestTitle(TextView title) { q = title; }
    public TextView getTitleTextView() { return q; }
    public void attachForTest(android.view.View child) {
        attachViewToParent(child, -1, new LayoutParams(100, 40));
    }
    public void detachForTest(android.view.View child) { detachViewFromParent(child); }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {}
}
