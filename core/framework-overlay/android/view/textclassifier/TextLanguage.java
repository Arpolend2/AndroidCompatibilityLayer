package android.view.textclassifier;

import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;
import java.util.Objects;

public final class TextLanguage implements Parcelable {
    public static final Parcelable.Creator<TextLanguage> CREATOR = megler.Parcels.kept(TextLanguage.class);
    private final String id;
    private final Bundle extras;

    private TextLanguage(String id, Bundle extras) { this.id = id; this.extras = extras; }
    public int describeContents() { return 0; }
    public Bundle getExtras() { return extras; }
    public String getId() { return id; }
    public int getLocaleHypothesisCount() { return 0; }
    public void writeToParcel(Parcel out, int flags) { megler.Parcels.write(out, this); }

    public static final class Builder {
        private Bundle extras;
        private String id;

        public Builder() {}
        public TextLanguage build() { return new TextLanguage(id, extras); }
        public Builder setExtras(Bundle extras) { this.extras = extras; return this; }
        public Builder setId(String id) { this.id = id; return this; }
    }

    public static final class Request implements Parcelable {
        public static final Parcelable.Creator<Request> CREATOR = megler.Parcels.kept(Request.class);
        private final String text;
        private final Bundle extras;
        private SystemTextClassifierMetadata metadata;

        private Request(String text, Bundle extras) { this.text = text; this.extras = extras; }
        public int describeContents() { return 0; }
        public String getCallingPackageName() { return null; }
        public Bundle getExtras() { return extras; }
        public SystemTextClassifierMetadata getSystemTextClassifierMetadata() { return metadata; }
        public CharSequence getText() { return text; }
        public void setSystemTextClassifierMetadata(SystemTextClassifierMetadata metadata) { this.metadata = metadata; }
        public void writeToParcel(Parcel out, int flags) { megler.Parcels.write(out, this); }

        public static final class Builder {
            private final String text;
            private Bundle extras;

            public Builder(CharSequence text) { this.text = Objects.requireNonNull(text, "text").toString(); }
            public Request build() { return new Request(text, extras); }
            public Builder setExtras(Bundle extras) { this.extras = extras; return this; }
        }
    }
}
