"""Exercise isolated-service lifecycle methods with host-side Android stubs.

Usage: python3 core/tests/isolated_services_host_test.py <repo-root> <scratch-dir>
"""

import pathlib
import subprocess
import sys

root = pathlib.Path(sys.argv[1])
out = pathlib.Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
source = (root / "core/framework-overlay/megler/Services.java").read_text(encoding="utf-8")
state = source[source.index("    /* A binding of an isolated service"):source.index("    /**\n     * Context.bindIsolatedService")]
bind = source[source.index("    private static boolean bindIsolated(Intent"):source.index("    /**\n     * Process `p` of the app's ended")]
background = source[source.index("    public static boolean hasBackgroundWork()"):source.index("    private static Manifest.Component find(")]
code = state + bind + background
for old, new in (("android.content.pm.ServiceInfo", "ServiceInfo"),
                 ("android.app.Service", "Service"), ("android.util.Log", "Log")):
    code = code.replace(old, new)
prefix = r"""
import java.util.*;
import java.util.concurrent.Executor;
public class ServicesHarness {
    static final class IBinder {}
    static final class Intent {}
    static final class ComponentName {
        ComponentName(String pkg, String name) {}
    }
    interface ServiceConnection {
        void onServiceConnected(ComponentName name, IBinder binder);
        void onNullBinding(ComponentName name);
        void onServiceDisconnected(ComponentName name);
    }
    static class Service {
        public Service() {}
        void meglerAttach(Object application) {}
        void onCreate() {}
        IBinder onBind(Intent intent) {
            if (onBindHook != null) onBindHook.run();
            return new IBinder();
        }
    }
    public static class TestService extends Service { public TestService() {} }
    public static class OtherService extends Service { public OtherService() {} }
    static class ServiceInfo { String name, packageName; }
    static class Manifest {
        static class Component { String name = TestService.class.getName(); }
    }
    static class Looper { static Looper getMainLooper() { return new Looper(); } }
    static class Handler {
        Handler(Looper looper) {}
        boolean post(Runnable r) {
            if (handlerReject) return false;
            queue.add(r);
            return true;
        }
    }
    static class Native { static String packageName() { return "test"; } }
    static final HashMap<Object, Object> sRunning = new HashMap<>();
    static final HashMap<Object, Object> sStarted = new HashMap<>();
    static final HashMap<Object, Object> sBound = new HashMap<>();
    static int sPendingStarts;
    static class HostedApps { static boolean hasBackgroundWork() { return false; } }
    static class AppRunner {
        static boolean active;
        static void backgroundWorkChanged() { active = hasBackgroundWork(); }
    }
    static class Log {
        static void w(String tag, String message) { errors++; }
        static void e(String tag, String message, Throwable failure) { errors++; }
    }
    static class MicroG { static void onMain(Runnable r) { queue.add(r); } }
    static class Processes {
        static class Scope {
            final HashMap<String, Service> services = new HashMap<>();
            final HashMap<String, IBinder> binders = new HashMap<>();
            boolean dead;
            ClassLoader classLoader() { return ServicesHarness.class.getClassLoader(); }
            Object application() { return null; }
        }
        static class InScope implements AutoCloseable {
            InScope(ClassLoader loader) {}
            public void close() {}
        }
        static class Ended extends RuntimeException {}
        static final HashMap<String, Scope> instances = new HashMap<>();
        static Scope existingInstance(String key) { return instances.get(key); }
        static Scope instance(Manifest.Component c, String name) {
            String key = c.name + ":" + name;
            Scope p = instances.get(key);
            if (p == null || p.dead) { p = new Scope(); instances.put(key, p); }
            return p;
        }
        static Scope webView(ServiceInfo si, String name) { throw new AssertionError(); }
        static void keepDefaultHandler(Scope p, Runnable r) { r.run(); }
        static Intent forLoader(Intent i, ClassLoader loader) { return i; }
        static boolean end(Scope p, String why) {
            if (Thread.holdsLock(sIsolated)) throw new AssertionError("end under binding lock");
            if (p.dead) return false;
            p.dead = true;
            return true;
        }
    }
    static final ArrayDeque<Runnable> queue = new ArrayDeque<>();
    static Runnable onBindHook;
    static int errors;
    static boolean handlerReject;
"""
suffix = r"""
    static class Connection implements ServiceConnection {
        int calls, disconnected;
        public void onServiceConnected(ComponentName name, IBinder binder) { calls++; }
        public void onNullBinding(ComponentName name) { calls++; }
        public void onServiceDisconnected(ComponentName name) { disconnected++; }
    }
    static final Manifest.Component component = new Manifest.Component();
    static final String key = component.name + ":x";
    static final Executor direct = Runnable::run;
    static void bind(Connection c) { bindIsolated(new Intent(), null, component, "x", direct, c); }
    static void drain() { while (!queue.isEmpty()) queue.remove().run(); }
    static void check(boolean value, String message) { if (!value) throw new AssertionError(message); }
    static void reset() {
        queue.clear(); sIsolated.clear(); sPendingIsolated.clear();
        Processes.instances.clear(); onBindHook = null; errors = 0; handlerReject = false;
        AppRunner.active = false;
    }
    public static void main(String[] args) {
        Connection a, b;
        Processes.Scope p;
        reset(); a = new Connection(); b = new Connection();
        bind(a); drain(); p = Processes.existingInstance(key);
        bind(b); check(unbindIsolated(a), "active unbind");
        check(unbindIsolated(b), "pending unbind"); drain();
        check(p.dead && b.calls == 0, "last pending cancelled must end process");

        reset(); a = new Connection();
        final Connection during = a;
        final java.util.concurrent.atomic.AtomicBoolean cancelled = new java.util.concurrent.atomic.AtomicBoolean();
        onBindHook = () -> {
            Thread worker = new Thread(() -> cancelled.set(unbindIsolated(during)));
            worker.start();
            try { worker.join(); } catch (InterruptedException e) { throw new AssertionError(e); }
        };
        bind(a); drain(); p = Processes.existingInstance(key);
        check(cancelled.get() && p.dead && a.calls == 0, "cancel during onBind must end process");

        reset(); a = new Connection();
        bind(a); check(unbindIsolated(a), "cancel before startup"); bind(a); drain();
        p = Processes.existingInstance(key);
        check(!p.dead && a.calls == 1, "stale pending task must not consume new bind");

        reset(); a = new Connection(); b = new Connection();
        bind(a); drain(); p = Processes.existingInstance(key);
        check(unbindIsolated(a), "last active unbind"); bind(b); drain();
        check(!p.dead && b.calls == 1, "new pending binding must keep process");
        check(unbindIsolated(b), "last unbind"); drain();
        check(p.dead, "last binding removal must end process");

        reset(); a = new Connection();
        onBindHook = () -> { throw new RuntimeException("test failure"); };
        bind(a); drain(); p = Processes.existingInstance(key);
        check(p.dead && a.calls == 0 && errors == 1, "failed bind must end process");

        reset(); a = new Connection(); b = new Connection();
        bind(a); drain(); p = Processes.existingInstance(key);
        onBindHook = () -> { throw new RuntimeException("test failure"); };
        p.binders.clear();
        bind(b); drain();
        check(!p.dead && a.calls == 1 && b.calls == 0 && errors == 1,
              "failed bind must not end a process with another binding");
        check(unbindIsolated(a), "remaining unbind"); drain();
        check(p.dead, "last remaining binding must end process");

        reset(); a = new Connection();
        ArrayDeque<Runnable> callbacks = new ArrayDeque<>();
        bindIsolated(new Intent(), null, component, "x", callbacks::add, a);
        drain();
        check(callbacks.size() == 1, "callback scheduled");
        check(unbindIsolated(a), "unbind before callback");
        callbacks.remove().run(); drain();
        check(a.calls == 0, "queued callback after unbind must be dropped");

        reset(); a = new Connection();
        Executor reject = r -> { throw new java.util.concurrent.RejectedExecutionException(); };
        bindIsolated(new Intent(), null, component, "x", reject, a);
        drain(); p = Processes.existingInstance(key);
        check(p.dead && a.calls == 0 && errors == 1 && sIsolated.isEmpty(),
              "executor rejection must release the last binding");

        reset(); a = new Connection(); handlerReject = true;
        bindIsolated(new Intent(), null, component, "x", null, a);
        drain(); p = Processes.existingInstance(key);
        check(p.dead && a.calls == 0 && errors == 1 && sIsolated.isEmpty(),
              "main handler rejection must release the last binding");

        reset(); a = new Connection(); b = new Connection();
        bind(a); drain(); p = Processes.existingInstance(key);
        bindIsolated(new Intent(), null, component, "x", reject, b);
        drain();
        check(!p.dead && a.calls == 1 && b.calls == 0 && errors == 1 && sIsolated.size() == 1,
              "executor rejection must preserve other bindings");
        check(unbindIsolated(a), "remaining unbind after rejection"); drain();
        check(p.dead, "remaining binding removal must end process");

        reset();
        a = new Connection() {
            public void onServiceConnected(ComponentName name, IBinder binder) {
                throw new java.util.concurrent.RejectedExecutionException();
            }
        };
        bind(a); drain(); p = Processes.existingInstance(key);
        check(!p.dead && errors == 1 && sIsolated.size() == 1,
              "callback exception must not be mistaken for executor rejection");
        check(unbindIsolated(a), "unbind after callback exception"); drain();
        check(p.dead, "binding remains removable after callback exception");

        reset(); a = new Connection();
        bind(a);
        check(AppRunner.active && hasBackgroundWork(), "pending bind must keep background work active");
        check(unbindIsolated(a), "cancel pending background work"); drain();
        check(!AppRunner.active && !hasBackgroundWork(), "cancelled pending work must be cleared");

        reset(); a = new Connection();
        onBindHook = () -> { throw new RuntimeException("test failure"); };
        bind(a); drain();
        check(!AppRunner.active && !hasBackgroundWork(), "failed pending bind must clear background work");

        reset(); a = new Connection(); b = new Connection();
        final boolean[] rejectDisconnect = { false };
        Executor rejectLater = r -> {
            if (rejectDisconnect[0]) throw new java.util.concurrent.RejectedExecutionException();
            r.run();
        };
        bindIsolated(new Intent(), null, component, "x", rejectLater, a);
        bind(b); drain(); p = Processes.existingInstance(key);
        rejectDisconnect[0] = true;
        died(p);
        check(errors == 1 && a.disconnected == 0 && b.disconnected == 1,
              "rejected disconnection must not prevent other notifications");

        reset(); a = new Connection();
        ArrayDeque<Runnable> deathCallbacks = new ArrayDeque<>();
        bindIsolated(new Intent(), null, component, "x", deathCallbacks::add, a);
        drain(); deathCallbacks.remove().run(); p = Processes.existingInstance(key);
        died(p);
        check(unbindIsolated(a), "unbind before disconnected callback");
        deathCallbacks.remove().run(); drain();
        check(a.disconnected == 0, "queued disconnection after unbind must be dropped");

        reset(); a = new Connection(); b = new Connection();
        final Connection[] replaceDuringDeath = { null };
        Executor replaceOther = r -> {
            if (replaceDuringDeath[0] != null) {
                Connection target = replaceDuringDeath[0];
                replaceDuringDeath[0] = null;
                Isolated old = sIsolated.get(target).get(key);
                sIsolated.get(target).put(key, new Isolated(new Processes.Scope(), old.cn, direct, key));
            }
            r.run();
        };
        bindIsolated(new Intent(), null, component, "x", replaceOther, a);
        bindIsolated(new Intent(), null, component, "x", replaceOther, b);
        drain(); p = Processes.existingInstance(key);
        Iterator<ServiceConnection> order = sIsolated.keySet().iterator();
        order.next();
        Connection replaced = (Connection) order.next();
        replaceDuringDeath[0] = replaced;
        died(p);
        check(replaced.disconnected == 0, "old process death must not notify a replacement binding");

        reset();
        a = new Connection() {
            public void onServiceDisconnected(ComponentName name) { throw new AssertionError("test failure"); }
        };
        b = new Connection();
        bind(a); bind(b); drain(); p = Processes.existingInstance(key);
        died(p);
        check(errors == 1 && b.disconnected == 1,
              "failed disconnection callback must not prevent other notifications");

        reset(); a = new Connection();
        bind(a);
        bindIsolated(new Intent(), null, component, "y", direct, a);
        drain();
        p = Processes.existingInstance(key);
        Processes.Scope other = Processes.existingInstance(component.name + ":y");
        check(p != null && !p.dead && other != null && !other.dead && a.calls == 2,
              "one connection must support two isolated instances");
        died(p);
        check(a.disconnected == 1 && !other.dead, "death of one instance must not affect the other");
        check(unbindIsolated(a), "unbind multiple instances"); drain();
        check(p.dead && other.dead, "unbind must release every isolated instance");

        reset(); a = new Connection();
        Manifest.Component second = new Manifest.Component();
        second.name = OtherService.class.getName();
        bind(a);
        bindIsolated(new Intent(), null, second, "x", direct, a);
        drain();
        p = Processes.existingInstance(key);
        other = Processes.existingInstance(second.name + ":x");
        check(p != null && !p.dead && other != null && !other.dead && a.calls == 2,
              "one connection must support two isolated services");
        check(unbindIsolated(a), "unbind multiple services"); drain();
        check(p.dead && other.dead, "unbind must release every isolated service");

        reset(); a = new Connection();
        bind(a); drain(); p = Processes.existingInstance(key);
        bindIsolated(new Intent(), null, component, "y", direct, a);
        check(unbindIsolated(a), "unbind active and pending instances"); drain();
        check(p.dead && Processes.existingInstance(component.name + ":y") == null,
              "unbind must release the active instance and cancel the pending one");

        reset(); a = new Connection();
        bind(a); bind(a); drain(); p = Processes.existingInstance(key);
        check(a.calls == 1 && !p.dead, "duplicate pending bind must not replace the first bind");
        bind(a); drain();
        check(a.calls == 1, "duplicate active bind must not connect twice");
        check(unbindIsolated(a), "unbind duplicate bind"); drain();
        check(p.dead, "one unbind must release a duplicate bind");

        reset(); a = new Connection();
        bind(a); drain(); p = Processes.existingInstance(key);
        p.dead = true;
        died(p);
        bind(a); drain(); other = Processes.existingInstance(key);
        check(other != p && !other.dead && a.calls == 2 && a.disconnected == 1,
              "binding a dead isolated process must reconnect");
        check(unbindIsolated(a), "unbind reconnected instance"); drain();
        check(other.dead, "unbinding reconnected instance must end it");

        reset(); a = new Connection();
        bind(a); drain(); p = Processes.existingInstance(key);
        p.dead = true;
        onBindHook = () -> { throw new RuntimeException("test failure"); };
        bind(a); drain(); other = Processes.existingInstance(key);
        check(other != p && other.dead && a.calls == 1 && errors == 1,
              "failed reconnect must not leave the replacement process alive");
        check(unbindIsolated(a), "remove dead binding after failed reconnect"); drain();

        System.out.println("isolated service lifecycle: 23 scenarios passed");
    }
}
"""
path = out / "ServicesHarness.java"
path.write_text(prefix + code + suffix, encoding="utf-8")
subprocess.run(["javac", "-d", str(out), str(path)], check=True)
subprocess.run(["java", "-cp", str(out), "ServicesHarness"], check=True)
