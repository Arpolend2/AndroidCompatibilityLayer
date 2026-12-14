package android.nfc;

import android.nfc.tech.TagTechnology;
import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;
import java.io.IOException;
import java.util.Arrays;

public final class Tag implements Parcelable {
    private final byte[] id;
    private int[] technologies;
    private String[] technologyNames;
    private Bundle[] extras;
    private final int serviceHandle;
    private final long cookie;
    private final INfcTag service;
    private int connectedTechnology = -1;
    private int maxTransceive = 253;
    private NdefMessage cachedNdef;
    private static boolean reported;

    public Tag(byte[] id, int[] technologies, Bundle[] extras, int serviceHandle,
               long cookie, INfcTag service) {
        if (technologies == null) throw new IllegalArgumentException("technologies cannot be null");
        this.id = id == null ? new byte[0] : id;
        this.technologies = Arrays.copyOf(technologies, technologies.length);
        this.technologyNames = new String[technologies.length];
        for (int i = 0; i < technologies.length; i++) technologyNames[i] = technologyName(technologies[i]);
        this.extras = extras == null ? new Bundle[technologies.length] : Arrays.copyOf(extras, technologies.length);
        for (int i = 0; i < this.technologies.length; i++) {
            if (this.technologies[i] == TagTechnology.NDEF && this.extras[i] != null)
                cachedNdef = this.extras[i].getParcelable("ndefmsg");
        }
        this.serviceHandle = serviceHandle;
        this.cookie = cookie;
        this.service = service;
        synchronized (Tag.class) {
            if (!reported) {
                reported = true;
                android.util.Log.i("Megler", "ACL NFC: tag metadata available");
            }
        }
    }

    Tag() { this(null, new int[0], null, 0, 0, null); }

    public static Tag createMockTag(byte[] id, int[] technologies, Bundle[] extras, long cookie) {
        return new Tag(id, technologies, extras, 0, cookie, null);
    }

    private static String technologyName(int technology) {
        switch (technology) {
        case TagTechnology.NFC_A: return "android.nfc.tech.NfcA";
        case TagTechnology.NFC_B: return "android.nfc.tech.NfcB";
        case TagTechnology.ISO_DEP: return "android.nfc.tech.IsoDep";
        case TagTechnology.NFC_F: return "android.nfc.tech.NfcF";
        case TagTechnology.NFC_V: return "android.nfc.tech.NfcV";
        case TagTechnology.NDEF: return "android.nfc.tech.Ndef";
        case TagTechnology.NDEF_FORMATABLE: return "android.nfc.tech.NdefFormatable";
        case TagTechnology.MIFARE_CLASSIC: return "android.nfc.tech.MifareClassic";
        case TagTechnology.MIFARE_ULTRALIGHT: return "android.nfc.tech.MifareUltralight";
        case TagTechnology.NFC_BARCODE: return "android.nfc.tech.NfcBarcode";
        default: throw new IllegalArgumentException("Unknown tech type " + technology);
        }
    }

    public byte[] getId() { return id; }
    public String[] getTechList() { return technologyNames; }
    public int[] getTechCodeList() { return technologies; }
    public int getServiceHandle() { return serviceHandle; }
    public long getCookie() { return cookie; }
    public INfcTag getTagService() { return service; }
    public boolean hasTech(int technology) {
        for (int value : technologies) if (value == technology) return true;
        return false;
    }
    public Bundle getTechExtras(int technology) {
        for (int i = 0; i < technologies.length; i++) if (technologies[i] == technology) return extras[i];
        return null;
    }
    public synchronized boolean setConnectedTechnology(int technology) {
        if (connectedTechnology != -1 && connectedTechnology != technology) return false;
        connectedTechnology = technology;
        return true;
    }
    public synchronized int getConnectedTechnology() { return connectedTechnology; }
    public synchronized void setTechnologyDisconnected() { connectedTechnology = -1; }

    public Tag rediscover() throws IOException {
        if (getConnectedTechnology() != -1) throw new IllegalStateException("Close the connected technology first");
        if (serviceHandle != 0 && megler.Nfc.present(serviceHandle)) return this;
        throw new IOException("NFC tag service is unavailable");
    }

    public static Tag meglerOf(int handle, int techs, byte[] id, int atqa, int sak, byte[] isoDep, int maxTransceive) {
        java.util.ArrayList<Integer> codes = new java.util.ArrayList<>();
        java.util.ArrayList<Bundle> data = new java.util.ArrayList<>();
        for (int tech = 1; tech <= TagTechnology.NFC_BARCODE; tech++) {
            if ((techs & (1 << tech)) == 0 || tech == TagTechnology.NDEF) continue;
            Bundle properties = null;
            if (tech == TagTechnology.NFC_A) {
                properties = new Bundle();
                properties.putByteArray("atqa", atqa < 0 ? null : new byte[] {(byte) atqa, (byte) (atqa >> 8)});
                properties.putShort("sak", (short) sak);
            } else if (tech == TagTechnology.ISO_DEP) {
                properties = new Bundle();
                properties.putByteArray((techs & (1 << TagTechnology.NFC_B)) != 0 ? "hiresp" : "histbytes", isoDep);
            }
            codes.add(tech);
            data.add(properties);
        }
        int[] list = new int[codes.size()];
        for (int i = 0; i < list.length; i++) list[i] = codes.get(i);
        Tag tag = new Tag(id, list, data.toArray(new Bundle[0]), handle, android.os.SystemClock.elapsedRealtime(), null);
        tag.maxTransceive = maxTransceive > 0 ? maxTransceive : 253;
        return tag;
    }

    public synchronized void meglerNdef(int type, int maxSize, int cardState, NdefMessage message) {
        if (hasTech(TagTechnology.NDEF)) return;
        cachedNdef = message;
        Bundle data = new Bundle();
        data.putParcelable("ndefmsg", message);
        data.putInt("ndefmaxlength", maxSize);
        data.putInt("ndefcardstate", cardState);
        data.putInt("ndeftype", type);
        int n = technologies.length;
        technologies = Arrays.copyOf(technologies, n + 1);
        technologyNames = Arrays.copyOf(technologyNames, n + 1);
        extras = Arrays.copyOf(extras, n + 1);
        technologies[n] = TagTechnology.NDEF;
        technologyNames[n] = technologyName(TagTechnology.NDEF);
        extras[n] = data;
    }
    public NdefMessage meglerCachedNdef() { return cachedNdef; }
    public int meglerMaxTransceive() { return maxTransceive; }

    @Override public int describeContents() { return 0; }
    @Override public String toString() { return "TAG: Tech " + Arrays.toString(technologyNames); }
    @Override public void writeToParcel(Parcel dest, int flags) {
        if (service != null) throw new IllegalStateException("NFC tag service parceling is not supported");
        dest.writeInt(id.length);
        dest.writeByteArray(id);
        dest.writeInt(technologies.length);
        dest.writeIntArray(technologies);
        dest.writeTypedArray(extras, flags);
        dest.writeInt(serviceHandle);
        dest.writeLong(cookie);
        dest.writeInt(0);
    }

    public static final Parcelable.Creator<Tag> CREATOR = new Parcelable.Creator<Tag>() {
        @Override public Tag createFromParcel(Parcel in) {
            byte[] id = new byte[in.readInt()];
            in.readByteArray(id);
            int[] technologies = new int[in.readInt()];
            in.readIntArray(technologies);
            Bundle[] extras = in.createTypedArray(Bundle.CREATOR);
            int handle = in.readInt();
            long cookie = in.readLong();
            if (in.readInt() != 0) throw new IllegalStateException("NFC tag service parceling is not supported");
            return new Tag(id, technologies, extras, handle, cookie, null);
        }
        @Override public Tag[] newArray(int size) { return new Tag[size]; }
    };
}
