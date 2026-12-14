package android.app;

import android.content.Context;
import android.os.Bundle;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.ViewGroup;
import android.view.View;
import android.view.ViewTreeObserver;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

@Deprecated
public class ProgressDialog extends AlertDialog {
    public static final int STYLE_SPINNER = 0, STYLE_HORIZONTAL = 1;
    private ProgressBar mProgress;
    private TextView mMessageView;
    private int mStyle = STYLE_SPINNER, mMax = 100, mValue, mSecondary;
    private boolean mIndeterminate;
    private CharSequence mMessage;
    private View mContent;
    private int mNativeRequest, mNativeRevision = 1, mNativeStyle;
    private String mNativeModel;
    private boolean mCustomProgress, mCustomIndeterminate;
    private View mNativeDecor;
    private ViewTreeObserver mNativeViewObserver;
    private ViewTreeObserver.OnPreDrawListener mNativeObserver;
    private final View.OnAttachStateChangeListener mNativeAttach = new View.OnAttachStateChangeListener() {
        public void onViewAttachedToWindow(View view) {}
        public void onViewDetachedFromWindow(View view) { closeNativeProgress(); }
    };
    public ProgressDialog(Context c) { super(c); }
    public ProgressDialog(Context c, int theme) { super(c, theme); }
    public static ProgressDialog show(Context c, CharSequence title, CharSequence message) { return show(c, title, message, false); }
    public static ProgressDialog show(Context c, CharSequence title, CharSequence message, boolean indeterminate) { return show(c, title, message, indeterminate, false, null); }
    public static ProgressDialog show(Context c, CharSequence title, CharSequence message, boolean indeterminate, boolean cancelable) { return show(c, title, message, indeterminate, cancelable, null); }
    public static ProgressDialog show(Context c, CharSequence title, CharSequence message, boolean indeterminate, boolean cancelable, OnCancelListener l) {
        ProgressDialog d = new ProgressDialog(c);
        d.setTitle(title); d.setMessage(message); d.setIndeterminate(indeterminate); d.setCancelable(cancelable); d.setOnCancelListener(l);
        d.show();
        return d;
    }
    @Override protected void onCreate(Bundle s) {
        Context c = getContext();
        float dp = c.getResources().getDisplayMetrics().density;
        LinearLayout row = new LinearLayout(c);
        mContent = row;
        row.setOrientation(mStyle == STYLE_HORIZONTAL ? LinearLayout.VERTICAL : LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding((int) (24 * dp), (int) (16 * dp), (int) (24 * dp), (int) (16 * dp));
        mProgress = mStyle == STYLE_HORIZONTAL ? new ProgressBar(c, null, android.R.attr.progressBarStyleHorizontal) : new ProgressBar(c);
        mProgress.setMax(mMax); mProgress.setProgress(mValue); mProgress.setSecondaryProgress(mSecondary);
        if (mStyle == STYLE_HORIZONTAL) mProgress.setIndeterminate(mIndeterminate);
        mMessageView = new TextView(c);
        mMessageView.setText(mMessage);
        mMessageView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        if (mStyle == STYLE_HORIZONTAL) { row.addView(mMessageView); row.addView(mProgress, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT)); }
        else { row.addView(mProgress, new LinearLayout.LayoutParams((int) (40 * dp), (int) (40 * dp))); mMessageView.setPadding((int) (16 * dp), 0, 0, 0); row.addView(mMessageView); }
        setView(row);
        super.onCreate(s);
    }
    @Override public void show() {
        super.show();
        if (!megler.NativeUi.enabled() || !isShowing() || mNativeRequest != 0 || getClass() != ProgressDialog.class
                || !eligibleNativeProgress()) return;
        mNativeStyle = mStyle;
        mNativeRevision = 1;
        mNativeModel = nativeProgressModel();
        mNativeRequest = megler.UiActions.open(mNativeModel, this::nativeProgressAction,
                getOwnerActivity(), this::closeNativeProgress);
        if (mNativeRequest == 0) return;
        mNativeDecor = mDecor;
        mNativeViewObserver = mDecor.getViewTreeObserver();
        mNativeObserver = () -> { updateNativeProgress(); return true; };
        mNativeViewObserver.addOnPreDrawListener(mNativeObserver);
        mNativeDecor.addOnAttachStateChangeListener(mNativeAttach);
        android.util.Log.i("AuroraStyle", "ACL aurora-style: native progress dialog requested");
    }

    @Override protected void onStop() { closeNativeProgress(); super.onStop(); }
    @Override public void hide() { closeNativeProgress(); super.hide(); }
    @Override public void setOnKeyListener(OnKeyListener listener) {
        if (listener != null) closeNativeProgress();
        super.setOnKeyListener(listener);
    }
    @Override public void setCancelable(boolean cancelable) { super.setCancelable(cancelable); updateNativeProgress(); }
    @Override public void setCanceledOnTouchOutside(boolean cancelable) {
        super.setCanceledOnTouchOutside(cancelable);
        updateNativeProgress();
    }

    private boolean eligibleNativeProgress() {
        return mContent != null && meglerNativeProgressEligible(mContent) && !mCustomProgress && !mCustomIndeterminate
                && (mStyle == STYLE_SPINNER || (mStyle == STYLE_HORIZONTAL && mSecondary <= 0))
                && (mStyle != STYLE_HORIZONTAL || mMax > 0);
    }

    private void closeNativeProgress() {
        if (mNativeObserver != null && mNativeViewObserver != null && mNativeViewObserver.isAlive())
            mNativeViewObserver.removeOnPreDrawListener(mNativeObserver);
        mNativeObserver = null;
        mNativeViewObserver = null;
        if (mNativeDecor != null) mNativeDecor.removeOnAttachStateChangeListener(mNativeAttach);
        mNativeDecor = null;
        int id = mNativeRequest;
        mNativeRequest = 0;
        mNativeModel = null;
        if (id != 0) {
            megler.UiActions.close(id);
            android.util.Log.i("AuroraStyle", "ACL aurora-style: native progress dialog close requested");
        }
    }

    private String nativeProgressModel() {
        try {
            org.json.JSONObject model = new org.json.JSONObject(nativeModel());
            model.put("kind", "progress");
            model.put("revision", mNativeRevision);
            model.put("message", mMessageView == null || mMessageView.getText() == null
                    ? "" : mMessageView.getText().toString());
            model.put("spinner", mStyle == STYLE_SPINNER);
            model.put("indeterminate", mStyle == STYLE_SPINNER || mIndeterminate);
            model.put("max", mMax);
            model.put("value", mProgress.getProgress());
            return model.toString();
        } catch (org.json.JSONException e) {
            throw new IllegalStateException("Cannot serialize native progress dialog", e);
        }
    }

    private void updateNativeProgress() {
        if (mNativeRequest == 0) return;
        if (!eligibleNativeProgress() || mStyle != mNativeStyle) { closeNativeProgress(); return; }
        String model = nativeProgressModel();
        if (model.equals(mNativeModel)) return;
        if (mNativeRevision == 0x7fff) {
            android.util.Log.w("AuroraStyle", "Native progress dialog revision limit reached");
            closeNativeProgress();
            return;
        }
        ++mNativeRevision;
        model = nativeProgressModel();
        if (megler.UiActions.update(mNativeRequest, model)) mNativeModel = model;
        else {
            android.util.Log.w("AuroraStyle", "Native progress dialog update was not accepted");
            closeNativeProgress();
        }
    }

    private void nativeProgressAction(int action, int value) {
        if (mNativeRequest == 0) return;
        if (action == megler.UiActions.SELECT) {
            if ((value >>> 16) != mNativeRevision) return;
            if (!eligibleNativeProgress()) { closeNativeProgress(); return; }
            if (!nativeProgressModel().equals(mNativeModel)) { updateNativeProgress(); return; }
            int index = value & 0xffff;
            int which = index == 0 ? BUTTON_POSITIVE : index == 1 ? BUTTON_NEGATIVE
                    : index == 2 ? BUTTON_NEUTRAL : 0;
            android.widget.Button button = which == 0 ? null : getButton(which);
            if (button != null && button.getVisibility() == View.VISIBLE && button.isEnabled()) button.performClick();
        } else if (action == megler.UiActions.BACK || action == megler.UiActions.DISMISS) {
            onBackPressed();
        } else if (action == megler.UiActions.FAILED) closeNativeProgress();
    }

    public void setProgress(int v) { mValue = v; if (mProgress != null) mProgress.setProgress(v); updateNativeProgress(); }
    public void setSecondaryProgress(int v) { mSecondary = v; if (mProgress != null) mProgress.setSecondaryProgress(v); updateNativeProgress(); }
    public int getProgress() { return mValue; }
    public int getSecondaryProgress() { return mSecondary; }
    public int getMax() { return mMax; }
    public void setMax(int m) { mMax = m; if (mProgress != null) mProgress.setMax(m); updateNativeProgress(); }
    public void incrementProgressBy(int d) { setProgress(mValue + d); }
    public void incrementSecondaryProgressBy(int d) { setSecondaryProgress(mSecondary + d); }
    public void setProgressDrawable(android.graphics.drawable.Drawable d) { mCustomProgress = d != null; updateNativeProgress(); }
    public void setIndeterminateDrawable(android.graphics.drawable.Drawable d) { mCustomIndeterminate = d != null; updateNativeProgress(); }
    public void setIndeterminate(boolean i) { mIndeterminate = i; if (mProgress != null && mStyle == STYLE_HORIZONTAL) mProgress.setIndeterminate(i); updateNativeProgress(); }
    public boolean isIndeterminate() { return mIndeterminate; }
    @Override public void setMessage(CharSequence m) { mMessage = m; if (mMessageView != null) mMessageView.setText(m); updateNativeProgress(); }
    public void setProgressStyle(int s) { mStyle = s; updateNativeProgress(); }
    public void setProgressNumberFormat(String f) {}
    public void setProgressPercentFormat(java.text.NumberFormat f) {}
}
