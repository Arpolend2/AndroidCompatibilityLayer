package megler.test.nfc;

import android.nfc.cardemulation.HostApduService;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import java.util.concurrent.BlockingQueue;
import java.util.concurrent.LinkedBlockingQueue;

/**
 * The app's emulated card: a loyalty card's SELECT answered 9000; a GET DATA answered later, by sendResponseApdu from the
 * main thread, as a card that asks its server first does; the PPSE's SELECT answered with an FCI. What it heard goes to
 * HEARD for the test's steps, on the main thread, as Android calls a HostApduService.
 */
public class Card extends HostApduService {
    static final BlockingQueue<String> HEARD = new LinkedBlockingQueue<>();
    private static final String T = "NfcTest";

    static String hex(byte[] b) {
        StringBuilder s = new StringBuilder();
        for (byte x : b) s.append(String.format("%02X", x & 0xff));
        return s.toString();
    }

    static byte[] bytes(String hex) {
        byte[] b = new byte[hex.length() / 2];
        for (int i = 0; i < b.length; i++) b[i] = (byte) Integer.parseInt(hex.substring(2 * i, 2 * i + 2), 16);
        return b;
    }

    @Override
    public byte[] processCommandApdu(byte[] command, Bundle extras) {
        String c = hex(command);
        boolean main = Looper.myLooper() == Looper.getMainLooper();
        Log.i(T, "card: " + c + (main ? "" : " (not on the main thread)"));
        HEARD.add("apdu " + c + (main ? "" : " off-main"));
        if (c.startsWith("00A4040007F0010203040506")) return bytes("9000");
        if (c.startsWith("80CA")) {
            new Handler(Looper.getMainLooper()).post(() -> sendResponseApdu(bytes("CAFE9000")));
            return null;
        }
        if (c.startsWith("00A404000E325041592E5359532E4444463031")) return bytes("6F00" + "9000");
        return bytes("6D00");
    }

    @Override
    public void onDeactivated(int reason) {
        Log.i(T, "card: deactivated " + reason);
        HEARD.add("deactivated " + reason);
    }
}
