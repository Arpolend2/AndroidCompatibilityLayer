package megler;

import java.util.ArrayList;
import java.util.List;

final class ComposeBackStackTracker {
    interface Listener {
        long push(Object owner);
        void pop(Object owner, long token);
        void reset(Object owner);
    }

    private static final int MAX_ENTRIES = 256;
    private final Listener listener;
    private final ArrayList<Object> entries = new ArrayList<>();
    private final ArrayList<Long> tokens = new ArrayList<>();
    private Object owner;
    private Object stack;

    ComposeBackStackTracker(Listener listener) {
        this.listener = listener;
    }

    void beforeFrame(Object nextOwner, List<?> nextStack) {
        beforeFrame(nextOwner, nextStack, nextStack);
    }

    void beforeFrame(Object nextOwner, Object nextStack, List<?> values) {
        if (nextOwner == null || nextStack == null || values == null) {
            invalidate(nextOwner);
            return;
        }
        int size = values.size();
        if (size > MAX_ENTRIES) {
            if (owner == nextOwner) listener.reset(nextOwner);
            forget();
            return;
        }
        if (owner == nextOwner && stack == nextStack && entries.size() == size) {
            int same = 0;
            while (same < size && entries.get(same) == values.get(same)) same++;
            if (same == size && size == values.size()) return;
        }
        ArrayList<Object> current = new ArrayList<>(size);
        for (int i = 0; i < size; i++) current.add(values.get(i));
        if (size != values.size()) throw new IllegalStateException("navigation stack changed while sampled");

        if (owner != nextOwner || stack != nextStack) {
            if (owner == nextOwner) listener.reset(nextOwner);
            owner = nextOwner;
            stack = nextStack;
            replace(current);
            return;
        }

        int oldSize = entries.size();
        int common = 0;
        while (common < oldSize && common < size && entries.get(common) == current.get(common)) common++;
        if (common == oldSize && common == size) return;
        if (oldSize > 0 && size == oldSize + 1 && common == oldSize) {
            tokens.add(listener.push(owner));
            entries.add(current.get(size - 1));
            return;
        }
        if (size > 0 && size < oldSize && common == size) {
            for (int i = oldSize - 1; i >= size; i--) {
                listener.pop(owner, tokens.remove(i));
                entries.remove(i);
            }
            return;
        }
        listener.reset(owner);
        replace(current);
    }

    void forget() {
        owner = null;
        stack = null;
        entries.clear();
        tokens.clear();
    }

    void invalidate(Object currentOwner) {
        if (owner == currentOwner && owner != null) listener.reset(owner);
        forget();
    }

    private void replace(List<?> current) {
        entries.clear();
        entries.addAll(current);
        tokens.clear();
        for (int i = 0; i < current.size(); i++) tokens.add(0L);
    }
}
