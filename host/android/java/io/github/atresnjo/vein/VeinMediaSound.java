package io.github.atresnjo.vein;

import android.content.res.AssetFileDescriptor;
import android.media.AudioAttributes;
import android.media.MediaMetadataRetriever;
import android.media.MediaPlayer;
import android.media.SoundPool;
import java.io.IOException;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.HashMap;

/**
 * system/feel.blood's `play`, `load_sound` and `stop_sound`: short sounds from Android's SoundPool, which has them decoded
 * and starts them at once, over each other and over other apps. It cuts what is longer than a few seconds, so those
 * have a MediaPlayer each. They are the sounds of an interface to Android: quiet when the phone is.
 */
final class VeinMediaSound {
    private VeinMediaSound() {}

    private static final int MOST = 32;
    private static final int LONG_MS = 5000;
    private static final AudioAttributes KIND = new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_ASSISTANCE_SONIFICATION).setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build();

    private static final class Sound {
        final String file;
        int id;
        boolean ready, lasts;
        final ArrayDeque<Integer> streams = new ArrayDeque<>();
        final ArrayDeque<MediaPlayer> players = new ArrayDeque<>();
        /** What waits until it is read: plays as volume and rate, and requests of `load_sound`. */
        final ArrayList<float[]> plays = new ArrayList<>();
        final ArrayList<Integer> requests = new ArrayList<>();
        Sound(String file) { this.file = file; }
    }
    private static final HashMap<String, Sound> all = new HashMap<>();
    private static SoundPool pool;

    static void call(String name, int request, VeinMedia.Args a) {
        String file = a.str();
        if (name.equals("sound.stop")) { stop(file); VeinMedia.reply(request, VeinMedia.DONE, null); return; }
        Sound s = all.get(file);
        boolean first = s == null;
        if (first) all.put(file, s = new Sound(file));
        if (name.equals("sound.play")) {
            float[] how = { between(a.f32(), 0, 1), between(a.f32(), 0.5f, 2) };
            if (s.ready) play(s, how); else s.plays.add(how);
            VeinMedia.reply(request, VeinMedia.DONE, null);
        } else if (s.ready) VeinMedia.reply(request, VeinMedia.DONE, null);
        else s.requests.add(request);
        if (first) load(s);
    }
    private static float between(float x, float a, float b) { return !(x > a) ? a : Math.min(x, b); }

    private static void load(Sound s) {
        if (pool == null) {
            pool = new SoundPool.Builder().setMaxStreams(MOST).setAudioAttributes(KIND).build();
            pool.setOnLoadCompleteListener((p, id, status) -> {
                for (Sound one : new ArrayList<>(all.values())) if (one.id == id && !one.ready) {
                    if (status == 0) ready(one); else failed(one, new IOException("no sound Android can play"));
                }
            });
        }
        VeinMedia.work.execute(() -> {
            try {
                AssetFileDescriptor d = VeinMedia.descriptor(s.file);
                boolean lasts = length(d) > LONG_MS;
                Vein.main.post(() -> {
                    try (AssetFileDescriptor f = d) {
                        if (all.get(s.file) != s) return;
                        s.lasts = lasts;
                        if (lasts) { ready(s); return; }
                        s.id = pool.load(f.getFileDescriptor(), f.getStartOffset(), f.getLength(), 1);
                        if (s.id == 0) failed(s, new IOException("no sound Android can play"));
                    } catch (IOException | RuntimeException e) { failed(s, e); }
                });
            } catch (IOException | RuntimeException e) { Vein.main.post(() -> failed(s, e)); }
        });
    }
    private static int length(AssetFileDescriptor d) {
        MediaMetadataRetriever m = new MediaMetadataRetriever();
        try {
            m.setDataSource(d.getFileDescriptor(), d.getStartOffset(), d.getLength());
            String ms = m.extractMetadata(MediaMetadataRetriever.METADATA_KEY_DURATION);
            return ms == null ? 0 : Integer.parseInt(ms);
        } catch (RuntimeException e) { return 0; } // SoundPool says what it thinks of it
        finally { try { m.release(); } catch (IOException e) { /* it is gone */ } }
    }
    private static void ready(Sound s) {
        s.ready = true;
        for (int r : s.requests) VeinMedia.reply(r, VeinMedia.DONE, null);
        for (float[] how : s.plays) play(s, how);
        s.requests.clear();
        s.plays.clear();
    }
    private static void failed(Sound s, Exception e) {
        if (all.get(s.file) == s) all.remove(s.file);
        if (!s.plays.isEmpty()) VeinMedia.complain("cannot play " + s.file, e);
        for (int r : s.requests) VeinMedia.replyText(r, VeinSystemDisk.outcome(e), VeinMedia.why(e));
        s.requests.clear();
        s.plays.clear();
    }

    private static void play(Sound s, float[] how) {
        if (!s.lasts) {
            int stream = pool.play(s.id, how[0], how[0], 1, 0, how[1]);
            if (stream != 0) s.streams.add(stream);
            if (s.streams.size() > MOST) s.streams.poll();
            return;
        }
        MediaPlayer m = new MediaPlayer();
        try (AssetFileDescriptor d = VeinMedia.descriptor(s.file)) {
            m.setAudioAttributes(KIND);
            m.setDataSource(d.getFileDescriptor(), d.getStartOffset(), d.getLength());
            m.setVolume(how[0], how[0]);
            m.setOnPreparedListener(x -> { x.start(); if (how[1] != 1) x.setPlaybackParams(x.getPlaybackParams().setSpeed(how[1])); });
            m.setOnCompletionListener(x -> end(s, x));
            m.setOnErrorListener((x, what, extra) -> { end(s, x); return true; });
            s.players.add(m);
            if (s.players.size() > MOST) end(s, s.players.peek());
            m.prepareAsync();
        } catch (IOException | RuntimeException e) { end(s, m); VeinMedia.complain("cannot play " + s.file, e); }
    }
    private static void end(Sound s, MediaPlayer m) { s.players.remove(m); m.release(); }

    /** Every play of a file, or of all with "", and what was read of it. */
    private static void stop(String file) {
        for (Sound s : new ArrayList<>(all.values())) {
            if (!file.isEmpty() && !s.file.equals(file)) continue;
            all.remove(s.file);
            for (int stream : s.streams) pool.stop(stream);
            for (MediaPlayer m : new ArrayList<>(s.players)) end(s, m);
            if (s.id != 0) pool.unload(s.id);
            for (int r : s.requests) VeinMedia.reply(r, VeinMedia.CANCELLED, null);
        }
    }
}
