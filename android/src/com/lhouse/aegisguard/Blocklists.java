package com.lhouse.aegisguard;

import android.content.Context;

import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.util.HashSet;
import java.util.Locale;
import java.util.Set;

/** Bundled adult-domain list plus the SafeSearch pinning table. */
public final class Blocklists {

    private static Set<String> adult;

    private Blocklists() {}

    public static synchronized Set<String> adult(Context context) {
        if (adult == null) {
            adult = new HashSet<>();
            try (BufferedReader r = new BufferedReader(
                    new InputStreamReader(context.getAssets().open("adult_domains.txt")))) {
                String line;
                while ((line = r.readLine()) != null) {
                    line = line.trim();
                    if (line.isEmpty() || line.startsWith("#")) continue;
                    String[] parts = line.split("\\s+");
                    if (parts.length >= 2) adult.add(parts[1].toLowerCase(Locale.ROOT));
                }
            } catch (Exception ignored) {
                // An empty list simply means no adult filtering.
            }
        }
        return adult;
    }

    /** Suffix match: blocking "example.com" also blocks "www.example.com". */
    public static boolean matches(Set<String> set, String domain) {
        String d = domain;
        while (true) {
            if (set.contains(d)) return true;
            int dot = d.indexOf('.');
            if (dot < 0) return false;
            d = d.substring(dot + 1);
        }
    }

    private static int ip(String dotted) {
        String[] p = dotted.split("\\.");
        return (Integer.parseInt(p[0]) << 24) | (Integer.parseInt(p[1]) << 16)
                | (Integer.parseInt(p[2]) << 8) | Integer.parseInt(p[3]);
    }

    /** 0 when not a mapped search engine, else the IPv4 SafeSearch VIP. */
    public static int safesearchIp(String domain) {
        final String d = domain;
        if (d.equals("google.com") || d.endsWith(".google.com") || d.startsWith("google.")
                || d.contains(".google.")) {
            return ip("216.239.38.120");
        }
        if (d.equals("bing.com") || d.endsWith(".bing.com")) return ip("204.79.197.220");
        if (d.equals("youtube.com") || d.endsWith(".youtube.com") || d.equals("youtu.be")) {
            return ip("216.239.38.119");
        }
        return 0;
    }
}
