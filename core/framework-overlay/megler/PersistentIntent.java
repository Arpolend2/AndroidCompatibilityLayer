package megler;

import android.content.ComponentName;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Collections;

/** No Java object deserialization, process-local Parcel handles, or incomplete Intent URI encoding. */
public final class PersistentIntent {
    private static final int MAGIC = 0x494e5431;
    private static final int LIMIT = 128 * 1024;

    private PersistentIntent() {}

    public static byte[] encode(Intent intent) throws IOException {
        if (intent == null || intent.getClipData() != null || intent.getSelector() != null ||
                intent.getSourceBounds() != null)
            throw new IOException("Background delivery cannot persist this Intent");
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        DataOutputStream output = new DataOutputStream(bytes);
        output.writeInt(MAGIC);
        text(output, intent.getAction());
        text(output, intent.getDataString());
        text(output, intent.getType());
        text(output, intent.getPackage());
        text(output, intent.getComponent() == null ? null : intent.getComponent().flattenToString());
        text(output, intent.getIdentifier());
        output.writeInt(intent.getFlags());
        ArrayList<String> categories = new ArrayList<>();
        if (intent.getCategories() != null) categories.addAll(intent.getCategories());
        Collections.sort(categories);
        if (categories.size() > 64) throw new IOException("Too many background Intent categories");
        output.writeInt(categories.size());
        for (String category : categories) text(output, category);
        bundle(output, intent.getExtras(), 0);
        output.flush();
        if (bytes.size() > LIMIT) throw new IOException("Background Intent payload too large");
        return bytes.toByteArray();
    }

    public static Intent decode(byte[] bytes) throws IOException {
        if (bytes == null || bytes.length > LIMIT) throw new IOException("Background Intent payload too large");
        DataInputStream input = new DataInputStream(new ByteArrayInputStream(bytes));
        if (input.readInt() != MAGIC) throw new IOException("Invalid background Intent format");
        Intent intent = new Intent(text(input));
        String data = text(input), type = text(input), pkg = text(input), component = text(input);
        intent.setDataAndType(data == null ? null : Uri.parse(data), type);
        intent.setPackage(pkg);
        if (component != null) {
            ComponentName target = ComponentName.unflattenFromString(component);
            if (target == null) throw new IOException("Invalid background Intent component");
            intent.setComponent(target);
        }
        intent.setIdentifier(text(input));
        intent.setFlags(input.readInt());
        int count = count(input, 64);
        for (int n = 0; n < count; n++) {
            String category = text(input);
            if (category == null) throw new IOException("Invalid background Intent category");
            intent.addCategory(category);
        }
        Bundle extras = bundle(input, 0);
        if (extras != null) intent.replaceExtras(extras);
        if (input.read() != -1) throw new IOException("Trailing background Intent data");
        return intent;
    }

    public static String key(int kind, int request, String creator, Intent intent) throws IOException {
        Intent filter = new Intent(intent);
        filter.replaceExtras((Bundle) null);
        filter.setFlags(0);
        filter.setClipData(null);
        filter.setSelector(null);
        filter.setSourceBounds(null);
        byte[] bytes = encode(filter);
        StringBuilder result = new StringBuilder().append(kind).append(':').append(request)
            .append(':').append(creator).append(':');
        try {
            for (byte b : java.security.MessageDigest.getInstance("SHA-256").digest(bytes)) {
                result.append(Character.forDigit((b >> 4) & 15, 16));
                result.append(Character.forDigit(b & 15, 16));
            }
        } catch (java.security.NoSuchAlgorithmException error) {
            throw new IOException("Background Intent identity unavailable", error);
        }
        return result.toString();
    }

    private static void text(DataOutputStream output, String value) throws IOException {
        output.writeBoolean(value != null);
        if (value != null) {
            if (value.length() > 16000) throw new IOException("Background Intent string too long");
            output.writeUTF(value);
        }
    }

    private static String text(DataInputStream input) throws IOException {
        if (!input.readBoolean()) return null;
        String value = input.readUTF();
        if (value.length() > 16000) throw new IOException("Background Intent string too long");
        return value;
    }

    private static int count(DataInputStream input, int limit) throws IOException {
        int count = input.readInt();
        if (count < 0 || count > limit) throw new IOException("Invalid background Intent element count");
        return count;
    }

    private static void bundle(DataOutputStream output, Bundle bundle, int depth) throws IOException {
        if (depth > 4) throw new IOException("Background Intent Bundle nesting too deep");
        if (bundle == null) { output.writeInt(-1); return; }
        ArrayList<String> keys = new ArrayList<>(bundle.keySet());
        Collections.sort(keys);
        if (keys.size() > 64) throw new IOException("Too many background Intent extras");
        output.writeInt(keys.size());
        for (String key : keys) {
            text(output, key);
            Object value = bundle.get(key);
            if (value == null) output.writeByte(0);
            else if (value instanceof String) { output.writeByte(1); text(output, (String) value); }
            else if (value instanceof Integer) { output.writeByte(2); output.writeInt((Integer) value); }
            else if (value instanceof Long) { output.writeByte(3); output.writeLong((Long) value); }
            else if (value instanceof Boolean) { output.writeByte(4); output.writeBoolean((Boolean) value); }
            else if (value instanceof Double) { output.writeByte(5); output.writeDouble((Double) value); }
            else if (value instanceof Float) { output.writeByte(6); output.writeFloat((Float) value); }
            else if (value instanceof byte[]) {
                output.writeByte(7);
                byte[] data = (byte[]) value;
                if (data.length > LIMIT) throw new IOException("Background Intent byte array too large");
                output.writeInt(data.length); output.write(data);
            } else if (value instanceof Bundle) { output.writeByte(8); bundle(output, (Bundle) value, depth + 1); }
            else if (value instanceof String[]) {
                output.writeByte(9);
                String[] data = (String[]) value;
                if (data.length > 1024) throw new IOException("Background Intent array too large");
                output.writeInt(data.length);
                for (String element : data) {
                    text(output, element);
                    if (output.size() > LIMIT) throw new IOException("Background Intent payload too large");
                }
            } else {
                throw new IOException("Background Intent extra type is not persistable");
            }
            if (output.size() > LIMIT) throw new IOException("Background Intent payload too large");
        }
    }

    private static Bundle bundle(DataInputStream input, int depth) throws IOException {
        if (depth > 4) throw new IOException("Background Intent Bundle nesting too deep");
        int count = input.readInt();
        if (count == -1) return null;
        if (count < 0 || count > 64) throw new IOException("Invalid background Intent extras count");
        Bundle bundle = new Bundle();
        for (int n = 0; n < count; n++) {
            String key = text(input);
            if (key == null || bundle.containsKey(key)) throw new IOException("Invalid background Intent extra key");
            switch (input.readUnsignedByte()) {
            case 0: bundle.putString(key, null); break;
            case 1: bundle.putString(key, text(input)); break;
            case 2: bundle.putInt(key, input.readInt()); break;
            case 3: bundle.putLong(key, input.readLong()); break;
            case 4: bundle.putBoolean(key, input.readBoolean()); break;
            case 5: bundle.putDouble(key, input.readDouble()); break;
            case 6: bundle.putFloat(key, input.readFloat()); break;
            case 7:
                byte[] data = new byte[count(input, LIMIT)];
                input.readFully(data); bundle.putByteArray(key, data); break;
            case 8: bundle.putBundle(key, bundle(input, depth + 1)); break;
            case 9:
                String[] strings = new String[count(input, 1024)];
                for (int k = 0; k < strings.length; k++) strings[k] = text(input);
                bundle.putStringArray(key, strings); break;
            default: throw new IOException("Invalid background Intent extra type");
            }
        }
        return bundle;
    }
}
