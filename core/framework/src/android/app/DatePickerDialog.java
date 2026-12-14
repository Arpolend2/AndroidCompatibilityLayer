package android.app;

import android.content.Context;
import android.content.DialogInterface;
import android.widget.DatePicker;
import android.widget.Button;
import android.view.View;
import android.view.ViewTreeObserver;
import java.util.Calendar;

public class DatePickerDialog extends AlertDialog implements DialogInterface.OnClickListener, DatePicker.OnDateChangedListener {
    public interface OnDateSetListener { void onDateSet(DatePicker view, int year, int month, int dayOfMonth); }
    private final DatePicker mDatePicker;
    private OnDateSetListener mDateSetListener;
    private int mNativeDateRequest, mNativeDateRevision = 1;
    private String mNativeDateModel;
    private int mNativeYear, mNativeMonth, mNativeDay;
    private long mNativeMinDate, mNativeMaxDate;
    private boolean mApplyingNativeDate;
    private View mNativeDateDecor;
    private ViewTreeObserver mNativeDateViewObserver;
    private ViewTreeObserver.OnPreDrawListener mNativeDateObserver;
    private final View.OnAttachStateChangeListener mNativeDateAttach = new View.OnAttachStateChangeListener() {
        public void onViewAttachedToWindow(View view) {}
        public void onViewDetachedFromWindow(View view) { closeNativeDate(); }
    };
    public DatePickerDialog(Context c) { this(c, 0, null, java.util.Calendar.getInstance(), -1, -1, -1); }
    public DatePickerDialog(Context c, int themeResId) { this(c, themeResId, null, java.util.Calendar.getInstance(), -1, -1, -1); }
    public DatePickerDialog(Context c, OnDateSetListener l, int year, int month, int day) { this(c, 0, l, null, year, month, day); }
    public DatePickerDialog(Context c, int themeResId, OnDateSetListener l, int year, int month, int day) { this(c, themeResId, l, null, year, month, day); }
    private DatePickerDialog(Context c, int themeResId, OnDateSetListener l, java.util.Calendar cal, int year, int month, int day) {
        super(c, resolveTheme(c, themeResId));
        mDatePicker = new DatePicker(getContext());
        if (cal != null) { year = cal.get(java.util.Calendar.YEAR); month = cal.get(java.util.Calendar.MONTH); day = cal.get(java.util.Calendar.DAY_OF_MONTH); }
        mDatePicker.init(year, month, day, this);
        mDateSetListener = l;
        setView(mDatePicker);
        setButton(BUTTON_POSITIVE, getContext().getString(android.R.string.ok), this);
        setButton(BUTTON_NEGATIVE, getContext().getString(android.R.string.cancel), this);
    }
    @Override public void show() {
        super.show();
        if (!megler.NativeUi.enabled() || !isShowing() || mNativeDateRequest != 0 || getClass() != DatePickerDialog.class
                || !eligibleNativeDate()) return;
        mNativeDateRevision = 1;
        mNativeYear = mDatePicker.getYear();
        mNativeMonth = mDatePicker.getMonth();
        mNativeDay = mDatePicker.getDayOfMonth();
        mNativeMinDate = mDatePicker.getMinDate();
        mNativeMaxDate = mDatePicker.getMaxDate();
        mNativeDateModel = nativeDateModel();
        mNativeDateRequest = megler.UiActions.open(mNativeDateModel, this::nativeDateAction,
                getOwnerActivity(), this::closeNativeDate);
        if (mNativeDateRequest == 0) return;
        mNativeDateDecor = mDecor;
        mNativeDateViewObserver = mDecor.getViewTreeObserver();
        mNativeDateObserver = () -> { updateNativeDate(); return true; };
        mNativeDateViewObserver.addOnPreDrawListener(mNativeDateObserver);
        mNativeDateDecor.addOnAttachStateChangeListener(mNativeDateAttach);
        android.util.Log.i("AuroraStyle", "ACL aurora-style: native date picker requested");
    }

    @Override protected void onStop() { closeNativeDate(); super.onStop(); }
    @Override public void hide() { closeNativeDate(); super.hide(); }
    @Override public void setOnKeyListener(OnKeyListener listener) {
        if (listener != null) closeNativeDate();
        super.setOnKeyListener(listener);
    }
    @Override public void setCancelable(boolean cancelable) { super.setCancelable(cancelable); updateNativeDate(); }
    @Override public void setCanceledOnTouchOutside(boolean cancelable) {
        super.setCanceledOnTouchOutside(cancelable);
        updateNativeDate();
    }

    private boolean eligibleNativeDate() {
        return meglerNativePickerEligible(mDatePicker) && mDatePicker.isEnabled()
                && mDatePicker.getYear() >= 100 && mDatePicker.getYear() <= 9999;
    }

    private void closeNativeDate() {
        if (mNativeDateObserver != null && mNativeDateViewObserver != null && mNativeDateViewObserver.isAlive())
            mNativeDateViewObserver.removeOnPreDrawListener(mNativeDateObserver);
        mNativeDateObserver = null;
        mNativeDateViewObserver = null;
        if (mNativeDateDecor != null) mNativeDateDecor.removeOnAttachStateChangeListener(mNativeDateAttach);
        mNativeDateDecor = null;
        int id = mNativeDateRequest;
        mNativeDateRequest = 0;
        mNativeDateModel = null;
        if (id != 0) {
            megler.UiActions.close(id);
            android.util.Log.i("AuroraStyle", "ACL aurora-style: native date picker close requested");
        }
    }

    private String nativeDateModel() {
        try {
            org.json.JSONObject model = new org.json.JSONObject();
            model.put("kind", "datePicker");
            model.put("revision", mNativeDateRevision);
            model.put("year", mDatePicker.getYear());
            model.put("month", mDatePicker.getMonth());
            model.put("day", mDatePicker.getDayOfMonth());
            model.put("minDate", mDatePicker.getMinDate());
            model.put("maxDate", mDatePicker.getMaxDate());
            Calendar bound = Calendar.getInstance();
            bound.setTimeInMillis(mDatePicker.getMinDate());
            model.put("minDay", bound.get(Calendar.YEAR) * 512
                    + bound.get(Calendar.MONTH) * 32 + bound.get(Calendar.DAY_OF_MONTH));
            bound.setTimeInMillis(mDatePicker.getMaxDate());
            model.put("maxDay", bound.get(Calendar.YEAR) * 512
                    + bound.get(Calendar.MONTH) * 32 + bound.get(Calendar.DAY_OF_MONTH));
            model.put("acceptEnabled", getButton(BUTTON_POSITIVE).isEnabled());
            model.put("cancelable", mCancelable);
            return model.toString();
        } catch (org.json.JSONException e) {
            throw new IllegalStateException("Cannot serialize native date picker", e);
        }
    }

    private void updateNativeDate() {
        if (mNativeDateRequest == 0 || mApplyingNativeDate) return;
        if (!eligibleNativeDate() || mDatePicker.getYear() != mNativeYear
                || mDatePicker.getMonth() != mNativeMonth || mDatePicker.getDayOfMonth() != mNativeDay
                || mDatePicker.getMinDate() != mNativeMinDate || mDatePicker.getMaxDate() != mNativeMaxDate) {
            closeNativeDate();
            return;
        }
        String model = nativeDateModel();
        if (model.equals(mNativeDateModel)) return;
        if (mNativeDateRevision == 127) {
            android.util.Log.w("AuroraStyle", "Native date picker revision limit reached");
            closeNativeDate();
            return;
        }
        ++mNativeDateRevision;
        model = nativeDateModel();
        if (megler.UiActions.update(mNativeDateRequest, model)) mNativeDateModel = model;
        else {
            android.util.Log.w("AuroraStyle", "Native date picker update was not accepted");
            closeNativeDate();
        }
    }

    private boolean dateInRange(int year, int month, int day) {
        Calendar selected = Calendar.getInstance();
        selected.clear();
        selected.setLenient(false);
        selected.set(year, month, day, 12, 0, 0);
        try { selected.getTimeInMillis(); }
        catch (IllegalArgumentException e) { return false; }
        Calendar bound = Calendar.getInstance();
        bound.setTimeInMillis(mDatePicker.getMinDate());
        int date = year * 512 + month * 32 + day;
        int min = bound.get(Calendar.YEAR) * 512 + bound.get(Calendar.MONTH) * 32 + bound.get(Calendar.DAY_OF_MONTH);
        bound.setTimeInMillis(mDatePicker.getMaxDate());
        int max = bound.get(Calendar.YEAR) * 512 + bound.get(Calendar.MONTH) * 32 + bound.get(Calendar.DAY_OF_MONTH);
        return date >= min && date <= max;
    }

    private void nativeDateAction(int action, int value) {
        if (mNativeDateRequest == 0) return;
        if (action == megler.UiActions.SELECT) {
            int date = value & 0x7fffff;
            int year = date >>> 9, month = (date >>> 5) & 15, day = date & 31;
            Button positive = getButton(BUTTON_POSITIVE);
            if ((value >>> 23) != mNativeDateRevision || !eligibleNativeDate()
                    || !nativeDateModel().equals(mNativeDateModel) || !positive.isEnabled()
                    || year < 100 || year > 9999 || !dateInRange(year, month, day)) {
                closeNativeDate();
                return;
            }
            mApplyingNativeDate = true;
            try {
                mDatePicker.updateDate(year, month, day);
                if (isShowing() && mNativeDateRequest != 0 && positive.isEnabled()) positive.performClick();
            } finally { mApplyingNativeDate = false; }
        } else if (action == megler.UiActions.BACK || action == megler.UiActions.DISMISS) {
            onBackPressed();
        } else if (action == megler.UiActions.FAILED) closeNativeDate();
    }

    public void onDateChanged(DatePicker v, int y, int m, int d) {
        mDatePicker.init(y, m, d, this);
        updateNativeDate();
    }
    public void setOnDateSetListener(OnDateSetListener l) { mDateSetListener = l; }
    public void onClick(DialogInterface d, int which) { if (which == BUTTON_POSITIVE && mDateSetListener != null) mDateSetListener.onDateSet(mDatePicker, mDatePicker.getYear(), mDatePicker.getMonth(), mDatePicker.getDayOfMonth()); else if (which == BUTTON_NEGATIVE) cancel(); }
    public DatePicker getDatePicker() { return mDatePicker; }
    public void updateDate(int y, int m, int d) { mDatePicker.updateDate(y, m, d); }
}
