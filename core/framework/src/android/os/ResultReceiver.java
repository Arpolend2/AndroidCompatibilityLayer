package android.os;

/**
 * As Android's: a receiver made by its owner is local and hands send() to onReceiveResult, on its handler if it has one. Written
 * into a parcel it is a binder (made once) that carries send() back to it; read from a parcel (CREATOR) it is a receiver that
 * is not local, whose send() goes through that binder. androidx's credentials library copies the receiver it hands Google Play
 * services' hidden activity so (CredentialProviderBaseController.toIpcFriendlyResultReceiver: writeToParcel, then
 * ResultReceiver.CREATOR.createFromParcel), and with the CREATOR left null WhatsApp ended as it offered to make a passkey.
 */
public class ResultReceiver implements Parcelable {
    private static final String DESCRIPTOR = "com.android.internal.os.IResultReceiver";
    private final boolean mLocal;
    private final Handler mHandler;
    private IBinder mReceiver;

    public ResultReceiver(Handler handler) { mLocal = true; mHandler = handler; }
    private ResultReceiver(Parcel in) { mLocal = false; mHandler = null; mReceiver = in.readStrongBinder(); }

    public void send(int code, Bundle data) {
        if (mLocal) {
            deliver(code, data);
            return;
        }
        if (mReceiver == null) return;
        Parcel p = Parcel.obtain();
        try {
            p.writeInterfaceToken(DESCRIPTOR);
            p.writeInt(code);
            p.writeInt(data != null ? 1 : 0);
            if (data != null) data.writeToParcel(p, 0);
            if (!mReceiver.transact(IBinder.FIRST_CALL_TRANSACTION, p, null, IBinder.FLAG_ONEWAY))
                android.util.Log.w("ResultReceiver", "Binder did not handle result delivery");
        } catch (RemoteException e) {
            android.util.Log.w("ResultReceiver", "Binder result delivery failed", e);
        } finally {
            p.recycle();
        }
    }

    private void deliver(int code, Bundle data) {
        if (mHandler != null) mHandler.post(() -> onReceiveResult(code, data));
        else onReceiveResult(code, data);
    }
    protected void onReceiveResult(int code, Bundle data) {}
    @Override public int describeContents() { return 0; }
    @Override public synchronized void writeToParcel(Parcel out, int flags) {
        if (mLocal && mReceiver == null) mReceiver = new Receiver();
        out.writeStrongBinder(mReceiver);
    }

    public static final Parcelable.Creator<ResultReceiver> CREATOR = new Parcelable.Creator<ResultReceiver>() {
        @Override public ResultReceiver createFromParcel(Parcel in) { return new ResultReceiver(in); }
        @Override public ResultReceiver[] newArray(int size) { return new ResultReceiver[size]; }
    };

    private final class Receiver extends Binder {
        Receiver() { super(DESCRIPTOR); }

        @Override protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
            if (code != IBinder.FIRST_CALL_TRANSACTION) return super.onTransact(code, data, reply, flags);
            data.enforceInterface(DESCRIPTOR);
            int result = data.readInt();
            Bundle extras = data.readInt() != 0 ? Bundle.CREATOR.createFromParcel(data) : null;
            deliver(result, extras);
            return true;
        }
    }
}
