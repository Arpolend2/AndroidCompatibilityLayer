// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's hidden
// observer of a package's deletion (the second) interface, as a type alone, with no method: the platform's IPackageManager (android.content.pm.IPackageManager)
// names it in its signatures, and every type a signature names is there to be looked up (java.lang.reflect.Proxy, which
// megler.PlatformInterfaces makes of that interface, reads all its methods' types). An app of the platform's own has Android
// 9's interface of this name in its place (core/src/dvm/mg_dvm_class.c, mg_dvm_fill_empty_interfaces).
package android.content.pm;

public interface IPackageDeleteObserver2 extends android.os.IInterface {
}
