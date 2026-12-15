# notes.md — Hozin SpongeBob Mod (root injector BFBB + Cosmic Shake)

Dibuat 2026-12-11. Lokasi: `~/workspace/spongebob-injector/`.
Status: **kode lengkap v1.0.0, native terkompilasi lokal (NDK r27c), full Gradle
build + tes perangkat BELUM terbukti.** JANGAN push ke GitHub tanpa perintah user.

## 1. File dipakai ulang vs ditulis baru

### Dipakai ulang dari hozin-hcr-mod (adaptasi prefix/nama saja)

| File | Asal HCR | Adaptasi |
|---|---|---|
| `app/src/main/cpp/injector/injector.c` | ptrace remote dlopen (476 baris) | Prefix `spbob_mod_*`, log tag `spbob-injector`, `INJECT_RESULT_PATH` → `spbob_mod_inject.json` |
| `app/src/main/cpp/payload/scanner.cpp` + `scanner.h` | pemindai memori runtime (memscan) | Log tag `SpBob-Scan`. **Belum dipakai** payload (cadangan diagnostik; perintah `memscan` belum dihubungkan ke `cmd.json`; dengan `--gc-sections` fungsinya ter-strip dari `.so` akhir) |
| `app/src/main/cpp/payload/payload_probe.cpp` | probe minimal | Path `spbob_mod_probe_*.json`, tag `SpBobMod-PROBE` |
| `app/src/main/java/.../RootUtil.java` | helper `su`/`pidof`/`writeRootFile` | Package `com.hozinking.spbobmod` |
| `app/src/main/java/.../LogSaver.java` | simpan log run | Package + prefix `spbob-log-` |
| `app/src/main/cpp/CMakeLists.txt` | Dobby FetchContent + **5 patch NDK** | Sama persis (terbukti menghijaukan CI di HCR) + tambahan ImGui (lihat §2) |
| `gradlew` | bootstrap Gradle 8.7 minimal | Tidak berubah |
| Protokol JSON | `cmd.json` / `config.json` / `status.json` / `boot.json` / `crash.json` + heartbeat ~2 dtk + crash handler + `addr_ok` maps cache | Prefix `spbob_mod_*`; file ditulis payload harus pre-created mode 666 (pelajaran HCR v1.6.2: jangan tulis via `.tmp`+rename) |

### Ditulis baru untuk SpongeBob

- `app/src/main/cpp/payload/patterns_bfbb.h` (32 pola) + `patterns_tcs.h`
  (35 pola) — diekstrak langsung dari `libUE4.so` kedua game
  (skrip `/tmp/extract_patterns.py`; masker hanya instruksi PC-relative).
  **Semua pola yang dipakai UNIK terverifikasi** (hitungan bermasker di
  seluruh file). Satu-satunya yang gagal: `staticclass_aactor` (raw=3) —
  **dihapus dari tabel**.
- `app/src/main/cpp/payload/addr_verify.h` — verifikasi VA + 32 byte eksak
  untuk `StaticClass<T>` (polanya tidak unik karena badan identik antar
  instantiasi; 16 byte tidak cukup membedakan, 32 byte cukup).
- `app/src/main/cpp/payload/game_profiles.h` — profil BFBB + TCS (global,
  offset member, StaticClass VA; offset yang belum dipetakan = 0).
- `app/src/main/cpp/payload/ue_types.h` — FVector/FName/FString/FGuid +
  semua typedef fungsi native.
- `app/src/main/cpp/payload/payload.cpp` (~1.200 baris) — worker thread,
  resolve pola, instance, toggle, ESP, Level Select, status.
- `app/src/main/cpp/payload/shared_state.h` — state bersama worker ↔ render
  (tanpa alokasi heap).
- `app/src/main/cpp/payload/imgui_menu.cpp` + `imgui_menu.h` — menu ImGui.
- `app/src/main/java/.../GameProfile.java` (baru), `GameInfo.java`
  (adaptasi: `libUE4.so`), `ModInjector.java` (adaptasi + alur "Main"),
  `WatchService.java` (adaptasi: 2 game, tanpa overlay),
  `MainActivity.java` (baru: 2 kartu game + tombol Main + toggle cadangan).
- `app/src/main/AndroidManifest.xml` (tanpa OverlayService, tanpa
  `SYSTEM_ALERT_WINDOW`), `res/layout/activity_main.xml`, `res/values/`
  (`strings.xml`, `themes.xml`, `colors.xml`), ikon vektor baru (kotak kuning).
- `app/build.gradle` (namespace `com.hozinking.spbobmod`, arm64-v8a saja,
  v1.0.0/code 1), root `build.gradle` (AGP 8.5.2), `settings.gradle`,
  `gradle.properties`, `proguard-rules.pro`, `.gitignore`,
  `.github/workflows/android.yml` (CI debug APK), `README.md`,
  `docs/AI_CONTEXT.md`, `docs/FITUR.md`, `notes.md` ini.
- **Tidak disalin:** `head_match.h` (fixture god-mode HCR, spesifik HCR),
  `OverlayService.java` (1.523 baris — diganti ImGui).

## 2. Keputusan ImGui / Dobby

- **UI = Dear ImGui v1.91.9b (pin, diverifikasi 2026-12-11)**, bukan overlay
  View Android HCR. Render lewat hook `eglSwapBuffers` di konteks GL game
  (pola dari mod menu RitMz — hanya polanya, kode ditulis baru). Backend
  resmi `imgui_impl_opengl3` dengan GLSL `#version 100` (jalan di konteks
  GLES2 BFBB maupun GLES3 TCS). `io.IniFilename = NULL` (tanpa tulis `.ini`).
- **Hook = Dobby** (commit `5dfc854` + 5 patch NDK dari HCR — sudah terbukti
  di CI HCR): `eglSwapBuffers` (render) + `AInputQueue_preDispatchEvent`
  (input sentuh). Patch memori langsung gaya HCR (`patch4`/`verify4` +
  `mprotect`) hanya untuk tulis flag 1 byte yang terbukti (god mode BFBB
  cadangan + `bBlockAllDamage` TCS) — selalu dengan verifikasi read-back.
- **Input sentuh:** event yang mengenai menu/tombol dikonsumsi (return 1,
  game tidak menerima); sisanya diteruskan. Tombol melayang "SP" ditangani
  tap-vs-drag di hook (tap <15 px = buka menu; drag = pindah posisi) supaya
  drag tidak ikut membuka menu. Bila hook input gagal, menu tampil tapi
  tidak bisa disentuh — toggle tetap lewat aplikasi/`cmd.json` (fallback).
- **Show/hide menu:** auto-tampil saat pertama payload load; tombol "SP"
  (draggable) saat tersembunyi; aplikasi bisa menampilkan lagi via
  `cmd.json {"menu_visible":true}` (jalur tombol "Main" saat game sudah jalan).
- **Menu bisa di-scroll:** `ImGui::BeginChild` + scrollbar 18 px, kategori
  bisa dilipat (Pemain / Dunia / Level Select / Visual-ESP). Tidak ada
  tombol pajangan: aimbot tampil nonaktif dengan alasan; attack range tidak
  ada tombolnya sama sekali.

## 3. Daftar fitur + status terbukti per target

Matriks lengkap: `docs/FITUR.md`. Ringkasnya (TERBUKTI = disassembly statis;
**semua fitur BELUM tes perangkat** — HP belum root):

- BFBB: god (`SetInvincibility`, 12B unik), shiny/spatula/sock/nyawa,
  kill-all, unlock level/ability, fly (`SetMovementMode` Flying — perilaku
  terbang BFBB belum terbukti), ghost, kamera debug, slomo, ESP, teleport,
  Level Select — semua jalurnya terbukti ada.
- TCS: god (`bBlockAllDamage` +0x190, terbukti statis — perlu tes perangkat),
  kostum/ability, Doubloon (`CollectedCurrency` — enum `ECS_CurrencyType`
  belum dipetakan, type 0 diduga), fly (`SetMovementMode` + `UPL_FlyCheat`
  via `ExecuteCheat`), ghost (ProcessEvent), kamera debug, slomo, ESP
  (HP mentah +0x1DC terbukti; HP max belum dipetakan), teleport, Level
  Select + teleport ke awal level.
- Aimbot: EKSPERIMENTAL (dari data ESP → `SetControlRotation`), hanya via
  `cmd.json`, nonaktif di menu, belum terbukti.
- Attack range: PENDING RE — tidak diimplementasikan. Mission-state editing:
  PENDING RE — tidak diimplementasikan.
- `UCheatManager::Fly`/`Ghost`: STUB KOSONG — tidak dipakai. TCS +0x1E1
  (flag MATI) tidak dipakai. Engine `God()` TCS tidak dipakai (belum terbukti).

## 4. Masalah compile (yang sudah diperbaiki)

1. **Nama array pola bertabrakan** — generator awal memakai nama tanpa prefix
   (`SET_MOVEMENT_MODE_PAT` di kedua header) → 20 error redefinition.
   Perbaiki: generator di-patch (prefix `BFBB_`/`TCS_`), header di-regenerate.
2. **`staticclass_aactor` tidak unik** (raw=3, sampai 64B) — dihapus dari
   tabel; kelas AActor diturunkan dari rantai SuperStruct
   (`derive_aactor_class`).
3. **`StaticClass<T>` tidak unik** (raw 2–3, badan identik) — dipanggil via
   VA + verifikasi 32 byte eksak (`addr_verify.h`); 16 byte tidak cukup
   membedakan dua fungsi BFBB (baru beda di byte 16–23).
4. **Pola god TCS muncul 1x di BFBB** (bentuk `SetBit` generik) — deteksi
   profil HARUS dari package name, bukan pola god.
5. Dobby + ImGui FetchContent: tidak ada masalah (URL arsip terverifikasi
   200/302; ImGui v1.91.9b ada).

## 5. Verifikasi yang sudah dilakukan (2026-12-11)

- **Build native penuh BERHASIL** dengan NDK r27c clang++ (CMake langsung,
  bukan Gradle — SDK tidak ada di mesin ini): `libpayload.so` 4,4 MB
  (unstripped) / **1,0 MB setelah strip**, `libinjector.so` 41 KB,
  `libpayload_probe.so` 14 KB. **Nol warning** dari `payload.cpp` +
  `imgui_menu.cpp` (rebuild dengan filter warning).
- `libpayload.so`: ELF64 AArch64, DT_NEEDED hanya lib sistem
  (`liblog`, `libEGL`, `libGLESv3`, `libandroid`, `libm`, `libdl`, `libc`) —
  **tidak ada `libc++_shared.so`** (static-link STL terbukti).
- Cek statik: kurung seimbang (21 file); semua `R.id.*` di Java ada di
  layout (dan sebaliknya); class di manifest ada; tidak ada sisa HCR
  (package/`.so`/prefix JSON — hanya disebut di komentar dokumentasi);
  tidak ada alamat stub Fly/Ghost; tidak ada kode attack-range; tidak ada
  nama level karangan (input level default kosong).
- Pola: 32 BFBB + 35 TCS, semua UNIK (kecuali `staticclass_aactor` yang
  dihapus). Cross-check god: BFBB di TCS = 0, TCS di BFBB = 1 (lihat §4.4).

## 6. Yang BELUM terverifikasi

- **Full Gradle build** (APK) — Android SDK tidak ada di mesin ini
  (tidak ada `sdkmanager`, tidak ada `~/Android/sdk`). CI
  (`.github/workflows/android.yml`) adalah bukti build penuh — belum pernah
  jalan (proyek belum di-push; jangan push tanpa perintah user).
- **Kompilasi Java** — tidak bisa dicek lokal tanpa SDK (hanya cek kurung +
  `R.id` + bacaan manual). CI yang membuktikan.
- **Semua perilaku runtime** — HP belum root: inject, pattern-scan di
  memori game, hook `eglSwapBuffers`, input sentuh, semua toggle, ESP,
  aimbot, Level Select. Terutama: god TCS (`bBlockAllDamage`), fly BFBB,
  ESP (layout GUObjectArray + rantai kelas — validasi runtime di kode),
  `FName` ctor, `ClientTravel`/`OnlyLoadLevel`.
- **Package BFBB** `com.hg.bfbb` — dari riset web, perlu konfirmasi dari
  game terpasang (TCS `com.hg.cosmicshake` lebih pasti).
- **Versi minor UE** kedua game — belum diketahui (hanya dugaan).
- Z_Construct UFunction (`K2_GetActorLocation` BFBB 0x72aac0c / TCS
  0xca70d24, `SetActorEnableCollision` TCS 0xca7198c) dipanggil langsung dari
  VA dynsym **tanpa verifikasi byte** (tidak seperti StaticClass) — risiko
  kecil bila build game berbeda; payload memvalidasi hasil (`ptr_ok`) sebelum
  pakai. Bila Ghidra selesai, sebaiknya pola/byte-verify ditambahkan.
- Ukuran APK akhir belum diketahui (perkiraan: `.so` strip 1,0 MB +
  Dobby di dalam payload + Java/res → APK debug ~2–3 MB).

## 7. Performa — perkiraan footprint + yang dilakukan

Perkiraan footprint payload (saat jalan, di luar game):
- `.so` termuat: ~1,0 MB (strip) + ImGui internal (font atlas default
  ~1–2 MB saat menu pertama kali dibuka) + Dobby trampoline (KB-an).
- Heap runtime payload: **< 200 KB** (buffer statis: ESP 64 entri,
  `g_maps` 512 entri, JSON 1–2 KB, state). Tidak ada alokasi per frame
  dari kode payload (ImGui memakai pool internalnya sendiri).
- CPU: worker tick 100 ms; baca `cmd.json` tiap 0,5 dtk; ESP refresh 1 Hz
  (max 200.000 objek discan, berhenti di 64 musuh); status tiap 2 dtk.
  Render: menu hanya digambar saat terbuka; ESP hanya saat aktif (max 64
  kotak + label); tombol "SP" hanya saat menu tertutup.

Langkah yang diambil supaya ringan/tidak lag/tidak crash:
- Buffer statis di mana-mana (`shared_state.h`, `tmp[ESP_MAX]`,
  `g_maps[512]`, buffer JSON 1–2 KB); tanpa `std::string`/alokasi di loop.
- Tanpa log per frame (log hanya saat state berubah / init / error).
- Semua panggilan game di worker thread, tidak pernah di thread render.
- Semua hook/patch fail-safe: pola tidak cocok = fungsi "gagal", tidak
  dipanggil, dilaporkan di `status.json` (`pattern_gagal`).
- Semua pointer divalidasi (`addr_ok` + cache maps 2 dtk) sebelum deref;
  null (GameInstance belum ada, aktor belum spawn) ditangani tanpa crash.
- ESP: validasi layout runtime (header GUObjectArray + rantai kelas);
  gagal = ESP nonaktif, bukan crash.
- `-Os` + `-ffunction-sections`/`--gc-sections` (memangkas kode tak terpakai,
  mis. scanner memscan yang belum dihubungkan).

Yang TIDAK dilakukan demi performa:
- Tidak ada caching hasil `ProjectWorldToScreen` antar frame (ESP dihitung
  ulang 1 Hz — sengaja, supaya data segar).
- Tidak ada throttling render ImGui di luar "gambar hanya saat perlu"
  (ImGui tetap `NewFrame` tiap swap saat menu/ESP/fab aktif — overhead
  minimal saat hanya fab yang digambar).
- Tidak ada kompresi/optimasi ukuran APK khusus (di luar strip standar
  release + `-Os`).

## 8. Langkah selanjutnya

1. **Ghidra BFBB selesai → lipat hasilnya**, lalu TCS: offset
   `UWorld->Levels` / `ULevel->Actors` (jalur enumerasi ESP yang lebih
   cepat/aman), enum `ECS_CurrencyType`, `CheatClass` default, layout
   `FUObjectArray`, byte-verify untuk Z_Construct UFunction.
   (Daftar `EPINE_Level` BFBB sudah selesai dari `.so` — 57 nama di
   `payload/maps_bfbb.h` + `docs/MAP-LIST.md` (2026-12-12); daftar POI
   TCS dipastikan tidak ada di `.so`, lihat butir 2.)
2. **Daftar map lengkap dari `.pak`** (pak-unpacker) untuk Level Select —
   jangan mengarang nama. Terisi sebagian dari `.so` (2026-12-12): BFBB
   57 level enum sudah ada; yang masih butuh `.pak`: path `.umap`
   lengkap kedua game + nama titik travel/POI TCS
   (DataTable `FCS_TravelPointData`). TCS `maps_tcs.h` sengaja kosong
   sampai data itu ada (alternatif: enumerasi runtime aktor
   `ACS_TravelPoint`). Menu Level Select sudah terhubung ke daftar ini
   (2026-12-12): picker BFBB 57 nama dari `kBfbbLevels`, TCS tampil
   taksonomi travel + input manual; teks lama sudah diperbaiki.
3. **CI build** (push dulu bila user memerintahkan) → perbaiki bila gagal.
4. **Tes perangkat setelah HP root**: urutan yang disarankan — (a) inject +
   status pola, (b) menu tampil + sentuh, (c) god BFBB, (d) god TCS,
   (e) fly/ghost, (f) ESP, (g) Level Select, (h) aimbot eksperimental.
5. Bila ada pola yang gagal di build game user (game update): status
   melaporkan `pattern_gagal` — ekstrak ulang pola dari `libUE4.so` baru
   dengan `/tmp/extract_patterns.py` (atau minta user kirim `libUE4.so`).

## v1.2.0 (2026-12-14) — logo floating langsung, libUE4 120 dtk, inject antre

- Gejala dari log user (BFBB): `libUE4.so belum terdeteksi setelah 15 dtk`, lalu
  inject gagal `inject sudah berjalan`, logo/menu floating tidak muncul.
- Akar masalah: (1) tunggu libUE4 hanya 15 dtk di playGame dan 10 dtk di
  injectLocked, dan jalur game-sudah-jalan/auto-inject melewati tunggu itu;
  PID awal tidak di-resolve ulang. (2) `INJECT_LOCK` AtomicBoolean fail-fast:
  WatchService vs tombol Main berebut, yang kalah langsung gagal; WatchService
  menandai `lastPid` sebelum inject sehingga PID yang gagal tidak dicoba lagi.
  (3) Satu-satunya logo/menu adalah ImGui di dalam payload, jadi inject gagal =
  tidak ada apa pun yang tampil.
- Perbaikan: `FloatingLogoService` (overlay Android, logo SP draggable + panel,
  root-grant izin overlay + retry berkala) ditampilkan dari MainActivity
  onCreate/onResume/doPlay, WatchService saat game terdeteksi, dan awal
  playGame/inject. Tunggu libUE4 120 dtk di semua jalur + resolve PID ulang +
  `grep -F`. Inject memakai fair `ReentrantLock` (antre maks 240 dtk, status
  diperiksa ulang); WatchService retry maks 5x/PID jeda 15 dtk, `lastPid` hanya
  setelah payload terbukti jalan. Versi 1.2.0 (versionCode 4).

## v1.4.0 - fitur tidak bekerja (akar masalah)
- Base libUE4 sebelumnya awal segmen r-xp, bukan base modul, sehingga VA pattern/GUObjectArray/GWorld meleset. Sekarang base = min(start-offset); pattern scan hanya segmen teks.
- ProjectWorldToScreen pointer -> FVector by-value; FString ClientTravel char -> UTF-16.
- Fitur+ESP dari worker thread -> hook UObject::ProcessEvent, tick di game thread, fallback worker, reapply saat pawn/PC/world berganti.
- ESP std::vector<EspEntry>+Vector3 (pola bahan Kas), snapshot mutex, 100 ms, box head/foot.
- ImGui GLSL 300 es/100 runtime, hook InputConsumer (pola Kas)+dedupe, fallback dlopen libEGL.
- Referensi: video ImGui ESP auto-update, video external ImGui ESP/inject ptrace, bahan ImGui C++ Kas.
