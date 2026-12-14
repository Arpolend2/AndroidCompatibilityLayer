package android.app;

import android.content.Context;
import android.content.DialogInterface;
import android.widget.TimePicker;
import android.widget.Button;
import android.view.View;
import android.view.ViewTreeObserver;

public class TimePickerDialog extends AlertDialog implements DialogInterface.OnClickListener, TimePicker.OnTimeChangedListener {
    public interface OnTimeSetListener { void onTimeSet(TimePicker view, int hourOfDay, int minute); }
    private final TimePicker mTimePicker;
    private final OnTimeSetListener mListener;
    private int mNativeTimeRequest, mNativeTimeRevision = 1;
    private String mNativeTimeModel;
    private int mNativeHour, mNativeMinute;
    private boolean mNativeIs24, mApplyingNativeTime;
    private ViewTreeObserver mNativeTimeViewObserver;
    private ViewTreeObserver.OnPreDrawListener mNativeTimeObserver;
    private View mNativeTimeDecor;
    private final View.OnAttachStateChangeListener mNativeTimeAttach = new View.OnAttachStateChangeListener() {
        public void onViewAttachedToWindow(View view) {}
        public void onViewDetachedFromWindow(View view) { closeNativeTime(); }
    };
    public TimePickerDialog(Context c, OnTimeSetListener l, int hour, int minute, boolean is24) { this(c, 0, l, hour, minute, is24); }
    public TimePickerDialog(Context c, int themeResId, OnTimeSetListener l, int hour, int minute, boolean is24) {
        super(c, resolveTheme(c, themeResId));
        mListener = l;
        mTimePicker = new TimePicker(getContext());
        mTimePicker.setIs24HourView(is24); mTimePicker.setHour(hour); mTimePicker.setMinute(minute);
        mTimePicker.setOnTimeChangedListener(this);
        setView(mTimePicker);
        setButton(BUTTON_POSITIVE, getContext().getString(android.R.string.ok), this);
        setButton(BUTTON_NEGATIVE, getContext().getString(android.R.string.cancel), this);
    }
    @Override public void show() {
        super.show();
        if (!megler.NativeUi.enabled() || !isShowing() || mNativeTimeRequest != 0 || getClass() != TimePickerDialog.class
                || !meglerNativePickerEligible(mTimePicker) || !mTimePicker.isEnabled()) return;
        mNativeTimeRevision = 1;
        mNativeHour = mTimePicker.getHour();
        mNativeMinute = mTimePicker.getMinute();
        mNativeIs24 = mTimePicker.is24HourView();
        mNativeTimeModel = nativeTimeModel();
        mNativeTimeRequest = megler.UiActions.open(mNativeTimeModel, this::nativeTimeAction,
                getOwnerActivity(), this::closeNativeTime);
        if (mNativeTimeRequest == 0) return;
        mNativeTimeObserver = () -> { updateNativeTime(); return true; };
        mNativeTimeDecor = mDecor;
        mNativeTimeViewObserver = mDecor.getViewTreeObserver();
        mNativeTimeViewObserver.addOnPreDrawListener(mNativeTimeObserver);
        mNativeTimeDecor.addOnAttachStateChangeListener(mNativeTimeAttach);
        android.util.Log.i("AuroraStyle", "ACL aurora-style: native time picker requested");
    }

    @Override protected void onStop() { closeNativeTime(); super.onStop(); }
    @Override public void hide() { closeNativeTime(); super.hide(); }
    @Override public void setOnKeyListener(OnKeyListener listener) {
        if (listener != null) closeNativeTime();
        super.setOnKeyListener(listener);
    }
    @Override public void setCancelable(boolean cancelable) { super.setCancelable(cancelable); updateNativeTime(); }
    @Override public void setCanceledOnTouchOutside(boolean cancelable) {
        super.setCanceledOnTouchOutside(cancelable);
        updateNativeTime();
    }

    private void closeNativeTime() {
        if (mNativeTimeObserver != null && mNativeTimeViewObserver != null && mNativeTimeViewObserver.isAlive())
            mNativeTimeViewObserver.removeOnPreDrawListener(mNativeTimeObserver);
        mNativeTimeObserver = null;
        mNativeTimeViewObserver = null;
        if (mNativeTimeDecor != null) mNativeTimeDecor.removeOnAttachStateChangeListener(mNativeTimeAttach);
        mNativeTimeDecor = null;
        int id = mNativeTimeRequest;
        mNativeTimeRequest = 0;
        mNativeTimeModel = null;
        if (id != 0) {
            megler.UiActions.close(id);
            android.util.Log.i("AuroraStyle", "ACL aurora-style: native time picker close requested");
        }
    }

    private String nativeTimeModel() {
        try {
            org.json.JSONObject model = new org.json.JSONObject();
            model.put("kind", "timePicker");
            model.put("revision", mNativeTimeRevision);
            model.put("hour", mTimePicker.getHour());
            model.put("minute", mTimePicker.getMinute());
            model.put("is24", mTimePicker.is24HourView());
            model.put("enabled", mTimePicker.isEnabled());
            model.put("acceptEnabled", getButton(BUTTON_POSITIVE).isEnabled());
            model.put("cancelable", mCancelable);
            return model.toString();
        } catch (org.json.JSONException e) {
            throw new IllegalStateException("Cannot serialize native time picker", e);
        }
    }

    private void updateNativeTime() {
        if (mNativeTimeRequest == 0 || mApplyingNativeTime) return;
        if (!meglerNativePickerEligible(mTimePicker) || !mTimePicker.isEnabled()
                || mTimePicker.getHour() != mNativeHour
                || mTimePicker.getMinute() != mNativeMinute || mTimePicker.is24HourView() != mNativeIs24) {
            closeNativeTime();
            return;
        }
        String model = nativeTimeModel();
        if (model.equals(mNativeTimeModel)) return;
        if (mNativeTimeRevision == 0x7fff) {
            android.util.Log.w("AuroraStyle", "Native time picker revision limit reached");
            closeNativeTime();
            return;
        }
        ++mNativeTimeRevision;
        model = nativeTimeModel();
        if (megler.UiActions.update(mNativeTimeRequest, model)) mNativeTimeModel = model;
        else {
            android.util.Log.w("AuroraStyle", "Native time picker update was not accepted");
            closeNativeTime();
        }
    }

    private void nativeTimeAction(int action, int value) {
        if (mNativeTimeRequest == 0) return;
        if (action == megler.UiActions.SELECT) {
            if ((value >>> 16) != mNativeTimeRevision) { closeNativeTime(); return; }
            if (!meglerNativePickerEligible(mTimePicker)) { closeNativeTime(); return; }
            if (!nativeTimeModel().equals(mNativeTimeModel)) { closeNativeTime(); return; }
            int time = value & 0xffff;
            Button positive = getButton(BUTTON_POSITIVE);
            if (time >= 24 * 60 || !mTimePicker.isEnabled() || !positive.isEnabled()) {
                closeNativeTime();
                return;
            }
            mApplyingNativeTime = true;
            try {
                mTimePicker.setHour(time / 60);
                if (!isShowing() || mNativeTimeRequest == 0) return;
                mTimePicker.setMinute(time % 60);
                if (isShowing() && mNativeTimeRequest != 0 && positive.isEnabled()) positive.performClick();
            } finally { mApplyingNativeTime = false; }
        } else if (action == megler.UiActions.BACK || action == megler.UiActions.DISMISS) {
            onBackPressed();
        } else if (action == megler.UiActions.FAILED) closeNativeTime();
    }

    public void onTimeChanged(TimePicker v, int h, int m) { updateNativeTime(); }
    public void onClick(DialogInterface d, int which) { if (which == BUTTON_POSITIVE && mListener != null) mListener.onTimeSet(mTimePicker, mTimePicker.getHour(), mTimePicker.getMinute()); else if (which == BUTTON_NEGATIVE) cancel(); }
    public void updateTime(int h, int m) { mTimePicker.setHour(h); mTimePicker.setMinute(m); }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public android.widget.TimePicker getTimePicker() { return mTimePicker; }
    // ---- end of generated members
}
