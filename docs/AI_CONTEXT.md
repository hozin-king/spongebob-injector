# AI_CONTEXT — Hozin SpongeBob Mod

Konteks untuk sesi AI berikutnya yang mengerjakan proyek ini. Baca ini dulu
sebelum mengubah apa pun.

## Proyek

Root injector Android, SATU APK, DUA game (BFBB + Cosmic Shake), menu ImGui
in-game. Lokasi: `~/workspace/spongebob-injector/`. JANGAN push ke GitHub
tanpa perintah user. JANGAN ubah/jalankan file game. HP user belum root.

## Sumber kebenaran

- REA tahap 1: `~/workspace/spongebob-rea/REA-TAHAP1.md`
- REA tahap 2 (cara pemanggilan + tabel pola + koreksi): `~/workspace/spongebob-rea/REA-TAHAP2-CALL-METHOD.md` — patuhi semua koreksi di sana.
- Scaffolding HCR: `~/workspace/hcr-mod-study/SCAFFOLDING-UNTUK-SPONGEBOB.md`
  + sumber HCR di `~/workspace/hcr-mod-study/hozin-hcr-mod-main/`.
- Pola ImGui: `~/workspace/rea-dump-ritmz/REPORT.md` (hanya pola, bukan kode).
- `notes.md` (di root proyek ini) — keputusan, status, yang belum terverifikasi.

## Fakta kunci (jangan dilanggar)

- `UCheatManager::Fly`/`Ghost` STUB KOSONG di kedua game. Fly =
  `SetMovementMode(Flying=5)`; TCS tambahan `UPL_FlyCheat` via `ExecuteCheat`.
- TCS god = flag `bBlockAllDamage` +0x190 di DamageReceiverComponent.
  +0x1E1 adalah flag MATI — jangan dipakai. Engine `God()` TCS belum terbukti.
- Pola god BFBB muncul 1x di file TCS (dan sebaliknya 0x) — deteksi profil
  HARUS dari package name, bukan dari pola god.
- `StaticClass<T>` polanya TIDAK unik (badan identik antar instantiasi).
  Dipanggil via VA + verifikasi byte eksak 32B (`addr_verify.h`).
  `StaticClass<AActor>` juga tidak unik — kelas AActor diturunkan dari rantai
  SuperStruct (`derive_aactor_class` di `payload.cpp`).
- `AActor::GetActorLocation` native tidak diekspor (inlined) — pakai
  ProcessEvent + UFunction dari `Z_Construct_UFunction_AActor_K2_GetActorLocation`.
  Sama untuk TCS `SetActorEnableCollision` (ProcessEvent).
- Offset member (CheatManager/Pawn/dll.) ada di `game_profiles.h`; offset
  `UWorld->Levels` / `ULevel->Actors` BELUM dipetakan — ESP memakai
  GUObjectArray (layout konvensi UE 4.25–4.27, divalidasi runtime).
- Semua panggilan fungsi game HANYA di worker thread payload (0,5 dtk /
  100 ms tick). Thread render (hook `eglSwapBuffers`) hanya menggambar +
  mengubah flag/request di `shared_state.h`.
- `cmd.json` dibaca tiap 0,5 dtk; kunci yang tidak ada dipertahankan.
  File ditulis payload harus pre-created mode 666 (UID game tidak bisa
  membuat file baru di `/data/local/tmp`).
- Aimbot: eksperimental, hanya via `cmd.json` `aimbot_eksperimental`, menu
  menampilkannya nonaktif. Attack range: PENDING RE, tidak ada kode.
- Level Select: nama map TIDAK ada di `.so` — daftar lengkap dari `.pak`
  (pak-unpacker). Jangan mengarang nama level.

## Game

- BFBB: `com.hg.bfbb` (perlu konfirmasi dari game terpasang), libUE4.so
  144 MB, SHA-256 `9eabf74a…`, BuildID `26e14177`.
- TCS: `com.hg.cosmicshake`, libUE4.so 269 MB, SHA-256 `139b3261…`,
  BuildID `1d95e910`.
- Keduanya 64-bit ARM, stripped, UE4. Versi minor UE belum diketahui.

## Build

- AGP 8.5.2, compileSdk 34, NDK 25.2.9519653, CMake 3.22.1, arm64-v8a saja.
- FetchContent: Dobby commit `5dfc854` (+ 5 patch NDK, pola HCR) dan
  Dear ImGui **v1.91.9b** (pin).
- CI: `.github/workflows/android.yml` (debug APK). Build penuh belum pernah
  terbukti lokal (SDK tidak ada di mesin ini) — CI adalah buktinya.

## Yang masih terbuka (lihat notes.md)

1. Ghidra BFBB/TCS selesai → lipat hasil: offset `UWorld->Levels` /
   `ULevel->Actors`, daftar `EPINE_Level`, daftar POI TCS, enum
   `ECS_CurrencyType`, `CheatClass` default, `FUObjectArray` layout.
2. Daftar map lengkap dari `.pak` (pak-unpacker) untuk Level Select.
3. Tes perangkat setelah HP root: semua fitur, terutama god TCS,
   fly BFBB, ESP, aimbot, Level Select.
