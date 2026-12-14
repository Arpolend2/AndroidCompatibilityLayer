import android.nfc.Tag;
import android.nfc.NdefMessage;
import android.nfc.NdefRecord;
import android.nfc.tech.TagTechnology;
import android.os.Bundle;
import android.os.Parcel;
import java.io.IOException;
import java.util.Arrays;

public class TagTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        Bundle a = new Bundle();
        a.putShort("sak", (short) 8);
        Tag tag = Tag.createMockTag(new byte[] {1, 2}, new int[] {TagTechnology.NFC_A, TagTechnology.ISO_DEP},
                new Bundle[] {a, null}, 42);
        check("ACL NFC: tag metadata available".equals(android.util.Log.lastMessage), "overlay diagnostic");
        check(Arrays.equals(tag.getId(), new byte[] {1, 2}), "UID");
        check(Arrays.equals(tag.getTechList(), new String[] {"android.nfc.tech.NfcA", "android.nfc.tech.IsoDep"}),
                "technology names");
        check(tag.hasTech(TagTechnology.ISO_DEP) && !tag.hasTech(TagTechnology.NDEF), "technology membership");
        check(tag.getTechExtras(TagTechnology.NFC_A).getShort("sak") == 8, "technology extras");
        check(tag.getTechExtras(TagTechnology.NDEF) == null, "missing technology extras");
        check(tag.getConnectedTechnology() == -1, "initial connection");
        check(tag.setConnectedTechnology(TagTechnology.NFC_A), "connect first technology");
        check(!tag.setConnectedTechnology(TagTechnology.ISO_DEP), "exclusive connection");
        tag.setTechnologyDisconnected();
        check(tag.setConnectedTechnology(TagTechnology.ISO_DEP), "connect after disconnect");
        try {
            tag.rediscover();
            throw new AssertionError("rediscover while connected succeeded");
        } catch (IllegalStateException expected) { }

        Parcel parcel = Parcel.obtain();
        tag.writeToParcel(parcel, 0);
        parcel.setDataPosition(0);
        Tag restored = Tag.CREATOR.createFromParcel(parcel);
        check(Arrays.equals(restored.getId(), tag.getId()), "parcel UID");
        check(Arrays.equals(restored.getTechCodeList(), tag.getTechCodeList()), "parcel technologies");
        check(restored.getTechExtras(TagTechnology.NFC_A).getShort("sak") == 8, "parcel extras");
        check(restored.getCookie() == 42 && restored.getConnectedTechnology() == -1, "parcel state");
        parcel.recycle();

        Tag ndefTag = Tag.meglerOf(1, 1 << TagTechnology.NFC_A, new byte[] {1}, -1, 0, null, 0);
        NdefMessage message = new NdefMessage(new NdefRecord[] {NdefRecord.createTextRecord("en", "test")});
        ndefTag.meglerNdef(2, 0, 3, message);
        check(ndefTag.getTechExtras(TagTechnology.NFC_A).getByteArray("atqa") == null, "unknown ATQA");
        parcel = Parcel.obtain();
        ndefTag.writeToParcel(parcel, 0);
        parcel.setDataPosition(0);
        Tag restoredNdef = Tag.CREATOR.createFromParcel(parcel);
        check(restoredNdef.meglerCachedNdef() != null &&
              Arrays.equals(restoredNdef.meglerCachedNdef().toByteArray(), message.toByteArray()), "parcel NDEF");
        check(restoredNdef.getTechExtras(TagTechnology.NDEF).getInt("ndefcardstate") == 3, "unknown card state");
        parcel.recycle();

        try {
            restored.rediscover();
            throw new AssertionError("rediscover without service succeeded");
        } catch (IOException expected) {
            check(expected.getMessage() != null, "rediscover error");
        }
        try {
            Tag.createMockTag(null, new int[] {99}, null, 0);
            throw new AssertionError("unknown technology accepted");
        } catch (IllegalArgumentException expected) { }
        System.out.println("NFC Tag host tests passed");
    }
}
