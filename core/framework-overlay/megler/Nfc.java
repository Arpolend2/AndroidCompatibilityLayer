// Megler: the phone's NFC for android.nfc -- the core's (core/src/run/mg_nfc.c over the shell's megler_nfc_host;
// core/src/drivers/mg_java_nfc.c for these natives) -- and the framework's one thread that takes what the
// controller did and hands each event to Android's object it is for: the controller's state to NfcAdapter, a tag held to
// the phone to the activity reading tags (reader mode's callback, foreground dispatch's PendingIntent, else the app's activity
// whose intent filter takes it), a reader's command APDU to the app's HostApduService that registered its AID.
//
// Where the host supports card emulation, each service of the manifest that
// takes android.nfc.cardemulation.action.HOST_APDU_SERVICE, under android.permission.BIND_NFC_SERVICE, with its
// android.nfc.cardemulation.host_apdu_service XML, has its AID groups registered with the phone as the app starts (the
// phone keeps them; the shell registers a group only where it is not yet). A SELECT by AID chooses the service whose group
// has that AID, as Android's routing does; every command APDU until the next SELECT or the reader's going is that service's,
// answered on the main thread by processCommandApdu or later by sendResponseApdu. An AID no service of the app's has is
// answered "6A82" (file not found) and an APDU before any SELECT "6F00", as Android's HostEmulationManager answers them.
package megler;

import android.app.Activity;
import android.content.ComponentName;
import android.content.Intent;
import android.content.IntentFilter;
import android.nfc.NdefMessage;
import android.nfc.NfcAdapter;
import android.nfc.Tag;
import android.nfc.cardemulation.CardEmulation;
import android.nfc.cardemulation.HostApduService;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import java.util.ArrayList;
import java.util.HashMap;

public final class Nfc {
    private static final String TAG = "Nfc";

    /* megler.h's numbers. */
    public static final int NONE = 0, OFF = 1, ON = 2;
    public static final int FEATURE_READER = 1, FEATURE_HCE = 2;
    public static final int TX_APDU = 1, TX_NFCA = 2;
    public static final int CATEGORY_OTHER = 0, CATEGORY_PAYMENT = 1;
    public static final int GROUP_FAILED = -1, GROUP_DISABLED = 0, GROUP_FOREGROUND = 1, GROUP_ENABLED = 2;
    public static final int SETTINGS_NFC = 0, SETTINGS_PAYMENT = 1;
    public static final int ERROR_LOST = 1, ERROR_UNSUPPORTED = 2, ERROR_IO = 3;
    public static final int EVENT_STATE = 1, EVENT_TAG = 2, EVENT_NDEF = 3, EVENT_TAG_LOST = 4, EVENT_GROUP = 7, EVENT_APDU = 8, EVENT_DEACTIVATED = 9;
    /* next()'s meta, by index. */
    public static final int KIND = 0, TAG_NO = 1, CONN = 2, STATUS = 3, VALUE = 4, EXTRA = 5, FLAGS = 6, ATQA = 7, SAK = 8, META = 9;

    private Nfc() {}

    /** The controller: NONE, OFF, ON. The shell is asked the first time; changes come as events. */
    public static native int state();
    /** What it can do: FEATURE_*. */
    public static native int features();
    private static native boolean alive();
    /** Tags wanted (an activity reads them) or not. */
    public static native boolean reader(boolean on);
    /** Whether a tag is still held to the phone. */
    public static native boolean present(int tag);
    /** Bytes to a tag (TX_*): its response, or null with ERROR_* in status[0]. Blocks until the tag answers. */
    public static native byte[] transceive(int tag, int kind, byte[] data, int timeoutMs, int[] status);
    /** An NDEF message written to the tag: 0 or ERROR_*. */
    public static native int writeNdef(int tag, byte[] message, int timeoutMs);
    /** One of the app's AID groups registered with the phone (its activation comes as a GROUP event). */
    public static native boolean registerGroup(String group, int category, byte[][] aids, String description);
    /** GROUP_* asked for. */
    public static native boolean activate(String group, int policy);
    /** What a group is (GROUP_*), -2 when the shell has said nothing of it. */
    public static native int groupPolicy(String group);
    /** The response to the reader's last command APDU of the connection. */
    public static native boolean respond(int conn, byte[] apdu);
    /** The phone's NFC settings or its tap-to-pay ones. */
    public static native boolean settings(int which);
    /** The next event: its numbers into meta (META of them), and {byte[] id, byte[] data, String group}; null when none came. */
    public static native Object[] next(long[] meta, int timeoutMs);

    private static final Handler sMain = new Handler(Looper.getMainLooper());

    /** Whether the phone has NFC, and whether it can emulate cards: what PackageManager's features say. */
    public static boolean has() { return state() != NONE; }
    public static boolean hasHce() { return state() != NONE && (features() & FEATURE_HCE) != 0; }

    /* ------------------------------------------------------------------ the thread */

    private static Thread sThread;

    /** The thread for NFC's events, started once: when the app first asks for NFC, or registers its card emulation. */
    public static synchronized void ensure() {
        if (sThread != null) return;
        sThread = new Thread(Nfc::loop, "NfcEventThread");
        sThread.setDaemon(true);
        sThread.start();
    }

    /* A tag that has come and waits a moment for its NDEF message, as Android reads it before the tag is dispatched. */
    private static Tag sPending;
    private static int sPendingNo;
    private static long sPendingUntil;
    /* How long a tag waits for its NDEF message: the shell reads it as it reads the tag (megler.h). */
    private static final int NDEF_WAIT_MS = 200;

    private static void loop() {
        long[] meta = new long[META];
        while (alive()) {
            int wait = 1000;
            if (sPending != null) wait = (int) Math.max(1, sPendingUntil - android.os.SystemClock.uptimeMillis());
            Object[] got;
            try {
                got = next(meta, wait);
            } catch (Throwable t) {
                Log.w(TAG, "the event thread: " + t);
                continue;
            }
            if (got == null) {
                if (sPending != null && android.os.SystemClock.uptimeMillis() >= sPendingUntil) dispatchPending();
                continue;
            }
            try {
                dispatch(meta, got);
            } catch (Throwable t) {
                Log.w(TAG, "an event of kind " + meta[KIND] + ": " + t, t);
            }
        }
    }

    private static void dispatchPending() {
        Tag t = sPending;
        sPending = null;
        if (t != null && present(sPendingNo)) NfcAdapter.meglerTag(t);
    }

    private static void dispatch(long[] m, Object[] got) {
        int kind = (int) m[KIND], tagNo = (int) m[TAG_NO];
        byte[] id = (byte[]) got[0], data = (byte[]) got[1];
        String group = (String) got[2];
        switch (kind) {
        case EVENT_STATE:
            NfcAdapter.meglerState((int) m[VALUE]);
            break;
        case EVENT_TAG:
            if (sPending != null) dispatchPending();
            sPending = Tag.meglerOf(tagNo, (int) m[VALUE], id, (m[FLAGS] & 4) != 0 ? -1 : (int) m[ATQA], (int) m[SAK], data, (int) m[EXTRA]);
            sPendingNo = tagNo;
            sPendingUntil = android.os.SystemClock.uptimeMillis() + (NfcAdapter.meglerSkipsNdef() ? 0 : NDEF_WAIT_MS);
            if (NfcAdapter.meglerSkipsNdef()) dispatchPending();
            break;
        case EVENT_NDEF: {
            NdefMessage msg = null;
            if (data != null && data.length > 0) {
                try {
                    msg = new NdefMessage(data);
                } catch (Exception e) {
                    Log.w(TAG, "tag " + tagNo + ": its NDEF message does not parse: " + e);
                }
            }
            if (sPending != null && sPendingNo == tagNo) {
                int cardState = (m[FLAGS] & 1) != 0 ? 2 : (m[FLAGS] & 2) != 0 ? 3 : 1;
                sPending.meglerNdef((int) m[VALUE], (int) m[EXTRA], cardState, msg);
                dispatchPending();
            }
            break;
        }
        case EVENT_TAG_LOST:
            if (sPending != null && sPendingNo == tagNo) sPending = null;
            break;
        case EVENT_GROUP:
            if (group != null) CardEmulation.meglerGroup(group, (int) m[VALUE]);
            break;
        case EVENT_APDU:
            apdu((int) m[CONN], data);
            break;
        case EVENT_DEACTIVATED:
            deactivated((int) m[CONN], (int) m[VALUE]);
            break;
        default:
            break;
        }
    }

    /* ------------------------------------------------------------------ card emulation */

    /** One AID group of a HostApduService of the app's, as its XML declares it. */
    public static final class Group {
        public final String name, category, description;
        public final ComponentName service;
        public final ArrayList<String> aids = new ArrayList<>();
        public int policy = -2;
        public int asked = -2;            /* what was asked of the phone last (setPreferredService remembers the one before) */
        boolean autoEnabled;              /* (a group of the category other turned on once in this run) */
        Group(String name, ComponentName service, String category, String description) {
            this.name = name;
            this.service = service;
            this.category = category;
            this.description = description;
        }
    }

    private static final ArrayList<Group> sGroups = new ArrayList<>();
    private static boolean sRegistered;

    /** The app's AID groups, read once from its HostApduServices' XML. */
    public static synchronized java.util.List<Group> groups() {
        if (!sRegistered) {
            sRegistered = true;
            readGroups();
        }
        return new ArrayList<>(sGroups);
    }

    /**
     * As the app starts (megler.AppRunner): its HostApduServices' AID groups registered with the phone, as Android's NFC
     * service registers an installed app's. Nothing for an app with none.
     */
    public static void appStarted() {
        boolean any = false;
        for (Manifest.Component c : Manifest.services) any |= isApduService(c);
        if (!any) return;
        try {
            if (!hasHce()) {
                Log.i(TAG, "the app has a HostApduService, and the phone emulates no cards for apps: its AID groups are not registered");
                return;
            }
            ensure();
            for (Group g : groups()) {
                byte[][] aids = new byte[g.aids.size()][];
                for (int i = 0; i < aids.length; i++) aids[i] = hex(g.aids.get(i));
                registerGroup(g.name, CardEmulation.CATEGORY_PAYMENT.equals(g.category) ? CATEGORY_PAYMENT : CATEGORY_OTHER, aids, g.description);
            }
        } catch (Throwable t) {
            Log.w(TAG, "the app's card emulation was not registered: " + t, t);
        }
    }

    private static boolean isApduService(Manifest.Component c) {
        if (!"android.permission.BIND_NFC_SERVICE".equals(c.permission) || c.metaData == null || c.metaData.getInt(HostApduService.SERVICE_META_DATA, 0) == 0) return false;
        for (Manifest.Filter f : c.filters) if (f.actions.contains(HostApduService.SERVICE_INTERFACE)) return true;
        return false;
    }

    /* The XML of each HostApduService: <host-apdu-service> with <aid-group android:category android:description>, each with <aid-filter android:name>. */
    private static void readGroups() {
        android.content.Context app = AppRunner.application() != null ? AppRunner.application() : ContextImpl.app();
        if (app == null) return;
        for (Manifest.Component c : Manifest.services) {
            if (!isApduService(c)) continue;
            ComponentName service = new ComponentName(Native.packageName(), c.name);
            int n = 0;
            try (android.content.res.XmlResourceParser p = app.getResources().getXml(c.metaData.getInt(HostApduService.SERVICE_META_DATA))) {
                Group g = null;
                final String NS = "http://schemas.android.com/apk/res/android";
                for (int ev = p.next(); ev != org.xmlpull.v1.XmlPullParser.END_DOCUMENT; ev = p.next()) {
                    if (ev == org.xmlpull.v1.XmlPullParser.START_TAG && "aid-group".equals(p.getName())) {
                        String category = p.getAttributeValue(NS, "category");
                        String description = text(app, p, p.getAttributeResourceValue(NS, "description", 0), p.getAttributeValue(NS, "description"));
                        g = new Group(c.name + "#" + n++, service, CardEmulation.CATEGORY_PAYMENT.equals(category) ? CardEmulation.CATEGORY_PAYMENT : CardEmulation.CATEGORY_OTHER,
                                description);
                        sGroups.add(g);
                    } else if (ev == org.xmlpull.v1.XmlPullParser.START_TAG && g != null && ("aid-filter".equals(p.getName()) || "aid-prefix-filter".equals(p.getName()))) {
                        String aid = text(app, p, p.getAttributeResourceValue(NS, "name", 0), p.getAttributeValue(NS, "name"));
                        if (aid != null && isAid(aid)) g.aids.add(aid.toUpperCase(java.util.Locale.ROOT));
                        else Log.w(TAG, c.name + ": an AID that is none: " + aid);
                    } else if (ev == org.xmlpull.v1.XmlPullParser.END_TAG && "aid-group".equals(p.getName())) {
                        g = null;
                    }
                }
            } catch (Exception e) {
                Log.w(TAG, c.name + ": its host_apdu_service XML does not read: " + e);
            }
        }
    }

    private static String text(android.content.Context app, android.content.res.XmlResourceParser p, int res, String literal) {
        if (res != 0) {
            try {
                return app.getResources().getString(res);
            } catch (RuntimeException e) {
                return literal;
            }
        }
        return literal;
    }

    /** An AID as Android takes one: 5 to 16 bytes in hexadecimal (an even number of digits). */
    public static boolean isAid(String aid) {
        if (aid == null || aid.length() < 10 || aid.length() > 32 || (aid.length() & 1) != 0) return false;
        for (int i = 0; i < aid.length(); i++) if (Character.digit(aid.charAt(i), 16) < 0) return false;
        return true;
    }

    public static byte[] hex(String s) {
        byte[] b = new byte[s.length() / 2];
        for (int i = 0; i < b.length; i++) b[i] = (byte) (Character.digit(s.charAt(2 * i), 16) << 4 | Character.digit(s.charAt(2 * i + 1), 16));
        return b;
    }

    public static String hex(byte[] b, int from, int to) {
        StringBuilder s = new StringBuilder();
        for (int i = from; i < to; i++) s.append(Character.toUpperCase(Character.forDigit(b[i] >> 4 & 15, 16))).append(Character.toUpperCase(Character.forDigit(b[i] & 15, 16)));
        return s.toString();
    }

    /* The service each reader's connection has selected, and the connection a service answers now. */
    private static final HashMap<Integer, ComponentName> sSelected = new HashMap<>();
    private static final HashMap<ComponentName, Integer> sAnswering = new HashMap<>();
    private static final byte[] FILE_NOT_FOUND = { 0x6A, (byte) 0x82 }, UNKNOWN_ERROR = { 0x6F, 0x00 };

    /** The service a group of which takes the AID and is on (enabled, or in front), by its groups' order; null for none. */
    private static ComponentName route(String aid) {
        ComponentName best = null;
        for (Group g : groups()) {
            if (!g.aids.contains(aid)) continue;
            int p = groupPolicy(g.name);
            if (p == GROUP_FOREGROUND) return g.service;
            if (p == GROUP_ENABLED && best == null) best = g.service;
        }
        return best;
    }

    private static void apdu(final int conn, final byte[] command) {
        if (command == null || command.length < 4) {
            respond(conn, UNKNOWN_ERROR);
            return;
        }
        // SELECT by DF name (an AID): CLA 00, INS A4, P1 04, Lc, the AID.
        if ((command[0] & 0xff) == 0x00 && (command[1] & 0xff) == 0xA4 && (command[2] & 0xff) == 0x04 && command.length >= 5) {
            int lc = command[4] & 0xff;
            String aid = command.length >= 5 + lc ? hex(command, 5, 5 + lc) : "";
            ComponentName to = route(aid);
            ComponentName before = sSelected.get(conn);
            if (before != null && !before.equals(to)) deactivated(before, HostApduService.DEACTIVATION_DESELECTED);
            if (to == null) {
                sSelected.remove(conn);
                Log.i(TAG, "connection " + conn + ": the AID " + aid + " is no service's of the app's (or its group is off): 6A82");
                respond(conn, FILE_NOT_FOUND);
                return;
            }
            sSelected.put(conn, to);
            Log.i(TAG, "connection " + conn + ": the AID " + aid + " selects " + to.getClassName());
        }
        final ComponentName service = sSelected.get(conn);
        if (service == null) {
            respond(conn, UNKNOWN_ERROR);
            return;
        }
        // (Android calls processCommandApdu on the service's main thread.)
        sMain.post(() -> {
            try {
                android.app.Service s = Services.service(service);
                if (!(s instanceof HostApduService)) {
                    respond(conn, UNKNOWN_ERROR);
                    return;
                }
                sAnswering.put(service, conn);
                byte[] r = ((HostApduService) s).processCommandApdu(command, null);
                if (r != null) respond(conn, r);
            } catch (Throwable t) {
                Log.w(TAG, service.getClassName() + ".processCommandApdu: " + t, t);
                respond(conn, UNKNOWN_ERROR);
            }
        });
    }

    /** HostApduService.sendResponseApdu: the response to the connection the service answers. */
    public static void sendResponse(HostApduService s, byte[] apdu) {
        Integer conn = sAnswering.get(new ComponentName(Native.packageName(), s.getClass().getName()));
        if (conn == null) {
            Log.w(TAG, s.getClass().getName() + ".sendResponseApdu with no reader's APDU to answer");
            return;
        }
        respond(conn, apdu);
    }

    /** HostApduService.notifyUnhandled: Android takes the AID for none of the service's and routes on; here the reader is told so. */
    public static void unhandled(HostApduService s) { sendResponse(s, FILE_NOT_FOUND); }

    private static void deactivated(final int conn, int reason) {
        ComponentName service = sSelected.remove(conn);
        if (service != null) deactivated(service, reason);
    }

    private static void deactivated(final ComponentName service, final int reason) {
        sAnswering.remove(service);
        sMain.post(() -> {
            try {
                android.app.Service s = Services.service(service);
                if (s instanceof HostApduService) ((HostApduService) s).onDeactivated(reason);
            } catch (Throwable t) {
                Log.w(TAG, service.getClassName() + ".onDeactivated: " + t, t);
            }
        });
    }

    /* ------------------------------------------------------------------ Android's screens */

    /* An app's request to be the default payment service, waiting for the phone's answer: its activity and request code. */
    private static Activity sDefaultCaller;
    private static int sDefaultRequest = -1;
    private static String sDefaultGroup;

    /**
     * Android's own screens about NFC, which an app starts (AppRunner.startActivity): CardEmulation.ACTION_CHANGE_DEFAULT, the
     * dialog that makes a service the default for payment -- the phone's own question here (its payment group enabled: Windows
     * asks the user whether that card is the one for tap to pay), the result RESULT_OK when it is, RESULT_CANCELED when not;
     * Settings.ACTION_NFC_SETTINGS and ACTION_NFC_PAYMENT_SETTINGS show the phone's settings. False for any other intent.
     */
    public static boolean request(Activity caller, Intent i, int request) {
        String action = i != null ? i.getAction() : null;
        if (CardEmulation.ACTION_CHANGE_DEFAULT.equals(action)) {
            ComponentName service = (ComponentName) i.getParcelableExtra(CardEmulation.EXTRA_SERVICE_COMPONENT);
            String category = i.getStringExtra(CardEmulation.EXTRA_CATEGORY);
            Group target = null;
            for (Group g : groups()) if (g.service.equals(service) && g.category.equals(category != null ? category : CardEmulation.CATEGORY_PAYMENT)) target = g;
            if (target == null || !hasHce()) {
                Log.i(TAG, "asked to make " + service + " the default for " + category + ": no such group of the app's");
                result(caller, request, Activity.RESULT_CANCELED);
                return true;
            }
            if (groupPolicy(target.name) == GROUP_ENABLED) {
                result(caller, request, Activity.RESULT_OK);
                return true;
            }
            sDefaultCaller = caller;
            sDefaultRequest = request;
            sDefaultGroup = target.name;
            activate(target.name, GROUP_ENABLED);
            return true;
        }
        if (android.provider.Settings.ACTION_NFC_SETTINGS.equals(action) || android.provider.Settings.ACTION_NFCSHARING_SETTINGS.equals(action)) {
            settings(SETTINGS_NFC);
            return true;
        }
        if (android.provider.Settings.ACTION_NFC_PAYMENT_SETTINGS.equals(action)) {
            settings(SETTINGS_PAYMENT);
            return true;
        }
        return false;
    }

    /** A group's activation came (CardEmulation): the request waiting for it answered. */
    public static void groupChanged(String group, int policy) {
        // A group of the category other is on as soon as it is registered, as Android routes such a service's AIDs at once;
        // the phone registers every group off, and turns one of these on asking nobody, unless another app's has its AIDs.
        if (policy == GROUP_DISABLED)
            for (Group g : groups())
                if (g.name.equals(group) && CardEmulation.CATEGORY_OTHER.equals(g.category) && !g.autoEnabled) {
                    g.autoEnabled = true;
                    activate(g.name, GROUP_ENABLED);
                }
        if (group.equals(sDefaultGroup) && sDefaultCaller != null) {
            Activity a = sDefaultCaller;
            int req = sDefaultRequest;
            sDefaultCaller = null;
            sDefaultGroup = null;
            result(a, req, policy == GROUP_ENABLED ? Activity.RESULT_OK : Activity.RESULT_CANCELED);
        }
    }

    private static void result(final Activity caller, final int request, final int code) {
        if (caller == null || request < 0) return;
        sMain.post(() -> caller.meglerActivityResult(request, code, null));
    }
}
