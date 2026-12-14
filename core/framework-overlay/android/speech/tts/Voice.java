// Overlay of core/framework/gen-src/android/speech/tts/Voice.java (tools/build-framework.sh). It differs in being Android's:
// the generated stub kept nothing it was made with, and every voice had no name and no locale (megler.Speech makes one of
// each voice Windows has).
package android.speech.tts;

import android.os.Parcel;
import android.os.Parcelable;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.Locale;
import java.util.Set;

public class Voice implements Parcelable {
    public static final int QUALITY_VERY_LOW = 100, QUALITY_LOW = 200, QUALITY_NORMAL = 300, QUALITY_HIGH = 400, QUALITY_VERY_HIGH = 500;
    public static final int LATENCY_VERY_LOW = 100, LATENCY_LOW = 200, LATENCY_NORMAL = 300, LATENCY_HIGH = 400, LATENCY_VERY_HIGH = 500;

    private final String mName;
    private final Locale mLocale;
    private final int mQuality, mLatency;
    private final boolean mRequiresNetworkConnection;
    private final Set<String> mFeatures;

    public Voice(String name, Locale locale, int quality, int latency, boolean requiresNetworkConnection, Set<String> features) {
        mName = name;
        mLocale = locale;
        mQuality = quality;
        mLatency = latency;
        mRequiresNetworkConnection = requiresNetworkConnection;
        mFeatures = features;
    }

    private Voice(Parcel in) {
        mName = in.readString();
        mLocale = (Locale) in.readSerializable();
        mQuality = in.readInt();
        mLatency = in.readInt();
        mRequiresNetworkConnection = in.readByte() == 1;
        mFeatures = new HashSet<>();
        String[] features = in.readStringArray();
        if (features != null) Collections.addAll(mFeatures, features);
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeString(mName);
        dest.writeSerializable(mLocale);
        dest.writeInt(mQuality);
        dest.writeInt(mLatency);
        dest.writeByte((byte) (mRequiresNetworkConnection ? 1 : 0));
        dest.writeStringList(new ArrayList<>(mFeatures == null ? Collections.<String>emptySet() : mFeatures));
    }

    @Override public int describeContents() { return 0; }

    public static final Parcelable.Creator<Voice> CREATOR = new Parcelable.Creator<Voice>() {
        @Override public Voice createFromParcel(Parcel in) { return new Voice(in); }
        @Override public Voice[] newArray(int size) { return new Voice[size]; }
    };

    public Locale getLocale() { return mLocale; }
    public int getQuality() { return mQuality; }
    public int getLatency() { return mLatency; }
    public boolean isNetworkConnectionRequired() { return mRequiresNetworkConnection; }
    public String getName() { return mName; }
    public Set<String> getFeatures() { return mFeatures; }

    @Override
    public String toString() {
        return "Voice[Name: " + mName + ", locale: " + mLocale + ", quality: " + mQuality + ", latency: " + mLatency + ", requiresNetwork: "
            + mRequiresNetworkConnection + ", features: " + mFeatures + "]";
    }

    @Override
    public int hashCode() {
        int r = 31 + (mFeatures == null ? 0 : mFeatures.hashCode());
        r = 31 * r + mLatency;
        r = 31 * r + (mLocale == null ? 0 : mLocale.hashCode());
        r = 31 * r + (mName == null ? 0 : mName.hashCode());
        r = 31 * r + mQuality;
        return 31 * r + (mRequiresNetworkConnection ? 1231 : 1237);
    }

    @Override
    public boolean equals(Object obj) {
        if (this == obj) return true;
        if (obj == null || getClass() != obj.getClass()) return false;
        Voice o = (Voice) obj;
        return java.util.Objects.equals(mFeatures, o.mFeatures) && mLatency == o.mLatency && java.util.Objects.equals(mLocale, o.mLocale)
            && java.util.Objects.equals(mName, o.mName) && mQuality == o.mQuality && mRequiresNetworkConnection == o.mRequiresNetworkConnection;
    }
}
