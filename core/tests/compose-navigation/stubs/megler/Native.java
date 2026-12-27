package megler;

final class Native {
    static String currentPackage = "test.app";
    static int backRootState;
    static String packageName() { return currentPackage; }
    static void backNavigationRoot(int state) { backRootState = state; }
}
