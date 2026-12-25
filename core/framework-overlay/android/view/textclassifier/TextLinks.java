package android.view.textclassifier;

import android.os.Bundle;
import android.os.LocaleList;
import android.os.Parcel;
import android.os.Parcelable;
import android.text.Spannable;
import android.text.style.ClickableSpan;
import android.view.View;
import java.time.ZonedDateTime;
import java.util.Collection;
import java.util.Collections;
import java.util.Map;
import java.util.Objects;
import java.util.function.Function;

public final class TextLinks implements Parcelable {
    public static final int APPLY_STRATEGY_IGNORE = 0;
    public static final int APPLY_STRATEGY_REPLACE = 1;
    public static final int STATUS_LINKS_APPLIED = 0;
    public static final int STATUS_NO_LINKS_FOUND = 1;
    public static final int STATUS_NO_LINKS_APPLIED = 2;
    public static final int STATUS_DIFFERENT_TEXT = 3;
    public static final int STATUS_UNSUPPORTED_CHARACTER = 4;
    public static final Parcelable.Creator<TextLinks> CREATOR = megler.Parcels.kept(TextLinks.class);

    private final String text;
    private final Bundle extras;

    private TextLinks(String text, Bundle extras) {
        this.text = text;
        this.extras = extras;
    }

    public int apply(Spannable text, int strategy, Function<TextLink, TextLinkSpan> spanFactory) {
        Objects.requireNonNull(text, "text");
        return STATUS_NO_LINKS_FOUND;
    }
    public int describeContents() { return 0; }
    public Bundle getExtras() { return extras; }
    public Collection<TextLink> getLinks() { return Collections.emptyList(); }
    public CharSequence getText() { return text; }
    public void writeToParcel(Parcel out, int flags) { megler.Parcels.write(out, this); }

    public static final class Builder {
        private final String text;
        private Bundle extras;

        public Builder(String text) { this.text = Objects.requireNonNull(text, "text"); }
        public Builder addLink(int start, int end, Map<String, Float> scores) { return this; }
        public Builder addLink(int start, int end, Map<String, Float> scores, Bundle extras) { return this; }
        public TextLinks build() { return new TextLinks(text, extras); }
        public Builder clearTextLinks() { return this; }
        public Builder setExtras(Bundle extras) { this.extras = extras; return this; }
    }

    public static final class Request implements Parcelable {
        public static final Parcelable.Creator<Request> CREATOR = megler.Parcels.kept(Request.class);
        private final String text;
        private final LocaleList locales;
        private final TextClassifier.EntityConfig config;
        private final Bundle extras;
        private final ZonedDateTime referenceTime;
        private final boolean legacyFallback;
        private SystemTextClassifierMetadata metadata;

        private Request(Builder builder) {
            text = builder.text;
            locales = builder.locales;
            config = builder.config;
            extras = builder.extras;
            referenceTime = builder.referenceTime;
            legacyFallback = builder.legacyFallback;
        }

        public int describeContents() { return 0; }
        public String getCallingPackageName() { return null; }
        public LocaleList getDefaultLocales() { return locales; }
        public TextClassifier.EntityConfig getEntityConfig() { return config; }
        public Bundle getExtras() { return extras; }
        public ZonedDateTime getReferenceTime() { return referenceTime; }
        public SystemTextClassifierMetadata getSystemTextClassifierMetadata() { return metadata; }
        public CharSequence getText() { return text; }
        public boolean isLegacyFallback() { return legacyFallback; }
        public void setSystemTextClassifierMetadata(SystemTextClassifierMetadata metadata) { this.metadata = metadata; }
        public void writeToParcel(Parcel out, int flags) { megler.Parcels.write(out, this); }

        public static final class Builder {
            private final String text;
            private LocaleList locales;
            private TextClassifier.EntityConfig config;
            private Bundle extras;
            private ZonedDateTime referenceTime;
            private boolean legacyFallback;

            public Builder(CharSequence text) { this.text = Objects.requireNonNull(text, "text").toString(); }
            public Request build() { return new Request(this); }
            public Builder setDefaultLocales(LocaleList locales) { this.locales = locales; return this; }
            public Builder setEntityConfig(TextClassifier.EntityConfig config) { this.config = config; return this; }
            public Builder setExtras(Bundle extras) { this.extras = extras; return this; }
            public Builder setLegacyFallback(boolean allowed) { legacyFallback = allowed; return this; }
            public Builder setReferenceTime(ZonedDateTime time) { referenceTime = time; return this; }
        }
    }

    public static final class TextLink implements Parcelable {
        public static final Parcelable.Creator<TextLink> CREATOR = megler.Parcels.kept(TextLink.class);
        protected TextLink() {}
        public int describeContents() { return 0; }
        public float getConfidenceScore(String entity) { return 0f; }
        public int getEnd() { return 0; }
        public String getEntity(int index) { return null; }
        public int getEntityCount() { return 0; }
        public Bundle getExtras() { return null; }
        public int getStart() { return 0; }
        public void writeToParcel(Parcel out, int flags) { megler.Parcels.write(out, this); }
    }

    public static class TextLinkSpan extends ClickableSpan {
        public static final int INVOCATION_METHOD_KEYBOARD = 1;
        public static final int INVOCATION_METHOD_TOUCH = 0;
        public static final int INVOCATION_METHOD_UNSPECIFIED = -1;
        private final TextLink link;

        public TextLinkSpan(TextLink link) { this.link = link; }
        public TextLink getTextLink() { return link; }
        public String getUrl() { return null; }
        public void onClick(View widget) {}
        public void onClick(View widget, int invocationMethod) {}
        TextLinkSpan() { this(null); }
    }
}
