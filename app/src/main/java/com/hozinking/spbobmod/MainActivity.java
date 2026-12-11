package com.hozinking.spbobmod;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;

import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/**
 * Hozin SpongeBob Mod — layar utama. SATU APK, DUA GAME.
 * Tiap game punya kartu sendiri + tombol "Main":
 *  - Game belum jalan: ketuk Main -> game diluncurkan -> auto-inject ->
 *    menu ImGui muncul sendiri di game.
 *  - Game sudah jalan: ketuk Main -> inject langsung; bila sudah
 *    ter-inject, menu ImGui ditampilkan lagi (tanpa inject dua kali).
 * Menu utama ada di DALAM game (ImGui). Yang di sini hanya: status,
 * toggle cadangan (bila menu ImGui belum bisa disentuh), dan log.
 */
public class MainActivity extends Activity {

    private TextView tvRoot, tvGameBfbb, tvGameTcs, tvStatus, tvLog;
    private TextView tvStateBfbb, tvStateTcs;
    private ScrollView svLog;
    private Switch swAuto;
    private Switch swGod, swFly, swGhost, swCam, swSlomo, swEsp;
    private AlertDialog loadingDlg;
    private TextView tvLoadingMsg;

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        setContentView(R.layout.activity_main);

        tvRoot = findViewById(R.id.tvRoot);
        tvGameBfbb = findViewById(R.id.tvGameBfbb);
        tvGameTcs = findViewById(R.id.tvGameTcs);
        tvStateBfbb = findViewById(R.id.tvStateBfbb);
        tvStateTcs = findViewById(R.id.tvStateTcs);
        tvStatus = findViewById(R.id.tvStatus);
        tvLog = findViewById(R.id.tvLog);
        svLog = findViewById(R.id.svLog);
        swAuto = findViewById(R.id.swAutoInject);
        swGod = findViewById(R.id.swGod);
        swFly = findViewById(R.id.swFly);
        swGhost = findViewById(R.id.swGhost);
        swCam = findViewById(R.id.swCam);
        swSlomo = findViewById(R.id.swSlomo);
        swEsp = findViewById(R.id.swEsp);

        // Tombol "Main" per game.
        Button btnMainBfbb = findViewById(R.id.btnMainBfbb);
        Button btnMainTcs = findViewById(R.id.btnMainTcs);
        btnMainBfbb.setOnClickListener(v -> new Thread(() -> doPlay(GameProfile.BFBB)).start());
        btnMainTcs.setOnClickListener(v -> new Thread(() -> doPlay(GameProfile.TCS)).start());

        // Aksi sekali jalan (cadangan — utama di menu ImGui).
        findViewById(R.id.btnKillAll).setOnClickListener(v ->
                oneShot("kill_all", 1, "Bunuh semua musuh (BFBB)"));
        findViewById(R.id.btnUnlockLevels).setOnClickListener(v ->
                oneShot("unlock_levels", 1, "Buka semua level (BFBB)"));
        findViewById(R.id.btnUnlockCostumes).setOnClickListener(v ->
                oneShot("unlock_costumes", 1, "Buka semua kostum (TCS)"));
        findViewById(R.id.btnUnlockAbilities).setOnClickListener(v ->
                oneShot("unlock_abilities", 1, "Buka semua ability"));

        // Tampilkan / sembunyikan menu ImGui (game yang sedang ter-inject).
        findViewById(R.id.btnShowMenu).setOnClickListener(v -> new Thread(() -> {
            boolean ok = ModInjector.showMenu();
            log("Tampilkan menu: " + (ok ? "OK" : "GAGAL"));
            toast(ok ? "Menu ditampilkan di game" : "Gagal — game/payload belum jalan?");
        }).start());
        findViewById(R.id.btnHideMenu).setOnClickListener(v -> new Thread(() -> {
            boolean ok = ModInjector.hideMenu();
            log("Sembunyikan menu: " + (ok ? "OK" : "GAGAL"));
        }).start());

        // Refresh status payload.
        findViewById(R.id.btnRefreshStatus).setOnClickListener(v -> refreshStatus());

        // Salin diagnosis (status + log) ke clipboard.
        findViewById(R.id.btnCopyDiag).setOnClickListener(v -> {
            String diag = "Hozin SpongeBob Mod v1.0.0 — diagnosis\n"
                    + tvStatus.getText().toString()
                    + "\n\nLog:\n" + tvLog.getText().toString();
            ClipboardManager cm = (ClipboardManager)
                    getSystemService(Context.CLIPBOARD_SERVICE);
            if (cm != null) {
                cm.setPrimaryClip(ClipData.newPlainText("SpongeBob diagnosis", diag));
                toast("Diagnosis disalin — tempel ke chat");
            } else {
                toast("Clipboard tidak tersedia");
            }
        });

        findViewById(R.id.btnExit).setOnClickListener(v -> doExit());

        // Toggle cadangan: tulis cmd.json (payload baca tiap 0,5 dtk).
        // Utama tetap menu ImGui di dalam game.
        setupToggle(swGod, "god_mode", "God Mode");
        setupToggle(swFly, "fly", "Fly");
        setupToggle(swGhost, "ghost", "Ghost");
        setupToggle(swCam, "debug_camera", "Kamera Debug");
        setupToggle(swSlomo, "slomo", "Slomo");
        setupToggle(swEsp, "esp", "ESP");

        // auto-inject: default ON
        SharedPreferences p = getSharedPreferences(ModInjector.PREFS, Context.MODE_PRIVATE);
        swAuto.setChecked(p.getBoolean("auto_inject", true));
        swAuto.setOnCheckedChangeListener((v, on) -> {
            p.edit().putBoolean("auto_inject", on).apply();
            setWatch(on);
            log("Auto-inject " + (on ? "AKTIF" : "mati"));
        });
        if (swAuto.isChecked()) setWatch(true);

        new Thread(() -> {
            boolean ok = RootUtil.isRooted();
            runOnUiThread(() -> tvRoot.setText("Root: " + (ok ? "OK (uid=0)" : "TIDAK ADA / ditolak")));
            log("Cek root: " + (ok ? "OK" : "gagal"));
            refreshGameInfo();
        }).start();
    }

    @Override
    protected void onResume() {
        super.onResume();
        refreshGameInfo();
        refreshStatus();
    }

    /** Alur tombol "Main" untuk satu game (lihat ModInjector.playGame). */
    private void doPlay(GameProfile.Profile profile) {
        if (loadingDlg != null && loadingDlg.isShowing()) {
            toast("Proses masih berjalan — tutup loading dulu untuk mengulang");
            return;
        }
        runOnUiThread(() -> showLoading("Menyiapkan " + profile.label + "..."));
        ModInjector.LogListener L = s -> {
            log(s);
            runOnUiThread(() -> updateLoading(s));
        };
        ModInjector.PlayResult r = ModInjector.playGame(this, profile, L);
        runOnUiThread(this::hideLoading);
        runOnUiThread(() -> {
            TextView tvState = (profile.id == 1) ? tvStateBfbb : tvStateTcs;
            tvState.setText(r.message);
        });
        toast(r.message);
        refreshStatus();
        if ("menu_tampil".equals(r.status)) {
            log("Menu ImGui sudah tampil di game.");
        } else {
            log("GAGAL: " + r.message);
        }
    }

    private void oneShot(String key, int value, String label) {
        new Thread(() -> {
            boolean ok = ModInjector.writeOneShot(key, value);
            log(label + ": " + (ok ? "perintah dikirim" : "GAGAL (cmd.json)"));
            if (!ok) toast("Gagal kirim perintah — payload belum jalan?");
        }).start();
    }

    private void setupToggle(Switch sw, String key, String label) {
        sw.setOnCheckedChangeListener((v, on) -> new Thread(() -> {
            boolean ok = ModInjector.writeToggle(key, on);
            log(label + " " + (on ? "ON" : "OFF") + (ok ? "" : " — GAGAL (cmd.json)"));
        }).start());
    }

    /** Info game terinstal (versi + libUE4.so) per kartu. */
    private void refreshGameInfo() {
        new Thread(() -> {
            for (GameProfile.Profile p : GameProfile.ALL) {
                String info;
                try {
                    if (getPackageManager().getPackageInfo(p.packageName, 0) == null) {
                        info = "belum terinstal";
                    } else {
                        GameInfo gi = GameInfo.read(this, p.packageName);
                        info = "v" + gi.versionName + " (code " + gi.versionCode + ")\n"
                                + "libUE4.so: " + (gi.libSha256.isEmpty()
                                        ? "(tidak ketemu di APK)"
                                        : gi.libSha256.substring(0, 16) + "...");
                    }
                } catch (PackageManager.NameNotFoundException e) {
                    info = "belum terinstal (" + p.packageName + ")";
                } catch (Exception e) {
                    info = "gagal dibaca: " + e.getMessage();
                }
                final String fInfo = info;
                final GameProfile.Profile fp = p;
                runOnUiThread(() -> {
                    if (fp.id == 1) tvGameBfbb.setText(fInfo);
                    else tvGameTcs.setText(fInfo);
                });
            }
        }).start();
    }

    /** Baca status.json payload (via root) dan tampilkan ringkas. */
    private void refreshStatus() {
        new Thread(() -> {
            RootUtil.Result c = RootUtil.su("cat " + ModInjector.STATUS_PATH + " 2>/dev/null");
            final String st = (c.code == 0 && c.out != null && !c.out.isEmpty())
                    ? c.out : "(status belum ada — payload belum jalan)";
            runOnUiThread(() -> tvStatus.setText("Status:\n" + prettyStatus(st)));
        }).start();
    }

    /** Ambil nilai string JSON sederhana: "key":"value". */
    private static String jval(String js, String key) {
        String pat = "\"" + key + "\":\"";
        int i = js.indexOf(pat);
        if (i < 0) return "-";
        int s = i + pat.length();
        int e = js.indexOf('"', s);
        return e > s ? js.substring(s, e) : "-";
    }

    /** Tampilkan status JSON handshake secara ringkas. */
    private static String prettyStatus(String json) {
        if (json.startsWith("(")) return json;
        return "Inject: " + (json.contains("\"injected\":true") ? "OK" : "-")
                + " | Game: " + jval(json, "game")
                + " | lib_base: " + jval(json, "lib_base")
                + "\nPola gagal: " + jval(json, "pattern_gagal")
                + "\nGod: " + jval(json, "god")
                + " | Fly: " + jval(json, "fly")
                + " | Ghost: " + jval(json, "ghost")
                + " | Kamera: " + jval(json, "debug_camera")
                + " | Slomo: " + jval(json, "slomo")
                + " | ESP: " + jval(json, "esp")
                + " (" + jval(json, "esp_musuh") + " musuh)"
                + "\n" + jval(json, "note");
    }

    private void setWatch(boolean on) {
        Intent i = new Intent(this, WatchService.class);
        if (on) {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                startForegroundService(i);
            } else {
                startService(i);
            }
        } else {
            stopService(i);
        }
    }

    /** Keluar total: disarm toggle (jangan tinggalkan god/fly ON di cmd.json)
     *  -> hapus jejak .so staging (root) -> hentikan WatchService -> tutup.
     *  Unlink .so yang sedang dipakai game aman (mapping yang sudah
     *  ter-load tidak rusak). */
    private void doExit() {
        log("Keluar: bersihkan jejak staging...");
        new Thread(() -> {
            RootUtil.writeRootFile(ModInjector.CMD_PATH,
                    "{\"god_mode\":false,\"fly\":false,\"ghost\":false,"
                    + "\"debug_camera\":false,\"slomo\":false,\"esp\":false,"
                    + "\"menu_visible\":false}");
            ModInjector.cleanupStaging(s -> log("[exit] " + s));
            log("[exit] hentikan WatchService...");
            stopService(new Intent(this, WatchService.class));
            try { Thread.sleep(500); } catch (InterruptedException ignored) { }
            log("[exit] tutup aplikasi.");
            runOnUiThread(() -> {
                hideLoading();
                finishAffinity();
            });
        }).start();
    }

    /** Dialog loading selama proses Main — pesan mengikuti langkah terakhir. */
    private void showLoading(String msg) {
        if (loadingDlg != null && loadingDlg.isShowing()) return;
        LinearLayout lay = new LinearLayout(this);
        lay.setOrientation(LinearLayout.HORIZONTAL);
        lay.setGravity(Gravity.CENTER_VERTICAL);
        float d = getResources().getDisplayMetrics().density;
        int pad = (int) (24 * d);
        lay.setPadding(pad, pad, pad, pad);
        ProgressBar pb = new ProgressBar(this);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT,
                LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.setMargins(0, 0, (int) (16 * d), 0);
        lay.addView(pb, lp);
        tvLoadingMsg = new TextView(this);
        tvLoadingMsg.setText(msg);
        tvLoadingMsg.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        lay.addView(tvLoadingMsg);
        loadingDlg = new AlertDialog.Builder(this)
                .setTitle("Hozin SpongeBob Mod")
                .setView(lay)
                .setCancelable(true)
                .create();
        // Back / tap di luar menutup dialog; proses background tetap jalan
        // sendiri sampai selesai (tidak dibunuh).
        loadingDlg.setCanceledOnTouchOutside(true);
        loadingDlg.setOnCancelListener(dlg -> {
            loadingDlg = null;
            tvLoadingMsg = null;
        });
        loadingDlg.show();
    }

    private void updateLoading(String msg) {
        if (tvLoadingMsg != null) tvLoadingMsg.setText(msg);
    }

    private void hideLoading() {
        if (loadingDlg != null && loadingDlg.isShowing()) loadingDlg.dismiss();
        loadingDlg = null;
        tvLoadingMsg = null;
    }

    private void log(String s) {
        String t = new SimpleDateFormat("HH:mm:ss", Locale.US).format(new Date());
        runOnUiThread(() -> {
            tvLog.append("[" + t + "] " + s + "\n");
            svLog.post(() -> svLog.fullScroll(ScrollView.FOCUS_DOWN));
        });
    }

    private void toast(String s) {
        runOnUiThread(() -> Toast.makeText(this, s, Toast.LENGTH_SHORT).show());
    }
}
