package android.view.textclassifier;

public final class TextClassifierFallbackTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        String text = "a\ud83d\ude00bc";
        TextSelection.Request request = new TextSelection.Request.Builder(text, 1, 3)
                .setIncludeTextClassification(true).build();
        TextClassifier classifier = new TextClassificationManager(null).getTextClassifier();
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
}
