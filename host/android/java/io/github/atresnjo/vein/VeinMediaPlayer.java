package io.github.atresnjo.vein;

import android.app.Activity;
import android.app.Dialog;
import android.app.PictureInPictureParams;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.res.AssetFileDescriptor;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.SurfaceTexture;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.media.MediaPlayer;
import android.net.Uri;
import android.os.Build;
import android.util.Rational;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.TextureView;
import android.view.ViewGroup;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.FrameLayout;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.SeekBar;
import android.widget.TextView;
import java.io.IOException;
import java.io.InputStream;
import java.util.Locale;

/**
 * native/media.blood's `video` and `audio`: Android's MediaPlayer, drawing on a TextureView, with a poster until the
 * first picture. Android has no player controls of its own to put over a video, so `controls` are made of the system's
 * buttons and seek bar; they also open it full screen and in the floating window (picture in picture), which on
 * Android is the whole activity, made small: the video fills it while it floats.
 */
final class VeinMediaPlayer extends VeinMedia.Box implements VeinLife.Life {
    static final int P_PAUSED = 1, P_MUTED = 2, P_REPEAT = 4, P_CONTROLS = 8, P_FLOATING = 16, P_BACKGROUND = 32;

    private final boolean picture;
    private MediaPlayer player;
    private TextureView texture;
    private Surface surface;
    private ImageView cover;
    private Controls controls;
    private String url = "", poster = "";
    private int flags = P_PAUSED, fit, every = 250;
    private float volume = 1, rate = 1;
    private boolean loaded, playing, waits, preparing;
    private int videoW, videoH;
    private AudioFocusRequest focus;
    private Dialog full;
    /** While it floats: the view over the activity that shows the picture. */
    private FrameLayout stage;
    private boolean floats;
    private final Runnable tick = this::tick;

    /** The player that floats when the user leaves the app. */
    private static VeinMediaPlayer floater;

    VeinMediaPlayer(Context c, int slot, boolean picture) {
        super(c, slot);
        this.picture = picture;
        if (picture) {
            setBackgroundColor(0xFF000000);
            texture = new TextureView(c);
            texture.setSurfaceTextureListener(new TextureView.SurfaceTextureListener() {
                @Override public void onSurfaceTextureAvailable(SurfaceTexture s, int w, int h) { surface = new Surface(s); if (full == null && stage == null && player != null) player.setSurface(surface); fit(); }
                @Override public void onSurfaceTextureSizeChanged(SurfaceTexture s, int w, int h) { fit(); }
                @Override public boolean onSurfaceTextureDestroyed(SurfaceTexture s) {
                    if (player != null && full == null && stage == null) player.setSurface(null);
                    if (surface != null) surface.release();
                    surface = null;
                    return true;
                }
                @Override public void onSurfaceTextureUpdated(SurfaceTexture s) {}
            });
            addView(texture);
            cover = new ImageView(c);
            addView(cover);
            setOnClickListener(v -> { if (controls != null) controls.toggle(); });
            setClickable(false);
        }
        VeinLife.on(this);
    }

    // ---- Arguments

    @Override public void set(VeinMedia.Args a) {
        String key = a.str(), u = a.str(), p = a.str();
        int f = a.u32();
        float vol = a.f32(), r = a.f32();
        int fi = a.u32(), ev = a.u32();
        VeinMedia.keep(key, this);
        int was = flags;
        float rateWas = rate;
        flags = f;
        volume = vol;
        rate = r > 0 ? r : 1;
        boolean fresh = !u.equals(url);
        if (fresh) load(u);
        if (picture && !p.equals(poster)) cover(p);
        if (fi != fit) { fit = fi; fit(); }
        loudness();
        if (picture) controls((f & P_CONTROLS) != 0);
        if (ev != every || fresh) { every = ev; ticking(); }
        boolean paused = (f & P_PAUSED) != 0;
        if (loaded && (fresh || paused != ((was & P_PAUSED) != 0) || rate != rateWas)) { if (paused) pause(false); else play(false); }
        floating();
        background();
        if (controls != null) controls.show();
    }

    private void load(String u) {
        url = u;
        release();
        loaded = false;
        playing = false;
        videoW = videoH = 0;
        if (cover != null) cover.setVisibility(VISIBLE);
        if (u.isEmpty()) return;
        MediaPlayer m = new MediaPlayer();
        player = m;
        m.setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA)
            .setContentType(picture ? AudioAttributes.CONTENT_TYPE_MOVIE : AudioAttributes.CONTENT_TYPE_MUSIC).build());
        m.setOnPreparedListener(x -> { if (x == player) prepared(); });
        m.setOnCompletionListener(x -> { if (x == player) ended(); });
        m.setOnErrorListener((x, what, extra) -> {
            if (x != player) return true;
            preparing = false;
            say(VeinMedia.ON_MEDIA_FAIL, 0, "it cannot be played (" + what + ", " + extra + ")");
            state(false, true);
            return true;
        });
        m.setOnInfoListener((x, what, extra) -> {
            if (x != player) return false;
            if (what == MediaPlayer.MEDIA_INFO_BUFFERING_START) waiting(true);
            else if (what == MediaPlayer.MEDIA_INFO_BUFFERING_END) waiting(false);
            else if (what == MediaPlayer.MEDIA_INFO_VIDEO_RENDERING_START && cover != null) cover.setVisibility(INVISIBLE);
            return false;
        });
        m.setOnVideoSizeChangedListener((x, w, h) -> { videoW = w; videoH = h; fit(); });
        try {
            String at = VeinMedia.url(u);
            if (at == null) throw new IOException("outside the app's folders: " + u);
            if (at.startsWith("file:") || at.startsWith("content:")) {
                try (AssetFileDescriptor fd = VeinMedia.descriptor(at.startsWith("file:/") && u.startsWith("file:") ? Uri.parse(u).getPath() : u)) { m.setDataSource(fd.getFileDescriptor(), fd.getStartOffset(), fd.getLength()); }
            } else m.setDataSource(getContext(), Uri.parse(at));
            if (surface != null) m.setSurface(surface);
            preparing = true;
            m.prepareAsync();
        } catch (IOException | RuntimeException e) {
            say(VeinMedia.ON_MEDIA_FAIL, 0, VeinMedia.why(e));
        }
    }

    private void prepared() {
        preparing = false;
        loaded = true;
        videoW = player.getVideoWidth();
        videoH = player.getVideoHeight();
        if (cover != null && videoW > 0) cover.setVisibility(INVISIBLE);
        fit();
        emit(VeinMedia.ON_PLAY_LOAD, duration(), new VeinMedia.Out().f32(videoW).f32(videoH).done());
        loudness();
        if ((flags & P_PAUSED) == 0) play(false);
        if (controls != null) controls.show();
    }

    private float duration() { int d = player == null || !loaded ? -1 : player.getDuration(); return d > 0 ? d / 1000f : 0; }

    private void loudness() {
        if (player == null) return;
        float v = (flags & P_MUTED) != 0 ? 0 : Math.max(0, Math.min(1, volume));
        player.setVolume(v, v);
    }

    // ---- Playing

    /** `byUser`: the controls, the floating window or the system did it, and the app hears it. */
    private void play(boolean byUser) {
        if (player == null || !loaded) return;
        if ((flags & P_MUTED) == 0 && !takeFocus()) { state(false, true); return; }
        try {
            player.start();
            if (rate != 1 || player.getPlaybackParams().getSpeed() != rate) player.setPlaybackParams(player.getPlaybackParams().setSpeed(rate));
        } catch (IllegalStateException e) { VeinMedia.complain("play", e); }
        state(true, byUser);
    }
    private void pause(boolean byUser) {
        if (player == null || !loaded) return;
        try { if (player.isPlaying()) player.pause(); } catch (IllegalStateException e) { VeinMedia.complain("pause", e); }
        state(false, byUser);
    }
    private void state(boolean now, boolean tell) {
        boolean was = playing;
        playing = now;
        if (was != now && tell) emit(VeinMedia.ON_PLAY_STATE, now ? 1 : 0, null);
        ticking();
        background();
        floating();
        if (controls != null) controls.show();
    }
    private void ended() {
        emit(VeinMedia.ON_PLAY_END, 0, null);
        if ((flags & P_REPEAT) != 0 && player != null) { player.seekTo(0); play(false); return; }
        state(false, (flags & P_PAUSED) == 0);
    }
    private void waiting(boolean now) {
        if (now == waits) return;
        waits = now;
        emit(VeinMedia.ON_PLAY_WAIT, now ? 1 : 0, null);
    }

    private void ticking() {
        removeCallbacks(tick);
        if (playing && every > 0 && !over) postDelayed(tick, every);
    }
    private void tick() {
        if (player == null || !loaded || over) return;
        emit(VeinMedia.ON_PLAY_TIME, player.getCurrentPosition() / 1000f, new VeinMedia.Out().f32(duration()).done());
        if (controls != null) controls.time();
        ticking();
    }

    /** Sound of its own while it plays; another app's sound, or a call, pauses it. */
    private boolean takeFocus() {
        AudioManager m = (AudioManager) getContext().getSystemService(Context.AUDIO_SERVICE);
        if (m == null) return true;
        if (focus == null) {
            focus = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).build())
                .setOnAudioFocusChangeListener(change -> {
                    if (change == AudioManager.AUDIOFOCUS_LOSS || change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT) pause(true);
                    else if (change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK && player != null) player.setVolume(0.2f * volume, 0.2f * volume);
                    else if (change == AudioManager.AUDIOFOCUS_GAIN) loudness();
                }, Vein.main)
                .build();
        }
        return m.requestAudioFocus(focus) != AudioManager.AUDIOFOCUS_REQUEST_FAILED;
    }
    private void dropFocus() {
        AudioManager m = (AudioManager) getContext().getSystemService(Context.AUDIO_SERVICE);
        if (m != null && focus != null) m.abandonAudioFocusRequest(focus);
    }

    // ---- The background

    /** The app went to the background, or came back: without `background` it stops, unless it floats. */
    @Override public void life(boolean front) {
        if (over || front || floats) return;
        if ((flags & P_BACKGROUND) == 0 && playing) pause(true);
    }
    /** A player with `background` that plays keeps the app alive with a service and its notification, from while it is in front. */
    private void background() {
        boolean plays = !over && playing, behind = plays && (flags & P_BACKGROUND) != 0;
        VeinMediaService.keep(this, behind ? VeinMediaService.PLAY : 0);
        VeinLife.hold(this, behind || plays && floats);
    }

    // ---- The poster and the fit

    private void cover(String p) {
        poster = p;
        cover.setImageDrawable(null);
        if (p.isEmpty()) return;
        VeinMedia.work.execute(() -> {
            Bitmap b = null;
            try (InputStream in = VeinMedia.open(p)) { b = BitmapFactory.decodeStream(in); } catch (IOException | RuntimeException e) { VeinMedia.complain("poster", e); }
            Bitmap got = b;
            Vein.main.post(() -> { if (p.equals(poster) && !over) cover.setImageBitmap(got); });
        });
    }

    /** 0 the whole picture, 1 the box filled and the edges cut, 2 stretched. */
    private void fit() {
        if (cover != null) cover.setScaleType(fit == 1 ? ImageView.ScaleType.CENTER_CROP : fit == 2 ? ImageView.ScaleType.FIT_XY : ImageView.ScaleType.FIT_CENTER);
        if (texture != null) fitInto(texture);
        if (stage != null && stage.getChildCount() > 0 && stage.getChildAt(0) instanceof TextureView) fitInto((TextureView) stage.getChildAt(0));
        if (full != null && controls != null && controls.fullTexture != null) fitInto(controls.fullTexture);
    }
    private void fitInto(TextureView t) {
        int w = t.getWidth(), h = t.getHeight();
        Matrix m = new Matrix();
        if (w > 0 && h > 0 && videoW > 0 && videoH > 0 && fit != 2) {
            float s = fit == 1 ? Math.max((float) w / videoW, (float) h / videoH) : Math.min((float) w / videoW, (float) h / videoH);
            m.setScale(videoW * s / w, videoH * s / h, w / 2f, h / 2f);
        }
        t.setTransform(m);
    }

    // ---- Controls

    private void controls(boolean want) {
        if (want && controls == null) { controls = new Controls(getContext()); addView(controls); setClickable(true); controls.show(); }
        else if (!want && controls != null) { removeView(controls); controls = null; setClickable(false); if (full != null) full.dismiss(); }
    }

    /** A circle with what a button does in it, drawn: Android has no pictures of its own for full screen and floating. */
    private static final class Mark extends Drawable {
        final int what; // 0 full screen, 1 floating, 2 back from full screen
        final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        Mark(int what) { this.what = what; p.setColor(0xFFFFFFFF); p.setStyle(Paint.Style.STROKE); p.setStrokeCap(Paint.Cap.ROUND); }
        @Override public void draw(Canvas c) {
            Rect b = getBounds();
            float s = Math.min(b.width(), b.height()), x = b.centerX() - s * 0.3f, y = b.centerY() - s * 0.3f, w = s * 0.6f, k = w * 0.32f;
            p.setStrokeWidth(Math.max(2, s / 14));
            if (what == 1) {
                p.setStyle(Paint.Style.STROKE);
                c.drawRect(x, y + w * 0.1f, x + w, y + w * 0.9f, p);
                p.setStyle(Paint.Style.FILL);
                c.drawRect(x + w * 0.5f, y + w * 0.5f, x + w * 0.9f, y + w * 0.8f, p);
                p.setStyle(Paint.Style.STROKE);
                return;
            }
            float in = what == 2 ? k : 0;
            float[][] corners = { { x, y, 1, 1 }, { x + w, y, -1, 1 }, { x, y + w, 1, -1 }, { x + w, y + w, -1, -1 } };
            for (float[] q : corners) {
                float cx = q[0] + q[2] * in, cy = q[1] + q[3] * in, dx = what == 2 ? -q[2] : q[2], dy = what == 2 ? -q[3] : q[3];
                c.drawLine(cx, cy, cx + dx * k, cy, p);
                c.drawLine(cx, cy, cx, cy + dy * k, p);
            }
        }
        @Override public void setAlpha(int a) { p.setAlpha(a); }
        @Override public void setColorFilter(ColorFilter f) { p.setColorFilter(f); }
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    }

    /** Play and pause, where it is, how long it is, a seek bar, full screen and floating, over the picture's bottom. */
    private final class Controls extends LinearLayout {
        final ImageButton play, big, small;
        final TextView at;
        final SeekBar seek;
        boolean dragging;
        TextureView fullTexture;
        // They stay for who hears them read: TalkBack takes longer, and finds nothing that is hidden.
        final Runnable hide = () -> { if (playing && !dragging && !VeinAccess.on()) animate().alpha(0).setDuration(250).withEndAction(() -> setVisibility(INVISIBLE)).start(); };

        Controls(Context c) {
            super(c);
            float d = VeinMedia.density();
            setOrientation(HORIZONTAL);
            setGravity(Gravity.CENTER_VERTICAL);
            int pad = Math.round(8 * d);
            setPadding(pad, pad * 2, pad, pad);
            setBackground(new GradientDrawable(GradientDrawable.Orientation.BOTTOM_TOP, new int[] { 0xA0000000, 0x00000000 }));
            play = button(c, d);
            play.setOnClickListener(v -> { if (playing) pause(true); else play(true); show(); });
            addView(play);
            at = new TextView(c);
            at.setTextColor(0xFFFFFFFF);
            at.setTextSize(12);
            at.setPadding(pad, 0, pad, 0);
            addView(at);
            seek = new SeekBar(c);
            seek.setMax(1000);
            seek.setContentDescription(VeinAccessWords.word(VeinAccessWords.POSITION));
            seek.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
                @Override public void onProgressChanged(SeekBar s, int n, boolean user) { if (user) { seekTo(n / 1000f * duration()); time(); } }
                @Override public void onStartTrackingTouch(SeekBar s) { dragging = true; show(); }
                @Override public void onStopTrackingTouch(SeekBar s) { dragging = false; show(); }
            });
            addView(seek, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
            small = button(c, d);
            small.setImageDrawable(new Mark(1));
            small.setContentDescription(VeinAccessWords.word(VeinAccessWords.PICTURE_IN_PICTURE));
            small.setOnClickListener(v -> enterFloat());
            addView(small);
            big = button(c, d);
            big.setImageDrawable(new Mark(0));
            big.setOnClickListener(v -> { if (full == null) openFull(); else full.dismiss(); });
            addView(big);
        }
        private ImageButton button(Context c, float d) {
            ImageButton b = new ImageButton(c);
            b.setBackground(null);
            b.setColorFilter(0xFFFFFFFF);
            int n = Math.round(40 * d);
            b.setLayoutParams(new LinearLayout.LayoutParams(n, n));
            b.setScaleType(ImageView.ScaleType.CENTER_INSIDE);
            return b;
        }
        /** It sits at the bottom of whatever holds it. */
        @Override protected void onAttachedToWindow() {
            super.onAttachedToWindow();
            ViewGroup.LayoutParams p = getLayoutParams();
            if (p instanceof FrameLayout.LayoutParams) { ((FrameLayout.LayoutParams) p).gravity = Gravity.BOTTOM; p.height = ViewGroup.LayoutParams.WRAP_CONTENT; }
        }
        void show() {
            play.setImageResource(playing ? android.R.drawable.ic_media_pause : android.R.drawable.ic_media_play);
            play.setContentDescription(VeinAccessWords.word(playing ? VeinAccessWords.PAUSE : VeinAccessWords.PLAY));
            small.setVisibility((flags & P_FLOATING) != 0 && canFloat() ? VISIBLE : GONE);
            big.setImageDrawable(new Mark(full == null ? 0 : 2));
            big.setContentDescription(VeinAccessWords.word(full == null ? VeinAccessWords.FULL_SCREEN : VeinAccessWords.LEAVE_FULL_SCREEN));
            time();
            animate().cancel();
            setVisibility(VISIBLE);
            setAlpha(1);
            removeCallbacks(hide);
            postDelayed(hide, 3000);
        }
        void toggle() { if (getVisibility() == VISIBLE && getAlpha() > 0.5f) { removeCallbacks(hide); hide.run(); } else show(); }
        void time() {
            float d = duration(), now = player != null && loaded ? player.getCurrentPosition() / 1000f : 0;
            at.setText(clock(now) + " / " + clock(d));
            if (!dragging) seek.setProgress(d > 0 ? Math.round(now / d * 1000) : 0);
        }
    }
    private static String clock(float secs) {
        int s = Math.max(0, Math.round(secs));
        return s >= 3600 ? String.format(Locale.ROOT, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60) : String.format(Locale.ROOT, "%d:%02d", s / 60, s % 60);
    }
    private void seekTo(float secs) {
        if (player == null || !loaded) return;
        int ms = Math.round(Math.max(0, secs) * 1000);
        player.seekTo(ms, MediaPlayer.SEEK_CLOSEST);
    }

    /** A press on the picture only brings the controls: nothing to say while they are there. */
    @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo n) {
        super.onInitializeAccessibilityNodeInfo(n);
        if (controls == null || !isClickable()) return;
        if (controls.getVisibility() == VISIBLE) {
            n.setClickable(false);
            n.removeAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_CLICK);
        } else if (n.getContentDescription() == null) n.setContentDescription(VeinAccessWords.word(VeinAccessWords.SHOW_CONTROLS));
    }

    // ---- Full screen

    /** The picture and the controls in a window of their own, over everything; the back gesture or the button closes it. */
    private void openFull() {
        if (controls == null || Vein.activity == null) return;
        FrameLayout box = new FrameLayout(getContext()) {
            @Override public boolean onInterceptTouchEvent(MotionEvent e) { if (e.getAction() == MotionEvent.ACTION_DOWN && controls != null) controls.show(); return false; }
        };
        TextureView t = new TextureView(getContext());
        controls.fullTexture = t;
        t.setSurfaceTextureListener(new TextureView.SurfaceTextureListener() {
            Surface s;
            @Override public void onSurfaceTextureAvailable(SurfaceTexture st, int w, int h) { s = new Surface(st); if (player != null) player.setSurface(s); fitInto(t); }
            @Override public void onSurfaceTextureSizeChanged(SurfaceTexture st, int w, int h) { fitInto(t); }
            @Override public boolean onSurfaceTextureDestroyed(SurfaceTexture st) { if (player != null) player.setSurface(surface); if (s != null) s.release(); return true; }
            @Override public void onSurfaceTextureUpdated(SurfaceTexture st) {}
        });
        box.addView(t);
        removeView(controls);
        box.addView(controls, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.BOTTOM));
        full = VeinMedia.fullScreen(box, () -> {
            full = null;
            if (controls != null) {
                controls.fullTexture = null;
                box.removeView(controls);
                if (!over) addView(controls);
                controls.show();
            }
            if (player != null) player.setSurface(surface);
        });
        controls.show();
    }

    // ---- Floating: picture in picture

    private boolean canFloat() {
        return picture && Vein.activity != null && Vein.activity.getPackageManager().hasSystemFeature(PackageManager.FEATURE_PICTURE_IN_PICTURE);
    }
    private PictureInPictureParams.Builder params() {
        PictureInPictureParams.Builder b = new PictureInPictureParams.Builder();
        if (videoW > 0 && videoH > 0) {
            float r = (float) videoW / videoH;
            // Android takes only ratios between 1:2.39 and 2.39:1.
            if (r > 2.39f) b.setAspectRatio(new Rational(239, 100)); else if (r < 1 / 2.39f) b.setAspectRatio(new Rational(100, 239)); else b.setAspectRatio(new Rational(videoW, videoH));
        }
        Rect hint = new Rect();
        if (getGlobalVisibleRect(hint)) b.setSourceRectHint(hint);
        b.setActions(java.util.Collections.singletonList(toggle()));
        return b;
    }
    /** The floating window's button: pause while it plays, play while it does not. */
    private android.app.RemoteAction toggle() {
        Context c = Vein.context;
        if (!heard) {
            heard = true;
            android.content.IntentFilter f = new android.content.IntentFilter(TOGGLE);
            android.content.BroadcastReceiver r = new android.content.BroadcastReceiver() {
                @Override public void onReceive(Context x, Intent i) { VeinMediaPlayer p = floater; if (p != null) { if (p.playing) p.pause(true); else p.play(true); } }
            };
            if (Build.VERSION.SDK_INT >= 33) c.registerReceiver(r, f, Context.RECEIVER_NOT_EXPORTED); else c.registerReceiver(r, f);
        }
        android.app.PendingIntent go = android.app.PendingIntent.getBroadcast(c, 0, new Intent(TOGGLE).setPackage(c.getPackageName()),
            android.app.PendingIntent.FLAG_IMMUTABLE | android.app.PendingIntent.FLAG_UPDATE_CURRENT);
        String title = playing ? "Pause" : "Play";
        android.graphics.drawable.Icon icon = android.graphics.drawable.Icon.createWithResource("android", playing ? android.R.drawable.ic_media_pause : android.R.drawable.ic_media_play);
        return new android.app.RemoteAction(icon, title, title, go);
    }
    private static final String TOGGLE = "io.github.atresnjo.vein.FLOAT_TOGGLE";
    private static boolean heard;
    /** With `floating` and while it plays, it floats by itself when the user leaves the app (Android 12 and later). */
    private void floating() {
        if (!canFloat()) return;
        // While it floats it stays the one that floats, paused or not, and its button follows.
        boolean wants = !over && (flags & P_FLOATING) != 0 && playing || floats;
        if (wants) floater = this; else if (floater == this) floater = null;
        try {
            if (Build.VERSION.SDK_INT >= 31) Vein.activity.setPictureInPictureParams(floater == null ? new PictureInPictureParams.Builder().setAutoEnterEnabled(false).build() : floater.params().setAutoEnterEnabled(floater.playing).build());
            else if (floats) Vein.activity.setPictureInPictureParams(params().build());
        } catch (RuntimeException e) { VeinMedia.complain("floating", e); }
    }
    private void enterFloat() {
        if (!canFloat() || (flags & P_FLOATING) == 0) return;
        if (full != null) full.dismiss();
        floater = this;
        try { if (Vein.activity.enterPictureInPictureMode(params().build())) showFloat(true); }
        catch (RuntimeException e) { VeinMedia.complain("float", e); }
    }
    /** Back from the floating window: the activity comes to the front again. */
    private void leaveFloat() {
        Activity a = Vein.activity;
        if (a == null || !a.isInPictureInPictureMode()) return;
        a.startActivity(new Intent(a, a.getClass()).addFlags(Intent.FLAG_ACTIVITY_REORDER_TO_FRONT | Intent.FLAG_ACTIVITY_SINGLE_TOP));
    }
    /** After the window has told every view: the picture's stage is a child of the window's view, which is telling
     *  its children as this hears it, and taking one from it then leaves a hole that it tells next. */
    @Override protected void onConfigurationChanged(Configuration c) {
        super.onConfigurationChanged(c);
        post(this::followFloat);
    }
    private void followFloat() {
        Activity a = Vein.activity;
        if (a == null) return;
        boolean now = a.isInPictureInPictureMode();
        if (now && !floats && floater == this) showFloat(true);
        else if (!now && floats) showFloat(false);
    }
    /** While the activity floats only the picture shows, over all of it. */
    private void showFloat(boolean on) {
        if (on == floats) return;
        floats = on;
        ViewGroup decor = Vein.activity == null ? null : (ViewGroup) Vein.activity.getWindow().getDecorView();
        if (on && decor != null) {
            stage = new FrameLayout(getContext());
            stage.setBackgroundColor(0xFF000000);
            TextureView t = new TextureView(getContext());
            t.setSurfaceTextureListener(new TextureView.SurfaceTextureListener() {
                Surface s;
                @Override public void onSurfaceTextureAvailable(SurfaceTexture st, int w, int h) { s = new Surface(st); if (player != null) player.setSurface(s); fitInto(t); }
                @Override public void onSurfaceTextureSizeChanged(SurfaceTexture st, int w, int h) { fitInto(t); }
                @Override public boolean onSurfaceTextureDestroyed(SurfaceTexture st) { if (s != null) s.release(); return true; }
                @Override public void onSurfaceTextureUpdated(SurfaceTexture st) {}
            });
            stage.addView(t, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            decor.addView(stage, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        } else if (stage != null) {
            // The picture goes back before the stage goes, which takes its surface along: a player left with that
            // one shows nothing more.
            FrameLayout was = stage;
            stage = null;
            if (player != null) player.setSurface(full != null ? null : surface);
            if (was.getParent() instanceof ViewGroup) ((ViewGroup) was.getParent()).removeView(was);
        }
        background();
        floating();
        emit(VeinMedia.ON_PLAY_FLOAT, on ? 1 : 0, null);
        if (!on) life(VeinLife.front);
    }
    /** The activity floats, or no longer does. When the user closed the window it is in the background by now, and its views do not hear of it. */
    static void floated(boolean on) { if (!on && !VeinLife.front && floater != null) floater.showFloat(false); }

    // ---- Commands and the end

    @Override public void doing(int op, VeinMedia.Args a, int request) {
        if (op == 1) seekTo(a.f32());
        else if (op == 2) { if (a.bool()) enterFloat(); else leaveFloat(); }
        else { VeinMedia.reply(request, VeinMedia.UNSUPPORTED, null); return; }
        VeinMedia.reply(request, VeinMedia.DONE, null);
    }

    private void release() {
        removeCallbacks(tick);
        if (player == null) return;
        MediaPlayer m = player;
        player = null;
        try { m.reset(); } catch (IllegalStateException e) { VeinMedia.complain("reset", e); }
        m.release();
        dropFocus();
    }

    @Override public void gone() {
        removeCallbacks(tick);
        if (controls != null) controls.removeCallbacks(controls.hide);
        if (full != null) full.dismiss();
        if (floats) showFloat(false);
        if (floater == this) { floater = null; floating(); }
        release();
        playing = false;
        background();
    }
}
