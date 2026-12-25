package android.view.textclassifier;

@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public final class TextSelection implements android.os.Parcelable {
    private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
    public static final android.os.Parcelable.Creator<TextSelection> CREATOR = megler.Parcels.kept(TextSelection.class);
    public int describeContents() { return 0; }
    public float getConfidenceScore(String entity) { return 0f; }
    public String getEntity(int index) { return null; }
    public int getEntityCount() { return 0; }
    public android.os.Bundle getExtras() { return (android.os.Bundle) meglerProps.get("Extras"); }
    public String getId() { return (String) meglerProps.get("Id"); }
    public int getSelectionEndIndex() { return (Integer) meglerProps.get("SelectionEndIndex"); }
    public int getSelectionStartIndex() { return (Integer) meglerProps.get("SelectionStartIndex"); }
    public TextClassification getTextClassification() { return (TextClassification) meglerProps.get("TextClassification"); }
    public Builder toBuilder() {
        Builder builder = new Builder(getSelectionStartIndex(), getSelectionEndIndex());
        builder.meglerProps.putAll(meglerProps);
        return builder;
    }
    public void writeToParcel(android.os.Parcel parcel, int flags) { megler.Parcels.write(parcel, this); }
    private TextSelection() {}

    public static final class Builder {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public Builder(int start, int end) {
            if (start < 0 || end <= start) throw new IllegalArgumentException("Invalid selection range");
            meglerProps.put("SelectionStartIndex", start);
            meglerProps.put("SelectionEndIndex", end);
        }
        public TextSelection build() { TextSelection value = new TextSelection(); value.meglerProps.putAll(meglerProps); return value; }
        public Builder setEntityType(String entity, float score) { return this; }
        public Builder setExtras(android.os.Bundle extras) { meglerProps.put("Extras", extras); return this; }
        public Builder setId(String id) { meglerProps.put("Id", id); return this; }
        public Builder setTextClassification(TextClassification classification) { meglerProps.put("TextClassification", classification); return this; }
    }

    public static final class Request implements android.os.Parcelable {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public static final android.os.Parcelable.Creator<Request> CREATOR = megler.Parcels.kept(Request.class);
        public int describeContents() { return 0; }
        public String getCallingPackageName() { return (String) meglerProps.get("CallingPackageName"); }
        public android.os.LocaleList getDefaultLocales() { return (android.os.LocaleList) meglerProps.get("DefaultLocales"); }
        public int getEndIndex() { return (Integer) meglerProps.get("EndIndex"); }
        public android.os.Bundle getExtras() { return (android.os.Bundle) meglerProps.get("Extras"); }
        public int getStartIndex() { return (Integer) meglerProps.get("StartIndex"); }
        public SystemTextClassifierMetadata getSystemTextClassifierMetadata() { return (SystemTextClassifierMetadata) meglerProps.get("SystemTextClassifierMetadata"); }
        public CharSequence getText() { return (CharSequence) meglerProps.get("Text"); }
        public boolean isDarkLaunchAllowed() { return Boolean.TRUE.equals(meglerProps.get("DarkLaunchAllowed")); }
        public void setSystemTextClassifierMetadata(SystemTextClassifierMetadata metadata) { meglerProps.put("SystemTextClassifierMetadata", metadata); }
        public boolean shouldIncludeTextClassification() { return Boolean.TRUE.equals(meglerProps.get("IncludeTextClassification")); }
        public void writeToParcel(android.os.Parcel parcel, int flags) { megler.Parcels.write(parcel, this); }
        private Request() {}
        public static final class Builder {
            private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
            public Builder(CharSequence text, int start, int end) {
                if (text == null) throw new NullPointerException("text");
                if (start < 0 || end <= start || end > text.length()) throw new IllegalArgumentException("Invalid selection range");
                meglerProps.put("Text", text);
                meglerProps.put("StartIndex", start);
                meglerProps.put("EndIndex", end);
            }
            public Request build() { Request value = new Request(); value.meglerProps.putAll(meglerProps); return value; }
            public Builder setDarkLaunchAllowed(boolean allowed) { meglerProps.put("DarkLaunchAllowed", allowed); return this; }
            public Builder setDefaultLocales(android.os.LocaleList locales) { meglerProps.put("DefaultLocales", locales); return this; }
            public Builder setExtras(android.os.Bundle extras) { meglerProps.put("Extras", extras); return this; }
            public Builder setIncludeTextClassification(boolean include) { meglerProps.put("IncludeTextClassification", include); return this; }
        }
    }
}
