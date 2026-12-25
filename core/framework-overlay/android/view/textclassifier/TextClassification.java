package android.view.textclassifier;

import android.app.PendingIntent;
import android.app.RemoteAction;
import android.content.Context;
import android.content.Intent;
import android.graphics.drawable.Drawable;
import android.os.Bundle;
import android.os.LocaleList;
import android.os.Parcel;
import android.os.Parcelable;
import android.view.View;
import java.time.ZonedDateTime;
import java.util.ArrayList;
import java.util.Collection;
import java.util.HashMap;
import java.util.List;
import java.util.Objects;

public final class TextClassification implements Parcelable {
    private final HashMap<String, Object> meglerProps = new HashMap<>();
    public static final Parcelable.Creator<TextClassification> CREATOR = megler.Parcels.kept(TextClassification.class);
    public static TextClassification EMPTY = new Builder().build();

    public static View.OnClickListener createIntentOnClickListener(PendingIntent intent) { return null; }
    public static PendingIntent createPendingIntent(Context context, Intent intent, int requestCode) { return null; }
    public int describeContents() { return 0; }
    public List<RemoteAction> getActions() { return new ArrayList<>(); }
    public float getConfidenceScore(String entity) { return 0f; }
    public String getEntity(int index) { return null; }
    public int getEntityCount() { return 0; }
    public Bundle getExtras() { return (Bundle) meglerProps.get("Extras"); }
    public Drawable getIcon() { return (Drawable) meglerProps.get("Icon"); }
    public String getId() { return (String) meglerProps.get("Id"); }
    public Intent getIntent() { return (Intent) meglerProps.get("Intent"); }
    public CharSequence getLabel() { return (CharSequence) meglerProps.get("Label"); }
    public View.OnClickListener getOnClickListener() { return (View.OnClickListener) meglerProps.get("OnClickListener"); }
    public String getText() { return (String) meglerProps.get("Text"); }
    public Builder toBuilder() { return null; }
    public void writeToParcel(Parcel out, int flags) { megler.Parcels.write(out, this); }
    protected TextClassification() {}

    public static final class Builder {
        private final HashMap<String, Object> meglerProps = new HashMap<>();

        public Builder() {}
        public Builder addAction(RemoteAction action) { return this; }
        public Builder addActions(Collection<RemoteAction> actions) { return this; }
        public TextClassification build() {
            TextClassification value = new TextClassification();
            value.meglerProps.putAll(meglerProps);
            return value;
        }
        public Builder clearActions() { return this; }
        public Builder clearEntityTypes() { return this; }
        public Builder setEntityType(String entity, float confidence) { return this; }
        public Builder setExtras(Bundle extras) { meglerProps.put("Extras", extras); return this; }
        public Builder setIcon(Drawable icon) { meglerProps.put("Icon", icon); return this; }
        public Builder setId(String id) { meglerProps.put("Id", id); return this; }
        public Builder setIntent(Intent intent) { meglerProps.put("Intent", intent); return this; }
        public Builder setLabel(String label) { meglerProps.put("Label", label); return this; }
        public Builder setOnClickListener(View.OnClickListener listener) { meglerProps.put("OnClickListener", listener); return this; }
        public Builder setText(String text) { meglerProps.put("Text", text); return this; }
    }

    public static final class Request implements Parcelable {
        public static final Parcelable.Creator<Request> CREATOR = megler.Parcels.kept(Request.class);
        private final CharSequence text;
        private final int start, end;
        private final LocaleList locales;
        private final Bundle extras;
        private final ZonedDateTime referenceTime;
        private SystemTextClassifierMetadata metadata;

        private Request(Builder builder) {
            text = builder.text;
            start = builder.start;
            end = builder.end;
            locales = builder.locales;
            extras = builder.extras;
            referenceTime = builder.referenceTime;
        }

        public int describeContents() { return 0; }
        public String getCallingPackageName() { return null; }
        public LocaleList getDefaultLocales() { return locales; }
        public int getEndIndex() { return end; }
        public Bundle getExtras() { return extras; }
        public ZonedDateTime getReferenceTime() { return referenceTime; }
        public int getStartIndex() { return start; }
        public SystemTextClassifierMetadata getSystemTextClassifierMetadata() { return metadata; }
        public CharSequence getText() { return text; }
        public void setSystemTextClassifierMetadata(SystemTextClassifierMetadata metadata) { this.metadata = metadata; }
        public void writeToParcel(Parcel out, int flags) { megler.Parcels.write(out, this); }

        public static final class Builder {
            private final CharSequence text;
            private final int start, end;
            private LocaleList locales;
            private Bundle extras;
            private ZonedDateTime referenceTime;

            public Builder(CharSequence text, int start, int end) {
                this.text = android.text.TextUtils.stringOrSpannedString(Objects.requireNonNull(text, "text"));
                if (start < 0 || end <= start || end > this.text.length())
                    throw new IllegalArgumentException("Invalid classification range");
                this.start = start;
                this.end = end;
            }
            public Request build() { return new Request(this); }
            public Builder setDefaultLocales(LocaleList locales) { this.locales = locales; return this; }
            public Builder setExtras(Bundle extras) { this.extras = extras; return this; }
            public Builder setReferenceTime(ZonedDateTime time) { referenceTime = time; return this; }
        }
    }
}
