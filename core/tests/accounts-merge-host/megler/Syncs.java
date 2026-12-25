package megler;

public class Syncs {
    public static boolean reenter;
    public static void added(android.accounts.Account account) {
        if (reenter) Accounts.setUserData(account, "reentered", "yes");
    }
}
