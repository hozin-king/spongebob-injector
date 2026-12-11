# Matriks Fitur — Hozin SpongeBob Mod

Status bukti: **TERBUKTI** = terbukti dari disassembly `.so` (statis).
**BELUM TES PERANGKAT** = semua fitur, karena HP belum root — tidak ada satu
pun yang sudah jalan di perangkat. Jangan klaim berfungsi sebelum tes perangkat.

| Fitur | BFBB | Cosmic Shake | Keterangan |
|---|---|---|---|
| God Mode | TERBUKTI (`SetInvincibility`, 12B unik; `TakeDamage` baca flag yang sama) | TERBUKTI statis (`bBlockAllDamage` +0x190, `SetBit` 12B unik) — **perlu tes perangkat** | TCS: flag +0x1E1 adalah flag MATI — JANGAN dipakai. Engine `God()` TCS efektivitas belum terbukti, tidak dipakai. |
| Tambah Shiny | TERBUKTI (`PINE_AddShinyAmount` 0x53094c0) | — (bukan fitur game ini) | |
| Tambah Spatula | TERBUKTI (0x5309b30) | — | |
| Tambah Sock | TERBUKTI (0x5309b3c) | — | |
| Tambah Nyawa | TERBUKTI (`PINE_AddHealthAmount` 0x53097d4) | — | |
| Tambah Doubloon | — | TERBUKTI statis (`CollectedCurrency` 0x99c7bd4 via `GetPersistenceSystem`) — **enum `ECS_CurrencyType` belum dipetakan** (type 0 diduga Doubloon) | |
| Bunuh Semua Musuh | TERBUKTI (`PINE_KillAllEnemies` 0x530adf0) | — | |
| Buka Semua Level | TERBUKTI (`PINE_UnlockAllLevels` 0x5309d00) | — | |
| Buka Semua Ability | TERBUKTI (`PINE_AwardAllAbilities` 0x5308a08) | TERBUKTI (`CS_UnlockAllAbilities` 0x98edf30) | |
| Buka Semua Kostum | — | TERBUKTI (`CS_UnlockAllCostumes` 0x98edcd8) | |
| Fly (Terbang) | TERBUKTI jalurnya (`SetMovementMode` Flying=5, 0x6b21a10) — **perilaku terbang BFBB belum terbukti** (perlu tes perangkat) | TERBUKTI jalurnya (`SetMovementMode` 0x981cd00 + `UPL_FlyCheat::Execute` via `ExecuteCheat` 0x90e7190) | `UCheatManager::Fly` STUB KOSONG di kedua game — tidak dipakai. |
| Ghost / Noclip | TERBUKTI jalurnya (`SetActorEnableCollision(false)` 0x69a7058 + Flying) | TERBUKTI jalurnya (ProcessEvent `SetActorEnableCollision` + Flying) | Tanpa Flying, collision mati = jatuh menembus lantai. `UCheatManager::Ghost` STUB KOSONG — tidak dipakai. |
| Kamera Debug | TERBUKTI (`EnableDebugCamera` cukup untuk aktif; putar via drag 1 jari terbukti; gerak via SpectatorPawn) | TERBUKTI (sama; gerak joystick belum terbukti — pakai SpectatorPawn) | |
| Slomo | TERBUKTI (panggil `Slomo` saja; via `SetTimeDilation`) | TERBUKTI (sama) | |
| ESP Musuh | FEASIBLE (ProjectWorldToScreen + K2_GetActorLocation + LineOfSightTo + enumerasi GUObjectArray) — **layout GUObjectArray + offset rantai kelas BELUM terverifikasi** (validasi runtime; ESP nonaktif bila gagal) | FEASIBLE (sama; HP musuh via `DamageReceiverComponent+0x1DC` terbukti, tapi HP max belum dipetakan → fraksi HP tidak tampil, HP mentah tampil) | Kelas musuh BFBB: `APINE_BaseEnemy`. TCS: `UCS_EnemyDamageReceiverComponent`. |
| Aimbot | EKSPERIMENTAL (bukan fitur utama) — tidak ada AimAssist/AutoAim bawaan; dibangun dari enumerasi ESP → `SetControlRotation`. **Belum terbukti.** Nonaktif di menu. | EKSPERIMENTAL (sama; lebih berguna di TCS — ada serangan ranged/proyektil) | Nilai terbatas di game melee/platformer. |
| Teleport (koordinat) | TERBUKTI jalurnya (`TeleportTo` 0x981d858 TCS; BFBB `TeleportTo` via pola) | TERBUKTI jalurnya (`TeleportTo` 0x981d858) | `UCheatManager::Teleport` belum terverifikasi perilakunya — tidak ada tombol. |
| Level Select | TERBUKTI jalurnya (`OnlyLoadLevel` 0x6af588c, `OpenLevel` 0x6cbeed0, `ClientTravel` 0x6fadec0, `FName` ctor) | TERBUKTI jalurnya (`OnlyLoadLevel` 0xc1b7d40, `OpenLevel` 0xc3b0a44, `ClientTravel` 0xc72873c, `TeleportPlayerToLevelStart` 0x98fd2b8) | **Nama map TIDAK ada di .so** — daftar lengkap diisi dari `.pak` (pak-unpacker). Jangan mengarang nama. |
| Teleport ke POI / Travel | — | TERBUKTI jalurnya (`OnJumpToPoi` 0x98ed608 — butuh struct `FPL_POIInfo` yang valid; daftar POI belum ditemukan; `TeleportToTravelPoint` 0x98fa990 butuh instance TravelPoint) | Daftar POI lengkap: isi dari `.pak` / RE lanjutan. `CS_UnlockAllTravelLocations` bukan fungsi CheatManager — tidak ada tombol. |
| Attack range | **PENDING RE — tidak diimplementasikan** | **PENDING RE — tidak diimplementasikan** | Tidak ada satu nilai range (BFBB: struct parameter/data table; TCS: `FCS_EasyMeleeWeapon` + proyektil). Butuh RE kode hit-check. |
| Mission-state editing | **PENDING RE — tidak diimplementasikan** | **PENDING RE — tidak diimplementasikan** | Yang dijanjikan: Level Select + teleport ke titik misi, bukan editor status misi. |
