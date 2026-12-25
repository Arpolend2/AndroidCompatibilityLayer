import android.app.job.JobInfo;
import android.app.job.JobParameters;
import android.app.job.JobScheduler;
import android.app.job.JobService;
import android.app.job.JobWorkItem;
import android.content.ComponentName;
import android.content.ContentResolver;
import android.database.ContentObserver;
import android.net.Uri;
import android.net.NetworkCapabilities;
import android.net.NetworkRequest;
import android.os.CancellationSignal;
import android.os.Handler;
import android.os.Looper;
import android.os.OperationCanceledException;
import android.os.Parcel;
import android.os.ParcelFileDescriptor;
import android.os.Parcelable;
import android.os.UserHandle;
import java.io.InputStream;
import java.lang.reflect.Field;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collection;
import java.util.List;

public final class JobContentTest {
    private static final JobScheduler scheduler = new JobScheduler.Impl();
    private static final Uri root = Uri.parse("content://test/files");
    private static final Uri first = Uri.parse("content://test/files/one");
    private static final Uri second = Uri.parse("content://test/files/two");
    private static final List<JobParameters> runs = new ArrayList<>();
    private static final JobService service = new JobService() {
        @Override public boolean onStartJob(JobParameters p) { runs.add(p); return true; }
        @Override public boolean onStopJob(JobParameters p) { return false; }
    };

    private static JobInfo.Builder job(int id) {
        return new JobInfo.Builder(id, new ComponentName("test", "test.Job"))
            .addTriggerContentUri(new JobInfo.TriggerContentUri(root, JobInfo.TriggerContentUri.FLAG_NOTIFY_FOR_DESCENDANTS))
            .setTriggerContentUpdateDelay(500).setTriggerContentMaxDelay(1000);
    }
    private static JobInfo.Builder ordinaryJob(int id) {
        return new JobInfo.Builder(id, new ComponentName("test", "test.Job"));
    }
    private static void change(Uri uri) { ContentResolver.self().notifyChange(uri, null); }
    private static void check(boolean ok, String detail) { if (!ok) throw new AssertionError(detail); }
    private static <T extends Parcelable> T restored(T value, Parcelable.Creator<T> creator) {
        Parcel parcel = Parcel.obtain();
        try {
            value.writeToParcel(parcel, 0);
            parcel.setDataPosition(0);
            return creator.createFromParcel(parcel);
        } finally {
            parcel.recycle();
        }
    }
    private static int observers() throws Exception {
        Field field = ContentResolver.class.getDeclaredField("sObservers");
        field.setAccessible(true);
        return ((List<?>) field.get(null)).size();
    }

    public static void main(String[] args) throws Exception {
        observerDelivery();
        descriptorOpening();
        megler.Services.service = service;
        check(scheduler.schedule(job(1).build()) == JobScheduler.RESULT_SUCCESS, "schedule");
        change(Uri.parse("content://test/files2/other"));
        Handler.advance(5000);
        check(runs.isEmpty(), "no job without a matching notification");
        change(first);
        Handler.advance(400);
        change(second);
        Handler.advance(400);
        change(first);
        Handler.advance(199);
        check(runs.isEmpty(), "debounce until the maximum delay");
        Handler.advance(1);
        check(runs.size() == 1, "batch at max delay");
        JobParameters p = restored(runs.get(0), JobParameters.CREATOR);
        check(Arrays.equals(p.getTriggeredContentUris(), new Uri[] {first, second}), "deduplicated URI payload");
        check(Arrays.equals(p.getTriggeredContentAuthorities(), new String[] {"test"}), "authority payload");
        check(!p.isOverrideDeadlineExpired(), "content run must not be a deadline run");
        service.jobFinished(p, true);
        Handler.advance(29999);
        check(runs.size() == 1, "retry waits for backoff");
        Handler.advance(1);
        check(runs.size() == 2 && Arrays.equals(p.getTriggeredContentUris(), runs.get(1).getTriggeredContentUris()),
            "retry keeps the original payload");
        service.jobFinished(p, false);
        check(scheduler.getPendingJob(1) != null, "stale jobFinished cannot end the current run");
        service.jobFinished(runs.get(1), false);
        check(observers() == 0, "observer removed on completion");

        scheduler.schedule(job(2).setMinimumLatency(5000).setOverrideDeadline(800).build());
        change(first);
        Handler.advance(799);
        check(runs.size() == 2, "deadline has not expired");
        Handler.advance(1);
        check(runs.size() == 3 && runs.get(2).isOverrideDeadlineExpired(), "change must not push deadline behind latency");
        scheduler.cancel(2);
        scheduler.schedule(job(3).setOverrideDeadline(0).build());
        Handler.advance(0);
        check(runs.size() == 4 && runs.get(3).isOverrideDeadlineExpired()
            && runs.get(3).getTriggeredContentUris() == null, "zero deadline runs without a notification");
        scheduler.cancel(3);

        scheduler.schedule(job(4).build());
        scheduler.schedule(job(4).build());
        check(observers() == 1, "replacement removes the old observer");
        change(first);
        scheduler.cancel(4);
        Handler.advance(1000);
        check(runs.size() == 4 && observers() == 0, "cancel removes queued callback and observer");
        megler.Services.onRegister = () -> scheduler.cancel(5);
        scheduler.schedule(job(5).setOverrideDeadline(0).build());
        megler.Services.onRegister = null;
        Handler.advance(0);
        check(runs.size() == 4 && observers() == 0, "cancel during registration does not leak an observer or a start");

        scheduler.schedule(job(6).setMinimumLatency(5000).setTriggerContentMaxDelay(10000).build());
        change(first);
        Handler.advance(4900);
        change(second);
        Handler.advance(100);
        check(runs.size() == 5 && Arrays.equals(runs.get(4).getTriggeredContentUris(), new Uri[] {first, second}),
            "a late notification cannot delay a ready batch past minimum latency");
        scheduler.cancel(6);

        JobInfo ordinary = new JobInfo.Builder(7, new ComponentName("test", "test.Job")).setMinimumLatency(100).build();
        JobWorkItem work = new JobWorkItem(new android.content.Intent("test.work"));
        work.setWorkId(42);
        scheduler.enqueue(ordinary, work);
        Handler.advance(99);
        check(runs.size() == 5, "ordinary job still honors minimum latency");
        Handler.advance(1);
        check(runs.size() == 6, "ordinary job still receives work");
        JobWorkItem received = runs.get(5).dequeueWork();
        check(received != null, "work was dequeued");
        JobWorkItem decoded = restored(received, JobWorkItem.CREATOR);
        check(decoded.getDeliveryCount() > 0 && decoded.getWorkId() == 42 &&
            "test.work".equals(decoded.getIntent().getAction()), "restored work retains its delivery and intent");
        service.jobFinished(runs.get(5), false);
        networkJobs();
    }

    private static void observerDelivery() {
        ContentResolver resolver = ContentResolver.self();
        ArrayList<Uri> batched = new ArrayList<>(), child = new ArrayList<>();
        int[] deliveries = { 0 };
        ContentObserver interested = new ContentObserver(new Handler(Looper.getMainLooper())) {
            @Override public boolean deliverSelfNotifications() { return true; }
            @Override public void onChange(boolean self, Collection<Uri> uris, int flags, UserHandle user) {
                check(self && flags == ContentResolver.NOTIFY_INSERT && user.getIdentifier() == 0,
                        "batched callback lost self/flags/owner");
                deliveries[0]++;
                batched.addAll(uris);
            }
        };
        ContentObserver below = new ContentObserver(null) {
            @Override public void onChange(boolean self, Uri uri) { child.add(uri); }
        };
        resolver.registerContentObserverAsUser(root, true, interested, UserHandle.of(0));
        resolver.registerContentObserver(first, false, interested);
        resolver.registerContentObserver(second, false, below);
        ArrayList<Uri> input = new ArrayList<>(Arrays.asList(first, first,
                Uri.parse("content://test/files2/other"), second));
        resolver.notifyChange(input, interested, ContentResolver.NOTIFY_INSERT);
        input.clear();
        check(deliveries[0] == 0 && child.equals(Arrays.asList(second)), "observer handler or exact matching");
        Handler.advance(0);
        check(deliveries[0] == 1 && batched.equals(Arrays.asList(first, second)), "batch did not deduplicate URIs");
        resolver.unregisterContentObserver(interested);
        resolver.registerContentObserver(root, true, interested);
        child.clear();
        resolver.notifyChange(new Uri[] { root }, null, ContentResolver.NOTIFY_SKIP_NOTIFY_FOR_DESCENDANTS,
                UserHandle.USER_CURRENT);
        Handler.advance(0);
        check(child.equals(Arrays.asList(root)) && deliveries[0] == 1,
                "parent change skipped an exact-only descendant or was delivered to a descendants observer");

        Uri shared = Uri.parse("content://com.google.shared-fixture/a");
        try {
            resolver.notifyChange(Arrays.asList(second, shared), null, 0);
            throw new AssertionError("mixed shared batch accepted");
        } catch (UnsupportedOperationException expected) {}
        check(child.size() == 1 && megler.Services.sharedNotifications == 0, "partially dispatched a rejected batch");
        resolver.notifyChange(shared, null, true);
        check(megler.Services.sharedNotifications == 1, "single shared notification no longer reaches its service");
        resolver.unregisterContentObserver(interested);
        resolver.unregisterContentObserver(below);
    }

    private static void descriptorOpening() throws Exception {
        ContentResolver resolver = ContentResolver.self();
        Path file = Files.createTempFile("megler-open", ".txt");
        try {
            Files.write(file, new byte[] { 75 });
            Uri uri = Uri.fromFile(file.toFile());
            try (InputStream input = new ParcelFileDescriptor.AutoCloseInputStream(
                    resolver.openFile(uri, "r", new CancellationSignal()))) {
                check(input.read() == 75, "openFile did not route to the file descriptor implementation");
            }
            try (InputStream input = resolver.openTypedAssetFile(uri, "text/plain", null, null).createInputStream()) {
                check(input.read() == 75, "openTypedAssetFile did not route to the typed descriptor implementation");
            }
            CancellationSignal canceled = new CancellationSignal();
            canceled.cancel();
            try {
                resolver.openAssetFile(uri, "r", canceled);
                throw new AssertionError("canceled descriptor request continued");
            } catch (OperationCanceledException expected) {}
        } finally {
            Files.deleteIfExists(file);
        }
    }

    private static void networkJobs() {
        runs.clear();
        int[] offline = { megler.Connectivity.NONE, megler.Connectivity.WIFI, 0, 0, 100 };
        int[] cellular = { megler.Connectivity.LOCAL, megler.Connectivity.CELLULAR, 1, 1, 100 };
        int[] wifi = { megler.Connectivity.INTERNET, megler.Connectivity.WIFI, 0, 0, 101 };
        network(offline);
        scheduler.schedule(ordinaryJob(8).setRequiredNetworkType(JobInfo.NETWORK_TYPE_ANY).build());
        scheduler.schedule(ordinaryJob(9).setRequiredNetworkType(JobInfo.NETWORK_TYPE_ANY).setOverrideDeadline(800).build());
        NetworkRequest request = new NetworkRequest.Builder().addCapability(NetworkCapabilities.NET_CAPABILITY_NOT_METERED).build();
        JobInfo explicit = ordinaryJob(10).setRequiredNetwork(request).build();
        check(explicit.getNetworkType() == JobInfo.NETWORK_TYPE_UNMETERED
            && explicit.getRequiredNetwork().hasCapability(NetworkCapabilities.NET_CAPABILITY_NOT_METERED), "preserve explicit capability");
        scheduler.schedule(explicit);
        scheduler.schedule(ordinaryJob(11).setRequiredNetworkType(JobInfo.NETWORK_TYPE_NOT_ROAMING).build());
        scheduler.schedule(job(12).setRequiredNetworkType(JobInfo.NETWORK_TYPE_UNMETERED).build());
        change(first);
        Handler.advance(799);
        check(runs.isEmpty(), "wait for network before the deadline");
        Handler.advance(1);
        check(runs.size() == 1 && runs.get(0).getJobId() == 9 && runs.get(0).getNetwork() == null
            && runs.get(0).isOverrideDeadlineExpired(), "override runs offline without a network");
        scheduler.cancel(9);
        network(cellular);
        Handler.advance(500);
        check(runs.size() == 2 && runs.get(1).getJobId() == 8 && runs.get(1).getNetwork() != null,
            "connected cellular works without validation; roaming does not satisfy NOT_ROAMING");
        scheduler.cancel(8);
        scheduler.cancel(11);
        network(wifi);
        Handler.advance(500);
        check(runs.size() == 4, "unmetered jobs start on suitable Wi-Fi without reviving the cancelled job");
        boolean explicitRan = false, contentRan = false;
        for (JobParameters p : runs) {
            if (p.getJobId() == 10) explicitRan = p.getNetwork() != null && !p.isOverrideDeadlineExpired();
            if (p.getJobId() == 12) contentRan = Arrays.equals(p.getTriggeredContentUris(), new Uri[] {first});
        }
        check(explicitRan && contentRan, "network gating preserves trigger payload and selected network");
        scheduler.cancelAll();
        network(offline);
        Handler.advance(1000);
        check(runs.size() == 4, "cancel stops pending network dispatches");
    }

    private static void network(int[] state) {
        int[] before = megler.Native.network();
        megler.Native.snapshot = state.clone();
        megler.Connectivity.changed(before);
    }
}
