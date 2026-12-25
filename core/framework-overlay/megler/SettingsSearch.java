// Megler: new in the overlay. The search of Android's own Settings (AOSP 9: its toolbar's "Search settings" and the
// magnifier of each screen's bar), which on Android 9 is another app's, Settings Intelligence
// (com.android.settings.intelligence: com.android.settings.action.SETTINGS_SEARCH), shown by Megler over Settings
// (megler.SystemScreens, megler.AppRunner.startActivity) from Settings' own index.
//
// Why. Nothing answered the intent: Settings 9 starts it with no check of its own (SearchMenuController,
// SearchFeatureProvider.initSearchToolbar), and ended on the ActivityNotFoundException (Megler 778, the owner's HP Elite x3,
// from Bluetooth's "Pair new device"). Android 10 and later hide both where Settings Intelligence is not there; Android 9
// has nothing in its stead, and a phone of it always has that app.
//
// What it searches is what Settings Intelligence indexes, from Settings itself: Settings' SearchIndexablesProvider (its
// own provider, authority com.android.settings, in this process) gives the preference screens (XML resources, each with
// the fragment that shows it), the entries written in code (raw data) and the keys of what is not there on this phone
// (non-indexable keys). Each screen's XML is read for its preferences' titles, summaries, keys and keywords, as Settings
// Intelligence's IndexDataConverter reads them; what is not there is left out. Typed text is looked for in the titles first,
// then the keywords, summaries and the screens' titles. A result opens its screen as Settings' SearchResultTrampoline opens
// one: SubSettings with the fragment, its title, and the preference's key in its arguments (":settings:fragment_args_key"),
// by which Settings scrolls to the preference and highlights it -- or, for an entry that names no fragment, its intent.
// Back from there comes back to the results, as on Android. Not here: Settings Intelligence's saved queries, its
// suggestions, and results from other apps' providers.
package megler;

import android.app.Activity;
import android.content.Intent;
import android.content.res.XmlResourceParser;
import android.database.Cursor;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Bundle;
import android.text.Editable;
import android.text.TextWatcher;
import android.util.TypedValue;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.BaseAdapter;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.Locale;

public final class SettingsSearch extends Activity {
    static final String ACTION = "com.android.settings.action.SETTINGS_SEARCH";
    private static final String SETTINGS = "com.android.settings";
    private static final String ANDROID = "http://schemas.android.com/apk/res/android";
    /* android:title, android:summary, android:key, by their numbers (a shrunk XML may have only those) */
    private static final int ATTR_TITLE = 0x01010001, ATTR_SUMMARY = 0x010101e9, ATTR_KEY = 0x0101000d;
    private static final int MAX_RESULTS = 60;

    /** Whether `i` asks for Settings' search, from Android's Settings itself (its index is of its own process). */
    static boolean asks(Intent i) {
        return ACTION.equals(i.getAction()) && SETTINGS.equals(Native.packageName());
    }

    /* A preference of a screen, or an entry written in code. */
    private static final class Item {
        String title, summary, keywords, screen, key, fragment, action, targetPackage, targetClass;
        String titleLow, restLow;
    }

    private final ArrayList<Item> mAll = new ArrayList<>();
    private final ArrayList<Item> mShown = new ArrayList<>();
    private volatile boolean mIndexed;
    private EditText mQuery;
    private TextView mSaid;
    private Adapter mAdapter;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        String hint = settingsString("search_menu", "Search settings");
        setTitle(hint);
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        int pad = dp(16);
        mQuery = new EditText(this);
        mQuery.setHint(hint);
        mQuery.setSingleLine(true);
        mQuery.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void onTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void afterTextChanged(Editable s) { filter(); }
        });
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.setMargins(pad, pad, pad, dp(8));
        column.addView(mQuery, lp);
        mSaid = new TextView(this);
        mSaid.setPadding(pad, dp(8), pad, dp(8));
        mSaid.setAlpha(0.7f);
        column.addView(mSaid, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        ListView list = new ListView(this);
        mAdapter = new Adapter();
        list.setAdapter(mAdapter);
        list.setOnItemClickListener((parent, view, position, id) -> open(mShown.get(position)));
        column.addView(list, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        setContentView(column);
        getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE);
        filter();
        Thread t = new Thread(() -> {
            long t0 = System.currentTimeMillis();
            ArrayList<Item> all = new ArrayList<>();
            int screens = index(all);
            android.util.Log.i("Megler", "Settings' search: " + all.size() + " entries of " + screens + " screens indexed in "
                    + (System.currentTimeMillis() - t0) + " ms");
            runOnUiThread(() -> {
                mAll.clear();
                mAll.addAll(all);
                mIndexed = true;
                filter();
            });
        }, "settings-search-index");
        t.setDaemon(true);
        t.start();
    }

    /*
     * The field takes the focus and the keyboard once the window is there, as a search screen's does (and as a fallback a
     * moment after it is resumed): asked in onCreate, the field thought it had the focus and the window, made later, did not
     * know of it -- typed text went nowhere until the field was tapped.
     */
    private boolean mFocusAsked;
    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) focusField();
    }
    @Override
    protected void onResume() {
        super.onResume();
        mQuery.postDelayed(this::focusField, 300);
    }
    private void focusField() {
        if (mFocusAsked || getWindow().getDecorView().getParent() == null && !mQuery.isAttachedToWindow()) return;
        mFocusAsked = true;
        // (a field that thinks it has the focus already gives it again, so that the window takes it)
        if (mQuery.isFocused()) mQuery.clearFocus();
        mQuery.requestFocus();
        android.view.inputmethod.InputMethodManager imm = (android.view.inputmethod.InputMethodManager) getSystemService(INPUT_METHOD_SERVICE);
        if (imm != null) imm.showSoftInput(mQuery, 0);
    }

    // ---- the index, as Settings Intelligence makes it from Settings' SearchIndexablesProvider

    private int index(ArrayList<Item> out) {
        HashSet<String> hidden = new HashSet<>();
        try (Cursor c = query("non_indexables_key")) {
            int k = c != null ? c.getColumnIndex("key") : -1;
            while (c != null && k >= 0 && c.moveToNext()) hidden.add(c.getString(k));
        } catch (RuntimeException e) {
            android.util.Log.w("Megler", "Settings' search: the keys of what is not here could not be read", e);
        }
        int screens = 0;
        try (Cursor c = query("indexables_xml_res")) {
            while (c != null && c.moveToNext()) {
                int xml = c.getInt(c.getColumnIndex("xmlResId"));
                if (xml == 0) continue;
                Item base = new Item();
                base.fragment = string(c, "className");
                base.action = string(c, "intentAction");
                base.targetPackage = string(c, "intentTargetPackage");
                base.targetClass = string(c, "intentTargetClass");
                try {
                    readXml(xml, base, hidden, out);
                    screens++;
                } catch (Exception e) {
                    android.util.Log.w("Megler", "Settings' search: the screen 0x" + Integer.toHexString(xml) + " (" + base.fragment + ") could not be read: " + e);
                }
            }
        } catch (RuntimeException e) {
            android.util.Log.w("Megler", "Settings' search: its screens could not be read", e);
        }
        try (Cursor c = query("indexables_raw")) {
            while (c != null && c.moveToNext()) {
                Item i = new Item();
                i.title = string(c, "title");
                i.summary = string(c, "summaryOn");
                i.keywords = string(c, "keywords");
                i.screen = string(c, "screenTitle");
                i.key = string(c, "key");
                i.fragment = string(c, "className");
                i.action = string(c, "intentAction");
                i.targetPackage = string(c, "intentTargetPackage");
                i.targetClass = string(c, "intentTargetClass");
                if (i.title != null && (i.key == null || !hidden.contains(i.key))) add(i, out);
            }
        } catch (RuntimeException e) {
            android.util.Log.w("Megler", "Settings' search: its entries written in code could not be read", e);
        }
        return screens;
    }

    private Cursor query(String path) {
        return getContentResolver().query(Uri.parse("content://" + SETTINGS + "/settings/" + path), null, null, null, null);
    }

    private static String string(Cursor c, String column) {
        int i = c.getColumnIndex(column);
        String s = i >= 0 ? c.getString(i) : null;
        return s == null || s.isEmpty() ? null : s;
    }

    /* A screen's preferences (its XML: the root's title the screen's), each as an entry unless its key is one of what is not here. */
    private void readXml(int id, Item base, HashSet<String> hidden, ArrayList<Item> out) throws Exception {
        try (XmlResourceParser p = getResources().getXml(id)) {
            String screen = null;
            boolean root = true;
            for (int ev = p.next(); ev != XmlResourceParser.END_DOCUMENT; ev = p.next()) {
                if (ev != XmlResourceParser.START_TAG) continue;
                String title = attr(p, "title", ATTR_TITLE), key = attr(p, "key", ATTR_KEY);
                if (root) {
                    root = false;
                    screen = title;
                    // (the screen itself, found by its title, opens at its top)
                    if (title != null) {
                        Item i = copy(base);
                        i.title = title;
                        add(i, out);
                    }
                    continue;
                }
                if (title == null || (key != null && hidden.contains(key))) continue;
                Item i = copy(base);
                i.title = title;
                i.key = key;
                i.screen = screen;
                i.summary = attr(p, "summary", ATTR_SUMMARY);
                i.keywords = attr(p, "keywords", 0);
                add(i, out);
            }
        }
    }

    private static Item copy(Item base) {
        Item i = new Item();
        i.fragment = base.fragment;
        i.action = base.action;
        i.targetPackage = base.targetPackage;
        i.targetClass = base.targetClass;
        return i;
    }

    /* An attribute's text: a string resource's, or as written; null for none (or one that is not text, as a summary set in code). */
    private String attr(XmlResourceParser p, String name, int androidId) {
        int at = -1;
        for (int i = 0; i < p.getAttributeCount(); i++) {
            if (name.equals(p.getAttributeName(i)) || (androidId != 0 && p.getAttributeNameResource(i) == androidId)) { at = i; break; }
        }
        if (at < 0) return null;
        int ref = p.getAttributeResourceValue(at, 0);
        try {
            if (ref != 0) {
                TypedValue v = new TypedValue();
                getResources().getValue(ref, v, true);
                if (v.type != TypedValue.TYPE_STRING) return null;
                CharSequence s = getResources().getText(ref);
                return s == null || s.length() == 0 ? null : s.toString();
            }
        } catch (RuntimeException e) {
            return null;
        }
        String s = p.getAttributeValue(at);
        return s == null || s.isEmpty() || s.startsWith("@") || s.startsWith("?") ? null : s;
    }

    private static void add(Item i, ArrayList<Item> out) {
        i.titleLow = i.title.toLowerCase(Locale.ROOT);
        StringBuilder rest = new StringBuilder();
        if (i.keywords != null) rest.append(i.keywords).append('\n');
        if (i.summary != null) rest.append(i.summary).append('\n');
        if (i.screen != null) rest.append(i.screen);
        i.restLow = rest.toString().toLowerCase(Locale.ROOT);
        out.add(i);
    }

    // ---- the results

    private void filter() {
        String q = mQuery.getText().toString().trim().toLowerCase(Locale.ROOT);
        mShown.clear();
        if (!q.isEmpty() && mIndexed) {
            /* titles that begin with it, titles that have it, then the keywords, summaries and screens' titles that have it */
            HashSet<String> seen = new HashSet<>();
            for (int pass = 0; pass < 3 && mShown.size() < MAX_RESULTS; pass++) {
                for (Item i : mAll) {
                    if (mShown.size() >= MAX_RESULTS) break;
                    boolean hit = pass == 0 ? i.titleLow.startsWith(q) || i.titleLow.contains(" " + q)
                                : pass == 1 ? i.titleLow.contains(q) : i.restLow.contains(q);
                    if (hit && seen.add(i.title + '\n' + i.screen + '\n' + i.fragment + '\n' + i.key)) mShown.add(i);
                }
            }
        }
        mSaid.setText(!mIndexed ? "…" : q.isEmpty() ? "" : mShown.isEmpty() ? settingsString("search_results_empty", "No results") : "");
        mSaid.setVisibility(mSaid.getText().length() == 0 ? View.GONE : View.VISIBLE);
        mAdapter.notifyDataSetChanged();
    }

    /* A result's screen, as Settings' SearchResultTrampoline opens it (or the intent of an entry that names no fragment). */
    private void open(Item i) {
        Intent intent;
        if (i.fragment != null) {
            Bundle args = new Bundle();
            args.putString(":settings:fragment_args_key", i.key);
            intent = new Intent(Intent.ACTION_MAIN).setClassName(SETTINGS, SETTINGS + ".SubSettings")
                    .putExtra(":settings:show_fragment", i.fragment)
                    .putExtra(":settings:show_fragment_title", i.screen != null ? i.screen : i.title)
                    .putExtra(":settings:show_fragment_args", args)
                    .putExtra(":settings:fragment_args_key", i.key);
        } else if (i.action != null) {
            intent = new Intent(i.action);
            if (i.targetPackage != null && i.targetClass != null) intent.setClassName(i.targetPackage, i.targetClass);
            else if (i.targetPackage != null) intent.setPackage(i.targetPackage);
        } else {
            return;
        }
        android.util.Log.i("Megler", "Settings' search: opens \"" + i.title + "\" (" + (i.fragment != null ? i.fragment : i.action) + (i.key != null ? ", " + i.key : "") + ")");
        try {
            startActivity(intent);
        } catch (RuntimeException e) {
            android.util.Log.w("Megler", "Settings' search: \"" + i.title + "\" could not be opened", e);
        }
    }

    private final class Adapter extends BaseAdapter {
        @Override public int getCount() { return mShown.size(); }
        @Override public Object getItem(int position) { return mShown.get(position); }
        @Override public long getItemId(int position) { return position; }
        @Override public View getView(int position, View convert, ViewGroup parent) {
            LinearLayout row = convert instanceof LinearLayout ? (LinearLayout) convert : row();
            Item i = mShown.get(position);
            ((TextView) row.getChildAt(0)).setText(i.title);
            TextView where = (TextView) row.getChildAt(1);
            where.setText(i.screen != null && !i.screen.equals(i.title) ? i.screen : "");
            where.setVisibility(where.getText().length() == 0 ? View.GONE : View.VISIBLE);
            return row;
        }
        private LinearLayout row() {
            LinearLayout row = new LinearLayout(SettingsSearch.this);
            row.setOrientation(LinearLayout.VERTICAL);
            row.setPadding(dp(16), dp(12), dp(16), dp(12));
            TextView title = new TextView(SettingsSearch.this);
            title.setTextSize(16);
            title.setTypeface(Typeface.DEFAULT);
            TextView where = new TextView(SettingsSearch.this);
            where.setTextSize(14);
            where.setAlpha(0.7f);
            row.addView(title);
            row.addView(where);
            return row;
        }
    }

    // ---- small things

    private int dp(float n) { return Math.round(n * getResources().getDisplayMetrics().density); }

    /* One of Settings' own strings, in the phone's language, else the English given. */
    private String settingsString(String name, String english) {
        try {
            int id = getResources().getIdentifier(name, "string", SETTINGS);
            if (id != 0) return getResources().getString(id);
        } catch (RuntimeException e) {
            // not one of Settings' strings
        }
        return english;
    }
}
