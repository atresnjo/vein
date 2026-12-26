package io.github.atresnjo.vein;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.text.Layout;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;

/**
 * The handle beside the paragraph the caret is in, as iOS has it: a press that is let go is `ON_RICH_GRIP` (6514) for the
 * app's menu, a drag moves the paragraph to where it is let go (6511), with a line where it would go.
 */
final class VeinRichEditGrip extends View {
    private final VeinRichEdit editor;
    /** Where the paragraph it is beside begins. */
    int at;
    private float downY;
    private boolean drags;
    private float line = -1;
    private int to = VeinRichEdit.NOWHERE;
    private final Paint dots = new Paint(Paint.ANTI_ALIAS_FLAG);

    VeinRichEditGrip(Context c, VeinRichEdit editor) {
        super(c);
        this.editor = editor;
        setContentDescription("Move block");
    }

    @Override protected void onDraw(Canvas c) {
        float d = VeinRich.density(), r = 1.5f * d;
        dots.setColor(VeinRich.color(3, 3));
        float cx = getWidth() / 2f, cy = getHeight() / 2f;
        for (int i = -1; i <= 1; i++) for (int j = 0; j < 2; j++) c.drawCircle(cx + (j == 0 ? -2.5f : 2.5f) * d, cy + i * 5 * d, r, dots);
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        int slop = ViewConfiguration.get(getContext()).getScaledTouchSlop();
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                downY = e.getRawY(); drags = false;
                // It drags up and down itself: what scrolls or drags around it leaves it those ways.
                VeinGesture.took(this, 2);
                getParent().requestDisallowInterceptTouchEvent(true);
                return true;
            case MotionEvent.ACTION_MOVE:
                if (!drags && Math.abs(e.getRawY() - downY) > slop) drags = true;
                if (drags) gap(e.getY() + getTop() + editor.text.getScrollY());
                return true;
            case MotionEvent.ACTION_UP:
                if (!drags) editor.grip(at);
                else if (to != at) editor.shift(at, to);
                done();
                return true;
            case MotionEvent.ACTION_CANCEL:
                done();
                return true;
            default: return true;
        }
    }
    private void done() { drags = false; line = -1; editor.text.setForeground(null); }

    /** Where the paragraph would go, dragged to a height of the editor's content: before the paragraph there, or at the end. */
    private void gap(float y) {
        Layout lay = editor.text.getLayout();
        if (lay == null) return;
        float top = editor.text.getTotalPaddingTop();
        int n = editor.storage().length();
        int lineAt = lay.getLineForVertical((int) (y - top));
        int p = editor.paragraphStart(lay.getLineStart(lineAt));
        int q = editor.paragraphEnd(p);
        RectF a = editor.rectFor(p, p), z = editor.rectFor(q, q);
        if (y < (a.top + z.bottom) / 2) { to = p; line = a.top - 3 * VeinRich.density(); }
        else if (q >= n) { to = VeinRichEdit.NOWHERE; line = z.bottom + 3 * VeinRich.density(); }
        else { to = q + 1; line = z.bottom + 3 * VeinRich.density(); }
        final float at = line - editor.text.getScrollY();
        final int color = VeinRich.color(4, 4);
        editor.text.setForeground(new android.graphics.drawable.Drawable() {
            final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
            @Override public void draw(Canvas c) { p.setColor(color); float d = VeinRich.density(); c.drawRect(editor.text.getTotalPaddingLeft(), at - d, getBounds().width() - editor.text.getTotalPaddingRight(), at + d, p); }
            @Override public void setAlpha(int a) {}
            @Override public void setColorFilter(android.graphics.ColorFilter f) {}
            @Override public int getOpacity() { return android.graphics.PixelFormat.TRANSLUCENT; }
        });
    }
}
