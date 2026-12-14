package android.view.textclassifier;

public final class TextClassifierFallbackTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        entityConfig();
        String text = "a\ud83d\ude00bc";
        TextSelection.Request request = new TextSelection.Request.Builder(text, 1, 3)
                .setIncludeTextClassification(true).build();
        TextClassifier classifier = new TextClassificationManager(null).getTextClassifier();
        emptySuggestions(classifier, text);
        for (int i = 0; i < 1000; i++) {
            TextSelection selection = classifier.suggestSelection(request);
            check(selection.getSelectionStartIndex() == 1 && selection.getSelectionEndIndex() == 3,
                    "selection preserves UTF-16 indices");
            check(selection.toBuilder().build().getSelectionEndIndex() == 3, "builder retains selection");
            check(classifier.classifyText(new TextClassification.Request.Builder(text, 1, 3).build())
                    .getActions().isEmpty(), "classification is non-null and has no actions");
        }
        TextSelection legacy = classifier.suggestSelection(text, 3, 5, null);
        check(legacy.getSelectionStartIndex() == 3 && legacy.getSelectionEndIndex() == 5,
                "legacy selection preserves requested range");
        check(classifier.classifyText(text, 1, 3, null).getActions().isEmpty(),
                "legacy classification is non-null");
        check(request.getText() == text && request.getStartIndex() == 1
                && request.getEndIndex() == 3 && request.shouldIncludeTextClassification(),
                "request retains its arguments");
        try {
            new TextSelection.Request.Builder(text, 2, 6);
            throw new AssertionError("invalid range accepted");
        } catch (IllegalArgumentException expected) {}
        System.out.println("TextClassifier fallback tests passed");
    }

    private static void emptySuggestions(TextClassifier classifier, String text) {
        StringBuilder input = new StringBuilder(text);
        TextClassification.Request classification = new TextClassification.Request.Builder(input, 1, 3).build();
        TextLinks.Request linkRequest = new TextLinks.Request.Builder(input).build();
        TextLanguage.Request languageRequest = new TextLanguage.Request.Builder(input).build();
        input.setLength(0);
        check(text.contentEquals(classification.getText()) && classification.getStartIndex() == 1
                && classification.getEndIndex() == 3, "classification request lost its text or range");
        check(TextClassification.EMPTY != null && TextClassification.EMPTY.getActions().isEmpty(),
                "classification has no EMPTY value");
        TextLinks links = classifier.generateLinks(linkRequest);
        check(text.contentEquals(linkRequest.getText()) && text.contentEquals(links.getText()) && links.getLinks().isEmpty()
                && classifier.getMaxGenerateLinksTextLength() >= text.length(), "empty link result lost its source text");
        android.text.SpannableString spans = new android.text.SpannableString(text);
        check(links.apply(spans, TextLinks.APPLY_STRATEGY_REPLACE, link -> {
            throw new AssertionError("an empty result attempted to create a span");
        }) == TextLinks.STATUS_NO_LINKS_FOUND, "reported that empty links were applied");
        check(text.contentEquals(languageRequest.getText()) &&
                classifier.detectLanguage(languageRequest).getLocaleHypothesisCount() == 0,
                "language fallback lost its input or invented a hypothesis");
        check(classifier.suggestConversationActions(new ConversationActions.Request.Builder(
                java.util.Collections.emptyList()).build()).getConversationActions().isEmpty(),
                "conversation fallback invented actions");
    }

    private static void entityConfig() {
        java.util.List<String> defaults = java.util.Arrays.asList("url", "phone");
        java.util.List<String> included = new java.util.ArrayList<>(java.util.Arrays.asList("email", "phone"));
        TextClassifier.EntityConfig config = new TextClassifier.EntityConfig.Builder()
                .setIncludedTypes(included).setExcludedTypes(java.util.Collections.singleton("phone"))
                .setHints(java.util.Collections.singleton(TextClassifier.HINT_TEXT_IS_NOT_EDITABLE)).build();
        included.clear();
        check(config.resolveEntityListModifications(defaults).equals(
                new java.util.LinkedHashSet<>(java.util.Arrays.asList("url", "email"))),
                "entity config lost its included types or ignored exclusions");
        check(TextClassifier.EntityConfig.createWithExplicitEntityList(java.util.Collections.singleton("email"))
                .resolveEntityListModifications(defaults).equals(java.util.Collections.singleton("email")),
                "explicit config included the classifier defaults");
        check(TextClassifier.EntityConfig.create(null, java.util.Collections.singleton("email"),
                java.util.Collections.singleton("phone")).resolveEntityListModifications(defaults).equals(
                new java.util.LinkedHashSet<>(java.util.Arrays.asList("url", "email"))),
                "legacy config ignored includes or exclusions");
        android.os.Parcel parcel = android.os.Parcel.obtain();
        try {
            config.writeToParcel(parcel, 0);
            parcel.setDataPosition(0);
            TextClassifier.EntityConfig copy = TextClassifier.EntityConfig.CREATOR.createFromParcel(parcel);
            check(copy.getHints().equals(config.getHints()) && copy.getExcludedTypes().equals(config.getExcludedTypes())
                    && copy.getIncludedTypes().equals(config.getIncludedTypes()) && copy.shouldIncludeTypesFromTextClassifier(),
                    "entity config changed across the parcel round-trip");
        } finally {
            parcel.recycle();
        }
    }
}
