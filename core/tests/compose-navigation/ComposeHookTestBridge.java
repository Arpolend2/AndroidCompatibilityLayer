package megler;

import androidx.navigation3.runtime.NavBackStack;

public final class ComposeHookTestBridge {
    public static void install() { ComposeNavigation.install(ComposeHookTestBridge.class.getClassLoader()); }
    public static void created(NavBackStack stack, NavBackStack.Backing backing) throws Exception {
        Hooks.callbacks.get(NavBackStack.class).invoke(Hooks.contexts.get(NavBackStack.class),
            new Object[]{new Object[]{stack, backing}});
    }
}
