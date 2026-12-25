package io.github.atresnjo.vein;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputConnectionWrapper;
import android.widget.ArrayAdapter;
import android.widget.AutoCompleteTextView;
import android.widget.EditText;
import android.widget.HorizontalScrollView;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.SearchView;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.List;

/**
 * Fields with something of their own around the text: a combo box (the system's field that suggests, with a button
 * for the whole list), the system's search view, and a field of tokens, for which Android has no widget: chips in
 * front of a field, made by Return or a comma and removed by a press or by Delete.
 */
public final class VeinControlField extends VeinControl {
    static final int COMBO = 0, SEARCH = 1, TOKENS = 2;

    final int mode;
    private int size = 2;
    private boolean off;
    private String text = "", hint = "";
    private TextView edit;
    private LinearLayout row;
    private GradientDrawable box;
    private ArrayAdapter<String> choices;
    private ImageButton arrow;
    private ArrayList<String> chips;

    private VeinControlField(Context c, int mode, int slot) { super(c, slot); this.mode = mode; }
    public static View make(int mode, int slot) {
        VeinControlField v = new VeinControlField(Vein.context, mode, slot);
        v.ready();
        return v;
    }
    /** field_args, after the choices of a combo box or the tokens. */
    public void set(int size, boolean off, int tintLight, int tintDark, String text, String hint) {
        this.size = size; this.off = off; this.text = some(text); this.hint = some(hint);
        tint(tintLight, tintDark);
        again();
    }
    @Override View field() { return edit; }
    /** Tokens past the end of their field scroll in it. */
    @Override int drags(float x, float y) { return mode == TOKENS && (inner.canScrollHorizontally(1) || inner.canScrollHorizontally(-1)) ? 1 : 0; }

    // ---- The widgets

    @Override View build(Context c) {
        CharSequence typed = mode == TOKENS && edit != null ? edit.getText() : "";
        arrow = null;
        chips = null;
        choices = null;
        View all = mode == SEARCH ? search(c) : mode == COMBO ? combo(c) : tokens(c);
        if (typed.length() > 0) hush(() -> edit.setText(typed));
        return all;
    }

    private View search(Context c) {
        SearchView s = new SearchView(c);
        s.setIconifiedByDefault(false);
        s.setMaxWidth(Integer.MAX_VALUE);
        s.setImeOptions(EditorInfo.IME_ACTION_SEARCH);
        s.setInputType(InputType.TYPE_CLASS_TEXT);
        s.setBackground(round(alpha(label(c), 0.08f), px(24)));
        View plate = part(s, "search_plate");
        if (plate != null) plate.setBackground(null);
        View words = part(s, "search_src_text");
        edit = words instanceof TextView ? (TextView) words : null;
        s.setOnQueryTextListener(new SearchView.OnQueryTextListener() {
            @Override public boolean onQueryTextChange(String now) { typed(now); return true; }
            @Override public boolean onQueryTextSubmit(String now) { submitted(); return true; }
        });
        // The search view itself says nothing of Return in an empty field.
        if (edit != null) edit.setOnEditorActionListener((v, action, key) -> { if (key == null || key.getAction() == KeyEvent.ACTION_DOWN) submitted(); return true; });
        return s;
    }
    private static View part(View in, String name) {
        int id = in.getResources().getIdentifier(name, "id", "android");
        return id == 0 ? null : in.findViewById(id);
    }
    /** The app hears what is typed and has the word on it: its value is shown at once, or once an input method is done composing. */
    private void typed(CharSequence now) {
        if (quiet) return;
        emit(ON_TEXT, 0, utf8(now));
        hush(this::value);
    }
    private boolean composing() {
        CharSequence t = edit.getText();
        if (!(t instanceof Editable)) return false;
        int a = BaseInputConnection.getComposingSpanStart((Editable) t);
        return a >= 0 && a != BaseInputConnection.getComposingSpanEnd((Editable) t);
    }
    private final Runnable settle = () -> hush(this::value);
    private void value() {
        if (edit == null || edit.getText().toString().equals(text)) return;
        removeCallbacks(settle);
        if (composing()) { postDelayed(settle, 200); return; }
        int caret = edit.getSelectionEnd(), all = edit.length();
        if (edit instanceof AutoCompleteTextView) ((AutoCompleteTextView) edit).setText(text, false); else edit.setText(text);
        // The caret stays where it was, or at the end when it was there.
        ((EditText) edit).setSelection(caret < 0 || caret >= all ? text.length() : Math.min(caret, text.length()));
    }
    private void submitted() {
        if (edit != null) leave(edit);
        emit(ON_SUBMIT, 0, null);
    }

    /** The outlined box around the parts of a field, brighter while it has the focus. */
    private LinearLayout boxed(Context c) {
        row = new LinearLayout(c);
        row.setGravity(Gravity.CENTER_VERTICAL);
        box = round(0, dp(8));
        row.setBackground(box);
        edge(false);
        return row;
    }
    private void edge(boolean focused) {
        Context c = row.getContext();
        box.setStroke(px(focused ? 2 : 1), focused ? (tint() != 0 ? tint() : accent(c)) : alpha(label(c), 0.35f));
    }
    private void plain(EditText e) {
        e.setBackground(null);
        e.setPadding(px(12), 0, px(8), 0);
        e.setSingleLine(true);
        e.setInputType(InputType.TYPE_CLASS_TEXT);
        e.setOnFocusChangeListener((v, on) -> edge(on));
        edit = e;
    }

    private View combo(Context c) {
        LinearLayout all = boxed(c);
        AutoCompleteTextView e = new AutoCompleteTextView(c);
        plain(e);
        e.setThreshold(1);
        e.setImeOptions(EditorInfo.IME_ACTION_DONE);
        choices = new ArrayAdapter<>(c, android.R.layout.simple_dropdown_item_1line, new ArrayList<>());
        e.setAdapter(choices);
        e.addTextChangedListener(new Typed() { @Override public void afterTextChanged(Editable now) { typed(now); } });
        all.addView(e, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1));
        arrow = new ImageButton(c, null, 0, 0);
        arrow.setBackground(attrDrawable(c, android.R.attr.selectableItemBackgroundBorderless));
        arrow.setScaleType(ImageView.ScaleType.CENTER);
        arrow.setOnClickListener(v -> {
            // Chosen from the list it is said as if it was typed.
            menu.show(all, now(), "", i -> { if (i < items.size()) { e.setText(items.get(i).text, false); e.setSelection(e.length()); } });
        });
        all.addView(arrow, new LinearLayout.LayoutParams(px(44), LinearLayout.LayoutParams.MATCH_PARENT));
        return all;
    }

    private View tokens(Context c) {
        LinearLayout all = boxed(c);
        all.setMinimumHeight(px(48));
        HorizontalScrollView over = new HorizontalScrollView(c);
        over.setFillViewport(true);
        over.setHorizontalScrollBarEnabled(false);
        over.addView(all, new HorizontalScrollView.LayoutParams(HorizontalScrollView.LayoutParams.WRAP_CONTENT, HorizontalScrollView.LayoutParams.MATCH_PARENT));
        // The box stays where it is while what is in it scrolls.
        all.setBackground(null);
        over.setBackground(box);
        TokenText e = new TokenText(c);
        plain(e);
        e.setMinWidth(px(96));
        e.setImeOptions(EditorInfo.IME_ACTION_DONE);
        e.setOnEditorActionListener((v, action, key) -> { if (key == null || key.getAction() == KeyEvent.ACTION_DOWN) entered(); return true; });
        e.addTextChangedListener(new Typed() { @Override public void afterTextChanged(Editable now) { if (!quiet && now.toString().indexOf(',') >= 0) entered(); } });
        all.addView(e, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.MATCH_PARENT, 1));
        return over;
    }
    private abstract static class Typed implements TextWatcher {
        @Override public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
        @Override public void onTextChanged(CharSequence s, int a, int b, int c) {}
    }

    /** The field after the chips: Delete in front of the first character takes the last chip away. */
    private final class TokenText extends EditText {
        TokenText(Context c) { super(c); }
        private boolean first() { return getSelectionStart() == 0 && getSelectionEnd() == 0 && length() == 0; }
        @Override public boolean onKeyDown(int code, KeyEvent e) {
            if (code == KeyEvent.KEYCODE_DEL && first() && drop()) return true;
            return super.onKeyDown(code, e);
        }
        @Override public InputConnection onCreateInputConnection(EditorInfo info) {
            InputConnection in = super.onCreateInputConnection(info);
            if (in == null) return null;
            return new InputConnectionWrapper(in, false) {
                // Keyboards on the screen delete through this, and not every one sends a key in an empty field.
                @Override public boolean deleteSurroundingText(int before, int after) {
                    if (before > 0 && after == 0 && first() && drop()) return true;
                    return super.deleteSurroundingText(before, after);
                }
            };
        }
    }

    // ---- Tokens

    private ArrayList<String> now() {
        ArrayList<String> all = new ArrayList<>();
        for (Title t : items) all.add(t.text);
        return all;
    }
    private void report(List<String> all) {
        emit(ON_TOKENS, all.size(), strs(all));
        hush(this::show);
    }
    private void entered() {
        ArrayList<String> all = now();
        int had = all.size();
        for (String s : edit.getText().toString().split(",")) if (!s.trim().isEmpty()) all.add(s.trim());
        hush(() -> edit.setText(""));
        if (all.size() > had) report(all);
    }
    private boolean drop() {
        ArrayList<String> all = now();
        if (all.isEmpty() || off) return false;
        all.remove(all.size() - 1);
        report(all);
        return true;
    }
    private View chip(Context c, String s, int i) {
        TextView v = new TextView(c);
        int color = tint() != 0 ? tint() : onChosen();
        v.setText(s);
        v.setTextSize(14);
        v.setTextColor(color);
        v.setSingleLine(true);
        v.setGravity(Gravity.CENTER_VERTICAL);
        v.setPadding(px(12), 0, px(8), 0);
        v.setBackground(round(tint() != 0 ? alpha(tint(), 0.18f) : chosen(), dp(8)));
        v.setCompoundDrawablePadding(px(4));
        v.setCompoundDrawablesRelative(null, null, symbol(c, "xmark", dp(16), color), null);
        v.setEnabled(!off);
        VeinAccess.pressSays(v, VeinAccessWords.word(VeinAccessWords.DELETE));
        v.setOnClickListener(x -> {
            if (off) return;
            ArrayList<String> all = now();
            if (i < all.size()) { all.remove(i); report(all); }
        });
        return v;
    }

    // ---- What the app said

    @Override void show() {
        Context c = inner.getContext();
        if (mode == SEARCH) {
            SearchView s = (SearchView) inner;
            s.setQueryHint(hint);
            s.setEnabled(!off);
            value();
        } else {
            edit.setHint(mode == TOKENS && !items.isEmpty() ? "" : hint);
            edge(edit.hasFocus());
        }
        if (mode == COMBO) {
            AutoCompleteTextView e = (AutoCompleteTextView) edit;
            value();
            ArrayList<String> all = now();
            boolean same = choices.getCount() == all.size();
            for (int i = 0; same && i < all.size(); i++) same = all.get(i).equals(choices.getItem(i));
            // The adapter forgets its whole list while it filters, so another list gets another adapter.
            if (!same && !e.isPopupShowing()) { choices = new ArrayAdapter<>(c, android.R.layout.simple_dropdown_item_1line, all); e.setAdapter(choices); }
            arrow.setEnabled(!off);
            arrow.setContentDescription(hint);
            arrow.setImageDrawable(symbol(c, "chevron.down", dp(20), alpha(secondary(c), off ? 0.38f : 1)));
        }
        if (mode == TOKENS && !now().equals(chips)) {
            while (row.getChildCount() > 1) row.removeViewAt(0);
            chips = now();
            for (int i = 0; i < chips.size(); i++) {
                LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, px(32));
                p.setMarginStart(px(8));
                row.addView(chip(c, chips.get(i), i), i, p);
            }
            HorizontalScrollView over = (HorizontalScrollView) inner;
            if (edit.hasFocus()) over.post(() -> over.fullScroll(getLayoutDirection() == LAYOUT_DIRECTION_RTL ? View.FOCUS_LEFT : View.FOCUS_RIGHT));
        }
        if (edit == null) return;
        edit.setEnabled(!off);
        if (mode != SEARCH) edit.setTextSize(size < 2 ? 14 : size > 2 ? 18 : 16);
        int tint = tint();
        if (tint != 0 && Build.VERSION.SDK_INT >= 29) {
            Drawable d = edit.getTextCursorDrawable();
            if (d != null) { d = d.mutate(); d.setTintList(ColorStateList.valueOf(tint)); edit.setTextCursorDrawable(d); }
            edit.setHighlightColor(alpha(tint, 0.3f));
        }
    }

    @Override long fit(int maxW) { return pack(Math.min(px(240), maxW), px(size < 2 ? 40 : size > 2 ? 56 : 48)); }
}
