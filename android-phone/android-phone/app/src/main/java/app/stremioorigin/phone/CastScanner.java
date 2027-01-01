package app.stremioorigin.phone;

import android.app.Dialog;
import android.content.pm.PackageManager;
import android.graphics.SurfaceTexture;
import android.hardware.Camera;
import android.view.*;
import android.widget.*;
import com.google.zxing.*;
import com.google.zxing.common.HybridBinarizer;
import com.google.zxing.qrcode.QRCodeReader;
import java.util.concurrent.*;

/** Decode only the current Guest Cast QR, locally. No gallery, intents or analytics. */
@SuppressWarnings("deprecation")
final class CastScanner implements GuestCast.Scanner {
    private static final int PERMISSION = 8726;
    private static CastScanner asking;
    private final CountDownLatch done = new CountDownLatch(1);
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final MainActivity activity;
    private volatile String value;
    private String prefix;
    private Dialog dialog;
    private Camera camera;
    private boolean decoding;

    CastScanner(MainActivity activity) { this.activity = activity; }

    static boolean permission(int code, int[] result) {
        if (code != PERMISSION) return false;
        CastScanner scanner = asking;
        asking = null;
        if (scanner != null) {
            if (result.length > 0 && result[0] == PackageManager.PERMISSION_GRANTED) scanner.show();
            else scanner.close();
        }
        return true;
    }

    @Override public String read(String challenge) throws InterruptedException {
        prefix = "OPG1:" + challenge + ":";
        activity.runOnUiThread(() -> {
            if (done.getCount() == 0 || activity.isFinishing()) { close(); return; }
            if (activity.checkSelfPermission(android.Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED)
                show();
            else {
                asking = this;
                activity.requestPermissions(new String[]{android.Manifest.permission.CAMERA}, PERMISSION);
            }
        });
        try { return done.await(85, TimeUnit.SECONDS) ? value : null; }
        finally { value = null; cancel(); }
    }

    @Override public void cancel() { activity.runOnUiThread(this::close); }

    private void close() {
        if (asking == this) asking = null;
        if (camera != null) {
            camera.setPreviewCallback(null);
            camera.release();
            camera = null;
        }
        if (dialog != null) {
            Dialog current = dialog;
            dialog = null;
            current.dismiss();
        }
        worker.shutdownNow();
        done.countDown();
    }

    private void show() {
        if (done.getCount() == 0 || activity.isFinishing()) { close(); return; }
        dialog = new Dialog(activity);
        dialog.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        LinearLayout panel = new LinearLayout(activity);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackgroundColor(0xff141222);
        TextView title = new TextView(activity);
        title.setText("Scan the Private cast QR on your TV");
        title.setTextColor(0xffffffff);
        title.setTextSize(18);
        title.setGravity(Gravity.CENTER);
        title.setPadding(24, 22, 24, 22);
        panel.addView(title);
        TextureView preview = new TextureView(activity);
        panel.addView(preview, new LinearLayout.LayoutParams(-1, 0, 1));
        Button cancel = new Button(activity);
        cancel.setText(android.R.string.cancel);
        cancel.setOnClickListener(v -> close());
        panel.addView(cancel);
        dialog.setOnCancelListener(d -> close());
        dialog.setContentView(panel);
        preview.setSurfaceTextureListener(new TextureView.SurfaceTextureListener() {
            public void onSurfaceTextureAvailable(SurfaceTexture surface, int w, int h) {
                try {
                    camera = Camera.open();
                    camera.setPreviewTexture(surface);
                    Camera.Parameters params = camera.getParameters();
                    if (params.getSupportedFocusModes().contains(Camera.Parameters.FOCUS_MODE_CONTINUOUS_PICTURE))
                        params.setFocusMode(Camera.Parameters.FOCUS_MODE_CONTINUOUS_PICTURE);
                    camera.setParameters(params);
                    int rotation = activity.getWindowManager().getDefaultDisplay().getRotation();
                    Camera.CameraInfo info = new Camera.CameraInfo();
                    Camera.getCameraInfo(0, info);
                    camera.setDisplayOrientation((info.orientation - rotation * 90 + 360) % 360);
                    camera.setPreviewCallback(CastScanner.this::frame);
                    camera.startPreview();
                } catch (Exception e) { close(); }
            }
            public boolean onSurfaceTextureDestroyed(SurfaceTexture s) { close(); return true; }
            public void onSurfaceTextureSizeChanged(SurfaceTexture s, int w, int h) {}
            public void onSurfaceTextureUpdated(SurfaceTexture s) {}
        });
        dialog.show();
        android.util.DisplayMetrics d = activity.getResources().getDisplayMetrics();
        dialog.getWindow().setLayout((int)(d.widthPixels * .85), (int)(d.heightPixels * .9));
    }

    private void frame(byte[] input, Camera source) {
        if (decoding || done.getCount() == 0 || camera != source) return;
        decoding = true;
        Camera.Size size = source.getParameters().getPreviewSize();
        byte[] frame = input.clone();
        worker.execute(() -> {
            try {
                PlanarYUVLuminanceSource y = new PlanarYUVLuminanceSource(frame, size.width, size.height,
                        0, 0, size.width, size.height, false);
                String text = new QRCodeReader().decode(new BinaryBitmap(new HybridBinarizer(y))).getText();
                if (text.startsWith(prefix) && text.substring(prefix.length()).matches("[0-9a-f]{64}")) {
                    if (done.getCount() == 0) return;
                    value = text;
                    cancel();
                }
            } catch (ReaderException | RuntimeException ignored) { /* keep scanning */ }
            finally { activity.runOnUiThread(() -> decoding = false); }
        });
    }
}
