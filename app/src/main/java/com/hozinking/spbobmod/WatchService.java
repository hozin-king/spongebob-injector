package com.hozinking.spbobmod;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Context;
import android.content.pm.ServiceInfo;
import android.content.Intent;
import android.content.SharedPreferences;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.util.Log;

/**
 * Auto-inject: polling tiap ~2 detik `pidof <package game>` untuk KEDUA game
 * (BFBB + Cosmic Shake).
 * - PID baru ketemu & belum di-inject -> inject otomatis -> menu ImGui
 *   muncul sendiri di game (payload auto-tampil saat pertama load).
 * - Game ditutup (pidof kosong) -> reset.
 * Izin floating window/overlay dideklarasikan di manifest; menu fitur adalah floating ImGui di dalam game.
 *
 * Foreground service + notifikasi persisten agar tidak di-kill sistem.
 * Toggle "Auto-inject" di MainActivity (default ON).
 * (Diadaptasi dari hozin-hcr-mod WatchService — tanpa OverlayService.)
 */
public class WatchService extends Service {     public static void start(Context ctx) { try { Intent i = new Intent(ctx, WatchService.class); if (Build.VERSION.SDK_INT >= 26) ctx.startForegroundService(i); else ctx.startService(i); } catch (Throwable ignored) { } }

    private static final String TAG = "SpBobMod";
    private static final String CH_ID = "spbobmod_watch";
    private static final long POLL_MS = 2000;

    private Handler handler;
    private Runnable poller;
    private volatile boolean injecting = false;
    private final java.util.concurrent.atomic.AtomicBoolean ticking = new java.util.concurrent.atomic.AtomicBoolean(false);
    // Retry auto-inject per game: {pid, percobaan, waktuCobaLagiMs}. Dulu PID
    // ditandai "sudah ditangani" SEBELUM inject, jadi sekali gagal (mis. libUE4
    // belum dimuat / kalah rebutan lock) PID itu tidak pernah dicoba lagi.
    private final java.util.Map<Integer, long[]> retryState = new java.util.HashMap<>();
    /** Hitungan poll beruntun saat KEDUA game tidak jalan — cleanup jejak .so
     *  hanya setelah 2x poll mati (anti-blip pidof & anti-balapan). */
    private int deadTicks = 0;
    /** PID terakhir per game (dipakai untuk deteksi PID baru). */
    private int lastPidBfbb = -1;
    private int lastPidTcs = -1;

    @Override
    public void onCreate() {
        super.onCreate();
        // JANGAN tampilkan logo di sini: WatchService jalan sejak aplikasi dibuka; logo hanya dari tombol Main.
        startFg();
        handler = new Handler(Looper.getMainLooper());
        poller = new Runnable() {
            @Override public void run() {
                new Thread(() -> tick()).start();
                handler.postDelayed(this, POLL_MS);
            }
        };
        handler.post(poller);
        Log.i(TAG, "WatchService jalan (auto-inject aktif, 2 game)");
    }

    private void startFg() {
        NotificationManager nm = getSystemService(NotificationManager.class);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            nm.createNotificationChannel(new NotificationChannel(
                    CH_ID, "SpongeBob Mod Auto-inject", NotificationManager.IMPORTANCE_MIN));
        }
        Notification.Builder nb = Build.VERSION.SDK_INT >= Build.VERSION_CODES.O
                ? new Notification.Builder(this, CH_ID)
                : new Notification.Builder(this);
        Notification n = nb.setContentTitle("SpongeBob Mod aktif")
                .setContentText("Auto-inject berjalan (BFBB + Cosmic Shake)")
                .setSmallIcon(android.R.drawable.ic_menu_manage)
                .build();
        try {
            // Android 14+ (targetSdk 35): tipe FGS wajib eksplisit, samakan
            // dengan foregroundServiceType=specialUse di manifest.
            if (Build.VERSION.SDK_INT >= 34) {
                startForeground(2, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE);
            } else {
                startForeground(2, n);
            }
        } catch (Exception e) {
            // Jangan crash: polling tetap jalan, sistem mungkin membatasi.
            Log.w(TAG, "startForeground gagal: " + e);
        }
    }

    private SharedPreferences prefs() {
        return getSharedPreferences(ModInjector.PREFS, Context.MODE_PRIVATE);
    }

    private void tick() {
        if (!ticking.compareAndSet(false, true)) return;
        try { tickLocked(); } finally { ticking.set(false); }
    }
    private void tickLocked() {
        if (injecting) { if (!FloatingLogoService.isShowing()) FloatingLogoService.show(this); return; }
        // Logo TIDAK muncul hanya karena game terdeteksi; harus ketuk Main dulu.

        boolean anyRunning = false;
        java.util.List<GameProfile.Profile> order = new java.util.ArrayList<>();
        String sel = ModInjector.selectedPackage(this);
        for (GameProfile.Profile p : GameProfile.ALL) if (p.packageName.equals(sel)) order.add(p);
        for (GameProfile.Profile p : GameProfile.ALL) if (!p.packageName.equals(sel)) order.add(p);
        for (GameProfile.Profile p : order) {
            int pid = RootUtil.pidOf(p.packageName);
            int lastPid = (p.id == 1) ? lastPidBfbb : lastPidTcs;
            if (pid <= 0) {
                if (lastPid != -1) {
                    setLastPid(p.id, -1);
                    Log.i(TAG, p.label + " ditutup");
                }
                continue;
            }
            anyRunning = true;
            // Game terdeteksi: logo hanya tampil bila sesi Main aktif (show menolak bila belum ketuk Main).
            FloatingLogoService.show(this);
            if (!prefs().getBoolean("auto_inject", true)) continue;
            if (pid == lastPid) continue; // sudah ditangani

            synchronized (retryState) {
                long[] rs = retryState.get(p.id);
                if (rs != null && rs[0] == pid) {
                    if (rs[1] >= 5) {
                        // 5x gagal untuk PID ini: berhenti mencoba agar tidak
                        // meng-attach berulang; logo floating tetap tampil dan
                        // tombol Main masih bisa inject manual (mengantre).
                        setLastPid(p.id, pid);
                        continue;
                    }
                    if (System.currentTimeMillis() < rs[2]) continue;
                }
            }
            // PID baru -> inject otomatis di background.
            final int fpid = pid;
            Log.i(TAG, p.label + " dibuka (pid " + pid + ") — auto-inject...");
            injecting = true;
            final GameProfile.Profile fp = p;
            new Thread(() -> {
                try {
                    ModInjector.InjectResult r = ModInjector.inject(
                            WatchService.this, fp.packageName,
                            s -> Log.i(TAG, "[auto " + fp.label + "] " + s), 60);
                    if (r.statusJson != null && !r.statusJson.isEmpty()
                            && r.statusJson.contains("\"injected\":true")) {
                        setLastPid(fp.id, fpid);
                        synchronized (retryState) { retryState.remove(fp.id); }
                        Log.i(TAG, "[auto " + fp.label + "] payload jalan, menu ImGui muncul di game");
                    } else {
                        synchronized (retryState) {
                            long[] rs = retryState.get(fp.id);
                            long attempts = (rs != null && rs[0] == fpid) ? rs[1] + 1 : 1;
                            retryState.put(fp.id, new long[]{fpid, attempts,
                                    System.currentTimeMillis() + 15000});
                            Log.i(TAG, "[auto " + fp.label + "] inject belum berhasil (percobaan "
                                    + attempts + "/5); dicoba lagi 15 dtk lagi. Logo floating tetap tampil.");
                        }
                    }
                } finally {
                    injecting = false;
                }
            }).start();
            return; // satu game per tick (anti-rebutan attach)
        }
        if (!anyRunning) {
            if (FloatingLogoService.isArmedForGame(this)
                    && System.currentTimeMillis() - FloatingLogoService.armedAtMs(this) > 120000) {
                FloatingLogoService.disarm(this);
            }
            // Kedua game mati 2x poll beruntun -> hapus jejak .so staging.
            // (Bukan langsung: anti-blip pidof & anti-balapan dengan inject.)
            if (++deadTicks == 2) {
                cleanupStagingIfGamesDead();
                // Game sudah ditutup: matikan gerbang logo agar tidak
                // melayang di home screen. Jeda 120 dtk sejak ketuk Main
                // agar launch game yang lambat tidak keburu dimatikan.
                if (FloatingLogoService.isArmedForGame(this)
                        && System.currentTimeMillis() - FloatingLogoService.armedAtMs(this) > 120000) {
                    FloatingLogoService.disarm(this);
                }
            }
        } else {
            deadTicks = 0;
        }
    }

    private void setLastPid(int gameId, int pid) {
        if (gameId == 1) lastPidBfbb = pid; else lastPidTcs = pid;
    }

    /** Hapus jejak .so staging HANYA bila kedua game benar-benar mati dan
     *  tidak ada inject yang sedang berjalan. Verifikasi ulang tepat sebelum
     *  hapus agar tidak balapan dengan auto-inject yang mungkin baru
     *  men-stage ulang (game dibuka lagi dalam jeda poll). Bila dilewati,
     *  deadTicks di-reset agar dicoba lagi 2 poll berikutnya. */
    private void cleanupStagingIfGamesDead() {
        if (injecting) {
            Log.i(TAG, "cleanup staging ditunda (inject jalan)");
            deadTicks = 0;
            return;
        }
        for (GameProfile.Profile p : GameProfile.ALL) {
            if (RootUtil.pidOf(p.packageName) > 0) {
                Log.i(TAG, "cleanup staging ditunda (game hidup lagi)");
                deadTicks = 0;
                return;
            }
        }
        ModInjector.cleanupStaging(s -> Log.i(TAG, "[cleanup] " + s));
    }

    @Override
    public void onDestroy() {
        if (handler != null && poller != null) handler.removeCallbacks(poller);
        Log.i(TAG, "WatchService berhenti");
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) { return null; }
}
