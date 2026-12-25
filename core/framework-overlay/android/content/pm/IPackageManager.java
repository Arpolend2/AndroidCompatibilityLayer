// Megler: a class the framework did not have but as a compile-only declaration (core/framework-overlay; tools/build-framework.sh
// adds it). Android's hidden package manager interface, as Android 9's framework declares it -- every method, with its
// signature (the declarations below are made from Android 9's framework.dex, build/android9/boot) -- and the forms with
// long flags that Android 13 and later have, since Megler says it is Android 14 (Build.VERSION.SDK_INT). Its Stub's
// asInterface gives the local interface of the binder the service manager gives for "package" (android.os.ServiceManager):
// megler.PlatformInterfaces' answers, the package manager's own -- the phone's apps, the app's real certificates.
//
// Why. Apps reach the package service this way, past the PackageManager an app could hook, to read their own signature:
// MT Manager's protection library (libmtprotect.so) looks up android.content.pm.IPackageManager$Stub in its JNI_OnLoad and,
// with no such class, registered none of its native methods; the first class whose static initialiser is one of them ended
// the app with UnsatisfiedLinkError (issue #36). An app of the platform's own (Android's Settings) had Android 9's interface
// from Android 9's framework; it has this one now, which declares the same methods with the same signatures.
package android.content.pm;

/** The package manager's hidden binder interface (Android's IPackageManager.aidl). */
public interface IPackageManager extends android.os.IInterface {
    // Android 9's, as its framework.dex declares them.
    boolean activitySupportsIntent(android.content.ComponentName p0, android.content.Intent p1, java.lang.String p2) throws android.os.RemoteException;
    void addCrossProfileIntentFilter(android.content.IntentFilter p0, java.lang.String p1, int p2, int p3, int p4) throws android.os.RemoteException;
    void addOnPermissionsChangeListener(android.content.pm.IOnPermissionsChangeListener p0) throws android.os.RemoteException;
    boolean addPermission(android.content.pm.PermissionInfo p0) throws android.os.RemoteException;
    boolean addPermissionAsync(android.content.pm.PermissionInfo p0) throws android.os.RemoteException;
    void addPersistentPreferredActivity(android.content.IntentFilter p0, android.content.ComponentName p1, int p2) throws android.os.RemoteException;
    void addPreferredActivity(android.content.IntentFilter p0, int p1, android.content.ComponentName[] p2, android.content.ComponentName p3, int p4) throws android.os.RemoteException;
    boolean canForwardTo(android.content.Intent p0, java.lang.String p1, int p2, int p3) throws android.os.RemoteException;
    boolean canRequestPackageInstalls(java.lang.String p0, int p1) throws android.os.RemoteException;
    java.lang.String[] canonicalToCurrentPackageNames(java.lang.String[] p0) throws android.os.RemoteException;
    void checkPackageStartable(java.lang.String p0, int p1) throws android.os.RemoteException;
    int checkPermission(java.lang.String p0, java.lang.String p1, int p2) throws android.os.RemoteException;
    int checkSignatures(java.lang.String p0, java.lang.String p1) throws android.os.RemoteException;
    int checkUidPermission(java.lang.String p0, int p1) throws android.os.RemoteException;
    int checkUidSignatures(int p0, int p1) throws android.os.RemoteException;
    void clearApplicationProfileData(java.lang.String p0) throws android.os.RemoteException;
    void clearApplicationUserData(java.lang.String p0, android.content.pm.IPackageDataObserver p1, int p2) throws android.os.RemoteException;
    void clearCrossProfileIntentFilters(int p0, java.lang.String p1) throws android.os.RemoteException;
    void clearPackagePersistentPreferredActivities(java.lang.String p0, int p1) throws android.os.RemoteException;
    void clearPackagePreferredActivities(java.lang.String p0) throws android.os.RemoteException;
    java.lang.String[] currentToCanonicalPackageNames(java.lang.String[] p0) throws android.os.RemoteException;
    void deleteApplicationCacheFiles(java.lang.String p0, android.content.pm.IPackageDataObserver p1) throws android.os.RemoteException;
    void deleteApplicationCacheFilesAsUser(java.lang.String p0, int p1, android.content.pm.IPackageDataObserver p2) throws android.os.RemoteException;
    void deletePackageAsUser(java.lang.String p0, int p1, android.content.pm.IPackageDeleteObserver p2, int p3, int p4) throws android.os.RemoteException;
    void deletePackageVersioned(android.content.pm.VersionedPackage p0, android.content.pm.IPackageDeleteObserver2 p1, int p2, int p3) throws android.os.RemoteException;
    void deletePreloadsFileCache() throws android.os.RemoteException;
    void dumpProfiles(java.lang.String p0) throws android.os.RemoteException;
    void enterSafeMode() throws android.os.RemoteException;
    void extendVerificationTimeout(int p0, int p1, long p2) throws android.os.RemoteException;
    android.content.pm.ResolveInfo findPersistentPreferredActivity(android.content.Intent p0, int p1) throws android.os.RemoteException;
    void finishPackageInstall(int p0, boolean p1) throws android.os.RemoteException;
    void flushPackageRestrictionsAsUser(int p0) throws android.os.RemoteException;
    void forceDexOpt(java.lang.String p0) throws android.os.RemoteException;
    void freeStorage(java.lang.String p0, long p1, int p2, android.content.IntentSender p3) throws android.os.RemoteException;
    void freeStorageAndNotify(java.lang.String p0, long p1, int p2, android.content.pm.IPackageDataObserver p3) throws android.os.RemoteException;
    android.content.pm.ActivityInfo getActivityInfo(android.content.ComponentName p0, int p1, int p2) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice getAllIntentFilters(java.lang.String p0) throws android.os.RemoteException;
    java.util.List getAllPackages() throws android.os.RemoteException;
    android.content.pm.ParceledListSlice getAllPermissionGroups(int p0) throws android.os.RemoteException;
    java.lang.String[] getAppOpPermissionPackages(java.lang.String p0) throws android.os.RemoteException;
    int getApplicationEnabledSetting(java.lang.String p0, int p1) throws android.os.RemoteException;
    boolean getApplicationHiddenSettingAsUser(java.lang.String p0, int p1) throws android.os.RemoteException;
    android.content.pm.ApplicationInfo getApplicationInfo(java.lang.String p0, int p1, int p2) throws android.os.RemoteException;
    android.content.pm.dex.IArtManager getArtManager() throws android.os.RemoteException;
    boolean getBlockUninstallForUser(java.lang.String p0, int p1) throws android.os.RemoteException;
    android.content.pm.ChangedPackages getChangedPackages(int p0, int p1) throws android.os.RemoteException;
    int getComponentEnabledSetting(android.content.ComponentName p0, int p1) throws android.os.RemoteException;
    byte[] getDefaultAppsBackup(int p0) throws android.os.RemoteException;
    java.lang.String getDefaultBrowserPackageName(int p0) throws android.os.RemoteException;
    int getFlagsForUid(int p0) throws android.os.RemoteException;
    java.lang.CharSequence getHarmfulAppWarning(java.lang.String p0, int p1) throws android.os.RemoteException;
    android.content.ComponentName getHomeActivities(java.util.List p0) throws android.os.RemoteException;
    int getInstallLocation() throws android.os.RemoteException;
    int getInstallReason(java.lang.String p0, int p1) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice getInstalledApplications(int p0, int p1) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice getInstalledPackages(int p0, int p1) throws android.os.RemoteException;
    java.lang.String getInstallerPackageName(java.lang.String p0) throws android.os.RemoteException;
    java.lang.String getInstantAppAndroidId(java.lang.String p0, int p1) throws android.os.RemoteException;
    byte[] getInstantAppCookie(java.lang.String p0, int p1) throws android.os.RemoteException;
    android.graphics.Bitmap getInstantAppIcon(java.lang.String p0, int p1) throws android.os.RemoteException;
    android.content.ComponentName getInstantAppInstallerComponent() throws android.os.RemoteException;
    android.content.ComponentName getInstantAppResolverComponent() throws android.os.RemoteException;
    android.content.ComponentName getInstantAppResolverSettingsComponent() throws android.os.RemoteException;
    android.content.pm.ParceledListSlice getInstantApps(int p0) throws android.os.RemoteException;
    android.content.pm.InstrumentationInfo getInstrumentationInfo(android.content.ComponentName p0, int p1) throws android.os.RemoteException;
    byte[] getIntentFilterVerificationBackup(int p0) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice getIntentFilterVerifications(java.lang.String p0) throws android.os.RemoteException;
    int getIntentVerificationStatus(java.lang.String p0, int p1) throws android.os.RemoteException;
    android.content.pm.KeySet getKeySetByAlias(java.lang.String p0, java.lang.String p1) throws android.os.RemoteException;
    android.content.pm.ResolveInfo getLastChosenActivity(android.content.Intent p0, java.lang.String p1, int p2) throws android.os.RemoteException;
    int getMoveStatus(int p0) throws android.os.RemoteException;
    java.lang.String getNameForUid(int p0) throws android.os.RemoteException;
    java.lang.String[] getNamesForUids(int[] p0) throws android.os.RemoteException;
    int[] getPackageGids(java.lang.String p0, int p1, int p2) throws android.os.RemoteException;
    android.content.pm.PackageInfo getPackageInfo(java.lang.String p0, int p1, int p2) throws android.os.RemoteException;
    android.content.pm.PackageInfo getPackageInfoVersioned(android.content.pm.VersionedPackage p0, int p1, int p2) throws android.os.RemoteException;
    android.content.pm.IPackageInstaller getPackageInstaller() throws android.os.RemoteException;
    void getPackageSizeInfo(java.lang.String p0, int p1, android.content.pm.IPackageStatsObserver p2) throws android.os.RemoteException;
    int getPackageUid(java.lang.String p0, int p1, int p2) throws android.os.RemoteException;
    java.lang.String[] getPackagesForUid(int p0) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice getPackagesHoldingPermissions(java.lang.String[] p0, int p1, int p2) throws android.os.RemoteException;
    java.lang.String getPermissionControllerPackageName() throws android.os.RemoteException;
    int getPermissionFlags(java.lang.String p0, java.lang.String p1, int p2) throws android.os.RemoteException;
    byte[] getPermissionGrantBackup(int p0) throws android.os.RemoteException;
    android.content.pm.PermissionGroupInfo getPermissionGroupInfo(java.lang.String p0, int p1) throws android.os.RemoteException;
    android.content.pm.PermissionInfo getPermissionInfo(java.lang.String p0, java.lang.String p1, int p2) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice getPersistentApplications(int p0) throws android.os.RemoteException;
    int getPreferredActivities(java.util.List p0, java.util.List p1, java.lang.String p2) throws android.os.RemoteException;
    byte[] getPreferredActivityBackup(int p0) throws android.os.RemoteException;
    int getPrivateFlagsForUid(int p0) throws android.os.RemoteException;
    android.content.pm.ProviderInfo getProviderInfo(android.content.ComponentName p0, int p1, int p2) throws android.os.RemoteException;
    android.content.pm.ActivityInfo getReceiverInfo(android.content.ComponentName p0, int p1, int p2) throws android.os.RemoteException;
    android.content.pm.ServiceInfo getServiceInfo(android.content.ComponentName p0, int p1, int p2) throws android.os.RemoteException;
    java.lang.String getServicesSystemSharedLibraryPackageName() throws android.os.RemoteException;
    android.content.pm.ParceledListSlice getSharedLibraries(java.lang.String p0, int p1, int p2) throws android.os.RemoteException;
    java.lang.String getSharedSystemSharedLibraryPackageName() throws android.os.RemoteException;
    android.content.pm.KeySet getSigningKeySet(java.lang.String p0) throws android.os.RemoteException;
    android.os.PersistableBundle getSuspendedPackageAppExtras(java.lang.String p0, int p1) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice getSystemAvailableFeatures() throws android.os.RemoteException;
    java.lang.String[] getSystemSharedLibraryNames() throws android.os.RemoteException;
    java.lang.String getSystemTextClassifierPackageName() throws android.os.RemoteException;
    int getUidForSharedUser(java.lang.String p0) throws android.os.RemoteException;
    android.content.pm.VerifierDeviceIdentity getVerifierDeviceIdentity() throws android.os.RemoteException;
    void grantDefaultPermissionsToActiveLuiApp(java.lang.String p0, int p1) throws android.os.RemoteException;
    void grantDefaultPermissionsToEnabledCarrierApps(java.lang.String[] p0, int p1) throws android.os.RemoteException;
    void grantDefaultPermissionsToEnabledImsServices(java.lang.String[] p0, int p1) throws android.os.RemoteException;
    void grantDefaultPermissionsToEnabledTelephonyDataServices(java.lang.String[] p0, int p1) throws android.os.RemoteException;
    void grantRuntimePermission(java.lang.String p0, java.lang.String p1, int p2) throws android.os.RemoteException;
    boolean hasSigningCertificate(java.lang.String p0, byte[] p1, int p2) throws android.os.RemoteException;
    boolean hasSystemFeature(java.lang.String p0, int p1) throws android.os.RemoteException;
    boolean hasSystemUidErrors() throws android.os.RemoteException;
    boolean hasUidSigningCertificate(int p0, byte[] p1, int p2) throws android.os.RemoteException;
    int installExistingPackageAsUser(java.lang.String p0, int p1, int p2, int p3) throws android.os.RemoteException;
    boolean isFirstBoot() throws android.os.RemoteException;
    boolean isInstantApp(java.lang.String p0, int p1) throws android.os.RemoteException;
    boolean isOnlyCoreApps() throws android.os.RemoteException;
    boolean isPackageAvailable(java.lang.String p0, int p1) throws android.os.RemoteException;
    boolean isPackageDeviceAdminOnAnyUser(java.lang.String p0) throws android.os.RemoteException;
    boolean isPackageSignedByKeySet(java.lang.String p0, android.content.pm.KeySet p1) throws android.os.RemoteException;
    boolean isPackageSignedByKeySetExactly(java.lang.String p0, android.content.pm.KeySet p1) throws android.os.RemoteException;
    boolean isPackageStateProtected(java.lang.String p0, int p1) throws android.os.RemoteException;
    boolean isPackageSuspendedForUser(java.lang.String p0, int p1) throws android.os.RemoteException;
    boolean isPermissionEnforced(java.lang.String p0) throws android.os.RemoteException;
    boolean isPermissionRevokedByPolicy(java.lang.String p0, java.lang.String p1, int p2) throws android.os.RemoteException;
    boolean isProtectedBroadcast(java.lang.String p0) throws android.os.RemoteException;
    boolean isSafeMode() throws android.os.RemoteException;
    boolean isStorageLow() throws android.os.RemoteException;
    boolean isUidPrivileged(int p0) throws android.os.RemoteException;
    boolean isUpgrade() throws android.os.RemoteException;
    void logAppProcessStartIfNeeded(java.lang.String p0, int p1, java.lang.String p2, java.lang.String p3, int p4) throws android.os.RemoteException;
    int movePackage(java.lang.String p0, java.lang.String p1) throws android.os.RemoteException;
    int movePrimaryStorage(java.lang.String p0) throws android.os.RemoteException;
    android.content.pm.PackageCleanItem nextPackageToClean(android.content.pm.PackageCleanItem p0) throws android.os.RemoteException;
    void notifyDexLoad(java.lang.String p0, java.util.List p1, java.util.List p2, java.lang.String p3) throws android.os.RemoteException;
    void notifyPackageUse(java.lang.String p0, int p1) throws android.os.RemoteException;
    boolean performDexOptMode(java.lang.String p0, boolean p1, java.lang.String p2, boolean p3, boolean p4, java.lang.String p5) throws android.os.RemoteException;
    boolean performDexOptSecondary(java.lang.String p0, java.lang.String p1, boolean p2) throws android.os.RemoteException;
    void performFstrimIfNeeded() throws android.os.RemoteException;
    android.content.pm.ParceledListSlice queryContentProviders(java.lang.String p0, int p1, int p2, java.lang.String p3) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice queryInstrumentation(java.lang.String p0, int p1) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice queryIntentActivities(android.content.Intent p0, java.lang.String p1, int p2, int p3) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice queryIntentActivityOptions(android.content.ComponentName p0, android.content.Intent[] p1, java.lang.String[] p2, android.content.Intent p3, java.lang.String p4, int p5, int p6) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice queryIntentContentProviders(android.content.Intent p0, java.lang.String p1, int p2, int p3) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice queryIntentReceivers(android.content.Intent p0, java.lang.String p1, int p2, int p3) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice queryIntentServices(android.content.Intent p0, java.lang.String p1, int p2, int p3) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice queryPermissionsByGroup(java.lang.String p0, int p1) throws android.os.RemoteException;
    void querySyncProviders(java.util.List p0, java.util.List p1) throws android.os.RemoteException;
    void reconcileSecondaryDexFiles(java.lang.String p0) throws android.os.RemoteException;
    void registerDexModule(java.lang.String p0, java.lang.String p1, boolean p2, android.content.pm.IDexModuleRegisterCallback p3) throws android.os.RemoteException;
    void registerMoveCallback(android.content.pm.IPackageMoveObserver p0) throws android.os.RemoteException;
    void removeOnPermissionsChangeListener(android.content.pm.IOnPermissionsChangeListener p0) throws android.os.RemoteException;
    void removePermission(java.lang.String p0) throws android.os.RemoteException;
    void replacePreferredActivity(android.content.IntentFilter p0, int p1, android.content.ComponentName[] p2, android.content.ComponentName p3, int p4) throws android.os.RemoteException;
    void resetApplicationPreferences(int p0) throws android.os.RemoteException;
    void resetRuntimePermissions() throws android.os.RemoteException;
    android.content.pm.ProviderInfo resolveContentProvider(java.lang.String p0, int p1, int p2) throws android.os.RemoteException;
    android.content.pm.ResolveInfo resolveIntent(android.content.Intent p0, java.lang.String p1, int p2, int p3) throws android.os.RemoteException;
    android.content.pm.ResolveInfo resolveService(android.content.Intent p0, java.lang.String p1, int p2, int p3) throws android.os.RemoteException;
    void restoreDefaultApps(byte[] p0, int p1) throws android.os.RemoteException;
    void restoreIntentFilterVerification(byte[] p0, int p1) throws android.os.RemoteException;
    void restorePermissionGrants(byte[] p0, int p1) throws android.os.RemoteException;
    void restorePreferredActivities(byte[] p0, int p1) throws android.os.RemoteException;
    void revokeDefaultPermissionsFromDisabledTelephonyDataServices(java.lang.String[] p0, int p1) throws android.os.RemoteException;
    void revokeDefaultPermissionsFromLuiApps(java.lang.String[] p0, int p1) throws android.os.RemoteException;
    void revokeRuntimePermission(java.lang.String p0, java.lang.String p1, int p2) throws android.os.RemoteException;
    boolean runBackgroundDexoptJob(java.util.List p0) throws android.os.RemoteException;
    void setApplicationCategoryHint(java.lang.String p0, int p1, java.lang.String p2) throws android.os.RemoteException;
    void setApplicationEnabledSetting(java.lang.String p0, int p1, int p2, int p3, java.lang.String p4) throws android.os.RemoteException;
    boolean setApplicationHiddenSettingAsUser(java.lang.String p0, boolean p1, int p2) throws android.os.RemoteException;
    boolean setBlockUninstallForUser(java.lang.String p0, boolean p1, int p2) throws android.os.RemoteException;
    void setComponentEnabledSetting(android.content.ComponentName p0, int p1, int p2, int p3) throws android.os.RemoteException;
    boolean setDefaultBrowserPackageName(java.lang.String p0, int p1) throws android.os.RemoteException;
    void setHarmfulAppWarning(java.lang.String p0, java.lang.CharSequence p1, int p2) throws android.os.RemoteException;
    void setHomeActivity(android.content.ComponentName p0, int p1) throws android.os.RemoteException;
    boolean setInstallLocation(int p0) throws android.os.RemoteException;
    void setInstallerPackageName(java.lang.String p0, java.lang.String p1) throws android.os.RemoteException;
    boolean setInstantAppCookie(java.lang.String p0, byte[] p1, int p2) throws android.os.RemoteException;
    void setLastChosenActivity(android.content.Intent p0, java.lang.String p1, int p2, android.content.IntentFilter p3, int p4, android.content.ComponentName p5) throws android.os.RemoteException;
    void setPackageStoppedState(java.lang.String p0, boolean p1, int p2) throws android.os.RemoteException;
    java.lang.String[] setPackagesSuspendedAsUser(java.lang.String[] p0, boolean p1, android.os.PersistableBundle p2, android.os.PersistableBundle p3, java.lang.String p4, java.lang.String p5, int p6) throws android.os.RemoteException;
    void setPermissionEnforced(java.lang.String p0, boolean p1) throws android.os.RemoteException;
    boolean setRequiredForSystemUser(java.lang.String p0, boolean p1) throws android.os.RemoteException;
    void setSystemAppHiddenUntilInstalled(java.lang.String p0, boolean p1) throws android.os.RemoteException;
    boolean setSystemAppInstallState(java.lang.String p0, boolean p1, int p2) throws android.os.RemoteException;
    void setUpdateAvailable(java.lang.String p0, boolean p1) throws android.os.RemoteException;
    boolean shouldShowRequestPermissionRationale(java.lang.String p0, java.lang.String p1, int p2) throws android.os.RemoteException;
    void systemReady() throws android.os.RemoteException;
    void unregisterMoveCallback(android.content.pm.IPackageMoveObserver p0) throws android.os.RemoteException;
    boolean updateIntentVerificationStatus(java.lang.String p0, int p1, int p2) throws android.os.RemoteException;
    void updatePackagesIfNeeded() throws android.os.RemoteException;
    void updatePermissionFlags(java.lang.String p0, java.lang.String p1, int p2, int p3, int p4) throws android.os.RemoteException;
    void updatePermissionFlagsForAllApps(int p0, int p1, int p2) throws android.os.RemoteException;
    void verifyIntentFilter(int p0, int p1, java.util.List p2) throws android.os.RemoteException;
    void verifyPendingInstall(int p0, int p1) throws android.os.RemoteException;

    // Android 13 and later: the flags are a long.
    android.content.pm.PackageInfo getPackageInfo(java.lang.String p0, long p1, int p2) throws android.os.RemoteException;
    android.content.pm.PackageInfo getPackageInfoVersioned(android.content.pm.VersionedPackage p0, long p1, int p2) throws android.os.RemoteException;
    int getPackageUid(java.lang.String p0, long p1, int p2) throws android.os.RemoteException;
    int[] getPackageGids(java.lang.String p0, long p1, int p2) throws android.os.RemoteException;
    android.content.pm.ApplicationInfo getApplicationInfo(java.lang.String p0, long p1, int p2) throws android.os.RemoteException;
    android.content.pm.ActivityInfo getActivityInfo(android.content.ComponentName p0, long p1, int p2) throws android.os.RemoteException;
    android.content.pm.ActivityInfo getReceiverInfo(android.content.ComponentName p0, long p1, int p2) throws android.os.RemoteException;
    android.content.pm.ServiceInfo getServiceInfo(android.content.ComponentName p0, long p1, int p2) throws android.os.RemoteException;
    android.content.pm.ProviderInfo getProviderInfo(android.content.ComponentName p0, long p1, int p2) throws android.os.RemoteException;
    android.content.pm.ResolveInfo resolveIntent(android.content.Intent p0, java.lang.String p1, long p2, int p3) throws android.os.RemoteException;
    android.content.pm.ResolveInfo resolveService(android.content.Intent p0, java.lang.String p1, long p2, int p3) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice queryIntentActivities(android.content.Intent p0, java.lang.String p1, long p2, int p3) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice queryIntentReceivers(android.content.Intent p0, java.lang.String p1, long p2, int p3) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice queryIntentServices(android.content.Intent p0, java.lang.String p1, long p2, int p3) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice queryIntentContentProviders(android.content.Intent p0, java.lang.String p1, long p2, int p3) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice getInstalledPackages(long p0, int p1) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice getInstalledApplications(long p0, int p1) throws android.os.RemoteException;
    android.content.pm.ProviderInfo resolveContentProvider(java.lang.String p0, long p1, int p2) throws android.os.RemoteException;
    android.content.pm.ParceledListSlice getPackagesHoldingPermissions(java.lang.String[] p0, long p1, int p2) throws android.os.RemoteException;
    // Android 11 and later (14 with the user).
    android.content.pm.InstallSourceInfo getInstallSourceInfo(java.lang.String p0) throws android.os.RemoteException;
    android.content.pm.InstallSourceInfo getInstallSourceInfo(java.lang.String p0, int p1) throws android.os.RemoteException;

    /** The binder side, as AIDL makes it: asInterface gives the local interface of a binder that has one. */
    public static abstract class Stub extends android.os.Binder implements android.content.pm.IPackageManager {
        private static final java.lang.String DESCRIPTOR = "android.content.pm.IPackageManager";

        public Stub() {
            attachInterface(this, DESCRIPTOR);
        }

        /* The service's interface on that binder: its local one (every binder of a service is local here: there is one process);
           null for null, and for a binder with none, which no service of Megler's gives. */
        public static android.content.pm.IPackageManager asInterface(android.os.IBinder obj) {
            if (obj == null) return null;
            android.os.IInterface i = obj.queryLocalInterface(DESCRIPTOR);
            return i instanceof android.content.pm.IPackageManager ? (android.content.pm.IPackageManager) i : null;
        }

        @Override public android.os.IBinder asBinder() {
            return this;
        }
    }
}
