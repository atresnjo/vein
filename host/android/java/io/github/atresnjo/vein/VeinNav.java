package io.github.atresnjo.vein;

import android.animation.ValueAnimator;
import android.content.Context;
import android.content.res.Configuration;
import android.graphics.Insets;
import android.os.Build;
import android.view.ContextThemeWrapper;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.content.pm.ActivityInfo;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;

/**
 * Navigation, sheets, overlays and menus (host/android/nav): what their classes share, and the static methods the
 * host's Blood calls. Android has no navigation controllers of its own outside Jetpack, so these are Vein's: pages
 * with a top app bar, a navigation bar or rail for tabs, columns, bottom sheets, a layer for overlays, and menus by
 * PopupMenu. Sizes are pixels here; Blood turns points into pixels.
 */
final class VeinNav {
    private VeinNav() {}

    static final int EV_TAP = 2, EV_PICK = 5, EV_CLOSE = 10, EV_CUSTOM = 16;
    static final int ON_NAV_SIZE = 3500, ON_NAV_POP = 3501, ON_NAV_BACK = 3502, ON_NAV_PICK = 3503, ON_NAV_ITEM = 3504,
        ON_NAV_SEARCH = 3505, ON_NAV_SPLIT = 3506, ON_NAV_MOVED = 5600;
    static final int ON_DISMISS = 4, ON_WINDOW = 12, ON_PLACED = 13, ON_EXTENT = 5100;
    static final int ON_SHEET_SIZE = 2500, ON_SHEET_DETENT = 2501, ON_SHEET_ASK = 2502;
    static final int GONE_OUTSIDE = 1, GONE_ESCAPE = 2, GONE_SWIPE = 3;

    // ---- Units, looks, motion

    static int dp(float v) { return Math.round(v * Vein.density); }
    static float points(float px) { return px / Vein.density; }
    static boolean dark() {
        Context c = Vein.context;
        return c != null && VeinSystemApp.dark(c, (c.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES);
    }
    static int pick(int light, int dark) { return dark() ? dark : light; }
    /** Material 3's baseline colors, light and dark, as the core's system colors are (host/android/color.blood). */
    static int surface() { return pick(0xFFFEF7FF, 0xFF141218); }
    static int surfaceLow() { return pick(0xFFF7F2FA, 0xFF1D1B20); }
    static int surfaceMid() { return pick(0xFFF3EDF7, 0xFF211F26); }
    static int surfaceHigh() { return pick(0xFFECE6F0, 0xFF2B2930); }
    static int onSurface() { return pick(0xFF1D1B20, 0xFFE6E0E9); }
    static int onSurfaceVariant() { return pick(0xFF49454F, 0xFFCAC4D0); }
    static int primary() { return pick(0xFF6750A4, 0xFFD0BCFF); }
    static int secondaryContainer() { return pick(0xFFE8DEF8, 0xFF4A4458); }
    static int onSecondaryContainer() { return pick(0xFF1D192B, 0xFFE8DEF8); }
    static int outlineVariant() { return pick(0xFFCAC4D0, 0xFF49454F); }
    static int error() { return pick(0xFFB3261E, 0xFFF2B8B5); }
    static int onError() { return pick(0xFFFFFFFF, 0xFF601410); }
    static final int SCRIM = 0x52000000;
    /** A color pair of the app, or `fallback` when it gave none (0 is clear, as Blood resolves an unset color). */
    static int color(int light, int dark, int fallback) { int c = pick(light, dark); return c == 0 ? fallback : c; }

    /** A context in the system's look for light or dark: the activity's theme is the dark Material one. */
    static Context themed() {
        return new ContextThemeWrapper(Vein.context, dark() ? android.R.style.Theme_DeviceDefault_NoActionBar : android.R.style.Theme_DeviceDefault_Light_NoActionBar);
    }
    static int popupTheme() { return dark() ? android.R.style.Theme_DeviceDefault : android.R.style.Theme_DeviceDefault_Light; }
    /** Animations are off: Remove animations, or a scale of 0 in the developer options. */
    static boolean calm() { return !ValueAnimator.areAnimatorsEnabled(); }
    static boolean rtl(View v) { return v.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL; }
    /** Material's emphasized curve, for what comes and goes. */
    static final android.view.animation.Interpolator EMPHASIZED = new android.view.animation.PathInterpolator(0.2f, 0f, 0f, 1f);
    static final android.view.animation.Interpolator DECELERATE = new android.view.animation.PathInterpolator(0.05f, 0.7f, 0.1f, 1f);
    static final android.view.animation.Interpolator ACCELERATE = new android.view.animation.PathInterpolator(0.3f, 0f, 0.8f, 0.15f);

    // ---- Events

    /** EV_CUSTOM of the node whose view `node` is (a holder's inside counts); nothing once it is no node's. */
    static void emit(View node, int code, float b, byte[] body) { Vein.event(node, EV_CUSTOM, code, b, body); }
    /** After what runs now: never in the middle of a layout pass or an operation. */
    static void later(Runnable r) { Vein.main.post(r); }
    static void emitLater(View node, int code, float b, byte[] body) { later(() -> emit(node, code, b, body)); }
    static void tell(int kind, View node) { Vein.event(node, kind, 0, 0, null); }
    static byte[] floats(float... all) {
        ByteBuffer b = ByteBuffer.allocate(all.length * 4).order(ByteOrder.LITTLE_ENDIAN);
        for (float f : all) b.putFloat(f);
        return b.array();
    }
    static byte[] word(int n) { return ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN).putInt(n).array(); }

    // ---- Where things are

    /** The safe area of the window in pixels, left, top, right, bottom: the system's bars, the cutout, and at the
     *  bottom the keyboard when it is higher. As VeinActivity tells Blood. */
    static int[] windowSafe() {
        int[] out = new int[4];
        View root = Vein.root;
        WindowInsets in = root == null ? null : root.getRootWindowInsets();
        if (in == null) return out;
        if (Build.VERSION.SDK_INT >= 30) {
            Insets bars = in.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            Insets keys = in.getInsets(WindowInsets.Type.ime());
            out[0] = bars.left; out[1] = bars.top; out[2] = bars.right; out[3] = Math.max(bars.bottom, keys.bottom);
        } else {
            @SuppressWarnings("deprecation") int l = in.getSystemWindowInsetLeft(), t = in.getSystemWindowInsetTop(), r = in.getSystemWindowInsetRight(), b = in.getSystemWindowInsetBottom();
            out[0] = l; out[1] = t; out[2] = r; out[3] = b;
            if (in.getDisplayCutout() != null) {
                out[0] = Math.max(out[0], in.getDisplayCutout().getSafeInsetLeft()); out[1] = Math.max(out[1], in.getDisplayCutout().getSafeInsetTop());
                out[2] = Math.max(out[2], in.getDisplayCutout().getSafeInsetRight()); out[3] = Math.max(out[3], in.getDisplayCutout().getSafeInsetBottom());
            }
        }
        out[3] += Vein.above;
        return out;
    }
    /** The system's bars and the cutout at the bottom, without the keyboard: what a bar at the bottom stands on. */
    static int barsBottom() {
        View root = Vein.root;
        WindowInsets in = root == null ? null : root.getRootWindowInsets();
        if (in == null) return 0;
        if (Build.VERSION.SDK_INT >= 30) return in.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout()).bottom;
        @SuppressWarnings("deprecation") int b = in.getStableInsetBottom();
        return b;
    }
    /** How high the keyboard reaches over the window's bottom, in pixels. */
    static int keyboard() {
        View root = Vein.root;
        WindowInsets in = root == null ? null : root.getRootWindowInsets();
        if (in == null || Build.VERSION.SDK_INT < 30) return 0;
        return in.getInsets(WindowInsets.Type.ime()).bottom;
    }
    static int windowW() { return Vein.root == null ? 0 : Vein.root.getWidth(); }
    static int windowH() { return Vein.root == null ? 0 : Vein.root.getHeight(); }

    /** Where `v` is laid out in the window, without what moves it for the moment (translations): x and y in pixels. */
    static void laidAt(View v, int[] out) {
        int x = 0, y = 0;
        View at = v;
        ViewParent top = Vein.root == null ? null : Vein.root.getParent();
        while (at != null) {
            x += at.getLeft(); y += at.getTop();
            ViewParent p = at.getParent();
            if (p == top || !(p instanceof View)) break;
            View up = (View) p;
            x -= up.getScrollX(); y -= up.getScrollY();
            at = up;
        }
        out[0] = x; out[1] = y;
    }
    /** Where `v` is seen in `in`, translations and scrolling counted. */
    static void seenIn(View v, View in, int[] out) {
        int[] a = new int[2], b = new int[2];
        v.getLocationInWindow(a);
        in.getLocationInWindow(b);
        out[0] = a[0] - b[0]; out[1] = a[1] - b[1];
    }
    /** The safe area of `v` in pixels from its edges: that of the room it is in, or of the window, and the bars of what
     *  holds it there. */
    static int[] safeOf(View v) {
        int[] at = new int[2];
        laidAt(v, at);
        int w = v.getWidth(), h = v.getHeight();
        int[] s;
        VeinNavRoom room = null;
        for (ViewParent p = v.getParent(); p instanceof View; p = p.getParent()) {
            if (p instanceof VeinNavRoom) { room = (VeinNavRoom) p; break; }
            // In what scrolls it is no edge of the window: the page around it leaves the safe area's room already.
            if (p instanceof VeinScroll) return new int[4];
        }
        int ox, oy, ow, oh;
        if (room != null) {
            int[] r = new int[2];
            laidAt(room, r);
            s = room.safe.clone();
            ox = r[0]; oy = r[1]; ow = room.getWidth(); oh = room.getHeight();
        } else {
            s = windowSafe();
            ox = 0; oy = 0; ow = windowW(); oh = windowH();
        }
        return new int[] {
            Math.max(0, ox + s[0] - at[0]), Math.max(0, oy + s[1] - at[1]),
            Math.max(0, at[0] + w - (ox + ow - s[2])), Math.max(0, at[1] + h - (oy + oh - s[3])),
        };
    }
    /** Measures and places a view at once. */
    static void place(View v, int l, int t, int r, int b) {
        int w = Math.max(0, r - l), h = Math.max(0, b - t);
        if (v.getMeasuredWidth() != w || v.getMeasuredHeight() != h || v.isLayoutRequested())
            v.measure(View.MeasureSpec.makeMeasureSpec(w, View.MeasureSpec.EXACTLY), View.MeasureSpec.makeMeasureSpec(h, View.MeasureSpec.EXACTLY));
        v.layout(l, t, l + w, t + h);
    }

    // ---- What holds rooms, and the round after Blood answered

    /** A stack, tabs, columns: they place their rooms and say what of them their bars cover. */
    interface Owner {
        void arrange();
        /** Pixels from the room's edges that the owner's bars cover: left, top, right, bottom. */
        int[] covers(VeinNavRoom r);
        /** Whether it can still go back, and goes when `act`. */
        boolean back(boolean act);
    }
    static final ArrayList<java.lang.ref.WeakReference<Owner>> owners = new ArrayList<>();
    static void own(Owner o) { owners.add(new java.lang.ref.WeakReference<>(o)); }
    static ArrayList<Owner> allOwners() {
        ArrayList<Owner> out = new ArrayList<>();
        for (int i = owners.size() - 1; i >= 0; i--) { Owner o = owners.get(i).get(); if (o == null) owners.remove(i); }
        for (java.lang.ref.WeakReference<Owner> w : owners) { Owner o = w.get(); if (o != null) out.add(o); }
        return out;
    }

    private static boolean queued;
    /** Something rooms depend on moved: they are placed and told once, after what runs now. */
    static void changed() {
        if (queued) return;
        queued = true;
        later(VeinNav::settle);
    }
    /** A room that has another size gives those in it another one, and so on. */
    static void settle() {
        queued = false;
        for (int round = 0; round < 6; round++) {
            boolean told = false;
            for (Owner o : allOwners()) {
                View v = (View) o;
                if (v.getWindowToken() == null) continue;
                o.arrange();
            }
            for (Owner o : allOwners()) {
                View v = (View) o;
                if (v.getWindowToken() == null) continue;
                ViewGroup g = o instanceof VeinNavStack ? ((VeinNavStack) o).pages : o instanceof VeinNavTabs ? ((VeinNavTabs) o).rooms : o instanceof VeinNavSplit ? ((VeinNavSplit) o).columns : null;
                if (g == null) continue;
                for (int i = 0; i < g.getChildCount(); i++) if (g.getChildAt(i) instanceof VeinNavRoom) told |= ((VeinNavRoom) g.getChildAt(i)).report(o);
            }
            if (!told) break;
        }
        VeinNavBack.update();
        screen();
    }

    // ---- The top page's wishes: the status bar and the rotation

    private static int shownStatus = 0, shownOrient = 0;
    /** The page in front decides the status bar's look and the rotation, when it says something. */
    static void screen() {
        if (Vein.activity == null) return;
        VeinNavPage front = VeinNavBack.frontPage();
        int status = front == null ? 0 : (front.flags >> 12) & 3, orient = front == null ? 0 : front.orient;
        if (status != shownStatus) {
            shownStatus = status;
            if (Build.VERSION.SDK_INT >= 30) {
                WindowInsetsController c = Vein.activity.getWindow().getInsetsController();
                if (c != null) {
                    int light = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS;
                    if (status == 3) c.hide(WindowInsets.Type.statusBars()); else c.show(WindowInsets.Type.statusBars());
                    boolean dark = status == 1 || (status == 0 && dark());
                    c.setSystemBarsAppearance(dark ? 0 : light, light);
                }
            } else {
                View d = Vein.activity.getWindow().getDecorView();
                @SuppressWarnings("deprecation") int f = d.getSystemUiVisibility();
                boolean dark = status == 1 || (status == 0 && dark());
                @SuppressWarnings("deprecation") int light = View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR, hide = View.SYSTEM_UI_FLAG_FULLSCREEN;
                f = dark ? f & ~light : f | light;
                f = status == 3 ? f | hide : f & ~hide;
                setUi(d, f);
            }
        }
        if (orient != shownOrient) {
            shownOrient = orient;
            int o = ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED;
            boolean up = (orient & 3) != 0, side = (orient & 12) != 0;
            if (up && side) o = ActivityInfo.SCREEN_ORIENTATION_FULL_USER;
            else if (up) o = (orient & 3) == 3 ? ActivityInfo.SCREEN_ORIENTATION_USER_PORTRAIT : (orient & 2) != 0 ? ActivityInfo.SCREEN_ORIENTATION_REVERSE_PORTRAIT : ActivityInfo.SCREEN_ORIENTATION_PORTRAIT;
            else if (side) o = (orient & 12) == 12 ? ActivityInfo.SCREEN_ORIENTATION_USER_LANDSCAPE : (orient & 4) != 0 ? ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE : ActivityInfo.SCREEN_ORIENTATION_REVERSE_LANDSCAPE;
            Vein.activity.setRequestedOrientation(o);
        }
    }
    @SuppressWarnings("deprecation") private static void setUi(View d, int f) { d.setSystemUiVisibility(f); }

    // ---- What the host's Blood calls (host/android/nav)

    static View stack(int slot) { return new VeinNavStack(Vein.context, slot); }
    static void stackSet(View v, int flags, int depth, int tintL, int tintD) { if (v instanceof VeinNavStack) ((VeinNavStack) v).set(flags, depth, tintL, tintD); }
    static View page(int slot) { return new VeinNavPage(Vein.context, slot); }
    static void pageSet(View v, int index, int flags, int bgL, int bgD, int fgL, int fgD, int tintL, int tintD, String title, String back, int orient) {
        if (v instanceof VeinNavPage) ((VeinNavPage) v).set(index, flags, new int[] {bgL, bgD, fgL, fgD, tintL, tintD}, title, back, orient);
    }
    static View tabs(int slot) { return new VeinNavTabs(Vein.context, slot); }
    static void tabsSet(View v, int at, int flags, int tintL, int tintD) { if (v instanceof VeinNavTabs) ((VeinNavTabs) v).set(at, flags, tintL, tintD); }
    static View tab(int slot) { return new VeinNavTab(Vein.context, slot); }
    static void tabSet(View v, int index, int flags, String title, String symbol, String badge) { if (v instanceof VeinNavTab) ((VeinNavTab) v).set(index, flags, title, symbol, badge); }
    static View split(int slot) { return new VeinNavSplit(Vein.context, slot); }
    static void splitSet(View v, int flags, int front, float[] widths) { if (v instanceof VeinNavSplit) ((VeinNavSplit) v).set(flags, front, widths); }
    static View column(int slot) { return new VeinNavColumn(Vein.context, slot); }
    static void columnSet(View v, int index) { if (v instanceof VeinNavColumn) ((VeinNavColumn) v).set(index); }
    static View toolbar(int slot) { return new VeinNavToolbar(Vein.context, slot); }
    static View item(int slot) { return new VeinNavItem(Vein.context, slot); }
    static void itemSet(View v, int index, int kind, int place, int flags, int value, String title, String badge, String hint, byte[] entries, String titles) {
        if (v instanceof VeinNavItem) ((VeinNavItem) v).set(index, kind, place, flags, value, title, badge, hint, entries, titles);
    }
    /** A component of this part went with its node. */
    static void gone(View v) {
        if (v instanceof VeinNavStack) ((VeinNavStack) v).gone();
        else if (v instanceof VeinNavRoom) ((VeinNavRoom) v).gone = true;
        else if (v instanceof VeinNavItem) ((VeinNavItem) v).gone();
        else if (v instanceof VeinNavToolbar) { ((VeinNavToolbar) v).gone = true; VeinNavToolbar.dirty(v); }
        changed();
    }
    /** Facet 460: the shared element `key` of its page, or none. */
    static void shared(View v, String key) { if (v != null) { if (key == null) VeinNavStack.keys.remove(v); else VeinNavStack.keys.put(v, key); } }

    static View sheet(int slot) { return VeinSheet.make(slot); }
    static void sheetSet(View v, byte[] facet) { if (v instanceof VeinSheet) ((VeinSheet) v).set(facet); }
    static View overlay(int slot, View anchor) { return VeinNavOverlay.make(slot, anchor); }
    static void overlaySet(View v, int anchor, int side, int align, float gap, float margin, int flags, int shadeL, int shadeD) {
        if (v instanceof VeinNavOverlay) ((VeinNavOverlay) v).set(anchor, side, align, gap, margin, flags, shadeL, shadeD);
    }
    static void carry(View v, boolean on) { VeinNavOverlay.carry(v, on); }
    static View window(int slot) { return VeinNavWindow.make(slot); }
    static void windowSet(View v, String title, int flags) { if (v instanceof VeinNavWindow) ((VeinNavWindow) v).set(title, flags); }
    static View menuItem(int slot, View owner) { return VeinMenu.item(slot, owner); }
    static void menuTitle(View v, String title) { if (v instanceof VeinMenuItem) ((VeinMenuItem) v).title = title; }
    static View command(int slot) { return VeinMenu.command(slot); }
    static void commandSet(View v, String title, String data) { if (v instanceof VeinMenuItem) VeinMenu.commandSet((VeinMenuItem) v, title, data); }
    static View share(int slot) { return new VeinNavShare(Vein.context, slot); }
    static void shareSet(View v, int flags, int tintL, int tintD, String title, String text, String url) { if (v instanceof VeinNavShare) ((VeinNavShare) v).set(flags, tintL, tintD, title, text, url); }
    static long shareSize(String title) { return VeinNavShare.size(title); }

    /** Facet 410: the node's size across (`wide` 1) or down (0) whenever it changes; -1 stops. */
    static void extent(View v, int slot, int wide) {
        if (v == null) return;
        Object had = v.getTag(R_EXTENT);
        if (had instanceof View.OnLayoutChangeListener) v.removeOnLayoutChangeListener((View.OnLayoutChangeListener) had);
        v.setTag(R_EXTENT, null);
        if (wide < 0) return;
        final float[] told = {-1};
        View.OnLayoutChangeListener l = (x, a, b, c, d, oa, ob, oc, od) -> {
            float now = points(wide == 1 ? c - a : d - b);
            if (Math.abs(now - told[0]) < 0.5f) return;
            told[0] = now;
            emitLater(v, ON_EXTENT, now, null);
        };
        v.setTag(R_EXTENT, l);
        v.addOnLayoutChangeListener(l);
        if (v.getWidth() > 0 || v.getHeight() > 0) l.onLayoutChange(v, v.getLeft(), v.getTop(), v.getRight(), v.getBottom(), 0, 0, 0, 0);
    }
    /** A tag no other part uses: keys of tags are ids of resources, and this one is not a resource of the app. */
    static final int R_EXTENT = 0x7f5e0410;

    /** Facet 420: 0 as the app runs, 1 from the left, 2 from the right. */
    static void direction(View v, int dir) {
        if (v == null) return;
        v.setLayoutDirection(dir == 2 ? View.LAYOUT_DIRECTION_RTL : dir == 1 ? View.LAYOUT_DIRECTION_LTR : View.LAYOUT_DIRECTION_INHERIT);
        changed();
    }
    /** Facet 231's `secret`: the window is left out of screenshots and of screen sharing. */
    static void secret(boolean on) {
        if (Vein.activity == null) return;
        if (on) Vein.activity.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        else Vein.activity.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_SECURE);
    }

    /** A batch is applied: owners settle, bars take their items. */
    static void committed() {
        VeinNavLayer.ensure();
        for (Owner o : allOwners()) if (o instanceof VeinNavStack) ((VeinNavStack) o).settle(); else if (o instanceof VeinNavTabs) ((VeinNavTabs) o).settle(); else if (o instanceof VeinNavSplit) ((VeinNavSplit) o).settle();
        VeinNavToolbar.settleAll();
        changed();
    }
    /** The back gesture or key, asked by the host's Blood: true when something here took it. */
    static boolean back() { return VeinNavBack.take(); }
}
