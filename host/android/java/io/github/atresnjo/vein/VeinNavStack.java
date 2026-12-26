package io.github.atresnjo.vein;

import android.animation.Animator;
import android.animation.AnimatorListenerAdapter;
import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Rect;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.view.ViewTreeObserver;
import java.util.ArrayList;
import java.util.Map;
import java.util.WeakHashMap;

/**
 * A stack of pages (`navstack`) of which the top one shows, under Material's top app bar, with a bottom bar when the
 * page has a toolbar. The pages below keep their views and where they are scrolled to, hidden. A page Blood takes away
 * stays until it has moved out of sight. Going back is the app's: the back button, gesture and key report it, and the
 * app takes the page away.
 */
final class VeinNavStack extends ViewGroup implements Vein.Holder, VeinNav.Owner {
    /** Facet 460: views and their keys of shared elements. */
    static final WeakHashMap<View, String> keys = new WeakHashMap<>();
    static final int POP_ON_BACK = 1, POP_ON_SWIPE = 2;

    final int slot;
    final Pages pages;
    final VeinNavBar.Top bar;
    final VeinNavBar.Row bottom;
    int flags, depth, tintL, tintD;
    VeinNavPage top, parting, in, out;
    boolean gone;
    private boolean backwards, previewing, barShown, bottomShown, scrolled, dirty;
    private ValueAnimator run;
    private final ViewTreeObserver.OnScrollChangedListener scrolls = this::scrolledNow;

    VeinNavStack(Context c, int slot) {
        super(c);
        this.slot = slot;
        pages = new Pages(c);
        bar = new VeinNavBar.Top(c, this);
        bottom = new VeinNavBar.Row(c);
        addView(pages);
        addView(bottom);
        addView(bar);
        bottom.setVisibility(GONE);
        setClipChildren(true);
        VeinNav.own(this);
    }

    @Override public ViewGroup inside() { return pages; }
    @Override public void frame(int l, int t, int r, int b) { VeinBox.place(this, l, t, r, b); }

    void set(int flags, int depth, int tintL, int tintD) {
        this.flags = flags; this.depth = depth; this.tintL = tintL; this.tintD = tintD;
        barChanged();
    }
    void barChanged() { dirty = true; VeinNav.changed(); }
    void gone() {
        gone = true;
        finish();
        getViewTreeObserver().removeOnScrollChangedListener(scrolls);
    }

    // ---- Layout

    @Override protected void onMeasure(int w, int h) {
        setMeasuredDimension(MeasureSpec.getSize(w), MeasureSpec.getSize(h));
    }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) { lay(); }
    private int bottomH = 0;
    private void lay() {
        int w = getWidth(), h = getHeight();
        int[] s = VeinNav.safeOf(this);
        VeinNav.place(pages, 0, 0, w, h);
        barShown = top != null && top.bar() != VeinNavPage.NO_BAR;
        bar.inset = s[1];
        bar.setVisibility(barShown ? VISIBLE : GONE);
        if (barShown) VeinNav.place(bar, 0, 0, w, bar.height());
        bottom.setVisibility(bottomShown ? VISIBLE : GONE);
        bottomH = bottomShown ? VeinNav.dp(80) + Math.min(s[3], VeinNav.barsBottom()) : 0;
        if (bottomShown) VeinNav.place(bottom, 0, h - bottomH, w, h);
    }
    @Override protected void onAttachedToWindow() { super.onAttachedToWindow(); getViewTreeObserver().addOnScrollChangedListener(scrolls); VeinNav.changed(); }
    @Override protected void onDetachedFromWindow() { getViewTreeObserver().removeOnScrollChangedListener(scrolls); super.onDetachedFromWindow(); }

    @Override public void arrange() {
        int[] s = VeinNav.safeOf(this);
        if (s[1] != bar.inset || dirty) { refreshBars(); }
        lay();
    }
    @Override public int[] covers(VeinNavRoom r) { return new int[] {0, barShown ? bar.height() : 0, 0, bottomShown ? bottomH : 0}; }
    boolean hidesTabs() { return top != null && (top.flags & VeinNavPage.HIDES_TABS) != 0 && !gone; }

    // ---- Its bars

    private void scrolledNow() {
        if (top == null) return;
        boolean now = top.scrolled();
        if (now == scrolled) return;
        scrolled = now;
        refreshBars();
    }
    void refreshBars() {
        dirty = false;
        if (top == null) return;
        ArrayList<VeinNavItem> up = new ArrayList<>(), down = new ArrayList<>();
        top.items(up, down);
        top.refollow();
        bar.show(top, up, sorted().size() > 1, scrolled);
        boolean had = bottomShown;
        bottomShown = !down.isEmpty();
        if (bottomShown) {
            bottom.setBackgroundColor(VeinNav.surfaceMid());
            bottom.show(down, VeinNav.color(top.colors[4], top.colors[5], VeinNav.color(tintL, tintD, VeinNav.onSurfaceVariant())), Math.min(VeinNav.safeOf(this)[3], VeinNav.barsBottom()));
        }
        if (had != bottomShown) VeinNav.changed();
        lay();
    }

    // ---- Pages

    ArrayList<VeinNavPage> sorted() {
        ArrayList<VeinNavPage> all = new ArrayList<>();
        for (int i = 0; i < pages.getChildCount(); i++) {
            View k = pages.getChildAt(i);
            if (k instanceof VeinNavPage && !((VeinNavPage) k).gone) all.add((VeinNavPage) k);
        }
        all.sort((a, b) -> Integer.compare(a.index, b.index));
        return all;
    }
    VeinNavPage below() { ArrayList<VeinNavPage> all = sorted(); return all.size() > 1 ? all.get(all.size() - 2) : null; }

    /** After a batch: the top page shows, and moves in when it is another than before. */
    void settle() {
        if (gone) return;
        ArrayList<VeinNavPage> all = sorted();
        VeinNavPage to = all.isEmpty() ? null : all.get(all.size() - 1), was = parting != null ? parting : top;
        if (to == was) {
            for (VeinNavPage p : all) p.show(p == top || p == in || p == out);
            if (dirty) refreshBars();
            return;
        }
        finish();
        parting = null;
        top = to;
        boolean left = was != null && (was.gone || was.getParent() == null || pages.indexOfChild(was) < 0);
        boolean back = left || (was != null && to != null && to.index < was.index);
        for (VeinNavPage p : all) if (p != to && p != was) p.show(false);
        if (to != null) to.show(true);
        int how = to == null || was == null ? VeinNavPage.M_NONE : back ? was.move() : to.move();
        if (!isShown() || getWindowToken() == null || getWidth() <= 0) how = VeinNavPage.M_NONE;
        moved(to, 0, false);
        if (!left) moved(was, 0, true);
        scrolled = false;
        refreshBars();
        if (how == VeinNavPage.M_NONE || to == null || was == null || VeinNav.calm() && !previewing) {
            in = to; out = was;
            finish();
        } else if (!previewing && VeinDrawEffect.passes(back ? was : to, !back, null)) {
            // It comes or goes through a shader of its own (facet 601), which has a picture of how it was.
            in = to; out = was;
            finish();
        } else begin(to, was, back, how);
        VeinNav.changed();
    }

    private static float clamp(float x) { return Math.max(0f, Math.min(1f, x)); }

    private void begin(VeinNavPage to, VeinNavPage was, boolean back, int how) {
        in = to; out = was; backwards = back;
        VeinNavPage upper = back ? was : to, lower = back ? to : was;
        upper.setTranslationZ(1);
        lower.setTranslationZ(0);
        final Rect from = how == VeinNavPage.M_SHARED ? shared(upper, lower) : null;
        if (how == VeinNavPage.M_SHARED && from == null) how = VeinNavPage.M_FADE;
        final int kind = previewing && back ? -1 : how;
        previewing = false;
        final float w = getWidth() * (VeinNav.rtl(this) ? -1 : 1), d = VeinNav.dp(30) * Math.signum(w == 0 ? 1 : w);
        final float tx0 = upper.getTranslationX();
        final int fullW = getWidth(), fullH = getHeight();
        run = ValueAnimator.ofFloat(0f, 1f);
        run.setDuration(kind == VeinNavPage.M_SLIDE ? 350 : kind == VeinNavPage.M_SHARED ? 400 : kind == -1 ? 200 : back ? 250 : 300);
        run.setInterpolator(kind == -1 ? VeinNav.ACCELERATE : VeinNav.EMPHASIZED);
        run.addUpdateListener(a -> {
            float e = (float) a.getAnimatedValue();
            switch (kind) {
                case -1: // the rest of the back gesture's preview: the page shrinks on and fades
                    was.setAlpha(1 - e);
                    was.setTranslationX(tx0 + e * d);
                    break;
                case VeinNavPage.M_SLIDE:
                    if (!back) { to.setTranslationX((1 - e) * w); was.setTranslationX(-e * w / 3); }
                    else { was.setTranslationX(tx0 + e * (w - tx0)); to.setTranslationX(-(1 - e) * w / 3); }
                    break;
                case VeinNavPage.M_FADE:
                    to.setAlpha(e); was.setAlpha(1 - e);
                    break;
                case VeinNavPage.M_SHARED: {
                    float k = back ? 1 - e : e;
                    upper.setClipBounds(new Rect(Math.round(from.left * (1 - k)), Math.round(from.top * (1 - k)),
                        Math.round(from.right + (fullW - from.right) * k), Math.round(from.bottom + (fullH - from.bottom) * k)));
                    upper.setAlpha(clamp(k / 0.3f));
                    break;
                }
                default: // Android's shared axis: the one slides out and fades, the other slides in and comes
                    if (!back) { to.setTranslationX((1 - e) * d); to.setAlpha(clamp((e - 0.3f) / 0.7f)); was.setTranslationX(-e * d); was.setAlpha(1 - clamp(e / 0.35f)); }
                    else { was.setTranslationX(tx0 + e * d); was.setAlpha(1 - clamp(e / 0.35f)); to.setTranslationX(-(1 - e) * d); to.setAlpha(clamp((e - 0.3f) / 0.7f)); }
            }
            pages.invalidate();
        });
        run.addListener(new AnimatorListenerAdapter() {
            boolean done;
            @Override public void onAnimationEnd(Animator a) { if (!done) { done = true; finish(); } }
            @Override public void onAnimationCancel(Animator a) { onAnimationEnd(a); }
        });
        run.start();
    }
    /** The element of the lower page with the key of one of the upper page's, where it is in the stack. */
    private Rect shared(VeinNavPage upper, VeinNavPage lower) {
        ArrayList<String> wanted = new ArrayList<>();
        for (Map.Entry<View, String> e : keys.entrySet()) if (within(e.getKey(), upper)) wanted.add(e.getValue());
        for (String k : wanted) for (Map.Entry<View, String> e : keys.entrySet()) {
            View v = e.getKey();
            if (!k.equals(e.getValue()) || !within(v, lower) || v.getWidth() <= 0) continue;
            int[] at = new int[2];
            VeinNav.seenIn(v, lower, at);
            return new Rect(at[0], at[1], at[0] + v.getWidth(), at[1] + v.getHeight());
        }
        return null;
    }
    private static boolean within(View v, View root) {
        for (ViewParent p = v.getParent(); p != null; p = p.getParent()) if (p == root) return true;
        return false;
    }
    /** Both are where they belong, and what Blood took away goes. */
    void finish() {
        ValueAnimator a = run;
        run = null;
        if (a != null) a.cancel();
        VeinNavPage came = in, went = out;
        in = null; out = null;
        previewing = false;
        if (came == null && went == null) return;
        if (came != null) came.rest();
        boolean left = false;
        if (went != null) {
            went.rest();
            // Taken away during its way out: ViewGroup keeps the parent of a view in transition, so ask the children.
            if (went.getParent() == null || pages.indexOfChild(went) < 0) { pages.endViewTransition(went); left = true; }
            else if (went != top) went.show(false);
        }
        pages.invalidate();
        moved(came, 1, false);
        if (!left && went != null && !went.gone) moved(went, 1, true);
    }
    private static void moved(VeinNavPage p, float state, boolean leaving) {
        if (p == null || p.gone) return;
        VeinNav.emitLater(p, VeinNav.ON_NAV_MOVED, state, VeinNav.word(leaving ? 1 : 0));
    }

    // ---- Going back

    /** The back button of the bar: as the back gesture. */
    void backPressed() { back(true); }
    @Override public boolean back(boolean act) {
        int n = sorted().size();
        if (gone || n < 2 || !isShown()) return false;
        if (act) {
            if ((flags & POP_ON_BACK) != 0) VeinNav.emit(this, VeinNav.ON_NAV_POP, n - 1, null);
            else VeinNav.emit(this, VeinNav.ON_NAV_BACK, 0, null);
        }
        return true;
    }
    /** Android 14's back gesture shows what it would do: the top page shrinks toward the finger over the one below. */
    boolean previewStart() {
        VeinNavPage t = top, b = below();
        if (t == null || b == null || (flags & (POP_ON_BACK | POP_ON_SWIPE)) != (POP_ON_BACK | POP_ON_SWIPE)) return false;
        finish();
        previewing = true;
        b.show(true);
        b.setTranslationZ(0);
        t.setTranslationZ(1);
        return true;
    }
    void preview(float p, boolean fromLeft) {
        VeinNavPage t = top;
        if (!previewing || t == null) return;
        float s = 1 - 0.1f * p;
        t.setScaleX(s); t.setScaleY(s);
        t.setTranslationX((fromLeft ? 1 : -1) * Math.max(0, getWidth() / 20f - VeinNav.dp(8)) * p);
    }
    void previewCancel() {
        VeinNavPage t = top, b = below();
        if (!previewing) return;
        previewing = false;
        if (t != null) t.animate().scaleX(1).scaleY(1).translationX(0).setDuration(200).setInterpolator(VeinNav.DECELERATE).withEndAction(() -> {
            if (b != null && b != top && run == null) b.show(false);
            t.setTranslationZ(0);
        }).start();
    }
    boolean previewing() { return previewing; }

    /** Holds the pages, each where the stack is; one Blood takes away stays for its way out. */
    final class Pages extends ViewGroup {
        Pages(Context c) { super(c); setClipChildren(true); }
        @Override protected void onMeasure(int w, int h) { setMeasuredDimension(MeasureSpec.getSize(w), MeasureSpec.getSize(h)); }
        @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {
            for (int i = 0; i < getChildCount(); i++) VeinNav.place(getChildAt(i), 0, 0, r - l, b - t);
        }
        @Override public void removeView(View v) {
            VeinNavStack s = VeinNavStack.this;
            if (v instanceof VeinNavPage && !Vein.known(v) && v == s.top && !s.gone && s.isShown() && getWindowToken() != null) {
                startViewTransition(v);
                super.removeView(v);
                s.parting = (VeinNavPage) v;
                return;
            }
            super.removeView(v);
        }
        @Override public void onViewAdded(View v) { super.onViewAdded(v); if (v instanceof VeinNavPage) ((VeinNavPage) v).show(false); VeinNav.changed(); }
    }
}
