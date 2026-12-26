package io.github.atresnjo.vein;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;

/**
 * The device started again, or the app was updated: the planned notices' alarms are gone, and are set again. Apart from
 * VeinSystemAlarm because it has to be exported, and only the system sends what it hears.
 */
public final class VeinSystemBoot extends BroadcastReceiver {
    @Override public void onReceive(Context c, Intent i) {
        String a = i.getAction();
        if (Intent.ACTION_BOOT_COMPLETED.equals(a) || Intent.ACTION_MY_PACKAGE_REPLACED.equals(a)) VeinSystemNotice.restart(c);
    }
}
