#pragma once
// State bersama antara worker thread (payload.cpp — SATU-SATUNYA yang boleh
// memanggil fungsi game) dan render thread (imgui_menu.cpp — hook
// eglSwapBuffers, HANYA menggambar + mengubah flag di sini).
//
// ATURAN PERFORMA / STABILITAS (wajib):
// - Tidak ada alokasi heap di sini: semua buffer statis, ukuran tetap.
// - Menu tidak pernah memanggil fungsi game langsung; ia hanya menaruh
//   request (req_*) — worker mengeksekusi lalu mengosongkannya.
// - Semua field ditulis satu thread dan dibaca thread lain; tipe sederhana
//   (volatile) sudah cukup untuk flag/angka; string pendek ditulis dengan
//   memcpy + NUL, dibaca worker apa adanya (robekan satu frame ditoleransi
//   karena worker memvalidasi isi sebelum pakai).
// - ESP: worker mengisi g_esp[] max 64 entri tiap 1 detik; render hanya baca.
#include <stdbool.h>
#include <stdint.h>
#include <mutex>
#include <utility>
#include <vector>

#define ESP_MAX 64
#define LEVEL_NAME_MAX 128

typedef struct { float x, y, z; } Vector3;
typedef struct {
    float sx, sy;
    float head_y, foot_y;      // posisi layar (piksel); <0 bila di luar layar
    Vector3 world;  // posisi dunia (cm)
    float dist;        // jarak dari pemain (meter game); -1 bila tidak diketahui
    float hp;          // 0..1 (fraksi) atau -1 bila tidak diketahui (max HP belum dipetakan)
    float hp_raw;      // HP mentah (TCS: float di DamageReceiver+0x1DC); -1 bila tidak dibaca
    bool visible;      // LineOfSightTo (bila tersedia)
    char name[32];     // "Musuh" (nama asli belum dipetakan — jangan diarang)
} EspEntry;

// --- toggle (menu -> worker) ---
typedef struct {
    volatile bool menu_visible;   // menu utama tampil (default true saat pertama load)
    volatile bool god;
    volatile bool fly;
    volatile bool ghost;
    volatile bool debug_cam;
    volatile bool slomo;
    volatile float slomo_scale;   // 0.1..1.0, default 0.5
    volatile bool esp;
    volatile bool aimbot_exp;     // EKSPERIMENTAL — hanya dari cmd.json, menu menampilkannya nonaktif
    // Gerakan kamera debug (menu: tombol tahan): arah -1/0/+1 per sumbu, worker terapkan tiap 100 ms
    volatile bool cam_move_active;
    volatile float cam_move_f, cam_move_r, cam_move_u; // maju, kanan, naik
    volatile float cam_speed;     // m/detik, default 5
    // --- request sekali jalan (menu set 1, worker eksekusi lalu 0-kan) ---
    volatile int req_add_shiny;   // jumlah (>0 = jalankan)
    volatile int req_add_spatula;
    volatile int req_add_sock;
    volatile int req_add_health;
    volatile int req_kill_all;    // 1 = jalankan
    volatile int req_unlock_levels;
    volatile int req_unlock_abilities;
    volatile int req_unlock_costumes;   // TCS
    volatile int req_add_doubloon;      // jumlah TCS (>0 = jalankan)
    volatile int req_doubloon_type;     // enum ECS_CurrencyType (0 = diduga Doubloon — belum dipetakan)
    volatile int req_teleport;          // 1 = jalankan TeleportTo ke req_tx/ty/tz
    volatile float req_tx, req_ty, req_tz;
    volatile int req_load_level;        // 1 = OnlyLoadLevel(req_level_name)
    volatile int req_travel_level;      // 1 = ClientTravel(req_level_name)
    volatile int req_tp_level_start;    // 1 = TeleportPlayerToLevelStart(req_level_name)
    char req_level_name[LEVEL_NAME_MAX]; // path map, mis. /Game/Maps/NamaMap (DARI .pak — jangan diarang)
} SpState;

// --- status (worker -> menu/app) ---
typedef struct {
    volatile int esp_state;    // 0=belum dicoba, 1=aktif (N musuh), 2=enumerasi belum terverifikasi, 3=tidak ada musuh
    volatile int esp_count;
    volatile int enum_ok;      // 1 = layout GUObjectArray + rantai kelas terverifikasi runtime
    volatile int god_applied;  // 1 = flag god sedang diterapkan
    volatile int fly_mode;     // 0=jalan, 1=terbang
    volatile int cam_active;   // 1 = kamera debug aktif
    char note[128];            // catatan status singkat (ditulis worker, dibaca menu)
} SpStatus;

typedef struct {
    std::vector<EspEntry> entries;
    volatile int count;
    volatile long long updated_ms; // mono_ms saat terakhir diisi worker
} EspData;

// Satu instance global (didefinisikan di payload.cpp; imgui_menu.cpp extern).
extern SpState g_sp;
extern SpStatus g_st;
extern EspData g_esp;
extern std::mutex g_esp_mutex;
// ESP pakai std::vector (pola bahan Kas): snapshot diganti utuh di bawah
// mutex, entri lama tidak menumpuk dan render tidak membaca data setengah jadi.
inline void esp_publish(std::vector<EspEntry> &&entries, long long now_ms) {
    std::lock_guard<std::mutex> lock(g_esp_mutex);
    g_esp.count = (int)entries.size();
    g_esp.entries = std::move(entries);
    g_esp.updated_ms = now_ms;
}
inline std::vector<EspEntry> esp_snapshot() {
    std::lock_guard<std::mutex> lock(g_esp_mutex);
    return g_esp.entries;
}
inline void esp_clear() {
    std::lock_guard<std::mutex> lock(g_esp_mutex);
    g_esp.entries.clear();
    g_esp.count = 0;
    g_esp.updated_ms = 0;
}
