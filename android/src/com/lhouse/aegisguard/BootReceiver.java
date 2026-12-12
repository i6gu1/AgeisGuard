package com.lhouse.aegisguard;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.net.VpnService;
import android.os.Build;

/** Restarts the DNS shield after a reboot when VPN consent is still valid. */
public class BootReceiver extends BroadcastReceiver {

    @Override
    public void onReceive(Context context, Intent intent) {
        if (intent == null || !Intent.ACTION_BOOT_COMPLETED.equals(intent.getAction())) return;
        if (VpnService.prepare(context) != null) return; // consent was revoked
        Intent i = new Intent(context, AegisVpnService.class)
                .setAction(AegisVpnService.ACTION_START);
        if (Build.VERSION.SDK_INT >= 26) context.startForegroundService(i);
        else context.startService(i);
    }
}
