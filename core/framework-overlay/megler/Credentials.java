// Megler: Android 14's Credential Manager service (CredentialManagerService and the selector screen it opens) for the
// requests of passkeys -- public-key credentials, a site's WebAuthn through the WebView and an app's through AndroidX --,
// with the credential providers Google Play services hosted here have: their PasswordAndPasskeyService (the passkeys and
// passwords of Google Password Manager), and their system providers RemoteService (a passkey on another device: a QR code
// and Bluetooth) and GoogleIdService.
//
// Google's sign-in in Play Store asks for the account's passkey on a page of the WebView ("Use your passkey to confirm it's
// really you"), and Android 14's WebView asks the Credential Manager for it (Chromium's CredManHelper, which
// CredManSupportProvider picks wherever getSystemService(CREDENTIAL_SERVICE) gives one). The manager here had no provider and
// answered "no credential" at once, and CONTINUE did nothing (0.1.0.953, an HP Elite x3). Without the manager the WebView would
// call Play services' FIDO2 API itself, but only after GoogleApiAvailabilityLight passes ContextUtils' application, which here
// is Play Store's (ActivityThread.currentApplication): its meta-data com.google.android.gms.version is not the WebView's
// 243030000, the check throws, and the WebView says "Google Play Services' Fido2 API is not available" -- the same dead end.
//
// So the manager does what Android's service does, in this process (Play services are hosted in it): it binds each of their
// providers' services (MicroG.bindAsSystemNow, with CATEGORY, for which CredentialProviderService.onBind gives the service
// itself: Bound), asks each onBeginGetCredential (onBeginCreateCredential) with the app's options and a CallingAppInfo of
// the app's package, signatures and the page's origin, and shows what they answer over the app's activity: a passkey, an
// account's sign-in to unlock them, "a passkey on another device", the providers' actions. One entry alone is opened at once
// (their own screens say what it is). The entry's PendingIntent is started for a result from that activity
// (Activity.meglerStartIntentSenderForResult), with the request filled in as Android's service fills it
// (EXTRA_GET_CREDENTIAL_REQUEST, EXTRA_CREATE_CREDENTIAL_REQUEST), and the response or exception the provider's screen sets
// is the app's answer, as Android's ProviderGetSession takes it: RESULT_OK with neither is TYPE_UNKNOWN, Back on the screen
// the list again (or, with one entry, the user's cancel). The passkey itself is Play services' business: their FIDO2 code
// makes and checks it, and a passkey on another device is their hybrid screen's; nothing here touches a key, a signature or
// an attestation, and what they answer is the answer.
//
// Only a request with an option of a public-key credential goes to the providers (with all its options, as Android's
// service gives them: a password option beside it too). A request for passwords alone keeps the answer it had ("no
// credential", android.credentials.CredentialManager), which apps' own sign-in forms rely on (Avito). The flag
// no-credential-providers takes the providers away again: every request answered as before.
package megler;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.PendingIntent;
import android.app.slice.Slice;
import android.app.slice.SliceItem;
import android.content.ComponentName;
import android.content.Context;
import android.content.ContextWrapper;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.credentials.CreateCredentialException;
import android.credentials.CreateCredentialRequest;
import android.credentials.CreateCredentialResponse;
import android.credentials.CredentialOption;
import android.credentials.GetCredentialException;
import android.credentials.GetCredentialRequest;
import android.credentials.GetCredentialResponse;
import android.os.Bundle;
import android.os.CancellationSignal;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.OutcomeReceiver;
import android.service.credentials.Action;
import android.service.credentials.BeginCreateCredentialRequest;
import android.service.credentials.BeginCreateCredentialResponse;
import android.service.credentials.BeginGetCredentialOption;
import android.service.credentials.BeginGetCredentialRequest;
import android.service.credentials.BeginGetCredentialResponse;
import android.service.credentials.CallingAppInfo;
import android.service.credentials.CreateEntry;
import android.service.credentials.CredentialEntry;
import android.service.credentials.CredentialProviderService;
import android.service.credentials.RemoteEntry;
import android.util.Log;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.concurrent.Executor;

@SuppressWarnings({"unchecked", "rawtypes"})
public final class Credentials {
    private Credentials() {}

    private static final String TAG = "Credentials";
    /** The category of the manager's binding of a provider's service: the one CredentialProviderService.onBind answers. */
    static final String CATEGORY = "megler.intent.category.CREDENTIAL_MANAGER";
    /** AndroidX's type of a passkey, which the WebView's CredManHelper asks for too. */
    public static final String TYPE_PUBLIC_KEY = "androidx.credentials.TYPE_PUBLIC_KEY_CREDENTIAL";
    private static final String PREFER_IMMEDIATELY_AVAILABLE = "androidx.credentials.BUNDLE_KEY_PREFER_IMMEDIATELY_AVAILABLE_CREDENTIALS";
    private static final String REQUEST_JSON = "androidx.credentials.BUNDLE_KEY_REQUEST_JSON";
    private static final String SET_ORIGIN = "android.permission.CREDENTIAL_MANAGER_SET_ORIGIN";
    /** How long the providers have to answer what they hold (Play services' first answer loads their module; a phone is slow). */
    private static final long BEGIN_TIMEOUT_MS = 20000;
    private static final Handler sMain = new Handler(Looper.getMainLooper());
    private static int sNextOptionId;
    /**
     * The providers asked in place of Play services': the data app's step credential-providers puts its own there (by
     * reflection), bound as the manager binds a provider (onBind with CATEGORY). Null everywhere else.
     */
    static CredentialProviderService[] sTestProviders;

    /** What a provider's service gives the manager's binding: the service itself, in this process (Android's gives its ICredentialProviderService). */
    static final class Bound extends android.os.Binder {
        final CredentialProviderService service;
        Bound(CredentialProviderService service) { this.service = service; }
    }

    /**
     * CredentialProviderService.onBind: the manager's own binding (CATEGORY, an action of a credential provider's) is given the
     * service; any other binding none, as the platform's signature gave every binding before.
     */
    public static IBinder bound(CredentialProviderService service, Intent intent) {
        if (intent == null || !intent.hasCategory(CATEGORY)) return null;
        String action = intent.getAction();
        if (!CredentialProviderService.SERVICE_INTERFACE.equals(action) && !CredentialProviderService.SYSTEM_SERVICE_INTERFACE.equals(action)) return null;
        return new Bound(service);
    }

    /** A provider's service as declared: the intent it is bound by, and the types it takes (null: all, a test's own not declared). */
    private static final class Declared {
        final Intent intent;
        final java.util.Set<String> capabilities;
        Declared(Intent intent, java.util.Set<String> capabilities) { this.intent = intent; this.capabilities = capabilities; }
        boolean takes(String type) { return capabilities == null || capabilities.contains(type); }
    }

    /** A provider bound: its component, whether it is a system one, the types it takes, and its service. */
    private static final class Provider {
        final ComponentName name;
        final boolean system;
        final Declared declared;
        final CredentialProviderService service;
        Provider(Declared declared, CredentialProviderService service) {
            this.declared = declared; this.service = service;
            name = declared.intent.getComponent();
            system = CredentialProviderService.SYSTEM_SERVICE_INTERFACE.equals(declared.intent.getAction());
        }
    }

    /**
     * The providers' services Play services hosted here declare, each with the action it is bound by and the types it takes;
     * none where they are not hosted. Of those, the ones that take a type `wanted` says it wants, as Android's service asks
     * only a provider whose capabilities hold an option's type (ProviderGetSession.filterOptions): Play services'
     * GoogleIdService takes Google's ID tokens alone, and is not asked for a passkey.
     */
    private static List<Declared> declared(PackageManager pm, java.util.function.Predicate<Declared> wanted) {
        ArrayList<Declared> out = new ArrayList<>();
        CredentialProviderService[] tests = sTestProviders;
        if (tests != null) {
            // (the test's own, declared in its manifest with their capabilities as Play services' are)
            for (CredentialProviderService s : tests) {
                ComponentName c = new ComponentName(Native.packageName(), s.getClass().getName());
                ServiceInfo si;
                try { si = pm.getServiceInfo(c, PackageManager.GET_META_DATA); } catch (PackageManager.NameNotFoundException e) { si = null; }
                Declared d = new Declared(new Intent(CredentialProviderService.SERVICE_INTERFACE).setComponent(c).addCategory(CATEGORY), si == null ? null : capabilities(pm, si));
                if (wanted.test(d)) out.add(d);
            }
            return out;
        }
        if (!MicroG.installed()) return out;
        String[] actions = { CredentialProviderService.SERVICE_INTERFACE, CredentialProviderService.SYSTEM_SERVICE_INTERFACE };
        for (String action : actions)
            for (ServiceInfo si : MicroG.services(action)) {
                Declared d = new Declared(new Intent(action).setComponent(new ComponentName(si.packageName, si.name)).addCategory(CATEGORY), capabilities(pm, si));
                if (wanted.test(d)) out.add(d);
            }
        return out;
    }

    /**
     * The types a provider's service takes, as Android reads them (CredentialProviderInfoFactory): the <capability> names of
     * the XML its meta-data android.credentials.provider names. None where it names none: Android asks such a provider for
     * nothing. Null -- every type -- where that XML is named and cannot be read here, so that a provider is not lost to it.
     */
    private static java.util.Set<String> capabilities(PackageManager pm, ServiceInfo si) {
        java.util.HashSet<String> out = new java.util.HashSet<>();
        int xml = si.metaData == null ? 0 : si.metaData.getInt(CredentialProviderService.SERVICE_META_DATA);
        if (xml == 0) {
            Log.w(TAG, "the credential provider " + si.name + " declares no capabilities (no meta-data " + CredentialProviderService.SERVICE_META_DATA + ")");
            return out;
        }
        try (android.content.res.XmlResourceParser p = si.loadXmlMetaData(pm, CredentialProviderService.SERVICE_META_DATA)) {
            if (p == null) throw new IllegalStateException("its XML 0x" + Integer.toHexString(xml) + " was not found");
            for (int e = p.getEventType(); e != org.xmlpull.v1.XmlPullParser.END_DOCUMENT; e = p.next())
                if (e == org.xmlpull.v1.XmlPullParser.START_TAG && "capability".equals(p.getName())) {
                    String name = p.getAttributeValue(null, "name");
                    if (name != null) out.add(name);
                }
        } catch (Throwable t) {
            Log.w(TAG, "the capabilities of the credential provider " + si.name + " cannot be read: it is asked for every type", t);
            return null;
        }
        return out;
    }

    /** Those services bound, on the main thread, each once and kept as the system keeps them (MicroG.bindAsSystemNow). */
    private static List<Provider> bind(List<Declared> declared) {
        ArrayList<Provider> out = new ArrayList<>();
        CredentialProviderService[] tests = sTestProviders;
        for (int n = 0; n < declared.size(); n++) {
            Intent i = declared.get(n).intent;
            IBinder b = null;
            try {
                if (tests == null) b = MicroG.bindAsSystemNow(i, 5000);
                else for (CredentialProviderService s : tests) if (s.getClass().getName().equals(i.getComponent().getClassName())) b = s.onBind(i);
            } catch (Throwable t) {
                Log.w(TAG, "the credential provider " + i.getComponent().flattenToShortString() + " failed to bind", t);
                continue;
            }
            if (b instanceof Bound) out.add(new Provider(declared.get(n), ((Bound) b).service));
            else Log.w(TAG, "the credential provider " + i.getComponent().flattenToShortString() + " did not bind (" + (b == null ? "no binder" : b.getClass().getName()) + ")");
        }
        return out;
    }

    /** The session `session` makes of the providers bound, on the main thread, as Android's service calls its providers there; `none` where none binds. */
    private static void onMain(final List<Declared> declared, final java.util.function.Function<List<Provider>, Session> session, final Runnable none) {
        Runnable go = () -> {
            List<Provider> providers = bind(declared);
            if (providers.isEmpty()) { none.run(); return; }
            session.apply(providers).start();
        };
        if (Looper.myLooper() == Looper.getMainLooper()) go.run();
        else sMain.post(go);
    }

    /** The activity a context is of (the WebView's is its window's), else the app's top one. */
    private static Activity activityOf(Context c) {
        for (Context k = c; k != null; k = k instanceof ContextWrapper ? ((ContextWrapper) k).getBaseContext() : null) {
            if (k instanceof Activity) return (Activity) k;
            if (!(k instanceof ContextWrapper)) break;
        }
        return AppRunner.top();
    }

    /**
     * The app as the providers are told of it: its package (Google Play services' own for their sign-in's WebView, whose
     * activity is theirs), its signatures, and the origin of the page that asks, which only an app that holds
     * CREDENTIAL_MANAGER_SET_ORIGIN may give (Android's service refuses it otherwise; Play services hold it). Null with a
     * reason in `why` where it cannot be made.
     */
    private static CallingAppInfo callingApp(Context context, String origin, String[] why) {
        String pkg = context.getPackageName();
        try {
            PackageManager pm = context.getPackageManager();
            PackageInfo pi = pm.getPackageInfo(pkg, PackageManager.GET_SIGNING_CERTIFICATES | PackageManager.GET_PERMISSIONS);
            if (origin != null && !GooglePackages.GMS.equals(pkg)) {
                boolean held = false;
                if (pi.requestedPermissions != null) for (String p : pi.requestedPermissions) held |= SET_ORIGIN.equals(p);
                if (!held) { why[0] = pkg + " does not hold " + SET_ORIGIN + " and asks for " + origin; return null; }
            }
            if (pi.signingInfo == null) { why[0] = "no signing information for " + pkg; return null; }
            return new CallingAppInfo(pkg, pi.signingInfo, origin);
        } catch (Throwable t) {
            why[0] = "the calling app " + pkg + ": " + t;
            return null;
        }
    }

    /** Whether the providers are asked at all: Play services hosted (or the test's own) and the flag no-credential-providers not set. */
    private static boolean enabled() {
        return (sTestProviders != null || MicroG.installed()) && !Native.flag("no-credential-providers");
    }

    // ---- a request and what is shown for it

    /** An entry of the list shown: what it is, its words, the PendingIntent it opens and the option it is for. */
    private static final class Entry {
        static final int CREDENTIAL = 0, AUTHENTICATION = 1, REMOTE = 2, ACTION = 3;
        final int kind;
        final Provider provider;
        final String label;
        final PendingIntent intent;
        final String optionId;
        Entry(int kind, Provider provider, String label, PendingIntent intent, String optionId) {
            this.kind = kind; this.provider = provider; this.label = label; this.intent = intent; this.optionId = optionId;
        }
    }

    /** One request of the app's, from the providers' answers to the app's: Get and Create below say what differs. */
    private abstract static class Session {
        final Activity over;
        final CallingAppInfo app;
        final CancellationSignal cancel;
        final Executor executor;
        final OutcomeReceiver callback;
        final String rpId;
        final List<Provider> providers;
        /** Each provider's answer (by its place in providers), null until it answers, FALSE for none. */
        final Object[] answers;
        int waiting;
        boolean shown, done;
        AlertDialog dialog;
        List<Entry> entries = new ArrayList<>();

        Session(Activity over, CallingAppInfo app, CancellationSignal cancel, Executor executor, OutcomeReceiver callback, String rpId, List<Provider> providers) {
            this.over = over; this.app = app; this.cancel = cancel; this.executor = executor; this.callback = callback; this.rpId = rpId;
            this.providers = providers;
            answers = new Object[providers.size()];
        }

        abstract String what();
        /** The list's title. */
        abstract String title();
        abstract void begin(int k, CancellationSignal signal, OutcomeReceiver receiver);
        abstract void entriesOf(int k, Object answer, List<Entry> out);
        abstract Intent fillIn(Entry e);
        /** The app's answer from a provider's screen's result: its response or its exception; null where it set neither. */
        abstract Runnable answerOf(Intent data);
        abstract Throwable none(String why);
        abstract Throwable cancelled();
        abstract Throwable unknown(String why);
        boolean onlyImmediate() { return false; }

        void start() {
            StringBuilder asked = new StringBuilder();
            for (Provider p : providers) asked.append(asked.length() == 0 ? "" : ", ").append(p.name.getShortClassName());
            Log.i(TAG, what() + (rpId != null ? " for " + rpId : "") + " of " + app.getPackageName() + (app.getOrigin() != null ? " (" + app.getOrigin() + ")" : "")
                + ": asks " + asked);
            if (cancel != null) cancel.setOnCancelListener(() -> sMain.post(() -> end(null)));
            waiting = providers.size();
            final CancellationSignal signal = new CancellationSignal();
            for (int n = 0; n < providers.size(); n++) {
                final int k = n;
                OutcomeReceiver receiver = new OutcomeReceiver() {
                    @Override public void onResult(Object r) { sMain.post(() -> answered(k, r)); }
                    @Override public void onError(Throwable e) {
                        Log.i(TAG, providers.get(k).name.getShortClassName() + " answered " + what() + " with " + e);
                        sMain.post(() -> answered(k, null));
                    }
                };
                try {
                    begin(k, signal, receiver);
                } catch (Throwable t) {
                    Log.w(TAG, providers.get(k).name.flattenToShortString() + " failed at " + what(), t);
                    answered(k, null);
                }
            }
            sMain.postDelayed(() -> {
                if (shown || done) return;
                Log.w(TAG, waiting + " of " + providers.size() + " credential providers did not answer " + what() + " in " + BEGIN_TIMEOUT_MS + " ms");
                signal.cancel();
                waiting = 0;
                show();
            }, BEGIN_TIMEOUT_MS);
        }

        void answered(int k, Object answer) {
            if (done || shown || answers[k] != null) return;
            answers[k] = answer != null ? answer : Boolean.FALSE;
            if (--waiting <= 0) show();
        }

        /** The list from what the providers answered: nothing to show is the app's "none"; one entry is opened at once. */
        void show() {
            if (done) return;
            shown = true;
            ArrayList<Entry> all = new ArrayList<>();
            for (int k = 0; k < providers.size(); k++)
                if (answers[k] != null && answers[k] != Boolean.FALSE) {
                    try {
                        entriesOf(k, answers[k], all);
                    } catch (Throwable t) {
                        Log.w(TAG, "the answer of " + providers.get(k).name.getShortClassName() + " cannot be read", t);
                    }
                }
            // (the providers' entries in Android's order: the credentials, the accounts to unlock, another device's, the actions)
            java.util.Collections.sort(all, (a, b) -> a.kind - b.kind);
            entries = all;
            int local = 0;
            for (Entry e : all) if (e.kind == Entry.CREDENTIAL || e.kind == Entry.AUTHENTICATION) local++;
            StringBuilder said = new StringBuilder();
            for (Entry e : all) said.append(said.length() == 0 ? "" : ", ").append(e.label).append(" (").append(e.provider.name.getShortClassName()).append(')');
            Log.i(TAG, what() + (rpId != null ? " for " + rpId : "") + " of " + app.getPackageName() + (app.getOrigin() != null ? " (" + app.getOrigin() + ")" : "")
                + ": " + all.size() + " entries from " + providers.size() + " providers" + (all.isEmpty() ? "" : ": " + said));
            if (all.isEmpty() || (onlyImmediate() && local == 0)) {
                end(none(all.isEmpty() ? "No credentials available" : "No credentials available on this device"));
                return;
            }
            if (all.size() == 1) { open(all.get(0)); return; }
            choose();
        }

        void choose() {
            if (done) return;
            if (over == null || over.isFinishing()) { end(cancelled()); return; }
            boolean night = (over.getResources().getConfiguration().uiMode & android.content.res.Configuration.UI_MODE_NIGHT_MASK)
                            == android.content.res.Configuration.UI_MODE_NIGHT_YES;
            int theme = night ? android.R.style.Theme_DeviceDefault_Dialog_Alert : android.R.style.Theme_DeviceDefault_Light_Dialog_Alert;
            CharSequence[] labels = new CharSequence[entries.size()];
            for (int n = 0; n < labels.length; n++) labels[n] = entries.get(n).label;
            final boolean[] picked = { false };
            AlertDialog d = new AlertDialog.Builder(over, theme)
                .setTitle(title())
                .setItems(labels, (di, which) -> { picked[0] = true; dialog = null; sShown = null; open(entries.get(which)); })
                .setNegativeButton(android.R.string.cancel, (di, which) -> { picked[0] = true; dialog = null; sShown = null; end(cancelled()); })
                .setOnDismissListener(di -> { if (!picked[0]) { dialog = null; sShown = null; end(cancelled()); } })
                .create();
            dialog = d;
            sShown = d;
            d.show();
        }

        /** The entry's screen, for a result, over the app's activity, its request filled in. */
        void open(Entry e) {
            if (done) return;
            if (over == null || over.isFinishing() || e.intent == null) {
                Log.w(TAG, "the entry " + e.label + " cannot be opened: " + (e.intent == null ? "it has no PendingIntent" : "no activity of the app's to open it over"));
                end(cancelled());
                return;
            }
            Log.i(TAG, "opens " + e.label + " of " + e.provider.name.flattenToShortString());
            try {
                over.meglerStartIntentSenderForResult(e.intent.getIntentSender(), fillIn(e), (code, data) -> result(e, code, data));
            } catch (Throwable x) {
                Log.w(TAG, "the entry " + e.label + " did not open", x);
                end(unknown("the provider's screen did not open"));
            }
        }

        /** What the entry's screen ended with, as Android's ProviderGetSession and selector take it. */
        void result(Entry e, int code, Intent data) {
            if (done) return;
            if (e.kind == Entry.AUTHENTICATION && code != Activity.RESULT_CANCELED && unlocked(e, data)) return;
            Runnable answer = code == Activity.RESULT_CANCELED ? null : answerOf(data);
            Log.i(TAG, e.label + " of " + e.provider.name.getShortClassName() + " ended with "
                + (code == Activity.RESULT_OK ? "RESULT_OK" : code == Activity.RESULT_CANCELED ? "RESULT_CANCELED" : String.valueOf(code))
                + (answer != null ? ", an answer for the app" : ", no answer for the app"));
            if (answer != null) { finish(answer); return; }
            // (Back on a provider's screen: Android's selector shows its list again; with one entry, opened at once, the user is done.)
            if (code == Activity.RESULT_CANCELED) {
                if (entries.size() > 1) choose();
                else end(cancelled());
                return;
            }
            end(code == Activity.RESULT_OK ? unknown("The provider's screen gave no credential") : none("The provider's screen ended with " + code));
        }

        /** An account's sign-in to unlock its entries answered with them (Android's EXTRA_BEGIN_GET_CREDENTIAL_RESPONSE): the list again, with them. */
        boolean unlocked(Entry e, Intent data) { return false; }

        void finish(Runnable answer) {
            if (done) return;
            done = true;
            dismiss();
            if (cancel != null && cancel.isCanceled()) return;
            if (executor == null) answer.run();
            else executor.execute(answer);
        }

        /** The app told `error`, or (null) nothing: it cancelled. */
        void end(Throwable error) {
            if (done) return;
            if (error == null) { done = true; dismiss(); return; }
            Log.i(TAG, what() + " of " + app.getPackageName() + " answered: " + error.getMessage());
            finish(() -> callback.onError(error));
        }

        void dismiss() {
            AlertDialog d = dialog;
            dialog = null;
            if (sShown == d) sShown = null;
            if (d != null && d.isShowing()) d.dismiss();
        }
    }

    /** The list shown now, if any (the log's, and the tests'). */
    static AlertDialog sShown;

    /** An entry's words from its slice: AndroidX's (and Play services' copy of it) title, then its subtitle. */
    static String label(Slice s, String fallback) {
        String title = null, subtitle = null, first = null, second = null;
        if (s != null) for (SliceItem it : s.getItems()) {
            if (!SliceItem.FORMAT_TEXT.equals(it.getFormat()) || it.getText() == null) continue;
            String text = it.getText().toString().trim();
            if (text.isEmpty() || "true".equals(text) || "false".equals(text)) continue;
            String hints = String.valueOf(it.getHints());
            if (hints.contains("OPTION_ID") || hints.contains("AUTO_") || hints.contains("DEDUPLICATION") || hints.contains("AFFILIATED") || hints.contains("DEFAULT_ICON")) continue;
            if (title == null && (hints.contains("USER_NAME") || hints.contains("TITLE"))) title = text;
            else if (subtitle == null && (hints.contains("DISPLAY_NAME") || hints.contains("SUBTITLE") || hints.contains("SUBTEXT"))) subtitle = text;
            else if (first == null) first = text;
            else if (second == null) second = text;
        }
        if (title == null) { title = first; first = null; }
        if (subtitle == null) subtitle = first;
        if (title == null) return fallback;
        return subtitle != null && !subtitle.equals(title) ? title + " \u00b7 " + subtitle : title;
    }

    /** The PendingIntent an entry's slice opens: its action item's. */
    static PendingIntent intentOf(Slice s) {
        if (s == null) return null;
        for (SliceItem it : s.getItems()) if (SliceItem.FORMAT_ACTION.equals(it.getFormat()) && it.getAction() != null) return it.getAction();
        return null;
    }

    /** The relying party a WebAuthn request's JSON names (its rpId, or a creation's rp.id), for the list's title. */
    private static String rpIdOf(Bundle data) {
        String json = data == null ? null : data.getString(REQUEST_JSON);
        if (json == null) return null;
        try {
            org.json.JSONObject o = new org.json.JSONObject(json);
            String id = o.optString("rpId", null);
            if (id == null && o.optJSONObject("rp") != null) id = o.optJSONObject("rp").optString("id", null);
            return id;
        } catch (Throwable t) {
            return null;
        }
    }

    /** An answer on the executor, unless the request was cancelled first (Android says nothing then). */
    private static void answer(CancellationSignal cancel, Executor executor, Runnable callback) {
        if (cancel != null && cancel.isCanceled()) return;
        if (executor == null) callback.run();
        else executor.execute(callback);
    }

    // ---- getCredential

    /**
     * CredentialManager.getCredential: whether the request was taken (its answer comes on the executor), or left to the
     * manager's "no credential" -- no option of a passkey, no provider, the flag no-credential-providers.
     */
    public static boolean get(Context context, GetCredentialRequest request, CancellationSignal cancel, Executor executor, OutcomeReceiver callback) {
        if (request == null || callback == null || context == null || !enabled()) return false;
        CredentialOption passkey = null;
        for (CredentialOption o : request.getCredentialOptions()) if (passkey == null && TYPE_PUBLIC_KEY.equals(o.getType())) passkey = o;
        if (passkey == null) return false;
        String[] why = new String[1];
        final CallingAppInfo app = callingApp(context, request.getOrigin(), why);
        if (app == null) {
            Log.w(TAG, "a passkey request not given to the credential providers: " + why[0]);
            return false;
        }
        final List<CredentialOption> options = new ArrayList<>(request.getCredentialOptions());
        List<Declared> declared = declared(context.getPackageManager(), d -> {
            for (CredentialOption o : options) if (d.takes(o.getType())) return true;
            return false;
        });
        if (declared.isEmpty()) {
            Log.i(TAG, "a passkey request of " + app.getPackageName() + ": no credential provider takes it");
            return false;
        }
        Bundle data = request.getData();
        final boolean immediate = data != null && data.getBoolean(PREFER_IMMEDIATELY_AVAILABLE);
        final Activity over = activityOf(context);
        final String rpId = rpIdOf(passkey.getCredentialRetrievalData());
        onMain(declared, providers -> new GetSession(over, app, cancel, executor, callback, rpId, providers, options, immediate),
               () -> answer(cancel, executor, () -> callback.onError(new GetCredentialException(GetCredentialException.TYPE_NO_CREDENTIAL,
                   "No credentials available: no credential provider bound"))));
        return true;
    }

    private static final class GetSession extends Session {
        final List<CredentialOption> options;
        final boolean immediate;
        /** Each provider's request, and its options (those it was given); the options by the ids they were given under. */
        final BeginGetCredentialRequest[] requests;
        final List<CredentialOption>[] theirs;
        final HashMap<String, CredentialOption> byId = new HashMap<>();

        GetSession(Activity over, CallingAppInfo app, CancellationSignal cancel, Executor executor, OutcomeReceiver callback, String rpId,
                   List<Provider> providers, List<CredentialOption> options, boolean immediate) {
            super(over, app, cancel, executor, callback, rpId, providers);
            this.options = options;
            this.immediate = immediate;
            requests = new BeginGetCredentialRequest[providers.size()];
            theirs = new List[providers.size()];
        }

        @Override String what() { return "a passkey request"; }
        @Override String title() { return rpId != null ? "Sign in to " + rpId : "Choose a sign-in"; }
        @Override boolean onlyImmediate() { return immediate; }

        @Override void begin(int k, CancellationSignal signal, OutcomeReceiver receiver) {
            Provider p = providers.get(k);
            BeginGetCredentialRequest.Builder b = new BeginGetCredentialRequest.Builder().setCallingAppInfo(app);
            ArrayList<CredentialOption> mine = new ArrayList<>();
            for (CredentialOption o : options) {
                // (as Android's service filters them: a type the provider takes, an option for system providers alone, an option
                // for some providers alone)
                if (!p.declared.takes(o.getType())) continue;
                if (o.isSystemProviderRequired() && !p.system) continue;
                if (!o.getAllowedProviders().isEmpty() && !o.getAllowedProviders().contains(p.name)) continue;
                String id = String.valueOf(++sNextOptionId);
                byId.put(id, o);
                mine.add(o);
                b.addBeginGetCredentialOption(new BeginGetCredentialOption(id, o.getType(), o.getCandidateQueryData()));
            }
            theirs[k] = mine;
            if (mine.isEmpty()) { receiver.onResult(null); return; }
            requests[k] = b.build();
            p.service.onBeginGetCredential(requests[k], signal, receiver);
        }

        @Override void entriesOf(int k, Object answer, List<Entry> out) {
            if (!(answer instanceof BeginGetCredentialResponse)) return;
            BeginGetCredentialResponse r = (BeginGetCredentialResponse) answer;
            Provider p = providers.get(k);
            for (CredentialEntry e : r.getCredentialEntries())
                out.add(new Entry(Entry.CREDENTIAL, p, label(e.getSlice(), "A passkey"), intentOf(e.getSlice()), e.getBeginGetCredentialOptionId()));
            for (Action a : r.getAuthenticationActions())
                out.add(new Entry(Entry.AUTHENTICATION, p, label(a.getSlice(), "Unlock your passkeys"), intentOf(a.getSlice()), null));
            RemoteEntry remote = r.getRemoteCredentialEntry();
            if (remote != null) out.add(new Entry(Entry.REMOTE, p, label(remote.getSlice(), "Use a passkey on another device"), intentOf(remote.getSlice()), null));
            for (Action a : r.getActions())
                out.add(new Entry(Entry.ACTION, p, label(a.getSlice(), "More options"), intentOf(a.getSlice()), null));
        }

        /*
         * As Android's ProviderGetSession fills them: a credential the option it is for, another device's entry and an action the
         * provider's options; an account to unlock the provider's own BeginGetCredentialRequest besides.
         */
        @Override Intent fillIn(Entry e) {
            int k = providers.indexOf(e.provider);
            List<CredentialOption> asked = theirs[k] != null ? theirs[k] : options;
            if (e.kind == Entry.CREDENTIAL && e.optionId != null && byId.containsKey(e.optionId)) {
                ArrayList<CredentialOption> one = new ArrayList<>();
                one.add(byId.get(e.optionId));
                asked = one;
            }
            Intent fill = new Intent().putExtra(CredentialProviderService.EXTRA_GET_CREDENTIAL_REQUEST, new android.service.credentials.GetCredentialRequest(app, asked));
            if (e.kind == Entry.AUTHENTICATION && requests[k] != null) fill.putExtra(CredentialProviderService.EXTRA_BEGIN_GET_CREDENTIAL_REQUEST, requests[k]);
            return fill;
        }

        @Override boolean unlocked(Entry e, Intent data) {
            Object r = data == null ? null : extra(data, CredentialProviderService.EXTRA_BEGIN_GET_CREDENTIAL_RESPONSE);
            if (!(r instanceof BeginGetCredentialResponse)) return false;
            answers[providers.indexOf(e.provider)] = r;
            Log.i(TAG, e.label + " of " + e.provider.name.getShortClassName() + " unlocked: the list again");
            show();
            return true;
        }

        @Override Runnable answerOf(Intent data) {
            Object x = data == null ? null : extra(data, CredentialProviderService.EXTRA_GET_CREDENTIAL_EXCEPTION);
            if (x instanceof GetCredentialException) {
                Log.i(TAG, "the provider's screen answered " + ((GetCredentialException) x).getType() + " (" + ((Throwable) x).getMessage() + ")");
                return () -> callback.onError((Throwable) x);
            }
            Object r = data == null ? null : extra(data, CredentialProviderService.EXTRA_GET_CREDENTIAL_RESPONSE);
            if (r instanceof GetCredentialResponse) {
                android.credentials.Credential c = ((GetCredentialResponse) r).getCredential();
                Log.i(TAG, "the provider's screen answered a credential of the type " + (c == null ? null : c.getType()));
                return () -> callback.onResult(r);
            }
            return null;
        }

        @Override Throwable none(String why) { return new GetCredentialException(GetCredentialException.TYPE_NO_CREDENTIAL, why); }
        @Override Throwable cancelled() { return new GetCredentialException(GetCredentialException.TYPE_USER_CANCELED, "The user cancelled the request"); }
        @Override Throwable unknown(String why) { return new GetCredentialException(GetCredentialException.TYPE_UNKNOWN, why); }
    }

    // ---- createCredential

    /** CredentialManager.createCredential: whether the request (a passkey to make) was taken, as get says. */
    public static boolean create(Context context, CreateCredentialRequest request, CancellationSignal cancel, Executor executor, OutcomeReceiver callback) {
        if (request == null || callback == null || context == null || !enabled() || !TYPE_PUBLIC_KEY.equals(request.getType())) return false;
        String[] why = new String[1];
        final CallingAppInfo app = callingApp(context, request.getOrigin(), why);
        if (app == null) {
            Log.w(TAG, "a request to make a passkey not given to the credential providers: " + why[0]);
            return false;
        }
        List<Declared> declared = declared(context.getPackageManager(), d -> d.takes(request.getType()));
        if (declared.isEmpty()) {
            Log.i(TAG, "a request to make a passkey of " + app.getPackageName() + ": no credential provider takes it");
            return false;
        }
        final Activity over = activityOf(context);
        final String rpId = rpIdOf(request.getCredentialData());
        onMain(declared, providers -> new CreateSession(over, app, cancel, executor, callback, rpId, providers, request),
               () -> answer(cancel, executor, () -> callback.onError(new CreateCredentialException(CreateCredentialException.TYPE_NO_CREATE_OPTIONS,
                   "No create options available: no credential provider bound"))));
        return true;
    }

    private static final class CreateSession extends Session {
        final CreateCredentialRequest request;

        CreateSession(Activity over, CallingAppInfo app, CancellationSignal cancel, Executor executor, OutcomeReceiver callback, String rpId,
                      List<Provider> providers, CreateCredentialRequest request) {
            super(over, app, cancel, executor, callback, rpId, providers);
            this.request = request;
        }

        @Override String what() { return "a request to make a passkey"; }
        @Override String title() { return rpId != null ? "Save a passkey for " + rpId : "Save a passkey"; }

        @Override void begin(int k, CancellationSignal signal, OutcomeReceiver receiver) {
            Provider p = providers.get(k);
            if (request.isSystemProviderRequired() && !p.system) { receiver.onResult(null); return; }
            p.service.onBeginCreateCredential(new BeginCreateCredentialRequest(request.getType(), request.getCandidateQueryData(), app), signal, receiver);
        }

        @Override void entriesOf(int k, Object answer, List<Entry> out) {
            if (!(answer instanceof BeginCreateCredentialResponse)) return;
            BeginCreateCredentialResponse r = (BeginCreateCredentialResponse) answer;
            Provider p = providers.get(k);
            for (CreateEntry e : r.getCreateEntries())
                out.add(new Entry(Entry.CREDENTIAL, p, label(e.getSlice(), "Save a passkey"), intentOf(e.getSlice()), null));
            RemoteEntry remote = r.getRemoteCreateEntry();
            if (remote != null) out.add(new Entry(Entry.REMOTE, p, label(remote.getSlice(), "Save a passkey on another device"), intentOf(remote.getSlice()), null));
        }

        @Override Intent fillIn(Entry e) {
            return new Intent().putExtra(CredentialProviderService.EXTRA_CREATE_CREDENTIAL_REQUEST,
                new android.service.credentials.CreateCredentialRequest(app, request.getType(), request.getCredentialData()));
        }

        @Override Runnable answerOf(Intent data) {
            Object x = data == null ? null : extra(data, CredentialProviderService.EXTRA_CREATE_CREDENTIAL_EXCEPTION);
            if (x instanceof CreateCredentialException) {
                Log.i(TAG, "the provider's screen answered " + ((CreateCredentialException) x).getType() + " (" + ((Throwable) x).getMessage() + ")");
                return () -> callback.onError((Throwable) x);
            }
            Object r = data == null ? null : extra(data, CredentialProviderService.EXTRA_CREATE_CREDENTIAL_RESPONSE);
            if (r instanceof CreateCredentialResponse) {
                Log.i(TAG, "the provider's screen answered with the credential made");
                return () -> callback.onResult(r);
            }
            return null;
        }

        @Override Throwable none(String why) { return new CreateCredentialException(CreateCredentialException.TYPE_NO_CREATE_OPTIONS, why); }
        @Override Throwable cancelled() { return new CreateCredentialException(CreateCredentialException.TYPE_USER_CANCELED, "The user cancelled the request"); }
        @Override Throwable unknown(String why) { return new CreateCredentialException(CreateCredentialException.TYPE_UNKNOWN, why); }
    }

    /** An extra of a provider's result, whatever it was put as (a Parcelable, or an exception as a Serializable). */
    private static Object extra(Intent data, String key) {
        try {
            Bundle b = data.getExtras();
            return b == null ? null : b.get(key);
        } catch (Throwable t) {
            Log.w(TAG, "the provider's result's " + key + " cannot be read", t);
            return null;
        }
    }
}
