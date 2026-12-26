package io.github.atresnjo.vein;

import android.content.BroadcastReceiver;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.os.Build;

/**
 * What the system tells the app while it may not be running: the time of a planned notice came, a notice's button was
 * pressed, the share sheet's choice. The manifest names it, not exported (tools/android/vein.sh). It touches nothing of
 * the host's, which may not be loaded.
 */
public final class VeinSystemAlarm extends BroadcastReceiver {
    static final String CHOSEN = ".vein.SHARED";

    @Override public void onReceive(Context c, Intent i) {
        String action = i.getAction();
        if (action == null) return;
        String own = c.getPackageName();
        if (action.equals(own + VeinSystemNotice.FIRE)) VeinSystemNotice.fire(c, i.getStringExtra(VeinSystemNotice.ID));
        else if (action.equals(own + VeinSystemNotice.TAP)) VeinSystemNotice.heard(c, i);
        else if (action.equals(own + CHOSEN)) VeinSystemShare.chose(chosen(i));
    }

    @SuppressWarnings("deprecation")
    private static ComponentName chosen(Intent i) {
        return Build.VERSION.SDK_INT >= 33 ? i.getParcelableExtra(Intent.EXTRA_CHOSEN_COMPONENT, ComponentName.class) : i.getParcelableExtra(Intent.EXTRA_CHOSEN_COMPONENT);
    }
}
