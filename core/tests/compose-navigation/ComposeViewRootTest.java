package android.app;

import androidx.navigation3.runtime.NavBackStack;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.Arrays;
import megler.AppRunner;
import megler.ComposeHookTestBridge;
import megler.Native;
import megler.ViewRoot;
import sun.misc.Unsafe;

public final class ComposeViewRootTest {
    public static void main(String[] args) throws Exception {
        Field unsafeField = Unsafe.class.getDeclaredField("theUnsafe");
        unsafeField.setAccessible(true);
        Unsafe unsafe = (Unsafe) unsafeField.get(null);
        Activity activity = (Activity) unsafe.allocateInstance(Activity.class);
        AppRunner.current = activity;
        Method frame = ViewRoot.class.getDeclaredMethod("activityFrame", boolean.class);
        frame.setAccessible(true);
        Field presented = ViewRoot.class.getDeclaredField("sPresentedAny");
        presented.setAccessible(true);

        ComposeHookTestBridge.install();
        NavBackStack.Backing backing = new NavBackStack.Backing();
        Object home = new Object();
        backing.add(home);
        NavBackStack stack = new NavBackStack(backing);
        ComposeHookTestBridge.created(stack, backing);
        frame.invoke(null, true);
        presented.setBoolean(null, true);
        Native.events.clear();

        stack.add(new Object());
        frame.invoke(null, true);
        require("capture");
        Native.events.clear();
        stack.remove(1);
        frame.invoke(null, true);
        require("pop:1");
        Native.events.clear();
        stack.add(new Object());
        stack.add(new Object());
        frame.invoke(null, true);
        require("invalidate");
        System.out.println("Compose ViewRoot frame integration passed");
    }

    private static void require(String... expected) {
        Native.events.removeIf("wait"::equals);
        if (!Native.events.equals(Arrays.asList(expected)))
            throw new AssertionError("Expected " + Arrays.toString(expected) + ": " + Native.events);
    }
}
