import android.content.ComponentName;
import android.graphics.Insets;
import android.graphics.PointF;
import android.graphics.Rect;
import android.graphics.RectF;
import android.os.Bundle;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.Parcel;
import android.os.Parcelable;
import android.os.ResultReceiver;
import android.os.UserHandle;
import android.util.SizeF;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

public final class ResultReceiverTest {
    private static void component() {
        ComponentName name = new ComponentName("test.pkg", "test.pkg.Entry");
        Parcel p = Parcel.obtain();
        try {
            ComponentName.writeToParcel(null, p);
            name.writeToParcel(p, 0);
            ComponentName.writeToParcel(name, p);
            p.writeInt(71);
            p.setDataPosition(0);
            if (ComponentName.readFromParcel(p) != null
                    || !name.equals(ComponentName.CREATOR.createFromParcel(p))
                    || !name.equals(ComponentName.readFromParcel(p)) || p.readInt() != 71)
                throw new AssertionError("incorrect ComponentName parcel layout");
        } finally {
            p.recycle();
        }
    }

    private static <T extends Parcelable> void roundTrip(T value, Parcelable.Creator<T> creator) {
        Parcel p = Parcel.obtain();
        try {
            value.writeToParcel(p, 0);
            p.writeInt(71);
            p.setDataPosition(0);
            if (!value.equals(creator.createFromParcel(p)) || p.readInt() != 71)
                throw new AssertionError("incorrect parcel layout for " + value.getClass());
        } finally {
            p.recycle();
        }
    }

    private static void values() {
        roundTrip(new Rect(-1, 2, 9, 18), Rect.CREATOR);
        roundTrip(new RectF(-2.5f, 4.5f, 23.75f, 102.25f), RectF.CREATOR);
        roundTrip(new PointF(-14.25f, 1.5f), PointF.CREATOR);
        roundTrip(Insets.of(1, 2, 4, 8), Insets.CREATOR);
        roundTrip(new SizeF(91.25f, 22.75f), SizeF.CREATOR);
        roundTrip(UserHandle.CURRENT, UserHandle.CREATOR);
        Parcel p = Parcel.obtain();
        try {
            UserHandle.writeToParcel(null, p);
            UserHandle.writeToParcel(UserHandle.ALL, p);
            p.setDataPosition(0);
            if (UserHandle.readFromParcel(p) != null || !UserHandle.ALL.equals(UserHandle.readFromParcel(p)))
                throw new AssertionError("USER_NULL confused with another special handle");
        } finally {
            p.recycle();
        }
    }

    public static void main(String[] args) throws Exception {
        component();
        values();
        Looper.prepare();
        Looper looper = Looper.myLooper();
        List<String> delivered = new ArrayList<>();
        ResultReceiver owner = new ResultReceiver(new Handler(looper)) {
            @Override protected void onReceiveResult(int code, Bundle data) {
                delivered.add(code + ":" + (data == null ? "null" : data.getString("tag")));
            }
        };
        Parcel p = Parcel.obtain();
        Parcel second = Parcel.obtain();
        try {
            owner.writeToParcel(p, 0);
            owner.writeToParcel(second, 0);
            p.setDataPosition(0);
            second.setDataPosition(0);
            IBinder handle = p.readStrongBinder();
            if (handle == null || handle != second.readStrongBinder())
                throw new AssertionError("owner must keep one callback endpoint");
            p.setDataPosition(0);
            byte[] wire = p.meglerMarshallBinders(binder -> {
                if (binder != handle) throw new AssertionError("unexpected export");
                return 1L;
            });
            Parcel inbound = Parcel.meglerUnmarshallBinders(wire, id -> {
                if (id != 1L) throw new AssertionError("unexpected import");
                return handle;
            });
            ResultReceiver copy;
            try { copy = ResultReceiver.CREATOR.createFromParcel(inbound); }
            finally { inbound.recycle(); }
            Bundle data = new Bundle();
            data.putString("tag", "value");
            copy.send(7, data);
            copy.send(8, null);
            if (!delivered.isEmpty()) throw new AssertionError("callback bypassed the Handler");
            looper.quitSafely();
            Looper.loop();
            if (!delivered.equals(Arrays.asList("7:value", "8:null"))) throw new AssertionError(delivered);
        } finally {
            p.recycle();
            second.recycle();
        }
    }
}
