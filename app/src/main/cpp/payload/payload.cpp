// Hozin SpongeBob Mod — payload native (SATU .so, DUA profil game).
//
// SATU APK, dua profil: BFBB (com.hg.bfbb) + Cosmic Shake (com.hg.cosmicshake).
// Profil dipilih dari package proses (/proc/self/cmdline) atau config yang
// ditulis aplikasi. Semua alamat fungsi dicari lewat pattern-scan
// (patterns_bfbb.h / patterns_tcs.h) — TIDAK ada offset hardcode untuk
// alamat fungsi. Offset member (CheatManager, Pawn, flag god mode) sudah
// dibuktikan dari disassembly (laporan tahap 2) dan dicatat di
// game_profiles.h.
//
// Cara kerja (kerangka hozin-hcr-mod):
//  1. Constructor -> thread init: tunggu libUE4.so ter-load, deteksi profil,
//     pattern-scan, resolve alamat fungsi, hook eglSwapBuffers (ImGui).
//  2. Loop worker 100 ms: baca cmd.json tiap 0,5 dtk (gaya HCR), resolve
//     instance (GWorld -> PC -> CheatManager/Pawn), terapkan toggle,
//     jalankan aksi sekali jalan, refresh data ESP tiap 1 dtk, tulis
//     status.json tiap ~2 dtk (heartbeat).
//  3. SEMUA pemanggilan fungsi game terjadi di worker thread — TIDAK PERNAH
//     di thread render (hook eglSwapBuffers). Menu ImGui hanya mengubah
//     flag/request (shared_state.h); worker yang mengeksekusi.
//  4. Fail-safe: pola tidak cocok = fungsi tidak dipanggil, status jujur
//     "gagal", tidak ada patch buta. Pointer selalu divalidasi (addr_ok)
//     sebelum deref; null (game belum masuk level, aktor belum spawn)
//     ditangani tanpa crash.
//
// YANG TIDAK DIPAKAI (koreksi tahap 2, JANGAN dihidupkan lagi):
//  - UCheatManager::Fly / Ghost — STUB KOSONG (satu `ret`). Fly yang benar:
//    SetMovementMode(MOVE_Flying=5); TCS tambahan via UPL_CheatsUtils::
//    ExecuteCheat(UPL_FlyCheat). Ghost = SetActorEnableCollision(false)
//    + Flying (tanpa Flying, collision mati = jatuh menembus lantai).
//  - TCS +0x1E1 (flag MATI) — jangan dipakai sebagai god mode.
//  - Engine God() TCS — efektivitas belum terbukti; pakai bBlockAllDamage.
//  - Attack range — TIDAK diimplementasikan (tidak ada satu nilai range;
//    PENDING RE).
//  - Mission-state editing — PENDING RE (Level Select + teleport saja).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <pthread.h>
#include <dlfcn.h>
#include <signal.h>
#include <ucontext.h>
#include <time.h>
#include <math.h>
#include <sys/mman.h>
#include <android/log.h>
#include "scanner.h"
#include "dobby.h"
#include "patterns_common.h"
#include "patterns_bfbb.h"
#include "patterns_tcs.h"
#include "addr_verify.h"
#include "game_profiles.h"
#include "ue_types.h"
#include "shared_state.h"
#include "imgui_menu.h"

#define TAG "SpBobMod"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

#define CMD_PATH    "/data/local/tmp/spbob_mod_cmd.json"
#define CONF_TMP    "/data/local/tmp/spbob_mod_config.json"
#define CONF_PRIV   "/data/data/com.hozinking.spbobmod/files/config.json"
#define STATUS_PATH "/data/local/tmp/spbob_mod_status.json"
#define BOOT_PATH   "/data/local/tmp/spbob_mod_boot.json"
#define CRASH_PATH  "/data/local/tmp/spbob_mod_crash.json"

// ---------- breadcrumb boot ----------
static void boot_stage(const char *stage) {
    int fd = open(BOOT_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    const char *a = "{\"stage\":\"";
    const char *b = "\"}\n";
    size_t la = strlen(a), ls = strlen(stage), lb = strlen(b);
    char buf[128];
    if (la + ls + lb < sizeof(buf)) {
        memcpy(buf, a, la);
        memcpy(buf + la, stage, ls);
        memcpy(buf + la + ls, b, lb);
        ssize_t w = write(fd, buf, la + ls + lb);
        (void)w;
    }
    close(fd);
}

static void boot_stage_base(uintptr_t base) {
    int fd = open(BOOT_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    char buf[128];
    int n = snprintf(buf, sizeof(buf),
                     "{\"stage\":\"base_found\",\"base\":\"0x%lx\"}\n",
                     (unsigned long)base);
    if (n > 0 && (size_t)n < sizeof(buf)) {
        ssize_t w = write(fd, buf, (size_t)n);
        (void)w;
    }
    close(fd);
}

// ---------- penangkap crash (pola HCR v1.10.1) ----------
// Hanya open/write/close + format manual (async-signal-safe).
static volatile sig_atomic_t g_crash_written = 0;

static int crash_hex(char *dst, uintptr_t v) {
    static const char d[] = "0123456789abcdef";
    char tmp[16];
    int n = 0;
    if (v == 0) tmp[n++] = '0';
    else while (v && n < 16) { tmp[n++] = d[v & 0xf]; v >>= 4; }
    dst[0] = '0'; dst[1] = 'x';
    int k = 2;
    for (int i = n - 1; i >= 0; i--) dst[k++] = tmp[i];
    return k;
}

static void crash_handler(int sig, siginfo_t *info, void *uc) {
    (void)info;
    if (g_crash_written) {
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = SIG_DFL;
        sigaction(sig, &sa, NULL);
        raise(sig);
        return;
    }
    g_crash_written = 1;
    uintptr_t pc = 0;
#if defined(__aarch64__)
    if (uc) pc = (uintptr_t)((ucontext_t *)uc)->uc_mcontext.pc;
#endif
    char buf[128];
    const char *a = "{\"crash\":true,\"signal\":";
    int n = 0;
    while (a[n]) { buf[n] = a[n]; n++; }
    char sb[4]; int sn = 0;
    int s = sig;
    if (s >= 10) sb[sn++] = (char)('0' + s / 10);
    sb[sn++] = (char)('0' + s % 10);
    for (int i = 0; i < sn; i++) buf[n++] = sb[i];
    const char *b = ",\"pc\":\"";
    int m = 0; while (b[m]) buf[n++] = b[m++];
    n += crash_hex(buf + n, pc);
    const char *c = "\"}\n";
    m = 0; while (c[m]) buf[n++] = c[m++];
    int fd = open(CRASH_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) { ssize_t w = write(fd, buf, (size_t)n); (void)w; close(fd); }
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = SIG_DFL;
    sigaction(sig, &sa, NULL);
    raise(sig);
}

static void install_crash_handler(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = crash_handler;
    sa.sa_flags = SA_SIGINFO;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGABRT, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
}

// ---------- validasi pointer (pola HCR v1.10.1) ----------
// addr_ok(): alamat harus dalam SATU mapping readable di /proc/self/maps
// (cache 2 detik — parse tiap deref terlalu mahal).
#define MAPS_MAX 512
struct MapRange { uintptr_t start, end; };
static struct MapRange g_maps[MAPS_MAX];
static int g_maps_n = 0;
static long long g_maps_ms = 0;

static long long mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void refresh_maps(void) {
    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) return;
    char line[1024];
    int n = 0;
    while (n < MAPS_MAX && fgets(line, sizeof(line), f)) {
        uintptr_t s = 0, e = 0;
        char perms[8] = {0};
        if (sscanf(line, "%lx-%lx %7s", &s, &e, perms) != 3) continue;
        if (perms[0] != 'r') continue;
        if (e <= s) continue;
        g_maps[n].start = s;
        g_maps[n].end = e;
        n++;
    }
    fclose(f);
    g_maps_n = n;
    g_maps_ms = mono_ms();
}

static bool addr_ok(const void *p, size_t len) {
    if (!p || len == 0) return false;
    uintptr_t a = (uintptr_t)p;
    if (a + len < a) return false;
    if (g_maps_n == 0 || mono_ms() - g_maps_ms > 2000) refresh_maps();
    for (int i = 0; i < g_maps_n; i++) {
        if (a >= g_maps[i].start && a + len <= g_maps[i].end) return true;
    }
    return false;
}

static bool ptr_ok(const void *p) {
    return p && ((uintptr_t)p & 7) == 0 && addr_ok(p, 8);
}

// ---------- JSON minimal (pola HCR) ----------
static bool json_bool(const char *js, const char *key, bool dflt) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(js, pat);
    if (!p) return dflt;
    p = strchr(p, ':');
    if (!p) return dflt;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (strncmp(p, "true", 4) == 0) return true;
    if (strncmp(p, "false", 5) == 0) return false;
    return dflt;
}

static bool json_int(const char *js, const char *key, int *out) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(js, pat);
    if (!p) return false;
    p = strchr(p, ':');
    if (!p) return false;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    char *end = NULL;
    long v = strtol(p, &end, 10);
    if (end == p) return false;
    *out = (int)v;
    return true;
}

static bool json_float(const char *js, const char *key, float *out) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(js, pat);
    if (!p) return false;
    p = strchr(p, ':');
    if (!p) return false;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    char *end = NULL;
    double v = strtod(p, &end);
    if (end == p) return false;
    *out = (float)v;
    return true;
}

static bool json_str(const char *js, const char *key, char *out, size_t outsz) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(js, pat);
    if (!p) return false;
    p = strchr(p, ':');
    if (!p) return false;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '"') return false;
    p++;
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < outsz) out[i++] = *p++;
    out[i] = 0;
    return *p == '"';
}

static bool read_json_file(const char *path, char *out, size_t outsz) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return false;
    ssize_t n = read(fd, out, outsz - 1);
    close(fd);
    if (n <= 0) return false;
    out[n] = '\0';
    return true;
}

// ---------- memory: scan + patch (pola HCR) ----------
static uintptr_t scan_pat(const uint8_t *base, size_t size,
                          const uint8_t *pat, const uint8_t *mask, size_t n) {
    for (size_t i = 0; i + n <= size; i++) {
        size_t j = 0;
        for (; j < n; j++) {
            if ((base[i + j] & mask[j]) != (pat[j] & mask[j])) break;
        }
        if (j == n) return (uintptr_t)(base + i);
    }
    return 0;
}

// Cari segmen r-xp milik lib .so game di memori proses ini.
static uintptr_t g_text_base = 0;
static size_t g_text_size = 0;
static bool find_lib(const char *soname, uintptr_t *out_base, size_t *out_size) {
    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) return false;
    char line[1024];
    uintptr_t mod_base = UINTPTR_MAX, mod_end = 0;
    uintptr_t text_base = UINTPTR_MAX, text_end = 0;
    size_t soname_len = strlen(soname);
    while (fgets(line, sizeof(line), f)) {
        char *path = strchr(line, '/');
        if (!path) continue;
        size_t path_len = strlen(path);
        while (path_len && (path[path_len-1] == '\n' || path[path_len-1] == ' ')) path[--path_len] = 0;
        if (path_len < soname_len || strcmp(path + path_len - soname_len, soname) != 0) continue;
        if (path_len > soname_len && path[path_len - soname_len - 1] != '/') continue;
        unsigned long long lo = 0, hi = 0, off = 0;
        char perms[8] = {0};
        if (sscanf(line, "%llx-%llx %7s %llx", &lo, &hi, perms, &off) != 4) continue;
        uintptr_t candidate = (uintptr_t)(lo - off);
        if (candidate < mod_base) mod_base = candidate;
        if ((uintptr_t)hi > mod_end) mod_end = (uintptr_t)hi;
        if (perms[2] == 'x') {
            if ((uintptr_t)lo < text_base) text_base = (uintptr_t)lo;
            if ((uintptr_t)hi > text_end) text_end = (uintptr_t)hi;
        }
    }
    fclose(f);
    if (mod_base == UINTPTR_MAX || mod_end <= mod_base) return false;
    *out_base = mod_base;
    *out_size = (size_t)(mod_end - mod_base);
    if (text_base != UINTPTR_MAX && text_end > text_base) {
        g_text_base = text_base;
        g_text_size = (size_t)(text_end - text_base);
    } else {
        g_text_base = mod_base;
        g_text_size = *out_size;
    }
    return true;
}

static bool mprotect_range(uintptr_t addr, size_t len) {
    uintptr_t first = addr & ~(uintptr_t)0xFFF;
    uintptr_t last = (addr + len - 1) & ~(uintptr_t)0xFFF;
    return mprotect((void *)first, (last - first) + 0x1000,
                    PROT_READ | PROT_WRITE | PROT_EXEC) == 0;
}

static bool patch4(uintptr_t addr, const uint8_t *b4) {
    if (!mprotect_range(addr, 4)) {
        LOGE("mprotect gagal @ %p", (void *)addr);
        return false;
    }
    memcpy((void *)addr, b4, 4);
    __builtin___clear_cache((char *)addr, (char *)(addr + 4));
    return true;
}

static bool verify4(uintptr_t addr, const uint8_t *expect) {
    uint8_t cur[4];
    memcpy(cur, (const void *)addr, 4);
    return memcmp(cur, expect, 4) == 0;
}

// Tulis 1 byte + verifikasi read-back (dipakai untuk flag boolean:
// BFBB [karakter+0x7a0], TCS [DamageReceiver+0x190]).
static bool patch1_verify(uintptr_t addr, uint8_t v) {
    if (!addr_ok((const void *)addr, 1)) return false;
    if (!mprotect_range(addr, 1)) return false;
    *(volatile uint8_t *)addr = v;
    __builtin___clear_cache((char *)addr, (char *)(addr + 1));
    return *(volatile uint8_t *)addr == v;
}

// ==================== STATE GLOBAL ====================
SpState g_sp = { .menu_visible = true, .slomo_scale = 0.5f, .cam_speed = 5.0f,
                 .req_doubloon_type = 0 };
SpStatus g_st = { 0 };
EspData g_esp;
std::mutex g_esp_mutex;

static const GameProfile *g_prof = NULL;
static uintptr_t g_lib_base = 0;
static size_t g_lib_size = 0;
static bool g_lib_found = false;
static char g_game_name[16] = "?";

// Status pola per id (untuk status.json): 1=ok, 0=gagal, -1=belum discan.
#define PATSTAT_MAX 64
static struct { const char *id; int ok; uintptr_t addr; } g_patstat[PATSTAT_MAX];
static int g_patstat_n = 0;

static void patstat_set(const char *id, int ok, uintptr_t addr) {
    for (int i = 0; i < g_patstat_n; i++)
        if (strcmp(g_patstat[i].id, id) == 0) {
            g_patstat[i].ok = ok; g_patstat[i].addr = addr; return;
        }
    if (g_patstat_n < PATSTAT_MAX) {
        g_patstat[g_patstat_n].id = id;
        g_patstat[g_patstat_n].ok = ok;
        g_patstat[g_patstat_n].addr = addr;
        g_patstat_n++;
    }
}

static uintptr_t pat_addr(const char *id) {
    for (int i = 0; i < g_patstat_n; i++)
        if (strcmp(g_patstat[i].id, id) == 0)
            return g_patstat[i].ok ? g_patstat[i].addr : 0;
    return 0;
}

// ---------- pointer fungsi game (di-resolve dari pola) ----------
static GetFirstPlayerController_t p_GetFirstPC = NULL;
static EnableCheats_t p_EnableCheats = NULL;
static AddItemAmount_t p_AddItemAmount = NULL;
static CheatInt_t p_AddShiny = NULL, p_AddSpatula = NULL, p_AddSock = NULL;
static CheatInt_t p_AddHealth = NULL, p_SetHealth = NULL;
static CheatVoid_t p_KillAllEnemies = NULL, p_UnlockAllLevels = NULL;
static CheatVoid_t p_AwardAllAbilities = NULL;
static CheatVoid_t p_UnlockAllCostumes = NULL, p_UnlockAllAbilities = NULL;
static SetInvincibility_t p_SetInvincibility = NULL;
static SetMovementMode_t p_SetMovementMode = NULL;
static SetActorEnableCollision_t p_SetActorEnableCollision = NULL;
static CollectedCurrency_t p_CollectedCurrency = NULL;
static GetPersistenceSystem_t p_GetPersistenceSystem = NULL;
static TeleportTo_t p_TeleportTo = NULL;
static Slomo_t p_Slomo = NULL;
static DebugCamera_t p_ToggleDebugCam = NULL, p_EnableDebugCam = NULL;
static DebugCamera_t p_DisableDebugCam = NULL;
static ProcessEvent_t p_ProcessEvent = NULL;
static ProjectWorldToScreen_t p_ProjectW2S = NULL;
static LineOfSightTo_t p_LineOfSightTo = NULL;
static GetControlRotation_t p_GetControlRotation = NULL;
static SetControlRotation_t p_SetControlRotation = NULL;
static SetActorLocation_t p_SetActorLocation = NULL;
static SetActorRotation_t p_SetActorRotation = NULL;
static GetComponentByClass_t p_GetComponentByClass = NULL;
static StaticClass_t p_StaticClassEnemy = NULL, p_StaticClassCharacter = NULL;
static StaticClass_t p_StaticClassDmgRecv = NULL, p_StaticClassEnemyDmgRecv = NULL;
static StaticClass_t p_ZConstructFlyCheatClass = NULL; // TCS UPL_FlyCheat UClass
// Level Select
static void (*p_OnlyLoadLevel)(void *cm, FName fname) = NULL;
static bool (*p_OpenLevel)(const void *ctx, FName fname, bool abs_, const FString *opts) = NULL;
static void (*p_ClientTravel)(void *pc, const FString *url, int type, bool seamless, FGuid guid) = NULL;
static void (*p_FNameCtor)(FName *fname_out, const char *name, int find_type) = NULL;
static void (*p_TeleportPlayerToLevelStart)(const void *world, const FName *fname, bool b) = NULL;
// TCS fly via ExecuteCheat (jalur game sendiri)
static void (*p_ExecuteCheat)(void *ctx, void *cheat_class, void *pc) = NULL;

// UFunction untuk ProcessEvent (diambil dari Z_Construct — panggil sekali)
static void *g_ufunc_get_actor_location = NULL;
static void *g_ufunc_set_actor_enable_collision = NULL; // TCS

// ---------- instance (di-resolve tiap loop, cache + validasi) ----------
static void *g_world = NULL, *g_pc = NULL, *g_cm = NULL, *g_pawn = NULL;
static void *g_dmg_recv = NULL; // TCS: DamageReceiverComponent milik pawn
static void *g_aactor_class = NULL; // diturunkan dari rantai kelas (ESP)
static bool g_layout_ok = false;    // rantai kelas + GUObjectArray terverifikasi

// ---------- deteksi profil ----------
static const GameProfile *detect_profile(void) {
    char buf[512];
    // 1) config yang ditulis aplikasi (target_package)
    if (read_json_file(CONF_TMP, buf, sizeof(buf))) {
        char pkg[128];
        if (json_str(buf, "target_package", pkg, sizeof(pkg))) {
            const GameProfile *p = profile_for_package(pkg);
            if (p) return p;
        }
    }
    // 2) package proses ini (/proc/self/cmdline)
    FILE *f = fopen("/proc/self/cmdline", "r");
    if (f) {
        char cmd[256] = {0};
        size_t n = fread(cmd, 1, sizeof(cmd) - 1, f);
        fclose(f);
        if (n > 0) {
            const GameProfile *p = profile_for_package(cmd);
            if (p) return p;
        }
    }
    return NULL;
}

// ---------- resolve pola + verifikasi VA ----------
static void resolve_patterns(void) {
    const SpPattern *tbl = NULL;
    int n = 0;
    const VaVerify *vtbl = NULL;
    int vn = 0;
    if (g_prof->id == GAME_BFBB) {
        tbl = BFBB_PATTERNS; n = BFBB_PATTERN_COUNT;
        vtbl = BFBB_VA_VERIFY; vn = BFBB_VA_VERIFY_COUNT;
    } else {
        tbl = TCS_PATTERNS; n = TCS_PATTERN_COUNT;
        vtbl = TCS_VA_VERIFY; vn = TCS_VA_VERIFY_COUNT;
    }
    for (int i = 0; i < n; i++) {
        uintptr_t a = 0;
        if (tbl[i].unique) {
            a = scan_pat((const uint8_t *)g_text_base, g_text_size,
                         tbl[i].pat, tbl[i].mask, tbl[i].len);
            // Verifikasi tambahan: alamat hasil scan harus cocok dengan VA
            // yang diharapkan (toleransi: bila scan ketemu di VA lain, tetap
            // pakai hasil scan — tapi catat bila berbeda jauh).
            if (a && (uintptr_t)(a - g_lib_base) != tbl[i].va) {
                LOGI("pola %s: scan @ base+0x%zx, VA harap 0x%zx (pakai hasil scan)",
                     tbl[i].id, (size_t)(a - g_lib_base), (size_t)tbl[i].va);
            }
        } else {
            LOGE("pola %s TIDAK UNIK — tidak dipakai", tbl[i].id);
        }
        patstat_set(tbl[i].id, a ? 1 : 0, a);
        if (!a) LOGE("pola %s: GAGAL (game mungkin update)", tbl[i].id);
    }
    // Verifikasi VA+byte eksak (StaticClass — pola tidak unik).
    for (int i = 0; i < vn; i++) {
        uintptr_t a = g_lib_base + vtbl[i].va;
        bool ok = addr_ok((const void *)a, 32) &&
                  memcmp((const void *)a, vtbl[i].expect, 32) == 0;
        patstat_set(vtbl[i].id, ok ? 1 : 0, ok ? a : 0);
        if (!ok) LOGE("va-verify %s: GAGAL @ 0x%zx", vtbl[i].id, (size_t)vtbl[i].va);
    }
    // Petakan ke pointer fungsi.
#define R(id, dst, type) do { uintptr_t _a = pat_addr(id); \
    dst = _a ? (type)(void *)_a : NULL; } while (0)
    R("get_first_player_controller", p_GetFirstPC, GetFirstPlayerController_t);
    R("enable_cheats", p_EnableCheats, EnableCheats_t);
    R("add_item_amount", p_AddItemAmount, AddItemAmount_t);
    R("add_shiny", p_AddShiny, CheatInt_t);
    R("add_spatula", p_AddSpatula, CheatInt_t);
    R("add_sock", p_AddSock, CheatInt_t);
    R("add_health", p_AddHealth, CheatInt_t);
    R("set_health", p_SetHealth, CheatInt_t);
    R("kill_all_enemies", p_KillAllEnemies, CheatVoid_t);
    R("unlock_all_levels", p_UnlockAllLevels, CheatVoid_t);
    R("award_all_abilities", p_AwardAllAbilities, CheatVoid_t);
    R("unlock_all_costumes", p_UnlockAllCostumes, CheatVoid_t);
    R("unlock_all_abilities", p_UnlockAllAbilities, CheatVoid_t);
    R("set_invincibility", p_SetInvincibility, SetInvincibility_t);
    R("set_movement_mode", p_SetMovementMode, SetMovementMode_t);
    R("set_actor_enable_collision", p_SetActorEnableCollision, SetActorEnableCollision_t);
    R("collected_currency", p_CollectedCurrency, CollectedCurrency_t);
    R("get_persistence_system", p_GetPersistenceSystem, GetPersistenceSystem_t);
    R("teleport_to", p_TeleportTo, TeleportTo_t);
    R("slomo", p_Slomo, Slomo_t);
    R("toggle_debug_camera", p_ToggleDebugCam, DebugCamera_t);
    R("enable_debug_camera", p_EnableDebugCam, DebugCamera_t);
    R("disable_debug_camera", p_DisableDebugCam, DebugCamera_t);
    R("process_event", p_ProcessEvent, ProcessEvent_t);
    R("project_world_to_screen", p_ProjectW2S, ProjectWorldToScreen_t);
    R("line_of_sight_to", p_LineOfSightTo, LineOfSightTo_t);
    R("get_control_rotation", p_GetControlRotation, GetControlRotation_t);
    R("set_control_rotation", p_SetControlRotation, SetControlRotation_t);
    R("set_actor_location", p_SetActorLocation, SetActorLocation_t);
    R("set_actor_rotation", p_SetActorRotation, SetActorRotation_t);
    R("get_component_by_class", p_GetComponentByClass, GetComponentByClass_t);
    R("staticclass_enemy", p_StaticClassEnemy, StaticClass_t);
    R("staticclass_character", p_StaticClassCharacter, StaticClass_t);
    R("staticclass_dmg_recv", p_StaticClassDmgRecv, StaticClass_t);
    R("staticclass_enemy_dmg_recv", p_StaticClassEnemyDmgRecv, StaticClass_t);
    R("zconstruct_upl_flycheat_class", p_ZConstructFlyCheatClass, StaticClass_t);
    R("only_load_level", p_OnlyLoadLevel, void (*)(void *, FName));
    R("open_level", p_OpenLevel, bool (*)(const void *, FName, bool, const FString *));
    R("client_travel", p_ClientTravel, void (*)(void *, const FString *, int, bool, FGuid));
    R("fname_ctor_ansi", p_FNameCtor, void (*)(FName *, const char *, int));
    R("teleport_player_to_level_start", p_TeleportPlayerToLevelStart,
      void (*)(const void *, const FName *, bool));
    R("execute_cheat_utils", p_ExecuteCheat,
      void (*)(void *, void *, void *));
#undef R
    // TCS ghost: TIDAK ada native SetActorEnableCollision di dynsym.
    // Jalur TCS = ProcessEvent + UFunction SetActorEnableCollision
    // (Z_Construct 0xca7198c, lihat resolve_ufuncs()). Tidak ada pola
    // terpisah yang diperlukan untuk itu.
}

// UFunction untuk ProcessEvent: panggil Z_Construct_* (kembalikan UFunction*).
static void resolve_ufuncs(void) {
    // Z_Construct_UFunction_AActor_K2_GetActorLocation:
    // BFBB 0x72aac0c, TCS 0xca70d24 (alamat dari dynsym; panggil = dapat UFunction*).
    uintptr_t z_k2 = g_lib_base + (g_prof->id == GAME_BFBB ? 0x72aac0c : 0xca70d24);
    if (addr_ok((const void *)z_k2, 4)) {
        ZConstructUFunction_t zf = (ZConstructUFunction_t)(void *)z_k2;
        g_ufunc_get_actor_location = zf();
        if (!ptr_ok(g_ufunc_get_actor_location)) g_ufunc_get_actor_location = NULL;
    }
    // TCS: Z_Construct_UFunction_AActor_SetActorEnableCollision 0xca7198c.
    if (g_prof->id == GAME_TCS) {
        uintptr_t z = g_lib_base + 0xca7198c;
        if (addr_ok((const void *)z, 4)) {
            ZConstructUFunction_t zf = (ZConstructUFunction_t)(void *)z;
            g_ufunc_set_actor_enable_collision = zf();
            if (!ptr_ok(g_ufunc_set_actor_enable_collision))
                g_ufunc_set_actor_enable_collision = NULL;
        }
    }
}

// ---------- instance ----------
// Semua baca pointer divalidasi; NULL = game belum masuk level (bukan crash).
static bool resolve_instances(void) {
    if (!p_GetFirstPC || !g_lib_base) return false;
    void *world = *(void **)(g_lib_base + g_prof->gworld_va);
    if (!ptr_ok(world)) { g_world = g_pc = g_cm = g_pawn = NULL; return false; }
    g_world = world;
    void *pc = p_GetFirstPC(world);
    if (!ptr_ok(pc)) { g_pc = g_cm = g_pawn = NULL; return false; }
    g_pc = pc;
    void *cm = *(void **)((char *)pc + g_prof->pc_cheat_manager_off);
    if (!ptr_ok(cm)) {
        // Spawn bila belum ada (EnableCheats tidak memeriksa — hanya bila NULL).
        if (p_EnableCheats) {
            p_EnableCheats(pc);
            cm = *(void **)((char *)pc + g_prof->pc_cheat_manager_off);
        }
    }
    g_cm = ptr_ok(cm) ? cm : NULL;
    void *pawn = *(void **)((char *)pc + g_prof->pc_pawn_off);
    g_pawn = ptr_ok(pawn) ? pawn : NULL;
    // TCS: DamageReceiverComponent milik pawn (untuk god mode + HP musuh).
    g_dmg_recv = NULL;
    if (g_prof->id == GAME_TCS && g_pawn && p_GetComponentByClass && p_StaticClassDmgRecv) {
        void *cls = p_StaticClassDmgRecv();
        if (ptr_ok(cls))
            g_dmg_recv = p_GetComponentByClass(g_pawn, cls);
        if (!ptr_ok(g_dmg_recv)) g_dmg_recv = NULL;
    }
    return g_pc != NULL;
}

// ---------- rantai kelas (ESP) ----------
// UObject: Class di +0x10. UStruct: SuperStruct di +0x30 (konvensi UE 4.25-4.27).
// Validasi runtime: rantai kelas musuh harus berakhir di NULL dalam <=32 langkah,
// dan kelas AActor diturunkan sebagai: kelas yang SuperStruct-nya = UObject
// (kelas yang SuperStruct-nya NULL adalah UObject; induknya = AActor).
static void *obj_class(void *obj) {
    if (!ptr_ok(obj)) return NULL;
    void *cls = *(void **)((char *)obj + 0x10);
    return ptr_ok(cls) ? cls : NULL;
}

static void *cls_super(void *cls) {
    if (!ptr_ok(cls)) return NULL;
    if (!addr_ok((char *)cls + 0x30, 8)) return (void *)1; // penanda rusak
    return *(void **)((char *)cls + 0x30);
}

// Turunkan kelas AActor dari rantai kelas yang diketahui (musuh/karakter).
// Return NULL bila rantai rusak (layout belum cocok -> ESP nonaktif).
static void *derive_aactor_class(void *known_class) {
    if (!ptr_ok(known_class)) return NULL;
    void *cls = known_class;
    void *prev = NULL;
    for (int i = 0; i < 32 && cls; i++) {
        if (!ptr_ok(cls)) return NULL;
        void *sup = cls_super(cls);
        if (sup == (void *)1) return NULL; // baca rusak
        if (!sup) {
            // cls ini = UObject (SuperStruct NULL). Induknya = AActor.
            return prev;
        }
        prev = cls;
        cls = sup;
    }
    return NULL;
}

static bool class_is_or_derives(void *cls, void *base) {
    for (int i = 0; i < 32 && cls; i++) {
        if (!ptr_ok(cls)) return false;
        if (cls == base) return true;
        void *sup = cls_super(cls);
        if (sup == (void *)1 || !sup) return false;
        cls = sup;
    }
    return false;
}

// Validasi layout ESP sekali di init (dan ulang bila gagal, tiap 30 dtk).
static bool validate_esp_layout(void) {
    void *enemy_cls = NULL;
    if (g_prof->id == GAME_BFBB) {
        if (!p_StaticClassEnemy) return false;
        enemy_cls = p_StaticClassEnemy();
    } else {
        if (!p_StaticClassEnemyDmgRecv) return false;
        // Untuk TCS, rantai diuji dari kelas komponen (juga UClass).
        enemy_cls = p_StaticClassEnemyDmgRecv();
    }
    if (!ptr_ok(enemy_cls)) return false;
    g_aactor_class = derive_aactor_class(enemy_cls);
    if (!g_aactor_class) {
        LOGE("ESP: rantai kelas tidak valid (SuperStruct +0x30 belum cocok)");
        return false;
    }
    // Validasi GUObjectArray: baca header chunked array, cek kewarasan.
    void *gu = (void *)(g_lib_base + g_prof->guobject_va);
    if (!addr_ok(gu, 24)) return false;
    int32_t num = *(int32_t *)gu;
    int32_t nch = *(int32_t *)((char *)gu + 8);
    void *chunks = *(void **)((char *)gu + 0x10);
    if (num < 0 || num > 2000000 || nch < 0 || nch > 64) return false;
    if (num > 0 && !ptr_ok(chunks)) return false;
    LOGI("ESP: layout terverifikasi (AActor=%p, objek=%d, chunk=%d)",
         g_aactor_class, num, nch);
    return true;
}

// ==================== BACA CMD / CONFIG ====================
// Toggle dibaca tiap 0,5 dtk (gaya HCR) — BUKAN tiap frame.
// Sumber: cmd.json (ditulis aplikasi via root; menu ImGui menulis langsung
// ke g_sp, worker menyalinnya ke sini tiap loop — dua jalur, satu state).
static void read_flags(void) {
    char buf[1024];
    // config: nilai awal + game + menu_visible
    if (read_json_file(CONF_TMP, buf, sizeof(buf)) ||
        read_json_file(CONF_PRIV, buf, sizeof(buf))) {
        g_sp.god = json_bool(buf, "god_mode", g_sp.god);
        g_sp.fly = json_bool(buf, "fly", g_sp.fly);
        g_sp.ghost = json_bool(buf, "ghost", g_sp.ghost);
        g_sp.debug_cam = json_bool(buf, "debug_camera", g_sp.debug_cam);
        g_sp.slomo = json_bool(buf, "slomo", g_sp.slomo);
        g_sp.esp = json_bool(buf, "esp", g_sp.esp);
        float f;
        if (json_float(buf, "slomo_scale", &f) && f >= 0.1f && f <= 1.0f)
            g_sp.slomo_scale = f;
        g_sp.menu_visible = json_bool(buf, "menu_visible", g_sp.menu_visible);
    }
    if (read_json_file(CMD_PATH, buf, sizeof(buf))) {
        g_sp.god = json_bool(buf, "god_mode", g_sp.god);
        g_sp.fly = json_bool(buf, "fly", g_sp.fly);
        g_sp.ghost = json_bool(buf, "ghost", g_sp.ghost);
        g_sp.debug_cam = json_bool(buf, "debug_camera", g_sp.debug_cam);
        g_sp.slomo = json_bool(buf, "slomo", g_sp.slomo);
        g_sp.esp = json_bool(buf, "esp", g_sp.esp);
        g_sp.menu_visible = json_bool(buf, "menu_visible", g_sp.menu_visible);
        float f;
        if (json_float(buf, "slomo_scale", &f) && f >= 0.1f && f <= 1.0f)
            g_sp.slomo_scale = f;
        if (json_float(buf, "cam_speed", &f) && f >= 1.0f && f <= 50.0f)
            g_sp.cam_speed = f;
        // Aimbot eksperimental: HANYA dari cmd.json (menu menampilkannya
        // nonaktif). Default OFF; jangan pernah ON tanpa persetujuan eksplisit.
        g_sp.aimbot_exp = json_bool(buf, "aimbot_eksperimental", g_sp.aimbot_exp);
        // Request sekali jalan dari aplikasi (fallback bila menu belum bisa disentuh).
    static int last_cmd_seq=-1; int cmd_seq=-1; json_int(buf,"cmd_seq",&cmd_seq);
    bool fresh_cmd=(cmd_seq==-1||cmd_seq!=last_cmd_seq); if(cmd_seq!=-1) last_cmd_seq=cmd_seq;
        int v;
    if (fresh_cmd) {
        if (json_int(buf, "add_shiny", &v) && v > 0) { g_sp.req_add_shiny = v; }
        if (json_int(buf, "add_spatula", &v) && v > 0) { g_sp.req_add_spatula = v; }
        if (json_int(buf, "add_sock", &v) && v > 0) { g_sp.req_add_sock = v; }
        if (json_int(buf, "add_health", &v) && v > 0) { g_sp.req_add_health = v; }
        if (json_int(buf, "add_doubloon", &v) && v > 0) { g_sp.req_add_doubloon = v; }
        if (json_int(buf, "doubloon_type", &v) && v >= 0 && v <= 10) { g_sp.req_doubloon_type = v; }
        if (json_int(buf, "kill_all", &v) && v == 1) { g_sp.req_kill_all = 1; }
        if (json_int(buf, "unlock_levels", &v) && v == 1) { g_sp.req_unlock_levels = 1; }
        if (json_int(buf, "unlock_abilities", &v) && v == 1) { g_sp.req_unlock_abilities = 1; }
        if (json_int(buf, "unlock_costumes", &v) && v == 1) { g_sp.req_unlock_costumes = 1; }
        char lv[LEVEL_NAME_MAX];
        if (json_str(buf, "level_name", lv, sizeof(lv)) && lv[0]) {
            strncpy(g_sp.req_level_name, lv, LEVEL_NAME_MAX - 1);
            g_sp.req_level_name[LEVEL_NAME_MAX - 1] = 0;
        }
        if (json_int(buf, "load_level", &v) && v == 1) { g_sp.req_load_level = 1; }
        if (json_int(buf, "travel_level", &v) && v == 1) { g_sp.req_travel_level = 1; }
        if (json_int(buf, "tp_level_start", &v) && v == 1) { g_sp.req_tp_level_start = 1; }
        float x, y, z;
        if (json_float(buf, "tp_x", &x) && json_float(buf, "tp_y", &y) &&
            json_float(buf, "tp_z", &z)) {
            g_sp.req_tx = x; g_sp.req_ty = y; g_sp.req_tz = z;
            if (json_int(buf, "teleport", &v) && v == 1) { g_sp.req_teleport = 1; }
        }
    } // fresh_cmd: aksi floating hanya sekali per cmd_seq
    }
}

// ---------- helper panggil ----------
// Buat FName dari string (FName ctor ANSI, EFindName::Add=1).
static bool make_fname(const char *name, FName *out) {
    if (!p_FNameCtor || !name || !name[0] || !out) return false;
    p_FNameCtor(out, name, 1);
    return out->index >= 0;
}

// Lokasi aktor via ProcessEvent + K2_GetActorLocation (UFunction dari
// Z_Construct). AActor::GetActorLocation native tidak diekspor (inlined).
static bool get_actor_location(void *actor, FVector *out) {
    if (!p_ProcessEvent || !g_ufunc_get_actor_location || !ptr_ok(actor) || !out)
        return false;
    FVector loc = {0, 0, 0};
    p_ProcessEvent(actor, g_ufunc_get_actor_location, &loc);
    // Sanitasi: koordinat gila = panggilan gagal.
    if (loc.x != loc.x || loc.y != loc.y || loc.z != loc.z) return false;
    if (loc.x < -1000000.0f || loc.x > 1000000.0f ||
        loc.y < -1000000.0f || loc.y > 1000000.0f ||
        loc.z < -1000000.0f || loc.z > 1000000.0f) return false;
    *out = loc;
    return true;
}

// SetActorEnableCollision untuk TCS (native tidak ada -> ProcessEvent).
static bool set_collision_tcs(void *actor, bool enable) {
    if (!p_ProcessEvent || !g_ufunc_set_actor_enable_collision || !ptr_ok(actor))
        return false;
    uint8_t parm = enable ? 1 : 0;
    p_ProcessEvent(actor, g_ufunc_set_actor_enable_collision, &parm);
    return true;
}

static void *char_movement(void *ch) {
    if (!ptr_ok(ch)) return NULL;
    void *m = *(void **)((char *)ch + g_prof->char_movement_off);
    return ptr_ok(m) ? m : NULL;
}

// ---------- state penerapan (supaya tidak panggil ulang tiap loop) ----------
static bool g_god_applied = false;
static int g_move_mode = -1;      // -1=belum, 1=Walking, 5=Flying
static bool g_coll_off = false;   // collision sedang dimatikan (ghost)
static bool g_cam_applied = false;
static bool g_slomo_applied = false;
static float g_slomo_applied_scale = 1.0f;
static bool g_fly_cheat_tried = false;

static void apply_god(bool on) {
    if (on == g_god_applied) return;
    if (g_prof->id == GAME_BFBB) {
        if (!g_pawn) return;
        if (p_SetInvincibility) {
            p_SetInvincibility(g_pawn, on);
            g_god_applied = on;
            LOGI("god BFBB %s (SetInvincibility)", on ? "ON" : "OFF");
        } else if (on || g_god_applied) {
            // Cadangan: tulis flag langsung [karakter+char_invincible_off].
            if (g_prof->char_invincible_off >= 0 &&
                patch1_verify((uintptr_t)g_pawn + g_prof->char_invincible_off, on ? 1 : 0)) {
                g_god_applied = on;
                LOGI("god BFBB %s (tulis flag +0x%x)", on ? "ON" : "OFF",
                     g_prof->char_invincible_off);
            }
        }
    } else {
        if (!g_dmg_recv) return; // pawn / komponen belum ada — tunggu
        if (g_prof->dmg_recv_block_off >= 0 &&
            patch1_verify((uintptr_t)g_dmg_recv + g_prof->dmg_recv_block_off, on ? 1 : 0)) {
            g_god_applied = on;
            LOGI("god TCS %s (bBlockAllDamage +0x%x)", on ? "ON" : "OFF",
                 g_prof->dmg_recv_block_off);
        }
    }
    g_st.god_applied = g_god_applied ? 1 : 0;
}

static void apply_move_mode(void) {
    int want = (g_sp.fly || g_sp.ghost) ? 5 : 1; // 5=Flying, 1=Walking
    if (want == g_move_mode) return;
    if (!g_pawn || !p_SetMovementMode) return;
    void *mov = char_movement(g_pawn);
    if (!mov) return;
    p_SetMovementMode(mov, want, 0);
    g_move_mode = want;
    g_st.fly_mode = (want == 5) ? 1 : 0;
    LOGI("movement mode -> %s", want == 5 ? "Flying" : "Walking");
}

static void apply_ghost(bool on) {
    if (on == g_coll_off) return;
    if (!g_pawn) return;
    bool ok = false;
    if (g_prof->id == GAME_BFBB) {
        if (p_SetActorEnableCollision) {
            p_SetActorEnableCollision(g_pawn, !on);
            ok = true;
        }
    } else {
        ok = set_collision_tcs(g_pawn, !on);
    }
    if (ok) {
        g_coll_off = on;
        LOGI("ghost %s (collision %s)", on ? "ON" : "OFF", on ? "mati" : "hidup");
    }
}

static void apply_debug_cam(bool on) {
    if (on == g_cam_applied) return;
    if (!g_cm) return;
    if (on && p_EnableDebugCam) {
        p_EnableDebugCam(g_cm);
        g_cam_applied = true;
        g_st.cam_active = 1;
        LOGI("kamera debug AKTIF (EnableDebugCamera)");
    } else if (!on && p_DisableDebugCam) {
        p_DisableDebugCam(g_cm);
        g_cam_applied = false;
        g_st.cam_active = 0;
        LOGI("kamera debug nonaktif (DisableDebugCamera)");
    }
}

static void apply_slomo(void) {
    float want = g_sp.slomo ? g_sp.slomo_scale : 1.0f;
    if (g_slomo_applied && want == g_slomo_applied_scale) return;
    if (!g_cm || !p_Slomo) return;
    p_Slomo(g_cm, want);
    g_slomo_applied = true;
    g_slomo_applied_scale = want;
    LOGI("slomo -> %.2f", want);
}

// TCS fly via cheat bawaan game (sekali per ON): ExecuteCheat(UPL_FlyCheat).
static void try_fly_cheat_tcs(void) {
    if (g_fly_cheat_tried) return;
    g_fly_cheat_tried = true;
    if (!p_ExecuteCheat || !p_ZConstructFlyCheatClass || !g_pc) return;
    void *cls = p_ZConstructFlyCheatClass();
    if (!ptr_ok(cls)) {
        LOGE("fly TCS: kelas UPL_FlyCheat tidak ketemu");
        return;
    }
    p_ExecuteCheat(g_pc, cls, g_pc);
    LOGI("fly TCS: ExecuteCheat(UPL_FlyCheat) dipanggil (jalur game)");
}

// ---------- aksi sekali jalan ----------
static void exec_load_level(void);
static void exec_travel_level(void);
static void exec_tp_level_start(void);

static void exec_requests(void) {
    if (!g_cm && !g_pawn) return;
    // BFBB
    if (g_sp.req_add_shiny > 0 && g_cm && p_AddShiny) {
        p_AddShiny(g_cm, g_sp.req_add_shiny);
        LOGI("tambah shiny +%d", g_sp.req_add_shiny);
        g_sp.req_add_shiny = 0;
    }
    if (g_sp.req_add_spatula > 0 && g_cm && p_AddSpatula) {
        p_AddSpatula(g_cm, g_sp.req_add_spatula);
        LOGI("tambah spatula +%d", g_sp.req_add_spatula);
        g_sp.req_add_spatula = 0;
    }
    if (g_sp.req_add_sock > 0 && g_cm && p_AddSock) {
        p_AddSock(g_cm, g_sp.req_add_sock);
        LOGI("tambah sock +%d", g_sp.req_add_sock);
        g_sp.req_add_sock = 0;
    }
    if (g_sp.req_add_health > 0 && g_cm && p_AddHealth) {
        p_AddHealth(g_cm, g_sp.req_add_health);
        LOGI("tambah nyawa +%d", g_sp.req_add_health);
        g_sp.req_add_health = 0;
    }
    if (g_sp.req_kill_all && g_cm && p_KillAllEnemies) {
        p_KillAllEnemies(g_cm);
        LOGI("bunuh semua musuh");
        g_sp.req_kill_all = 0;
    }
    if (g_sp.req_unlock_levels && g_cm && p_UnlockAllLevels) {
        p_UnlockAllLevels(g_cm);
        LOGI("buka semua level");
        g_sp.req_unlock_levels = 0;
    }
    if (g_sp.req_unlock_abilities && g_cm && p_UnlockAllAbilities) {
        p_UnlockAllAbilities(g_cm);
        LOGI("buka semua ability");
        g_sp.req_unlock_abilities = 0;
    }
    // TCS
    if (g_sp.req_unlock_costumes && g_cm && p_UnlockAllCostumes) {
        p_UnlockAllCostumes(g_cm);
        LOGI("buka semua kostum");
        g_sp.req_unlock_costumes = 0;
    }
    if (g_sp.req_add_doubloon > 0 && p_CollectedCurrency && p_GetPersistenceSystem) {
        void *sys = p_GetPersistenceSystem(g_cm ? g_cm : g_pc);
        if (ptr_ok(sys)) {
            p_CollectedCurrency(sys, g_sp.req_doubloon_type, g_sp.req_add_doubloon);
            LOGI("tambah mata uang type=%d +%d", g_sp.req_doubloon_type, g_sp.req_add_doubloon);
        } else {
            LOGE("tambah mata uang: PersistenceSystem null — coba lagi saat masuk level");
            return; // jangan 0-kan: coba lagi loop berikut
        }
        g_sp.req_add_doubloon = 0;
    }
    if (g_sp.req_teleport && g_pawn && p_TeleportTo) {
        FVector loc = { g_sp.req_tx, g_sp.req_ty, g_sp.req_tz };
        FRotator rot = { 0, 0, 0 };
        p_TeleportTo(g_pawn, &loc, &rot, false, false);
        LOGI("teleport ke (%.0f, %.0f, %.0f)", loc.x, loc.y, loc.z);
        g_sp.req_teleport = 0;
    }
    // Level Select (lihat bawah — butuh FName; gagal = request dipertahankan + log)
    if (g_sp.req_load_level) exec_load_level();
    if (g_sp.req_travel_level) exec_travel_level();
    if (g_sp.req_tp_level_start) exec_tp_level_start();
}

// ---------- Level Select ----------
// Nama level TIDAK ada di .so — pengguna mengisi dari daftar map .pak
// (pak-unpacker). Jangan mengarang nama: string kosong = tidak dijalankan.
static bool level_name_ready(void) {
    return g_sp.req_level_name[0] != 0;
}

static void exec_load_level(void) {
    if (!level_name_ready() || !g_cm || !p_OnlyLoadLevel) {
        if (!level_name_ready())
            LOGE("load level: nama map kosong — isi dari daftar .pak dulu");
        g_sp.req_load_level = 0; // kosongkan supaya tidak spam; pengguna isi nama dulu
        return;
    }
    FName fn;
    if (!make_fname(g_sp.req_level_name, &fn)) {
        LOGE("load level: FName gagal dibuat");
        g_sp.req_load_level = 0;
        return;
    }
    p_OnlyLoadLevel(g_cm, fn);
    LOGI("OnlyLoadLevel(%s)", g_sp.req_level_name);
    g_sp.req_load_level = 0;
}

static void exec_travel_level(void) {
    if (!level_name_ready() || !g_pc || !p_ClientTravel) {
        if (!level_name_ready())
            LOGE("travel level: nama map kosong — isi dari daftar .pak dulu");
        g_sp.req_travel_level = 0;
        return;
    }
    // FString menunjuk buffer heap (game menyalin URL secara sinkron).
    size_t len = strlen(g_sp.req_level_name);
    // TCHAR UE4 Android = UTF-16; FString char biasa terbaca sebagai sampah.
    char16_t *copy = (char16_t *)malloc((len + 1) * sizeof(char16_t));
    if (!copy) { g_sp.req_travel_level = 0; return; }
    for (size_t i = 0; i <= len; i++) copy[i] = (char16_t)(unsigned char)g_sp.req_level_name[i];
    FString url = { copy, (int32_t)(len + 1), (int32_t)(len + 1) };
    FGuid guid = { 0, 0, 0, 0 };
    p_ClientTravel(g_pc, &url, 0 /* TRAVEL_Absolute */, false, guid);
    free(copy);
    LOGI("ClientTravel(%s)", g_sp.req_level_name);
    g_sp.req_travel_level = 0;
}

static void exec_tp_level_start(void) {
    if (!level_name_ready() || !g_world || !p_TeleportPlayerToLevelStart) {
        if (!level_name_ready())
            LOGE("tp level start: nama map kosong — isi dari daftar .pak dulu");
        g_sp.req_tp_level_start = 0;
        return;
    }
    FName fn;
    if (!make_fname(g_sp.req_level_name, &fn)) {
        LOGE("tp level start: FName gagal dibuat");
        g_sp.req_tp_level_start = 0;
        return;
    }
    p_TeleportPlayerToLevelStart(g_world, &fn, false);
    LOGI("TeleportPlayerToLevelStart(%s)", g_sp.req_level_name);
    g_sp.req_tp_level_start = 0;
}

// ---------- gerakan kamera debug ----------
// SpectatorPawn milik DCC: DCC disimpan di [CheatManager+0x28] (tahap 2 §9.3),
// Pawn DCC di offset Pawn yang sama seperti PC (+0x270 BFBB / +0x258 TCS).
// Digerakkan worker tiap 100 ms selagi tombol tahan di menu (bukan tiap frame).
static void apply_cam_move(void) {
    if (!g_sp.cam_move_active || !g_st.cam_active || !g_cm) return;
    if (!p_SetActorLocation || !p_GetControlRotation) return;
    void *dcc = *(void **)((char *)g_cm + g_prof->cm_debug_cam_off);
    if (!ptr_ok(dcc)) return;
    void *spec = *(void **)((char *)dcc + g_prof->pc_pawn_off);
    if (!ptr_ok(spec)) return;
    FVector loc;
    if (!get_actor_location(spec, &loc)) return;
    FRotator rot = p_GetControlRotation(dcc);
    float pr = rot.pitch * 0.0174532925f, yr = rot.yaw * 0.0174532925f;
    float cp = cosf(pr), sp = sinf(pr), cy = cosf(yr), sy = sinf(yr);
    // UE: forward=(cp*cy, cp*sy, sp), right=(-sy, cy, 0), up=(0,0,1)
    static long long last_cam_ms = 0;
    long long now_cam_ms = mono_ms();
    float dt = last_cam_ms ? (float)(now_cam_ms - last_cam_ms) / 1000.0f : 0.033f;
    last_cam_ms = now_cam_ms;
    if (dt < 0.001f) dt = 0.001f;
    if (dt > 0.25f) dt = 0.25f;
    float step = g_sp.cam_speed * dt; // 100 ms per tick
    loc.x += (cp * cy * g_sp.cam_move_f - sy * g_sp.cam_move_r) * step;
    loc.y += (cp * sy * g_sp.cam_move_f + cy * g_sp.cam_move_r) * step;
    loc.z += (sp * g_sp.cam_move_f + g_sp.cam_move_u) * step;
    p_SetActorLocation(spec, &loc, false, NULL, 0 /* TeleportType::None */);
}

// ==================== ESP ====================
// Enumerasi via GUObjectArray (layout konvensi UE 4.25-4.27 — BELUM
// diverifikasi dari disassembly, jadi SELALU divalidasi runtime:
//  - header masuk akal (jumlah objek/chunk),
//  - vtable kandidat di dalam segmen r-xp libUE4.so,
//  - rantai kelas valid (SuperStruct +0x30) dan mencapai kelas AActor.
// Bila validasi gagal -> enum_ok=0, ESP tidak menggambar apa pun (bukan crash).
// Refresh 1 Hz di worker thread (bukan di thread render).
// UWorld->Levels / ULevel->Actors BELUM dipetakan (butuh Ghidra) —
// bila sudah dipetakan, itu jalur enumerasi yang lebih cepat/aman.
static void esp_refresh(void) {
    if (!g_sp.esp) { g_esp.count = 0; g_st.esp_state = 0; return; }
    if (!g_layout_ok || !g_aactor_class || !g_pc || !g_pawn) {
        g_st.esp_state = 2; // enumerasi belum terverifikasi
        g_esp.count = 0;
        return;
    }
    if (!p_ProjectW2S || !g_ufunc_get_actor_location) {
        g_st.esp_state = 2;
        g_esp.count = 0;
        return;
    }
    void *gu = (void *)(g_lib_base + g_prof->guobject_va);
    if (!addr_ok(gu, 24)) { g_st.esp_state = 2; g_esp.count = 0; return; }
    int32_t num = *(int32_t *)gu;
    int32_t nch = *(int32_t *)((char *)gu + 8);
    void **chunks = *(void ***)((char *)gu + 0x10);
    if (num <= 0 || num > 2000000 || nch <= 0 || nch > 64 || !ptr_ok(chunks)) {
        g_st.esp_state = 2; g_esp.count = 0; return;
    }
    FVector my_loc;
    if (!get_actor_location(g_pawn, &my_loc)) {
        g_esp.count = 0; return;
    }
    // Buffer lokal statis (tidak ada alokasi di loop): kumpulkan dulu,
    // lalu salin ke g_esp sekali (render membaca snapshot utuh).
    static std::vector<EspEntry> tmp; tmp.reserve(ESP_MAX);
    int found = 0;
    int scanned = 0;
    const int SCAN_MAX = 200000; // batas kerja per refresh (hemat CPU)
    for (int c = 0; c < nch && found < ESP_MAX && scanned < SCAN_MAX; c++) {
        void *chunk = chunks[c];
        if (!ptr_ok(chunk)) continue;
        // Tiap chunk: 65536 item x 16 byte.
        for (int i = 0; i < 65536 && found < ESP_MAX && scanned < SCAN_MAX; i++) {
            int idx = c * 65536 + i;
            if (idx >= num) break;
            scanned++;
            void *item = (char *)chunk + (size_t)i * 16;
            if (!addr_ok(item, 16)) continue;
            void *obj = *(void **)item;
            if (!ptr_ok(obj)) continue;
            // vtable harus di dalam segmen r-xp libUE4.so.
            void *vt = *(void **)obj;
            if (!vt || (uintptr_t)vt < g_lib_base ||
                (uintptr_t)vt >= g_lib_base + g_lib_size) continue;
            void *cls = obj_class(obj);
            if (!cls) continue;
            if (!class_is_or_derives(cls, g_aactor_class)) continue;
            // Musuh?
            bool enemy = false;
            if (g_prof->id == GAME_BFBB) {
                if (p_StaticClassEnemy) {
                    void *ec = p_StaticClassEnemy();
                    if (ptr_ok(ec) && class_is_or_derives(cls, ec)) enemy = true;
                }
            } else {
                if (p_GetComponentByClass && p_StaticClassEnemyDmgRecv) {
                    void *ec = p_StaticClassEnemyDmgRecv();
                    if (ptr_ok(ec) &&
                        ptr_ok(p_GetComponentByClass(obj, ec))) enemy = true;
                }
            }
            if (!enemy || obj == g_pawn) continue;
            FVector loc;
            if (!get_actor_location(obj, &loc)) continue;
            FVector2D scr = { -1, -1 };
            if (!p_ProjectW2S(g_pc, loc, &scr, true)) continue;
            if (scr.x < -100.0f || scr.y < -100.0f ||
                scr.x > 10000.0f || scr.y > 10000.0f) continue;
            float dx = loc.x - my_loc.x, dy = loc.y - my_loc.y, dz = loc.z - my_loc.z;
            float dist = sqrtf(dx * dx + dy * dy + dz * dz) / 100.0f; // cm -> m
            bool vis = true;
            if (p_LineOfSightTo)
                vis = p_LineOfSightTo(g_pc, obj, my_loc, false);
            float hp_raw = -1.0f;
            if (g_prof->id == GAME_TCS && p_GetComponentByClass &&
                p_StaticClassEnemyDmgRecv) {
                void *ec = p_StaticClassEnemyDmgRecv();
                if (ptr_ok(ec)) {
                    void *comp = p_GetComponentByClass(obj, ec);
                    if (ptr_ok(comp) && g_prof->dmg_recv_health_off >= 0 &&
                        addr_ok((char *)comp + g_prof->dmg_recv_health_off, 4))
                        hp_raw = *(float *)((char *)comp + g_prof->dmg_recv_health_off);
                }
            }
            tmp.push_back(EspEntry{}); EspEntry *e = &tmp.back(); found++;
            e->sx = scr.x; e->sy = scr.y;
            e->world = {loc.x, loc.y, loc.z};
        { FVector head = loc; head.z += 90.0f; FVector foot = loc; foot.z -= 90.0f; FVector2D hs{}, fs{}; e->head_y = p_ProjectW2S(g_pc, head, &hs, true) ? hs.y : scr.y - 40.0f; e->foot_y = p_ProjectW2S(g_pc, foot, &fs, true) ? fs.y : scr.y + 40.0f; }
            e->dist = dist;
            e->hp = -1.0f; // fraksi butuh HP max — belum dipetakan
            e->hp_raw = hp_raw;
            e->visible = vis;
            strncpy(e->name, "Musuh", sizeof(e->name) - 1);
            e->name[sizeof(e->name) - 1] = 0;
        }
    }
    // Salin snapshot (render thread membaca g_esp).
    esp_publish(std::move(tmp), mono_ms());
    g_st.esp_count = found;
    g_st.esp_state = (found > 0) ? 1 : 3; // 1=aktif, 3=tidak ada musuh
}

// ---------- aimbot (EKSPERIMENTAL — default OFF, hanya via cmd.json) ----------
// Musuh terdekat dari data ESP -> hitung yaw/pitch -> SetControlRotation.
// TIDAK ada fungsi aimbot bawaan (0 simbol AimAssist/AutoAim); ini rakitan.
// Nilai di game melee/platformer terbatas; TCS (ranged/proyektil) lebih berguna.
// Jangan klaim berfungsi sebelum tes perangkat.
static void aimbot_tick(void) {
    if (!g_sp.aimbot_exp) return;
    if (!g_st.esp_state || g_esp.count <= 0) return;
    if (!p_SetControlRotation || !g_pc || !g_pawn) return;
    FVector my_loc;
    if (!get_actor_location(g_pawn, &my_loc)) return;
    // Cari entri ESP terdekat yang terlihat. (Data ESP hanya punya posisi
    // layar — jarak sudah dihitung worker saat refresh; pakai itu.)
    int best = -1;
    float best_d = 1e9f;
    std::vector<EspEntry> esp_entries = esp_snapshot();
    for (int i = 0; i < (int)esp_entries.size(); i++) {
        if (!esp_entries[i].visible) continue;
        if (esp_entries[i].dist >= 0 && esp_entries[i].dist < best_d) {
            best_d = esp_entries[i].dist;
            best = i;
        }
    }
    if (best < 0) return;
    // Posisi dunia musuh tersimpan di entri ESP (diisi worker saat refresh).
    float dx = esp_entries[best].world.x - my_loc.x;
    float dy = esp_entries[best].world.y - my_loc.y;
    float dz = esp_entries[best].world.z - my_loc.z;
    float horiz = sqrtf(dx * dx + dy * dy);
    if (horiz < 1.0f) return;
    // UE: yaw 0 = +X, pitch positif = melihat ke atas (derajat).
    // Keterbatasan: titik bidik = lokasi aktor (tengah badan) — bukan kepala;
    // tinggi mata pemain tidak dikoreksi (aproksimasi).
    FRotator want;
    want.yaw = atan2f(dy, dx) * 57.2957795f;
    want.pitch = atan2f(dz, horiz) * 57.2957795f;
    want.roll = 0.0f;
    p_SetControlRotation(g_pc, &want);
}

// ==================== STATUS ====================
static void write_status(const char *note) {
    char buf[2048];
    char failed[512] = {0};
    int nf = 0;
    for (int i = 0; i < g_patstat_n && nf < 8; i++) {
        if (!g_patstat[i].ok) {
            if (failed[0]) strncat(failed, ",", sizeof(failed) - strlen(failed) - 1);
            strncat(failed, g_patstat[i].id, sizeof(failed) - strlen(failed) - 1);
            nf++;
        }
    }
    struct timespec ts_now;
    clock_gettime(CLOCK_REALTIME, &ts_now);
    long long ts_ms = (long long)ts_now.tv_sec * 1000 + ts_now.tv_nsec / 1000000;
    int n = snprintf(buf, sizeof(buf),
        "{\"injected\":%s,\"game\":\"%s\",\"lib_base\":\"0x%lx\","
        "\"pattern_gagal\":\"%s\","
        "\"god\":\"%s\",\"fly\":\"%s\",\"ghost\":\"%s\","
        "\"debug_camera\":\"%s\",\"slomo\":\"%s\",\"esp\":\"%s\","
        "\"esp_musuh\":%d,\"enum_ok\":%d,"
        "\"note\":\"%s\",\"ts\":%lld,\"pid\":%d}\n",
        g_lib_found ? "true" : "false",
        g_game_name, (unsigned long)g_lib_base,
        failed,
        g_god_applied ? "aktif" : "nonaktif",
        g_st.fly_mode ? "aktif" : "nonaktif",
        g_coll_off ? "aktif" : "nonaktif",
        g_st.cam_active ? "aktif" : "nonaktif",
        g_slomo_applied && g_slomo_applied_scale < 1.0f ? "aktif" : "nonaktif",
        g_st.esp_state == 1 ? "aktif" : (g_st.esp_state == 2 ? "belum terverifikasi" : "nonaktif"),
        g_st.esp_count, g_layout_ok ? 1 : 0,
        note ? note : "",
        ts_ms, (int)getpid());
    if (n <= 0) return;
    // Tulis LANGSUNG (bukan via .tmp+rename — pelajaran HCR v1.6.2:
    // UID game tidak bisa membuat file baru di /data/local/tmp).
    int fd = open(STATUS_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
        ssize_t w = write(fd, buf, (size_t)n);
        (void)w;
        close(fd);
    }
}

// ==================== INIT + LOOP ====================
static bool another_payload_loaded(const char *self_path) {
    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) return false;
    char line[1024];
    bool found = false;
    while (fgets(line, sizeof(line), f)) {
        if (!strstr(line, "libpayload.so")) continue;
        if (strstr(line, "(deleted)")) { found = true; break; }
        char path[512] = {0};
        if (sscanf(line, "%*s %*s %*s %*s %*s %511s", path) == 1 &&
            strcmp(path, self_path) != 0) {
            found = true;
            break;
        }
    }
    fclose(f);
    return found;
}

// ---- Game thread dispatch ----
// Fungsi UE hanya aman dari game thread. Pola bahan Kas/video referensi:
// hook fungsi yang dipanggil game tiap frame (UObject::ProcessEvent,
// ter-pattern-scan auto-update), jalankan fitur di sana. Worker hanya
// baca cmd.json + tulis status; fallback worker bila hook gagal.
static ProcessEvent_t orig_ProcessEvent = NULL;
static volatile int g_gt_hook_ok = 0;
static long long g_gt_last_ms = 0;
static thread_local bool g_in_gt_tick = false;
static void game_thread_tick(void) {
    resolve_instances();
    static void *prev_world = NULL, *prev_pc = NULL, *prev_pawn = NULL, *prev_cm = NULL;
    if (g_world != prev_world || g_pc != prev_pc || g_pawn != prev_pawn || g_cm != prev_cm) {
        prev_world = g_world; prev_pc = g_pc; prev_pawn = g_pawn; prev_cm = g_cm;
        g_god_applied = false; g_move_mode = -1;
        g_cam_applied = false; g_slomo_applied = false;
        g_fly_cheat_tried = false;
        esp_clear(); g_st.esp_count = 0;
    }
    static bool last_god = false, last_fly = false, last_ghost = false;
    static bool last_cam = false, last_slomo = false;
    if (g_sp.god != last_god) { LOGI("god mode %s", g_sp.god ? "ON" : "OFF"); last_god = g_sp.god; }
    if (g_sp.fly != last_fly) { LOGI("fly %s", g_sp.fly ? "ON" : "OFF"); last_fly = g_sp.fly; g_fly_cheat_tried = false; }
    if (g_sp.ghost != last_ghost) { LOGI("ghost %s", g_sp.ghost ? "ON" : "OFF"); last_ghost = g_sp.ghost; }
    if (g_sp.debug_cam != last_cam) { LOGI("kamera debug %s", g_sp.debug_cam ? "ON" : "OFF"); last_cam = g_sp.debug_cam; }
    if (g_sp.slomo != last_slomo) { LOGI("slomo %s", g_sp.slomo ? "ON" : "OFF"); last_slomo = g_sp.slomo; }
    apply_god(g_sp.god);
    if (g_sp.fly && g_prof->id == GAME_TCS) try_fly_cheat_tcs();
    apply_move_mode();
    apply_ghost(g_sp.ghost);
    apply_debug_cam(g_sp.debug_cam);
    apply_slomo();
    apply_cam_move();
    exec_requests();
    aimbot_tick();
    long long now = mono_ms();
    static long long last_esp_ms = 0, last_esp_validate = 0;
    if (!g_layout_ok && now - last_esp_validate >= 5000) {
        last_esp_validate = now;
        validate_esp_layout();
    }
    if (g_sp.esp) {
        if (now - last_esp_ms >= 100) { last_esp_ms = now; esp_refresh(); }
    } else if (g_st.esp_count) {
        esp_clear(); g_st.esp_count = 0;
    }
}
static void hook_ProcessEvent(void *obj, void *func, void *parms) {
    if (!g_in_gt_tick) {
        long long now = mono_ms();
        if (now - g_gt_last_ms >= 33) {
            g_gt_last_ms = now;
            g_in_gt_tick = true;
            game_thread_tick();
            g_in_gt_tick = false;
        }
    }
    if (orig_ProcessEvent) orig_ProcessEvent(obj, func, parms);
}
static void install_game_thread_hook(void) {
    if (g_gt_hook_ok || !p_ProcessEvent) return;
    int rc = DobbyHook((void *)p_ProcessEvent, (void *)hook_ProcessEvent,
                       (void **)&orig_ProcessEvent);
    g_gt_hook_ok = (rc == 0 && orig_ProcessEvent != NULL);
    LOGI("game-thread hook ProcessEvent rc=%d ok=%d", rc, g_gt_hook_ok);
}
static void *init_thread(void *arg) {
    (void)arg;
    boot_stage("find_base");
    LOGI("payload load, tunggu libUE4.so...");
    uintptr_t base = 0;
    size_t sz = 0;
    // 600 x 0,5 dtk = 300 dtk. DULU 40 x 0,5 = 20 dtk: bila libUE4
    // baru dimuat setelah itu (loading BFBB lambat), thread init mati
    // permanen dan payload tidak bisa di-inject ulang di proses yang sama.
    for (int i = 0; i < 600; i++) {
        if (find_lib("libUE4.so", &base, &sz)) break;
        if (i > 0 && i % 20 == 0) { LOGI("masih menunggu libUE4.so (%d dtk)...", i / 2); write_status("menunggu libUE4.so"); }
        usleep(500000);
    }
    if (!base) {
        LOGE("libUE4.so tidak ketemu di memori");
        write_status("libUE4.so tidak ketemu di memori");
        return NULL;
    }
    g_lib_base = base;
    g_lib_size = sz;
    g_lib_found = true;
    boot_stage_base(base);
    LOGI("libUE4.so r-xp base=%p size=0x%zx", (void *)base, sz);

    // Deteksi profil (package proses / config aplikasi).
    boot_stage("detect_profile");
    g_prof = detect_profile();
    if (!g_prof) {
        LOGE("profil game tidak dikenali (package bukan bfbb/tcs)");
        write_status("game tidak dikenali — package bukan bfbb/tcs");
        return NULL;
    }
    strncpy(g_game_name, g_prof->name, sizeof(g_game_name) - 1);
    LOGI("game: %s (%s)", g_prof->label, g_prof->package);

    // Scan pola + verifikasi VA + UFunction.
    boot_stage("scan");
    resolve_patterns();
    resolve_ufuncs();
    read_flags();
    LOGI("flag awal: god=%d fly=%d ghost=%d cam=%d slomo=%d esp=%d",
         (int)g_sp.god, (int)g_sp.fly, (int)g_sp.ghost,
         (int)g_sp.debug_cam, (int)g_sp.slomo, (int)g_sp.esp);

    // Validasi layout ESP (boleh gagal — ESP nonaktif, bukan crash).
    boot_stage("validate_esp");
    g_layout_ok = validate_esp_layout();
    if (!g_layout_ok)
        LOGE("ESP: layout belum terverifikasi — ESP nonaktif sampai Ghidra memetakan offset");

    // Hook render + input (ImGui). Gagal hook = menu tidak tampil, tapi
    // toggle via cmd.json/aplikasi tetap jalan.
    boot_stage("hook_imgui");
    imgui_menu_init(g_lib_base, (int)g_prof->id);

    // Loop worker: baca cmd 0,5 dtk; status 2 dtk. Fitur di game thread.
    install_game_thread_hook();
    int tick = 0;
    write_status("siap");
    boot_stage("done");
    LOGI("init selesai");
    for (;;) {
        if (tick % 5 == 0) read_flags();
        if (!g_gt_hook_ok) game_thread_tick();
        if (tick % 20 == 0) write_status("loop");
        tick++;
        usleep(100 * 1000);
    }
    return NULL;
}

__attribute__((constructor))
static void spbob_payload_init(void) {
    Dl_info info;
    if (dladdr((void *)spbob_payload_init, &info) && info.dli_fname) {
        if (another_payload_loaded(info.dli_fname)) {
            LOGE("payload kedua dari %s dilewati - instance pertama tetap aktif",
                 info.dli_fname);
            return;
        }
    }
    boot_stage("loaded");
    LOGI("constructor dipanggil");
    install_crash_handler();
    pthread_t t;
    if (pthread_create(&t, NULL, init_thread, NULL) == 0) {
        pthread_detach(t);
    } else {
        LOGE("pthread_create gagal");
    }
}
