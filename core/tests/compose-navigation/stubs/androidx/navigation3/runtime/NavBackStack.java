package androidx.navigation3.runtime;

import java.util.AbstractList;
import java.util.ArrayList;

public final class NavBackStack extends AbstractList<Object> {
    public static final class Backing extends ArrayList<Object> {}
    private Backing base;
    public NavBackStack(Backing list) { initialize(list); }
    public void initialize(Backing list) {
        if (list == null) throw new IllegalStateException("constructor failed");
        base = list;
    }
    public Object get(int index) { return base.get(index); }
    public int size() { return base.size(); }
    public boolean add(Object value) { return base.add(value); }
    public Object remove(int index) { return base.remove(index); }
}
