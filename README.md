# Hozin SpongeBob Mod — Root Injector (BFBB + Cosmic Shake)

Satu APK injector root untuk dua game SpongeBob Unreal Engine 4 di Android:
**SpongeBob SquarePants: Battle for Bikini Bottom — Rehydrated** (`com.hg.bfbb`)
dan **SpongeBob SquarePants: The Cosmic Shake** (`com.hg.cosmicshake`).

Menu mod tampil **di dalam game** (Dear ImGui, render lewat hook `eglSwapBuffers`,
input sentuh). Izin floating window/overlay (`SYSTEM_ALERT_WINDOW`) dideklarasikan agar muncul di perizinan aplikasi; semua fitur hanya di floating ImGui ini, bukan di aplikasi utama. Inject lewat ptrace remote `dlopen`
(pola hozin-hcr-mod). Payload native (C++) memanggil fungsi CheatManager bawaan
game yang sudah terbukti ada di disassembly.

> **SYARAT: HP HARUS ROOT.** Tanpa root tidak bisa inject (ptrace + tulis file
> sebagai root). HP yang dipakai saat ini belum root — tes perangkat belum bisa
> dilakukan. Semua status "terbukti" di bawah artinya **terbukti di disassembly
> (statis)**, bukan terbukti jalan di perangkat.

## v1.3.2 — logo hanya saat ketuk Main + inject tidak lagi mati menunggu libUE4.so

- Logo floating TIDAK lagi muncul saat aplikasi injector pertama dibuka, saat dialog izin, atau saat WatchService jalan. Logo hanya muncul setelah ketuk tombol **Main** yang membuka game (`armForGame`); kembali ke aplikasi injector, menutup logo, atau game ditutup akan mematikan gerbangnya lagi. `hide()` juga tidak lagi membuat service logo, dan restart service oleh sistem tidak memunculkan logo sendiri.
- Inject: penyebab log berhenti di "menunggu libUE4.so" adalah batas tunggu yang kependekan di dua sisi — Java hanya menunggu 20 dtk lalu inject, payload hanya menunggu 20 dtk lagi lalu thread init mati permanen (tidak bisa inject ulang di proses yang sama). Sekarang Java menunggu libUE4.so maks 120 dtk (PID di-resolve ulang, fallback scan cmdline, tiap cek `su` diberi timeout 5 dtk agar tidak menggantung), payload menunggu maks 300 dtk dengan status berkala, dan tunggu status payload diperpanjang ke 60 dtk.

## v1.3.1 — perbaikan menunggu libUE4.so 60/120 detik + logo di aplikasi utama

- Tunggu `libUE4.so` tidak lagi 120+120 detik: dulu `playGame` menunggu 120 dtk lalu `injectLocked` menunggu 120 dtk lagi. Sekarang hanya sekali, maks 20 dtk, lalu inject tetap dicoba karena payload menunggu libUE4 sendiri di dalam game. Deteksi memindai maps semua PID paket game (bukan satu PID saja), log progres tiap 5 dtk.
- Tombol Main tidak lagi memblokir UI thread (polling PID/root di thread latar), jadi game langsung dibawa ke depan.
- Logo SP tidak tampil di aplikasi utama: disembunyikan saat aplikasi utama di depan, tampil lagi saat pindah ke game.
- WatchService tidak menumpuk tick saat perintah root lambat.

## v1.3.0 — fitur langsung di floating + tombol Main langsung buka game

- Panel floating logo SP sekarang **langsung berisi fitur** (God Mode, Fly, Ghost, Kamera Debug, Slow Motion, ESP, +Shiny/Spatula/Sock/Nyawa/Doubloon, Bunuh Semua Musuh, Buka Semua Level/Ability/Kostum, Teleport Awal Level) — bukan hanya tombol menu. Toggle/aksi dikirim lewat `spbob_mod_cmd.json` yang sama dengan menu ImGui; aksi sekali-jalan memakai `cmd_seq` agar tidak terulang oleh polling.
- Logo floating **harus muncul saat membuka game yang dipilih**: game terpilih disimpan saat tombol Main ditekan, WatchService selalu jalan (tidak lagi berhenti karena auto-inject mati — auto hanya mengatur inject) dan memastikan logo tampil tiap kali proses game terpilih terdeteksi, termasuk game dibuka manual dari launcher.
- Kembali ke aplikasi lalu menekan tombol Main lagi: **game yang ditekan langsung dibuka/dibawa ke depan** beserta logo, sebelum root/inject/dialog apa pun (termasuk bila game sudah jalan di background).

## v1.2.0 — logo floating langsung muncul (perbaikan log BFBB)

Log yang diperbaiki: `libUE4.so belum terdeteksi setelah 15 dtk` lalu inject gagal
karena `inject sudah berjalan`, dan logo/menu floating tidak muncul di game.

- **Logo floating Android `SP` muncul langsung apa pun kondisinya**
  (`FloatingLogoService`, overlay `SYSTEM_ALERT_WINDOW`): ditampilkan segera saat
  aplikasi dibuka, tombol **Main** ditekan, game terdeteksi WatchService, dan di
  awal alur inject — tidak menunggu root, inject, hook ImGui, atau `libUE4.so`.
  Bila izin overlay belum aktif, service mencoba mengaktifkannya lewat root
  (`appops set SYSTEM_ALERT_WINDOW allow`) dan memasang logo begitu izin aktif,
  dengan pengecekan ulang berkala. Logo bisa di-drag; ketuk logo membuka panel
  (Tampilkan/Sembunyikan Menu Game, Buka Injector, Tutup Logo) dan mengirim
  perintah tampil menu ke payload. Menu ImGui di dalam game tetap seperti semula.
- **`libUE4.so` ditunggu sampai 120 detik** (bukan 15/10 detik), di semua jalur
  inject (termasuk game yang sudah jalan / auto-inject WatchService yang dulu
  melewati tunggu ini). PID game di-resolve ulang tiap putaran karena proses BFBB
  bisa berganti PID saat loading; deteksi memakai `grep -F` di `/proc/<pid>/maps`
  dan log progres tiap 15 detik.
- **Inject tidak lagi gagal karena "sudah berjalan"**: pemanggil kedua (tombol Main
  vs auto-inject WatchService) sekarang **mengantre** di fair lock sampai inject
  pertama selesai, lalu status payload diperiksa ulang dari awal. WatchService juga
  tidak lagi menandai PID sebagai ditangani sebelum inject berhasil: kegagalan
  dicoba lagi sampai 5x per PID dengan jeda 15 detik.

## Cara pakai

1. Install APK, beri izin notifikasi bila diminta, lalu aktifkan izin floating window/overlay ("Izinkan tampil di atas aplikasi lain") di layar utama.
2. Pastikan game terinstal (BFBB / Cosmic Shake).
3. Ketuk tombol **Main** di kartu game:
   - Game belum jalan: aplikasi meluncurkan game → auto-inject begitu
     `libUE4.so` muncul → menu ImGui **otomatis muncul** di dalam game.
   - Game sudah jalan: inject langsung. Bila payload sudah ter-inject,
     menu ImGui ditampilkan lagi (tanpa inject dua kali).
4. Di dalam game: semua fitur ada di floating ImGui. Menu tidak paten — geser judulnya untuk memindah, geser isi/scrollbar untuk scroll, kategori bisa dilipat.
   Tombol kuning **SP** (bisa di-drag) memunculkan lagi menu bila disembunyikan.
5. Bila game dibuka dari luar aplikasi, WatchService auto-inject sendiri
   (toggle "Auto-inject" di layar utama).

Bila inject gagal: status jelas tampil di layar utama + log (jangan diam-diam
gagal). Salin diagnosis lewat tombol "Salin Diagnosis".

## Fitur per game

Lihat [docs/FITUR.md](docs/FITUR.md) untuk matriks lengkap + status bukti.

**BFBB** — God Mode (SetInvincibility, terbukti), tambah Shiny/Spatula/Sock/
Nyawa, bunuh semua musuh, buka semua level + ability, Fly, Ghost (noclip),
Kamera Debug, Slomo, ESP musuh, Teleport, Level Select.

**Cosmic Shake** — God Mode (flag `bBlockAllDamage` di DamageReceiver,
terbukti statis, **perlu tes perangkat**), buka semua kostum + ability,
tambah Doubloon, teleport ke POI / awal level, Fly, Ghost, Kamera Debug,
Slomo, ESP musuh, Teleport, Level Select.

**Tidak ada / tidak dipalsukan:**
- **Aimbot** — eksperimental, nonaktif di menu (hanya via `cmd.json`
  `aimbot_eksperimental`), belum terbukti. Tidak ada aim-assist bawaan.
- **Attack range** — PENDING RE, tidak diimplementasikan (tidak ada satu
  nilai range; butuh RE kode hit-check serangan).
- **Mission-state editing** — PENDING RE (Level Select + teleport saja).
- `UCheatManager::Fly`/`Ghost` — **STUB KOSONG** (satu `ret`), tidak dipakai.
  Fly benar = `SetMovementMode(Flying)`; TCS tambahan via `UPL_FlyCheat`.

## Cara build

```bash
./gradlew assembleDebug   # CI: .github/workflows/android.yml
```

Butuh: JDK 17, Android SDK (platform 34, build-tools 34.0.0),
NDK 25.2.9519653, CMake 3.22.1. Dependensi native diambil saat build
(FetchContent): **Dobby** (commit `5dfc854`, + 5 patch NDK — pola HCR)
dan **Dear ImGui v1.91.9b** (pin). Tidak ada file game/APK/`.so` di repo,
tidak ada keystore/password.

## Arsitektur singkat

- `app/src/main/cpp/injector/injector.c` — ptrace remote dlopen (pakai ulang HCR).
- `app/src/main/cpp/payload/` — `payload.cpp` (worker thread, pattern-scan,
  toggle, ESP), `scanner.cpp`, `patterns_bfbb.h` / `patterns_tcs.h` (pola
  byte hasil ekstraksi dari `libUE4.so` kedua game — semua UNIK terverifikasi),
  `addr_verify.h` (verifikasi VA+byte untuk `StaticClass<T>` yang polanya
  tidak unik), `imgui_menu.cpp` (render + input sentuh), `game_profiles.h`,
  `ue_types.h`, `shared_state.h`.
- `app/src/main/java/com/hozinking/spbobmod/` — MainActivity (2 kartu game +
  tombol Main), ModInjector (alur Main/inject/probe), WatchService
  (auto-inject 2 game), GameInfo (SHA-256 `libUE4.so`), RootUtil, LogSaver.
- Protokol JSON (prefix `spbob_mod_*`): `spbob_mod_cmd.json` (perintah),
  `spbob_mod_config.json`, `spbob_mod_status.json` (heartbeat ~2 dtk),
  `spbob_mod_boot.json`, `spbob_mod_crash.json` — pola HCR.

## Performa

Payload ringan (lihat `notes.md`): buffer statis, tanpa alokasi besar di
loop render/frame, tanpa log spam per frame, polling toggle 0,5 detik,
menu digambar hanya saat terbuka, ESP hanya saat aktif (max 64 kotak),
semua hook/patch fail-safe (pola tidak cocok = jangan patch, laporkan).

## Status

- v1.1.0 (kode): proyek lengkap, **belum pernah dikompilasi penuh**
  (Android SDK tidak ada di mesin ini; NDK tersedia — kompilasi native
  parsial saja). CI adalah bukti build penuh. Tes perangkat: menunggu HP root.
- Ghidra BFBB masih berjalan saat proyek ini dibuat; hasilnya dilipat nanti.

Lihat [notes.md](notes.md) untuk catatan build lengkap (dipakai ulang vs baru,
keputusan, masalah compile, yang belum terverifikasi, langkah selanjutnya).

## Referensi ImGui & injector root (v1.1.0)

Menu internal Dear ImGui mengacu pada template
[reveny/Android-ImGui-Mod-Menu](https://github.com/reveny/Android-ImGui-Mod-Menu)
(hook `eglSwapBuffers`, input sentuh, tema gelap membulat). Bedanya:
payload `libpayload.so` **tidak** dimuat loader/Zygisk, melainkan
injector **root** aplikasi ini (`su` + `ptrace` + `dlopen` jarak jauh)
ke proses game yang sedang berjalan. Target berdasarkan REA di
`docs/rea/`: BFBB `com.hg.bfbb` dan The Cosmic Shake
`com.hg.cosmicshake` (keduanya `libUE4.so` arm64). Remap-hide ala
reveny tidak dipakai: remap harus dilakukan loader terpisah, payload
yang me-remap dirinya sendiri akan memindahkan kode yang sedang
berjalan.
