"""Exercise Services.unbind dispatch with host-side stubs."""

import pathlib
import subprocess
import sys

root = pathlib.Path(sys.argv[1])
out = pathlib.Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
source = (root / "core/framework-overlay/megler/Services.java").read_text(encoding="utf-8")
method = source[source.index("    public static void unbind(ServiceConnection conn)"):
                source.index("    /* A binding of an isolated service")]
method = method.replace("android.util.Log", "Log")
code = r"""
import java.util.*;
public class ServicesUnbindHarness {
    static class ServiceConnection {}
    static class ComponentName { ComponentName(String pkg, String name) {} }
    static class Intent { Intent setComponent(ComponentName c) { return this; } }
    static class Service {
        int unbound;
        void onUnbind(Intent i) { unbound++; }
    }
    static class Log { static void e(String tag, String message, Throwable t) { throw new AssertionError(t); } }
    static class Native { static String packageName() { return "test"; } }
    static class AppRunner { static void backgroundWorkChanged() {} }
    static class SharedMicrogClientRouter {
        boolean bound;
        boolean hasBinding(ServiceConnection c) { return bound; }
        void unbind(ServiceConnection c) { bound = false; }
    }
    static SharedMicrogClientRouter sSharedMicrogRouter;
    static final HashMap<String, Service> sRunning = new HashMap<>();
    static class Bound {
        String name;
        Intent with;
        boolean called;
        Bound(String name) { this.name = name; }
    }
    static final HashMap<ServiceConnection, HashMap<String, Bound>> sBound = new HashMap<>();
    static boolean bound(String name) {
        for (HashMap<String, Bound> bindings : sBound.values()) if (bindings.containsKey(name)) return true;
        return false;
    }
    static boolean isolated;
    static boolean unbindIsolated(ServiceConnection c) { boolean was = isolated; isolated = false; return was; }
    static class Bindings {
        boolean bound;
        boolean unbind(ServiceConnection c) { boolean was = bound; bound = false; return was; }
    }
    static final Bindings speech = new Bindings(), ipc = new Bindings(), microg = new Bindings(),
        licensing = new Bindings(), tabs = new Bindings(), hosted = new Bindings();
    static class Speech { static boolean unbind(ServiceConnection c) { return speech.unbind(c); } }
    static class Ipc { static boolean unbind(ServiceConnection c) { return ipc.unbind(c); } }
    static class MicroG {
        static boolean unbind(ServiceConnection c) { return microg.unbind(c); }
        static void onMain(Runnable r) { r.run(); }
    }
    static class PlayLicensing { static boolean unbind(ServiceConnection c) { return licensing.unbind(c); } }
    static class CustomTabs { static boolean unbind(ServiceConnection c) { return tabs.unbind(c); } }
    static class HostedApps { static boolean unbind(ServiceConnection c) { return hosted.unbind(c); } }
    static void destroyIfUnused(String name) { sRunning.remove(name); }
""" + method + r"""
    static void check(boolean value, String message) { if (!value) throw new AssertionError(message); }
    public static void main(String[] args) {
        ServiceConnection c = new ServiceConnection();
        Service service = new Service();
        sSharedMicrogRouter = new SharedMicrogClientRouter();
        sSharedMicrogRouter.bound = isolated = speech.bound = ipc.bound = microg.bound =
            licensing.bound = tabs.bound = hosted.bound = true;
        sRunning.put("normal", service);
        Bound binding = new Bound("normal");
        binding.called = true;
        binding.with = new Intent();
        HashMap<String, Bound> bindings = new HashMap<>();
        bindings.put(binding.name, binding);
        sBound.put(c, bindings);
        unbind(c);
        check(!sSharedMicrogRouter.bound && !isolated && !speech.bound && !ipc.bound &&
              !microg.bound && !licensing.bound && !tabs.bound && !hosted.bound,
              "all categories must be unbound");
        check(service.unbound == 1 && sRunning.isEmpty() && sBound.isEmpty(),
              "ordinary binding must also be released");
        unbind(c);
        check(service.unbound == 1, "repeated unbind must not unbind twice");
        System.out.println("mixed service unbind: passed");
    }
}
"""
(out / "ServicesUnbindHarness.java").write_text(code, encoding="utf-8")
subprocess.run(["javac", "-d", str(out), str(out / "ServicesUnbindHarness.java")], check=True)
subprocess.run(["java", "-cp", str(out), "ServicesUnbindHarness"], check=True)
