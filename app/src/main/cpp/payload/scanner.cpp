// scanner.cpp — pemindai memori runtime di dalam proses game.
//
// Dipakai untuk mencari alamat nilai (posisi, gravity, dsb) yang tidak bisa
// ditemukan via analisis statis. Berjalan di dalam proses game (payload),
// jadi baca memori sendiri — tidak perlu ptrace.
//
// Protokol via cmd.json:  "memscan": "<seq>:<perintah>"
//   seq        = nomor urut (agar perintah yang sama bisa diulang)
//   perintah   = search:<tipe>:<nilai> | refine:<op>[:<nilai>] | clear
//     tipe     = f32 | i32 | f64
//     op       = changed | unchanged | incr | decr | exact
// Contoh: "7:search:f32:123.45", "8:refine:decr", "9:refine:exact:f32:99.0"
//
// Hasil via status.json: "scan_count": N, "scan_sample": ["0x...", ...] (8 pertama)

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <vector>
#include <string>
#include <signal.h>
#include <setjmp.h>
#include <pthread.h>
#include <unistd.h>

#include "scanner.h"

#define LOG_TAG "SpBob-Scan"
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace {

struct Hit {
    uintptr_t addr;
    uint64_t  raw;   // bit mentah nilai saat ditemukan/disaring terakhir
};

std::vector<Hit> g_hits;
int      g_vtype = 0;          // 1=f32 2=i32 3=f64
long     g_last_seq = -1;
bool     g_active = false;     // ada hasil aktif (bisa di-refine)

// ---- guard SIGSEGV/SIGBUS saat baca memori (F9b) ----
// g_jmp/g_in_scan dibuat THREAD-LOCAL: handler proses-wide hanya boleh
// longjmp bila fault terjadi di thread scan itu sendiri. Fault dari thread
// game lain di-chain ke handler lama (bukan ditelan diam-diam).
static __thread sigjmp_buf g_jmp;
static __thread volatile bool g_in_scan = false;
// Handler lama (disimpan saat scan memasang handler) — untuk chain.
static struct sigaction g_old_segv, g_old_bus;
static bool g_have_old = false;

static void segv_handler(int sig) {
    if (g_in_scan) siglongjmp(g_jmp, 1);
    // Bukan fault thread scan: kembalikan handler lama, lalu raise ulang
    // supaya crash handler game (atau default) yang menangani.
    if (g_have_old) {
        struct sigaction *old = (sig == SIGSEGV) ? &g_old_segv : &g_old_bus;
        sigaction(sig, old, nullptr);
    } else {
        signal(sig, SIG_DFL);
    }
    raise(sig);
}

static uint64_t read_raw(uintptr_t addr, int vtype, bool &ok) {
    ok = false;
    uint64_t v = 0;
    g_in_scan = true;
    if (sigsetjmp(g_jmp, 1) == 0) {
        if (vtype == 3) {
            memcpy(&v, (const void *)addr, 8);
        } else {
            uint32_t w = 0;
            memcpy(&w, (const void *)addr, 4);
            v = w;
        }
        ok = true;
    }
    g_in_scan = false;
    return v;
}

static uint64_t parse_value(const char *s, int vtype) {
    if (vtype == 1) { float f = strtof(s, nullptr); uint32_t w; memcpy(&w, &f, 4); return w; }
    if (vtype == 2) { return (uint64_t)(uint32_t)strtol(s, nullptr, 0); }
    double d = strtod(s, nullptr); uint64_t q; memcpy(&q, &d, 8); return q;
}

static int vtype_of(const char *s) {
    if (!strcmp(s, "f32")) return 1;
    if (!strcmp(s, "i32")) return 2;
    if (!strcmp(s, "f64")) return 3;
    return 0;
}

static size_t vsize(int vtype) { return vtype == 3 ? 8 : 4; }

static bool match_exact(uint64_t a, uint64_t b, int vtype) {
    if (vtype == 1) {
        // float: bandingkan dengan toleransi kecil (repr game bisa goyang)
        float fa, fb; uint32_t wa = (uint32_t)a, wb = (uint32_t)b;
        memcpy(&fa, &wa, 4); memcpy(&fb, &wb, 4);
        float d = fa - fb; if (d < 0) d = -d;
        float m = fb < 0 ? -fb : fb; if (m < 1.0f) m = 1.0f;
        return d <= m * 1e-4f;
    }
    return a == b;
}

struct Region { uintptr_t start, end; };

static std::vector<Region> readable_regions() {
    std::vector<Region> out;
    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) return out;
    char line[512];
    // batasi total agar scan tidak terlalu lama: maks ~384MB
    size_t total = 0;
    const size_t BUDGET = 384u * 1024u * 1024u;
    while (fgets(line, sizeof(line), f)) {
        uintptr_t s = 0, e = 0; char perms[5] = {0};
        if (sscanf(line, "%lx-%lx %4s", &s, &e, perms) != 3) continue;
        if (perms[0] != 'r') continue;          // harus readable
        if (perms[3] != 'p') continue;          // private saja (heap/anon)
        size_t sz = e - s;
        if (sz == 0 || sz > 64u * 1024u * 1024u) continue; // skip region raksasa
        if (total + sz > BUDGET) break;
        total += sz;
        out.push_back({s, e});
    }
    fclose(f);
    return out;
}

static void do_search(int vtype, const char *valstr) {
    g_hits.clear();
    g_vtype = vtype;
    uint64_t want = parse_value(valstr, vtype);
    size_t vsz = vsize(vtype);

    // pasang guard segfault sementara
    struct sigaction sa, old_segv, old_bus;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = segv_handler;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, &old_segv);
    sigaction(SIGBUS, &sa, &old_bus);
    g_old_segv = old_segv;
    g_old_bus = old_bus;
    g_have_old = true; // untuk chain bila fault dari thread lain (F9b)

    auto regs = readable_regions();
    LOGI("scan %s=%s di %zu region", valstr,
         vtype == 1 ? "f32" : vtype == 2 ? "i32" : "f64", regs.size());
    const size_t MAXHITS = 200000;
    for (auto &rg : regs) {
        for (uintptr_t a = rg.start; a + vsz <= rg.end && g_hits.size() < MAXHITS; a += vsz) {
            bool ok = false;
            uint64_t v = read_raw(a, vtype, ok);
            if (!ok) continue;
            if (match_exact(v, want, vtype)) g_hits.push_back({a, v});
        }
        if (g_hits.size() >= MAXHITS) break;
    }

    sigaction(SIGSEGV, &old_segv, nullptr);
    sigaction(SIGBUS, &old_bus, nullptr);
    g_have_old = false;

    g_active = true;
    LOGI("search selesai: %zu hasil", g_hits.size());
}

static void do_refine(const char *op, const char *valstr) {
    if (!g_active || g_hits.empty()) { LOGI("refine: tidak ada hasil aktif"); return; }
    int vtype = g_vtype;
    uint64_t want = 0;
    bool has_val = valstr && valstr[0];
    if (has_val) want = parse_value(valstr, vtype);

    struct sigaction sa, old_segv, old_bus;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = segv_handler;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, &old_segv);
    sigaction(SIGBUS, &sa, &old_bus);
    g_old_segv = old_segv;
    g_old_bus = old_bus;
    g_have_old = true; // untuk chain bila fault dari thread lain (F9b)

    std::vector<Hit> kept;
    kept.reserve(g_hits.size());
    for (auto &h : g_hits) {
        bool ok = false;
        uint64_t cur = read_raw(h.addr, vtype, ok);
        if (!ok) continue; // alamat mati -> buang
        bool keep = false;
        if (!strcmp(op, "changed"))        keep = !match_exact(cur, h.raw, vtype);
        else if (!strcmp(op, "unchanged")) keep = match_exact(cur, h.raw, vtype);
        else if (!strcmp(op, "incr") || !strcmp(op, "increased")) {
            if (vtype == 2) keep = (int32_t)(uint32_t)cur > (int32_t)(uint32_t)h.raw;
            else if (vtype == 1) { float a,b; uint32_t x=(uint32_t)cur,y=(uint32_t)h.raw;
                memcpy(&a,&x,4); memcpy(&b,&y,4); keep = a > b; }
            else { double a,b; memcpy(&a,&cur,8); memcpy(&b,&h.raw,8); keep = a > b; }
        }
        else if (!strcmp(op, "decr") || !strcmp(op, "decreased")) {
            if (vtype == 2) keep = (int32_t)(uint32_t)cur < (int32_t)(uint32_t)h.raw;
            else if (vtype == 1) { float a,b; uint32_t x=(uint32_t)cur,y=(uint32_t)h.raw;
                memcpy(&a,&x,4); memcpy(&b,&y,4); keep = a < b; }
            else { double a,b; memcpy(&a,&cur,8); memcpy(&b,&h.raw,8); keep = a < b; }
        }
        else if (!strcmp(op, "exact") && has_val) keep = match_exact(cur, want, vtype);
        if (keep) kept.push_back({h.addr, cur});
    }

    sigaction(SIGSEGV, &old_segv, nullptr);
    sigaction(SIGBUS, &old_bus, nullptr);
    g_have_old = false;

    g_hits.swap(kept);
    LOGI("refine %s selesai: %zu hasil", op, g_hits.size());
}

} // namespace

// F10: alamat tulis harus berada di region writable milik proses ini
// (baca ulang /proc/self/maps) — alamat garage basi tidak boleh SIGSEGV.
static bool addr_writable(uintptr_t addr, size_t len) {
    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) return false;
    char line[512];
    bool ok = false;
    while (fgets(line, sizeof(line), f)) {
        uintptr_t s = 0, e = 0;
        char perms[5] = {0};
        if (sscanf(line, "%lx-%lx %4s", &s, &e, perms) != 3) continue;
        if (addr >= s && addr + len <= e && perms[1] == 'w') { ok = true; break; }
    }
    fclose(f);
    return ok;
}

// ---- worker thread memscan (F9a) ----
// Scan penuh (s/d 384 MB) bisa belasan detik — JANGAN jalan di loop
// toggle payload (read_flags). Perintah diantre (terbaru menang);
// payload membaca file scan tiap 0,5 dtk dan mengirim ulang perintah yang
// sama, jadi perintah tidak hilang walau worker sedang sibuk.
static pthread_mutex_t g_scan_mu = PTHREAD_MUTEX_INITIALIZER;
static char g_pending_cmd[160] = {0};
static bool g_scan_running = false;

static void *scan_worker(void *arg) {
    (void)arg;
    for (;;) {
        char cmd[160];
        pthread_mutex_lock(&g_scan_mu);
        if (!g_pending_cmd[0]) {
            g_scan_running = false;
            pthread_mutex_unlock(&g_scan_mu);
            return NULL;
        }
        strncpy(cmd, g_pending_cmd, sizeof(cmd) - 1);
        cmd[sizeof(cmd) - 1] = 0;
        g_pending_cmd[0] = 0;
        pthread_mutex_unlock(&g_scan_mu);
        scanner_handle_cmd(cmd);
    }
}

// Versi async dari scanner_handle_cmd — dipanggil dari read_flags().
// Tidak pernah blokir: hanya antre, worker yang mengeksekusi.
void scanner_handle_cmd_async(const char *memscan_val) {
    if (!memscan_val || !memscan_val[0]) return;
    pthread_mutex_lock(&g_scan_mu);
    strncpy(g_pending_cmd, memscan_val, sizeof(g_pending_cmd) - 1);
    g_pending_cmd[sizeof(g_pending_cmd) - 1] = 0;
    bool start = !g_scan_running;
    if (start) g_scan_running = true;
    pthread_mutex_unlock(&g_scan_mu);
    if (start) {
        pthread_t t;
        if (pthread_create(&t, NULL, scan_worker, NULL) != 0) {
            pthread_mutex_lock(&g_scan_mu);
            g_scan_running = false;
            pthread_mutex_unlock(&g_scan_mu);
        } else {
            pthread_detach(t);
        }
    }
}

// Dipanggil dari loop payload tiap ada "memscan" baru di cmd.json.
void scanner_handle_cmd(const char *memscan_val) {
    if (!memscan_val || !memscan_val[0]) return;
    // format: "<seq>:<perintah>"
    char *end = nullptr;
    long seq = strtol(memscan_val, &end, 10);
    if (!end || end[0] != ':') return;
    if (seq == g_last_seq) return; // sudah diproses
    g_last_seq = seq;
    const char *cmd = end + 1;
    LOGI("memscan seq=%ld cmd=%s", seq, cmd);

    if (!strncmp(cmd, "clear", 5)) {
        g_hits.clear(); g_active = false;
        LOGI("memscan: hasil dibersihkan");
        return;
    }
    if (!strncmp(cmd, "search:", 7)) {
        // search:<tipe>:<nilai>
        const char *p1 = cmd + 7;
        const char *colon = strchr(p1, ':');
        if (!colon) return;
        char tbuf[8]; size_t tl = colon - p1; if (tl >= sizeof(tbuf)) tl = sizeof(tbuf) - 1;
        memcpy(tbuf, p1, tl); tbuf[tl] = 0;
        int vt = vtype_of(tbuf);
        if (!vt) return;
        do_search(vt, colon + 1);
        return;
    }
    if (!strncmp(cmd, "refine:", 7)) {
        // refine:<op>  atau  refine:exact:<tipe>:<nilai>
        const char *p1 = cmd + 7;
        if (!strncmp(p1, "exact:", 6)) {
            const char *p2 = p1 + 6;
            const char *colon = strchr(p2, ':');
            if (!colon) return;
            // tipe diabaikan (pakai g_vtype dari search); nilai = setelah ':'
            do_refine("exact", colon + 1);
        } else {
            do_refine(p1, nullptr);
        }
        return;
    }
    if (!strncmp(cmd, "write:", 6)) {
        // write:<addr_hex>:<tipe>:<nilai> — tulis langsung ke alamat memori.
        // Dipakai garage editor (seek bar) setelah alamat ketemu via search.
        const char *p = cmd + 6;
        const char *c1 = strchr(p, ':');
        if (!c1) return;
        const char *c2 = strchr(c1 + 1, ':');
        if (!c2) return;
        char abuf[32]; size_t al = c1 - p;
        if (al >= sizeof(abuf)) al = sizeof(abuf) - 1;
        memcpy(abuf, p, al); abuf[al] = 0;
        char tbuf[8]; size_t tl = c2 - (c1 + 1);
        if (tl >= sizeof(tbuf)) tl = sizeof(tbuf) - 1;
        memcpy(tbuf, c1 + 1, tl); tbuf[tl] = 0;
        uintptr_t addr = (uintptr_t)strtoull(abuf, nullptr, 0);
        int vt = vtype_of(tbuf);
        const char *valstr = c2 + 1;
        if (!addr || !vt) { LOGE("memscan write: argumen invalid"); return; }
        size_t wlen = (vt == 3) ? 8 : 4;
        if (!addr_writable(addr, wlen)) {
            LOGE("memscan write: 0x%lx bukan region writable - ditolak",
                 (unsigned long)addr);
            return;
        }
        if (vt == 1) {
            float v = strtof(valstr, nullptr);
            memcpy((void *)addr, &v, 4);
        } else if (vt == 2) {
            int32_t v = (int32_t)strtol(valstr, nullptr, 0);
            memcpy((void *)addr, &v, 4);
        } else if (vt == 3) {
            double v = strtod(valstr, nullptr);
            memcpy((void *)addr, &v, 8);
        }
        LOGI("memscan write: 0x%lx <- %s (%s)", (unsigned long)addr, valstr, tbuf);
        return;
    }
    LOGE("memscan: perintah tidak dikenal: %s", cmd);
}

size_t scanner_count() { return g_hits.size(); }

// Tulis "0x..." alamat 8 hasil pertama ke buf (dipisah koma). Return jumlah ditulis.
size_t scanner_sample(char *buf, size_t bufsz) {
    size_t n = g_hits.size() > 8 ? 8 : g_hits.size();
    size_t off = 0;
    for (size_t i = 0; i < n; i++) {
        int w = snprintf(buf + off, bufsz - off, "%s0x%lx",
                         i ? "," : "", (unsigned long)g_hits[i].addr);
        if (w < 0 || (size_t)w >= bufsz - off) break;
        off += (size_t)w;
    }
    return n;
}

bool scanner_active() { return g_active; }
