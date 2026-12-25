package io.github.atresnjo.vein;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.accessibility.AccessibilityNodeInfo;
import java.util.ArrayList;

/**
 * Tabs (`navtabs`): Material's navigation bar at the bottom of a phone, a navigation rail at the side where there are
 * 600 dp across. Every tab keeps its content; the chosen one shows. A press asks the app, whose `at` chooses.
 */
final class VeinNavTabs extends ViewGroup implements Vein.Holder, VeinNav.Owner {
    static final int SIDEBAR = 1, MINIMIZE = 2;
    final int slot;
    final Rooms rooms;
    private final Bar bar;
    int at, flags, tintL, tintD;
    private VeinNavTab shown;
    private boolean rail, hidden;
    private int barSize;

    VeinNavTabs(Context c, int slot) {
        super(c);
        this.slot = slot;
        rooms = new Rooms(c);
        bar = new Bar(c);
        addView(rooms);
        addView(bar);
        setClipChildren(true);
        VeinNav.own(this);
    }
    @Override public ViewGroup inside() { return rooms; }
    @Override public void frame(int l, int t, int r, int b) { VeinBox.place(this, l, t, r, b); }

    void set(int at, int flags, int tintL, int tintD) {
        this.at = at; this.flags = flags; this.tintL = tintL; this.tintD = tintD;
        bar.invalidate();
        VeinAccessParts.changed(bar);
        VeinNav.changed();
    }
    void invalidateBar() { bar.invalidate(); VeinAccessParts.changed(bar); }

    ArrayList<VeinNavTab> sorted() {
        ArrayList<VeinNavTab> all = new ArrayList<>();
        for (int i = 0; i < rooms.getChildCount(); i++) {
            View k = rooms.getChildAt(i);
            if (k instanceof VeinNavTab && !((VeinNavTab) k).gone) all.add((VeinNavTab) k);
        }
        all.sort((a, b) -> Integer.compare(a.index, b.index));
        return all;
    }

    // ---- Layout

    @Override protected void onMeasure(int w, int h) { setMeasuredDimension(MeasureSpec.getSize(w), MeasureSpec.getSize(h)); }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) { lay(); }
    private void lay() {
        int w = getWidth(), h = getHeight();
        int[] s = VeinNav.safeOf(this);
        rail = w >= VeinNav.dp(600);
        boolean right = VeinNav.rtl(this);
        hidden = shown != null && hides(shown);
        VeinNav.place(rooms, 0, 0, w, h);
        bar.setVisibility(hidden ? GONE : VISIBLE);
        bar.insets = s;
        s[3] = Math.min(s[3], VeinNav.barsBottom());
        if (rail) {
            barSize = VeinNav.dp(80) + (right ? s[2] : s[0]);
            if (right) VeinNav.place(bar, w - barSize, 0, w, h); else VeinNav.place(bar, 0, 0, barSize, h);
        } else {
            // It stands on the navigation bar; the keyboard goes over it.
            barSize = VeinNav.dp(80) + Math.min(s[3], VeinNav.barsBottom());
            VeinNav.place(bar, 0, h - barSize, w, h);
        }
        bar.invalidate();
    }
    /** A page on top in the chosen tab that wants no tabs. */
    private static boolean hides(View v) {
        if (v instanceof VeinNavStack) return ((VeinNavStack) v).hidesTabs();
        if (!(v instanceof ViewGroup) || v.getVisibility() != VISIBLE) return false;
        ViewGroup g = (ViewGroup) v;
        for (int i = 0; i < g.getChildCount(); i++) if (hides(g.getChildAt(i))) return true;
        return false;
    }
    @Override public void arrange() { lay(); }
    @Override public int[] covers(VeinNavRoom r) {
        if (hidden) return new int[4];
        if (!rail) return new int[] {0, 0, 0, barSize};
        return VeinNav.rtl(this) ? new int[] {0, 0, barSize, 0} : new int[] {barSize, 0, 0, 0};
    }

    /** After a batch: the chosen tab shows; one that comes fades through the one that goes. */
    void settle() {
        ArrayList<VeinNavTab> all = sorted();
        VeinNavTab now = at < all.size() ? all.get(at) : null;
        if (now == shown) { for (VeinNavTab t : all) t.show(t == shown); bar.invalidate(); return; }
        VeinNavTab was = shown;
        shown = now;
        for (VeinNavTab t : all) if (t != now && t != was) t.show(false);
        if (now != null) {
            now.show(true);
            if (was != null && !VeinNav.calm() && isShown()) {
                now.setAlpha(0); now.setScaleX(0.92f); now.setScaleY(0.92f);
                now.animate().alpha(1).scaleX(1).scaleY(1).setStartDelay(90).setDuration(210).setInterpolator(VeinNav.DECELERATE).start();
            }
        }
        if (was != null && was != now && !was.gone) {
            if (VeinNav.calm() || !isShown()) was.show(false);
            else was.animate().alpha(0).setStartDelay(0).setDuration(90).withEndAction(() -> { if (was != shown) was.show(false); was.setAlpha(1); }).start();
        }
        bar.invalidate();
        VeinAccessParts.changed(bar);
        VeinNav.changed();
    }

    // ---- Going back and choosing

    /** Android's way: back from another tab goes to the first. */
    @Override public boolean back(boolean act) {
        if (at == 0 || sorted().size() < 2 || !isShown()) return false;
        if (act) VeinNav.emit(this, VeinNav.ON_NAV_PICK, 0, VeinNav.word(0));
        return true;
    }
    private void pick(int i) {
        ArrayList<VeinNavTab> all = sorted();
        if (i < 0 || i >= all.size() || !all.get(i).on()) return;
        VeinNav.emit(this, VeinNav.ON_NAV_PICK, i, VeinNav.word(i == at ? 1 : 0));
    }

    final class Rooms extends ViewGroup {
        Rooms(Context c) { super(c); }
        @Override protected void onMeasure(int w, int h) { setMeasuredDimension(MeasureSpec.getSize(w), MeasureSpec.getSize(h)); }
        @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {
            for (int i = 0; i < getChildCount(); i++) VeinNav.place(getChildAt(i), 0, 0, r - l, b - t);
        }
        @Override public void onViewAdded(View v) { super.onViewAdded(v); if (v instanceof VeinNavTab && v != shown) ((VeinNavTab) v).show(false); bar.invalidate(); VeinNav.changed(); }
        @Override public void onViewRemoved(View v) { super.onViewRemoved(v); if (v == shown) shown = null; bar.invalidate(); VeinNav.changed(); }
    }

    /** The bar or rail: an indicator behind the chosen tab's symbol, its title under it, and badges. For TalkBack each
     *  tab is a part of its own (A8's `VeinAccessParts`): its title, the badge, chosen or not. */
    final class Bar extends View implements VeinAccessParts.Parts {
        int[] insets = new int[4];
        private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final TextPaint label = new TextPaint(Paint.ANTI_ALIAS_FLAG);
        private final RectF pill = new RectF();
        private int pressed = -1;

        Bar(Context c) {
            super(c);
            label.setTextAlign(Paint.Align.CENTER);
            setClickable(true);
            VeinAccess.adopt(this);
        }
        @Override public int parts() { return sorted().size(); }
        @Override public void part(int i, AccessibilityNodeInfo info, Rect bounds) {
            ArrayList<VeinNavTab> all = sorted();
            if (i < 0 || i >= all.size()) return;
            VeinNavTab t = all.get(i);
            cell(i, all.size()).round(bounds);
            String words = t.title.isEmpty() ? VeinAccessWords.symbol(t.symbol) : t.title;
            if ((t.flags & VeinNavTab.BADGE) != 0 && !t.badge.isEmpty()) words = words + ", " + t.badge;
            info.setClassName("android.app.ActionBar$Tab");
            info.setContentDescription(words);
            info.setSelected(i == at);
            info.setEnabled(t.on());
            if (t.on()) info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_CLICK);
            info.setCollectionItemInfo(rail ? AccessibilityNodeInfo.CollectionItemInfo.obtain(i, 1, 0, 1, false, i == at)
                : AccessibilityNodeInfo.CollectionItemInfo.obtain(0, 1, i, 1, false, i == at));
        }
        @Override public boolean act(int i, int action, android.os.Bundle args) {
            if (action != AccessibilityNodeInfo.ACTION_CLICK) return false;
            pick(i);
            return true;
        }
        @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
            super.onInitializeAccessibilityNodeInfo(info);
            int n = sorted().size();
            info.setClassName("android.widget.TabWidget");
            info.setClickable(false);
            info.removeAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_CLICK);
            info.setCollectionInfo(rail ? AccessibilityNodeInfo.CollectionInfo.obtain(n, 1, false, AccessibilityNodeInfo.CollectionInfo.SELECTION_MODE_SINGLE)
                : AccessibilityNodeInfo.CollectionInfo.obtain(1, n, false, AccessibilityNodeInfo.CollectionInfo.SELECTION_MODE_SINGLE));
        }
        @Override public boolean dispatchHoverEvent(MotionEvent e) { return VeinAccessParts.hover(this, e) || super.dispatchHoverEvent(e); }
        private RectF cell(int i, int n) {
            int w = getWidth(), h = getHeight();
            if (rail) {
                boolean right = VeinNav.rtl(VeinNavTabs.this);
                float x0 = right ? 0 : insets[0], x1 = right ? w - insets[2] : w;
                float y = insets[1] + VeinNav.dp(12) + i * VeinNav.dp(72);
                return new RectF(x0, y, x1, y + VeinNav.dp(72));
            }
            float x0 = insets[0], span = (w - insets[0] - insets[2]) / (float) Math.max(1, n);
            int k = VeinNav.rtl(VeinNavTabs.this) ? n - 1 - i : i;
            return new RectF(x0 + k * span, 0, x0 + (k + 1) * span, h - insets[3]);
        }
        @Override protected void onDraw(Canvas c) {
            c.drawColor(VeinNav.surfaceMid());
            ArrayList<VeinNavTab> all = sorted();
            int n = all.size();
            int tint = VeinNav.color(tintL, tintD, 0);
            label.setTextSize(12 * getResources().getDisplayMetrics().scaledDensity);
            for (int i = 0; i < n; i++) {
                VeinNavTab t = all.get(i);
                RectF r = cell(i, n);
                boolean on = i == at;
                float cx = r.centerX(), top = r.top + (rail ? VeinNav.dp(4) : VeinNav.dp(12));
                Drawable icon = VeinNavIcons.named(t.symbol, on ? (tint != 0 ? tint : VeinNav.onSecondaryContainer()) : VeinNav.onSurfaceVariant());
                float pw = VeinNav.dp(icon == null ? 0 : rail ? 56 : 64), ph = VeinNav.dp(32);
                if (icon == null) pw = Math.min(r.width() - VeinNav.dp(8), label.measureText(t.title) + VeinNav.dp(24));
                pill.set(cx - pw / 2, top, cx + pw / 2, top + ph);
                if (on || i == pressed) {
                    fill.setColor(tint != 0 ? (tint & 0x00FFFFFF) | 0x3D000000 : VeinNav.secondaryContainer());
                    if (!on) fill.setAlpha(90);
                    c.drawRoundRect(pill, ph / 2, ph / 2, fill);
                }
                label.setColor(on ? VeinNav.onSurface() : VeinNav.onSurfaceVariant());
                label.setTypeface(Typeface.create(Typeface.DEFAULT, on ? 700 : 500, false));
                if (!t.on()) label.setAlpha(97);
                CharSequence words = TextUtils.ellipsize(t.title, label, r.width() - VeinNav.dp(8), TextUtils.TruncateAt.END);
                if (icon != null) {
                    int s = VeinNav.dp(24);
                    icon.setBounds((int) (cx - s / 2f), (int) (pill.centerY() - s / 2f), (int) (cx + s / 2f), (int) (pill.centerY() + s / 2f));
                    if (!t.on()) icon.setAlpha(97);
                    icon.draw(c);
                    c.drawText(words, 0, words.length(), cx, pill.bottom + VeinNav.dp(4) - label.ascent(), label);
                } else c.drawText(words, 0, words.length(), cx, pill.centerY() - (label.ascent() + label.descent()) / 2, label);
                if ((t.flags & VeinNavTab.BADGE) != 0) badge(c, t.badge, icon == null ? pill.right - VeinNav.dp(6) : cx + VeinNav.dp(12), pill.top + VeinNav.dp(6));
            }
        }
        private void badge(Canvas c, String words, float x, float y) {
            fill.setColor(VeinNav.error());
            if (words.isEmpty()) { c.drawCircle(x, y, VeinNav.dp(3), fill); return; }
            TextPaint p = new TextPaint(label);
            p.setTextSize(11 * getResources().getDisplayMetrics().scaledDensity);
            p.setColor(VeinNav.onError());
            p.setTypeface(Typeface.create(Typeface.DEFAULT, 500, false));
            float h = VeinNav.dp(16), w = Math.max(h, p.measureText(words) + VeinNav.dp(8));
            RectF r = new RectF(x - VeinNav.dp(4), y - h / 2, x - VeinNav.dp(4) + w, y + h / 2);
            c.drawRoundRect(r, h / 2, h / 2, fill);
            c.drawText(words, r.centerX(), r.centerY() - (p.ascent() + p.descent()) / 2, p);
        }
        private int hit(float x, float y) {
            int n = sorted().size();
            for (int i = 0; i < n; i++) if (cell(i, n).contains(x, y)) return i;
            return -1;
        }
        @Override public boolean onTouchEvent(MotionEvent e) {
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN: pressed = hit(e.getX(), e.getY()); invalidate(); return true;
                case MotionEvent.ACTION_MOVE: if (hit(e.getX(), e.getY()) != pressed) { pressed = -1; invalidate(); } return true;
                case MotionEvent.ACTION_UP:
                    int i = pressed;
                    pressed = -1;
                    invalidate();
                    if (i >= 0 && hit(e.getX(), e.getY()) == i) { performHapticFeedback(android.view.HapticFeedbackConstants.VIRTUAL_KEY); pick(i); }
                    return true;
                case MotionEvent.ACTION_CANCEL: pressed = -1; invalidate(); return true;
            }
            return true;
        }
    }
}
