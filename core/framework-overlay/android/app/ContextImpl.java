// Megler: Android's hidden android.app.ContextImpl as apps reach it by reflection. The app's contexts here are
// megler.ContextImpl's; this one is made by createAppContext, as Android's handleBindApplication makes the app's first
// Context, and is the app's: Google Play's PairIP (com.pairip.InitContextProvider) calls it with the ActivityThread and
// ActivityThread.mBoundApplication's LoadedApk, before the Application exists, and runs its startup program with what it
// gives. Android's ContextImpl is a Context of its own; this one wraps the app's (megler.ContextImpl.app()).
package android.app;

/** The app's Context as Android's ContextImpl.createAppContext makes it, over Megler's own. */
class ContextImpl extends android.content.ContextWrapper {
    private ContextImpl(android.content.Context base) { super(base); }

    static ContextImpl createAppContext(ActivityThread mainThread, LoadedApk packageInfo) {
        return new ContextImpl(megler.ContextImpl.app());
    }
}
