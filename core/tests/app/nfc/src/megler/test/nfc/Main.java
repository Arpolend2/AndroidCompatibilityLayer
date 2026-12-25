package megler.test.nfc;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.ComponentName;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.nfc.NdefMessage;
import android.nfc.NdefRecord;
import android.nfc.NfcAdapter;
import android.nfc.NfcManager;
import android.nfc.Tag;
import android.nfc.TagLostException;
import android.nfc.cardemulation.CardEmulation;
import android.nfc.tech.IsoDep;
import android.nfc.tech.Ndef;
import android.nfc.tech.NfcA;
import android.os.Bundle;
import android.os.Parcelable;
import android.util.Log;
import android.widget.TextView;
import java.util.Arrays;
import java.util.List;
import java.util.concurrent.BlockingQueue;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;

/**
 * NFC as an app uses it, on the test's stand-in for the shell's controller (core/tests/mg_nfc_standin.c): a controller that
 * is on and emulates cards, a tag held to the phone each time an activity starts reading (an ISO-DEP card with an NDEF
 * message, https://megler.example/nfc), and a reader that talks to the app's card each time one of its AID groups is
 * enabled. A thread of the app's goes through the steps and says how each went.
 */
public class Main extends Activity {
    private static final String T = "NfcTest";
    private int ok, failed;
    private String detail = "";
    private NfcAdapter adapter;
    private final CountDownLatch resumed = new CountDownLatch(1);
    private final BlockingQueue<Object> tags = new LinkedBlockingQueue<>();
    private volatile int defaultResult = -2;
    private final CountDownLatch defaultAnswered = new CountDownLatch(1);
    private ComponentName card;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Log.i(T, "onCreate");
        TextView v = new TextView(this);
        v.setText("NFC");
        setContentView(v);
        card = new ComponentName(this, Card.class);
        new Thread(this::steps, "steps").start();
    }

    @Override
    protected void onResume() {
        super.onResume();
        resumed.countDown();
    }

    @Override
    protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        tags.add(i);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (request == 5) {
            defaultResult = result;
            defaultAnswered.countDown();
        }
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        Log.i(T, "onDestroy");
    }

    private interface Step { boolean run() throws Exception; }

    private void step(String name, Step s) {
        boolean good;
        detail = "";
        try {
            good = s.run();
        } catch (Throwable e) {
            Log.e(T, name + " threw", e);
            detail += " " + e;
            good = false;
        }
        if (good) ok++;
        else failed++;
        Log.i(T, name + (good ? " ok" : " FAILED " + detail));
    }

    /** What the card heard next, within 30 seconds (qemu is slow). */
    private static String heard() throws InterruptedException {
        String s = Card.HEARD.poll(30, TimeUnit.SECONDS);
        return s == null ? "(nothing)" : s;
    }

    private void onUi(Runnable r) throws InterruptedException {
        CountDownLatch done = new CountDownLatch(1);
        runOnUiThread(() -> {
            try {
                r.run();
            } finally {
                done.countDown();
            }
        });
        done.await(30, TimeUnit.SECONDS);
    }

    private void steps() {
        step("adapter", () -> {
            adapter = NfcAdapter.getDefaultAdapter(this);
            PackageManager pm = getPackageManager();
            NfcManager m = (NfcManager) getSystemService(NFC_SERVICE);
            detail = "adapter=" + adapter + " enabled=" + (adapter != null && adapter.isEnabled()) + " nfc=" + pm.hasSystemFeature(PackageManager.FEATURE_NFC)
                    + " hce=" + pm.hasSystemFeature(PackageManager.FEATURE_NFC_HOST_CARD_EMULATION);
            return adapter != null && adapter.isEnabled() && pm.hasSystemFeature(PackageManager.FEATURE_NFC)
                    && pm.hasSystemFeature(PackageManager.FEATURE_NFC_HOST_CARD_EMULATION) && m != null && m.getDefaultAdapter() == adapter;
        });
        step("ndef", () -> {
            NdefMessage msg = new NdefMessage(NdefRecord.createUri("https://megler.example/nfc"), NdefRecord.createTextRecord("en", "Hello"),
                    NdefRecord.createMime("application/x-megler", new byte[] { 1, 2, 3 }), NdefRecord.createApplicationRecord("megler.test.nfc"));
            byte[] b = msg.toByteArray();
            NdefMessage back = new NdefMessage(b);
            NdefRecord[] r = back.getRecords();
            // A URI record of the "https://" prefix (04) and a long record whose payload is 300 bytes, written and read.
            NdefRecord big = NdefRecord.createMime("text/plain", new byte[300]);
            NdefMessage bigBack = new NdefMessage(new NdefMessage(big).toByteArray());
            detail = "bytes=" + b.length + " head=" + Card.hex(Arrays.copyOf(b, 6)) + " uri=" + r[0].toUri() + " mime=" + r[2].toMimeType();
            // (The first record: MB, a short record of a well-known type, 1 byte of type, 19 of payload, "U", the prefix 04.)
            return back.equals(msg) && r.length == 4 && "9101135504".equals(Card.hex(Arrays.copyOf(b, 5)))
                    && Uri.parse("https://megler.example/nfc").equals(r[0].toUri()) && "text/plain".equals(r[1].toMimeType())
                    && "application/x-megler".equals(r[2].toMimeType()) && bigBack.getRecords()[0].getPayload().length == 300 && b.length == msg.getByteArrayLength();
        });
        step("card-emulation", () -> {
            CardEmulation ce = CardEmulation.getInstance(adapter);
            List<String> other = ce.getAidsForService(card, CardEmulation.CATEGORY_OTHER), payment = ce.getAidsForService(card, CardEmulation.CATEGORY_PAYMENT);
            detail = "other=" + other + " payment=" + payment + " modes=" + ce.getSelectionModeForCategory(CardEmulation.CATEGORY_PAYMENT) + "/"
                    + ce.getSelectionModeForCategory(CardEmulation.CATEGORY_OTHER);
            return other != null && other.equals(Arrays.asList("F0010203040506")) && payment != null
                    && payment.equals(Arrays.asList("325041592E5359532E4444463031", "A0000006581010"))
                    && ce.getSelectionModeForCategory(CardEmulation.CATEGORY_PAYMENT) == CardEmulation.SELECTION_MODE_PREFER_DEFAULT
                    && ce.getSelectionModeForCategory(CardEmulation.CATEGORY_OTHER) == CardEmulation.SELECTION_MODE_ASK_IF_CONFLICT
                    && ce.categoryAllowsForegroundPreference(CardEmulation.CATEGORY_OTHER);
        });
        // The reader's first visit, once the loyalty card's group is on: its SELECT, a GET DATA answered later, an AID of no
        // service's (the card deselected), the reader gone.
        step("hce-other", () -> {
            String a = heard(), b = heard(), c = heard();
            detail = a + " / " + b + " / " + c;
            boolean isDefault = CardEmulation.getInstance(adapter).isDefaultServiceForCategory(card, CardEmulation.CATEGORY_OTHER);
            detail += " default=" + isDefault;
            return "apdu 00A4040007F0010203040506".equals(a) && "apdu 80CA9F7F00".equals(b) && "deactivated 1".equals(c) && isDefault;
        });
        step("reader", () -> {
            resumed.await(30, TimeUnit.SECONDS);
            onUi(() -> adapter.enableReaderMode(this, tags::add, NfcAdapter.FLAG_READER_NFC_A, null));
            Object got = tags.poll(30, TimeUnit.SECONDS);
            if (!(got instanceof Tag)) {
                detail = "heard " + got;
                return false;
            }
            Tag tag = (Tag) got;
            List<String> techs = Arrays.asList(tag.getTechList());
            Ndef ndef = Ndef.get(tag);
            NdefMessage msg = ndef != null ? ndef.getCachedNdefMessage() : null;
            IsoDep iso = IsoDep.get(tag);
            NfcA a = NfcA.get(tag);
            iso.connect();
            byte[] select = iso.transceive(Card.bytes("00A4040007D276000085010100")), read = iso.transceive(Card.bytes("00B0000002"));
            iso.close();
            a.connect();
            byte[] page = a.transceive(new byte[] { 0x30, 0x00 });
            boolean refused = false;
            try {
                a.transceive(new byte[] { 0x60 });
            } catch (java.io.IOException e) {
                refused = !(e instanceof TagLostException);
            }
            a.close();
            detail = "id=" + Card.hex(tag.getId()) + " techs=" + techs + " uri=" + (msg != null ? msg.getRecords()[0].toUri() : null) + " type=" + (ndef != null ? ndef.getType() : null)
                    + " select=" + Card.hex(select) + " read=" + Card.hex(read) + " page=" + Card.hex(page) + " sak=" + a.getSak() + " atqa=" + Card.hex(a.getAtqa())
                    + " hist=" + Card.hex(iso.getHistoricalBytes()) + " refused=" + refused;
            // The reader mode off: the tag leaves with it, and a transceive on it is a TagLostException.
            onUi(() -> adapter.disableReaderMode(this));
            boolean lost = false;
            try {
                iso.connect();
            } catch (TagLostException e) {
                lost = true;
            }
            detail += " lost=" + lost;
            return "04A1B2C3D4E5F6".equals(Card.hex(tag.getId())) && techs.containsAll(Arrays.asList("android.nfc.tech.NfcA", "android.nfc.tech.IsoDep", "android.nfc.tech.Ndef"))
                    && msg != null && Uri.parse("https://megler.example/nfc").equals(msg.getRecords()[0].toUri()) && Ndef.NFC_FORUM_TYPE_4.equals(ndef.getType())
                    && ndef.isWritable() && ndef.getMaxSize() == 2048 && "9000".equals(Card.hex(select)) && "CAFE9000".equals(Card.hex(read))
                    && page.length == 16 && a.getSak() == 0x20 && "4400".equals(Card.hex(a.getAtqa())) && "80".equals(Card.hex(iso.getHistoricalBytes())) && refused && lost;
        });
        step("foreground-dispatch", () -> {
            IntentFilter ndef = new IntentFilter(NfcAdapter.ACTION_NDEF_DISCOVERED);
            ndef.addDataScheme("https");
            PendingIntent pi = PendingIntent.getActivity(this, 0, new Intent(this, Main.class).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP), 0);
            onUi(() -> adapter.enableForegroundDispatch(this, pi, new IntentFilter[] { ndef }, null));
            Object got = tags.poll(30, TimeUnit.SECONDS);
            onUi(() -> adapter.disableForegroundDispatch(this));
            if (!(got instanceof Intent)) {
                detail = "heard " + got;
                return false;
            }
            Intent i = (Intent) got;
            Tag tag = i.getParcelableExtra(NfcAdapter.EXTRA_TAG);
            Parcelable[] msgs = i.getParcelableArrayExtra(NfcAdapter.EXTRA_NDEF_MESSAGES);
            detail = "action=" + i.getAction() + " data=" + i.getData() + " tag=" + tag + " messages=" + (msgs != null ? msgs.length : -1);
            return NfcAdapter.ACTION_NDEF_DISCOVERED.equals(i.getAction()) && tag != null && Arrays.equals(tag.getId(), Card.bytes("04A1B2C3D4E5F6"))
                    && msgs != null && msgs.length == 1 && Uri.parse("https://megler.example/nfc").equals(i.getData());
        });
        // The default payment service asked for (Android's dialog, the phone's question here, which the stand-in's user
        // accepts): RESULT_OK, the card the default, and the reader's visit to the payment card.
        step("default-payment", () -> {
            CardEmulation ce = CardEmulation.getInstance(adapter);
            boolean before = ce.isDefaultServiceForCategory(card, CardEmulation.CATEGORY_PAYMENT);
            onUi(() -> startActivityForResult(new Intent(CardEmulation.ACTION_CHANGE_DEFAULT).putExtra(CardEmulation.EXTRA_CATEGORY, CardEmulation.CATEGORY_PAYMENT)
                    .putExtra(CardEmulation.EXTRA_SERVICE_COMPONENT, card), 5));
            boolean answered = defaultAnswered.await(30, TimeUnit.SECONDS);
            String a = heard(), b = heard();
            boolean after = ce.isDefaultServiceForCategory(card, CardEmulation.CATEGORY_PAYMENT);
            detail = "before=" + before + " answered=" + answered + " result=" + defaultResult + " after=" + after + " heard=" + a + " / " + b;
            return !before && answered && defaultResult == RESULT_OK && after && "apdu 00A404000E325041592E5359532E444446303100".equals(a) && "deactivated 0".equals(b);
        });
        step("preferred", () -> {
            CardEmulation ce = CardEmulation.getInstance(adapter);
            boolean[] r = new boolean[2];
            onUi(() -> {
                r[0] = ce.setPreferredService(this, card);
                r[1] = ce.unsetPreferredService(this);
            });
            detail = "set=" + r[0] + " unset=" + r[1];
            return r[0] && r[1];
        });
        step("settings", () -> {
            onUi(() -> startActivity(new Intent(android.provider.Settings.ACTION_NFC_SETTINGS)));
            return true;
        });
        Log.i(T, "done ok=" + ok + " failed=" + failed);
    }
}
