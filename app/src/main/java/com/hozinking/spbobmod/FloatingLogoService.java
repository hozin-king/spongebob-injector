package com.hozinking.spbobmod;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.graphics.Color;
import android.graphics.PixelFormat;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.provider.Settings;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.content.SharedPreferences;
import android.widget.ScrollView;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Logo floating Android (SYSTEM_ALERT_WINDOW), terpisah total dari payload ImGui.
 *
 * Alasan ada: menu ImGui hanya bisa tampil setelah inject + hook eglSwapBuffers
 * berhasil, jadi bila libUE4.so lambat terdeteksi atau inject antre/gagal, user
 * tidak melihat apa pun di game. Logo ini ditampilkan SEGERA saat aplikasi dibuka /
 * tombol Main ditekan / game terdeteksi WatchService, apa pun status root, inject,
 * dan libUE4.so. Ketuk logo = tampilkan menu game (menu_visible=true); panelnya juga
 * bisa menyembunyikan menu, membuka injector, atau menutup logo. Logo bisa di-drag.
 *
 * Bila izin overlay belum diberikan, service mencoba mengaktifkannya lewat root
 * (aplikasi ini memang mensyaratkan root) lalu memasang view begitu izin aktif;
 * pengecekan diulang berkala, jadi logo tetap muncul tanpa restart aplikasi.
 */
public class FloatingLogoService extends Service {
    private static volatile boolean showing;
    public static boolean isShowing() { return showing; }
    private static final String CHANNEL = "floating_logo";
    private static final int NOTIF_ID = 4711;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private WindowManager wm;
    private LinearLayout root;
    private LinearLayout panel;
    private TextView status;
    private WindowManager.LayoutParams params;
    private boolean userClosed = false;
    private boolean rootGrantRunning = false;
    private long lastRootGrantMs = 0;

    /** Tampilkan logo sekarang juga. Aman dipanggil berkali-kali dari mana saja. */
    public static volatile boolean mainAppForeground = false;
    // Gerbang logo: HANYA boleh tampil setelah pengguna mengetuk tombol
    // Main yang membuka game (armForGame). Membuka aplikasi injector,
    // dialog izin, WatchService, atau restart service TIDAK boleh
    // memunculkan logo. Disimpan di prefs agar sesi game yang sedang
    // berjalan tetap dikenali bila proses injector di-restart sistem,
    // dan dimatikan lagi saat kembali ke MainActivity / logo ditutup /
    // game sudah tidak jalan.
    private static volatile boolean gameSessionArmed = false;
    private static volatile boolean serviceRunning = false;
    private static android.content.SharedPreferences logoPrefs(Context ctx) {
        return ctx.getSharedPreferences(ModInjector.PREFS, Context.MODE_PRIVATE);
    }
    public static boolean isArmedForGame(Context ctx) {
        if (gameSessionArmed) return true;
        try { return logoPrefs(ctx).getBoolean("logo_armed", false); }
        catch (Throwable ignored) { return false; }
    }
    public static long armedAtMs(Context ctx) {
        try { return logoPrefs(ctx).getLong("logo_armed_at", 0L); }
        catch (Throwable ignored) { return 0L; }
    }
    /** Satu-satunya jalan memunculkan logo: ketuk Main -> buka game. */
    public static void armForGame(Context ctx) { mainAppForeground = false; // game dibuka, injector meninggalkan foreground
        gameSessionArmed = true;
        try { logoPrefs(ctx).edit().putBoolean("logo_armed", true)
                .putLong("logo_armed_at", System.currentTimeMillis()).apply(); }
        catch (Throwable ignored) { }
        show(ctx);
    }
    /** Matikan gerbang + sembunyikan logo. */
    public static void disarm(Context ctx) {
        gameSessionArmed = false;
        try { logoPrefs(ctx).edit().putBoolean("logo_armed", false).apply(); }
        catch (Throwable ignored) { }
        hide(ctx);
    }
    public static void hide(Context ctx) {
        // JANGAN startService bila service belum jalan: itu justru MEMBUAT
        // service (onCreate -> ensureLoop) dan logo bisa muncul padahal
        // maksudnya menyembunyikan. Cukup stopService.
        try {
            if (!serviceRunning) {
                showing = false;
                ctx.stopService(new Intent(ctx, FloatingLogoService.class));
                return;
            }
            ctx.startService(new Intent(ctx, FloatingLogoService.class).setAction("hide"));
        } catch (Throwable ignored) { }
    }
    public static void show(Context ctx) {
        if (mainAppForeground) return; // logo hanya di game, bukan aplikasi utama
        if (!isArmedForGame(ctx)) return; // hanya setelah ketuk Main membuka game
        if (ctx == null) return;
        try {
            Intent i = new Intent(ctx, FloatingLogoService.class).setAction("show");
            if (Build.VERSION.SDK_INT >= 26) ctx.startForegroundService(i);
            else ctx.startService(i);
        } catch (Throwable t) {
            // Android 12+ membatasi start FGS dari background. Logo biasanya sudah
            // jalan dari MainActivity/WatchService; jangan sampai pemanggil crash.
            try { ctx.startService(new Intent(ctx, FloatingLogoService.class).setAction("show")); }
            catch (Throwable ignored) { }
        }
    }

    @Override public void onCreate() {
        super.onCreate(); serviceRunning = true;
        wm = (WindowManager) getSystemService(WINDOW_SERVICE);
        startAsForeground();
        handler.post(ensureLoop);
    }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        boolean showReq = intent != null && "show".equals(intent.getAction());
        userClosed = !showReq;
        if (!showReq || mainAppForeground || !isArmedForGame(this)) {
            // Intent null = restart sistem: jangan memunculkan logo sendiri.
            // Hanya action "show" dari sesi Main yang boleh menampilkan.
            removeView(); stopSelf(); return START_NOT_STICKY;
        }
        startAsForeground();
        ensureView();
        return START_NOT_STICKY;
    }

    @Override public IBinder onBind(Intent intent) { return null; }

    @Override public void onDestroy() { showing = false; serviceRunning = false;
        handler.removeCallbacksAndMessages(null);
        removeView();
        super.onDestroy();
    }

    private final Runnable ensureLoop = new Runnable() {
        @Override public void run() {
            if (!userClosed && !mainAppForeground && isArmedForGame(FloatingLogoService.this)) ensureView(); else removeView();
            handler.postDelayed(this, 1500);
        }
    };

    private void startAsForeground() {
        try {
            NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
            if (nm != null && Build.VERSION.SDK_INT >= 26) {
                nm.createNotificationChannel(new NotificationChannel(
                        CHANNEL, "Logo floating SpongeBob Mod", NotificationManager.IMPORTANCE_LOW));
            }
            Intent open = new Intent(this, MainActivity.class);
            PendingIntent pi = PendingIntent.getActivity(this, 0, open,
                    PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
            Notification.Builder b = Build.VERSION.SDK_INT >= 26
                    ? new Notification.Builder(this, CHANNEL)
                    : new Notification.Builder(this);
            Notification n = b.setContentTitle("Logo floating SpongeBob Mod aktif")
                    .setContentText("Ketuk logo SP di layar untuk membuka menu game")
                    .setSmallIcon(android.R.drawable.ic_dialog_info)
                    .setContentIntent(pi).setOngoing(true).build();
            if (Build.VERSION.SDK_INT >= 34) {
                startForeground(NOTIF_ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE);
            } else {
                startForeground(NOTIF_ID, n);
            }
        } catch (Throwable t) {
            try { startForeground(NOTIF_ID, new Notification.Builder(this)
                    .setContentTitle("Logo floating SpongeBob Mod")
                    .setSmallIcon(android.R.drawable.ic_dialog_info).build()); }
            catch (Throwable ignored) { }
        }
    }

    private int dp(int v) { return Math.round(v * getResources().getDisplayMetrics().density); }

    private void ensureView() {
        if (userClosed || wm == null || mainAppForeground || !isArmedForGame(this)) return;
        if (root != null && root.isAttachedToWindow()) {
            root.setVisibility(View.VISIBLE);
            return;
        }
        if (!Settings.canDrawOverlays(this)) {
            requestRootGrant();
            return;
        }
        try {
            if (root == null) buildView();
            wm.addView(root, params); showing = true;
            root.setVisibility(View.VISIBLE);
        } catch (Throwable t) {
            // View lama mungkin masih terdaftar di WindowManager: lepas lalu coba lagi
            // pada putaran ensureLoop berikutnya, jangan menyerah permanen.
            removeView();
            root = null;
        }
    }

    private void removeView() {
        if (wm != null && root != null) {
            try { wm.removeView(root); } catch (Throwable ignored) { }
        }
    }

    /** Aktifkan izin overlay lewat root agar logo muncul apa pun kondisinya. */
    private void requestRootGrant() {
        long now = System.currentTimeMillis();
        if (rootGrantRunning || now - lastRootGrantMs < 10000) return;
        rootGrantRunning = true;
        lastRootGrantMs = now;
        final String pkg = getPackageName();
        new Thread(() -> {
            try {
                RootUtil.su("cmd appops set --uid " + pkg + " SYSTEM_ALERT_WINDOW allow"
                        + "; appops set --uid " + pkg + " SYSTEM_ALERT_WINDOW allow"
                        + "; cmd appops set " + pkg + " android:system_alert_window allow");
            } catch (Throwable ignored) { }
            rootGrantRunning = false;
            handler.post(this::ensureView);
        }, "overlay-root-grant").start();
    }

    private GradientDrawable rounded(int color, int radiusDp, int strokeColor) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(color);
        d.setCornerRadius(dp(radiusDp));
        if (strokeColor != 0) d.setStroke(dp(2), strokeColor);
        return d;
    }

    private TextView sectionTitle(String t) {
        TextView v = new TextView(this); v.setText(t); v.setTextColor(0xFFFFD54F);
        v.setTextSize(13); v.setPadding(0, dp(8), 0, dp(2)); return v;
    }
    private void addToggle(LinearLayout parent, String label, final String key) {
        final SharedPreferences p = getSharedPreferences(ModInjector.PREFS, MODE_PRIVATE);
        final CheckBox cb = new CheckBox(this); cb.setText(label);
        cb.setTextColor(Color.WHITE); cb.setTextSize(14);
        cb.setChecked(p.getBoolean("feat_" + key, false));
        cb.setOnCheckedChangeListener((b, checked) -> {
            p.edit().putBoolean("feat_" + key, checked).apply();
            new Thread(() -> ModInjector.writeToggle(key, checked)).start();
            if (status != null) status.setText(label + (checked ? " ON" : " OFF"));
        });
        parent.addView(cb);
    }
    private void addAction(LinearLayout parent, String label, final String key, final int value) {
        Button b = panelButton(label, v -> {
            new Thread(() -> ModInjector.writeOneShot(key, value)).start();
            if (status != null) status.setText(label + " dikirim ke game");
        });
        parent.addView(b);
    }
    private Button panelButton(String text, View.OnClickListener listener) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setTextColor(Color.WHITE);
        b.setBackground(rounded(0xFF263238, 10, 0xFFFFD83D));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(dp(220), dp(44));
        lp.topMargin = dp(6);
        b.setLayoutParams(lp);
        b.setOnClickListener(listener);
        return b;
    }

    private void buildView() {
        root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);

        TextView logo = new TextView(this);
        logo.setText("SP");
        logo.setTextSize(20);
        logo.setTypeface(null, android.graphics.Typeface.BOLD);
        logo.setTextColor(0xFF212121);
        logo.setGravity(Gravity.CENTER);
        GradientDrawable circle = new GradientDrawable();
        circle.setShape(GradientDrawable.OVAL);
        circle.setColor(0xFFFFD83D);
        circle.setStroke(dp(3), 0xFF212121);
        logo.setBackground(circle);
        logo.setLayoutParams(new LinearLayout.LayoutParams(dp(58), dp(58)));
        root.addView(logo);

        panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(dp(12), dp(10), dp(12), dp(12));
        panel.setBackground(rounded(0xEE16202A, 14, 0xFFFFD83D));
        panel.setVisibility(View.GONE);
        LinearLayout.LayoutParams panelLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        panelLp.topMargin = dp(8);
        panel.setLayoutParams(panelLp);

        TextView title = new TextView(this);
        title.setText("SpongeBob Mod");
        title.setTextSize(17);
        title.setTypeface(null, android.graphics.Typeface.BOLD);
        title.setTextColor(0xFFFFD83D);
        panel.addView(title);

        status = new TextView(this);
        status.setText("Logo aktif. Ketuk Tampilkan Menu Game setelah inject selesai.");
        status.setTextColor(Color.WHITE);
        status.setLayoutParams(new LinearLayout.LayoutParams(dp(220),
                LinearLayout.LayoutParams.WRAP_CONTENT));
        panel.addView(status);

        // FITUR LANGSUNG di floating (bukan hanya tombol menu): semua toggle
        // + aksi tampil begitu panel dibuka, tanpa membuka menu ImGui dulu.
        ScrollView scroll = new ScrollView(this);
        LinearLayout feats = new LinearLayout(this);
        feats.setOrientation(LinearLayout.VERTICAL);
        feats.addView(sectionTitle("FITUR"));
        addToggle(feats, "God Mode", "god_mode");
        addToggle(feats, "Fly", "fly");
        addToggle(feats, "Ghost", "ghost");
        addToggle(feats, "Kamera Debug", "debug_camera");
        addToggle(feats, "Slow Motion", "slomo");
        addToggle(feats, "ESP", "esp");
        feats.addView(sectionTitle("TAMBAH"));
        addAction(feats, "+1000 Shiny", "add_shiny", 1000);
        addAction(feats, "+1 Spatula", "add_spatula", 1);
        addAction(feats, "+1 Sock", "add_sock", 1);
        addAction(feats, "+1 Nyawa", "add_health", 1);
        addAction(feats, "+1000 Doubloon", "add_doubloon", 1000);
        feats.addView(sectionTitle("AKSI"));
        addAction(feats, "Bunuh Semua Musuh", "kill_all", 1);
        addAction(feats, "Buka Semua Level", "unlock_levels", 1);
        addAction(feats, "Buka Semua Ability", "unlock_abilities", 1);
        addAction(feats, "Buka Semua Kostum", "unlock_costumes", 1);
        addAction(feats, "Teleport Awal Level", "tp_level_start", 1);
        scroll.addView(feats);
        panel.addView(scroll, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, dp(360)));
        panel.addView(panelButton("Tampilkan Menu Game", v -> sendMenu(true)));
        panel.addView(panelButton("Sembunyikan Menu", v -> sendMenu(false)));
        panel.addView(panelButton("Buka Injector", v -> {
            Intent i = new Intent(this, MainActivity.class);
            i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            startActivity(i);
        }));
        panel.addView(panelButton("Tutup Logo", v -> {
            userClosed = true; gameSessionArmed = false; try { logoPrefs(this).edit().putBoolean("logo_armed", false).apply(); } catch (Throwable ignored) { }
            removeView();
            stopSelf();
        }));
        root.addView(panel);

        params = new WindowManager.LayoutParams(
                WindowManager.LayoutParams.WRAP_CONTENT,
                WindowManager.LayoutParams.WRAP_CONTENT,
                Build.VERSION.SDK_INT >= 26
                        ? WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY
                        : WindowManager.LayoutParams.TYPE_PHONE,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                        | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN,
                PixelFormat.TRANSLUCENT);
        params.gravity = Gravity.TOP | Gravity.START;
        params.x = dp(14);
        params.y = dp(110);

        logo.setOnTouchListener(new View.OnTouchListener() {
            private float downX, downY;
            private int startX, startY;
            private long downAt;
            @Override public boolean onTouch(View v, MotionEvent e) {
                switch (e.getActionMasked()) {
                    case MotionEvent.ACTION_DOWN:
                        downX = e.getRawX(); downY = e.getRawY();
                        startX = params.x; startY = params.y;
                        downAt = System.currentTimeMillis();
                        return true;
                    case MotionEvent.ACTION_MOVE:
                        params.x = Math.max(0, startX + Math.round(e.getRawX() - downX));
                        params.y = Math.max(0, startY + Math.round(e.getRawY() - downY));
                        try { wm.updateViewLayout(root, params); } catch (Throwable ignored) { }
                        return true;
                    case MotionEvent.ACTION_UP:
                        boolean tap = Math.hypot(e.getRawX() - downX, e.getRawY() - downY) < dp(12)
                                && System.currentTimeMillis() - downAt < 500;
                        if (tap) {
                            boolean open = panel.getVisibility() != View.VISIBLE;
                            panel.setVisibility(open ? View.VISIBLE : View.GONE);
                            if (open) sendMenu(true);
                        }
                        return true;
                    default:
                        return false;
                }
            }
        });
    }

    private void sendMenu(boolean show) {
        if (status != null) status.setText(show ? "Mengirim perintah tampil menu..."
                : "Mengirim perintah sembunyi menu...");
        new Thread(() -> {
            boolean ok = false;
            try { ok = show ? ModInjector.showMenu() : ModInjector.hideMenu(); }
            catch (Throwable ignored) { }
            final boolean result = ok;
            handler.post(() -> {
                if (status == null) return;
                status.setText(result
                        ? (show ? "Perintah menu terkirim. Menu game seharusnya tampil."
                                : "Perintah sembunyi menu terkirim.")
                        : "Payload belum siap; logo tetap aktif. Tunggu inject selesai, lalu ketuk lagi.");
            });
        }, "floating-menu-cmd").start();
    }
}
