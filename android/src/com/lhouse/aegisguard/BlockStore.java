package com.lhouse.aegisguard;

import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.sqlite.SQLiteDatabase;
import android.database.sqlite.SQLiteOpenHelper;

import java.util.ArrayList;
import java.util.List;

/**
 * SQLite persistence for blocks and settings. Mirrors the desktop daemon's
 * schema: timed blocks can never be removed before their expiry.
 */
public class BlockStore extends SQLiteOpenHelper {

    public static class Block {
        public String domain = "";
        public String mode = "permanent";
        public long expiresAt = 0;
        public long createdAt = 0;

        public boolean isLocked(long now) {
            return "timed".equals(mode) && expiresAt > now;
        }
    }

    private static BlockStore instance;

    public static synchronized BlockStore get(Context context) {
        if (instance == null) instance = new BlockStore(context.getApplicationContext());
        return instance;
    }

    private BlockStore(Context context) {
        super(context, "aegisguard.db", null, 1);
    }

    public static long now() {
        return System.currentTimeMillis() / 1000L;
    }

    @Override
    public void onCreate(SQLiteDatabase db) {
        db.execSQL("CREATE TABLE IF NOT EXISTS blocked_domains("
                + "domain TEXT PRIMARY KEY, mode TEXT NOT NULL DEFAULT 'permanent',"
                + "expires_at INTEGER NOT NULL DEFAULT 0, created_at INTEGER NOT NULL DEFAULT 0)");
        db.execSQL("CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY, value TEXT NOT NULL)");
    }

    @Override
    public void onUpgrade(SQLiteDatabase db, int oldVersion, int newVersion) {}

    /** Adds a block. A timer can only ever be extended, never shortened. */
    public synchronized void upsertBlock(String domain, long seconds) {
        final long now = now();
        final SQLiteDatabase db = getWritableDatabase();
        String mode = seconds > 0 ? "timed" : "permanent";
        long expires = seconds > 0 ? now + seconds : 0;
        boolean exists = false;
        String oldMode = null;
        long oldExpires = 0;
        Cursor c = db.rawQuery("SELECT mode, expires_at FROM blocked_domains WHERE domain=?",
                new String[]{domain});
        if (c.moveToFirst()) {
            exists = true;
            oldMode = c.getString(0);
            oldExpires = c.getLong(1);
        }
        c.close();
        if (seconds <= 0 || (exists && "permanent".equals(oldMode))) {
            mode = "permanent";
            expires = 0;
        } else if (exists) {
            expires = Math.max(oldExpires, expires);
        }
        ContentValues v = new ContentValues();
        v.put("mode", mode);
        v.put("expires_at", expires);
        if (exists) {
            db.update("blocked_domains", v, "domain=?", new String[]{domain});
        } else {
            v.put("domain", domain);
            v.put("created_at", now);
            db.insert("blocked_domains", null, v);
        }
    }

    public synchronized boolean getBlock(String domain, Block out) {
        Cursor c = getReadableDatabase().rawQuery(
                "SELECT domain, mode, expires_at, created_at FROM blocked_domains WHERE domain=?",
                new String[]{domain});
        boolean found = c.moveToFirst();
        if (found) {
            out.domain = c.getString(0);
            out.mode = c.getString(1);
            out.expiresAt = c.getLong(2);
            out.createdAt = c.getLong(3);
        }
        c.close();
        return found;
    }

    /** True when the domain (or any parent domain) is currently blocked. */
    public synchronized boolean isBlocked(String domain, long now) {
        Cursor c = getReadableDatabase().rawQuery(
                "SELECT 1 FROM blocked_domains WHERE (domain=? OR ? LIKE '%.' || domain)"
                        + " AND (mode='permanent' OR expires_at=0 OR expires_at>?) LIMIT 1",
                new String[]{domain, domain, String.valueOf(now)});
        boolean blocked = c.moveToFirst();
        c.close();
        return blocked;
    }

    public synchronized List<Block> listBlocks() {
        List<Block> out = new ArrayList<>();
        Cursor c = getReadableDatabase().rawQuery(
                "SELECT domain, mode, expires_at, created_at FROM blocked_domains"
                        + " ORDER BY created_at ASC", null);
        while (c.moveToNext()) {
            Block b = new Block();
            b.domain = c.getString(0);
            b.mode = c.getString(1);
            b.expiresAt = c.getLong(2);
            b.createdAt = c.getLong(3);
            out.add(b);
        }
        c.close();
        return out;
    }

    /** Removes a block; refuses while its timer runs unless forced. */
    public synchronized boolean removeBlock(String domain, boolean force) {
        Block b = new Block();
        if (!getBlock(domain, b)) return false;
        if (b.isLocked(now()) && !force) return false;
        getWritableDatabase().delete("blocked_domains", "domain=?", new String[]{domain});
        return true;
    }

    public synchronized void removeExpired() {
        getWritableDatabase().execSQL(
                "DELETE FROM blocked_domains WHERE mode='timed' AND expires_at>0 AND expires_at<=?",
                new Object[]{now()});
    }

    public synchronized String getSetting(String key, String def) {
        Cursor c = getReadableDatabase().rawQuery("SELECT value FROM settings WHERE key=?",
                new String[]{key});
        String v = def;
        if (c.moveToFirst()) v = c.getString(0);
        c.close();
        return v;
    }

    public synchronized void setSetting(String key, String value) {
        ContentValues v = new ContentValues();
        v.put("key", key);
        v.put("value", value);
        getWritableDatabase().insertWithOnConflict("settings", null, v,
                SQLiteDatabase.CONFLICT_REPLACE);
    }
}
