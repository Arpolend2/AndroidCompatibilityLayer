package megler;
import java.util.HashMap;
public final class Fill {
    public static Object get(HashMap<String, Object> map, String key) { return map == null ? null : map.get(key); }
    public static HashMap<String, Object> put(HashMap<String, Object> map, String key, Object value) {
        if (map == null) map = new HashMap<>();
        map.put(key, value);
        return map;
    }
}
