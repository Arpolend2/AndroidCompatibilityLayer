package android.content;

import android.os.BadParcelableException;
import android.os.Bundle;
import android.os.Parcel;
import android.os.PatternMatcher;
import android.os.PersistableBundle;
import java.util.ArrayList;
import java.util.IdentityHashMap;
import java.util.Iterator;

final class IntentFilterWire {
    private IntentFilterWire() {}

    private static String[] strings(Iterator<String> values) {
        ArrayList<String> result = new ArrayList<>();
        if (values != null) while (values.hasNext()) result.add(values.next());
        return result.toArray(new String[0]);
    }

    private static Object copyValue(Object value) {
        if (value instanceof boolean[]) return ((boolean[]) value).clone();
        if (value instanceof int[]) return ((int[]) value).clone();
        if (value instanceof long[]) return ((long[]) value).clone();
        if (value instanceof double[]) return ((double[]) value).clone();
        if (value instanceof String[]) return ((String[]) value).clone();
        return value;
    }

    private static Bundle bundle(PersistableBundle source, IdentityHashMap<PersistableBundle, Bundle> seen) {
        if (source == null) return null;
        Bundle result = seen.get(source);
        if (result != null) return result;
        result = new Bundle();
        seen.put(source, result);
        for (String key : source.keySet()) {
            Object value = source.get(key);
            result.putObject(key, value instanceof PersistableBundle
                ? bundle((PersistableBundle) value, seen) : copyValue(value));
        }
        return result;
    }

    private static PersistableBundle extras(Bundle source, IdentityHashMap<Bundle, PersistableBundle> seen) {
        if (source == null) return null;
        PersistableBundle result = seen.get(source);
        if (result != null) return result;
        result = new PersistableBundle();
        seen.put(source, result);
        for (String key : source.keySet()) {
            Object value = source.get(key);
            result.putObject(key, value instanceof Bundle ? extras((Bundle) value, seen) : copyValue(value));
        }
        return result;
    }

    static void write(IntentFilter filter, Parcel out) {
        Bundle data = new Bundle();
        data.putStringArray("actions", strings(filter.actionsIterator()));
        data.putStringArray("categories", strings(filter.categoriesIterator()));
        data.putStringArray("schemes", strings(filter.schemesIterator()));
        data.putStringArray("types", strings(filter.typesIterator()));
        int count = filter.countDataAuthorities();
        String[] hosts = new String[count];
        int[] ports = new int[count];
        boolean[] authorities = new boolean[count];
        for (int i = 0; i < count; i++) {
            IntentFilter.AuthorityEntry entry = filter.getDataAuthority(i);
            if (entry != null) {
                authorities[i] = true;
                hosts[i] = entry.getHost();
                ports[i] = entry.getPort();
            }
        }
        data.putStringArray("hosts", hosts);
        data.putIntArray("ports", ports);
        data.putBooleanArray("authorities", authorities);
        writePatterns(data, "paths", filter.countDataPaths(), i -> filter.getDataPath(i));
        writePatterns(data, "ssps", filter.countDataSchemeSpecificParts(), i -> filter.getDataSchemeSpecificPart(i));
        data.putInt("priority", filter.getPriority());
        data.putInt("order", filter.getOrder());
        data.putInt("visibility", filter.getVisibilityToInstantApp());
        data.putBoolean("autoVerify", filter.getAutoVerify());
        data.putBoolean("verified", filter.isVerified());
        data.putBoolean("complex", filter.meglerHasComplexDataConstraints());
        data.putBundle("extras", bundle(filter.getExtras(), new IdentityHashMap<>()));
        out.writeValue(data);
    }

    private interface PatternAt { PatternMatcher get(int index); }

    private static void writePatterns(Bundle data, String key, int count, PatternAt get) {
        String[] paths = new String[count];
        int[] types = new int[count];
        boolean[] present = new boolean[count];
        for (int i = 0; i < count; i++) {
            PatternMatcher pattern = get.get(i);
            if (pattern != null) {
                present[i] = true;
                paths[i] = pattern.getPath();
                types[i] = pattern.getType();
            }
        }
        data.putStringArray(key, paths);
        data.putIntArray(key + "Types", types);
        data.putBooleanArray(key + "Present", present);
    }

    private static String[] array(Bundle data, String key) {
        String[] values = data.getStringArray(key);
        if (values == null) throw new BadParcelableException("Missing IntentFilter " + key);
        return values;
    }

    private static void requireField(Bundle data, String key, Class<?> type, boolean nullable) {
        Object value = data.get(key);
        if (!data.containsKey(key) || (value == null ? !nullable : !type.isInstance(value)))
            throw new BadParcelableException("Invalid IntentFilter " + key);
    }

    static IntentFilter read(Bundle data) {
        requireField(data, "priority", Integer.class, false);
        requireField(data, "order", Integer.class, false);
        requireField(data, "visibility", Integer.class, false);
        requireField(data, "autoVerify", Boolean.class, false);
        requireField(data, "verified", Boolean.class, false);
        requireField(data, "complex", Boolean.class, false);
        requireField(data, "extras", Bundle.class, true);
        IntentFilter filter = new IntentFilter();
        for (String value : array(data, "actions")) filter.addAction(value);
        for (String value : array(data, "categories")) filter.addCategory(value);
        for (String value : array(data, "schemes")) filter.addDataScheme(value);
        try {
            for (String value : array(data, "types")) filter.addDataType(value);
        } catch (IntentFilter.MalformedMimeTypeException e) {
            throw new BadParcelableException(e);
        }
        String[] hosts = array(data, "hosts");
        int[] ports = data.getIntArray("ports");
        boolean[] present = data.getBooleanArray("authorities");
        if (ports == null || present == null || hosts.length != ports.length || hosts.length != present.length)
            throw new BadParcelableException("Invalid IntentFilter authorities");
        for (int i = 0; i < hosts.length; i++) {
            filter.addDataAuthority(present[i]
                ? new IntentFilter.AuthorityEntry(hosts[i], Integer.toString(ports[i])) : null);
        }
        readPatterns(data, "paths", filter, false);
        readPatterns(data, "ssps", filter, true);
        filter.setPriority(data.getInt("priority"));
        filter.setOrder(data.getInt("order"));
        filter.setVisibilityToInstantApp(data.getInt("visibility"));
        filter.setAutoVerify(data.getBoolean("autoVerify"));
        filter.setVerified(data.getBoolean("verified"));
        filter.setExtras(extras(data.getBundle("extras"), new IdentityHashMap<>()));
        filter.mComplexDataConstraints = data.getBoolean("complex");
        return filter;
    }

    private static void readPatterns(Bundle data, String key, IntentFilter filter, boolean ssp) {
        String[] paths = array(data, key);
        int[] types = data.getIntArray(key + "Types");
        boolean[] present = data.getBooleanArray(key + "Present");
        if (types == null || present == null || paths.length != types.length || paths.length != present.length)
            throw new BadParcelableException("Invalid IntentFilter " + key);
        for (int i = 0; i < paths.length; i++) {
            PatternMatcher pattern = present[i] ? new PatternMatcher(paths[i], types[i]) : null;
            if (ssp) filter.addDataSchemeSpecificPart(pattern);
            else filter.addDataPath(pattern);
        }
    }
}
