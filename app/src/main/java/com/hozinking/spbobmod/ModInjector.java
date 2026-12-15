package com.hozinking.spbobmod;

import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;

import java.io.File;
import java.io.FileWriter;

/**
 * Logika inject payload ke game SpongeBob — dipakai MainActivity
 * (tombol "Main" per game) dan WatchService (auto-inject).
 *
 * Alur tombol "Main" (dua kasus, keduanya WAJIB berfungsi):
 *  1. Game BELUM jalan: luncurkan game (Intent) -> tunggu proses +
 *     libUE4.so -> inject otomatis -> menu ImGui muncul sendiri di game.
 *  2. Game SUDAH jalan: inject langsung; bila payload SUDAH ter-inject
 *     (status segar), jangan inject dua kali — cukup tampilkan lagi menu
 *     ImGui lewat cmd.json {"menu_visible":true}.
 * Gagal inject (game belum siap / pola tidak cocok / root tidak ada):
 * tampilkan status jelas, jangan diam-diam gagal.
 *
 * (Diadaptasi dari hozin-hcr-mod ModInjector — prefix hcr_mod_* diganti
 *  spbob_mod_*, libgame.so -> libUE4.so, tanpa overlay Android.)
 */
public final class ModInjector {
    private ModInjector() {}

    public static final String PREFS = "spbobmod";
    public static final String CMD_PATH = "/data/local/tmp/spbob_mod_cmd.json";
    public static final String CONF_TMP = "/data/local/tmp/spbob_mod_config.json";
    public static final String STATUS_PATH = "/data/local/tmp/spbob_mod_status.json";
    public static final String BOOT_PATH = "/data/local/tmp/spbob_mod_boot.json";
    public static final String CRASH_PATH = "/data/local/tmp/spbob_mod_crash.json";
    public static final String INJECT_RESULT_PATH = "/data/local/tmp/spbob_mod_inject.json";
    // Probe minimal (diagnostik): constructor tulis breadcrumb + status,
    // tanpa Dobby/scan/hook/ImGui. Untuk isolasi sumber kegagalan inject.
    public static final String PROBE_STATUS_PATH = "/data/local/tmp/spbob_mod_probe.json";
    public static final String PROBE_BOOT_PATH = "/data/local/tmp/spbob_mod_probe_boot.json";
    // Staging payload di /data/local/tmp agar BISA DIBACA proses game saat
    // dlopen. Direktori privat /data/app/... tidak bisa dibaca UID aplikasi
    // lain (SELinux MLS) -> dlopen return NULL.
    public static final String PAYLOAD_TMP_PATH = "/data/local/tmp/spbob_payload.so";
    public static final String PROBE_TMP_PATH = "/data/local/tmp/spbob_payload_probe.so";
    // Dependensi DT_NEEDED libpayload.so: libc++_shared.so (wajib bila
    // masih NEEDED — payload static-link STL, tapi jaga-jaga) + libdobby.so.
    // Linker bionic mencari dependensi di direktori yang sama dengan
    // library yang di-dlopen, jadi ditaruh berdampingan di /data/local/tmp.
    public static final String CPP_SHARED_TMP_PATH = "/data/local/tmp/libc++_shared.so";
    public static final String DOBBY_TMP_PATH = "/data/local/tmp/libdobby.so";

    /** Kunci anti-rebutan: hanya SATU alur inject yang boleh jalan dalam satu
     *  waktu (tombol "Main" vs auto-inject WatchService vs probe).
     *  Tanpa ini dua thread berebut PTRACE_ATTACH ke pid game yang sama ->
     *  yang kalah dapat "Operation not permitted" (sudah di-trace pihak lain). */
    // Batas tunggu libUE4.so. 15 detik terbukti kurang di BFBB (loading awal +
    // libUE4.so besar): log "belum terdeteksi 15 detik" lalu inject keburu jalan
    // sebelum engine siap. Sekarang 120 detik, PID di-resolve ulang tiap putaran
    // (proses game bisa restart/ganti PID saat loading, PID lama tidak akan pernah
    // memuat libUE4.so).
    static final int LIB_WAIT_SECONDS = 120; // JANGAN dipotong: payload lama hanya menunggu 20 dtk lalu thread init mati permanen
    // Inject TIDAK lagi fail-fast. Dulu WatchService (auto-inject) dan tombol Main
    // berebut AtomicBoolean: yang kalah langsung gagal "inject sudah berjalan"
    // walau yang menang kemudian gagal juga, dan tidak ada yang mencoba lagi untuk
    // PID itu. Sekarang pemanggil kedua MENGANTRE (fair lock) sampai inject pertama
    // selesai, lalu injectLocked memeriksa ulang status payload dari awal.
    private static final java.util.concurrent.locks.ReentrantLock INJECT_LOCK =
            new java.util.concurrent.locks.ReentrantLock(true);

    /** Listener log per langkah (MainActivity: tampil di log view; WatchService: logcat). */
    public interface LogListener {
        void log(String s);
    }

    public static final class InjectResult {
        /** true bila injector sempat dieksekusi (belum tentu pola OK). */
        public final boolean injected;
        /** Isi spbob_mod_status.json ("" bila tidak muncul). */
        public final String statusJson;
        /** true bila terdeteksi game update dibanding catatan sebelumnya. */
        public final boolean updateDetected;
        /** Baris info game untuk tvGame (null bila GameInfo gagal). */
        public final String gameInfoLine;
        /** Pesan error bila gagal sebelum inject (null bila tidak ada). */
        public final String error;

        InjectResult(boolean injected, String statusJson, boolean updateDetected,
                     String gameInfoLine, String error) {
            this.injected = injected;
            this.statusJson = statusJson;
            this.updateDetected = updateDetected;
            this.gameInfoLine = gameInfoLine;
            this.error = error;
        }
    }

    // ==================== ALUR TOMBOL "Main" ====================

    /** Hasil alur "Main": status akhir untuk ditampilkan di aplikasi. */
    public static final class PlayResult {
        public final String status; // "menu_tampil" | "diinject" | "gagal"
        public final String message;
        PlayResult(String status, String message) {
            this.status = status;
            this.message = message;
        }
    }

    /**
     * Alur tombol "Main" untuk satu game. BLOCKING — panggil dari background thread.
     * Kasus 1 (game belum jalan): launch -> tunggu -> inject.
     * Kasus 2 (game sudah jalan): bila sudah ter-inject, tampilkan menu saja;
     * bila belum, inject langsung.
     */
    public static void setSelectedPackage(Context ctx, String pkg) {
        ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit()
            .putString("selected_package", pkg).apply();
    }
    public static String selectedPackage(Context ctx) {
        return ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
            .getString("selected_package", GameProfile.BFBB.packageName);
    }
    /** Langsung buka game yang ditekan + logo floating, tanpa menunggu root/inject. */
    public static boolean openGameNow(Context ctx, GameProfile.Profile profile) {
        setSelectedPackage(ctx, profile.packageName);
        FloatingLogoService.armForGame(ctx); // ketuk Main: satu-satunya pemicu logo
        WatchService.start(ctx);
        new Thread(() -> { launchGame(ctx, profile.packageName, msg -> { }); FloatingLogoService.show(ctx); }).start(); // jangan blokir UI thread (polling pid/root) saat tombol Main
        return true;
    }
    public static PlayResult playGame(Context ctx, GameProfile.Profile profile,
                                      LogListener L) {
        // Game yang ditekan LANGSUNG dibuka (termasuk bila sudah jalan di
        // background) + logo floating muncul, sebelum root/inject/libUE4.
        openGameNow(ctx, profile);
        String pkg = profile.packageName;
        L.log("=== Main: " + profile.label + " (" + pkg + ") ===");
        if (!RootUtil.isRooted()) {
            L.log("GAGAL: HP tidak root / su ditolak.");
            return new PlayResult("gagal", "HP tidak root / su ditolak.");
        }
        L.log("Root OK.");

        int pid = RootUtil.pidOf(pkg);
        if (pid > 0) {
            L.log("Game sudah jalan (pid " + pid + ").");
            // Sudah ter-inject? Status segar = heartbeat < 10 dtk + pid cocok.
            if (isInjected(pid)) {
                L.log("Payload sudah ter-inject — tampilkan lagi menu ImGui...");
                if (showMenu()) {
                    return new PlayResult("menu_tampil",
                            "Menu sudah tampil di game (payload sudah ter-inject).");
                }
                return new PlayResult("gagal",
                        "Payload ter-inject tapi menu gagal ditampilkan (cmd.json).");
            }
            L.log("Payload belum ter-inject — inject langsung ke proses jalan...");
            InjectResult r = inject(ctx, pkg, L, 60);
            if (r.error != null) {
                return new PlayResult("gagal", "Inject gagal: " + r.error);
            }
            if (r.statusJson != null && r.statusJson.contains("\"injected\":true")) {
                return new PlayResult("menu_tampil",
                        "Inject berhasil — menu ImGui muncul di game.");
            }
            return new PlayResult("gagal",
                    "Inject selesai tapi status payload tidak muncul. Lihat log.");
        }

        // Game belum jalan: luncurkan, tunggu, lalu inject.
        L.log("Game belum jalan — meluncurkan " + profile.label + "...");
        if (!launchGame(ctx, pkg, L)) {
            return new PlayResult("gagal",
                    "Game gagal diluncurkan. Buka manual lalu ketuk Main lagi.");
        }
        pid = RootUtil.pidOf(pkg);
        if (pid <= 0) {
            return new PlayResult("gagal", "Game gagal jalan setelah diluncurkan.");
        }
        L.log("PID target: " + pid + ". Tunggu libUE4.so dimuat...");
            // Tunggu libUE4 hanya sekali di injectLocked (maks 120 dtk).
        InjectResult r = inject(ctx, pkg, L, 60);
        if (r.error != null) {
            return new PlayResult("gagal", "Inject gagal: " + r.error);
        }
        if (r.statusJson != null && r.statusJson.contains("\"injected\":true")) {
            return new PlayResult("menu_tampil",
                    "Game diluncurkan + inject berhasil — menu ImGui muncul di game.");
        }
        return new PlayResult("gagal",
                "Inject selesai tapi status payload tidak muncul. Lihat log.");
    }

    /**
     * Apakah payload sudah ter-inject ke pid ini? Syarat: status.json ada,
     * berisi "injected":true, "pid" cocok, dan heartbeat "ts" segar
     * (< 10 dtk — payload menulis heartbeat tiap ~2 dtk).
     */
    public static boolean isInjected(int pid) {
        RootUtil.Result c = RootUtil.su("cat " + STATUS_PATH + " 2>/dev/null");
        if (c.code != 0 || c.out == null || !c.out.contains("\"injected\":true")) {
            return false;
        }
        String pidStr = jsonVal(c.out, "pid");
        if (!pidStr.isEmpty()) {
            try {
                if (Integer.parseInt(pidStr) != pid) return false;
            } catch (Exception ignored) { /* abaikan */ }
        }
        String tsStr = jsonVal(c.out, "ts");
        if (!tsStr.isEmpty()) {
            try {
                long ts = Long.parseLong(tsStr);
                long now = System.currentTimeMillis();
                if (now - ts > 10000) return false; // basi > 10 dtk
            } catch (Exception ignored) { /* abaikan */ }
        }
        return true;
    }

    /**
     * Tampilkan lagi menu ImGui di game yang sudah ter-inject, tanpa inject
     * ulang: tulis cmd.json {"menu_visible":true}. Payload membaca cmd tiap
     * 0,5 dtk; kunci yang tidak ada di JSON dipertahankan (toggle tidak reset).
     */
    public static boolean showMenu() {
        return RootUtil.writeRootFile(CMD_PATH, "{\"menu_visible\":true}");
    }

    /** Sembunyikan menu ImGui (tanpa mematikan payload/toggle). */
    public static boolean hideMenu() {
        return RootUtil.writeRootFile(CMD_PATH, "{\"menu_visible\":false}");
    }

    /** Tulis toggle dari UI aplikasi (fallback bila menu ImGui belum bisa disentuh). */
    public static boolean writeToggle(String key, boolean value) {
        String json = "{\"" + key + "\":" + (value ? "true" : "false") + "}";
        return RootUtil.writeRootFile(CMD_PATH, json);
    }

    /** Tulis perintah sekali jalan (tambah item, bunuh musuh, dsb.) dari UI aplikasi. */
    private static int oneShotSeq;
    public static boolean writeOneShot(String key, int value) {
        String json = "{\"" + key + "\":" + value + "}";
        return RootUtil.writeRootFile(CMD_PATH, json);
    }

    // ==================== INJECT ====================

    /**
     * Jalankan seluruh alur inject. BLOCKING — panggil dari background thread.
     * Anti-rebutan: bila ada alur inject lain sedang berjalan, langsung lewati.
     * @param waitSecs berapa lama menunggu status pola muncul.
     */
    public static InjectResult inject(Context ctx, String pkg, LogListener L, int waitSecs) {
        FloatingLogoService.show(ctx);
        if (INJECT_LOCK.isLocked()) {
            L.log("Inject lain sedang berjalan — antre menunggu selesai (tidak gagal; "
                    + "setelah antre status payload diperiksa ulang).");
        }
        boolean locked = false;
        try {
            locked = INJECT_LOCK.tryLock(420, java.util.concurrent.TimeUnit.SECONDS);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
        if (!locked) {
            L.log("Inject lain belum selesai setelah 420 dtk; logo floating tetap tampil, coba lagi.");
            return new InjectResult(false, "", false, null,
                    "inject lain belum selesai setelah 420 detik");
        }
        // Kumpulkan semua baris log run ini (tee) — disimpan ke satu file
        // per run oleh LogSaver, agar user bisa kirim log-nya tanpa logcat.
        StringBuilder runLog = new StringBuilder();
        LogListener tee = s -> {
            String t = new java.text.SimpleDateFormat("HH:mm:ss",
                    java.util.Locale.US).format(new java.util.Date());
            runLog.append("[").append(t).append("] ").append(s).append('\n');
            L.log(s);
        };
        try {
            InjectResult r = injectLocked(ctx, pkg, tee, waitSecs);
            java.io.File saved = LogSaver.saveRunLog(ctx, pkg,
                    runLog.toString(), r.statusJson);
            if (saved != null) {
                L.log("Log run disimpan: " + saved.getAbsolutePath());
            } else {
                L.log("Log run GAGAL disimpan (cek folder Android/data/"
                        + ctx.getPackageName() + "/files/logs).");
            }
            return r;
        } finally {
            INJECT_LOCK.unlock();
        }
    }

    private static InjectResult injectLocked(Context ctx, String pkg, LogListener L, int waitSecs) {
        L.log("Cek root...");
        if (!RootUtil.isRooted()) {
            L.log("GAGAL: HP tidak root / su ditolak.");
            return new InjectResult(false, "", false, null, "HP tidak root / su ditolak.");
        }
        L.log("Root OK.");

        // ---- info game + deteksi update ----
        boolean updateDetected = false;
        String gameInfoLine = null;
        try {
            GameInfo gi = GameInfo.read(ctx, pkg);
            gameInfoLine = "Game v" + gi.versionName + " (code " + gi.versionCode + ")\n"
                    + "libUE4.so: " + (gi.libSha256.isEmpty()
                        ? "(tidak ketemu di APK)"
                        : gi.libSha256.substring(0, 16) + "...");
            L.log("Game: v" + gi.versionName + " code " + gi.versionCode);

            SharedPreferences p = ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
            String oldVc = p.getString("game_vc_" + pkg, "");
            String oldSha = p.getString("game_sha_" + pkg, "");
            String newVc = String.valueOf(gi.versionCode);
            if (!oldVc.isEmpty() && (!oldVc.equals(newVc) || !oldSha.equals(gi.libSha256))) {
                L.log("GAME UPDATE terdeteksi (" + oldVc + " -> " + newVc + "). Pola di-scan ulang.");
                updateDetected = true;
            } else if (oldVc.isEmpty()) {
                L.log("Versi game dicatat (code " + newVc + ").");
            } else {
                L.log("Versi game sama seperti sebelumnya.");
            }
            p.edit().putString("game_vc_" + pkg, newVc)
                    .putString("game_sha_" + pkg, gi.libSha256).apply();
        } catch (Exception e) {
            L.log("Info game gagal (" + e.getMessage() + ") — lanjut inject.");
        }

        // ---- cari PID (di sini game diasumsikan sudah jalan; playGame yang launch) ----
        int pid = RootUtil.pidOf(pkg);
        if (pid <= 0) {
            L.log("Game belum jalan — dibuka otomatis...");
            if (launchGame(ctx, pkg, L)) {
                pid = RootUtil.pidOf(pkg);
            }
            if (pid <= 0) {
                L.log("Game gagal dibuka otomatis. Buka manual lalu ulangi.");
                return new InjectResult(false, "", updateDetected, gameInfoLine,
                        "Game gagal dibuka otomatis.");
            }
        }
        // SELALU tunggu libUE4.so, juga bila game sudah jalan sebelum inject
        // (jalur WatchService/auto-inject dulu melewati tunggu ini sama sekali,
        // sehingga attach terjadi saat engine belum dimuat).
        L.log("Tunggu libUE4.so dimuat (maks " + LIB_WAIT_SECONDS + " dtk)...");
        boolean libReady = waitLibMapped(pkg, pid, "libUE4.so", LIB_WAIT_SECONDS, L);
        if (!libReady) {
            L.log("libUE4.so belum terdeteksi setelah " + LIB_WAIT_SECONDS
                    + " dtk; lanjut inject (payload ikut menunggu engine). "
                    + "Logo floating tetap tampil bila sesi Main aktif.");
            RootUtil.Result diag = RootUtil.su("for p in $(pidof " + pkg + "); do echo PID=$p; grep -i -E 'ue4|unreal' /proc/$p/maps 2>/dev/null | head -5; done", 5000);
            L.log("Diagnostik maps: " + (diag.out.isEmpty() ? "(kosong — libUE4 memang belum dimuat)" : diag.out));
        }
        int freshPid = RootUtil.pidOf(pkg);
        if (freshPid > 0 && freshPid != pid) {
            L.log("PID game berganti " + pid + " -> " + freshPid + "; pakai PID terbaru.");
            pid = freshPid;
        }
        L.log("PID target: " + pid);

        // ---- tulis config + cmd awal (semua toggle OFF) ----
        String conf = "{\"mode\":\"root\",\"target_package\":\"" + pkg + "\"}";
        try {
            FileWriter w = new FileWriter(new File(ctx.getFilesDir(), "config.json"));
            w.write(conf);
            w.close();
        } catch (Exception e) {
            L.log("Gagal tulis config lokal: " + e.getMessage());
        }
        if (!RootUtil.writeRootFile(CONF_TMP, conf)) {
            L.log("Gagal tulis config tmp.");
            return new InjectResult(false, "", updateDetected, gameInfoLine,
                    "Gagal tulis config tmp.");
        }
        // Jangan reset toggle ke OFF di tiap inject — cmd terakhir
        // dipertahankan. Bila belum ada cmd sama sekali (inject pertama),
        // tulis default semua OFF.
        RootUtil.Result oldCmd = RootUtil.su("cat " + CMD_PATH + " 2>/dev/null");
        if (oldCmd.code == 0 && oldCmd.out != null
                && oldCmd.out.contains("god_mode")) {
            L.log("cmd terakhir dipertahankan (toggle tidak di-reset).");
        } else if (!RootUtil.writeRootFile(CMD_PATH,
                "{\"god_mode\":false,\"fly\":false,\"ghost\":false,"
                + "\"debug_camera\":false,\"slomo\":false,\"esp\":false,"
                + "\"menu_visible\":true}")) {
            L.log("Gagal tulis cmd awal.");
            return new InjectResult(false, "", updateDetected, gameInfoLine,
                    "Gagal tulis cmd awal.");
        }
        // File yang DITULIS payload (berjalan sebagai UID game, bukan root)
        // harus sudah ada dengan mode 666: UID game tidak bisa MEMBUAT file
        // baru di /data/local/tmp (direktori hanya boleh di-traverse),
        // tapi bisa menulis ke file yang sudah ada dan terbuka untuk semua.
        for (String fp : new String[]{STATUS_PATH, BOOT_PATH, CRASH_PATH,
                PROBE_STATUS_PATH, PROBE_BOOT_PATH}) {
            RootUtil.su("touch '" + fp + "' && : > '" + fp + "' && chmod 666 '" + fp + "'");
        }
        RootUtil.su("rm -f " + INJECT_RESULT_PATH);
        L.log("Config ditulis.");

        // ---- inject ----
        String libDir = ctx.getApplicationInfo().nativeLibraryDir;
        String injector = libDir + "/libinjector.so";
        String nativePayload = libDir + "/libpayload.so";
        // .so harus ter-extract sebagai file nyata (perlu extractNativeLibs="true"
        // saat install baru); path mengandung ~~ dan == sehingga di-quote.
        RootUtil.Result chk = RootUtil.su("test -f '" + injector + "' || echo MISSING");
        if (chk.out.contains("MISSING")) {
            L.log("GAGAL: libinjector.so tidak ada di " + libDir);
            return new InjectResult(false, "", updateDetected, gameInfoLine,
                    "libinjector.so tidak ada — uninstall aplikasi ini lalu install ulang APK baru.");
        }
        // PAKSA: copy payload ke /data/local/tmp agar BISA DIBACA proses game
        // saat dlopen (direktori privat /data/app/... tak bisa dibaca UID lain).
        String tmpPayload = stagePayload(ctx, "libpayload.so", PAYLOAD_TMP_PATH, L);
        String tmpProbe = stagePayload(ctx, "libpayload_probe.so", PROBE_TMP_PATH, L);
        // Stage dependensi DT_NEEDED berdampingan di /data/local/tmp agar
        // linker menemukannya saat dlopen (tidak fatal bila tidak ada).
        stageDep(ctx, "libc++_shared.so", CPP_SHARED_TMP_PATH, L);
        stageDep(ctx, "libdobby.so", DOBBY_TMP_PATH, L);
        if (tmpPayload == null) {
            L.log("GAGAL: libpayload.so tidak ada di " + libDir);
            return new InjectResult(false, "", updateDetected, gameInfoLine,
                    "libpayload.so tidak ada — uninstall aplikasi ini lalu install ulang APK baru.");
        }
        RootUtil.su("chmod 755 '" + injector + "' '" + nativePayload + "'");
        // catat waktu percobaan inject — dipakai untuk deteksi
        // "5 detik tanpa status file = payload tidak jalan"
        ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit()
                .putLong("inject_attempt_ms", System.currentTimeMillis()).apply();
        // Retry paksa hingga 3x (jeda ~1 dtk): lib dir aplikasi DULU (utama),
        // /data/local/tmp hanya fallback TERAKHIR (percobaan 1 dari /tmp gagal
        // "Permission denied" di hampir tiap run sejak v1.7 HCR, lalu
        // percobaan 2 dari lib dir yang berhasil — pelajaran HCR).
        String[] tryPaths = { nativePayload, tmpPayload, nativePayload };
        String dlres = "";
        String dlerror = "";
        for (int a = 0; a < tryPaths.length; a++) {
            if (a > 0) sleep1s();
            String ppath = tryPaths[a];
            L.log("Inject payload ke pid " + pid + " (percobaan " + (a + 1)
                    + "/3): " + ppath);
            RootUtil.Result r = RootUtil.su("'" + injector + "' " + pid + " '" + ppath + "'");
            L.log(r.out.isEmpty() ? "(injector selesai tanpa output)" : r.out);
            // Hasil analisis remote-dlopen oleh injector (ditulis sebagai root)
            RootUtil.Result ir = RootUtil.su("cat " + INJECT_RESULT_PATH + " 2>/dev/null");
            dlres = "";
            dlerror = "";
            if (ir.code == 0 && !ir.out.trim().isEmpty()) {
                L.log("Hasil injector: " + ir.out.trim());
                dlres = jsonVal(ir.out, "dlopen");
                dlerror = jsonVal(ir.out, "dlerror");
                if (!dlerror.isEmpty()) L.log("dlerror: " + dlerror);
            }
            if ("ok".equals(dlres)) break;
            if ("crash".equals(dlres)) break; // crash = mekanisme rusak, retry sia-sia
            // "null" / lainnya -> lanjut percobaan berikutnya
        }
        if ("crash".equals(dlres) || "null".equals(dlres) || dlres.isEmpty()) {
            // Fail fast: jangan buang waktu menunggu status yang takkan datang
            L.log("GAGAL: injector melaporkan dlopen=" + dlres
                    + (dlerror.isEmpty() ? "." : " (" + dlerror + ")"));
            logCrashDiagnosis(L);
            runProbe(ctx, pid, tmpProbe, L);
            return new InjectResult(true, "", updateDetected, gameInfoLine,
                    "dlopen=" + dlres + " (lihat hasil probe di bawah)");
        }

        // ---- tunggu status pola ----
        L.log("Tunggu status pola (maks " + waitSecs + " dtk)...");
        for (int i = 0; i < waitSecs; i++) {
            RootUtil.Result c = RootUtil.su("cat " + STATUS_PATH + " 2>/dev/null");
            if (c.code == 0 && !c.out.isEmpty() && c.out.contains("\"injected\":true")) {
                L.log("Status: " + c.out);
                return new InjectResult(true, c.out, updateDetected, gameInfoLine, null);
            }
            try {
                Thread.sleep(1000);
            } catch (InterruptedException e) {
                break;
            }
        }
        L.log("Status tidak muncul. Cek logcat tag 'SpBobMod'.");
        logCrashDiagnosis(L);
        // Baca breadcrumb payload — menunjukkan tahap terakhir yang sempat dimulai
        RootUtil.Result b = RootUtil.su("cat " + BOOT_PATH + " 2>/dev/null");
        if (b.code == 0 && !b.out.trim().isEmpty()) {
            L.log("Boot payload terakhir: " + bootStage(b.out));
        } else {
            L.log("Boot payload terakhir: (tidak ada — payload tidak pernah jalan)");
        }
        // Isolasi: payload utama timeout tanpa status -> coba probe minimal
        runProbe(ctx, pid, tmpProbe, L);
        return new InjectResult(true, "", updateDetected, gameInfoLine, null);
    }

    /** Tunggu sampai lib bernama muncul di /proc/<pid>/maps (maks waitSecs detik). */
    private static boolean waitLibMapped(String pkg, int pid, String soname,
                                         int timeoutSec, LogListener L) {
        long deadline = System.currentTimeMillis() + timeoutSec * 1000L;
        long started = System.currentTimeMillis();
        long nextLog = started + 5000;
        int currentPid = pid;
        while (System.currentTimeMillis() < deadline) {
            // Resolve ulang PID: proses awal BFBB bisa mati/diganti proses baru
            // saat loading; menunggu /proc/<pid-lama>/maps tidak akan pernah berhasil.
            int fresh = RootUtil.pidOf(pkg);
            if (fresh > 0 && fresh != currentPid) {
                if (L != null) L.log("PID game berganti " + currentPid + " -> " + fresh
                        + " saat menunggu " + soname + ".");
                currentPid = fresh;
            }
            if (currentPid > 0) {
                RootUtil.Result r = RootUtil.su(
                        "c=0; for p in $(pidof " + pkg + "); do n=$(grep -c -F " + soname + " /proc/$p/maps 2>/dev/null); c=$((c + ${n:-0})); done; if [ $c -eq 0 ]; then for d in /proc/[0-9]*; do cmd=$(tr '\\0' ' ' < $d/cmdline 2>/dev/null); case \"$cmd\" in " + pkg + "* ) n=$(grep -c -F " + soname + " $d/maps 2>/dev/null); c=$((c + ${n:-0}));; esac; done; fi; echo $c", 5000);
                // Output su bisa berisi baris lain; ambil angka terakhir yang valid.
                int count = 0;
                if (r != null && r.out != null) {
                    for (String tok : r.out.trim().split("\\s+")) {
                        try { count = Integer.parseInt(tok); } catch (NumberFormatException ignored) { }
                    }
                }
                if (count > 0) {
                    if (L != null) L.log(soname + " terdeteksi di PID " + currentPid
                            + " setelah " + ((System.currentTimeMillis() - started) / 1000) + " dtk.");
                    return true;
                }
            }
            long now = System.currentTimeMillis();
            if (L != null && now >= nextLog) {
                L.log("Masih menunggu " + soname + " (" + ((now - started) / 1000)
                        + "/" + timeoutSec + " dtk, PID " + currentPid
                        + "); logo floating tetap tampil.");
                nextLog = now + 5000;
            }
            try { Thread.sleep(500); } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                return false;
            }
        }
        return false;
    }

    /** Copy .so dari nativeLibraryDir ke /data/local/tmp (sebagai root) agar
     *  bisa DIBACA oleh proses game saat dlopen. Direktori privat aplikasi
     *  (/data/app/...) tidak bisa dibaca UID lain karena SELinux.
     *  @return path tujuan bila sukses, null bila file tidak ada / copy gagal. */
    private static String stagePayload(Context ctx, String name, String dest,
                                       LogListener L) {
        String src = ctx.getApplicationInfo().nativeLibraryDir + "/" + name;
        RootUtil.Result chk = RootUtil.su("test -f '" + src + "' || echo MISSING");
        if (chk.out.contains("MISSING")) return null;
        RootUtil.Result c = RootUtil.su(
                "cp -f '" + src + "' '" + dest + "' && chmod 644 '" + dest + "'");
        if (c.code != 0) {
            L.log("stagePayload: GAGAL copy " + name + " -> " + dest);
            return null;
        }
        RootUtil.Result v = RootUtil.su("ls -l '" + dest + "' 2>/dev/null");
        L.log("stagePayload: " + name + " -> " + dest + " (" + v.out.trim() + ")");
        return dest;
    }

    /** Stage SATU file dependensi DT_NEEDED (libc++_shared.so, libdobby.so).
     *  Tidak fatal: bila file tidak ada di nativeLibraryDir, log warning
     *  yang jelas lalu lanjut (inject tetap dicoba). */
    private static void stageDep(Context ctx, String name, String dest,
                                 LogListener L) {
        if (stagePayload(ctx, name, dest, L) == null) {
            L.log("stageDep: WARNING " + name + " tidak ada di nativeLibraryDir"
                    + " — lanjut tanpa itu.");
        }
    }

    /** Semua file staging di /data/local/tmp (payload + dependensi). */
    public static final String[] STAGING_FILES = {
            PAYLOAD_TMP_PATH, PROBE_TMP_PATH, CPP_SHARED_TMP_PATH, DOBBY_TMP_PATH };

    /** Hapus semua file staging di /data/local/tmp (sebagai root) agar tidak
     *  meninggalkan jejak .so. Aman dipanggil kapan saja: hanya rm file,
     *  tidak menyentuh proses. Unlink file yang sedang di-mmap game tidak
     *  merusak mapping yang sudah ter-load. */
    public static void cleanupStaging(LogListener L) {
        StringBuilder sb = new StringBuilder("rm -f");
        for (String f : STAGING_FILES) sb.append(" '").append(f).append("'");
        RootUtil.Result r = RootUtil.su(sb.toString());
        L.log("cleanup staging /data/local/tmp: "
                + (r.code == 0 ? "OK (jejak .so dihapus)"
                               : "gagal (code=" + r.code + ")"));
    }

    /** Inject payload PROBE minimal ke pid yang sama untuk isolasi masalah.
     *  Probe JALAN + payload utama tidak -> init payload utama yang rusak.
     *  Probe juga TIDAK jalan -> mekanisme dlopen/injector yang rusak. */
    private static void runProbe(Context ctx, int pid, String probeTmpPath,
                                 LogListener L) {
        if (probeTmpPath == null) {
            L.log("Probe: libpayload_probe.so tidak tersedia (lewati).");
            return;
        }
        String injector = ctx.getApplicationInfo().nativeLibraryDir + "/libinjector.so";
        L.log("Probe: inject " + probeTmpPath + " ke pid " + pid + "...");
        RootUtil.Result r = RootUtil.su("'" + injector + "' " + pid + " '" + probeTmpPath + "'");
        for (String line : r.out.split("\n")) {
            String t = line.trim();
            if (t.contains("ERROR") || t.contains("dlopen target")
                    || t.contains("dlerror")) L.log("Probe: " + t);
        }
        boolean alive = false;
        for (int i = 0; i < 5; i++) {
            RootUtil.Result c = RootUtil.su("cat " + PROBE_STATUS_PATH + " 2>/dev/null");
            if (c.code == 0 && c.out.contains("\"probe\":true")) { alive = true; break; }
            sleep1s();
        }
        if (alive) {
            L.log("Probe: JALAN (dlopen+constructor OK)"
                    + " -> masalah ada di init payload utama (Dobby/scan/ImGui).");
        } else {
            RootUtil.Result b = RootUtil.su("cat " + PROBE_BOOT_PATH + " 2>/dev/null");
            String extra = (b.code == 0 && !b.out.trim().isEmpty())
                    ? " (boot: " + b.out.trim() + ")" : "";
            L.log("Probe: GAGAL" + extra
                    + " -> mekanisme dlopen/injector yang bermasalah.");
        }
    }

    /** Ambil nilai string untuk key pada JSON sederhana {"k":"v",...}. */
    public static String jsonVal(String json, String key) {
        String pat = "\"" + key + "\":\"";
        int i = json.indexOf(pat);
        if (i < 0) return "";
        int s = i + pat.length();
        int e = json.indexOf('"', s);
        return (e > s) ? json.substring(s, e) : "";
    }

    /** Ambil nilai "stage" (+ "base" bila ada) dari JSON breadcrumb. */
    private static String bootStage(String json) {
        String key = "\"stage\":\"";
        int i = json.indexOf(key);
        if (i < 0) return "?";
        int s = i + key.length();
        int e = json.indexOf('"', s);
        String stage = (e > s) ? json.substring(s, e) : "?";
        String bk = "\"base\":\"";
        int j = json.indexOf(bk);
        if (j >= 0) {
            int s2 = j + bk.length();
            int e2 = json.indexOf('"', s2);
            if (e2 > s2) stage += " (" + json.substring(s2, e2) + ")";
        }
        return stage;
    }

    /**
     * Luncurkan game. Jalur utama: Intent launcher biasa (tanpa root —
     * meluncurkan aplikasi lain tidak butuh root). Fallback root: resolve
     * activity + `am start`, lalu `monkey`. Poll pidOf maks 20 detik.
     * @return true bila PID game muncul.
     */
    private static boolean launchGame(Context ctx, String pkg, LogListener L) {
        String safe = pkg.replaceAll("[^a-zA-Z0-9_.]", "");
        if (safe.isEmpty()) return false;
        try {
            PackageManager pm = ctx.getPackageManager();
            Intent launch = pm.getLaunchIntentForPackage(safe);
            if (launch != null) {
                launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                ctx.startActivity(launch);
                L.log("Game diluncurkan via Intent.");
            } else {
                L.log("Launch Intent tidak ketemu — fallback root am start.");
                RootUtil.Result r = RootUtil.su(
                        "cmd package resolve-activity --brief -a android.intent.action.MAIN"
                        + " -c android.intent.category.LAUNCHER " + safe + " | tail -1");
                String comp = r.out.trim();
                if (r.code == 0 && comp.contains("/")) {
                    L.log("Buka game: " + comp);
                    RootUtil.su("am start -n " + comp);
                } else {
                    L.log("Resolve activity gagal — pakai monkey.");
                    RootUtil.su("monkey -p " + safe + " -c android.intent.category.LAUNCHER 1");
                }
            }
        } catch (Exception e) {
            L.log("Launch gagal (" + e.getMessage() + ") — fallback root monkey.");
            RootUtil.su("monkey -p " + safe + " -c android.intent.category.LAUNCHER 1");
        }
        for (int i = 0; i < 20; i++) {
            int pid = RootUtil.pidOf(safe);
            if (pid > 0) {
                L.log("Game jalan (pid " + pid + ").");
                return true;
            }
            sleep1s();
        }
        return false;
    }

    private static void sleep1s() {
        try { Thread.sleep(1000); } catch (InterruptedException ignored) { /* abaikan */ }
    }

    // Diagnosis crash: baca crash.json yang ditulis signal handler payload
    // (signal + pc) + tombstone dari logcat -b crash (tag DEBUG).
    // Dipanggil saat status basi / dlopen gagal, supaya penyebab crash
    // masuk ke log run ini dan tampil di layar utama.
    // Fail-soft: bila tidak ada crash, tidak ada baris tambahan.
    private static void logCrashDiagnosis(LogListener L) {
        try {
            RootUtil.Result c = RootUtil.su("cat " + CRASH_PATH + " 2>/dev/null");
            if (c.code == 0 && c.out != null && c.out.contains("\"crash\":true")) {
                L.log("CRASH payload: " + c.out.trim());
            }
            RootUtil.Result t = RootUtil.su("logcat -b crash -d -t 60 2>/dev/null"
                    + " | grep -i -E 'spbob|fatal signal|signal 11|sigsegv|tombstone'"
                    + " | tail -20");
            if (t.code == 0 && t.out != null && !t.out.trim().isEmpty()) {
                L.log("Tombstone (logcat -b crash):");
                for (String line : t.out.split("\n")) {
                    if (!line.trim().isEmpty()) L.log("  " + line.trim());
                }
            }
        } catch (Exception ignored) { /* diagnosis gagal diam-diam */ }
    }
}
