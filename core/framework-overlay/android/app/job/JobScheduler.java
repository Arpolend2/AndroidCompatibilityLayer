// Overlay of core/framework/src/android/app/job/JobScheduler.java (tools/build-framework.sh).
// It differs in running the app's jobs (Impl), where the original kept them and never ran them, and in keeping them once for
// the app, whichever instance of the scheduler is asked.
//
// Why. Jobs were kept and never run, and a job's info kept its id and extras only: Play Store's download service has its
// downloads done by jobs of its DownloadJobService (needing a network), and asks the pending job's service by its class
// (getPendingJob(...).getService(), which was null). Megler runs a job as Android's job scheduler does once its constraints
// hold, including a matching host network when requested: its service made as the app's others are (megler.Services:
// in its process's scope, megler.Processes), on the main thread, after its minimum latency.
//
// A job's service that is not a JobService but a Service whose onBind returns a JobServiceEngine's binder (AndroidX's
// JobIntentService, on API 26 and later) is run through its engine, as Android's scheduler binds it and runs it through that
// binder (JobServiceEngine, overlaid): it was dropped as "no job service of the app's".
//
// Charging, idle and persistence are not implemented. A running job is not stopped when the network is lost.
// A job that waits for a change of content (JobInfo.Builder.addTriggerContentUri) is held until one is told, as Android's
// ContentObserverController holds it: it observes its URIs (their descendants where the trigger's flag says so) through
// ContentResolver, as any observer of the app's does, so an app with no such job pays nothing; a change told is kept (50 URIs
// at the most, and every authority), the job runs once no further change has come for its update delay (10 s when not set,
// 500 ms at the least) or its maximum delay since the first has passed (2 minutes when not set, 1 s at the least), and its
// parameters say what changed (JobParameters.getTriggeredContentUris, getTriggeredContentAuthorities). A change told while
// the job runs goes to the job scheduled under its id meanwhile, which then runs at once; a job that asks to be run again
// is told its changes again; a job with an override deadline runs at it, changed or not. Before, such a job ran at
// once: Files by Google's WorkManager work that waits for content to change ran, was enqueued again by its worker and ran
// again, every two seconds for as long as the app lived (job ids from 30 to 1246 in an hour).
//
//
// Everything else is the original's, unchanged.
package android.app.job;

import android.content.ContentResolver;
import android.database.ContentObserver;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkRequest;
import android.net.Uri;
import android.os.SystemClock;
import java.util.ArrayList;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Objects;

public abstract class JobScheduler {
    public static final int RESULT_FAILURE = 0, RESULT_SUCCESS = 1;
    public abstract int schedule(JobInfo job); public abstract int enqueue(JobInfo job, JobWorkItem w); public abstract void cancel(int id); public abstract void cancelAll();
    public abstract java.util.List<JobInfo> getAllPendingJobs(); public abstract JobInfo getPendingJob(int id);
    /** A job scheduled: its info, the work enqueued for it, and its run when it runs. */
    static final class Run {
        final JobInfo info;
        final java.util.ArrayDeque<JobWorkItem> work = new java.util.ArrayDeque<>();
        JobService service;
        JobServiceEngine engine;           /* or the engine of a service that has one (JobIntentService) */
        JobParameters params;
        Runnable planned;
        boolean running;
        int failures, stopReason;
        final JobInfo.TriggerContentUri[] triggers;
        List<ContentObserver> observers;
        final LinkedHashSet<Uri> uris = new LinkedHashSet<>();
        final LinkedHashSet<String> authorities = new LinkedHashSet<>();
        long earliest, deadline, firstChange = -1, lastChange;
        boolean retry, waitsForNetwork;
        Run(JobInfo info) {
            this.info = info;
            triggers = info.getTriggerContentUris();
        }
    }

    /**
     * The app's jobs, every instance of the scheduler the same ones (each getSystemService makes one), run as Android's job
     * scheduler runs them: on the main thread, once they are ready, with their network constraint or at their deadline,
     * by onStartJob of the job's service; the job ends when onStartJob answers false, at jobFinished, or when dequeueWork has no
     * more; then again after its backoff if it asked to be rescheduled, after its interval if it repeats, at once if work was
     * enqueued meanwhile. Scheduling a job again, or cancelling it, stops it if it runs (onStopJob). A job with content triggers
     * waits besides for a change of one of its URIs (watch, changed, trigger).
     */
    public static final class Impl extends JobScheduler {
        private static final java.util.HashMap<Integer, Run> sJobs = new java.util.HashMap<>();
        private static final ConnectivityManager sConnectivity = new ConnectivityManager();
        private static ConnectivityManager.NetworkCallback sNetworkWatch;
        private static android.os.Handler sHandler;
        private static synchronized android.os.Handler handler() {
            if (sHandler == null) sHandler = new android.os.Handler(android.os.Looper.getMainLooper());
            return sHandler;
        }
        public int schedule(JobInfo j) { return schedule(j, null); }
        private int schedule(JobInfo j, JobWorkItem work) {
            if (j == null || j.getService() == null) {
                android.util.Log.w("ACL", "ACL background: job failed");
                return RESULT_FAILURE;
            }
            Run old, run = new Run(j);
            long now = SystemClock.uptimeMillis();
            run.earliest = after(now, j.getMinLatencyMillis());
            run.deadline = j.mHasDeadline && (run.triggers != null || (j.requiredNetwork() != null && !j.isPeriodic()))
                ? after(now, j.getMaxExecutionDelayMillis()) : Long.MAX_VALUE;
            synchronized (sJobs) {
                if (work != null) run.work.add(work);
                old = sJobs.put(j.getId(), run);
                if (run.triggers != null && old != null && old.firstChange >= 0) {
                    run.uris.addAll(old.uris);
                    run.authorities.addAll(old.authorities);
                    run.firstChange = old.firstChange;
                    run.lastChange = old.lastChange;
                }
            }
            if (old != null) stop(old, 1 /* STOP_REASON_CANCELLED_BY_APP */);
            if (run.triggers != null && !watch(run)) return RESULT_FAILURE;
            synchronized (sJobs) { plan(run); }
            megler.AppRunner.backgroundWorkChanged();
            return RESULT_SUCCESS;
        }

        public int enqueue(JobInfo j, JobWorkItem w) {
            if (j == null || j.getService() == null) {
                android.util.Log.w("ACL", "ACL background: job failed");
                return RESULT_FAILURE;
            }
            synchronized (sJobs) {
                Run run = sJobs.get(j.getId());
                if (run != null && j.getService().equals(run.info.getService())) {
                    if (w != null) run.work.add(w);
                    return RESULT_SUCCESS;
                }
            }
            return schedule(j, w);
        }
        public void cancel(int id) {
            Run run;
            synchronized (sJobs) { run = sJobs.remove(id); }
            if (run != null) stop(run, 1);
            megler.AppRunner.backgroundWorkChanged();
        }
        public void cancelAll() {
            java.util.ArrayList<Run> all;
            synchronized (sJobs) { all = new java.util.ArrayList<>(sJobs.values()); sJobs.clear(); }
            for (Run run : all) stop(run, 1);
            megler.AppRunner.backgroundWorkChanged();
        }
        public java.util.List<JobInfo> getAllPendingJobs() {
            java.util.ArrayList<JobInfo> l = new java.util.ArrayList<>();
            synchronized (sJobs) { for (Run run : sJobs.values()) l.add(run.info); }
            return l;
        }
        public JobInfo getPendingJob(int id) { synchronized (sJobs) { Run run = sJobs.get(id); return run != null ? run.info : null; } }
        public static boolean hasPendingJobs() { synchronized (sJobs) { return !sJobs.isEmpty(); } }

        private static long after(long now, long delay) {
            return delay > Long.MAX_VALUE - now ? Long.MAX_VALUE : now + Math.max(0, delay);
        }

        private static boolean watch(Run run) {
            ContentResolver resolver = ContentResolver.self();
            List<ContentObserver> observers = new ArrayList<>();
            try {
                for (JobInfo.TriggerContentUri trigger : run.triggers) {
                    Uri root = trigger.getUri();
                    boolean descendants = (trigger.getFlags() & JobInfo.TriggerContentUri.FLAG_NOTIFY_FOR_DESCENDANTS) != 0;
                    ContentObserver observer = new ContentObserver(null) {
                        @Override public void onChange(boolean self, Uri uri) {
                            Uri changed = uri == null ? root : uri;
                            if (matches(root, changed, descendants)) changed(run, changed);
                        }
                    };
                    observers.add(observer);
                    resolver.registerContentObserver(root, descendants, observer);
                }
            } catch (RuntimeException e) {
                android.util.Log.w("ACL", "ACL background: job content observer registration failed", e);
                synchronized (sJobs) { if (current(run)) sJobs.remove(run.info.getId()); }
                unwatch(observers);
                megler.AppRunner.backgroundWorkChanged();
                return false;
            }
            synchronized (sJobs) {
                if (current(run)) {
                    run.observers = observers;
                    return true;
                }
            }
            unwatch(observers);
            return true;
        }

        private static boolean matches(Uri root, Uri uri, boolean descendants) {
            if (root.equals(uri)) return true;
            if (!descendants || !Objects.equals(root.getScheme(), uri.getScheme())
                    || !Objects.equals(root.getAuthority(), uri.getAuthority())) return false;
            List<String> parent = root.getPathSegments(), path = uri.getPathSegments();
            return path.size() >= parent.size() && parent.equals(path.subList(0, parent.size()));
        }

        private static void unwatch(List<ContentObserver> observers) {
            if (observers == null) return;
            ContentResolver resolver = ContentResolver.self();
            for (ContentObserver observer : observers) resolver.unregisterContentObserver(observer);
        }

        private static void changed(Run run, Uri uri) {
            synchronized (sJobs) {
                if (!current(run)) return;
                if (run.uris.size() < 50) run.uris.add(uri);
                if (uri.getAuthority() != null) run.authorities.add(uri.getAuthority());
                long now = SystemClock.uptimeMillis();
                if (run.firstChange < 0) run.firstChange = run.lastChange = now;
                else if (now < batchReadyAt(run)) run.lastChange = now;
                plan(run);
            }
        }

        // All timer state is guarded by sJobs. A dequeued callback can still be stale.
        private static long batchReadyAt(Run run) {
            long update = run.info.getTriggerContentUpdateDelay(), max = run.info.getTriggerContentMaxDelay();
            return Math.min(after(run.lastChange, update < 0 ? 10000 : Math.max(update, 500)),
                            after(run.firstChange, max < 0 ? 120000 : Math.max(max, 1000)));
        }
        private static long contentReadyAt(Run run) {
            if (run.retry) return run.earliest;
            return run.firstChange < 0 ? Long.MAX_VALUE : Math.max(run.earliest, batchReadyAt(run));
        }
        private static long readyAt(Run run) { return run.triggers == null ? run.earliest : contentReadyAt(run); }
        private static void plan(Run run) {
            if (!current(run) || run.running || (run.triggers != null && run.observers == null)) return;
            if (run.planned != null) handler().removeCallbacks(run.planned);
            long when = run.waitsForNetwork ? run.deadline : Math.min(run.deadline, readyAt(run));
            run.planned = null;
            if (when == Long.MAX_VALUE) return;
            Runnable timer = new Runnable() {
                @Override public void run() { start(run, this); }
            };
            run.planned = timer;
            if (!handler().postAtTime(timer, when)) {
                run.planned = null;
                android.util.Log.w("ACL", "ACL background: job timer rejected");
            }
        }
        private static boolean current(Run run) { return sJobs.get(run.info.getId()) == run; }
        private static boolean workManager(Run run) {
            return "androidx.work.impl.background.systemjob.SystemJobService".equals(run.info.getService().getClassName());
        }

        private static Network matchingNetwork(Run run) {
            Network network = sConnectivity.getActiveNetwork();
            return network != null && run.info.requiredNetwork().canBeSatisfiedBy(sConnectivity.getNetworkCapabilities(network))
                ? network : null;
        }

        public static void networkChanged() {
            synchronized (sJobs) {
                for (Run run : sJobs.values()) {
                    if (!run.waitsForNetwork || matchingNetwork(run) == null) continue;
                    run.waitsForNetwork = false;
                    plan(run);
                }
                updateNetworkWatch();
            }
        }

        // Only waiting jobs need the default-network callback. All watch changes are guarded by sJobs.
        private static void updateNetworkWatch() {
            boolean waiting = false;
            for (Run run : sJobs.values()) if (run.waitsForNetwork) { waiting = true; break; }
            if (waiting && sNetworkWatch == null) {
                sNetworkWatch = new ConnectivityManager.NetworkCallback() {
                    @Override public void onCapabilitiesChanged(Network network, android.net.NetworkCapabilities caps) { networkChanged(); }
                };
                sConnectivity.registerDefaultNetworkCallback(sNetworkWatch, handler());
            } else if (!waiting && sNetworkWatch != null) {
                sConnectivity.unregisterNetworkCallback(sNetworkWatch);
                sNetworkWatch = null;
            }
        }

        private static void start(Run run, Runnable timer) {
            JobParameters params;
            synchronized (sJobs) {
                if (!current(run) || run.running || run.planned != timer) return;
                run.planned = null;
                NetworkRequest request = run.info.requiredNetwork();
                Network network = request == null ? null : matchingNetwork(run);
                boolean unmet = request != null && network == null;
                long now = SystemClock.uptimeMillis();
                if (unmet && (run.deadline == Long.MAX_VALUE || now < run.deadline)) {
                    if (!run.waitsForNetwork)
                        android.util.Log.i("ACL", "ACL background: job " + run.info.getId() + " waiting for network");
                    run.waitsForNetwork = true;
                    updateNetworkWatch();
                    plan(run);
                    return;
                }
                if (run.waitsForNetwork) {
                    run.waitsForNetwork = false;
                    updateNetworkWatch();
                }
                run.running = true;
                boolean deadline = run.deadline != Long.MAX_VALUE && now >= run.deadline && (unmet || readyAt(run) > run.deadline);
                params = new JobParameters(run, run.uris.isEmpty() ? null : run.uris.toArray(new Uri[0]),
                    run.authorities.isEmpty() ? null : run.authorities.toArray(new String[0]), deadline, network);
                run.uris.clear();
                run.authorities.clear();
                run.firstChange = -1;
            }
            try {
                android.util.Log.i("Megler", "job " + run.info.getId() + " starting " + run.info.getService().getClassName()
                    + " latency=" + run.info.getMinLatencyMillis() + " deadline=" + run.info.getMaxExecutionDelayMillis()
                    + " network=" + run.info.getNetworkType() + " charging=" + run.info.isRequireCharging()
                    + " idle=" + run.info.isRequireDeviceIdle() + " periodic=" + run.info.isPeriodic());
                android.app.Service s = megler.Services.service(run.info.getService());
                JobServiceEngine engine = null;
                if (s != null && !(s instanceof JobService))
                    engine = JobServiceEngine.of(s.onBind(new android.content.Intent("android.app.job.JobService").setComponent(run.info.getService())));
                if (!(s instanceof JobService) && engine == null) {
                    android.util.Log.w("ACL", "ACL background: job failed");
                    android.util.Log.w("Megler", "job " + run.info.getId() + ": " + run.info.getService().getClassName() + " is no job service of the app's");
                    forget(run);
                    return;
                }
                synchronized (sJobs) {
                    if (!current(run)) return;
                    run.service = engine == null ? (JobService) s : null;
                    run.engine = engine;
                    run.params = params;
                }
                android.util.Log.i("ACL", workManager(run) ? "ACL background: WorkManager job started" : "ACL background: job started");
                if (run.triggers != null)
                    android.util.Log.i("ACL", params.isOverrideDeadlineExpired() ? "ACL background: content job reached deadline" : "ACL background: content job triggered");
                android.util.Log.i("Megler", "job " + run.info.getId() + " (" + run.info.getService().getShortClassName() + ") runs" + (engine != null ? " through its engine" : ""));
                if (!(engine != null ? engine.onStartJob(run.params) : run.service.onStartJob(run.params))) finished(run.params, false);
            } catch (megler.Processes.Ended e) {
                // (its service's process ended as its Application was made, megler.Processes: the service is not made)
                android.util.Log.w("Megler", "job " + run.info.getId() + " not run: " + e.getMessage());
                forget(run);
            } catch (Throwable t) {
                android.util.Log.w("ACL", "ACL background: job failed");
                android.util.Log.e("Megler", "job " + run.info.getId() + " failed", t);
                if (run.params == params) finished(params, false);
                else forget(run);
            }
        }
        private static void forget(Run run) {
            synchronized (sJobs) { if (current(run)) sJobs.remove(run.info.getId()); }
            stop(run, 0);
            megler.AppRunner.backgroundWorkChanged();
        }

        /** The job of these parameters has ended (jobFinished, or no more work): again, or forgotten. */
        static void finished(JobParameters p, boolean reschedule) {
            Run run = p != null ? p.mRun : null;
            if (run == null) return;
            long again = -1;
            List<ContentObserver> observers = null;
            synchronized (sJobs) {
                if (!current(run) || !run.running || run.params != p) return;
                run.running = false;
                run.params = null;
                run.service = null;
                run.engine = null;
                if (reschedule) {
                    run.failures++;
                    long b = Math.max(run.info.getInitialBackoffMillis(), 10000);
                    again = Math.min(JobInfo.MAX_BACKOFF_DELAY_MILLIS,
                                     run.info.getBackoffPolicy() == JobInfo.BACKOFF_POLICY_LINEAR ? b * run.failures : b << Math.min(run.failures - 1, 20));
                } else if (!run.work.isEmpty()) {
                    again = 0;
                } else if (run.info.isPeriodic()) {
                    run.failures = 0;
                    again = run.info.getIntervalMillis();
                } else {
                    sJobs.remove(run.info.getId());
                    observers = run.observers;
                    run.observers = null;
                }
                if (again >= 0) {
                    run.earliest = after(SystemClock.uptimeMillis(), again);
                    run.deadline = Long.MAX_VALUE;
                    run.retry = reschedule;
                    if (reschedule && run.triggers != null) {
                        Uri[] uris = p.getTriggeredContentUris();
                        String[] authorities = p.getTriggeredContentAuthorities();
                        LinkedHashSet<Uri> failed = new LinkedHashSet<>();
                        if (uris != null) for (Uri uri : uris) if (failed.size() < 50) failed.add(uri);
                        for (Uri uri : run.uris) if (failed.size() < 50) failed.add(uri);
                        run.uris.clear();
                        run.uris.addAll(failed);
                        if (authorities != null) java.util.Collections.addAll(run.authorities, authorities);
                    }
                    plan(run);
                }
            }
            unwatch(observers);
            android.util.Log.i("ACL", workManager(run) ? "ACL background: WorkManager job finished" : "ACL background: job finished");
            megler.AppRunner.backgroundWorkChanged();
        }

        static JobWorkItem dequeue(JobParameters p) {
            Run run = p.mRun;
            JobWorkItem w;
            synchronized (sJobs) { w = run.running && run.params == p && current(run) ? run.work.poll() : null; }
            if (w != null) { w.bumpDeliveryCount(); return w; }
            finished(p, false);
            return null;
        }

        private static void stop(Run run, int reason) {
            Runnable planned;
            boolean running;
            List<ContentObserver> observers;
            synchronized (sJobs) {
                planned = run.planned;
                run.planned = null;
                running = run.running;
                run.running = false;
                run.stopReason = reason;
                observers = run.observers;
                run.observers = null;
                if (run.waitsForNetwork) {
                    run.waitsForNetwork = false;
                    updateNetworkWatch();
                }
            }
            if (running) android.util.Log.i("ACL", workManager(run) ? "ACL background: WorkManager job stopped" : "ACL background: job stopped");
            if (planned != null) handler().removeCallbacks(planned);
            unwatch(observers);
            if (running && (run.service != null || run.engine != null) && run.params != null) {
                final Run r = run;
                handler().post(() -> {
                    try { if (r.engine != null) r.engine.onStopJob(r.params); else r.service.onStopJob(r.params); }
                    catch (Throwable t) { android.util.Log.w("Megler", "job " + r.info.getId() + ": onStopJob failed", t); }
                });
            }
        }
    }
    /** One scheduler serves every namespace here. */
    public JobScheduler forNamespace(String namespace) { return this; }
    public String getNamespace() { return null; }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public static final int PENDING_JOB_REASON_APP = 1;
    public static final int PENDING_JOB_REASON_APP_STANDBY = 2;
    public static final int PENDING_JOB_REASON_BACKGROUND_RESTRICTION = 3;
    public static final int PENDING_JOB_REASON_CONSTRAINT_BATTERY_NOT_LOW = 4;
    public static final int PENDING_JOB_REASON_CONSTRAINT_CHARGING = 5;
    public static final int PENDING_JOB_REASON_CONSTRAINT_CONNECTIVITY = 6;
    public static final int PENDING_JOB_REASON_CONSTRAINT_CONTENT_TRIGGER = 7;
    public static final int PENDING_JOB_REASON_CONSTRAINT_DEADLINE = 16;
    public static final int PENDING_JOB_REASON_CONSTRAINT_DEVICE_IDLE = 8;
    public static final int PENDING_JOB_REASON_CONSTRAINT_MINIMUM_LATENCY = 9;
    public static final int PENDING_JOB_REASON_CONSTRAINT_PREFETCH = 10;
    public static final int PENDING_JOB_REASON_CONSTRAINT_STORAGE_NOT_LOW = 11;
    public static final int PENDING_JOB_REASON_DEVICE_STATE = 12;
    public static final int PENDING_JOB_REASON_EXECUTING = -1;
    public static final int PENDING_JOB_REASON_INVALID_JOB_ID = -2;
    public static final int PENDING_JOB_REASON_JOB_SCHEDULER_OPTIMIZATION = 13;
    public static final int PENDING_JOB_REASON_QUOTA = 14;
    public static final int PENDING_JOB_REASON_UNDEFINED = 0;
    public static final int PENDING_JOB_REASON_USER = 15;
    public static final long THROW_ON_INVALID_DATA_TRANSFER_IMPLEMENTATION = 255371817L;
    public static java.lang.String sanitizeNamespace(java.lang.String p0) { return null; }
    public boolean canRunUserInitiatedJobs() { return false; }
    public void cancelInAllNamespaces() {}
    public java.util.List getAllJobSnapshots() { return new java.util.ArrayList(); }
    public int getPendingJobReason(int p0) { return 0; }
    public int[] getPendingJobReasons(int p0) { return null; }
    public java.util.List getPendingJobReasonsHistory(int p0) { return new java.util.ArrayList(); }
    public java.util.Map getPendingJobsInAllNamespaces() { return new java.util.HashMap(); }
    public java.util.List getStartedJobs() { return new java.util.ArrayList(); }
    public boolean hasRunUserInitiatedJobsPermission(java.lang.String p0, int p1) { return false; }
    public void notePendingUserRequestedAppStop(java.lang.String p0, int p1, java.lang.String p2) {}
    public int scheduleAsPackage(android.app.job.JobInfo p0, java.lang.String p1, int p2, java.lang.String p3) { return 0; }
    // ---- end of generated members
}
