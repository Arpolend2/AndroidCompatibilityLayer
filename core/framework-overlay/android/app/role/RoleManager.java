// Megler: Android 10's roles, of which Megler has the browser's alone -- the default browser of megler.Defaults, which
// Megler's Settings, Android's own Settings and Android's "Default apps" screen (megler.SystemScreens) set too, and which
// web links open in (megler.Resolver). Every other role is not available here, as on an Android that has not got it:
// isRoleAvailable false, no holders. createRequestRoleIntent is Android's intent, which megler.SystemScreens answers as
// Android's permission controller does: Microsoft Edge (com.microsoft.emmx) asks to be the browser as it starts, and the
// generated stub's null intent ended it there (Intent.getExtras on null, Lumia 950 XL, 0.1.0.816).
// The rest are Android's signatures with an answer of none, as the stub generated from the platform's framework.jar had.
package android.app.role;

import android.content.Context;
import android.content.Intent;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.Executor;
import java.util.function.Consumer;

@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public final class RoleManager {
    private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
    private final Context mContext;
    public static final java.lang.String ACTION_REQUEST_ROLE = "android.app.role.action.REQUEST_ROLE";
    public static final int MANAGE_HOLDERS_FLAG_DONT_KILL_APP = 1;
    public static final java.lang.String PERMISSION_MANAGE_ROLES_FROM_CONTROLLER = "com.android.permissioncontroller.permission.MANAGE_ROLES_FROM_CONTROLLER";
    public static final java.lang.String ROLE_ASSISTANT = "android.app.role.ASSISTANT";
    public static final java.lang.String ROLE_BROWSER = "android.app.role.BROWSER";
    public static final java.lang.String ROLE_CALL_REDIRECTION = "android.app.role.CALL_REDIRECTION";
    public static final java.lang.String ROLE_CALL_SCREENING = "android.app.role.CALL_SCREENING";
    public static final java.lang.String ROLE_CONTENT_RESTRICTION = "android.app.role.CONTENT_RESTRICTION";
    public static final java.lang.String ROLE_DEVICE_POLICY_MANAGEMENT = "android.app.role.DEVICE_POLICY_MANAGEMENT";
    public static final java.lang.String ROLE_DIALER = "android.app.role.DIALER";
    public static final java.lang.String ROLE_EMERGENCY = "android.app.role.EMERGENCY";
    public static final java.lang.String ROLE_FINANCED_DEVICE_KIOSK = "android.app.role.FINANCED_DEVICE_KIOSK";
    public static final java.lang.String ROLE_HOME = "android.app.role.HOME";
    public static final long ROLE_MANAGER_USER_HANDLE_AWARE = 303742236L;
    public static final java.lang.String ROLE_NOTES = "android.app.role.NOTES";
    public static final java.lang.String ROLE_RESERVED_FOR_TESTING_PROFILE_GROUP_EXCLUSIVITY = "android.app.role.RESERVED_FOR_TESTING_PROFILE_GROUP_EXCLUSIVITY";
    public static final java.lang.String ROLE_SMS = "android.app.role.SMS";
    public static final java.lang.String ROLE_SUPERVISION = "android.app.role.SUPERVISION";
    public static final java.lang.String ROLE_SYSTEM_ACTIVITY_RECOGNIZER = "android.app.role.SYSTEM_ACTIVITY_RECOGNIZER";
    public static final java.lang.String ROLE_SYSTEM_CALL_STREAMING = "android.app.role.SYSTEM_CALL_STREAMING";
    public static final java.lang.String ROLE_SYSTEM_DEPENDENCY_INSTALLER = "android.app.role.SYSTEM_DEPENDENCY_INSTALLER";
    public static final java.lang.String ROLE_SYSTEM_FINANCED_DEVICE_CONTROLLER = "android.app.role.SYSTEM_FINANCED_DEVICE_CONTROLLER";
    public static final java.lang.String ROLE_SYSTEM_SUPERVISION = "android.app.role.SYSTEM_SUPERVISION";
    public static final java.lang.String ROLE_SYSTEM_WELLBEING = "android.app.role.SYSTEM_WELLBEING";
    public static final java.lang.String ROLE_WALLET = "android.app.role.WALLET";
    /** The package Android's role requests go to (its permission controller's), as Android's createRequestRoleIntent sets. */
    public static final String MEGLER_CONTROLLER = "com.android.permissioncontroller";

    public RoleManager(Context context, IRoleManager service) { mContext = context; }

    /** The default browser's package, or null where it is Windows' own (no app holds the role then). */
    private static String browser() {
        String p = megler.Resolver.defaultBrowserPackage();
        return p == null || megler.Resolver.WINDOWS_PACKAGE.equals(p) ? null : p;
    }

    private String own() {
        return mContext != null ? mContext.getPackageName() : null;
    }

    private static List holders(String role) {
        List out = new ArrayList();
        String p = ROLE_BROWSER.equals(role) ? browser() : null;
        if (p != null) out.add(p);
        return out;
    }

    private static void answer(Executor e, Consumer c, Object value) {
        if (c == null) return;
        if (e == null) c.accept(value);
        else e.execute(() -> c.accept(value));
    }

    /** Whether the role is one Megler has: the browser's alone. */
    public boolean isRoleAvailable(java.lang.String role) { return ROLE_BROWSER.equals(role); }
    /** Whether the calling app holds the role: it is the default browser. */
    public boolean isRoleHeld(java.lang.String role) {
        String p = ROLE_BROWSER.equals(role) ? browser() : null;
        return p != null && p.equals(own());
    }
    /** Android's intent that asks the user for the role, which megler.SystemScreens answers (RESULT_OK where the app has it). */
    public android.content.Intent createRequestRoleIntent(java.lang.String role) {
        if (role == null || role.isEmpty()) throw new IllegalArgumentException("roleName cannot be null or empty");
        return new Intent(ACTION_REQUEST_ROLE).setPackage(MEGLER_CONTROLLER).putExtra(Intent.EXTRA_ROLE_NAME, role);
    }
    public java.util.List getRoleHolders(java.lang.String role) { return holders(role); }
    public java.util.List getRoleHoldersAsUser(java.lang.String role, android.os.UserHandle user) { return holders(role); }
    public java.lang.String getBrowserRoleHolder(int user) { return browser(); }
    public boolean setBrowserRoleHolder(java.lang.String pkg, int user) { return megler.Resolver.setDefaultBrowserPackage(pkg); }
    public java.lang.String getDefaultApplication(java.lang.String role) { return ROLE_BROWSER.equals(role) ? browser() : null; }
    public void setDefaultApplication(java.lang.String role, java.lang.String pkg, int flags, Executor e, Consumer callback) {
        answer(e, callback, Boolean.valueOf(ROLE_BROWSER.equals(role) && megler.Resolver.setDefaultBrowserPackage(pkg)));
    }
    public void addRoleHolderAsUser(java.lang.String role, java.lang.String pkg, int flags, android.os.UserHandle user, Executor e, Consumer callback) {
        answer(e, callback, Boolean.valueOf(ROLE_BROWSER.equals(role) && megler.Resolver.setDefaultBrowserPackage(pkg)));
    }
    public void removeRoleHolderAsUser(java.lang.String role, java.lang.String pkg, int flags, android.os.UserHandle user, Executor e, Consumer callback) {
        boolean ok = ROLE_BROWSER.equals(role) && pkg != null && pkg.equals(browser()) && megler.Resolver.setDefaultBrowserPackage(null);
        answer(e, callback, Boolean.valueOf(ok));
    }
    public void clearRoleHoldersAsUser(java.lang.String role, int flags, android.os.UserHandle user, Executor e, Consumer callback) {
        answer(e, callback, Boolean.valueOf(ROLE_BROWSER.equals(role) && megler.Resolver.setDefaultBrowserPackage(null)));
    }
    public void isRoleVisible(java.lang.String role, Executor e, Consumer callback) { answer(e, callback, Boolean.valueOf(isRoleAvailable(role))); }
    public void isApplicationVisibleForRole(java.lang.String role, java.lang.String pkg, Executor e, Consumer callback) {
        answer(e, callback, Boolean.valueOf(isRoleAvailable(role)));
    }

    public void addOnRoleHoldersChangedListenerAsUser(java.util.concurrent.Executor p0, android.app.role.OnRoleHoldersChangedListener p1, android.os.UserHandle p2) {}
    public boolean addRoleHolderFromController(java.lang.String p0, java.lang.String p1) { return false; }
    public android.os.UserHandle getActiveUserForRole(java.lang.String p0) { return null; }
    public java.util.List getDefaultHoldersForTest(java.lang.String p0) { return new java.util.ArrayList(); }
    public java.lang.String getEmergencyRoleHolder(int p0) { return null; }
    public java.util.List getHeldRolesFromController(java.lang.String p0) { return new java.util.ArrayList(); }
    public java.lang.String getSmsRoleHolder(int p0) { return null; }
    public boolean isBypassingRoleQualification() { return (meglerProps.get("BypassingRoleQualification") instanceof Boolean ? (Boolean) meglerProps.get("BypassingRoleQualification") : false); }
    public boolean isRoleFallbackEnabled(java.lang.String p0) { return false; }
    public boolean isRoleVisibleForTest(java.lang.String p0) { return false; }
    public void removeOnRoleHoldersChangedListenerAsUser(android.app.role.OnRoleHoldersChangedListener p0, android.os.UserHandle p1) {}
    public boolean removeRoleHolderFromController(java.lang.String p0, java.lang.String p1) { return false; }
    public void setActiveUserForRole(java.lang.String p0, android.os.UserHandle p1, int p2) {}
    public void setBypassingRoleQualification(boolean p0) { meglerProps.put("BypassingRoleQualification", Boolean.valueOf(p0)); }
    public void setDefaultHoldersForTest(java.lang.String p0, java.util.List p1) {}
    public void setRoleFallbackEnabled(java.lang.String p0, boolean p1) {}
    public void setRoleNamesFromController(java.util.List p0) { meglerProps.put("RoleNamesFromController", p0); }
    public void setRoleVisibleForTest(java.lang.String p0, boolean p1) {}
}
