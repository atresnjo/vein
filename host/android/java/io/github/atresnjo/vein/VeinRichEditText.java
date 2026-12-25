package io.github.atresnjo.vein;

import android.app.Activity;
import android.content.ClipData;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Rect;
import android.graphics.RectF;
import android.text.Editable;
import android.text.InputFilter;
import android.text.Layout;
import android.text.Spanned;
import android.text.TextPaint;
import android.text.TextWatcher;
import android.view.ActionMode;
import android.view.DragEvent;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.Menu;
import android.view.MenuItem;
import android.view.MotionEvent;
import android.view.ViewConfiguration;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.widget.EditText;
import java.util.ArrayList;
import java.util.Arrays;

/**
 * The text of a rich text editor (`VeinRichEdit`): an `EditText` that asks the editor before each change, tells it of
 * each change after, hands it the keys the document does itself, and draws around its letters what the paragraphs'
 * `Line`s say: boxes, quote bars, the color behind code and runs, markers, the boxes of tasks, rules and the hint.
 */
final class VeinRichEditText extends EditText implements VeinFieldKeys.Editor {
    private VeinRichEdit owner;
    /** Whether the user may change it, as the editor last said. */
    boolean edits = true;
    /** What the app calls the editor: TalkBack hears it as the field's hint, so that it still reads what is written. */
    String label;
    @Override public void onInitializeAccessibilityNodeInfo(android.view.accessibility.AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(info);
        if (label != null && !label.isEmpty()) info.setHintText(label);
    }
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF box = new RectF();
    private int taskAt = -1, taps, dragA = -1, dragB = -1;
    private long lastUp;
    private float downX, downY, lastX, lastY;
    private boolean moved;
    private static final int OPEN_LINK = 0x7652;

    VeinRichEditText(Context c, VeinRichEdit owner) {
        super(c);
        this.owner = owner;
        setBackground(null);
        setPadding(0, 0, 0, 0);
        setGravity(Gravity.TOP | Gravity.START);
        setSingleLine(false);
        setHorizontallyScrolling(false);
        setIncludeFontPadding(false);
        setLinksClickable(false);
        setFilters(new InputFilter[] { filter });
        addTextChangedListener(watcher);
        setCustomInsertionActionModeCallback(links);
        setCustomSelectionActionModeCallback(links);
    }

    // ---- Before and after each change

    /** Asks the editor before each change: what spans paragraphs, a block of its own or a rule is the document's to do. */
    private final InputFilter filter = (source, start, end, dest, dstart, dend) -> {
        if (owner.writing) return null;
        CharSequence s = source.subSequence(start, end);
        // Return, typed where the selection is, is the document's: it splits paragraphs and ends lists.
        if (s.length() == 1 && s.charAt(0) == '\n' && !owner.composing() && dstart == Math.min(getSelectionStart(), getSelectionEnd()) && dend == Math.max(getSelectionStart(), getSelectionEnd())) {
            if (edits) owner.key("return");
            return dest.subSequence(dstart, dend);
        }
        return owner.allows(s, dstart, dend) ? null : dest.subSequence(dstart, dend);
    };
    private final TextWatcher watcher = new TextWatcher() {
        @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) { owner.processed(start, count, after); }
        @Override public void onTextChanged(CharSequence s, int start, int before, int count) {}
        @Override public void afterTextChanged(Editable s) { if (!owner.writing) post(owner::changed); }
    };

    /** The keyboard's connection, told of each change of what is composed; Return and deleting across paragraphs are the document's. */
    @Override public InputConnection onCreateInputConnection(EditorInfo info) {
        if (!edits) return null;
        InputConnection ic = super.onCreateInputConnection(info);
        if (ic == null) return null;
        info.imeOptions |= EditorInfo.IME_FLAG_NO_ENTER_ACTION;
        return new VeinFieldConnection(ic, new VeinFieldConnection.Listener() {
            @Override public void composed() { owner.changed(); }
            @Override public boolean enter(boolean breaks, boolean command) {
                if (owner.composing()) return false;
                owner.key(command ? "cmd+return" : breaks ? "shift+return" : "return");
                return true;
            }
        }) {
            @Override public boolean deleteSurroundingText(int before, int after) {
                if (before == 1 && after == 0 && !owner.composing() && getSelectionStart() == getSelectionEnd() && owner.joins(false)) { owner.key("delete"); return true; }
                return super.deleteSurroundingText(before, after);
            }
            @Override public boolean setComposingText(CharSequence t, int position) {
                // What the text cannot lose by itself goes before something is composed over it.
                if (!owner.composing() && getSelectionStart() != getSelectionEnd() && owner.joins(false)) { owner.key("delete"); return true; }
                return super.setComposingText(t, position);
            }
        };
    }
    @Override public boolean onCheckIsTextEditor() { return edits; }
    @Override protected void onSelectionChanged(int start, int end) {
        super.onSelectionChanged(start, end);
        if (owner != null) post(owner::moved); // TextView calls it while it is made
    }
    @Override protected void onFocusChanged(boolean now, int direction, Rect from) {
        super.onFocusChanged(now, direction, from);
        if (owner != null) owner.focused(now);
    }
    @Override protected void onScrollChanged(int l, int t, int ol, int ot) {
        super.onScrollChanged(l, t, ol, ot);
        if (owner != null) owner.slide();
    }

    // ---- The edit menu

    @Override public boolean onTextContextMenuItem(int id) {
        if (id == android.R.id.copy) { owner.copy(false); return true; }
        if (id == android.R.id.cut) { owner.copy(true); return true; }
        if (id == android.R.id.paste) { owner.take(false); return true; }
        if (id == android.R.id.pasteAsPlainText) { owner.take(true); return true; }
        if (id == OPEN_LINK) { int at = linkAt(Math.max(0, getSelectionStart())); if (at >= 0) owner.follow(at); return true; }
        return super.onTextContextMenuItem(id);
    }
    /** "Open Link" beside Copy and Paste when the caret is in a link: a press on a link places the caret while the text is edited. */
    private final ActionMode.Callback links = new ActionMode.Callback() {
        @Override public boolean onCreateActionMode(ActionMode m, Menu menu) { return true; }
        @Override public boolean onPrepareActionMode(ActionMode m, Menu menu) {
            boolean in = linkAt(Math.max(0, getSelectionStart())) >= 0;
            if (in && menu.findItem(OPEN_LINK) == null) menu.add(Menu.NONE, OPEN_LINK, 0, "Open Link");
            else if (!in) menu.removeItem(OPEN_LINK);
            menu.removeItem(android.R.id.undo);
            return true;
        }
        @Override public boolean onActionItemClicked(ActionMode m, MenuItem item) {
            if (item.getItemId() != OPEN_LINK) return false;
            onTextContextMenuItem(OPEN_LINK);
            m.finish();
            return true;
        }
        @Override public void onDestroyActionMode(ActionMode m) {}
    };
    /** The place of a link the place is in, or -1. */
    private int linkAt(int at) {
        Editable st = getText();
        if (at > st.length()) return -1;
        for (VeinRichEditStyle.Run r : st.getSpans(at, Math.min(at + 1, st.length()), VeinRichEditStyle.Run.class)) if (r.link != null && st.getSpanStart(r) <= at && st.getSpanEnd(r) > at) return at;
        return -1;
    }

    // ---- Keys of a hardware keyboard

    private static String name(int code, KeyEvent e) {
        switch (code) {
            case KeyEvent.KEYCODE_ENTER: case KeyEvent.KEYCODE_NUMPAD_ENTER: return "return";
            case KeyEvent.KEYCODE_TAB: return "tab";
            case KeyEvent.KEYCODE_DEL: return "delete";
            case KeyEvent.KEYCODE_FORWARD_DEL: return "forward";
            case KeyEvent.KEYCODE_DPAD_UP: return "up";
            case KeyEvent.KEYCODE_DPAD_DOWN: return "down";
            case KeyEvent.KEYCODE_DPAD_LEFT: return "left";
            case KeyEvent.KEYCODE_DPAD_RIGHT: return "right";
            case KeyEvent.KEYCODE_ESCAPE: return "esc";
            case KeyEvent.KEYCODE_SPACE: return "space";
            case KeyEvent.KEYCODE_MOVE_HOME: return "home";
            case KeyEvent.KEYCODE_MOVE_END: return "end";
            case KeyEvent.KEYCODE_PAGE_UP: return "pageup";
            case KeyEvent.KEYCODE_PAGE_DOWN: return "pagedown";
            default: break;
        }
        int c = e.getUnicodeChar(0);
        if (c > 32 && c < 0x10000) return String.valueOf((char) Character.toLowerCase(c));
        return null;
    }
    /** As `View.keys` writes chords: `cmd+shift+b`; Ctrl and the Meta key are Command. */
    private static String chord(int code, KeyEvent e) {
        String k = name(code, e);
        if (k == null) return null;
        StringBuilder s = new StringBuilder();
        if (e.isCtrlPressed() || e.isMetaPressed()) s.append("cmd+");
        if (e.isAltPressed()) s.append("alt+");
        if (e.isShiftPressed()) s.append("shift+");
        return s.append(k).toString();
    }
    private boolean took;
    @Override public boolean onKeyDown(int code, KeyEvent e) {
        took = edits && !owner.composing() && keyed(code, e, true);
        if (took) return true;
        // Tab moves the focus on (A6) unless the document takes it.
        if (code == KeyEvent.KEYCODE_TAB) return false;
        return super.onKeyDown(code, e);
    }
    @Override public boolean onKeyUp(int code, KeyEvent e) {
        if (took) { took = false; return true; }
        if (code == KeyEvent.KEYCODE_TAB) return false;
        return super.onKeyUp(code, e);
    }
    /** The keys the document takes are this view's before the nodes around it (VeinFieldKeys). */
    @Override public boolean keeps(KeyEvent e) {
        int k = e.getKeyCode();
        // The caret moves through the text by itself; Tab only when the document takes it.
        if (k == KeyEvent.KEYCODE_DPAD_UP || k == KeyEvent.KEYCODE_DPAD_DOWN || k == KeyEvent.KEYCODE_DPAD_LEFT || k == KeyEvent.KEYCODE_DPAD_RIGHT
            || k == KeyEvent.KEYCODE_MOVE_HOME || k == KeyEvent.KEYCODE_MOVE_END || k == KeyEvent.KEYCODE_PAGE_UP || k == KeyEvent.KEYCODE_PAGE_DOWN) return true;
        return edits && !owner.composing() && keyed(k, e, false);
    }
    /** Whether the document takes the key; `act` tells it. */
    private boolean keyed(int code, KeyEvent e, boolean act) {
        String c = chord(code, e);
        if (c == null) return false;
        String k = name(code, e);
        boolean plain = !e.isCtrlPressed() && !e.isMetaPressed() && !e.isAltPressed();
        if (c.equals("cmd+z") && owner.has(VeinRichEdit.RICH_UNDOES)) { if (act) owner.key("undo"); return true; }
        if ((c.equals("cmd+shift+z") || c.equals("cmd+y")) && owner.has(VeinRichEdit.RICH_REDOES)) { if (act) owner.key("redo"); return true; }
        if (c.equals("cmd+z") || c.equals("cmd+shift+z") || c.equals("cmd+y")) return true; // the document's steps, never the text's own
        for (String x : owner.chordList) if (x.equals(c)) { if (act) owner.key(c); return true; }
        if (c.equals("shift+return") || c.equals("alt+return") || c.equals("cmd+return")) { if (act) owner.key(c); return true; }
        if (c.equals("return")) { if (act) owner.key("return"); return true; }
        if ((c.equals("tab") || c.equals("shift+tab")) && owner.has(VeinRichEdit.RICH_TABS)) { if (act) owner.key(c); return true; }
        if (c.equals("delete") && owner.joins(false)) { if (act) owner.key("delete"); return true; }
        if (c.equals("forward") && owner.joins(true)) { if (act) owner.key("forward"); return true; }
        if (c.equals("esc") && (owner.has(VeinRichEdit.RICH_LISTS) || owner.has(VeinRichEdit.RICH_TAKES_BACK) || owner.has(VeinRichEdit.RICH_ESCAPES))) { if (act) owner.key("esc"); return true; }
        boolean arrow = k.equals("up") || k.equals("down") || k.equals("left") || k.equals("right");
        if (arrow && plain && (c.equals(k) || c.equals("shift+" + k))) {
            boolean vertical = k.equals("up") || k.equals("down");
            if ((owner.has(VeinRichEdit.RICH_LISTS) && vertical) || owner.leaves(c)) { if (act) owner.key(owner.onward(c)); return true; }
        }
        return false;
    }

    // ---- Presses: tasks' boxes, links in what is only read, and clicks

    @Override public boolean onTouchEvent(MotionEvent e) {
        float x = e.getX(), y = e.getY();
        int slop = ViewConfiguration.get(getContext()).getScaledTouchSlop();
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                downX = x; downY = y; moved = false;
                taskAt = edits ? taskAt(x, y) : -1;
                if (taskAt >= 0) return true;
                break;
            case MotionEvent.ACTION_MOVE:
                if (Math.abs(x - downX) > slop || Math.abs(y - downY) > slop) moved = true;
                if (taskAt >= 0) return true;
                break;
            case MotionEvent.ACTION_UP:
                if (taskAt >= 0) { int at = taskAt; taskAt = -1; if (!moved && taskAt(x, y) == at) owner.check(at); return true; }
                if (!moved) tapped(e);
                break;
            case MotionEvent.ACTION_CANCEL:
                taskAt = -1;
                break;
            default: break;
        }
        return super.onTouchEvent(e);
    }
    private void tapped(MotionEvent e) {
        long now = e.getEventTime();
        float near = 24 * VeinRich.density();
        taps = now - lastUp < ViewConfiguration.getDoubleTapTimeout() && Math.abs(e.getX() - lastX) < near && Math.abs(e.getY() - lastY) < near ? taps + 1 : 1;
        lastUp = now; lastX = e.getX(); lastY = e.getY();
        int m = e.getMetaState();
        int keys = ((m & (KeyEvent.META_CTRL_ON | KeyEvent.META_META_ON)) != 0 ? 1 : 0) | ((m & KeyEvent.META_SHIFT_ON) != 0 ? 2 : 0) | ((m & KeyEvent.META_ALT_ON) != 0 ? 4 : 0);
        int at = characterAt(e.getX(), e.getY());
        final int n = taps;
        if (!edits && at >= 0 && linkAt(at) >= 0) { owner.follow(at); return; }
        // Once the text has placed its caret.
        post(() -> owner.click(at >= 0 ? at : Math.max(0, Math.min(getSelectionStart(), getSelectionEnd())), n, keys));
    }
    /** The character under a point of the view, or -1 on none. */
    private int characterAt(float x, float y) {
        Layout lay = getLayout();
        if (lay == null || getText().length() == 0) return -1;
        float lx = x - getTotalPaddingLeft() + getScrollX(), ly = y - getTotalPaddingTop() + getScrollY();
        int line = lay.getLineForVertical((int) ly);
        if (ly < lay.getLineTop(line) || ly >= lay.getLineBottom(line) || lx < lay.getLineLeft(line) || lx >= lay.getLineRight(line)) return -1;
        int at = lay.getOffsetForHorizontal(line, lx);
        if (at > 0 && lay.getPrimaryHorizontal(at) > lx && lay.getLineForOffset(at - 1) == line) at--;
        return at < getText().length() ? at : -1;
    }
    /** The start of the task whose box is under a point, or -1. */
    private int taskAt(float x, float y) {
        Layout lay = getLayout();
        if (lay == null) return -1;
        float ly = y - getTotalPaddingTop() + getScrollY();
        int line = lay.getLineForVertical((int) ly);
        int at = owner.paragraphStart(lay.getLineStart(line));
        VeinRichEditStyle.Line l = owner.lineAt(at);
        if (l == null || (l.flags & VeinRichEditStyle.LINE_TASK) == 0) return -1;
        RectF b = taskBox(lay, l, lay.getLineForOffset(at), at);
        float m = 5 * VeinRich.density();
        float lx = x - getTotalPaddingLeft() + getScrollX();
        return lx >= b.left - m && lx < b.right + m && ly >= b.top - m && ly < b.bottom + m ? at : -1;
    }

    // ---- Dragging text, and drops from other apps

    @Override public boolean onDragEvent(DragEvent e) {
        switch (e.getAction()) {
            case DragEvent.ACTION_DRAG_STARTED:
                dragA = -1;
                // A drag of text this view began: Android's own, whose state names the view it is from.
                if (e.getLocalState() != null && e.getLocalState().getClass().getName().endsWith("DragLocalState") && getSelectionStart() != getSelectionEnd()) {
                    dragA = Math.min(getSelectionStart(), getSelectionEnd()); dragB = Math.max(getSelectionStart(), getSelectionEnd());
                }
                super.onDragEvent(e);
                return edits;
            case DragEvent.ACTION_DROP: {
                if (!edits) return false;
                int at = getOffsetForPosition(e.getX(), e.getY());
                if (dragA >= 0 && e.getLocalState() != null) { owner.carry(dragA, dragB, Math.max(0, at), false); dragA = -1; return true; }
                ClipData clip = e.getClipData();
                if (clip == null) return false;
                if (getContext() instanceof Activity) ((Activity) getContext()).requestDragAndDropPermissions(e);
                else if (Vein.activity != null) Vein.activity.requestDragAndDropPermissions(e);
                requestFocus();
                if (at >= 0) setSelection(Math.min(at, length()));
                owner.takeClip(clip, false);
                return true;
            }
            case DragEvent.ACTION_DRAG_ENDED:
                dragA = -1;
                return super.onDragEvent(e);
            default:
                return super.onDragEvent(e);
        }
    }

    // ---- Drawing what the paragraphs say, around the letters

    /** A paragraph that is drawn: its `Line`, where it begins and ends, and its row. */
    private static final class Para {
        VeinRichEditStyle.Line l;
        int a, z, first, last;
        float top, bottom, lineTop, lineBottom, base;
    }
    private ArrayList<Para> paragraphs(Layout lay) {
        Editable st = getText();
        VeinRichEditStyle.Line[] all = st.getSpans(0, st.length(), VeinRichEditStyle.Line.class);
        Arrays.sort(all, (x, y) -> Integer.compare(st.getSpanStart(x), st.getSpanStart(y)));
        ArrayList<Para> out = new ArrayList<>();
        for (VeinRichEditStyle.Line l : all) if (st.getSpanEnd(l) > st.getSpanStart(l)) out.add(para(lay, l, st.getSpanStart(l), st.getSpanEnd(l)));
        int n = st.length();
        if (owner.tail != null && (n == 0 || st.charAt(n - 1) == '\n')) out.add(para(lay, owner.tail, n, n));
        return out;
    }
    private Para para(Layout lay, VeinRichEditStyle.Line l, int a, int z) {
        Para p = new Para();
        p.l = l; p.a = a; p.z = z;
        p.first = lay.getLineForOffset(a);
        p.last = lay.getLineForOffset(Math.max(a, z - 1));
        if (z > a && getText().charAt(z - 1) == '\n' && z - 1 > a) p.last = lay.getLineForOffset(z - 2);
        float asc = l.base.ascent(), desc = l.base.descent();
        p.base = lay.getLineBaseline(p.first);
        p.top = p.base - asc;
        p.bottom = lay.getLineBaseline(p.last) + desc;
        p.lineTop = lay.getLineTop(p.first);
        p.lineBottom = lay.getLineBottom(p.last);
        return p;
    }
    private void rect(Canvas c, float x, float y, float w, float h, float radius, int color) {
        if (color == 0 || w <= 0 || h <= 0) return;
        fill.setColor(color);
        fill.setStyle(Paint.Style.FILL);
        box.set(x, y, x + w, y + h);
        c.drawRoundRect(box, radius, radius, fill);
    }

    @Override protected void onDraw(Canvas c) {
        Layout lay = getLayout();
        if (lay == null) { super.onDraw(c); return; }
        c.save();
        c.translate(getTotalPaddingLeft(), getTotalPaddingTop());
        ArrayList<Para> all = paragraphs(lay);
        back(c, lay, all);
        c.restore();
        super.onDraw(c);
        c.save();
        c.translate(getTotalPaddingLeft(), getTotalPaddingTop());
        for (Para p : all) lead(c, lay, p);
        hint(c, lay, all);
        c.restore();
    }
    private void back(Canvas c, Layout lay, ArrayList<Para> all) {
        float d = VeinRich.density(), w = lay.getWidth();
        ArrayList<Integer> drawn = new ArrayList<>();
        for (int i = 0; i < all.size(); i++) {
            Para p = all.get(i);
            VeinRichEditStyle.Line l = p.l;
            // The boxes a paragraph is in, each once for all of its paragraphs.
            for (VeinRichEditStyle.Box b : l.boxes) {
                if (drawn.contains(b.number) || (b.back.clear() && b.bar.clear())) continue;
                drawn.add(b.number);
                int from = i, to = i;
                VeinRichEditStyle.Box top = b, bottom = b;
                while (!top.first && from > 0) { VeinRichEditStyle.Box o = boxOf(all.get(from - 1).l, b.number); if (o == null) break; from--; top = o; }
                while (!bottom.last && to + 1 < all.size()) { VeinRichEditStyle.Box o = boxOf(all.get(to + 1).l, b.number); if (o == null) break; to++; bottom = o; }
                Para a = all.get(from), z = all.get(to);
                float x = l.rtl ? b.end : b.place, y = a.top - top.over;
                float bw = w - b.place - b.end, bh = z.bottom - a.top + top.over + bottom.under;
                rect(c, x, y, bw, bh, 8 * d, b.back.argb());
                rect(c, l.rtl ? x + bw - 3 * d : x, y, 3 * d, bh, 1.5f * d, b.bar.argb());
            }
            // Quote bars, on through the room between two paragraphs that both have them.
            if (l.bars.length > 0 && (l.flags & VeinRichEditStyle.LINE_RULE) == 0) {
                VeinRichEditStyle.Line before = i > 0 ? all.get(i - 1).l : null, after = i + 1 < all.size() ? all.get(i + 1).l : null;
                int color = l.barColor.argb();
                for (float x : l.bars) {
                    float t = before != null && before.hasBar(x) ? p.lineTop : p.top;
                    float b = after != null && after.hasBar(x) ? p.lineBottom : p.bottom;
                    rect(c, l.rtl ? w - x - 3 * d : x, t, 3 * d, b - t, 0, color);
                }
            }
            if (l.code()) rect(c, l.rtl ? l.tail : l.inset, p.top - VeinRichEditStyle.px(VeinRichEditStyle.CODE_ROOM), w - l.inset - l.tail,
                p.bottom - p.top + 2 * VeinRichEditStyle.px(VeinRichEditStyle.CODE_ROOM), 6 * d, l.back.argb());
        }
        // Behind runs: a little larger than their letters, rounded.
        Editable st = getText();
        for (VeinRichEditStyle.Run r : st.getSpans(0, st.length(), VeinRichEditStyle.Run.class)) {
            if (r.bgArgb == 0 || (r.flags & VeinRichEditStyle.R_WORDS) != 0) continue;
            int s = st.getSpanStart(r), e = st.getSpanEnd(r);
            if (e <= s) continue;
            float asc = r.ascent(), desc = r.descent();
            for (int line = lay.getLineForOffset(s); line <= lay.getLineForOffset(e - 1) && line < lay.getLineCount(); line++) {
                int ls = Math.max(s, lay.getLineStart(line)), le = Math.min(e, lay.getLineEnd(line));
                while (le > ls && st.charAt(le - 1) == '\n') le--;
                if (le <= ls) continue;
                float x0 = lay.getPrimaryHorizontal(ls);
                float x1 = le == lay.getLineEnd(line) ? (lay.getParagraphDirection(line) < 0 ? lay.getLineLeft(line) : lay.getLineRight(line)) : lay.getPrimaryHorizontal(le);
                float base = lay.getLineBaseline(line);
                rect(c, Math.min(x0, x1) - d, base - asc - d, Math.abs(x1 - x0) + 2 * d, asc + desc + 2 * d, 3 * d, r.bgArgb);
            }
        }
    }
    private static VeinRichEditStyle.Box boxOf(VeinRichEditStyle.Line l, int number) { for (VeinRichEditStyle.Box b : l.boxes) if (b.number == number) return b; return null; }

    /** Where a task's box is, beside its first line. */
    RectF taskBox(Layout lay, VeinRichEditStyle.Line l, int line, int at) {
        float side = Math.round(l.base.size * 0.95f);
        float x = l.inset - VeinRichEditStyle.px(VeinRichEditStyle.BESIDE) - side;
        if (l.rtl) x = lay.getWidth() - x - side;
        float base = lay.getLineBaseline(line);
        float cap = l.base.ascent() * 0.7f;
        float y = Math.round(base - cap / 2 - side / 2);
        return new RectF(x, y, x + side, y + side);
    }
    /** What goes before a paragraph's text, and the line that a rule is. */
    private void lead(Canvas c, Layout lay, Para p) {
        VeinRichEditStyle.Line l = p.l;
        float d = VeinRich.density(), w = lay.getWidth();
        if ((l.flags & VeinRichEditStyle.LINE_RULE) != 0) {
            float y = Math.round((p.top + p.bottom) / 2);
            rect(c, l.rtl ? l.tail : l.inset, y, w - l.inset - l.tail, Math.max(1, d), 0, l.barColor.argb());
        }
        if ((l.flags & VeinRichEditStyle.LINE_TASK) != 0) {
            RectF b = taskBox(lay, l, p.first, p.a);
            check(c, b, (l.flags & VeinRichEditStyle.LINE_CHECKED) != 0, l.markerColor.clear() ? VeinRich.color(2, 2) : l.markerColor.argb());
        } else if (l.marker != null) {
            TextPaint m = l.base.paint();
            m.setUnderlineText(false);
            m.setStrikeThruText(false);
            m.setColor(l.markerColor.clear() ? VeinRich.color(2, 2) : l.markerColor.argb());
            float mw = m.measureText(l.marker);
            float x = l.inset - VeinRichEditStyle.px(VeinRichEditStyle.BESIDE) - mw;
            c.drawText(l.marker, l.rtl ? w - x - mw : x, p.base, m);
        }
    }
    private void check(Canvas c, RectF b, boolean on, int color) {
        float n = b.width(), w = Math.max(1, n / 11);
        if (on) rect(c, b.left, b.top, n, n, n * 0.22f, VeinRich.color(4, 4));
        Paint s = new Paint(Paint.ANTI_ALIAS_FLAG);
        s.setStyle(Paint.Style.STROKE);
        s.setStrokeWidth(on ? w * 1.3f : w);
        s.setColor(on ? 0xFFFFFFFF : color);
        if (on) {
            s.setStrokeCap(Paint.Cap.ROUND);
            s.setStrokeJoin(Paint.Join.ROUND);
            Path path = new Path();
            path.moveTo(b.left + n * 0.26f, b.top + n * 0.53f);
            path.lineTo(b.left + n * 0.44f, b.top + n * 0.71f);
            path.lineTo(b.left + n * 0.75f, b.top + n * 0.31f);
            c.drawPath(path, s);
        } else {
            RectF r = new RectF(b.left + w / 2, b.top + w / 2, b.right - w / 2, b.bottom - w / 2);
            c.drawRoundRect(r, n * 0.2f, n * 0.2f, s);
        }
    }
    /** The hint, while the document is blank and nothing is composed. */
    private void hint(Canvas c, Layout lay, ArrayList<Para> all) {
        String h = owner.hint;
        boolean blank = getText().length() == 0 || owner.has(VeinRichEdit.RICH_BLANK);
        if (h == null || h.isEmpty() || !blank || owner.composing() || all.isEmpty()) return;
        Para p = all.get(0);
        TextPaint m = p.l.base.paint();
        m.setUnderlineText(false);
        int color = owner.hintColor();
        m.setColor(color != 0 ? color : VeinRich.color(3, 3));
        float x = p.l.inset;
        float mw = m.measureText(h);
        boolean rtl = p.l.rtl || VeinRichEditStyle.rtl(h);
        c.drawText(h, rtl ? lay.getWidth() - p.l.tail - mw : x, p.base, m);
    }
}
