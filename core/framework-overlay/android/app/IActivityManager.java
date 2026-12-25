// Added by the overlay (tools/build-framework.sh): android.app.IActivityManager, the activity manager's hidden binder
// interface, which Android 9's framework has and Megler's had only as a compile-time declaration (core/framework/stubs).
// An app that never calls it may still name it: Class.getDeclaredMethods resolves every method's return and parameter types,
// and Unity's own Java (com.unity3d.player.ReflectionHelper.getMethodID, which IL2CPP's AndroidJavaObject goes through) lists
// the methods of a class one of which returns IActivityManager. With no such class it threw NoClassDefFoundError:
// android/app/IActivityManager at every such look-up -- Temple Run 2 1.99.0 under qemu, in the Java driver, its promotions
// failing on it again and again. Here it is the interface with no method, as the platform's other hidden interfaces are
// in core/framework/gen-src: for an app of the platform's own, Android 9's own interface takes its place
// (mg_dvm_fill_empty_interfaces), and ActivityManager.getService hands out megler.PlatformInterfaces' implementation of
// that; for any other app it is a type and nothing more, getService answering null as before.
package android.app;

public interface IActivityManager extends android.os.IInterface {
}
