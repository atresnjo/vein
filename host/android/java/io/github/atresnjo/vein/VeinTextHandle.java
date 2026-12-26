// Adapted from other work and changed; see THIRD_PARTY.md.
package io.github.atresnjo.vein;

import android.graphics.Canvas;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.widget.PopupWindow;

/**
 * A handle at one end of a selection of texts: the theme's drawable in a popup window over the app, as TextView's own,
 * so that it is not clipped and takes its own touches. It hangs from the bottom of the line; `VeinTextSelect` moves
 * the selection where it is dragged.
 */
final class VeinTextHandle extends View {
    interface Owner {
        void handleDown();
        /** The handle was dragged to mark the point `x`, `y` of the window. */
        void handleMoved(boolean start, float x, float y);
        void handleUp();
    }

    final boolean start;
    private final View anchor;
    private final Owner owner;
    private Drawable drawable;
    private final PopupWindow popup;
    private final int hotspot;
    private float touchDx, touchDy;
    private int x, y;
    private boolean dragging;

    VeinTextHandle(View anchor, boolean start, int color, Owner owner) {
        super(anchor.getContext());
        this.anchor = anchor;
        this.start = start;
        this.owner = owner;
        drawable = themed();
        if (color != 0) drawable.setTint((color >>> 24) == 0 ? color : color | 0xFF000000);
        int w = drawable.getBounds().width(), h = drawable.getBounds().height();
        hotspot = start ? w * 3 / 4 : w / 4;
        popup = new PopupWindow(this, w, h, false);
        popup.setClippingEnabled(false);
        popup.setSplitTouchEnabled(true);
        popup.setBackgroundDrawable(null);
        popup.setWindowLayoutType(android.view.WindowManager.LayoutParams.TYPE_APPLICATION_SUB_PANEL);
    }

    private Drawable themed() {
        android.content.res.TypedArray a = getContext().obtainStyledAttributes(new int[] {
            start ? android.R.attr.textSelectHandleLeft : android.R.attr.textSelectHandleRight
        });
        Drawable d = a.getDrawable(0);
        a.recycle();
        if (d == null) d = new ColorDrawable(0xFF6750A4);
        d = d.mutate();
        d.setBounds(0, 0, Math.max(1, d.getIntrinsicWidth()), Math.max(1, d.getIntrinsicHeight()));
        return d;
    }

    /** Points the handle at the point `px`, `py` of the window. */
    void place(float px, float py) {
        int nx = Math.round(px) - hotspot, ny = Math.round(py);
        if (popup.isShowing()) { if (nx != x || ny != y) popup.update(nx, ny, -1, -1); }
        else if (anchor.getWindowToken() != null) popup.showAtLocation(anchor, Gravity.NO_GRAVITY, nx, ny);
        x = nx;
        y = ny;
    }
    boolean dragging() { return dragging; }
    void dismiss() {
        dragging = false;
        if (popup.isShowing()) popup.dismiss();
    }

    /** The screen's place of the window's corner: raw touches are the screen's. */
    static int[] windowOffset(View view) {
        int[] screen = new int[2], window = new int[2];
        view.getLocationOnScreen(screen);
        view.getLocationInWindow(window);
        return new int[] {screen[0] - window[0], screen[1] - window[1]};
    }

    @Override protected void onDraw(Canvas canvas) { drawable.draw(canvas); }

    @Override public boolean onTouchEvent(MotionEvent e) {
        int[] offset = windowOffset(anchor);
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                touchDx = x + hotspot - (e.getRawX() - offset[0]);
                touchDy = y - (e.getRawY() - offset[1]);
                if (!dragging) { dragging = true; owner.handleDown(); }
                return true;
            case MotionEvent.ACTION_MOVE:
                owner.handleMoved(start, e.getRawX() - offset[0] + touchDx, e.getRawY() - offset[1] + touchDy);
                return true;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                if (dragging) { dragging = false; owner.handleUp(); }
                return true;
            default:
                return true;
        }
    }
}
