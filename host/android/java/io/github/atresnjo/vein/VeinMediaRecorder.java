package io.github.atresnjo.vein;

import android.content.Context;
import android.media.MediaRecorder;
import android.os.Build;
import android.os.SystemClock;
import java.io.File;
import java.io.IOException;

/**
 * native/media.blood's `recorder`: the microphone into an AAC file (MPEG-4, as `.m4a`) with Android's MediaRecorder.
 * It asks for the microphone the first time it records. Its level is the loudest of each interval, from 0 to 1.
 * In the background it pauses, and goes on in the same file when the app is back. An app that records on there names
 * `android.permission.FOREGROUND_SERVICE_MICROPHONE` in its MANIFEST, as it has `audio` in `UIBackgroundModes` on iOS.
 */
final class VeinMediaRecorder extends VeinMedia.Box implements VeinLife.Life {
    private MediaRecorder recorder;
    private String path = "";
    private File file;
    private boolean on, asking;
    private int quality = 1, every = 100;
    /** When it last went on, and the milliseconds before that. */
    private long began, before;
    private boolean rests;
    private final Runnable level = this::level;

    VeinMediaRecorder(Context c, int slot) { super(c, slot); VeinLife.on(this); }

    @Override public void set(VeinMedia.Args a) {
        path = a.str();
        boolean now = a.bool();
        quality = a.u32();
        every = a.u32();
        if (now == on) return;
        on = now;
        if (on) start(); else stop();
    }

    private void start() {
        if (!VeinMedia.may("microphone")) {
            if (asking) return;
            asking = true;
            VeinMedia.permit("microphone", ok -> {
                asking = false;
                if (over || !on) return;
                if (ok) start(); else say(VeinMedia.ON_MEDIA_FAIL, 0, "the microphone is not allowed");
            });
            return;
        }
        File f = VeinMedia.file(path);
        if (f == null) { say(VeinMedia.ON_MEDIA_FAIL, 0, "the recording needs a file"); return; }
        File dir = f.getParentFile();
        if (dir != null) dir.mkdirs();
        MediaRecorder r = Build.VERSION.SDK_INT >= 31 ? new MediaRecorder(getContext()) : new MediaRecorder();
        try {
            r.setAudioSource(MediaRecorder.AudioSource.MIC);
            r.setOutputFormat(MediaRecorder.OutputFormat.MPEG_4);
            r.setAudioEncoder(MediaRecorder.AudioEncoder.AAC);
            r.setAudioChannels(1);
            r.setAudioSamplingRate(quality == 0 ? 22050 : 44100);
            r.setAudioEncodingBitRate(quality == 0 ? 32000 : quality == 2 ? 192000 : 96000);
            r.setOutputFile(f.getPath());
            r.setOnErrorListener((x, what, extra) -> { if (x == recorder) { say(VeinMedia.ON_MEDIA_FAIL, 0, "the recording failed (" + what + ", " + extra + ")"); drop(); } });
            r.prepare();
            r.start();
        } catch (IOException | RuntimeException e) {
            r.release();
            say(VeinMedia.ON_MEDIA_FAIL, 0, e.getMessage() == null ? "the recording did not start" : e.getMessage());
            return;
        }
        recorder = r;
        file = f;
        before = 0;
        rests = false;
        goes();
        kept(VeinSystemAsk.declared(getContext(), "android.permission.FOREGROUND_SERVICE_MICROPHONE"));
        life(VeinLife.front);
    }
    private void goes() {
        began = SystemClock.elapsedRealtime();
        if (every > 0) { recorder.getMaxAmplitude(); postDelayed(level, every); }
    }

    private float secs() { return (before + (rests ? 0 : SystemClock.elapsedRealtime() - began)) / 1000f; }

    /** Whether it goes on in the background. */
    private boolean keeps;
    private void kept(boolean on) {
        keeps = on;
        VeinMediaService.keep(this, on ? VeinMediaService.RECORD : 0);
        VeinLife.hold(this, on);
    }
    @Override public void life(boolean front) {
        boolean now = !front && !keeps;
        if (recorder == null || now == rests) return;
        try { if (now) recorder.pause(); else recorder.resume(); } catch (IllegalStateException e) { VeinMedia.complain("recorder", e); return; }
        if (now) { removeCallbacks(level); before += SystemClock.elapsedRealtime() - began; }
        rests = now;
        if (!now) goes();
    }

    private void level() {
        if (recorder == null || over) return;
        float n = Math.min(1f, recorder.getMaxAmplitude() / 32767f);
        emit(VeinMedia.ON_RECORD_LEVEL, n, new VeinMedia.Out().f32(secs()).done());
        if (every > 0) postDelayed(level, every);
    }

    private void stop() {
        removeCallbacks(level);
        if (recorder == null) return;
        kept(false);
        float s = secs();
        boolean whole = true;
        try { recorder.stop(); } catch (RuntimeException e) { whole = false; } // nothing was recorded
        recorder.release();
        recorder = null;
        if (whole) say(VeinMedia.ON_RECORD_DONE, s, file.getPath());
        else { if (!file.delete()) VeinMedia.complain("recorder", new IOException("cannot delete " + file)); say(VeinMedia.ON_MEDIA_FAIL, 0, "nothing was recorded"); }
    }
    private void drop() {
        removeCallbacks(level);
        kept(false);
        if (recorder != null) recorder.release();
        recorder = null;
    }

    @Override public void gone() { on = false; stop(); }
}
