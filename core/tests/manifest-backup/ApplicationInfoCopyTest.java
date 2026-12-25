import android.content.pm.ApplicationInfo;

public final class ApplicationInfoCopyTest {
    public static void main(String[] args) {
        ApplicationInfo source = new ApplicationInfo();
        source.installLocation = 1;
        source.privateFlags = ApplicationInfo.PRIVATE_FLAG_ISOLATED_SPLIT_LOADING;
        ApplicationInfo copy = new ApplicationInfo(source);
        if (copy.installLocation != source.installLocation || copy.privateFlags != source.privateFlags)
            throw new AssertionError("ApplicationInfo copy lost install location or private flags");
        System.out.println("ApplicationInfo copy preserves install location and private flags");
    }
}
