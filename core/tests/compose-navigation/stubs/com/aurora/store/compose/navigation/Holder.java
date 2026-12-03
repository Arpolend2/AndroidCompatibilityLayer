package com.aurora.store.compose.navigation;

import java.util.AbstractList;
import java.util.ArrayList;

public final class Holder {
    Stack stack;

    public static final class Backing extends ArrayList<Object> {}
    public static final class Stack extends AbstractList<Object> {
        private final Backing backing;
        public Stack(Backing backing) { this.backing = backing; }
        public void push(Key item) { backing.add(item); }
        public Object get(int index) { return backing.get(index); }
        public int size() { return backing.size(); }
    }

    public static final class Another {
        OtherStack stack;
    }
    public static final class OtherStack extends AbstractList<Object> {
        private final Backing backing;
        public OtherStack(Backing backing) { this.backing = backing; }
        public void push(Key item) { backing.add(item); }
        public Object get(int index) { return backing.get(index); }
        public int size() { return backing.size(); }
    }
}
