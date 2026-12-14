// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's hidden
// TtsEngines, as Android 9 has it: the engines the package manager finds (the services of the action TTS_SERVICE: Megler's
// own, megler.Speech, a system one, first), the default one (Settings.Secure.TTS_DEFAULT_SYNTH, else the first), and the
// language chosen for each (TTS_DEFAULT_LOCALE, "engine:locale" pairs). TextToSpeech and TextToSpeechService read it, and
// Android's own Settings (AOSP 9, which Megler's package carries) lists and sets the engines and their languages through it
// on its Text-to-speech output screen; those settings are every app's (android.provider.Settings' shared store).
package android.speech.tts;

import android.content.Context;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.content.pm.ServiceInfo;
import android.provider.Settings;
import android.text.TextUtils;
import android.util.Log;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.MissingResourceException;

public class TtsEngines {
    private static final String TAG = "TtsEngines";
    private static final String XML_TAG_NAME = "tts-engine";
    private static final Map<String, String> sNormalizeLanguage, sNormalizeCountry;
    static {
        HashMap<String, String> language = new HashMap<>();
        for (String l : Locale.getISOLanguages()) {
            try { language.put(new Locale(l).getISO3Language(), l); } catch (MissingResourceException e) {}
        }
        sNormalizeLanguage = Collections.unmodifiableMap(language);
        HashMap<String, String> country = new HashMap<>();
        for (String c : Locale.getISOCountries()) {
            try { country.put(new Locale("", c).getISO3Country(), c); } catch (MissingResourceException e) {}
        }
        sNormalizeCountry = Collections.unmodifiableMap(country);
    }

    private final Context mContext;

    public TtsEngines(Context ctx) { mContext = ctx; }

    /** The engine the user chose, where it is there; else the first system engine. */
    public String getDefaultEngine() {
        String engine = Settings.Secure.getString(mContext.getContentResolver(), Settings.Secure.TTS_DEFAULT_SYNTH);
        return isEngineInstalled(engine) ? engine : getHighestRankedEngineName();
    }

    public String getHighestRankedEngineName() {
        List<TextToSpeech.EngineInfo> engines = getEngines();
        return !engines.isEmpty() && engines.get(0).system ? engines.get(0).name : null;
    }

    public TextToSpeech.EngineInfo getEngineInfo(String packageName) {
        PackageManager pm = mContext.getPackageManager();
        List<ResolveInfo> l = pm.queryIntentServices(new Intent(TextToSpeech.Engine.INTENT_ACTION_TTS_SERVICE).setPackage(packageName), PackageManager.MATCH_DEFAULT_ONLY);
        return l != null && l.size() == 1 ? getEngineInfo(l.get(0), pm) : null;
    }

    public List<TextToSpeech.EngineInfo> getEngines() {
        PackageManager pm = mContext.getPackageManager();
        List<ResolveInfo> l = pm.queryIntentServices(new Intent(TextToSpeech.Engine.INTENT_ACTION_TTS_SERVICE), PackageManager.MATCH_DEFAULT_ONLY);
        if (l == null) return Collections.emptyList();
        List<TextToSpeech.EngineInfo> engines = new ArrayList<>(l.size());
        for (ResolveInfo r : l) {
            TextToSpeech.EngineInfo e = getEngineInfo(r, pm);
            if (e != null) engines.add(e);
        }
        Collections.sort(engines, ENGINE_ORDER);
        return engines;
    }

    private static boolean isSystemEngine(ServiceInfo info) {
        ApplicationInfo a = info.applicationInfo;
        return a != null && (a.flags & ApplicationInfo.FLAG_SYSTEM) != 0;
    }

    public boolean isEngineInstalled(String engine) { return engine != null && getEngineInfo(engine) != null; }

    /** The engine's own settings activity, as its service's meta-data android.speech.tts names it; null where it has none. Megler's
     *  engine's are Windows' speech settings, where voices are added (megler.Speech.request). */
    public Intent getSettingsIntent(String engine) {
        if (megler.Speech.PACKAGE.equals(engine)) return megler.Speech.settingsIntent();
        PackageManager pm = mContext.getPackageManager();
        List<ResolveInfo> l = pm.queryIntentServices(new Intent(TextToSpeech.Engine.INTENT_ACTION_TTS_SERVICE).setPackage(engine),
            PackageManager.MATCH_DEFAULT_ONLY | PackageManager.GET_META_DATA);
        if (l == null || l.size() != 1 || l.get(0).serviceInfo == null) return null;
        String settings = settingsActivity(l.get(0).serviceInfo, pm);
        return settings == null ? null : new Intent().setClassName(engine, settings);
    }

    private static String settingsActivity(ServiceInfo si, PackageManager pm) {
        android.content.res.XmlResourceParser parser = null;
        try {
            parser = si.loadXmlMetaData(pm, TextToSpeech.Engine.SERVICE_META_DATA);
            if (parser == null) return null;
            int type;
            while ((type = parser.next()) != org.xmlpull.v1.XmlPullParser.END_DOCUMENT && type != org.xmlpull.v1.XmlPullParser.START_TAG) {}
            if (type != org.xmlpull.v1.XmlPullParser.START_TAG || !XML_TAG_NAME.equals(parser.getName())) return null;
            return parser.getAttributeValue("http://schemas.android.com/apk/res/android", "settingsActivity");
        } catch (Exception e) {
            Log.w(TAG, "Error parsing metadata for " + si + ": " + e);
            return null;
        } finally {
            if (parser != null) parser.close();
        }
    }

    private static TextToSpeech.EngineInfo getEngineInfo(ResolveInfo resolve, PackageManager pm) {
        ServiceInfo service = resolve.serviceInfo;
        if (service == null) return null;
        TextToSpeech.EngineInfo e = new TextToSpeech.EngineInfo();
        e.name = service.packageName;
        CharSequence label = service.loadLabel(pm);
        e.label = TextUtils.isEmpty(label) ? e.name : label.toString();
        e.icon = service.getIconResource();
        e.priority = resolve.priority;
        e.system = isSystemEngine(service);
        return e;
    }

    /* System engines first, then by priority, the highest first. */
    private static final Comparator<TextToSpeech.EngineInfo> ENGINE_ORDER = (l, r) -> {
        if (l.system && !r.system) return -1;
        if (r.system && !l.system) return 1;
        return r.priority - l.priority;
    };

    public Locale getLocalePrefForEngine(String engineName) {
        return getLocalePrefForEngine(engineName, Settings.Secure.getString(mContext.getContentResolver(), Settings.Secure.TTS_DEFAULT_LOCALE));
    }

    public Locale getLocalePrefForEngine(String engineName, String prefValue) {
        String localeString = parseEnginePrefFromList(prefValue, engineName);
        if (TextUtils.isEmpty(localeString)) return Locale.getDefault();
        Locale result = parseLocaleString(localeString);
        if (result == null) {
            Log.w(TAG, "Failed to parse locale " + localeString + ", returning en_US instead");
            return Locale.US;
        }
        return result;
    }

    public boolean isLocaleSetToDefaultForEngine(String engineName) {
        return TextUtils.isEmpty(parseEnginePrefFromList(Settings.Secure.getString(mContext.getContentResolver(), Settings.Secure.TTS_DEFAULT_LOCALE), engineName));
    }

    /** A locale of "en", "en_US", "eng-USA" and the like, its codes of two letters; null where it is none. */
    public Locale parseLocaleString(String localeString) {
        String language = "", country = "", variant = "";
        if (!TextUtils.isEmpty(localeString)) {
            String[] split = localeString.split("[-_]");
            if (split.length == 0) return null;
            if (split.length > 3) return null;
            language = split[0].toLowerCase();
            if (split.length >= 2) country = split[1].toUpperCase();
            if (split.length >= 3) variant = split[2];
        }
        String l = sNormalizeLanguage.get(language);
        if (l != null) language = l;
        String c = sNormalizeCountry.get(country);
        if (c != null) country = c;
        Locale result = new Locale(language, country, variant);
        try {
            result.getISO3Language();
            result.getISO3Country();
            return result;
        } catch (MissingResourceException e) {
            Log.w(TAG, "Failed to convert " + localeString + " to a valid Locale object.");
            return null;
        }
    }

    /** The locale with codes of two letters where it had three ("rus", "RUS"), as TextToSpeechService hands engines them. */
    public static Locale normalizeTTSLocale(Locale ttsLocale) {
        String language = ttsLocale.getLanguage(), country = ttsLocale.getCountry();
        if (!TextUtils.isEmpty(language) && sNormalizeLanguage.get(language) != null) language = sNormalizeLanguage.get(language);
        if (!TextUtils.isEmpty(country) && sNormalizeCountry.get(country) != null) country = sNormalizeCountry.get(country);
        return new Locale(language, country, ttsLocale.getVariant());
    }

    /** { ISO 639-2 language, ISO 3166 alpha-3 country, variant }, as engines are asked in; English of the US where there are none. */
    public static String[] toOldLocaleStringFormat(Locale locale) {
        try {
            return new String[] { locale.getISO3Language(), locale.getISO3Country(), locale.getVariant() };
        } catch (MissingResourceException e) {
            return new String[] { "eng", "USA", "" };
        }
    }

    private static String parseEnginePrefFromList(String prefValue, String engineName) {
        if (TextUtils.isEmpty(prefValue)) return null;
        for (String value : prefValue.split(",")) {
            int delimiter = value.indexOf(':');
            if (delimiter > 0 && engineName.equals(value.substring(0, delimiter))) return value.substring(delimiter + 1);
        }
        return null;
    }

    public synchronized void updateLocalePrefForEngine(String engineName, Locale newLocale) {
        String list = Settings.Secure.getString(mContext.getContentResolver(), Settings.Secure.TTS_DEFAULT_LOCALE);
        Settings.Secure.putString(mContext.getContentResolver(), Settings.Secure.TTS_DEFAULT_LOCALE,
            updateValueInCommaSeparatedList(list, engineName, newLocale != null ? newLocale.toString() : ""));
    }

    private static String updateValueInCommaSeparatedList(String list, String key, String newValue) {
        StringBuilder out = new StringBuilder();
        if (TextUtils.isEmpty(list)) return out.append(key).append(':').append(newValue).toString();
        boolean found = false;
        for (String value : list.split(",")) {
            int delimiter = value.indexOf(':');
            if (delimiter <= 0) continue;
            if (out.length() > 0) out.append(',');
            if (key.equals(value.substring(0, delimiter))) {
                found = true;
                out.append(key).append(':').append(newValue);
            } else {
                out.append(value);
            }
        }
        if (!found) out.append(out.length() > 0 ? "," : "").append(key).append(':').append(newValue);
        return out.toString();
    }
}
