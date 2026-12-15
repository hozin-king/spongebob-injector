// Menu ImGui in-game (lihat imgui_menu.h).
//
// Pola diambil dari mod menu RitMz (GTA SA Classic, AML plugin):
// render ImGui di dalam konteks GL game lewat hook swap-buffers + input
// sentuh — HANYA polanya, bukan kodenya (kode ini ditulis baru).
// Backend render: Dear ImGui + imgui_impl_opengl3 resmi ("#version 100"
// supaya jalan di konteks GLES2 BFBB maupun GLES3 TCS).
// Input: hook AInputQueue_preDispatchEvent — event sentuh yang mengenai menu
// dikonsumsi (return 1, game tidak menerima), sisanya diteruskan ke game.
//
// PERFORMA (wajib):
// - Menu utama hanya digambar saat terbuka; ESP hanya saat aktif; tombol
//   melayang hanya saat menu tertutup. Tidak ada alokasi heap per frame dari
//   kode ini (buffer statis; ImGui memakai pool internalnya sendiri).
// - Tidak ada pekerjaan berat di thread render: tanpa scan pola, tanpa baca
//   file, tanpa log per frame.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdint.h>
#include <stdbool.h>
#include <unistd.h>
#include <dlfcn.h>
#include <pthread.h>
#include <atomic>
#include <android/log.h>
#include <android/input.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include "dobby.h"
#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "shared_state.h"
#include "maps_bfbb.h" // kBfbbLevels (57 nama, dari enum EPINE_Level game)
#include "maps_tcs.h"  // kTcsLevels (KOSONG — nama TCS hidup di .pak), taksonomi travel

#define TAG "SpBobImgui"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

static int g_game_id = 0; // 1=BFBB, 2=TCS
static bool g_imgui_ready = false;
static bool g_input_ok = false;
static bool g_hooks_installed = false;
static EGLContext g_ctx = EGL_NO_CONTEXT;
static int g_disp_w = 0, g_disp_h = 0;
static float g_font_scale = 1.5f;

// Rect menu + tombol melayang (diperbarui tiap frame; dipakai hook input).
static float g_menu_x = -1, g_menu_y = -1, g_menu_w = 0, g_menu_h = 0;
static float g_fab_x = 20, g_fab_y = 60, g_fab_w = 64, g_fab_h = 64;
// Scroll sentuh: hook input (thread input) mengantre delta, thread render
// menerapkannya ke child scroll. Atomic agar tidak race antar-thread.
static std::atomic<float> g_pending_scroll{0.0f};
static bool g_touch_in_menu = false;   // sentuhan mulai di dalam menu
static bool g_touch_scrolling = false; // sudah melewati ambang drag-scroll
static float g_touch_down_x = 0, g_touch_down_y = 0, g_touch_last_y = 0;

bool imgui_input_ok(void) { return g_input_ok; }

// ---------------- hook eglSwapBuffers ----------------
typedef EGLBoolean (*SwapBuffers_t)(EGLDisplay, EGLSurface);
static SwapBuffers_t orig_swap = NULL;

static void imgui_init_once(EGLDisplay dpy, EGLSurface surf) {
    EGLint w = 0, h = 0;
    eglQuerySurface(dpy, surf, EGL_WIDTH, &w);
    eglQuerySurface(dpy, surf, EGL_HEIGHT, &h);
    if (w <= 0 || h <= 0) return;
    g_disp_w = w; g_disp_h = h;
    g_font_scale = (float)h / 900.0f;
    if (g_font_scale < 1.0f) g_font_scale = 1.0f;
    if (g_font_scale > 2.5f) g_font_scale = 2.5f;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = NULL;             // jangan tulis .ini (hemat I/O + storage)
    io.FontGlobalScale = g_font_scale;
    ImGui::StyleColorsDark();
    // Tema aksen ala template reveny/Android-ImGui-Mod-Menu (referensi ImGui),
    // tetapi payload ini dimuat injector root (su + ptrace + dlopen), bukan loader/Zygisk.
    {
        ImVec4 *c = ImGui::GetStyle().Colors;
        const ImVec4 accent(1.00f, 0.85f, 0.20f, 1.00f); // kuning SpongeBob
        c[ImGuiCol_CheckMark] = accent;
        c[ImGuiCol_SliderGrab] = accent;
        c[ImGuiCol_SliderGrabActive] = ImVec4(1.00f, 0.92f, 0.45f, 1.00f);
        c[ImGuiCol_Header] = ImVec4(0.45f, 0.38f, 0.08f, 0.80f);
        c[ImGuiCol_HeaderHovered] = ImVec4(0.65f, 0.55f, 0.12f, 0.90f);
        c[ImGuiCol_Button] = ImVec4(0.35f, 0.30f, 0.08f, 1.00f);
        c[ImGuiCol_ButtonHovered] = ImVec4(0.55f, 0.47f, 0.12f, 1.00f);
    }
    // Gaya: sudut membulat, padding lega (ramah sentuh), kontras tinggi.
    ImGuiStyle &st = ImGui::GetStyle();
    st.WindowRounding = 10.0f;
    st.FrameRounding = 8.0f;
    st.FramePadding = ImVec2(10, 8);
    st.ItemSpacing = ImVec2(8, 8);
    st.ScrollbarSize = 22.0f * g_font_scale;          // scrollbar mudah disentuh
    st.GrabMinSize = 24.0f;
    const char *gl_ver = (const char *)glGetString(GL_VERSION);
    bool gles3 = gl_ver && strstr(gl_ver, "OpenGL ES 3") != NULL;
    LOGI("GL_VERSION=%s", gl_ver ? gl_ver : "?");
    if (!ImGui_ImplOpenGL3_Init(gles3 ? "#version 300 es" : "#version 100")) {
        LOGE("ImGui_ImplOpenGL3_Init gagal");
        return;
    }
    g_ctx = eglGetCurrentContext();
    g_imgui_ready = true;
    g_sp.menu_visible = true; // auto-tampil saat pertama load
    LOGI("ImGui siap (%dx%d, skala %.2f)", w, h, g_font_scale);
}

static EGLBoolean hook_swap(EGLDisplay dpy, EGLSurface surf) {
    if (!g_imgui_ready) {
        imgui_init_once(dpy, surf);
        if (!g_imgui_ready) return orig_swap(dpy, surf);
    }
    // Konteks GL berubah (game recreate)? Bangun ulang objek GL ImGui.
    EGLContext cur = eglGetCurrentContext();
    if (cur != g_ctx && cur != EGL_NO_CONTEXT) {
        ImGui_ImplOpenGL3_DestroyDeviceObjects();
        ImGui_ImplOpenGL3_CreateDeviceObjects();
        g_ctx = cur;
    }
    EGLint w = 0, h = 0;
    eglQuerySurface(dpy, surf, EGL_WIDTH, &w);
    eglQuerySurface(dpy, surf, EGL_HEIGHT, &h);
    if (w > 0 && h > 0 && (w != g_disp_w || h != g_disp_h)) {
        g_disp_w = w; g_disp_h = h;
    }
    ImGuiIO &io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)g_disp_w, (float)g_disp_h);
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);

    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();

    // ---------- ESP (hanya bila aktif) ----------
    std::vector<EspEntry> esp_entries = g_sp.esp ? esp_snapshot() : std::vector<EspEntry>{};
    if (!esp_entries.empty()) {
        ImDrawList *dl = ImGui::GetForegroundDrawList();
        char label[64];
        for (int i = 0; i < (int)esp_entries.size(); i++) {
            const EspEntry *e = &esp_entries[i];
            float x = e->sx;
            float hh = (e->foot_y - e->head_y) * 0.5f;
            if (!(hh > 8.0f)) hh = 40.0f * g_font_scale;
            if (hh > g_disp_h * 0.6f) hh = g_disp_h * 0.6f;
            float y = (e->foot_y > e->head_y) ? (e->head_y + e->foot_y) * 0.5f : e->sy;
            float hw = hh * 0.45f;
            ImU32 col = e->visible ? IM_COL32(80, 255, 120, 255)
                                   : IM_COL32(255, 170, 60, 255);
            dl->AddRect(ImVec2(x - hw, y - hh), ImVec2(x + hw, y + hh), col, 0.0f, 0, 2.0f);
            if (e->hp_raw >= 0)
                snprintf(label, sizeof(label), "Musuh %.0fm HP %.0f", e->dist, e->hp_raw);
            else
                snprintf(label, sizeof(label), "Musuh %.0fm", e->dist);
            dl->AddText(ImVec2(x - hw, y - hh - 18.0f * g_font_scale), col, label);
        }
    }

    // ---------- menu utama (hanya bila terbuka) ----------
    if (g_sp.menu_visible) {
        // Floating: posisi/ukuran awal saja (FirstUseEver) — sesudah itu bebas
    // digeser dari judul dan diubah ukurannya, TIDAK paten di tengah.
    float mw = g_disp_w * 0.92f; if (mw > 640) mw = 640;
    if (mw < 280) mw = 280;
    float mh = g_disp_h * 0.85f;
    if (mh < 240) mh = 240;
    ImGui::SetNextWindowPos(ImVec2((g_disp_w - mw) * 0.5f, (g_disp_h - mh) * 0.5f),
                            ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(mw, mh), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(280, 240),
                                        ImVec2((float)g_disp_w, (float)g_disp_h));
    ImGui::Begin(g_game_id == 1 ? "Hozin SpongeBob Mod - BFBB" : "Hozin SpongeBob Mod - Cosmic Shake", nullptr, ImGuiWindowFlags_NoCollapse);
    // Jangan sampai jendela hilang keluar layar (rotasi/resolusi berubah):
    // jepit posisinya ke dalam layar, tapi tetap bebas digeser di dalamnya.
    {
        ImVec2 wp = ImGui::GetWindowPos();
        ImVec2 ws = ImGui::GetWindowSize();
        float max_x = (float)g_disp_w - ws.x; if (max_x < 0) max_x = 0;
        float max_y = (float)g_disp_h - ws.y; if (max_y < 0) max_y = 0;
        float cx = wp.x < 0 ? 0 : (wp.x > max_x ? max_x : wp.x);
        float cy = wp.y < 0 ? 0 : (wp.y > max_y ? max_y : wp.y);
        if (cx != wp.x || cy != wp.y) ImGui::SetWindowPos(ImVec2(cx, cy));
        wp = ImGui::GetWindowPos();
        g_menu_x = wp.x; g_menu_y = wp.y;
        g_menu_w = ws.x; g_menu_h = ws.y;
    }
    char esp_txt[96];
    if (g_sp.esp && g_st.esp_state == 1)
        snprintf(esp_txt, sizeof(esp_txt), "ESP: ON (%d musuh)", g_st.esp_count);
    else if (g_sp.esp && g_st.esp_state == 2)
        snprintf(esp_txt, sizeof(esp_txt), "ESP: mencari");
    else
        snprintf(esp_txt, sizeof(esp_txt), "ESP: off");
    ImGui::Text("God: %s | %s | Kamera: %s", g_st.god_applied ? "ON" : "off", esp_txt,
                g_st.cam_active ? "ON" : "off");
    ImGui::Separator();
    ImGui::TextDisabled("Geser judul untuk memindah | geser isi / scrollbar untuk scroll");
    // Isi menu di region scroll tersendiri; footer (Sembunyikan) tetap terlihat.
    // Cadangan footer diskalakan font agar tidak kepotong di layar kecil.
    float footer_h = 48.0f * g_font_scale;
    ImGui::BeginChild("##scroll", ImVec2(0, -footer_h), true,
                      ImGuiWindowFlags_AlwaysVerticalScrollbar);
    // Terapkan drag-scroll sentuh dari hook input. Bila sedang menggeser
    // slider/kontrol lain (item aktif), delta dibuang agar tidak bertabrakan.
    {
        float sd = g_pending_scroll.exchange(0.0f);
        if (sd != 0.0f && !ImGui::IsAnyItemActive())
            ImGui::SetScrollY(ImGui::GetScrollY() + sd);
    }

        if (ImGui::CollapsingHeader("Pemain", ImGuiTreeNodeFlags_DefaultOpen)) {
            bool b = g_sp.god;
            if (ImGui::Checkbox("God Mode", &b)) g_sp.god = b;
            ImGui::SameLine();
            ImGui::TextDisabled(g_game_id == 2 ? "(bBlockAllDamage — perlu tes perangkat)"
                                               : "(SetInvincibility)");
            if (g_game_id == 1) {
                static int amt_shiny = 100, amt_spat = 10, amt_sock = 10, amt_hp = 1;
                ImGui::InputInt("Shiny", &amt_shiny); ImGui::SameLine();
                if (ImGui::Button("Tambah##shiny")) g_sp.req_add_shiny = amt_shiny > 0 ? amt_shiny : 1;
                ImGui::InputInt("Spatula", &amt_spat); ImGui::SameLine();
                if (ImGui::Button("Tambah##spat")) g_sp.req_add_spatula = amt_spat > 0 ? amt_spat : 1;
                ImGui::InputInt("Sock", &amt_sock); ImGui::SameLine();
                if (ImGui::Button("Tambah##sock")) g_sp.req_add_sock = amt_sock > 0 ? amt_sock : 1;
                ImGui::InputInt("Nyawa", &amt_hp); ImGui::SameLine();
                if (ImGui::Button("Tambah##hp")) g_sp.req_add_health = amt_hp > 0 ? amt_hp : 1;
            } else {
                static int amt_db = 100;
                ImGui::InputInt("Doubloon", &amt_db); ImGui::SameLine();
                if (ImGui::Button("Tambah##db")) g_sp.req_add_doubloon = amt_db > 0 ? amt_db : 1;
                ImGui::TextDisabled("Tipe mata uang 0 (Doubloon diduga — enum belum dipetakan).");
            }
        }
        if (ImGui::CollapsingHeader("Dunia", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (g_game_id == 1) {
                if (ImGui::Button("Bunuh Semua Musuh")) g_sp.req_kill_all = 1;
                if (ImGui::Button("Buka Semua Level")) g_sp.req_unlock_levels = 1;
                if (ImGui::Button("Buka Semua Ability")) g_sp.req_unlock_abilities = 1;
            } else {
                if (ImGui::Button("Buka Semua Kostum")) g_sp.req_unlock_costumes = 1;
                if (ImGui::Button("Buka Semua Ability")) g_sp.req_unlock_abilities = 1;
            }
            bool fly = g_sp.fly;
            if (ImGui::Checkbox("Terbang (Fly)", &fly)) g_sp.fly = fly;
            ImGui::SameLine();
            ImGui::TextDisabled(g_game_id == 2 ? "(SetMovementMode + UPL_FlyCheat)"
                                               : "(SetMovementMode Flying)");
            bool ghost = g_sp.ghost;
            if (ImGui::Checkbox("Ghost / Noclip", &ghost)) g_sp.ghost = ghost;
            ImGui::SameLine();
            ImGui::TextDisabled("(collision mati + Flying)");
            bool cam = g_sp.debug_cam;
            if (ImGui::Checkbox("Kamera Debug", &cam)) g_sp.debug_cam = cam;
            ImGui::SameLine();
            ImGui::TextDisabled("(EnableDebugCamera; putar via drag 1 jari)");
            if (g_sp.debug_cam) {
                ImGui::Text("Gerakkan kamera (tahan tombol):");
                // Arah direset tiap frame; tombol yang sedang ditahan mengisinya.
                g_sp.cam_move_f = 0; g_sp.cam_move_r = 0; g_sp.cam_move_u = 0;
                float bw = (ImGui::GetContentRegionAvail().x - 16) / 3.0f;
                if (ImGui::Button("Maju", ImVec2(bw, 0))) {}
                if (ImGui::IsItemActive()) g_sp.cam_move_f = 1.0f;
                ImGui::SameLine();
                if (ImGui::Button("Mundur", ImVec2(bw, 0))) {}
                if (ImGui::IsItemActive()) g_sp.cam_move_f = -1.0f;
                ImGui::SameLine();
                if (ImGui::Button("Naik", ImVec2(bw, 0))) {}
                if (ImGui::IsItemActive()) g_sp.cam_move_u = 1.0f;
                if (ImGui::Button("Kiri", ImVec2(bw, 0))) {}
                if (ImGui::IsItemActive()) g_sp.cam_move_r = -1.0f;
                ImGui::SameLine();
                if (ImGui::Button("Turun", ImVec2(bw, 0))) {}
                if (ImGui::IsItemActive()) g_sp.cam_move_u = -1.0f;
                ImGui::SameLine();
                if (ImGui::Button("Kanan", ImVec2(bw, 0))) {}
                if (ImGui::IsItemActive()) g_sp.cam_move_r = 1.0f;
                g_sp.cam_move_active = (g_sp.cam_move_f != 0.0f ||
                                        g_sp.cam_move_r != 0.0f ||
                                        g_sp.cam_move_u != 0.0f);
                float cs = g_sp.cam_speed;
                if (ImGui::SliderFloat("Kecepatan kamera", &cs, 1.0f, 50.0f, "%.0f m/dtk"))
                    g_sp.cam_speed = cs;
            }
            bool sl = g_sp.slomo;
            if (ImGui::Checkbox("Slomo", &sl)) g_sp.slomo = sl;
            if (g_sp.slomo) {
                float ss = g_sp.slomo_scale;
                if (ImGui::SliderFloat("Skala slomo", &ss, 0.1f, 1.0f, "%.2f"))
                    g_sp.slomo_scale = ss;
            }
            ImGui::Text("Teleport (koordinat dunia):");
            static float tx = 0, ty = 0, tz = 0;
            ImGui::InputFloat("X", &tx); ImGui::InputFloat("Y", &ty); ImGui::InputFloat("Z", &tz);
            if (ImGui::Button("Teleport")) {
                g_sp.req_tx = tx; g_sp.req_ty = ty; g_sp.req_tz = tz;
                g_sp.req_teleport = 1;
            }
        }
        if (ImGui::CollapsingHeader("Level Select")) {
            // Picker utama (BFBB): daftar pilih 57 nama level built-in dari
            // enum EPINE_Level game (maps_bfbb.h, terverifikasi 57/57 di .so).
            // Input teks manual tetap ada sebagai cadangan (nama dari .pak).
            static char level[128] = "";
            static int sel_bfbb = -1; // indeks kBfbbLevels yang dipilih, -1 = belum pilih
            if (g_game_id == 1) {
                ImGui::TextWrapped("57 nama level built-in dari enum EPINE_Level "
                                   "game (terverifikasi di .so). Pilih dari daftar, "
                                   "atau isi manual nama dari .pak. Nama salah = "
                                   "level gagal dimuat.");
                if (ImGui::BeginListBox("##bfbb_levels", ImVec2(-FLT_MIN, 180))) {
                    for (size_t i = 0; i < kBfbbLevelsCount; i++) {
                        bool sel = ((int)i == sel_bfbb);
                        if (ImGui::Selectable(kBfbbLevels[i], sel)) {
                            sel_bfbb = (int)i;
                            // Salin ke buffer manual supaya tombol di bawah
                            // memakai jalur yang sama (req_level_name).
                            strncpy(level, kBfbbLevels[i], sizeof(level) - 1);
                            level[sizeof(level) - 1] = 0;
                        }
                        if (sel) ImGui::SetItemDefaultFocus();
                    }
                    ImGui::EndListBox();
                }
                if (sel_bfbb >= 0)
                    ImGui::Text("Dipilih: %s", kBfbbLevels[sel_bfbb]);
                else
                    ImGui::TextDisabled("Belum ada level dipilih.");
            } else {
                // TCS: TIDAK ada nama level di .so (kTcsLevels kosong —
                // JANGAN isi karangan). Yang ada hanya taksonomi sistem
                // travel; nama titik travel/level hidup di DataTable .pak
                // (FCS_TravelPointData).
                ImGui::TextWrapped("Nama level TCS TIDAK ada di .so — hidup di "
                                   "DataTable .pak (FCS_TravelPointData). Daftar "
                                   "di bawah hanya JENIS titik travel (bukan "
                                   "nama yang bisa dimuat).");
                ImGui::Text("Jenis titik travel (ECS_TravelPointType):");
                for (size_t i = 0; i < kTcsTravelPointTypesCount; i++)
                    ImGui::BulletText("%s", kTcsTravelPointTypes[i]);
                ImGui::TextDisabled("Nama level/titik TCS: isi dari .pak (belum tersedia).");
            }
            if (ImGui::InputText("Nama manual (dari .pak)", level, sizeof(level)))
                sel_bfbb = -1; // edit manual = batalkan pilihan daftar
            if (ImGui::Button("Muat Level (OnlyLoadLevel)")) {
                strncpy(g_sp.req_level_name, level, LEVEL_NAME_MAX - 1);
                g_sp.req_level_name[LEVEL_NAME_MAX - 1] = 0;
                g_sp.req_load_level = 1;
            }
            ImGui::SameLine();
            if (ImGui::Button("Travel (ClientTravel)")) {
                strncpy(g_sp.req_level_name, level, LEVEL_NAME_MAX - 1);
                g_sp.req_level_name[LEVEL_NAME_MAX - 1] = 0;
                g_sp.req_travel_level = 1;
            }
            if (g_game_id == 2) {
                if (ImGui::Button("Teleport ke Awal Level")) {
                    strncpy(g_sp.req_level_name, level, LEVEL_NAME_MAX - 1);
                    g_sp.req_level_name[LEVEL_NAME_MAX - 1] = 0;
                    g_sp.req_tp_level_start = 1;
                }
            }
            if (g_game_id == 1)
                ImGui::TextDisabled("Path .umap lengkap /Game/Maps/... masih menunggu "
                                    ".pak; belum terbukti di perangkat apakah "
                                    "OnlyLoadLevel menerima nama di atas.");
            ImGui::TextDisabled("Mission-state editing: PENDING RE (bukan editor status misi).");
        }
        if (ImGui::CollapsingHeader("Visual / ESP")) {
            bool esp = g_sp.esp;
            if (ImGui::Checkbox("ESP Musuh", &esp)) g_sp.esp = esp;
            ImGui::SameLine();
            if (g_st.esp_state == 1)
                ImGui::Text("%d musuh terlihat", g_st.esp_count);
            else if (g_st.esp_state == 2)
                ImGui::TextDisabled("(enumerasi belum terverifikasi — tidak tampil)");
            else if (g_st.esp_state == 3)
                ImGui::TextDisabled("(tidak ada musuh)");
            else
                ImGui::TextDisabled("(mati)");
            // Aimbot: tampil NONAKTIF dengan alasan (bukan tombol pajangan).
            bool aim = g_sp.aimbot_exp;
            ImGui::BeginDisabled(true);
            ImGui::Checkbox("Aimbot", &aim);
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::TextDisabled("(eksperimental — belum terbukti; hanya via cmd.json)");
        }
        ImGui::EndChild();

        if (ImGui::Button("Sembunyikan menu", ImVec2(-1, 36.0f * g_font_scale)))
            g_sp.menu_visible = false;
        ImGui::End();
        // (g_menu_x/y/w/h dibiarkan berisi rect menu — dipakai hook input
        //  sampai frame berikutnya; reset hanya saat menu tertutup.)
    } else {
        // ---------- tombol melayang kecil (menu tertutup) ----------
        // Hanya visual: tap-vs-drag ditangani hook input (lihat hook_predispatch),
        // supaya drag tidak ikut membuka menu.
        g_menu_x = -1;
        ImGui::SetNextWindowPos(ImVec2(g_fab_x, g_fab_y), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(g_fab_w, g_fab_h), ImGuiCond_Always);
        ImGui::Begin("##fab", NULL,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoCollapse |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoInputs);
        ImDrawList *fdl = ImGui::GetWindowDrawList();
        ImVec2 fp = ImGui::GetWindowPos();
        fdl->AddRectFilled(ImVec2(fp.x + 2, fp.y + 2),
                           ImVec2(fp.x + g_fab_w - 2, fp.y + g_fab_h - 2),
                           IM_COL32(242, 204, 26, 235), 12.0f);
        fdl->AddText(ImVec2(fp.x + g_fab_w * 0.5f - 14.0f * g_font_scale,
                            fp.y + g_fab_h * 0.5f - 11.0f * g_font_scale),
                     IM_COL32(20, 20, 20, 255), "SP");
        ImGui::End();
    }

    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    return orig_swap(dpy, surf);
}

// ---------------- hook input sentuh ----------------
typedef int (*PreDispatch_t)(AInputQueue *, AInputEvent *);
static PreDispatch_t orig_predispatch = NULL;

static bool point_in_rect(float x, float y, float rx, float ry, float rw, float rh) {
    return x >= rx && x <= rx + rw && y >= ry && y <= ry + rh;
}

typedef void (*InputConsumerInit_t)(void *, void *, const void *);
static InputConsumerInit_t orig_input_consumer = NULL;
static int hook_predispatch(AInputQueue *queue, AInputEvent *event);
static void hook_input_consumer(void *consumer, void *event, const void *message) {
    if (orig_input_consumer) orig_input_consumer(consumer, event, message);
    hook_predispatch(NULL, (AInputEvent *)event);
}
static int hook_predispatch(AInputQueue *queue, AInputEvent *event) {
    int orig_rc = 0;
    if (queue && orig_predispatch) orig_rc = orig_predispatch(queue, event);
    if (orig_rc != 0) return orig_rc;
    if (!g_imgui_ready) return 0;
    if (AInputEvent_getType(event) != AINPUT_EVENT_TYPE_MOTION) return 0;
    {
        static int32_t last_action = -1; static float last_x = -1, last_y = -1;
        static long long last_ms = 0;
        struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
        long long now = (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
        int32_t act0 = AMotionEvent_getAction(event);
        float x0 = AMotionEvent_getX(event, 0), y0 = AMotionEvent_getY(event, 0);
        if (act0 == last_action && x0 == last_x && y0 == last_y && now - last_ms < 30) return 0;
        last_action = act0; last_x = x0; last_y = y0; last_ms = now;
    }

    int32_t action = AMotionEvent_getAction(event);
    int32_t act = action & AMOTION_EVENT_ACTION_MASK;
    float x = AMotionEvent_getX(event, 0);
    float y = AMotionEvent_getY(event, 0);
    ImGuiIO &io = ImGui::GetIO();

    // --- tombol melayang "SP" (menu tertutup): tap-vs-drag ditangani di sini.
    // Tap (<15 px, lepas di atas tombol) = buka menu; drag = pindah posisi.
    static bool fab_down = false;
    static float fab_sx = 0, fab_sy = 0, fab_gx = 0, fab_gy = 0;
    static bool fab_dragged = false;
    if (!g_sp.menu_visible) {
        if (act == AMOTION_EVENT_ACTION_DOWN &&
            point_in_rect(x, y, g_fab_x, g_fab_y, g_fab_w, g_fab_h)) {
            fab_down = true; fab_dragged = false;
            fab_sx = x; fab_sy = y;
            fab_gx = x - g_fab_x; fab_gy = y - g_fab_y;
            return 1;
        }
        if (fab_down) {
            if (act == AMOTION_EVENT_ACTION_MOVE) {
                float dx = x - fab_sx, dy = y - fab_sy;
                if (dx * dx + dy * dy > 225.0f) fab_dragged = true; // >15 px
                if (fab_dragged) {
                    g_fab_x = x - fab_gx; g_fab_y = y - fab_gy;
                    if (g_fab_x < 0) g_fab_x = 0;
                    if (g_fab_y < 0) g_fab_y = 0;
                    if (g_fab_x > g_disp_w - g_fab_w) g_fab_x = (float)g_disp_w - g_fab_w;
                    if (g_fab_y > g_disp_h - g_fab_h) g_fab_y = (float)g_disp_h - g_fab_h;
                }
                return 1;
            }
            if (act == AMOTION_EVENT_ACTION_UP || act == AMOTION_EVENT_ACTION_CANCEL) {
                fab_down = false;
                if (!fab_dragged) g_sp.menu_visible = true; // tap = buka menu
                return 1;
            }
            return 1;
        }
        return 0; // bukan di atas tombol -> game
    }

    // --- menu terbuka: sentuhan yang MULAI di menu tetap milik menu sampai
    // lepas, walau jari keluar rect (drag judul/scrollbar cepat). Dulu MOVE di
    // luar rect diteruskan ke game sehingga drag putus dan menu terasa paten.
    bool inside = x >= g_menu_x && x <= g_menu_x + g_menu_w &&
                  y >= g_menu_y && y <= g_menu_y + g_menu_h;
    if (act == AMOTION_EVENT_ACTION_DOWN) {
        if (!inside) return 0;
        g_touch_in_menu = true;
        g_touch_scrolling = false;
        g_touch_down_x = x; g_touch_down_y = y; g_touch_last_y = y;
        io.AddMousePosEvent(x, y);
        io.AddMouseButtonEvent(0, true);
        return 1;
    }
    if (act == AMOTION_EVENT_ACTION_MOVE) {
        if (!g_touch_in_menu) return 0;
        io.AddMousePosEvent(x, y);
        float title_h = 32.0f * g_font_scale;
        float footer_h = 48.0f * g_font_scale;
        float scrollbar_w = 28.0f * g_font_scale;
        bool in_content = g_touch_down_y > g_menu_y + title_h &&
                          g_touch_down_y < g_menu_y + g_menu_h - footer_h &&
                          g_touch_down_x < g_menu_x + g_menu_w - scrollbar_w;
        if (in_content) {
            float dy = y - g_touch_down_y;
            float dx = x - g_touch_down_x;
            float ady = dy < 0 ? -dy : dy;
            float adx = dx < 0 ? -dx : dx;
            if (!g_touch_scrolling && ady > 10.0f * g_font_scale && ady > adx)
                g_touch_scrolling = true;
            if (g_touch_scrolling)
                g_pending_scroll.store(g_pending_scroll.load() + (g_touch_last_y - y));
        }
        g_touch_last_y = y;
        return 1;
    }
    if (act == AMOTION_EVENT_ACTION_UP || act == AMOTION_EVENT_ACTION_CANCEL) {
        if (!g_touch_in_menu && !io.MouseDown[0]) return 0;
        // Selesai drag-scroll bukan klik: lepas di luar menu agar kontrol di
        // bawah jari tidak ikut tertekan.
        if (g_touch_scrolling) io.AddMousePosEvent(-1, -1);
        else io.AddMousePosEvent(x, y);
        io.AddMouseButtonEvent(0, false);
        g_touch_in_menu = false;
        g_touch_scrolling = false;
        return 1;
    }
    // Jari kedua dst.: konsumsi bila mengenai menu agar game tidak menerima
    // sentuhan aneh di tengah interaksi menu.
    if (act == AMOTION_EVENT_ACTION_POINTER_DOWN ||
        act == AMOTION_EVENT_ACTION_POINTER_UP)
        return (inside || g_touch_in_menu) ? 1 : 0;
    return inside ? 1 : 0;
}

void imgui_menu_init(uintptr_t lib_base, int game_id) {
    (void)lib_base;
    g_game_id = game_id;
    if (g_hooks_installed) return;
    g_hooks_installed = true;
    // Hook eglSwapBuffers (libEGL).
    void *swap = dlsym(RTLD_DEFAULT, "eglSwapBuffers");
    if (!swap) { void *h = dlopen("libEGL.so", RTLD_NOW | RTLD_GLOBAL); if (h) swap = dlsym(h, "eglSwapBuffers"); }
    if (swap) {
        if (DobbyHook(swap, (void *)hook_swap, (void **)&orig_swap) == 0) {
            LOGI("hook eglSwapBuffers terpasang");
        } else {
            LOGE("DobbyHook eglSwapBuffers GAGAL — menu tidak tampil");
        }
    } else {
        LOGE("eglSwapBuffers tidak ketemu (dlsym)");
    }
    // Hook input sentuh (libandroid). Gagal = menu tampil tapi tidak bisa
    // disentuh; toggle tetap lewat aplikasi/cmd.json (fallback).
    void *pd = dlsym(RTLD_DEFAULT, "AInputQueue_preDispatchEvent");
    if (pd) {
        if (DobbyHook(pd, (void *)hook_predispatch, (void **)&orig_predispatch) == 0) {
            g_input_ok = true;
            LOGI("hook AInputQueue_preDispatchEvent terpasang");
        } else {
            LOGE("DobbyHook preDispatchEvent GAGAL — menu hanya tampil");
        }
    } else {
        LOGE("AInputQueue_preDispatchEvent tidak ketemu (dlsym)");
    }
    {
        const char *sym = "_ZN7android13InputConsumer21initializeMotionEventEPNS_11MotionEventEPKNS_12InputMessageE";
        void *target = dlsym(RTLD_DEFAULT, sym);
        const char *libs[] = {"libinput.so", "libandroid.so"};
        for (int i = 0; !target && i < 2; i++) {
            void *h = dlopen(libs[i], RTLD_NOW | RTLD_GLOBAL);
            if (h) target = dlsym(h, sym);
        }
        if (target && DobbyHook(target, (void *)hook_input_consumer,
                                (void **)&orig_input_consumer) == 0) {
            g_input_ok = true;
            LOGI("hook InputConsumer terpasang");
        } else {
            LOGI("hook InputConsumer tidak terpasang");
        }
    }
}
