package io.github.atresnjo.vein;

import android.graphics.Rect;
import android.os.Bundle;
import android.view.MotionEvent;
import android.view.View;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;

/**
 * Elements that are no views of their own: the tabs of a bar drawn by hand, the dots of pages, the marks of a chart,
 * the stars of a rating. A view that draws several of them implements `VeinAccessParts.Parts` and has `VeinAccess` as
 * its delegate (`VeinAccess.adopt`); TalkBack and Switch Access then find each part as an element of its own, with its
 * words, role, states and place. A view that is explored by touch hands its hover events to `hover` from its
 * `dispatchHoverEvent`, so that a finger finds the part under it. When its parts change it calls `changed`, and
 * `scrolled` when they only went elsewhere in the view.
 */
final class VeinAccessParts {
    private VeinAccessParts() {}

    /** What a view that draws several elements says of them. */
    interface Parts {
        /** How many parts it has now. */
        int parts();
        /**
         * What part `i` is: its words (`setText` or `setContentDescription`), its role (`setClassName`, as
         * `android.widget.Button` or `android.app.ActionBar$Tab`), states and actions (`addAction`, ACTION_CLICK for a
         * press). `bounds` is its place in the view's own pixels; one left empty is not on screen.
         */
        void part(int i, AccessibilityNodeInfo info, Rect bounds);
        /** Does an action that part `i` listed; true when it did. */
        boolean act(int i, int action, Bundle args);
        /**
         * What Android knows part `i` by, 0 or more: TalkBack's focus stays with it. Parts of which others come and go
         * before them, as the rows of a text that scrolls, answer the same number for the same row wherever it is now.
         */
        default int id(int i) { return i; }
    }

    private static final int NONE = Integer.MIN_VALUE;
    /** A tag of the view, not a weak map: the provider holds its view, which would keep it for good. */
    private static final int R_PROVIDER = 0x56450605;

    static AccessibilityNodeProvider of(View host) {
        if (!(host instanceof Parts)) return null;
        Object o = host.getTag(R_PROVIDER);
        Provider p = o instanceof Provider ? (Provider) o : null;
        if (p == null) { p = new Provider(host); host.setTag(R_PROVIDER, p); }
        return p;
    }

    /** The parts changed: Android asks again. */
    static void changed(View host) { VeinAccess.changed(host); }

    /** The parts went elsewhere in the view: Android hears of it ten times a second at most, and once it is over. */
    static void scrolled(View host) {
        if (!VeinAccess.on() || !(host instanceof Parts)) return;
        Provider p = (Provider) of(host);
        if (p.scrolls) return;
        p.scrolls = true;
        host.postDelayed(() -> { p.scrolls = false; changed(host); }, 100);
    }

    /** A hover of touch exploration on `host`: TalkBack hears which part is under the finger. True when one is. */
    static boolean hover(View host, MotionEvent e) {
        if (!(host instanceof Parts) || !VeinAccess.reading() || !host.isImportantForAccessibility() || VeinAccess.gone(host)) return false;
        Provider p = (Provider) of(host);
        int a = e.getActionMasked();
        int now = a == MotionEvent.ACTION_HOVER_EXIT ? NONE : p.at(e.getX(), e.getY());
        if (now != p.hovered) {
            int was = p.hovered;
            p.hovered = now;
            if (now != NONE) p.send(now, AccessibilityEvent.TYPE_VIEW_HOVER_ENTER);
            if (was != NONE) p.send(was, AccessibilityEvent.TYPE_VIEW_HOVER_EXIT);
        }
        return now != NONE;
    }

    private static final class Provider extends AccessibilityNodeProvider {
        private final View host;
        /** By their ids. */
        private int focused = NONE, hovered = NONE;
        private boolean scrolls;
        Provider(View host) { this.host = host; }
        private Parts parts() { return (Parts) host; }
        /** Where the part with this id is now, or -1. */
        private int place(int id) {
            Parts ps = parts();
            for (int i = 0, n = ps.parts(); i < n; i++) if (ps.id(i) == id) return i;
            return -1;
        }

        /** The id of the part there. */
        int at(float x, float y) {
            Parts ps = parts();
            Rect r = new Rect();
            for (int i = 0; i < ps.parts(); i++) {
                r.setEmpty();
                AccessibilityNodeInfo scratch = AccessibilityNodeInfo.obtain();
                ps.part(i, scratch, r);
                scratch.recycle();
                if (r.contains(Math.round(x), Math.round(y))) return ps.id(i);
            }
            return NONE;
        }

        @Override public AccessibilityNodeInfo createAccessibilityNodeInfo(int id) {
            if (id == View.NO_ID || id == HOST_VIEW_ID) {
                AccessibilityNodeInfo info = AccessibilityNodeInfo.obtain(host);
                host.onInitializeAccessibilityNodeInfo(info);
                int n = parts().parts();
                for (int i = 0; i < n; i++) info.addChild(host, parts().id(i));
                return info;
            }
            int i = place(id);
            if (i < 0) return null;
            AccessibilityNodeInfo info = AccessibilityNodeInfo.obtain(host, id);
            info.setPackageName(host.getContext().getPackageName());
            info.setClassName("android.view.View");
            info.setParent(host);
            info.setSource(host, id);
            info.setEnabled(true);
            Rect r = new Rect();
            parts().part(i, info, r);
            info.setBoundsInParent(r);
            int[] at = new int[2];
            host.getLocationOnScreen(at);
            Rect screen = new Rect(r);
            screen.offset(at[0], at[1]);
            info.setBoundsInScreen(screen);
            Rect shown = new Rect();
            boolean visible = host.isShown() && host.getLocalVisibleRect(shown) && Rect.intersects(shown, r) && !VeinAccess.gone(host);
            info.setVisibleToUser(visible);
            info.setFocusable(visible);
            info.setAccessibilityFocused(focused == id);
            info.addAction(focused == id ? AccessibilityNodeInfo.AccessibilityAction.ACTION_CLEAR_ACCESSIBILITY_FOCUS : AccessibilityNodeInfo.AccessibilityAction.ACTION_ACCESSIBILITY_FOCUS);
            return info;
        }

        @Override public boolean performAction(int id, int action, Bundle args) {
            if (id == View.NO_ID || id == HOST_VIEW_ID) return host.performAccessibilityAction(action, args);
            int i = place(id);
            if (i < 0) return false;
            if (action == AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS) {
                if (focused == id) return false;
                int was = focused;
                focused = id;
                if (was != NONE) send(was, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED);
                send(id, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUSED);
                host.invalidate();
                return true;
            }
            if (action == AccessibilityNodeInfo.ACTION_CLEAR_ACCESSIBILITY_FOCUS) {
                if (focused != id) return false;
                focused = NONE;
                send(id, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED);
                host.invalidate();
                return true;
            }
            boolean did = parts().act(i, action, args);
            if (did && action == AccessibilityNodeInfo.ACTION_CLICK) send(id, AccessibilityEvent.TYPE_VIEW_CLICKED);
            return did;
        }

        void send(int id, int type) {
            if (host.getParent() == null || !VeinAccess.on()) return;
            AccessibilityEvent e = AccessibilityEvent.obtain(type);
            e.setPackageName(host.getContext().getPackageName());
            e.setSource(host, id);
            e.setEnabled(true);
            AccessibilityNodeInfo info = createAccessibilityNodeInfo(id);
            if (info != null) {
                e.setClassName(info.getClassName());
                CharSequence words = info.getContentDescription() != null ? info.getContentDescription() : info.getText();
                if (words != null) e.getText().add(words);
                e.setChecked(info.isChecked());
            }
            host.getParent().requestSendAccessibilityEvent(host, e);
        }
    }
}
