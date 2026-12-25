package org.megler.droid;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.ProgressDialog;
import android.content.DialogInterface;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.view.Gravity;
import android.view.Menu;
import android.view.MenuItem;
import android.view.View;
import android.view.ViewGroup;
import android.widget.AdapterView;
import android.widget.BaseAdapter;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.TextView;
import android.widget.Toast;

import java.util.ArrayList;
import java.util.List;

/**
 * Megler's apps on this phone: add one (an APK or a bundle of split APKs), start one, set how one runs (its profile), run
 * the core's self-test. The Android root Java apps run on comes in Megler's APK and is unpacked here at the first start
 * and after an update that brings another one.
 */
public class LibraryActivity extends Activity {
    private static final int PICK_APK = 1;
    private static final int MENU_ADD = 1, MENU_PROFILE = 3, MENU_SELFTEST = 4, MENU_ABOUT = 5;

    /*
     * What Megler's APK brings put in place -- the root unpacked, Google's apps and Android's Settings installed -- one job a
     * process: it outlives an activity turned with the phone, whose next one shows it again. (Its state is read by the UI
     * thread's polls; unpackWhat is the APK being installed, null while the root is unpacked.)
     */
    private static Thread unpacking;
    private static volatile int unpackDone, unpackTotal;
    private static volatile String unpackError, unpackWhat;
    private static boolean unpackChecked;

    private ProgressDialog unpackDialog;
    private final android.os.Handler ui = new android.os.Handler();

    private Library library;
    private final List<Library.App> apps = new ArrayList<Library.App>();
    private Adapter adapter;
    private TextView empty;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        library = new Library(this);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        empty = new TextView(this);
        empty.setPadding(dp(16), dp(16), dp(16), dp(16));
        root.addView(empty);
        ListView list = new ListView(this);
        adapter = new Adapter();
        list.setAdapter(adapter);
        list.setOnItemClickListener(new AdapterView.OnItemClickListener() {
            @Override public void onItemClick(AdapterView<?> p, View v, int pos, long id) { start(apps.get(pos)); }
        });
        list.setOnItemLongClickListener(new AdapterView.OnItemLongClickListener() {
            @Override public boolean onItemLongClick(AdapterView<?> p, View v, int pos, long id) {
                actions(apps.get(pos));
                return true;
            }
        });
        root.addView(list, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        setContentView(root);
        // An APK or a bundle handed to Megler by another app (a file manager's "open with").
        Intent i = getIntent();
        if (state == null && Intent.ACTION_VIEW.equals(i.getAction()) && i.getData() != null) install(i.getData());
    }

    @Override
    protected void onResume() {
        super.onResume();
        unpackRootIfNeeded();
        refresh();
    }

    @Override
    protected void onDestroy() {
        if (unpackDialog != null) unpackDialog.dismiss();
        ui.removeCallbacksAndMessages(null);
        super.onDestroy();
    }

    /**
     * What Megler's APK brings, where it is not in place (the first start, an update that brings another): the Android root
     * unpacked where files/root is not it, then Google's apps and Android's Settings (Library.installBundled).
     */
    private void unpackRootIfNeeded() {
        synchronized (LibraryActivity.class) {
            if (unpacking == null) {
                if (unpackChecked) return;
                unpackChecked = true; // (Once a process: what the APK brings is read from it.)
                final boolean root = library.bundledRootStamp() != null && !library.rootCurrent();
                final boolean bundled = library.bundledWanted();
                if (!root && !bundled) return;
                unpackDone = 0;
                unpackTotal = 0;
                unpackError = null;
                unpackWhat = null;
                final Library lib = new Library(getApplicationContext());
                unpacking = new Thread(new Runnable() {
                    @Override public void run() {
                        Library.Progress progress = new Library.Progress() {
                            @Override public void at(String what, int done, int total) {
                                unpackWhat = what;
                                unpackDone = done;
                                unpackTotal = total;
                            }
                        };
                        try {
                            if (root) lib.unpackRoot(progress);
                            if (bundled) {
                                List<String> failed = lib.installBundled(progress);
                                if (!failed.isEmpty()) unpackError = android.text.TextUtils.join("\n", failed);
                            }
                        } catch (Throwable t) {
                            unpackError = t.getMessage() != null ? t.getMessage() : t.toString();
                        }
                        synchronized (LibraryActivity.class) {
                            unpacking = null;
                        }
                    }
                }, "megler-root");
                unpacking.start();
            }
        }
        showUnpacking();
    }

    @SuppressWarnings("deprecation")
    private void showUnpacking() {
        if (unpackDialog == null) {
            unpackDialog = new ProgressDialog(this);
            unpackDialog.setTitle(R.string.root_unpacking);
            unpackDialog.setMessage(getString(R.string.root_unpacking_text));
            unpackDialog.setProgressStyle(ProgressDialog.STYLE_HORIZONTAL);
            unpackDialog.setIndeterminate(false);
            unpackDialog.setCancelable(false);
            unpackDialog.show();
        }
        ui.postDelayed(new Runnable() {
            @Override public void run() {
                boolean running;
                synchronized (LibraryActivity.class) {
                    running = unpacking != null;
                }
                if (unpackTotal > 0) {
                    String what = unpackWhat;
                    unpackDialog.setTitle(what == null ? R.string.root_unpacking : R.string.bundled_installing);
                    unpackDialog.setMessage(what == null ? getString(R.string.root_unpacking_text) : getString(R.string.bundled_installing_text, what));
                    unpackDialog.setMax(unpackTotal);
                    unpackDialog.setProgress(unpackDone);
                }
                if (running) {
                    ui.postDelayed(this, 200);
                    return;
                }
                unpackDialog.dismiss();
                unpackDialog = null;
                refresh();
                String error = unpackError;
                if (error != null) {
                    unpackChecked = false; // (Tried again at the next return here.)
                    new AlertDialog.Builder(LibraryActivity.this).setTitle(R.string.root_unpacking)
                        .setMessage(getString(R.string.failed, error)).setPositiveButton(android.R.string.ok, null).show();
                }
            }
        }, 200);
    }

    private void refresh() {
        apps.clear();
        apps.addAll(library.apps());
        adapter.notifyDataSetChanged();
        StringBuilder b = new StringBuilder();
        boolean unpackingNow;
        synchronized (LibraryActivity.class) {
            unpackingNow = unpacking != null;
        }
        // (Not while the root is being unpacked, under its dialog.)
        if (!unpackingNow && !library.hasRoot()) b.append(getString(R.string.no_root)).append("\n\n");
        if (apps.isEmpty()) b.append(getString(R.string.no_apps));
        empty.setText(b.toString().trim());
        empty.setVisibility(b.length() > 0 ? View.VISIBLE : View.GONE);
    }

    private int dp(int v) { return Math.round(v * getResources().getDisplayMetrics().density); }

    // ------------------------------------------------------------ menu

    @Override
    public boolean onCreateOptionsMenu(Menu menu) {
        menu.add(0, MENU_ADD, 0, R.string.add_app).setShowAsAction(MenuItem.SHOW_AS_ACTION_IF_ROOM);
        menu.add(0, MENU_PROFILE, 0, R.string.global_profile);
        menu.add(0, MENU_SELFTEST, 0, R.string.selftest);
        menu.add(0, MENU_ABOUT, 0, R.string.about);
        return true;
    }

    @Override
    public boolean onOptionsItemSelected(MenuItem item) {
        switch (item.getItemId()) {
            case MENU_ADD: pick(PICK_APK); return true;
            case MENU_PROFILE: startActivity(new Intent(this, ProfileActivity.class)); return true;
            case MENU_SELFTEST: {
                Intent i = new Intent(this, Library.slotActivity(library.slotFor("-selftest")));
                i.putExtra(PlayerActivity.EXTRA_SELFTEST, true);
                startActivity(i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
                return true;
            }
            case MENU_ABOUT: about(); return true;
            default: return super.onOptionsItemSelected(item);
        }
    }

    private void pick(int what) {
        Intent i = new Intent(Intent.ACTION_GET_CONTENT);
        i.setType("*/*");
        i.addCategory(Intent.CATEGORY_OPENABLE);
        try {
            startActivityForResult(Intent.createChooser(i, getString(R.string.add_app)), what);
        } catch (Exception e) {
            Toast.makeText(this, R.string.no_picker, Toast.LENGTH_LONG).show();
        }
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        if (request == PICK_APK) install(data.getData());
    }

    private String nameOf(Uri uri) {
        String name = uri.getLastPathSegment();
        try {
            Cursor c = getContentResolver().query(uri, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null);
            if (c != null) {
                try {
                    if (c.moveToFirst() && c.getString(0) != null) name = c.getString(0);
                } finally {
                    c.close();
                }
            }
        } catch (Exception ignored) {
        }
        return name;
    }

    private interface Job {
        String run() throws Exception;
    }

    /** Something long, off the UI thread, with a dialog meanwhile and its result said after. */
    @SuppressWarnings("deprecation")
    private void busy(int title, final Job job) {
        final ProgressDialog d = ProgressDialog.show(this, getString(title), getString(R.string.wait), true, false);
        new Thread(new Runnable() {
            @Override public void run() {
                String msg;
                try {
                    msg = job.run();
                } catch (Throwable t) {
                    msg = getString(R.string.failed, t.getMessage() != null ? t.getMessage() : t.toString());
                }
                final String m = msg;
                runOnUiThread(new Runnable() {
                    @Override public void run() {
                        d.dismiss();
                        refresh();
                        Toast.makeText(LibraryActivity.this, m, Toast.LENGTH_LONG).show();
                    }
                });
            }
        }, "megler-job").start();
    }

    private void install(final Uri uri) {
        final String name = nameOf(uri);
        busy(R.string.add_app, new Job() {
            @Override public String run() throws Exception {
                String pkg = library.install(uri, name);
                Library.App a = library.app(pkg);
                if (a != null && !a.runnable) return getString(R.string.installed_not_runnable, a.label, a.reason);
                return getString(R.string.installed, a != null ? a.label : pkg);
            }
        });
    }

    // ------------------------------------------------------------- apps

    private void start(final Library.App a) {
        if (!a.runnable) {
            new AlertDialog.Builder(this).setTitle(a.label).setMessage(getString(R.string.not_runnable, a.reason))
                .setPositiveButton(R.string.run_anyway, new DialogInterface.OnClickListener() {
                    @Override public void onClick(DialogInterface d, int w) { library.launch(LibraryActivity.this, a.pkg, null); }
                })
                .setNegativeButton(android.R.string.cancel, null).show();
            return;
        }
        library.launch(this, a.pkg, null);
    }

    private void actions(final Library.App a) {
        String[] items = { getString(R.string.run), getString(R.string.profile), getString(R.string.show_log), getString(R.string.clear_data),
                           getString(R.string.remove) };
        new AlertDialog.Builder(this).setTitle(a.label).setItems(items, new DialogInterface.OnClickListener() {
            @Override public void onClick(DialogInterface d, int which) {
                switch (which) {
                    case 0: library.launch(LibraryActivity.this, a.pkg, null); break;
                    case 1: startActivity(new Intent(LibraryActivity.this, ProfileActivity.class).putExtra(PlayerActivity.EXTRA_PACKAGE, a.pkg)); break;
                    case 2: showLog(a); break;
                    case 3: confirm(getString(R.string.clear_data_ask, a.label), new Runnable() {
                        @Override public void run() { library.clearData(a.pkg); }
                    }); break;
                    case 4: confirm(getString(R.string.remove_ask, a.label), new Runnable() {
                        @Override public void run() { library.remove(a.pkg); refresh(); }
                    }); break;
                    default: break;
                }
            }
        }).show();
    }

    private void confirm(String question, final Runnable then) {
        new AlertDialog.Builder(this).setMessage(question).setPositiveButton(android.R.string.ok, new DialogInterface.OnClickListener() {
            @Override public void onClick(DialogInterface d, int w) { then.run(); }
        }).setNegativeButton(android.R.string.cancel, null).show();
    }

    private void showLog(Library.App a) {
        String log = Files.readText(a.log());
        if (log.length() > 200000) log = log.substring(log.length() - 200000);
        TextView t = new TextView(this);
        t.setText(log.length() > 0 ? log : getString(R.string.no_log));
        t.setTextIsSelectable(true);
        t.setTextSize(11);
        t.setPadding(dp(12), dp(12), dp(12), dp(12));
        android.widget.ScrollView s = new android.widget.ScrollView(this);
        s.addView(t);
        new AlertDialog.Builder(this).setTitle(a.label).setView(s).setPositiveButton(android.R.string.ok, null).show();
    }

    private void about() {
        String core = library.core() ? Native.version() : Native.loadError();
        new AlertDialog.Builder(this).setTitle(R.string.app_name)
            .setMessage(getString(R.string.about_text, core, Build.VERSION.RELEASE, Build.VERSION.SDK_INT, abis()))
            .setPositiveButton(android.R.string.ok, null).show();
    }

    @SuppressWarnings("deprecation")
    private static String abis() {
        if (Build.VERSION.SDK_INT >= 21) return android.text.TextUtils.join(", ", Build.SUPPORTED_ABIS);
        return Build.CPU_ABI + (Build.CPU_ABI2 != null && Build.CPU_ABI2.length() > 0 ? ", " + Build.CPU_ABI2 : "");
    }

    private final class Adapter extends BaseAdapter {
        @Override public int getCount() { return apps.size(); }
        @Override public Object getItem(int i) { return apps.get(i); }
        @Override public long getItemId(int i) { return i; }

        @Override
        public View getView(int pos, View convert, ViewGroup parent) {
            LinearLayout row = (LinearLayout) convert;
            if (row == null) {
                row = new LinearLayout(LibraryActivity.this);
                row.setOrientation(LinearLayout.HORIZONTAL);
                row.setGravity(Gravity.CENTER_VERTICAL);
                row.setPadding(dp(12), dp(8), dp(12), dp(8));
                ImageView icon = new ImageView(LibraryActivity.this);
                row.addView(icon, new LinearLayout.LayoutParams(dp(48), dp(48)));
                LinearLayout texts = new LinearLayout(LibraryActivity.this);
                texts.setOrientation(LinearLayout.VERTICAL);
                texts.setPadding(dp(12), 0, 0, 0);
                TextView title = new TextView(LibraryActivity.this);
                title.setTextSize(17);
                TextView sub = new TextView(LibraryActivity.this);
                sub.setTextSize(12);
                texts.addView(title);
                texts.addView(sub);
                row.addView(texts, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
            }
            Library.App a = apps.get(pos);
            ImageView icon = (ImageView) row.getChildAt(0);
            Bitmap b = library.icon(a);
            if (b != null) icon.setImageBitmap(b);
            else icon.setImageResource(R.drawable.ic_launcher);
            LinearLayout texts = (LinearLayout) row.getChildAt(1);
            ((TextView) texts.getChildAt(0)).setText(a.label);
            String sub = getString(R.string.app_line, a.versionName, a.minSdk, a.targetSdk, Build.VERSION.SDK_INT);
            if (!a.runnable) sub += " · " + getString(R.string.not_runnable_short);
            ((TextView) texts.getChildAt(1)).setText(sub);
            return row;
        }
    }
}
