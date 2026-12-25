package org.megler.droid;

import android.app.Activity;
import android.os.Bundle;
import android.text.InputType;
import android.view.View;
import android.view.ViewGroup;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.CheckBox;
import android.widget.CompoundButton;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Spinner;
import android.widget.TextView;
import android.widget.Toast;

import java.io.IOException;

/**
 * A profile's editor: the global one, or an app's (EXTRA_PACKAGE), whose every setting either is its own or follows the
 * global profile. Made out of Profile.FIELDS: a new setting there is in the editor, its words in the strings
 * (field_<key>, hint_<key>, choice_<key>_<value>).
 */
public class ProfileActivity extends Activity {
    private Profile profile;
    private boolean perApp;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        String pkg = getIntent().getStringExtra(PlayerActivity.EXTRA_PACKAGE);
        perApp = pkg != null;
        profile = perApp ? Profile.forApp(getFilesDir(), pkg) : Profile.global(getFilesDir());
        Library.App app = perApp ? new Library(this).app(pkg) : null;
        setTitle(perApp ? getString(R.string.profile_of, app != null ? app.label : pkg) : getString(R.string.global_profile));
        LinearLayout list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        int pad = dp(16);
        list.setPadding(pad, pad, pad, pad);
        if (perApp) {
            TextView note = new TextView(this);
            note.setText(R.string.profile_inherit_note);
            list.addView(note);
        }
        for (Profile.Field f : Profile.FIELDS) list.addView(row(f));
        ScrollView scroll = new ScrollView(this);
        scroll.addView(list);
        setContentView(scroll);
    }

    @Override
    protected void onPause() {
        super.onPause();
        try {
            profile.save();
        } catch (IOException e) {
            Toast.makeText(this, e.toString(), Toast.LENGTH_LONG).show();
        }
    }

    private int dp(int v) { return Math.round(v * getResources().getDisplayMetrics().density); }

    private String text(String name, String fallback) {
        int id = getResources().getIdentifier(name, "string", getPackageName());
        return id != 0 ? getString(id) : fallback;
    }

    private View row(final Profile.Field f) {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.VERTICAL);
        row.setPadding(0, dp(12), 0, dp(4));
        TextView title = new TextView(this);
        title.setText(text("field_" + f.key, f.key));
        title.setTextSize(16);
        row.addView(title);
        String hint = text("hint_" + f.key, "");
        if (hint.length() > 0) {
            TextView h = new TextView(this);
            h.setText(hint);
            h.setTextSize(12);
            row.addView(h);
        }
        final View editor = editor(f);
        if (perApp) {
            final CheckBox own = new CheckBox(this);
            own.setText(R.string.profile_own);
            own.setChecked(profile.isSet(f.key));
            editor.setEnabled(own.isChecked());
            own.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
                @Override public void onCheckedChanged(CompoundButton b, boolean on) {
                    editor.setEnabled(on);
                    if (on) profile.set(f.key, profile.get(f.key));
                    else profile.set(f.key, null);
                }
            });
            row.addView(own);
        }
        row.addView(editor, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        return row;
    }

    /** The widget of a setting, which writes into the profile as it changes (an app's only while the setting is its own). */
    private View editor(final Profile.Field f) {
        if (Profile.BOOL.equals(f.kind)) {
            CheckBox c = new CheckBox(this);
            c.setText(R.string.on);
            c.setChecked(profile.bool(f.key));
            c.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
                @Override public void onCheckedChanged(CompoundButton b, boolean on) { store(f, on); }
            });
            return c;
        }
        if (Profile.LIST.equals(f.kind)) {
            String[] labels = new String[f.choices.length];
            int selected = 0;
            for (int i = 0; i < f.choices.length; i++) {
                labels[i] = text("choice_" + f.key + "_" + f.choices[i], f.choices[i]);
                if (f.choices[i].equals(profile.str(f.key))) selected = i;
            }
            Spinner s = new Spinner(this);
            ArrayAdapter<String> a = new ArrayAdapter<String>(this, android.R.layout.simple_spinner_item, labels);
            a.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
            s.setAdapter(a);
            s.setSelection(selected);
            s.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
                @Override public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                    if (!f.choices[pos].equals(profile.str(f.key))) store(f, f.choices[pos]);
                }
                @Override public void onNothingSelected(AdapterView<?> p) {}
            });
            return s;
        }
        final EditText e = new EditText(this);
        e.setText(profile.str(f.key));
        if (Profile.INT.equals(f.kind)) e.setInputType(InputType.TYPE_CLASS_NUMBER);
        else if (Profile.LINES.equals(f.kind)) {
            e.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
            e.setMinLines(3);
            e.setTextSize(13);
        } else e.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        e.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override public void onFocusChange(View v, boolean focused) {
                if (focused) return;
                String t = e.getText().toString();
                if (Profile.INT.equals(f.kind)) {
                    try { store(f, t.trim().length() == 0 ? 0 : Integer.parseInt(t.trim())); } catch (NumberFormatException ignored) {}
                } else store(f, t);
            }
        });
        e.addTextChangedListener(new android.text.TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void onTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void afterTextChanged(android.text.Editable s) {
                String t = s.toString();
                if (Profile.INT.equals(f.kind)) {
                    try { store(f, t.trim().length() == 0 ? 0 : Integer.parseInt(t.trim())); } catch (NumberFormatException ignored) {}
                } else store(f, t);
            }
        });
        return e;
    }

    private void store(Profile.Field f, Object value) {
        // (An app's setting changes only while it is its own: its box is ticked, the widget enabled.)
        if (perApp && !profile.isSet(f.key)) return;
        profile.set(f.key, value);
    }
}
