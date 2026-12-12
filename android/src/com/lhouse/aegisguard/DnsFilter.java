package com.lhouse.aegisguard;

/** Minimal DNS wire-format helpers: parse questions, synthesize answers. */
public final class DnsFilter {

    private DnsFilter() {}

    public static int u16(byte[] p, int o) {
        return ((p[o] & 0xff) << 8) | (p[o + 1] & 0xff);
    }

    /** Parses a (possibly compressed) name. Returns null when malformed. */
    public static String parseName(byte[] p, int off, int[] endOut) {
        StringBuilder sb = new StringBuilder();
        int end = -1;
        int jumps = 0;
        while (true) {
            if (off < 0 || off >= p.length) return null;
            int len = p[off] & 0xff;
            if (len == 0) {
                off++;
                if (end < 0) end = off;
                break;
            }
            if ((len & 0xc0) == 0xc0) {
                if (off + 1 >= p.length) return null;
                int ptr = ((len & 0x3f) << 8) | (p[off + 1] & 0xff);
                if (end < 0) end = off + 2;
                off = ptr;
                if (++jumps > 20) return null;
                continue;
            }
            if (off + 1 + len > p.length) return null;
            if (sb.length() > 0) sb.append('.');
            for (int i = 0; i < len; i++) sb.append((char) (p[off + 1 + i] & 0xff));
            off += len + 1;
        }
        if (endOut != null) endOut[0] = end;
        return sb.toString();
    }

    /** Answer with a single A/AAAA record. */
    public static byte[] answer(byte[] q, int qEnd, boolean aaaa, byte[] rdata, int ttl) {
        byte[] r = new byte[qEnd + 12 + rdata.length];
        System.arraycopy(q, 0, r, 0, qEnd);
        r[2] = (byte) 0x81;                       // QR=1, RD=1
        r[3] = (byte) 0x80;                       // RA=1, RCODE=0
        r[6] = 0; r[7] = 1;                       // ANCOUNT
        r[8] = 0; r[9] = 0; r[10] = 0; r[11] = 0; // NSCOUNT, ARCOUNT
        int o = qEnd;
        r[o++] = (byte) 0xC0; r[o++] = 0x0C;      // name -> question
        r[o++] = 0; r[o++] = (byte) (aaaa ? 28 : 1);
        r[o++] = 0; r[o++] = 1;                   // class IN
        r[o++] = 0; r[o++] = 0; r[o++] = 0; r[o++] = (byte) ttl;
        r[o++] = 0; r[o++] = (byte) rdata.length;
        System.arraycopy(rdata, 0, r, o, rdata.length);
        return r;
    }

    /** NOERROR with no answers (NODATA) for record types we do not map. */
    public static byte[] nodata(byte[] q, int qEnd) {
        byte[] r = new byte[qEnd];
        System.arraycopy(q, 0, r, 0, qEnd);
        r[2] = (byte) 0x81;
        r[3] = (byte) 0x80;
        r[6] = 0; r[7] = 0; r[8] = 0; r[9] = 0; r[10] = 0; r[11] = 0;
        return r;
    }

    /** SERVFAIL reply keeping the question echo. */
    public static byte[] servfail(byte[] q, int len) {
        byte[] r = new byte[len];
        System.arraycopy(q, 0, r, 0, len);
        r[2] = (byte) 0x81;
        r[3] = (byte) 0x82; // RA=1, RCODE=2
        r[6] = 0; r[7] = 0; r[8] = 0; r[9] = 0; r[10] = 0; r[11] = 0;
        return r;
    }
}
