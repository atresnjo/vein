package io.github.atresnjo.vein;

import android.content.Context;
import android.view.HapticFeedbackConstants;
import android.view.InputDevice;
import android.view.Menu;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewGroup;
import android.view.accessibility.AccessibilityNodeInfo;

/**
 * A box with a menu for a long press, or for the second button of a mouse, as Android's lists have them: the press is
 * taken from whatever in the box or behind it had the touch, and the menu opens where the finger is, as a node's context
 * menu does (`VeinMenu`). A context menu hears a press on the box itself; this one a press on anything in it, so it
 * times the press itself. A view inside with a long press of its own keeps it.
 */
public final class VeinControlHeld extends VeinBox {
    /** The entries of the menu, as native/native.blood wrote them. */
    byte[] entries;
    private String title = "";
    private float x, y;
    /** The finger that was pressed on it, as VeinGesture has it. */
    private Object finger;
    /** The mouse's second button opened the menu: the rest of that press is nobody's. */
    private boolean second;
    private final Runnable press = this::held;

    private VeinControlHeld(Context c, int slot) { super(c, slot); VeinGesture.attach(); }
    public static View make(int mode, int slot) { return new VeinControlHeld(Vein.context, slot); }
    /** After its entries. */
    public void set(String title) { this.title = VeinControl.some(title); }
    private boolean empty() { return entries == null || entries.length < 12; }

    /** Opens the menu, unless the finger went up, or on to scroll or drag something. */
    private void held() {
        Object f = finger;
        finger = null;
        if (empty() || !isAttachedToWindow() || !VeinGesture.takes(f)) return;
        performHapticFeedback(HapticFeedbackConstants.LONG_PRESS);
        open(x, y);
    }
    private void open(float x, float y) {
        if (empty()) return;
        int[] at = new int[2];
        getLocationInWindow(at);
        VeinMenu.at(at[0] + x, at[1] + y, m -> {
            if (!title.isEmpty()) m.add(0, Menu.NONE, 0, title).setEnabled(false);
            VeinNavBar.entries(m, entries, id -> Vein.event(this, VeinControl.EV_CUSTOM, VeinControl.ON_CHOOSE, id, null));
        });
    }
    /** Whether something under the finger in `g` hears long presses itself: a field, a box with a menu or a hold of its own. */
    private static boolean inner(ViewGroup g, float x, float y) {
        for (int i = g.getChildCount() - 1; i >= 0; i--) {
            View k = g.getChildAt(i);
            float kx = x + g.getScrollX() - k.getX(), ky = y + g.getScrollY() - k.getY();
            if (k.getVisibility() != VISIBLE || kx < 0 || ky < 0 || kx >= k.getWidth() || ky >= k.getHeight()) continue;
            VeinGesture.Hand h = VeinGesture.findHand(k);
            if (k.isLongClickable() || h != null && h.holdMs >= 0 || k instanceof VeinControlHeld && !((VeinControlHeld) k).empty()) return true;
            return k instanceof ViewGroup && inner((ViewGroup) k, kx, ky);
        }
        return false;
    }

    @Override public boolean dispatchTouchEvent(MotionEvent e) {
        if (e.getActionMasked() == MotionEvent.ACTION_DOWN) {
            removeCallbacks(press);
            finger = null;
            second = false;
            x = e.getX(); y = e.getY();
            if (!empty() && !inner(this, x, y)) {
                if (e.isFromSource(InputDevice.SOURCE_MOUSE) && (e.getButtonState() & MotionEvent.BUTTON_SECONDARY) != 0) {
                    second = true;
                    open(x, y);
                    return true;
                }
                finger = VeinGesture.finger();
                postDelayed(press, ViewConfiguration.getLongPressTimeout());
            }
        }
        // What nothing in it wants goes on to what is behind it, as with any box; VeinGesture knows where the finger is.
        return second || super.dispatchTouchEvent(e);
    }
    @Override protected void onDetachedFromWindow() { super.onDetachedFromWindow(); removeCallbacks(press); }

    // TalkBack and a keyboard open it in the middle.
    @Override public boolean performLongClick() { if (empty()) return super.performLongClick(); open(getWidth() / 2f, getHeight() / 2f); return true; }
    @Override public boolean showContextMenu() { return performLongClick(); }
    @Override public boolean showContextMenu(float x, float y) { if (empty()) return super.showContextMenu(x, y); open(x, y); return true; }
    @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo i) {
        super.onInitializeAccessibilityNodeInfo(i);
        if (!empty()) i.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_LONG_CLICK);
    }
    @Override public boolean performAccessibilityAction(int what, android.os.Bundle b) {
        return what == AccessibilityNodeInfo.ACTION_LONG_CLICK && !empty() ? performLongClick() : super.performAccessibilityAction(what, b);
    }
}
