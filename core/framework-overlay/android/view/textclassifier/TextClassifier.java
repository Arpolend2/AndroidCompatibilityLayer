// The generated stub (core/framework/gen-src, tools/compat/genstubs.py) but for NO_OP, which is Android's: a classifier that
// does nothing, never null. Chromium's WebView logs a text selection to the session TextClassificationManager makes, and
// with NO_OP null (and the manager's session with it) a selection in a WebView -- a long press, a double click, a paste into
// Google's sign-in page -- ended the app on a NullPointerException in TextClassifier.onSelectionEvent. EntityConfig is
// Android's, with its Builder; and the default methods answer as Android's do (no links, the selection as asked, an empty
// classification and language, no conversation actions) where they answered null.
package android.view.textclassifier;

import android.os.Parcel;
import android.os.Parcelable;
import java.util.ArrayList;
import java.util.Collection;
import java.util.Collections;
import java.util.LinkedHashSet;
import java.util.List;

@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public interface TextClassifier {
    int CLASSIFIER_TYPE_ANDROID_DEFAULT = 2;
    int CLASSIFIER_TYPE_DEVICE_DEFAULT = 1;
    int CLASSIFIER_TYPE_SELF_PROVIDED = 0;
    int DEFAULT_SYSTEM = 2;
    java.lang.String EXTRA_FROM_TEXT_CLASSIFIER = "android.view.textclassifier.extra.FROM_TEXT_CLASSIFIER";
    java.lang.String EXTRA_SMS_RETRIEVER_HASH_MATCHED_PACKAGE = "sms-retriever-hash-matched-package";
    java.lang.String EXTRA_TEXT_ORIGIN_PACKAGE = "android.view.textclassifier.extra.TEXT_ORIGIN_PACKAGE";
    java.lang.String HINT_TEXT_IS_EDITABLE = "android.text_is_editable";
    java.lang.String HINT_TEXT_IS_NOT_EDITABLE = "android.text_is_not_editable";
    int LOCAL = 0;
    java.lang.String LOG_TAG = "androidtc";
    android.view.textclassifier.TextClassifier NO_OP = new android.view.textclassifier.TextClassifier() {
        @Override public java.lang.String toString() { return "TextClassifier.NO_OP"; }
    };
    int SYSTEM = 1;
    java.lang.String TYPE_ADDRESS = "address";
    java.lang.String TYPE_DATE = "date";
    java.lang.String TYPE_DATE_TIME = "datetime";
    java.lang.String TYPE_DICTIONARY = "dictionary";
    java.lang.String TYPE_EMAIL = "email";
    java.lang.String TYPE_FLIGHT_NUMBER = "flight";
    java.lang.String TYPE_OTHER = "other";
    java.lang.String TYPE_OTP = "otp";
    java.lang.String TYPE_PHONE = "phone";
    java.lang.String TYPE_SMS_RETRIEVER_OTP = "sms_retriever_otp";
    java.lang.String TYPE_UNKNOWN = "";
    java.lang.String TYPE_URL = "url";
    java.lang.String WIDGET_TYPE_CLIPBOARD = "clipboard";
    java.lang.String WIDGET_TYPE_CUSTOM_EDITTEXT = "customedit";
    java.lang.String WIDGET_TYPE_CUSTOM_TEXTVIEW = "customview";
    java.lang.String WIDGET_TYPE_CUSTOM_UNSELECTABLE_TEXTVIEW = "nosel-customview";
    java.lang.String WIDGET_TYPE_EDITTEXT = "edittext";
    java.lang.String WIDGET_TYPE_EDIT_WEBVIEW = "edit-webview";
    java.lang.String WIDGET_TYPE_NOTIFICATION = "notification";
    java.lang.String WIDGET_TYPE_TEXTVIEW = "textview";
    java.lang.String WIDGET_TYPE_UNKNOWN = "unknown";
    java.lang.String WIDGET_TYPE_UNSELECTABLE_TEXTVIEW = "nosel-textview";
    java.lang.String WIDGET_TYPE_WEBVIEW = "webview";
    static java.lang.String typeToString(int p0) { return null; }
    default android.view.textclassifier.TextClassification classifyText(android.view.textclassifier.TextClassification.Request p0) {
        if (p0 == null) throw new NullPointerException("request");
        FallbackDiagnostics.noteClassification();
        return new TextClassification.Builder().build();
    }
    default android.view.textclassifier.TextClassification classifyText(java.lang.CharSequence p0, int p1, int p2, android.os.LocaleList p3) {
        if (p0 == null) throw new NullPointerException("text");
        if (p1 < 0 || p2 <= p1 || p2 > p0.length()) throw new IllegalArgumentException("Invalid classification range");
        FallbackDiagnostics.noteClassification();
        return new TextClassification.Builder().build();
    }
    default void destroy() {}
    default TextLanguage detectLanguage(TextLanguage.Request request) {
        java.util.Objects.requireNonNull(request, "request");
        FallbackDiagnostics.noteNoModel();
        return new TextLanguage.Builder().build();
    }
    default TextLinks generateLinks(TextLinks.Request request) {
        java.util.Objects.requireNonNull(request, "request");
        FallbackDiagnostics.noteNoModel();
        return new TextLinks.Builder(request.getText().toString()).build();
    }
    default int getMaxGenerateLinksTextLength() { return Integer.MAX_VALUE; }
    default boolean isDestroyed() { return false; }
    default void onSelectionEvent(android.view.textclassifier.SelectionEvent p0) {}
    default void onTextClassifierEvent(android.view.textclassifier.TextClassifierEvent p0) {}
    default ConversationActions suggestConversationActions(ConversationActions.Request request) {
        java.util.Objects.requireNonNull(request, "request");
        FallbackDiagnostics.noteNoModel();
        return new ConversationActions(Collections.emptyList(), null);
    }
    default android.view.textclassifier.TextSelection suggestSelection(android.view.textclassifier.TextSelection.Request p0) {
        if (p0 == null) throw new NullPointerException("request");
        FallbackDiagnostics.noteSelection();
        return new TextSelection.Builder(p0.getStartIndex(), p0.getEndIndex()).build();
    }
    default android.view.textclassifier.TextSelection suggestSelection(java.lang.CharSequence p0, int p1, int p2, android.os.LocaleList p3) {
        if (p0 == null) throw new NullPointerException("text");
        if (p1 < 0 || p2 <= p1 || p2 > p0.length()) throw new IllegalArgumentException("Invalid selection range");
        FallbackDiagnostics.noteSelection();
        return new TextSelection.Builder(p1, p2).build();
    }
    final class FallbackDiagnostics {
        private static boolean selection, classification, noModel;
        private FallbackDiagnostics() {}
        static synchronized void noteSelection() {
            if (!selection) {
                selection = true;
                android.util.Log.i("NativeText", "ACL text selection: fallback preserves requested range");
            }
        }
        static synchronized void noteClassification() {
            if (!classification) {
                classification = true;
                android.util.Log.i("NativeText", "ACL text selection: fallback classification has no actions");
            }
        }
        static synchronized void noteNoModel() {
            if (!noModel) {
                noModel = true;
                android.util.Log.i("NativeText", "ACL text selection: fallback has no link or language model");
            }
        }
    }
    final class EntityConfig implements Parcelable {
        private final List<String> included, excluded, hints;
        private final boolean fromClassifier;
        private static final java.util.concurrent.atomic.AtomicBoolean sLoggedEntityConfig =
                new java.util.concurrent.atomic.AtomicBoolean();

        private EntityConfig(Collection<String> included, Collection<String> excluded,
                             Collection<String> hints, boolean fromClassifier) {
            this.included = snapshot(included);
            this.excluded = snapshot(excluded);
            this.hints = snapshot(hints);
            this.fromClassifier = fromClassifier;
        }

        private static List<String> snapshot(Collection<String> values) {
            return values == null ? Collections.emptyList() : Collections.unmodifiableList(new ArrayList<>(values));
        }

        public static EntityConfig create(Collection<String> hints, Collection<String> included,
                                          Collection<String> excluded) {
            return new EntityConfig(included, excluded, hints, true);
        }
        public static EntityConfig createWithExplicitEntityList(Collection<String> types) {
            return new Builder().includeTypesFromTextClassifier(false).setIncludedTypes(types).build();
        }
        public static EntityConfig createWithHints(Collection<String> hints) {
            return new Builder().setHints(hints).build();
        }
        public Collection<String> getHints() { return hints; }
        public Collection<String> getIncludedTypes() { return included; }
        public Collection<String> getExcludedTypes() { return excluded; }
        public boolean shouldIncludeTypesFromTextClassifier() { return fromClassifier; }

        public Collection<String> resolveEntityListModifications(Collection<String> defaults) {
            LinkedHashSet<String> resolved = new LinkedHashSet<>();
            if (fromClassifier && defaults != null) resolved.addAll(defaults);
            resolved.addAll(included);
            resolved.removeAll(excluded);
            return resolved;
        }

        public int describeContents() { return 0; }
        public void writeToParcel(Parcel out, int flags) {
            out.writeStringList(included);
            out.writeStringList(excluded);
            out.writeStringList(hints);
            out.writeInt(fromClassifier ? 1 : 0);
        }
        public static final Parcelable.Creator<EntityConfig> CREATOR = new Parcelable.Creator<EntityConfig>() {
            public EntityConfig createFromParcel(Parcel in) {
                return new EntityConfig(in.createStringArrayList(), in.createStringArrayList(),
                                        in.createStringArrayList(), in.readInt() != 0);
            }
            public EntityConfig[] newArray(int size) { return new EntityConfig[size]; }
        };

        public static final class Builder {
            private Collection<String> included, excluded, hints;
            private boolean fromClassifier = true;

            public Builder setIncludedTypes(Collection<String> types) { included = types; return this; }
            public Builder setExcludedTypes(Collection<String> types) { excluded = types; return this; }
            public Builder setHints(Collection<String> values) { hints = values; return this; }
            public Builder includeTypesFromTextClassifier(boolean include) { fromClassifier = include; return this; }
            public EntityConfig build() {
                EntityConfig config = new EntityConfig(included, excluded, hints, fromClassifier);
                if (sLoggedEntityConfig.compareAndSet(false, true))
                    android.util.Log.i("NativeText", "ACL text selection: built entity configuration");
                return config;
            }
        }
    }
    public static final class Utils {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public Utils() {}
        public static android.view.textclassifier.TextLinks generateLegacyLinks(android.view.textclassifier.TextLinks.Request p0) { return null; }
        public static java.lang.String getSubString(java.lang.String p0, int p1, int p2, int p3) { return null; }
    }
}
