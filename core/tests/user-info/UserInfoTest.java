import android.content.pm.UserInfo;
import android.os.Parcel;
import android.os.UserHandle;
import android.os.UserManager;

public final class UserInfoTest {
    private static void check(boolean ok, String detail) {
        if (!ok) throw new AssertionError(detail);
    }

    public static void main(String[] args) {
        UserManager users = new UserManager();
        UserInfo owner = users.getPrimaryUser();
        check(owner.id == 0 && owner.isAdmin() && owner.isPrimary() && owner.isEnabled() && owner.isInitialized()
            && !owner.isGuest() && owner.getUserHandle().getIdentifier() == 0, "one initialized owner");
        check(users.isAdminUser() && users.isPrimaryUser() && users.getUserCount() == 1
            && users.getProfiles(0).size() == 1 && users.getEnabledProfiles(0).get(0).getIdentifier() == 0
            && !users.canAddMoreUsers() && users.createGuest(null, "Guest") == null, "owner-only manager");
        check(users.getUserInfo(42) == null && users.getProfiles(42).isEmpty() && users.getProfileIds(42, true).length == 0
            && users.getEnabledProfiles(42).isEmpty() && users.getEnabledProfileIds(42).length == 0
            && !users.isUserUnlocked(42) && users.getSerialNumberForUser(UserHandle.of(42)) == -1, "no phantom profiles");
        owner.name = "Changed";
        check("Owner".equals(users.getPrimaryUser().name), "owner metadata is a fresh snapshot");

        UserInfo profile = new UserInfo(4, "Work", "/icon", UserInfo.FLAG_MANAGED_PROFILE | UserInfo.FLAG_DISABLED);
        profile.serialNumber = 9;
        profile.profileGroupId = 0;
        profile.lastLoggedInTime = 100;
        Parcel p = Parcel.obtain();
        try {
            profile.writeToParcel(p, 0);
            p.setDataPosition(0);
            UserInfo restored = UserInfo.CREATOR.createFromParcel(p);
            check(restored.id == 4 && "/icon".equals(restored.iconPath) && restored.serialNumber == 9
                && restored.profileGroupId == 0 && restored.lastLoggedInTime == 100
                && restored.isManagedProfile() && !restored.isEnabled() && !restored.supportsSwitchTo(),
                "profile flags and fields survive a parcel round trip");
        } finally {
            p.recycle();
        }
    }
}
