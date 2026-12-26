package io.github.atresnjo.vein;

import android.os.Bundle;
import android.text.Layout;
import android.view.View;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeInfo.AccessibilityAction;
import java.text.BreakIterator;
import java.util.ArrayList;

/**
 * A1's texts for TalkBack: their words (a view among them as the words it stands for), read again by character, word,
 * line or paragraph as TalkBack asks, what of them is selected, and their links as actions by their words.
 */
final class VeinAccessText {
    private VeinAccessText() {}

    /** The words as they are read. */
    static CharSequence words(VeinText t) {
        VeinTextSet.Words w = t.words();
        return w == null ? "" : w.copied(0, w.text.length());
    }

    /** The links in the words: where each begins and ends, and its name. */
    private static final class Link { int start, end; String name; }
    private static ArrayList<Link> links(VeinText t) {
        ArrayList<Link> out = new ArrayList<>();
        VeinTextSet.Words w = t.words();
        if (w == null || !w.linked) return out;
        VeinTextSet.Link[] all = w.text.getSpans(0, w.text.length(), VeinTextSet.Link.class);
        for (VeinTextSet.Link l : all) {
            Link k = new Link();
            k.start = w.text.getSpanStart(l); k.end = w.text.getSpanEnd(l); k.name = l.name;
            out.add(k);
        }
        out.sort((a, b) -> Integer.compare(a.start, b.start));
        return out;
    }

    static void describe(VeinText t, AccessibilityNodeInfo info, VeinAccess.Said s) {
        CharSequence text = words(t);
        info.setText(text);
        if (text.length() > 0) {
            info.setMovementGranularities(AccessibilityNodeInfo.MOVEMENT_GRANULARITY_CHARACTER | AccessibilityNodeInfo.MOVEMENT_GRANULARITY_WORD
                | AccessibilityNodeInfo.MOVEMENT_GRANULARITY_LINE | AccessibilityNodeInfo.MOVEMENT_GRANULARITY_PARAGRAPH);
            info.addAction(AccessibilityAction.ACTION_NEXT_AT_MOVEMENT_GRANULARITY);
            info.addAction(AccessibilityAction.ACTION_PREVIOUS_AT_MOVEMENT_GRANULARITY);
        }
        int[] sel = VeinTextSelect.range(t);
        if (sel != null && sel[1] > sel[0]) info.setTextSelection(sel[0], sel[1]);
        VeinTextSet.Words w = t.words();
        ArrayList<Link> all = links(t);
        for (int i = 0; i < all.size() && i < 64; i++) {
            Link l = all.get(i);
            String said = w.copied(l.start, l.end).trim();
            info.addAction(new AccessibilityAction(VeinAccess.LINK + i, said.isEmpty() ? l.name : said));
        }
    }

    // ---- Reading again, piece by piece

    private static VeinText reading;
    private static int at;

    static boolean perform(VeinText t, int action, Bundle args) {
        if (action >= VeinAccess.LINK && action < VeinAccess.LINK + 64) {
            ArrayList<Link> all = links(t);
            int i = action - VeinAccess.LINK;
            if (i >= all.size() || t.slot == 0) return false;
            Vein.event(t, VeinAccess.EV_CUSTOM, 11, 0, VeinTextSet.utf8(all.get(i).name));
            return true;
        }
        boolean next = action == AccessibilityNodeInfo.ACTION_NEXT_AT_MOVEMENT_GRANULARITY;
        if (!next && action != AccessibilityNodeInfo.ACTION_PREVIOUS_AT_MOVEMENT_GRANULARITY) return false;
        int g = args == null ? 0 : args.getInt(AccessibilityNodeInfo.ACTION_ARGUMENT_MOVEMENT_GRANULARITY_INT);
        String text = words(t).toString();
        if (text.isEmpty()) return false;
        if (reading != t) { reading = t; at = next ? 0 : text.length(); }
        at = Math.max(0, Math.min(at, text.length()));
        int[] piece = piece(t, text, g, at, next);
        if (piece == null) return false;
        at = next ? piece[1] : piece[0];
        AccessibilityEvent e = AccessibilityEvent.obtain(AccessibilityEvent.TYPE_VIEW_TEXT_TRAVERSED_AT_MOVEMENT_GRANULARITY);
        t.onInitializeAccessibilityEvent(e);
        e.getText().clear();
        e.getText().add(text);
        e.setFromIndex(piece[0]);
        e.setToIndex(piece[1]);
        e.setAction(action);
        e.setMovementGranularity(g);
        if (t.getParent() != null) t.getParent().requestSendAccessibilityEvent(t, e);
        return true;
    }
    /** A text was set again: reading it piece by piece starts anew. */
    static void reset(VeinText t) { if (reading == t) reading = null; }

    /** The piece after `from` (or before it), as start and end; null at the end. */
    private static int[] piece(VeinText t, String text, int g, int from, boolean next) {
        int n = text.length();
        switch (g) {
            case AccessibilityNodeInfo.MOVEMENT_GRANULARITY_CHARACTER: {
                BreakIterator b = BreakIterator.getCharacterInstance();
                b.setText(text);
                if (next) { if (from >= n) return null; int e = b.following(from); return new int[] {from, e == BreakIterator.DONE ? n : e}; }
                if (from <= 0) return null;
                int s = b.preceding(from);
                return new int[] {s == BreakIterator.DONE ? 0 : s, from};
            }
            case AccessibilityNodeInfo.MOVEMENT_GRANULARITY_WORD: {
                BreakIterator b = BreakIterator.getWordInstance();
                b.setText(text);
                if (next) {
                    int s = from;
                    while (s < n && !Character.isLetterOrDigit(text.codePointAt(s))) s += Character.charCount(text.codePointAt(s));
                    if (s >= n) return null;
                    int e = b.following(s);
                    return new int[] {s, e == BreakIterator.DONE ? n : e};
                }
                int e = from;
                while (e > 0 && !Character.isLetterOrDigit(text.codePointBefore(e))) e -= Character.charCount(text.codePointBefore(e));
                if (e <= 0) return null;
                int s = b.preceding(e);
                return new int[] {s == BreakIterator.DONE ? 0 : s, e};
            }
            case AccessibilityNodeInfo.MOVEMENT_GRANULARITY_LINE: {
                Layout l = t.layout();
                VeinTextSet.Words w = t.words();
                // Lines are the layout's when what is read is what is laid out; else paragraphs.
                if (l != null && w != null && text.contentEquals(w.text)) {
                    if (next) {
                        if (from >= n) return null;
                        int line = l.getLineForOffset(from);
                        if (l.getLineStart(line) < from) line++;
                        if (line >= l.getLineCount()) return null;
                        return new int[] {l.getLineStart(line), Math.min(n, l.getLineEnd(line))};
                    }
                    if (from <= 0) return null;
                    int line = l.getLineForOffset(from - 1);
                    return new int[] {l.getLineStart(line), Math.min(from, l.getLineEnd(line))};
                }
                return paragraph(text, from, next);
            }
            case AccessibilityNodeInfo.MOVEMENT_GRANULARITY_PARAGRAPH: return paragraph(text, from, next);
            default: return null;
        }
    }
    private static int[] paragraph(String text, int from, boolean next) {
        int n = text.length();
        if (next) {
            int s = from;
            while (s < n && text.charAt(s) == '\n') s++;
            if (s >= n) return null;
            int e = text.indexOf('\n', s);
            return new int[] {s, e < 0 ? n : e};
        }
        int e = from;
        while (e > 0 && text.charAt(e - 1) == '\n') e--;
        if (e <= 0) return null;
        int s = text.lastIndexOf('\n', e - 1) + 1;
        return new int[] {s, e};
    }
}
