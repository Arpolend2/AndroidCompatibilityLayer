// Overlay of core/framework/gen-src/android/app/TaskStackBuilder.java (tools/build-framework.sh).
// The original is the generated stub: every add* kept nothing and getIntents answered null, so an app that builds a back
// stack this way handed null on -- DuckDuckGo's app shortcuts (ShortcutInfoCompat.Builder.setIntents(builder.getIntents()))
// threw "Shortcut must have an intent" at every start (report #152), and a notification's getPendingIntent was null.
//
// This is Android's: the intents in order, each parent of an activity taken from the manifest's android:parentActivityName
// (the first of the chain a MAIN intent where it begins the stack), getIntents copies with the first one starting a task of
// its own on top of the home screen (FLAG_ACTIVITY_NEW_TASK | FLAG_ACTIVITY_CLEAR_TASK | FLAG_ACTIVITY_TASK_ON_HOME), and
// startActivities and getPendingIntent made of them.
package android.app;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageManager;
import android.os.Bundle;
import android.os.UserHandle;
import java.util.ArrayList;

public class TaskStackBuilder {
    private final ArrayList<Intent> mIntents = new ArrayList<>();
    private final Context mSourceContext;

    private TaskStackBuilder(Context a) { mSourceContext = a; }

    public static TaskStackBuilder create(Context context) { return new TaskStackBuilder(context); }

    public TaskStackBuilder addNextIntent(Intent nextIntent) {
        mIntents.add(nextIntent);
        return this;
    }

    public TaskStackBuilder addNextIntentWithParentStack(Intent nextIntent) {
        ComponentName target = nextIntent.getComponent();
        if (target == null) target = nextIntent.resolveActivity(mSourceContext.getPackageManager());
        if (target != null) addParentStack(target);
        addNextIntent(nextIntent);
        return this;
    }

    public TaskStackBuilder addParentStack(Activity sourceActivity) {
        final Intent parent = sourceActivity.getParentActivityIntent();
        if (parent != null) {
            // The parent intent itself; the rest of the chain from the manifest, then that intent at its end.
            ComponentName target = parent.getComponent();
            if (target == null) target = parent.resolveActivity(mSourceContext.getPackageManager());
            addParentStack(target);
            addNextIntent(parent);
        }
        return this;
    }

    public TaskStackBuilder addParentStack(Class<?> sourceActivityClass) {
        return addParentStack(new ComponentName(mSourceContext, sourceActivityClass));
    }

    public TaskStackBuilder addParentStack(ComponentName sourceActivityName) {
        final int insertAt = mIntents.size();
        PackageManager pm = mSourceContext.getPackageManager();
        try {
            ActivityInfo info = pm.getActivityInfo(sourceActivityName, 0);
            String parentActivity = info.parentActivityName;
            while (parentActivity != null) {
                final ComponentName target = new ComponentName(info.packageName, parentActivity);
                info = pm.getActivityInfo(target, 0);
                parentActivity = info.parentActivityName;
                final Intent parent = parentActivity == null && insertAt == 0 ? Intent.makeMainActivity(target) : new Intent().setComponent(target);
                mIntents.add(insertAt, parent);
            }
        } catch (PackageManager.NameNotFoundException e) {
            android.util.Log.e("TaskStackBuilder", "Bad ComponentName while traversing activity parent metadata");
            throw new IllegalArgumentException(e);
        }
        return this;
    }

    public int getIntentCount() { return mIntents.size(); }

    public Intent editIntentAt(int index) { return mIntents.get(index); }

    public void startActivities() { startActivities(null); }

    public void startActivities(Bundle options) { startActivities(options, null); }

    public int startActivities(Bundle options, UserHandle userHandle) {
        if (mIntents.isEmpty()) throw new IllegalStateException("No intents added to TaskStackBuilder; cannot startActivities");
        mSourceContext.startActivities(getIntents(), options);
        return 0;
    }

    public PendingIntent getPendingIntent(int requestCode, int flags) { return getPendingIntent(requestCode, flags, null); }

    public PendingIntent getPendingIntent(int requestCode, int flags, Bundle options) {
        if (mIntents.isEmpty()) throw new IllegalStateException("No intents added to TaskStackBuilder; cannot getPendingIntent");
        return PendingIntent.getActivities(mSourceContext, requestCode, getIntents(), flags, options);
    }

    public PendingIntent getPendingIntent(int requestCode, int flags, Bundle options, UserHandle user) {
        if (mIntents.isEmpty()) throw new IllegalStateException("No intents added to TaskStackBuilder; cannot getPendingIntent");
        return PendingIntent.getActivitiesAsUser(mSourceContext, requestCode, getIntents(), flags, options, user);
    }

    /** Copies of the intents, the first one starting the task, as Android's. */
    public Intent[] getIntents() {
        Intent[] intents = new Intent[mIntents.size()];
        if (intents.length == 0) return intents;
        intents[0] = new Intent(mIntents.get(0)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK | Intent.FLAG_ACTIVITY_TASK_ON_HOME);
        for (int i = 1; i < intents.length; i++) intents[i] = new Intent(mIntents.get(i));
        return intents;
    }
}
