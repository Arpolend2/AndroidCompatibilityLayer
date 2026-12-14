import android.content.Context;
import android.view.View;
import android.view.inputmethod.EditorInfo;
import android.widget.AutoCompleteTextView;
import android.widget.ImageView;
import android.widget.SearchView;

public class SearchViewTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        Context context = new Context();
        context.resources.query = 101;
        context.resources.close = 102;
        SearchView search = new SearchView(context);
        View field = search.findViewById(101);
        View close = search.findViewById(102);
        check(field instanceof SearchView.SearchAutoComplete, "query type and id");
        check(close instanceof ImageView, "close type and id");
        AutoCompleteTextView query = (AutoCompleteTextView) field;
        check(!query.enoughToFilter(), "no suggestions");
        query.setImeOptions(query.getImeOptions() | EditorInfo.IME_FLAG_NO_EXTRACT_UI);
        search.setQuery("cats", false);
        check("cats".contentEquals(search.getQuery()) && "cats".contentEquals(query.getText()), "query is shared");
        check((search.getImeOptions() & EditorInfo.IME_FLAG_NO_EXTRACT_UI) != 0, "IME options");
        close.performClick();
        check(search.getQuery().length() == 0, "close clears query");
        check(query.onCreateInputConnection(new EditorInfo()) != null, "input inherited from parent");
        try {
            SearchView.SearchAutoComplete.class.getDeclaredMethod("onCreateInputConnection", EditorInfo.class);
            throw new AssertionError("query must not override input connection");
        } catch (NoSuchMethodException expected) {}
        try {
            SearchView.SearchAutoComplete.class.getDeclaredMethod("onFocusChanged", boolean.class, int.class, android.graphics.Rect.class);
            throw new AssertionError("query must not override focus");
        } catch (NoSuchMethodException expected) {}
        check("ACL SearchView: platform ids ready".equals(android.util.Log.last), "ready diagnostic");
        java.lang.reflect.Field logged = SearchView.class.getDeclaredField("sSearchIdsLogged");
        logged.setAccessible(true);
        logged.setBoolean(null, false);
        Context missing = new Context();
        missing.resources.close = 102;
        SearchView noQueryId = new SearchView(missing);
        check(noQueryId.findViewById(0) == null && noQueryId.findViewById(View.NO_ID) == null, "missing id is NO_ID");
        check(noQueryId.findViewById(102) instanceof ImageView, "available id retained");
        check("ACL SearchView: platform ids missing".equals(android.util.Log.last), "missing diagnostic");
        System.out.println("SearchView host test passed (Android dependencies are stubs)");
    }
}
