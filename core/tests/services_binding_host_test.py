"""Exercise app-owned Services bindings with a controllable host-side main queue."""

import pathlib
import subprocess
import sys

root = pathlib.Path(sys.argv[1])
out = pathlib.Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
source = (root / "core/framework-overlay/megler/Services.java").read_text(encoding="utf-8")
fields = source[source.index("    private static final HashMap<String, Service> sRunning"):
                source.index("    /* The id of the latest start")]
helpers = source[source.index("    /* A binding that never connected"):
                 source.index("    /** Service.stopSelfResult")]
methods = source[source.index("    public static boolean bind(Context"):
                 source.index("    /* A binding of an isolated service")]
ended = source[source.index("    static void ended(Processes.Scope p)"):
               source.index("    public static void setSharedMicrogClientRouter")]
code = fields + helpers + methods + ended
for old, new in (("android.content.pm.ServiceInfo", "ServiceInfo"),
                 ("android.webkit.WebViewFactory", "WebViewFactory"),
                 ("android.util.Log", "Log")):
    code = code.replace(old, new)
prefix = r"""
import java.util.*;
public class ServicesBindingHarness {
    static class Context {}
    static class ComponentName {
        final String name;
        ComponentName(String pkg, String name) { this.name = name; }
        String getClassName() { return name; }
    }
    static class Intent {
        final String target;
        Intent() { target = ""; }
        Intent(String target) { this.target = target; }
        ComponentName getComponent() { return new ComponentName("test", target); }
        String getAction() { return target; }
        Intent setComponent(ComponentName c) { return this; }
    }
    static class IBinder {}
    static class Service {
        int binds, unbinds, destroys;
        IBinder onBind(Intent i) {
            binds++;
            if (onBindHook != null) onBindHook.run();
            if (failBind) throw new IllegalStateException("test");
            return new IBinder();
        }
        void onUnbind(Intent i) { unbinds++; }
        void meglerDestroy() {
            if (Thread.holdsLock(sRunning)) throw new AssertionError("destroy under service lock");
            destroys++;
        }
    }
    static class ServiceConnection {
        int connected, disconnected;
        void onServiceConnected(ComponentName cn, IBinder b) { connected++; }
        void onNullBinding(ComponentName cn) { connected++; }
        void onServiceDisconnected(ComponentName cn) { disconnected++; }
    }
    static class Manifest {
        static class Component {
            final String name;
            Component(String name) { this.name = name; }
        }
    }
    static class ServiceInfo {}
    static class WebViewFactory { static ServiceInfo meglerRendererService(ComponentName cn) { return null; } }
    static class SharedMicrogClientRouter {
        boolean bind(Intent i, ServiceConnection c) { return false; }
        boolean hasBinding(ServiceConnection c) { return false; }
        void unbind(ServiceConnection c) {}
    }
    static SharedMicrogClientRouter sharedRouter(Intent i) { return null; }
    static boolean bindIsolated(Intent i, ServiceInfo w, Manifest.Component c, String n,
                                java.util.concurrent.Executor e, ServiceConnection sc) { return false; }
    static boolean unbindIsolated(ServiceConnection c) { return false; }
    static class Native { static String packageName() { return "test"; } }
    static class GooglePackages { static final String VENDING = "vending"; }
    static class Looper { static Looper getMainLooper() { return new Looper(); } }
    static final ArrayDeque<Runnable> queue = new ArrayDeque<>();
    static class Handler {
        Handler(Looper l) {}
        boolean post(Runnable r) { if (rejectPost) return false; queue.add(r); return true; }
    }
    static class AppRunner { static void backgroundWorkChanged() {} }
    static class Log {
        static void w(String tag, String msg) { errors++; }
        static void e(String tag, String msg, Throwable t) { errors++; }
    }
    static class Processes {
        static int isOfCalls;
        static class Scope { ClassLoader classLoader() { return Scope.class.getClassLoader(); } }
        static boolean isOf(ClassLoader service, ClassLoader process) { return isOfCalls++ == 0; }
        static class InScope implements AutoCloseable {
            InScope(ClassLoader l) {}
            public void close() {}
        }
        static class Exited extends RuntimeException {}
        static class Ended extends RuntimeException {}
        static Intent forLoader(Intent i, ClassLoader l) { return i; }
    }
    static class Speech {
        static boolean bind(Context x, Intent i, ServiceConnection c) { return false; }
        static boolean unbind(ServiceConnection c) { return false; }
    }
    static class Ipc {
        static boolean routes(Intent i) { return false; }
        static boolean bind(Context x, Intent i, ServiceConnection c) { return false; }
        static boolean unbind(ServiceConnection c) { return false; }
    }
    static class MicroG {
        static boolean bind(Context x, Intent i, ServiceConnection c) { return false; }
        static boolean unbind(ServiceConnection c) { return false; }
        static void onMain(Runnable r) { queue.add(r); }
    }
    static class PlayLicensing {
        static Boolean bind(Context x, Intent i, ServiceConnection c) { return null; }
        static boolean unbind(ServiceConnection c) { return false; }
    }
    static class PlayStore { static IBinder bind(Intent i) { return null; } }
    static class CustomTabs {
        static boolean bind(Context x, Intent i, ServiceConnection c) { return false; }
        static boolean unbind(ServiceConnection c) { return false; }
    }
    static class HostedApps {
        static boolean bind(Context x, Intent i, ServiceConnection c) { return false; }
        static boolean unbind(ServiceConnection c) { return false; }
    }
    static int errors;
    static boolean failBind, rejectPost;
    static Runnable onBindHook;
    static final Map<String, Service> created = new HashMap<>();
    static Manifest.Component find(Intent i) { return new Manifest.Component(i.target); }
    static Service create(Manifest.Component c) {
        Service s = sRunning.get(c.name);
        if (s == null) { s = new Service(); sRunning.put(c.name, s); created.put(c.name, s); }
        return s;
    }
"""
suffix = r"""
    static void drain() { while (!queue.isEmpty()) queue.remove().run(); }
    static void check(boolean b, String message) { if (!b) throw new AssertionError(message); }
    static void reset() {
        queue.clear(); sRunning.clear(); sBound.clear(); sStarted.clear();
        created.clear(); errors = 0; failBind = false; rejectPost = false; onBindHook = null;
        Processes.isOfCalls = 0;
    }
    static void bind(String name, ServiceConnection conn) {
        check(bind(new Context(), new Intent(name), conn), "bind accepted");
    }
    public static void main(String[] args) {
        reset(); ServiceConnection a = new ServiceConnection();
        bind("one", a); bind("two", a); drain();
        Service one = created.get("one"), two = created.get("two");
        check(a.connected == 2, "both services connected");
        unbind(a); drain();
        check(one.unbinds == 1 && one.destroys == 1 && two.unbinds == 1 && two.destroys == 1,
              "unbind must release every service bound through the connection");

        reset(); a = new ServiceConnection();
        bind("one", a); unbind(a); drain();
        check(created.isEmpty() && a.connected == 0, "unbind must cancel queued bind");

        reset(); a = new ServiceConnection();
        bind("one", a); unbind(a); bind("one", a); drain();
        check(a.connected == 1 && created.get("one").binds == 1, "old queued bind must not consume replacement");
        unbind(a); drain();
        check(created.get("one").destroys == 1, "replacement may be unbound");

        reset(); a = new ServiceConnection();
        bind("one", a); drain(); one = created.get("one");
        failBind = true; bind("two", a); drain(); two = created.get("two");
        check(errors == 1 && two.destroys == 1, "failed bind releases failed service");
        failBind = false; unbind(a); drain();
        check(one.unbinds == 1 && one.destroys == 1, "failed bind must not remove other binding");

        reset(); a = new ServiceConnection(); ServiceConnection b = new ServiceConnection();
        bind("one", a); bind("one", b); drain(); one = created.get("one");
        unbind(a); drain();
        check(one.unbinds == 0 && one.destroys == 0, "another connection keeps its service");
        unbind(b); drain();
        check(one.unbinds == 1 && one.destroys == 1, "last connection releases shared service");

        reset(); a = new ServiceConnection();
        bind("one", a); bind("one", a); drain(); one = created.get("one");
        check(a.connected == 1 && one.binds == 1, "duplicate binding must not replace active binding");
        unbind(a); drain();
        check(one.unbinds == 1 && one.destroys == 1, "duplicate binding needs only one unbind");

        reset(); final ServiceConnection during = new ServiceConnection();
        onBindHook = () -> unbind(during);
        bind("one", during); drain(); one = created.get("one");
        check(during.connected == 0 && one.unbinds == 1 && one.destroys == 1,
              "unbind during onBind must suppress the callback and clean up");

        reset(); a = new ServiceConnection(); sStarted.add("one");
        bind("one", a); drain(); one = created.get("one");
        unbind(a); drain();
        check(one.unbinds == 1 && one.destroys == 0, "a started service survives its last unbind");

        reset(); a = new ServiceConnection(); rejectPost = true;
        boolean rejected = false;
        try { bind("one", a); } catch (java.util.concurrent.RejectedExecutionException e) { rejected = true; }
        check(rejected && sBound.isEmpty() && created.isEmpty(), "rejected post must remove pending binding");

        reset(); a = new ServiceConnection();
        bind("one", a); drain();
        sBound.get(a).put("other", new Bound("other"));
        ended(new Processes.Scope()); drain();
        check(a.disconnected == 1 && sBound.get(a).containsKey("other") && !sBound.get(a).containsKey("one"),
              "process death must remove only its services from a shared connection");

        reset(); a = new ServiceConnection();
        bind("one", a); drain();
        ended(new Processes.Scope());
        bind("one", a); drain();
        check(a.disconnected == 0 && a.connected == 2,
              "old process death must not disconnect a replacement binding");
        System.out.println("ordinary service bindings: passed");
    }
}
"""
(out / "ServicesBindingHarness.java").write_text(prefix + code + suffix, encoding="utf-8")
subprocess.run(["javac", "-d", str(out), str(out / "ServicesBindingHarness.java")], check=True)
subprocess.run(["java", "-cp", str(out), "ServicesBindingHarness"], check=True)
