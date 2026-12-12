package com.lhouse.aegisguard;

import android.app.Activity;
import android.content.Intent;
import android.net.VpnService;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.CompoundButton;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.Spinner;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;

import java.util.List;

public class MainActivity extends Activity {

    private static final int REQ_VPN = 1;

    private BlockStore store;
    private TextView statusText;
    private Button vpnButton;
    private EditText domainInput;
    private Spinner durationSpinner;
    private LinearLayout blocksList;
    private Switch adultSwitch;
    private Switch safeSwitch;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable ticker = new Runnable() {
        @Override
        public void run() {
            store.removeExpired();
            refresh();
            handler.postDelayed(this, 1000);
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_main);
        store = BlockStore.get(this);

        statusText = findViewById(R.id.status_text);
        vpnButton = findViewById(R.id.btn_vpn);
        domainInput = findViewById(R.id.input_domain);
        durationSpinner = findViewById(R.id.spinner_duration);
        blocksList = findViewById(R.id.blocks_list);
        adultSwitch = findViewById(R.id.switch_adult);
        safeSwitch = findViewById(R.id.switch_safe);

        ArrayAdapter<CharSequence> adapter = ArrayAdapter.createFromResource(this,
                R.array.durations, android.R.layout.simple_spinner_item);
        adapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        durationSpinner.setAdapter(adapter);

        vpnButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                toggleVpn();
            }
        });
        findViewById(R.id.btn_block).setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                addBlock();
            }
        });
        adultSwitch.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
            @Override
            public void onCheckedChanged(CompoundButton buttonView, boolean on) {
                store.setSetting("adult_filter", on ? "on" : "off");
            }
        });
        safeSwitch.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
            @Override
            public void onCheckedChanged(CompoundButton buttonView, boolean on) {
                store.setSetting("safesearch", on ? "on" : "off");
            }
        });

        handler.post(ticker);
    }

    @Override
    protected void onDestroy() {
        handler.removeCallbacks(ticker);
        super.onDestroy();
    }

    private void toggleVpn() {
        if (AegisVpnService.running) {
            startService(new Intent(this, AegisVpnService.class)
                    .setAction(AegisVpnService.ACTION_STOP));
            handler.postDelayed(new Runnable() {
                @Override
                public void run() {
                    refresh();
                }
            }, 500);
            return;
        }
        Intent prep = VpnService.prepare(this);
        if (prep != null) startActivityForResult(prep, REQ_VPN);
        else startVpnService();
    }

    private void startVpnService() {
        Intent i = new Intent(this, AegisVpnService.class)
                .setAction(AegisVpnService.ACTION_START);
        if (Build.VERSION.SDK_INT >= 26) startForegroundService(i);
        else startService(i);
        handler.postDelayed(new Runnable() {
            @Override
            public void run() {
                refresh();
            }
        }, 800);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (requestCode == REQ_VPN && resultCode == RESULT_OK) startVpnService();
    }

    private void addBlock() {
        String domain = normalize(domainInput.getText().toString());
        if (domain.isEmpty()) {
            Toast.makeText(this, R.string.invalid_domain, Toast.LENGTH_SHORT).show();
            return;
        }
        store.upsertBlock(domain, durationSeconds(durationSpinner.getSelectedItemPosition()));
        domainInput.setText("");
        refresh();
        Toast.makeText(this, getString(R.string.blocked_toast, domain), Toast.LENGTH_SHORT).show();
        if (!AegisVpnService.running) {
            Toast.makeText(this, R.string.start_vpn_hint, Toast.LENGTH_LONG).show();
        }
    }

    private static String normalize(String raw) {
        String s = raw.trim().toLowerCase();
        int p = s.indexOf("://");
        if (p >= 0) s = s.substring(p + 3);
        p = s.indexOf('/');
        if (p >= 0) s = s.substring(0, p);
        p = s.indexOf(':');
        if (p >= 0) s = s.substring(0, p);
        if (s.startsWith("www.")) s = s.substring(4);
        return s.matches("[a-z0-9][a-z0-9.-]*\\.[a-z0-9-]+") ? s : "";
    }

    private static long durationSeconds(int position) {
        switch (position) {
            case 1: return 3600;
            case 2: return 4 * 3600;
            case 3: return 24 * 3600;
            case 4: return 7 * 24 * 3600;
            default: return 0; // permanent
        }
    }

    private static String formatDuration(long seconds) {
        long h = seconds / 3600;
        long m = (seconds % 3600) / 60;
        long s = seconds % 60;
        return String.format("%02d:%02d:%02d", h, m, s);
    }

    private void refresh() {
        final boolean running = AegisVpnService.running;
        statusText.setText(running ? R.string.status_running : R.string.status_stopped);
        statusText.setTextColor(running ? 0xFF22C55E : 0xFFEF4444);
        vpnButton.setText(running ? R.string.stop_protection : R.string.start_protection);
        adultSwitch.setChecked("on".equals(store.getSetting("adult_filter", "off")));
        safeSwitch.setChecked("on".equals(store.getSetting("safesearch", "off")));
        rebuildBlocks();
    }

    private void rebuildBlocks() {
        blocksList.removeAllViews();
        final List<BlockStore.Block> blocks = store.listBlocks();
        final long now = BlockStore.now();
        if (blocks.isEmpty()) {
            TextView tv = new TextView(this);
            tv.setText(R.string.no_blocks);
            tv.setTextColor(0xFF8FA3C0);
            tv.setPadding(8, 16, 8, 16);
            blocksList.addView(tv);
            return;
        }
        LayoutInflater inflater = LayoutInflater.from(this);
        for (BlockStore.Block b : blocks) {
            View row = inflater.inflate(R.layout.block_row, blocksList, false);
            TextView domain = row.findViewById(R.id.row_domain);
            TextView remaining = row.findViewById(R.id.row_remaining);
            Button remove = row.findViewById(R.id.row_remove);

            domain.setText(b.domain);
            final boolean locked = b.isLocked(now);
            if ("permanent".equals(b.mode)) {
                remaining.setText(R.string.permanent);
            } else if (locked) {
                remaining.setText(getString(R.string.remaining_fmt,
                        formatDuration(b.expiresAt - now)));
            } else {
                remaining.setText(R.string.expired);
            }
            remove.setText(locked ? R.string.locked : R.string.remove);
            remove.setEnabled(!locked);
            final String blockedDomain = b.domain;
            remove.setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    if (!store.removeBlock(blockedDomain, false)) {
                        Toast.makeText(MainActivity.this, R.string.unblock_refused,
                                Toast.LENGTH_SHORT).show();
                    }
                    refresh();
                }
            });
            blocksList.addView(row);
        }
    }
}
