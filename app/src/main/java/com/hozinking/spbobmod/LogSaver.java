package com.hozinking.spbobmod;

import android.content.Context;
import android.content.pm.PackageInfo;

import java.io.File;
import java.io.FileWriter;
import java.text.SimpleDateFormat;
import java.util.Arrays;
import java.util.Comparator;
import java.util.Date;
import java.util.Locale;

/**
 * Simpan log tiap run inject ke file — satu file per run — di folder
 * log milik aplikasi sendiri (tanpa izin storage tambahan):
 *   /sdcard/Android/data/com.hozinking.spbobmod/files/logs/spbob-log-YYYY-MM-DD_HH-mm-ss.txt
 * (getExternalFilesDir — user bisa ambil file-nya pakai file manager /
 * MT Manager dan kirim ke pengembang.)
 * Isi file: header run, log inject, status JSON, boot JSON payload,
 * dan dump logcat tag SpBobMod (log payload — tempat baris
 * "predikat death ..." muncul saat diagnosis god mode).
 * Gagal simpan TIDAK PERNAH menggagalkan inject (fail-soft):
 * semua I/O di-try/catch dan mengembalikan null.
 */
public final class LogSaver {
    private LogSaver() {}

    private static final String LOG_DIR = "logs";
    private static final String LOG_PREFIX = "spbob-log-";
    /** Simpan N file log terbaru; yang lebih lama dihapus otomatis. */
    private static final int KEEP_LAST = 20;

    /**
     * Simpan log satu run inject.
     * @return file yang ditulis, atau null bila gagal (mis. storage tidak ada).
     */
    public static File saveRunLog(Context ctx, String pkg,
                                  String runLog, String statusJson) {
        try {
            File dir = ctx.getExternalFilesDir(LOG_DIR);
            if (dir == null) return null;
            if (!dir.exists() && !dir.mkdirs()) return null;

            String stamp = new SimpleDateFormat("yyyy-MM-dd_HH-mm-ss",
                    Locale.US).format(new Date());
            File out = new File(dir, LOG_PREFIX + stamp + ".txt");

            StringBuilder sb = new StringBuilder();
            sb.append("Hozin SpongeBob Mod — log run inject\n");
            sb.append("Waktu: ").append(new SimpleDateFormat(
                    "yyyy-MM-dd HH:mm:ss", Locale.US).format(new Date())).append('\n');
            sb.append("Aplikasi: ").append(appVersion(ctx)).append('\n');
            sb.append("Game: ").append(pkg).append("\n\n");

            sb.append("--- log inject ---\n");
            sb.append(runLog == null || runLog.isEmpty() ? "(kosong)\n" : runLog);
            sb.append("\n--- status JSON ---\n");
            sb.append(statusJson == null || statusJson.isEmpty()
                    ? "(tidak ada)\n" : statusJson).append('\n');

            sb.append("\n--- boot JSON (payload) ---\n");
            RootUtil.Result b = RootUtil.su("cat " + ModInjector.BOOT_PATH
                    + " 2>/dev/null");
            sb.append(b.code == 0 && !b.out.trim().isEmpty()
                    ? b.out : "(tidak ada)\n");

            sb.append("\n--- logcat SpBobMod (payload, 200 baris terakhir) ---\n");
            RootUtil.Result lc = RootUtil.su(
                    "logcat -d -s SpBobMod 2>/dev/null | tail -n 200");
            sb.append(lc.code == 0 && !lc.out.trim().isEmpty()
                    ? lc.out : "(tidak ada / gagal baca)\n");

            FileWriter w = new FileWriter(out);
            w.write(sb.toString());
            w.close();
            pruneOld(dir);
            return out;
        } catch (Exception e) {
            return null;
        }
    }

    /** Hapus file log lama — simpan hanya KEEP_LAST file terbaru. */
    private static void pruneOld(File dir) {
        try {
            File[] files = dir.listFiles((d, name) ->
                    name.startsWith(LOG_PREFIX) && name.endsWith(".txt"));
            if (files == null || files.length <= KEEP_LAST) return;
            Arrays.sort(files, Comparator.comparing(File::getName));
            for (int i = 0; i < files.length - KEEP_LAST; i++) {
                files[i].delete();
            }
        } catch (Exception ignored) { /* prune gagal = biarkan, bukan fatal */ }
    }

    private static String appVersion(Context ctx) {
        try {
            PackageInfo pi = ctx.getPackageManager()
                    .getPackageInfo(ctx.getPackageName(), 0);
            return (pi.versionName != null ? pi.versionName : "?")
                    + " (code " + pi.versionCode + ")";
        } catch (Exception e) {
            return "?";
        }
    }
}
