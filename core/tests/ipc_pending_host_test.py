"""Exercise Ipc.sendRemote with host-side Binder and Parcel stubs.

Usage: python3 core/tests/ipc_pending_host_test.py <repo-root> <scratch-dir>
"""

import pathlib
import subprocess
import sys

root = pathlib.Path(sys.argv[1])
out = pathlib.Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
source = (root / "core/framework-overlay/megler/Ipc.java").read_text(encoding="utf-8")
method = source[source.index("    public static boolean sendRemote("):
                source.index("    /** A binder this side handed", source.index("    public static boolean sendRemote("))]
prefix = r"""
public class PendingHarness {
    static final int SEND = 1;
    static class RemoteException extends Exception {}
    static class Intent {}
    static class Flat { static byte[] intent(Intent intent) { return new byte[] {1}; } }
    interface IBinder {
        boolean transact(int code, Parcel data, Parcel reply, int flags) throws RemoteException;
    }
    static class Parcel {
        static int recycled;
        int size, value;
        static Parcel obtain() { return new Parcel(); }
        void writeInt(int n) { value = n; size += 4; }
        void writeByteArray(byte[] bytes) {}
        int dataAvail() { return size; }
        int readInt() { return value; }
        void recycle() { recycled++; }
    }
"""
suffix = r"""
    static void check(boolean value) {
        if (!value) throw new AssertionError();
    }
    public static void main(String[] args) {
        check(sendRemote((code, data, reply, flags) -> {
            check(code == SEND && data.value == 7);
            reply.writeInt(0);
            return true;
        }, 7, new Intent()));
        check(!sendRemote((code, data, reply, flags) -> false, 0, null));
        check(!sendRemote((code, data, reply, flags) -> true, 0, null));
        check(!sendRemote((code, data, reply, flags) -> {
            reply.writeInt(1);
            return true;
        }, 0, null));
        check(!sendRemote((code, data, reply, flags) -> {
            throw new RemoteException();
        }, 0, null));
        check(Parcel.recycled == 10);
        System.out.println("PendingHarness: PASS");
    }
}
"""
java = out / "PendingHarness.java"
java.write_text(prefix + method + suffix, encoding="utf-8")
subprocess.run(["javac", "-d", str(out), str(java)], check=True)
subprocess.run(["java", "-cp", str(out), "PendingHarness"], check=True)
