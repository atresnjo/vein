package io.github.atresnjo.vein;

import android.animation.ValueAnimator;
import android.content.Context;
import android.content.res.Configuration;
import android.database.ContentObserver;
import android.graphics.Bitmap;
import android.graphics.Matrix;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.provider.Settings;
import android.view.Choreographer;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewParent;
import java.util.ArrayList;
import java.util.WeakHashMap;
import java.util.function.BiConsumer;

/**
 * What motion and the looks of states make of a view, beside what the core sets: its pose (translation, scale and
 * turns), its opacity, its fill and border while they travel or a state changes them, an outline around it, a
 * picture of it that fades (Reduce Motion), and a view that stays while it leaves. host/android/motion tells it in
 * pixels; every method is for the main thread.
 */
final class VeinMotion {
    private VeinMotion() {}

    /** What host/android/motion hears: 1 a scroll view's place, 2 a drag a drive follows, 3 the user's settings, 4 a
     *  text's own color again. Registered by host/android/motion/drive.blood. */
    static native void heard(int what, int slot, float a, float b, byte[] body);

    /** Told how much of an overlay's backdrop shows, 0 to 1, as a drive of the node of `view` goes (facet 412): the
     *  overlays of host/android/nav set it. */
    static BiConsumer<View, Float> backdrop;

    static final int F_TAP = 1, F_DOUBLE = 2, F_DRAG = 4, F_DRAG_Y = 32, F_MENU = 64, F_PRESS = 128, F_SHADOW = 256;

    /** A look of a state: colors are light and dark, 0 changes nothing; a width or opacity under 0 and a scale of 1 too. */
    static final class Look {
        int bgL, bgD, fgL, fgD, borderL, borderD;
        float width = -1, opacity = -1, scale = 1;
        boolean says() { return (bgL | bgD | fgL | fgD | borderL | borderD) != 0 || width >= 0 || opacity >= 0 || scale != 1; }
    }
    /** An outline: width, color, 0 solid, 1 dashed, 2 dotted, and the gap to the edge, in pixels. */
    static final class Ring {
        float width, gap; int colorL, colorD, line;
        boolean on() { return width > 0; }
    }

    /** What is known of a view. */
    static final class State {
        int slot;
        // From motion, in pixels and degrees.
        float x, y, sx = 1, sy = 1, turn, ox = .5f, oy = .5f, rx, ry, kx, ky;
        boolean back, posed;
        // What lists move it by: a swiped or lifted row, a header that sticks.
        float shiftX, shiftY;
        // Motion's opacity and colors.
        float base = -1, factor = 1;
        int bg, border;
        boolean colored;
        // The node's paint, light and dark.
        int bgL, bgD, hoverL, hoverD, borderL, borderD, flags;
        float borderPx, radiusPx, opacity = 1;
        boolean painted;
        // The looks of states, and what goes on with it.
        Look hovered, pressed, focused, within;
        Ring hoverRing, pressedRing, focusRing, withinRing, outline;
        boolean styled, follow, withinLooks, inside, over, down, keyboard;
        float fade;
        // The look shown, and where a fade to the next one began.
        int lookBg, lookBorder, lookFg;
        float lookWidth = -1, lookAlpha = -1, scale = 1;
        boolean looked;
        ValueAnimator fading;
        GradientDrawable fill, edge, ring;
        Ring ringShown;
        boolean dressed, tinted, listens;
    }
    private static final WeakHashMap<View, State> states = new WeakHashMap<>();

    static State state(View v) {
        State s = states.get(v);
        if (s == null) { s = new State(); states.put(v, s); }
        if (!s.listens) {
            s.listens = true;
            v.addOnLayoutChangeListener((w, l, t, r, b, ol, ot, or, ob) -> {
                State st = states.get(w);
                if (st == null) return;
                if (r - l != or - ol || b - t != ob - ot) place(w, st);
                else placeRing(w, st);
            });
        }
        return s;
    }
    static State find(View v) { return v == null ? null : states.get(v); }
    static boolean dark() {
        Context c = Vein.context != null ? Vein.context : Vein.activity;
        return c != null && (c.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES;
    }
    static int pick(int light, int night) { return dark() ? night : light; }

    // ---- What the host's Blood says

    /** The user's animation speed: 1 as made, 0 for none; -1 before there is a context. */
    private static boolean watching;
    static float scale() {
        Context c = Vein.context != null ? Vein.context : Vein.activity;
        if (c == null) return -1;
        if (!watching) {
            watching = true;
            c.getContentResolver().registerContentObserver(Settings.Global.getUriFor(Settings.Global.ANIMATOR_DURATION_SCALE), false,
                new ContentObserver(Vein.main) { @Override public void onChange(boolean self) { heard(3, 0, 0, 0, null); } });
        }
        return Settings.Global.getFloat(c.getContentResolver(), Settings.Global.ANIMATOR_DURATION_SCALE, 1f);
    }

    /** The slot of a view that has motion, so that `gone` finds it. */
    static void track(View v, int slot) { if (v != null) state(v).slot = slot; }
    /** The slots of the views with motion in `root`, itself included: its node goes. */
    static int[] gone(View root) {
        ArrayList<Integer> all = new ArrayList<>();
        collect(root, all);
        int[] out = new int[all.size()];
        for (int i = 0; i < out.length; i++) out[i] = all.get(i);
        return out;
    }
    private static void collect(View v, ArrayList<Integer> all) {
        State s = states.get(v);
        if (s != null && s.slot != 0) all.add(s.slot);
        ViewGroup g = Vein.inside(v);
        if (g != null && g != Vein.root) for (int i = 0; i < g.getChildCount(); i++) collect(g.getChildAt(i), all);
    }

    /** The pose from motion: moved by x, y pixels, scaled, turned about the point ox, oy of its size, about the axes and
     *  slanted, in degrees. One that hides its back shows nothing while turned away. */
    static void pose(View v, float x, float y, float sx, float sy, float turn, float ox, float oy, float rx, float ry, float kx, float ky, boolean back) {
        if (v == null) return;
        State s = state(v);
        s.x = x; s.y = y; s.sx = sx; s.sy = sy; s.turn = turn; s.ox = ox; s.oy = oy; s.rx = rx; s.ry = ry; s.kx = kx; s.ky = ky; s.back = back;
        s.posed = true;
        place(v, s);
        alphaOf(v, s);
    }
    /** Opacity: the node's own as it travels, and what its presence and drive multiply it by. */
    static void alpha(View v, float base, float factor) {
        if (v == null) return;
        State s = state(v);
        s.base = base; s.factor = factor;
        alphaOf(v, s);
    }
    /** Fill and border as they travel; `on` false gives the node's paint back. */
    static void colors(View v, int bg, int border, boolean on) {
        if (v == null) return;
        State s = state(v);
        s.bg = bg; s.border = border; s.colored = on;
        dress(v, s);
    }
    /** The node's paint, for the looks of its states. */
    static void paint(View v, int bgL, int bgD, int hoverL, int hoverD, int borderL, int borderD, float borderPx, float radiusPx, float opacity, int flags) {
        if (v == null) return;
        State s = state(v);
        s.bgL = bgL; s.bgD = bgD; s.hoverL = hoverL; s.hoverD = hoverD; s.borderL = borderL; s.borderD = borderD;
        s.borderPx = borderPx; s.radiusPx = radiusPx; s.opacity = opacity; s.flags = flags; s.painted = true;
        // The core painted it again, and set its own opacity and drawables.
        s.dressed = false;
        VeinGesture.painted(v, flags);
        refresh(v, false);
        alphaOf(v, s);
    }
    static void backdrop(View v, float share) { if (backdrop != null && v != null) backdrop.accept(v, share); }

    /** Whether it is in a window and seen. */
    static boolean shown(View v) { return v != null && v.isAttachedToWindow() && v.getVisibility() == View.VISIBLE; }
    /** Where it is in the window, in pixels: x, y, width, height. */
    static float[] where(View v) {
        if (v == null) return new float[] {0, 0, 0, 0};
        int[] at = new int[2];
        v.getLocationInWindow(at);
        return new float[] {at[0], at[1], v.getWidth(), v.getHeight()};
    }

    // ---- What the view shows

    /** Translation, scale and turns, with what lists and looks add; a slant through the animation matrix from Android 10. */
    static void place(View v, State s) {
        if (v instanceof Vein.Holder) return; // a part's holder moves itself (A5)
        v.setPivotX(s.ox * v.getWidth());
        v.setPivotY(s.oy * v.getHeight());
        v.setTranslationX(s.x + s.shiftX);
        v.setTranslationY(s.y + s.shiftY);
        v.setScaleX(s.sx * s.scale);
        v.setScaleY(s.sy * s.scale);
        v.setRotation(s.turn);
        v.setRotationX(s.rx);
        v.setRotationY(s.ry);
        if (s.rx != 0 || s.ry != 0) v.setCameraDistance(8 * Math.max(v.getWidth(), v.getHeight()) + 1280 * Vein.density);
        if (Build.VERSION.SDK_INT >= 29) {
            if (s.kx != 0 || s.ky != 0) {
                Matrix m = new Matrix();
                float px = s.ox * v.getWidth(), py = s.oy * v.getHeight();
                m.setSkew((float) Math.tan(Math.toRadians(s.kx)), (float) Math.tan(Math.toRadians(s.ky)), px, py);
                v.setAnimationMatrix(m);
            } else if (v.getAnimationMatrix() != null) v.setAnimationMatrix(null);
        }
        placeRing(v, s);
    }
    /** It is turned away and hides its back. */
    static boolean turnedAway(State s) {
        if (!s.back) return false;
        double c = Math.cos(Math.toRadians(s.rx)) * Math.cos(Math.toRadians(s.ry));
        return c * s.sx * s.sy < 0;
    }
    static void alphaOf(View v, State s) {
        if (v instanceof Vein.Holder) return;
        if (s.base < 0 && s.lookAlpha < 0 && s.factor == 1 && !s.back) return; // the core's own
        float own = s.lookAlpha >= 0 ? s.lookAlpha : s.base >= 0 ? s.base : s.opacity;
        float a = Math.max(0, Math.min(1, own * s.factor));
        v.setAlpha(turnedAway(s) ? 0 : a);
    }
    /** What leaves or hides its back takes no presses. */
    static boolean deaf(View v) {
        State s = states.get(v);
        return (s != null && turnedAway(s)) || lefts.containsKey(v);
    }

    /** Fill and border: of a look, else of motion, else the core's. */
    static void dress(View v, State s) {
        boolean look = s.looked && (s.lookBg != 0 || s.lookBorder != 0 || s.lookWidth >= 0);
        if (!(v instanceof VeinBox) || !s.painted) return;
        if (!look && !s.colored) {
            if (!s.dressed) return;
            s.dressed = false;
            Vein.paint(v, pick(s.bgL, s.bgD), pick(s.hoverL, s.hoverD), pick(s.borderL, s.borderD), s.borderPx, s.radiusPx, s.opacity, s.flags);
            alphaOf(v, s);
            return;
        }
        int bg = s.colored ? s.bg : pick(s.bgL, s.bgD), border = s.colored ? s.border : pick(s.borderL, s.borderD);
        float width = s.borderPx;
        if (look) {
            if (s.lookBg != 0) bg = s.lookBg;
            if (s.lookBorder != 0) border = s.lookBorder;
            if (s.lookWidth >= 0) width = s.lookWidth;
        }
        s.dressed = true;
        if (VeinDrawDecor.dress(v, bg, border, width)) return; // corners, gradients and shadows of its own (A3)
        if (s.fill == null) { s.fill = new GradientDrawable(); s.edge = new GradientDrawable(); }
        s.fill.setColor(bg);
        s.fill.setCornerRadius(s.radiusPx);
        v.setBackground(bg != 0 || (s.flags & F_SHADOW) != 0 ? s.fill : null);
        if (border != 0 && width > 0) {
            s.edge.setColor(0);
            s.edge.setStroke(Math.max(1, Math.round(width)), border);
            s.edge.setCornerRadius(s.radiusPx);
            v.setForeground(s.edge);
        } else v.setForeground(null);
    }

    // ---- Outlines: beside the view, in what it is in, so that its own clipping does not cut them

    static void placeRing(View v, State s) {
        Ring r = s.ringShown;
        ViewParent p = v.getParent();
        if (r == null || !r.on() || !(p instanceof ViewGroup) || v.getVisibility() != View.VISIBLE) {
            if (s.ring != null && p instanceof ViewGroup) ((ViewGroup) p).getOverlay().remove(s.ring);
            return;
        }
        if (s.ring == null) s.ring = new GradientDrawable();
        GradientDrawable d = s.ring;
        float w = r.width, out = r.gap + w / 2;
        int color = pick(r.colorL, r.colorD);
        if (r.line == 0) d.setStroke(Math.max(1, Math.round(w)), color);
        else d.setStroke(Math.max(1, Math.round(w)), color, r.line == 1 ? 3 * w : w, r.line == 1 ? 2 * w : w);
        d.setColor(0);
        d.setCornerRadius(Math.max(0, s.radiusPx + out));
        float sx = v.getScaleX(), sy = v.getScaleY();
        float l = v.getLeft() + v.getTranslationX() + v.getPivotX() * (1 - sx), t = v.getTop() + v.getTranslationY() + v.getPivotY() * (1 - sy);
        d.setBounds(Math.round(l - out), Math.round(t - out), Math.round(l + v.getWidth() * sx + out), Math.round(t + v.getHeight() * sy + out));
        d.setAlpha(Math.round(255 * v.getAlpha()));
        ((ViewGroup) p).getOverlay().remove(d);
        ((ViewGroup) p).getOverlay().add(d);
    }
    static void outline(View v, float width, int colorL, int colorD, int line, float gap) {
        if (v == null) return;
        State s = state(v);
        if (width <= 0) s.outline = null;
        else { Ring r = new Ring(); r.width = width; r.colorL = colorL; r.colorD = colorD; r.line = line; r.gap = gap; s.outline = r; }
        refresh(v, false);
    }

    // ---- The looks of states: hover, press, focus and focus inside (facets 1 and 611)

    static Look look(java.nio.ByteBuffer b) {
        Look l = new Look();
        l.bgL = b.getInt(); l.bgD = b.getInt(); l.fgL = b.getInt(); l.fgD = b.getInt(); l.borderL = b.getInt(); l.borderD = b.getInt();
        l.width = b.getFloat(); l.opacity = b.getFloat(); l.scale = b.getFloat();
        return l;
    }
    static Ring ring(java.nio.ByteBuffer b) {
        Ring r = new Ring();
        r.width = b.getFloat(); r.colorL = b.getInt(); r.colorD = b.getInt(); r.line = b.getInt(); r.gap = b.getFloat();
        return r;
    }
    /** Facet 1: the looks for hover, press and focus, whether they are those of the pressable view above, and how long
     *  a change fades; null bytes for none. */
    static void states(View v, int slot, byte[] bytes) {
        if (v == null) return;
        State s = state(v);
        if (s.slot == 0) s.slot = slot;
        if (bytes == null || bytes.length < 3 * 36 + 8) { s.styled = false; s.hovered = s.pressed = s.focused = null; }
        else {
            java.nio.ByteBuffer b = java.nio.ByteBuffer.wrap(bytes).order(java.nio.ByteOrder.LITTLE_ENDIAN);
            s.hovered = look(b); s.pressed = look(b); s.focused = look(b);
            s.follow = b.getInt() != 0;
            s.fade = b.getFloat();
            s.styled = true;
        }
        VeinGesture.looks(v);
        v.post(() -> refresh(v, false));
    }
    /** Facet 611: the outlines for hover, press, focus and focus inside, and a look for focus inside. */
    static void rings(View v, byte[] bytes) {
        if (v == null) return;
        State s = state(v);
        if (bytes == null || bytes.length < 4 * 20 + 4) { s.hoverRing = s.pressedRing = s.focusRing = s.withinRing = null; s.withinLooks = false; s.within = null; }
        else {
            java.nio.ByteBuffer b = java.nio.ByteBuffer.wrap(bytes).order(java.nio.ByteOrder.LITTLE_ENDIAN);
            s.hoverRing = ring(b); s.pressedRing = ring(b); s.focusRing = ring(b); s.withinRing = ring(b);
            s.withinLooks = b.getInt() != 0;
            s.within = b.remaining() >= 36 ? look(b) : null;
        }
        VeinGesture.looks(v);
        v.post(() -> refresh(v, false));
    }
    static boolean wantsHover(View v) {
        State s = states.get(v);
        if (s == null || s.follow) return false;
        return (s.styled && s.hovered != null && s.hovered.says()) || (s.hoverRing != null && s.hoverRing.on()) || (s.hoverL | s.hoverD) != 0;
    }
    static boolean wantsWithin(View v) {
        State s = states.get(v);
        return s != null && (s.withinLooks || (s.withinRing != null && s.withinRing.on()));
    }
    static boolean pressable(State s) { return s != null && (s.flags & (F_TAP | F_DOUBLE)) != 0; }

    /** The pointer is over it, it is held down, it has the focus by the keyboard, or the focus is inside it. */
    static void over(View v, boolean on) { State s = find(v); if (s != null && s.over != on) { s.over = on; refresh(v, true); } }
    static void down(View v, boolean on) { State s = find(v); if (s != null && s.down != on) { s.down = on; refresh(v, true); } }
    static void keyboard(View v, boolean on) { State s = find(v); if (s != null && s.keyboard != on) { s.keyboard = on; refresh(v, true); } }
    static void inside(View v, boolean on) { State s = find(v); if (s != null && s.inside != on) { s.inside = on; refresh(v, true); } }

    private static Look plain(State s) {
        Look l = new Look();
        l.bgL = s.bgL; l.bgD = s.bgD; l.borderL = s.borderL; l.borderD = s.borderD; l.width = s.borderPx; l.opacity = s.opacity;
        return l;
    }
    private static Look over(Look l, Look x) {
        if (x == null) return l;
        Look o = new Look();
        boolean bg = (x.bgL | x.bgD) != 0, fg = (x.fgL | x.fgD) != 0, border = (x.borderL | x.borderD) != 0;
        o.bgL = bg ? x.bgL : l.bgL; o.bgD = bg ? x.bgD : l.bgD;
        o.fgL = fg ? x.fgL : l.fgL; o.fgD = fg ? x.fgD : l.fgD;
        o.borderL = border ? x.borderL : l.borderL; o.borderD = border ? x.borderD : l.borderD;
        o.width = x.width >= 0 ? x.width : l.width;
        o.opacity = x.opacity >= 0 ? x.opacity : l.opacity;
        o.scale = x.scale != 1 ? x.scale : l.scale;
        return o;
    }
    /** `a` has the states that `s` shows the looks of. */
    private static Look lookOf(State s, State a) {
        Look l = plain(s);
        if ((a.over || (a.down && (s.flags & F_TAP) != 0)) && (s.hoverL | s.hoverD) != 0) { l.bgL = s.hoverL; l.bgD = s.hoverD; }
        if (!s.styled) return l;
        if (a.over) l = over(l, s.hovered);
        if (s.withinLooks && s.inside) l = over(l, s.within);
        if (a.keyboard) l = over(l, s.focused);
        if (a.down) l = over(l, s.pressed);
        return l;
    }
    private static Ring ringOf(State s, State a) {
        if (a != null && a.down && s.pressedRing != null && s.pressedRing.on()) return s.pressedRing;
        if (a != null && a.keyboard && s.focusRing != null && s.focusRing.on()) return s.focusRing;
        if (s.inside && s.withinRing != null && s.withinRing.on()) return s.withinRing;
        if (a != null && a.over && s.hoverRing != null && s.hoverRing.on()) return s.hoverRing;
        return s.outline;
    }
    private static View pressAbove(View v) {
        ViewParent p = v.getParent();
        while (p instanceof View) { if (pressable(states.get(p))) return (View) p; p = p.getParent(); }
        return null;
    }
    /** Shows the look of `v` and of what is in it; `moves` when a state changed, which fades. */
    static void refresh(View v, boolean moves) {
        View above = pressAbove(v);
        refresh(v, above == null ? null : states.get(above), inherited(v), moves && scale() > 0);
    }
    private static int inherited(View v) {
        ViewParent p = v.getParent();
        while (p instanceof View) { State s = states.get(p); if (s != null && s.looked && s.lookFg != 0) return s.lookFg; p = p.getParent(); }
        return 0;
    }
    private static void refresh(View v, State source, int fg, boolean moves) {
        State s = states.get(v);
        State from = source;
        if (s != null && (s.styled || s.painted || s.outline != null || s.hoverRing != null || s.withinLooks)) {
            State a = s.follow ? source : s;
            Look l = a != null ? lookOf(s, a) : plain(s);
            int bg = pick(l.bgL, l.bgD), border = pick(l.borderL, l.borderD), lfg = pick(l.fgL, l.fgD);
            boolean changes = bg != pick(s.bgL, s.bgD) || border != pick(s.borderL, s.borderD) || l.width != s.borderPx || l.opacity != s.opacity || l.scale != 1 || lfg != 0;
            show(v, s, changes, bg, border, l.width, changes ? l.opacity : -1, l.scale, lfg, moves && s.fade > 0 ? s.fade : 0);
            if (lfg != 0) fg = lfg;
            Ring r = ringOf(s, a);
            s.ringShown = r;
            placeRing(v, s);
            if (pressable(s)) from = s;
        }
        tint(v, fg);
        ViewGroup g = v instanceof ViewGroup ? Vein.inside(v) : null;
        if (g != null && g != Vein.root) for (int i = 0; i < g.getChildCount(); i++) refresh(g.getChildAt(i), from, fg, moves);
    }
    private static void show(View v, State s, boolean on, int bg, int border, float width, float alpha, float scale, int fg, float fade) {
        if (s.fading != null) { s.fading.cancel(); s.fading = null; }
        int bg0 = s.looked ? s.lookBg : pick(s.bgL, s.bgD), border0 = s.looked ? s.lookBorder : pick(s.borderL, s.borderD);
        float width0 = s.looked && s.lookWidth >= 0 ? s.lookWidth : s.borderPx, alpha0 = s.looked && s.lookAlpha >= 0 ? s.lookAlpha : (s.base >= 0 ? s.base : s.opacity), scale0 = s.scale;
        s.lookFg = fg;
        if (fade <= 0 || !v.isAttachedToWindow()) { set(v, s, on, bg, border, width, alpha, scale); return; }
        float alpha1 = alpha >= 0 ? alpha : (s.base >= 0 ? s.base : s.opacity);
        ValueAnimator a = ValueAnimator.ofFloat(0, 1);
        a.setDuration(Math.round(fade * 1000));
        a.addUpdateListener(x -> {
            float t = (float) x.getAnimatedValue();
            boolean end = t >= 1;
            set(v, s, on || !end, mixed(bg0, bg, t), mixed(border0, border, t), width0 + (width - width0) * t,
                end ? alpha : alpha0 + (alpha1 - alpha0) * t, scale0 + (scale - scale0) * t);
        });
        s.fading = a;
        a.start();
    }
    private static void set(View v, State s, boolean on, int bg, int border, float width, float alpha, float scale) {
        s.looked = on;
        s.lookBg = on ? bg : 0; s.lookBorder = on ? border : 0; s.lookWidth = on ? width : -1;
        s.lookAlpha = on ? alpha : -1;
        s.scale = scale;
        dress(v, s);
        place(v, s);
        if (s.lookAlpha >= 0 || s.base >= 0 || s.factor != 1) alphaOf(v, s);
        else if (s.painted) v.setAlpha(s.opacity);
    }
    /** `a` to `b` by `t`; what is clear takes the other's color. */
    static int mixed(int a, int b, float t) {
        if (t <= 0) return a;
        if (t >= 1) return b;
        int x = (a >>> 24) == 0 ? b & 0xFFFFFF : a, y = (b >>> 24) == 0 ? a & 0xFFFFFF : b;
        int alpha = Math.round((a >>> 24) + ((b >>> 24) - (a >>> 24)) * t);
        return alpha << 24 | part(x, y, 16, t) << 16 | part(x, y, 8, t) << 8 | part(x, y, 0, t);
    }
    private static int part(int x, int y, int shift, float t) { int p = (x >> shift) & 255, q = (y >> shift) & 255; return Math.round(p + (q - p) * t) & 255; }

    /** The text or symbol of a look's color, or its own again. */
    private static void tint(View v, int fg) {
        VeinImageSymbol.ink(v, fg);
        if (!(v instanceof VeinText)) return;
        State s = fg != 0 ? state(v) : states.get(v);
        if (s == null) return;
        if (fg != 0) { Vein.ink(v, fg); s.tinted = true; return; }
        if (!s.tinted) return;
        s.tinted = false;
        heard(4, ((VeinText) v).slot, 0, 0, null);
    }

    // ---- Reduce Motion: a picture of what it showed fades while the new is there

    static void dissolve(View v, float secs) {
        if (v == null || !(v.getParent() instanceof ViewGroup) || !v.isAttachedToWindow() || v.getWidth() <= 0 || v.getHeight() <= 0) return;
        int w = v.getWidth(), h = v.getHeight();
        if ((long) w * h > 4_000_000L) return;
        Bitmap b;
        try { b = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888); } catch (OutOfMemoryError e) { return; }
        // A picture of A3's may be on the GPU only, which a plain canvas refuses.
        try { v.draw(new VeinDrawEffect.Paper(b)); } catch (RuntimeException e) { b.recycle(); return; }
        ViewGroup p = (ViewGroup) v.getParent();
        BitmapDrawable d = new BitmapDrawable(v.getResources(), b);
        int l = Math.round(v.getLeft() + v.getTranslationX()), t = Math.round(v.getTop() + v.getTranslationY());
        d.setBounds(l, t, l + w, t + h);
        d.setAlpha(Math.round(255 * v.getAlpha()));
        p.getOverlay().add(d);
        final int from = d.getAlpha();
        final long began = System.nanoTime();
        final long lasts = Math.max(1, (long) (secs * 1e9));
        Choreographer.getInstance().postFrameCallback(new Choreographer.FrameCallback() {
            @Override public void doFrame(long nanos) {
                float k = Math.min(1, (System.nanoTime() - began) / (float) lasts);
                d.setAlpha(Math.round(from * (1 - k)));
                if (k < 1) { Choreographer.getInstance().postFrameCallback(this); return; }
                p.getOverlay().remove(d);
                b.recycle();
            }
        });
    }

    // ---- What leaves stays where it was until its exit is over

    private static final class Left { ViewGroup parent; int index; }
    private static final WeakHashMap<View, Left> lefts = new WeakHashMap<>();
    /** The node of `v` goes, and its view leaves by its exit: where it is, before the core takes it out. */
    static boolean leaving(View v) {
        // A part's holder (a page, a sheet, an overlay) leaves by A5's own way out.
        if (v == null || v instanceof Vein.Holder || !(v.getParent() instanceof ViewGroup) || !v.isAttachedToWindow()) return false;
        Left l = new Left();
        l.parent = (ViewGroup) v.getParent();
        l.index = l.parent.indexOfChild(v);
        lefts.put(v, l);
        VeinAccess.leaving(v);
        return true;
    }
    /** After the batch: back where it was, as it was. */
    static void stay(View v) {
        Left l = v == null ? null : lefts.get(v);
        if (l == null || v.getParent() != null) return;
        l.parent.addView(v, Math.max(0, Math.min(l.index, l.parent.getChildCount())));
        if (v.getLayoutParams() instanceof VeinBox.Frame) { VeinBox.Frame f = (VeinBox.Frame) v.getLayoutParams(); VeinBox.place(v, f.l, f.t, f.r, f.b); }
        State s = states.get(v);
        if (s != null) { place(v, s); alphaOf(v, s); }
    }
    /** Its exit is over. */
    static void left(View v) {
        if (v == null) return;
        lefts.remove(v);
        State s = states.get(v);
        if (s != null && s.ring != null && v.getParent() instanceof ViewGroup) ((ViewGroup) v.getParent()).getOverlay().remove(s.ring);
        if (v.getParent() instanceof ViewGroup) ((ViewGroup) v.getParent()).removeView(v);
    }
    /** Whether a point of the window is on a view that leaves. */
    static boolean leavingAt(float x, float y) {
        if (lefts.isEmpty()) return false;
        int[] at = new int[2];
        for (View v : lefts.keySet()) {
            if (v == null || !v.isAttachedToWindow()) continue;
            v.getLocationInWindow(at);
            if (x >= at[0] && y >= at[1] && x < at[0] + v.getWidth() * v.getScaleX() && y < at[1] + v.getHeight() * v.getScaleY()) return true;
        }
        return false;
    }
}
