package com.lhouse.aegisguard;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.Intent;
import android.net.ConnectivityManager;
import android.net.LinkProperties;
import android.net.Network;
import android.net.VpnService;
import android.os.Build;
import android.os.ParcelFileDescriptor;
import android.util.Log;

import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.util.Locale;

/**
 * Local VpnService that only captures DNS traffic (a virtual DNS server is
 * advertised to the system). Queries are answered locally for blocked
 * domains and pinned search engines, and forwarded upstream otherwise.
 * Regular traffic is never routed through the tunnel.
 */
public class AegisVpnService extends VpnService {

    public static final String ACTION_START = "com.lhouse.aegisguard.action.START";
    public static final String ACTION_STOP = "com.lhouse.aegisguard.action.STOP";

    public static volatile boolean running = false;

    private static final String TAG = "AegisGuard";
    private static final String CHANNEL_ID = "aegisguard";
    private static final int NOTIFICATION_ID = 1001;
    private static final String VIRTUAL_DNS = "10.111.222.2";

    private Thread worker;
    private ParcelFileDescriptor tun;
    private volatile boolean stopping = false;
    private InetAddress upstream;

    @Override
    public void onCreate() {
        super.onCreate();
        createChannel();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent != null && ACTION_STOP.equals(intent.getAction())) {
            stopVpn();
            stopSelf();
            return START_NOT_STICKY;
        }
        startForeground(NOTIFICATION_ID, buildNotification());
        if (tun == null) startVpn();
        return START_STICKY;
    }

    private void createChannel() {
        if (Build.VERSION.SDK_INT >= 26) {
            NotificationChannel ch = new NotificationChannel(CHANNEL_ID, "AegisGuard",
                    NotificationManager.IMPORTANCE_LOW);
            NotificationManager nm =
                    (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
            nm.createNotificationChannel(ch);
        }
    }

    private Notification buildNotification() {
        PendingIntent open = PendingIntent.getActivity(this, 0,
                new Intent(this, MainActivity.class),
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
        Notification.Builder b = Build.VERSION.SDK_INT >= 26
                ? new Notification.Builder(this, CHANNEL_ID)
                : new Notification.Builder(this);
        b.setContentTitle(getString(R.string.app_name))
                .setContentText(getString(R.string.notif_running))
                .setSmallIcon(android.R.drawable.ic_lock_lock)
                .setContentIntent(open)
                .setOngoing(true);
        return b.build();
    }

    private InetAddress findUpstream() {
        try {
            ConnectivityManager cm =
                    (ConnectivityManager) getSystemService(CONNECTIVITY_SERVICE);
            Network n = cm.getActiveNetwork();
            LinkProperties lp = cm.getLinkProperties(n);
            if (lp != null) {
                for (InetAddress a : lp.getDnsServers()) {
                    if (a instanceof Inet4Address) return a;
                }
            }
        } catch (Exception ignored) {
            // fall through to a public resolver
        }
        try {
            return InetAddress.getByName("9.9.9.9");
        } catch (Exception e) {
            return null;
        }
    }

    private void startVpn() {
        try {
            upstream = findUpstream();
            Builder b = new Builder();
            b.setSession("AegisGuard");
            b.addAddress("10.111.222.1", 24);
            b.addDnsServer(VIRTUAL_DNS);
            b.addRoute(VIRTUAL_DNS, 32);
            b.setBlocking(true);
            tun = b.establish();
            if (tun == null) {
                stopSelf();
                return;
            }
            stopping = false;
            worker = new Thread(new Runnable() {
                @Override
                public void run() {
                    runLoop();
                }
            }, "aegis-dns");
            worker.start();
            Log.i(TAG, "DNS shield started, upstream=" + upstream);
        } catch (Exception e) {
            Log.e(TAG, "vpn start failed", e);
            stopSelf();
        }
    }

    private void runLoop() {
        running = true;
        DatagramSocket socket = null;
        try {
            socket = new DatagramSocket();
            protect(socket);
            byte[] buf = new byte[32768];
            FileInputStream in = new FileInputStream(tun.getFileDescriptor());
            FileOutputStream out = new FileOutputStream(tun.getFileDescriptor());
            while (!stopping) {
                int len = in.read(buf);
                if (len <= 0) continue;
                byte[] resp = handlePacket(buf, len, socket);
                if (resp != null) out.write(resp);
            }
        } catch (Exception e) {
            Log.e(TAG, "vpn loop ended", e);
        } finally {
            running = false;
            if (socket != null) socket.close();
            ParcelFileDescriptor t = tun;
            tun = null;
            if (t != null) {
                try {
                    t.close();
                } catch (Exception ignored) {
                }
            }
        }
    }

    /** IPv4 + UDP/53 in, rewritten reply packet out. */
    private byte[] handlePacket(byte[] p, int len, DatagramSocket up) {
        if (len < 28) return null;
        if (((p[0] & 0xff) >> 4) != 4) return null;
        int ihl = (p[0] & 0x0f) * 4;
        if (p[9] != 17) return null; // UDP only
        int udp = ihl;
        if (udp + 8 > len) return null;
        int dstPort = DnsFilter.u16(p, udp + 2);
        if (dstPort != 53) return null;
        int dnsLen = DnsFilter.u16(p, udp + 4) - 8;
        if (dnsLen <= 0 || udp + 8 + dnsLen > len) return null;
        byte[] dns = new byte[dnsLen];
        System.arraycopy(p, udp + 8, dns, 0, dnsLen);
        byte[] resp = processDns(dns, up);
        if (resp == null) return null;

        int total = ihl + 8 + resp.length;
        byte[] r = new byte[total];
        System.arraycopy(p, 0, r, 0, ihl);
        System.arraycopy(p, 16, r, 12, 4); // old dst -> new src
        System.arraycopy(p, 12, r, 16, 4); // old src -> new dst
        r[2] = (byte) (total >> 8);
        r[3] = (byte) total;
        r[8] = 64;
        r[9] = 17;
        r[10] = 0;
        r[11] = 0;
        int sum = 0;
        for (int i = 0; i < ihl; i += 2) sum += DnsFilter.u16(r, i);
        while ((sum >> 16) != 0) sum = (sum & 0xffff) + (sum >> 16);
        int ck = ~sum & 0xffff;
        r[10] = (byte) (ck >> 8);
        r[11] = (byte) ck;
        int u = ihl;
        r[u] = p[u + 2];
        r[u + 1] = p[u + 3]; // source = old destination
        r[u + 2] = p[u];
        r[u + 3] = p[u + 1]; // destination = old source
        int ulen = 8 + resp.length;
        r[u + 4] = (byte) (ulen >> 8);
        r[u + 5] = (byte) ulen;
        r[u + 6] = 0; // IPv4 UDP checksum is optional
        r[u + 7] = 0;
        System.arraycopy(resp, 0, r, u + 8, resp.length);
        return r;
    }

    private byte[] processDns(byte[] q, DatagramSocket up) {
        if (q.length < 12) return null;
        if (DnsFilter.u16(q, 4) != 1) return forward(q, up);
        int[] end = new int[1];
        String name = DnsFilter.parseName(q, 12, end);
        if (name == null || end[0] + 4 > q.length) return forward(q, up);
        final int qtype = DnsFilter.u16(q, end[0]);
        final int qEnd = end[0] + 4;
        final String norm = name.toLowerCase(Locale.ROOT);
        final BlockStore store = BlockStore.get(this);
        final long now = BlockStore.now();

        boolean blocked = store.isBlocked(norm, now);
        if (!blocked && "on".equals(store.getSetting("adult_filter", "off"))) {
            blocked = Blocklists.matches(Blocklists.adult(this), norm);
        }
        if (blocked) {
            if (qtype == 1) return DnsFilter.answer(q, qEnd, false, new byte[4], 60);
            if (qtype == 28) return DnsFilter.answer(q, qEnd, true, new byte[16], 60);
            return DnsFilter.nodata(q, qEnd);
        }
        if ("on".equals(store.getSetting("safesearch", "off"))) {
            final int vip = Blocklists.safesearchIp(norm);
            if (vip != 0) {
                if (qtype == 1) {
                    return DnsFilter.answer(q, qEnd, false, new byte[]{
                            (byte) (vip >> 24), (byte) (vip >> 16), (byte) (vip >> 8), (byte) vip},
                            60);
                }
                if (qtype == 28) return DnsFilter.answer(q, qEnd, true, new byte[16], 60);
                return DnsFilter.nodata(q, qEnd);
            }
        }
        return forward(q, up);
    }

    private byte[] forward(byte[] q, DatagramSocket up) {
        if (upstream == null || up == null) return DnsFilter.servfail(q, q.length);
        try {
            synchronized (up) {
                up.setSoTimeout(2500);
                up.send(new DatagramPacket(q, q.length, upstream, 53));
                byte[] rb = new byte[4096];
                DatagramPacket rp = new DatagramPacket(rb, rb.length);
                up.receive(rp);
                byte[] out = new byte[rp.getLength()];
                System.arraycopy(rb, 0, out, 0, rp.getLength());
                return out;
            }
        } catch (Exception e) {
            return DnsFilter.servfail(q, q.length);
        }
    }

    private void stopVpn() {
        stopping = true;
        ParcelFileDescriptor t = tun;
        if (t != null) {
            try {
                t.close(); // unblocks the pending read()
            } catch (Exception ignored) {
            }
        }
        if (worker != null) {
            try {
                worker.join(2000);
            } catch (InterruptedException ignored) {
            }
            worker = null;
        }
        tun = null;
        running = false;
    }

    @Override
    public void onRevoke() {
        stopVpn();
        stopSelf();
    }

    @Override
    public void onDestroy() {
        stopVpn();
        super.onDestroy();
    }
}
