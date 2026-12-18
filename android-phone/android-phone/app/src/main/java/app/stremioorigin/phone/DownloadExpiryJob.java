package app.stremioorigin.phone;

import android.app.job.JobInfo;
import android.app.job.JobParameters;
import android.app.job.JobScheduler;
import android.app.job.JobService;
import android.content.ComponentName;
import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;
import android.system.StructStat;
import android.util.JsonReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.TimeUnit;

/** One persisted, offline job for the earliest completed download.
 * Only the native app writes its store. If the app is closed, unlink the
 * verified media file here and let the next launch reconcile the list. */
public final class DownloadExpiryJob extends JobService {
    private static final int JOB_ID = 122530;
    private static final long KEEP = TimeUnit.DAYS.toSeconds(30);
    private static final long RETRY = TimeUnit.MINUTES.toSeconds(15);
    private static final int DONE = 2; // DL_DONE in phone.h
    private volatile JobParameters active;

    static void schedule(Context context, long due) {
        if (context == null) return;
        JobScheduler scheduler = context.getSystemService(JobScheduler.class);
        if (scheduler == null) return;
        try {
            if (due == 0) {
                scheduler.cancel(JOB_ID);
                return;
            }
            long delay = Math.max(1000L, due * 1000L - System.currentTimeMillis());
            JobInfo job = new JobInfo.Builder(JOB_ID, new ComponentName(context, DownloadExpiryJob.class))
                    .setPersisted(true)
                    .setMinimumLatency(delay)
                    .setOverrideDeadline(delay + TimeUnit.MINUTES.toMillis(15))
                    .build();
            scheduler.schedule(job);
        } catch (RuntimeException ignored) {
            // The foreground expiry pass also runs offline and on the next launch.
        }
    }

    private static long process(JsonReader input, long now) throws IOException {
        long finished = 0;
        int state = -1;
        String path = "", identity = "";
        input.beginObject();
        while (input.hasNext()) {
            switch (input.nextName()) {
                case "state": state = input.nextInt(); break;
                case "finishedAt": finished = input.nextLong(); break;
                case "file": path = input.nextString(); break;
                case "downloadFileId": identity = input.nextString(); break;
                default: input.skipValue();
            }
        }
        input.endObject();
        if (state != DONE || finished <= 0 || finished > 253402300799L ||
                identity.isEmpty() || !path.startsWith("/") || path.contains("/../") ||
                path.contains("/./") || path.indexOf('\0') >= 0) return 0;
        long due = finished + KEEP;
        if (now < due) return due;
        try {
            // Mirrors dl_identity in download_age.h. Never follow symlinks
            // or delete a new file that reused an expired download's name.
            StructStat st = Os.lstat(path);
            if (OsConstants.S_ISREG(st.st_mode) &&
                    identity.equals(Long.toString(st.st_ino) + ":" + st.st_size + ":" + st.st_mtime))
                Os.remove(path);
        } catch (ErrnoException e) {
            if (e.errno != OsConstants.ENOENT) return now + RETRY;
        }
        return 0;
    }

    private long sweep(JobParameters params) throws IOException {
        File store = new File(getFilesDir(), "state.json");
        if (!store.exists()) return 0;
        long now = System.currentTimeMillis() / 1000L, next = 0;
        try (JsonReader input = new JsonReader(new InputStreamReader(
                new FileInputStream(store), StandardCharsets.UTF_8))) {
            input.beginObject();
            while (input.hasNext() && active == params) {
                if (!"downloads".equals(input.nextName())) {
                    input.skipValue();
                    continue;
                }
                input.beginArray();
                while (input.hasNext() && active == params) {
                    long due = process(input, now);
                    if (due > 0 && (next == 0 || due < next)) next = due;
                }
                break;
            }
        }
        return next;
    }

    @Override public boolean onStartJob(JobParameters params) {
        active = params;
        new Thread(() -> {
            long due;
            try {
                due = sweep(params);
            } catch (IOException | RuntimeException e) {
                due = -1;
            }
            long next = due;
            new Handler(Looper.getMainLooper()).post(() -> {
                if (active != params) return;
                active = null;
                jobFinished(params, next < 0);
                if (next > 0) schedule(this, next);
            });
        }, "download-expiry").start();
        return true;
    }

    @Override public boolean onStopJob(JobParameters params) {
        if (active == params) active = null;
        return true;
    }
}
