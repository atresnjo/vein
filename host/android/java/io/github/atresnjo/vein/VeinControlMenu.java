package io.github.atresnjo.vein;

import android.os.Build;
import android.view.ContextThemeWrapper;
import android.view.Gravity;
import android.view.Menu;
import android.view.MenuItem;
import android.view.View;
import android.widget.PopupMenu;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.List;
import java.util.function.IntConsumer;

/**
 * The menu of a control: the entries as native/native.blood's `Menu` wrote them. Navigation's `VeinNavBar.entries` turns
 * them into the system's menu, for its bars and for controls alike; here are the entry a pop-up button shows as chosen,
 * and menus of plain texts.
 */
final class VeinControlMenu {
    private static final int ITEM = 1, CHECKED = 1;

    /** The bytes of the entries, or null. */
    byte[] all;
    /** The entry chosen, as a pop-up button's; -1 for none. */
    int chosen = -1;
    private PopupMenu open;

    /** `"symbol|Title"` of the entry `id`, "" when there is none. */
    String title(int id) {
        if (all == null) return "";
        ByteBuffer r = ByteBuffer.wrap(all).order(ByteOrder.LITTLE_ENDIAN);
        while (r.remaining() >= 12) {
            int kind = r.getInt(), which = r.getInt();
            r.getInt();
            String title = VeinNavBar.str(r);
            VeinNavBar.str(r);
            if (kind == ITEM && which == id) return title;
        }
        return "";
    }
    /** The entries with the chosen one checked. */
    private byte[] marked() {
        if (chosen < 0 || all == null) return all;
        byte[] b = all.clone();
        ByteBuffer r = ByteBuffer.wrap(b).order(ByteOrder.LITTLE_ENDIAN);
        while (r.remaining() >= 12) {
            int kind = r.getInt(), which = r.getInt(), at = r.position(), flags = r.getInt();
            if (kind == ITEM && which == chosen) r.putInt(at, flags | CHECKED);
            VeinNavBar.str(r);
            VeinNavBar.str(r);
        }
        return b;
    }

    /** Opens it at `anchor`; `chose` hears the id of the entry picked. */
    void show(View anchor, IntConsumer chose) { open(anchor, m -> VeinNavBar.entries(m, marked(), chose)); }
    /** A menu of plain texts, each with the same symbol; `chose` hears the place of the one picked. */
    void show(View anchor, List<String> texts, String symbol, IntConsumer chose) {
        open(anchor, m -> {
            for (int i = 0; i < texts.size(); i++) {
                final int at = i;
                MenuItem it = m.add(0, Menu.NONE, i, texts.get(i));
                it.setIcon(VeinControl.symbol(VeinControl.themed(), symbol, VeinControl.dp(24), VeinNav.onSurfaceVariant()));
                it.setOnMenuItemClickListener(x -> { chose.accept(at); return true; });
            }
        });
    }
    private void open(View anchor, VeinMenu.Fill fill) {
        if (anchor.getWindowToken() == null) return;
        if (open != null) open.dismiss();
        PopupMenu p = new PopupMenu(new ContextThemeWrapper(Vein.context, VeinNav.popupTheme()), anchor, Gravity.START);
        fill.into(p.getMenu());
        if (Build.VERSION.SDK_INT >= 29) p.setForceShowIcon(true);
        p.setOnDismissListener(d -> { if (open == d) open = null; });
        open = p;
        p.show();
    }
}
