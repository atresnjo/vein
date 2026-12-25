package io.github.atresnjo.vein;

import android.app.Activity;
import android.content.ClipData;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.ImageDecoder;
import android.graphics.ImageFormat;
import android.graphics.Matrix;
import android.graphics.Rect;
import android.graphics.SurfaceTexture;
import android.hardware.camera2.CameraAccessException;
import android.hardware.camera2.CameraCaptureSession;
import android.hardware.camera2.CameraCharacteristics;
import android.hardware.camera2.CameraDevice;
import android.hardware.camera2.CameraManager;
import android.hardware.camera2.CaptureFailure;
import android.hardware.camera2.CaptureRequest;
import android.hardware.camera2.params.OutputConfiguration;
import android.hardware.camera2.params.SessionConfiguration;
import android.hardware.camera2.params.StreamConfigurationMap;
import android.hardware.display.DisplayManager;
import android.media.Image;
import android.media.ImageReader;
import android.net.Uri;
import android.os.Build;
import android.provider.MediaStore;
import android.util.Range;
import android.util.Size;
import android.view.Display;
import android.view.Surface;
import android.view.TextureView;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.util.ArrayDeque;
import java.util.Arrays;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * native/media.blood's `camera`: the picture of Android's camera (Camera2) on a TextureView, with light, zoom and photos;
 * and mobile/camera.blood's `take_photo` with the system's camera app. Reading codes needs a library that is not part of
 * Android: `codes` are not looked for, and `scan` answers that it cannot.
 */
final class VeinMediaCamera extends VeinMedia.Box implements VeinLife.Life {
    /** Opening and closing a camera takes a while: both happen here, one after the other. */
    private static final ExecutorService lens = Executors.newSingleThreadExecutor(r -> { Thread t = new Thread(r, "vein-camera"); t.setDaemon(true); return t; });

    private final TextureView view;
    private boolean on, front, torch, fill = true, asked, refused, codesTold;
    private float zoom = 1;

    /** The camera that is open, or on its way: with another one, or none, what comes of it counts no more. */
    private Eye eye;
    private final DisplayManager.DisplayListener turned = new DisplayManager.DisplayListener() {
        @Override public void onDisplayAdded(int id) {}
        @Override public void onDisplayRemoved(int id) {}
        @Override public void onDisplayChanged(int id) { fit(); }
    };

    VeinMediaCamera(Context c, int slot) {
        super(c, slot);
        setBackgroundColor(0xFF000000);
        view = new TextureView(c);
        view.setSurfaceTextureListener(new TextureView.SurfaceTextureListener() {
            @Override public void onSurfaceTextureAvailable(SurfaceTexture s, int w, int h) { fit(); run(); }
            @Override public void onSurfaceTextureSizeChanged(SurfaceTexture s, int w, int h) { fit(); }
            @Override public boolean onSurfaceTextureDestroyed(SurfaceTexture s) { close(); return true; }
            @Override public void onSurfaceTextureUpdated(SurfaceTexture s) {}
        });
        addView(view);
        VeinLife.on(this);
        DisplayManager m = c.getSystemService(DisplayManager.class);
        if (m != null) m.registerDisplayListener(turned, Vein.main);
    }

    @Override public void set(VeinMedia.Args a) {
        VeinMedia.keep(a.str(), this);
        boolean now = a.bool(), fr = a.bool(), t = a.bool();
        float z = a.f32();
        int codes = a.u32();
        boolean fi = a.bool();
        if (now && !on) asked = refused = false;
        on = now;
        if (fr != front) { front = fr; close(); }
        torch = t;
        zoom = z;
        if (fi != fill) { fill = fi; fit(); }
        if (codes != 0 && !codesTold) {
            codesTold = true;
            VeinMedia.notYet("reading codes with the camera");
            say(VeinMedia.ON_MEDIA_FAIL, 0, "codes cannot be read on Android yet");
        }
        run();
        if (eye != null) eye.show();
    }
    /** In the background Android takes the camera away. */
    @Override public void life(boolean isFront) { if (over) return; if (isFront) { refused = false; run(); } else close(); }

    /** Opens the camera when it is wanted and can be, and closes it when it is not. */
    private void run() {
        if (!on || over || !VeinLife.front || !view.isAvailable()) { close(); return; }
        if (eye != null || refused) return;
        if (!VeinMedia.may("camera")) {
            if (asked) return;
            asked = true;
            Vein.main.post(() -> VeinMedia.permit("camera", ok -> { if (over || !on) return; if (ok) run(); else fail("the camera is not allowed"); }));
            return;
        }
        try {
            eye = new Eye(getContext().getSystemService(CameraManager.class));
            fit();
            eye.open();
        } catch (CameraAccessException | RuntimeException e) { eye = null; fail(VeinMedia.why(e)); }
    }
    private void close() { Eye e = eye; eye = null; if (e != null) e.close(); }
    /** Said once: it tries again when the app turns it off and on, picks the other side, or comes to the front. */
    private void fail(String words) { close(); refused = true; say(VeinMedia.ON_MEDIA_FAIL, 0, words); }

    private int turn() { Display d = getDisplay(); return d == null ? 0 : d.getRotation() * 90; }

    /**
     * The TextureView has the picture upright for the way the device is usually held, drawn out over its whole area:
     * this gives it its shape back, turns it against the display, and has it fill the box or fit in.
     */
    private void fit() {
        int w = view.getWidth(), h = view.getHeight();
        if (eye == null || w == 0 || h == 0) return;
        boolean lies = eye.sensor % 180 != 0;
        float pw = lies ? eye.size.getHeight() : eye.size.getWidth(), ph = lies ? eye.size.getWidth() : eye.size.getHeight();
        int turn = turn();
        float rw = turn % 180 != 0 ? ph : pw, rh = turn % 180 != 0 ? pw : ph;
        float by = fill ? Math.max(w / rw, h / rh) : Math.min(w / rw, h / rh);
        Matrix m = new Matrix();
        m.setScale(pw / w, ph / h, w / 2f, h / 2f);
        m.postRotate(-turn, w / 2f, h / 2f);
        m.postScale(by, by, w / 2f, h / 2f);
        view.setTransform(m);
    }

    /** One camera from its opening to its closing. */
    private final class Eye {
        final CameraManager from;
        final String id;
        final CameraCharacteristics about;
        final int sensor;
        final Size size;
        final ImageReader photos;
        /** Requests of `camera_shot` whose picture is on its way. */
        final ArrayDeque<Integer> shots = new ArrayDeque<>();
        volatile boolean closed;
        CameraDevice device;
        CameraCaptureSession session;
        Surface shown;

        Eye(CameraManager m) throws CameraAccessException {
            from = m;
            String any = null, found = null;
            for (String one : m.getCameraIdList()) {
                Integer side = m.getCameraCharacteristics(one).get(CameraCharacteristics.LENS_FACING);
                if (any == null) any = one;
                if (found == null && side != null && side == (front ? CameraCharacteristics.LENS_FACING_FRONT : CameraCharacteristics.LENS_FACING_BACK)) found = one;
            }
            id = found != null ? found : any;
            if (id == null) throw new IllegalStateException("there is no camera");
            about = m.getCameraCharacteristics(id);
            Integer s = about.get(CameraCharacteristics.SENSOR_ORIENTATION);
            sensor = s == null ? 0 : s;
            StreamConfigurationMap all = about.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP);
            if (all == null) throw new IllegalStateException("the camera shows no picture");
            Size still = largest(all.getOutputSizes(ImageFormat.JPEG), 0, Integer.MAX_VALUE);
            if (still == null) throw new IllegalStateException("the camera takes no photos");
            // What is seen has the photo's shape, and is no larger than a preview may be.
            float shape = (float) still.getWidth() / still.getHeight();
            Size seen = largest(all.getOutputSizes(SurfaceTexture.class), shape, 1920);
            if (seen == null) seen = largest(all.getOutputSizes(SurfaceTexture.class), 0, 1920);
            if (seen == null) throw new IllegalStateException("the camera shows no picture");
            size = seen;
            photos = ImageReader.newInstance(still.getWidth(), still.getHeight(), ImageFormat.JPEG, 2);
            photos.setOnImageAvailableListener(this::took, Vein.main);
        }
        private Size largest(Size[] all, float shape, int most) {
            Size best = null;
            if (all != null) for (Size s : all) {
                if (s.getWidth() > most || s.getHeight() > most) continue;
                if (shape > 0 && Math.abs((float) s.getWidth() / s.getHeight() - shape) > 0.02f) continue;
                if (best == null || (long) s.getWidth() * s.getHeight() > (long) best.getWidth() * best.getHeight()) best = s;
            }
            return best;
        }

        void open() {
            lens.execute(() -> {
                if (closed) return;
                try {
                    from.openCamera(id, new CameraDevice.StateCallback() {
                        @Override public void onOpened(CameraDevice d) { device = d; if (closed) lens.execute(d::close); else begin(); }
                        @Override public void onDisconnected(CameraDevice d) { lens.execute(d::close); lost("another app took the camera"); }
                        @Override public void onError(CameraDevice d, int code) { lens.execute(d::close); lost("the camera failed (" + code + ")"); }
                    }, Vein.main);
                } catch (CameraAccessException | SecurityException | IllegalArgumentException e) { Vein.main.post(() -> lost(VeinMedia.why(e))); }
            });
        }
        private void lost(String words) { if (eye == this) fail(words); }

        private void begin() {
            SurfaceTexture t = view.getSurfaceTexture();
            if (t == null) return;
            t.setDefaultBufferSize(size.getWidth(), size.getHeight());
            shown = new Surface(t);
            try {
                device.createCaptureSession(new SessionConfiguration(SessionConfiguration.SESSION_REGULAR, Arrays.asList(new OutputConfiguration(shown), new OutputConfiguration(photos.getSurface())), Vein.context.getMainExecutor(),
                    new CameraCaptureSession.StateCallback() {
                        @Override public void onConfigured(CameraCaptureSession s) { if (closed) return; session = s; show(); }
                        @Override public void onConfigureFailed(CameraCaptureSession s) { lost("the camera could not be set up"); }
                    }));
            } catch (CameraAccessException | RuntimeException e) { lost(VeinMedia.why(e)); }
        }

        /** The picture, with the light and the zoom as they are to be. */
        void show() {
            if (session == null || closed) return;
            try {
                CaptureRequest.Builder b = device.createCaptureRequest(CameraDevice.TEMPLATE_PREVIEW);
                b.addTarget(shown);
                look(b);
                session.setRepeatingRequest(b.build(), null, null);
            } catch (CameraAccessException | RuntimeException e) { VeinMedia.complain("camera", e); }
        }
        private void look(CaptureRequest.Builder b) {
            int[] focus = about.get(CameraCharacteristics.CONTROL_AF_AVAILABLE_MODES);
            if (focus != null) for (int f : focus) if (f == CaptureRequest.CONTROL_AF_MODE_CONTINUOUS_PICTURE) b.set(CaptureRequest.CONTROL_AF_MODE, f);
            b.set(CaptureRequest.CONTROL_AE_MODE, CaptureRequest.CONTROL_AE_MODE_ON);
            if (Boolean.TRUE.equals(about.get(CameraCharacteristics.FLASH_INFO_AVAILABLE))) b.set(CaptureRequest.FLASH_MODE, torch ? CaptureRequest.FLASH_MODE_TORCH : CaptureRequest.FLASH_MODE_OFF);
            // 1 is this lens at its widest, also where a wider one is behind the same camera.
            float z = zoom >= 1 ? zoom : 1;
            if (Build.VERSION.SDK_INT >= 30) {
                Range<Float> may = about.get(CameraCharacteristics.CONTROL_ZOOM_RATIO_RANGE);
                if (may != null) { b.set(CaptureRequest.CONTROL_ZOOM_RATIO, may.clamp(z)); return; }
            }
            Rect all = about.get(CameraCharacteristics.SENSOR_INFO_ACTIVE_ARRAY_SIZE);
            Float most = about.get(CameraCharacteristics.SCALER_AVAILABLE_MAX_DIGITAL_ZOOM);
            if (all == null || most == null) return;
            z = Math.min(z, most);
            int w = Math.round(all.width() / z), h = Math.round(all.height() / z), x = (all.width() - w) / 2, y = (all.height() - h) / 2;
            b.set(CaptureRequest.SCALER_CROP_REGION, new Rect(x, y, x + w, y + h));
        }

        void shoot(int request) {
            if (session == null || closed) { VeinMedia.replyText(request, VeinMedia.FAILED, "the camera is not on"); return; }
            try {
                CaptureRequest.Builder b = device.createCaptureRequest(CameraDevice.TEMPLATE_STILL_CAPTURE);
                b.addTarget(photos.getSurface());
                look(b);
                Integer side = about.get(CameraCharacteristics.LENS_FACING);
                boolean faces = side != null && side == CameraCharacteristics.LENS_FACING_FRONT;
                b.set(CaptureRequest.JPEG_ORIENTATION, (sensor + (faces ? turn() : 360 - turn())) % 360);
                b.set(CaptureRequest.JPEG_QUALITY, (byte) 92);
                shots.add(request);
                session.capture(b.build(), new CameraCaptureSession.CaptureCallback() {
                    @Override public void onCaptureFailed(CameraCaptureSession s, CaptureRequest r, CaptureFailure f) { if (shots.remove(request)) VeinMedia.replyText(request, VeinMedia.FAILED, "no photo"); }
                }, Vein.main);
            } catch (CameraAccessException | RuntimeException e) { if (shots.remove(request) || session == null) VeinMedia.replyText(request, VeinMedia.FAILED, VeinMedia.why(e)); }
        }
        private void took(ImageReader r) {
            byte[] body;
            try (Image i = r.acquireNextImage()) {
                if (i == null) return;
                ByteBuffer b = i.getPlanes()[0].getBuffer();
                body = new byte[b.remaining()];
                b.get(body);
            } catch (IllegalStateException e) { return; }
            Integer request = shots.poll();
            if (request == null) return;
            VeinMediaPhotos.work(request, () -> {
                File f = VeinMedia.temp("jpg");
                try (OutputStream o = new FileOutputStream(f)) { o.write(body); }
                return VeinMediaPhotos.one(f);
            });
        }

        void close() {
            if (closed) return;
            closed = true;
            for (int r : shots) VeinMedia.replyText(r, VeinMedia.FAILED, "the camera was turned off");
            shots.clear();
            CameraDevice d = device;
            Surface s = shown;
            session = null;
            lens.execute(() -> {
                if (d != null) d.close();
                photos.close();
                if (s != null) s.release();
            });
        }
    }

    @Override public void doing(int op, VeinMedia.Args a, int request) {
        if (op != 11) { VeinMedia.reply(request, VeinMedia.UNSUPPORTED, null); return; }
        if (eye == null) VeinMedia.replyText(request, VeinMedia.FAILED, "the camera is not on"); else eye.shoot(request);
    }
    @Override public void gone() {
        on = false;
        close();
        DisplayManager m = getContext().getSystemService(DisplayManager.class);
        if (m != null) m.unregisterDisplayListener(turned);
    }

    // ---- The system's camera

    /** `take_photo`: the camera app writes to a file of the app's, which becomes an upright JPEG without its notes. */
    static void shoot(int request, VeinMedia.Args a) {
        int longest = a.u32();
        float quality = a.f32();
        boolean front = a.bool();
        if (!Vein.context.getPackageManager().hasSystemFeature(PackageManager.FEATURE_CAMERA_ANY)) { VeinMedia.replyText(request, VeinMedia.UNSUPPORTED, "there is no camera"); return; }
        // An app whose manifest names the camera may ask the camera app only once it may use the camera itself.
        VeinMedia.permit("camera", ok -> {
            if (!ok) { VeinMedia.replyText(request, VeinMedia.DENIED, "the camera is not allowed"); return; }
            Object[] place = VeinSystemFiles.output(Vein.context, "photo.jpg");
            if (place == null) { VeinMedia.replyText(request, VeinMedia.FAILED, "there is no room for a photo"); return; }
            File f = (File) place[0];
            Uri to = (Uri) place[1];
            Intent i = new Intent(MediaStore.ACTION_IMAGE_CAPTURE).putExtra(MediaStore.EXTRA_OUTPUT, to);
            i.addFlags(Intent.FLAG_GRANT_WRITE_URI_PERMISSION | Intent.FLAG_GRANT_READ_URI_PERMISSION).setClipData(ClipData.newRawUri("", to));
            // Android has no word for the side; many camera apps know these.
            if (front) i.putExtra("android.intent.extras.CAMERA_FACING", 1).putExtra("android.intent.extras.LENS_FACING_FRONT", 1).putExtra("android.intent.extra.USE_FRONT_CAMERA", true);
            VeinSystemAsk.start(i, (code, data, failed) -> {
                if (failed || code != Activity.RESULT_OK) drop(f);
                if (failed) { VeinMedia.replyText(request, VeinMedia.UNSUPPORTED, "there is no camera app"); return; }
                if (code != Activity.RESULT_OK) { VeinMedia.reply(request, VeinMedia.CANCELLED, null); return; }
                VeinMediaPhotos.work(request, () -> {
                    try { return VeinMediaPhotos.one(VeinMediaPhotos.jpeg(ImageDecoder.createSource(f), longest, quality)); }
                    finally { drop(f); }
                });
            });
        });
    }
    private static void drop(File f) { if (f.exists() && !f.delete()) VeinMedia.complain("camera", new IOException("cannot delete " + f)); }
    static void scan(int request, VeinMedia.Args a) {
        VeinMedia.notYet("reading codes with the camera");
        VeinMedia.replyText(request, VeinMedia.UNSUPPORTED, "codes cannot be read on Android yet");
    }
}
