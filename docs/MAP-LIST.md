# Daftar Map / Level untuk Level Select

Sumber data: `libUE4.so` kedua game (strings ASCII + UTF-16 + dynsym),
**bukan** `.pak`. File `.pak` lengkap (pakchunk13, 294 MB) hanya ada di HP
user, jadi cakupan daftar ini adalah "apa yang terbukti ada di `.so`".
Tidak ada satu pun nama karangan di dokumen ini.

## Ringkasan

| Game | Nama level terbukti | Nama travel/POI terbukti | Path `.umap` lengkap |
| --- | --- | --- | --- |
| BFBB | **57** (enum `EPINE_Level`) | — (sistem checkpoint: `APINE_CheckpointActor`, tanpa nama titik) | **tidak ada di `.so`** — butuh `.pak` |
| TCS | **0** (tidak ada daftar level di `.so`) | **0 nama titik** (hanya taksonomi jenis travel, 5+5 nilai) | **tidak ada di `.so`** — butuh `.pak` |

Bukti negatif (dicek 2026-12-12): **0** path `*.umap` dan **0** path
`/Game/Maps/*` di keempat file strings (ASCII + UTF-16, kedua game).
Path `/Game/...` yang ada hanya referensi aset Blueprint/Model
(mis. `/Game/Blueprints/LevelObjects/GooLagoon/...`,
`/Game/Models/Props/Levels/GooLagoon/Meshes`) — bukan map.

Header siap pakai: `app/src/main/cpp/payload/maps_bfbb.h` (57 nama),
`app/src/main/cpp/payload/maps_tcs.h` (kosong + taksonomi travel).

## BFBB — 57 level (enum `EPINE_Level`)

Sumber bukti: string `EPINE_Level::<Nama>` di `libUE4.so` BFBB —
57 nilai unik, **57/57 diverifikasi ulang dengan grep di binary mentah**.
Suffix `_P` = persistent level (nama package map di UE). Urutan di header =
urutan kemunculan di binary; di bawah ini dikelompokkan per area agar
mudah dibaca (jumlah per kelompok dalam kurung).

Sistem level game: `FPINE_WorldToLevelRow` (DataTable, isinya di `.pak`)
memetakan nama-nama ini ke `.umap`; ada juga
`UPINE_LevelInformation::GetLevelNameFromAbbreviation` dan
`FPINE_LevelInformationEntry` / `FPINE_PersistentLevelData`.
Checkpoint di dalam level: `APINE_CheckpointActor` (+
`UPINE_ResetPlayerComponent::ResetPlayerToCheckpoint`) — nama titik
checkpoint tidak ada di `.so`.

### Hub & lokasi tunggal (1 + 8)

- `BikiniBottom_P` — hub utama
- `SpongeBobHouse_P`, `PatrickHouse_P`, `SquidwardHouse_P`,
  `SandyHouse_P`, `KrustyKrab_P`, `ChumBucket_P`, `PoliceStation_P`,
  `Poseidome_01_P`

### Area besar (4 + 3 + 4 + 5 + 3 + 4 + 4 + 4 + 3 + 6 + 2 = 44)

- Jellyfish Fields (4): `JellyfishFields_01_P`, `JellyfishFields_02_P`,
  `JellyfishFields_03_P`, `JellyfishFields_04_P`
- Goo Lagoon (3): `GooLagoon_01_P`, `GooLagoon_02_P`, `GooLagoon_03_P`
- Kelp Forest (4): `KelpForest_01_P`, `KelpForest_02_P`,
  `KelpForest_03_P`, `KelpForest_04_P`
- Mermalair (5): `Mermalair_01_P`, `Mermalair_02_P`, `Mermalair_03_P`,
  `Mermalair_04_P`, `Mermalair_05_P`
- Rock Bottom (3): `RockBottom_01_P`, `RockBottom_02_P`, `RockBottom_03_P`
- Sand Mountain (4): `SandMountain_01_P`, `SandMountain_02_P`,
  `SandMountain_03_P`, `SandMountain_04_P`
- Downtown Bikini Bottom (4): `DownTownBikiniBottom_01_P`,
  `DownTownBikiniBottom_02_P`, `DownTownBikiniBottom_03_P`,
  `DownTownBikiniBottom_04_P`
- Dutchman Graveyard (4): `DutchmanGraveyard_01_P`,
  `DutchmanGraveyard_02_P`, `DutchmanGraveyard_03_P`,
  `DutchmanGraveyard_04_P`
- Chum Bucket Lab (3): `ChumBucketLab_01_P`, `ChumBucketLab_02_P`,
  `ChumBucketLab_03_P`
- SpongeBob Dream (6): `SpongeBobDream_01_P`, `SpongeBobDream_02_P`,
  `SpongeBobDream_03_P`, `SpongeBobDream_04_P`, `SpongeBobDream_05_P`,
  `SpongeBobDream_06_P`
- Lainnya (2): `IndustrialPark_01_P`, `SkatePark_01_P`

### Menu / cutscene / khusus (6)

- `MainMenu_P`, `IntroCutscene_P`, `ShowRoom_P`, `Theater_P`,
  `RestHome_P`, `SpecialEnding_KrustyKrab_P`

### Cara pakai (BFBB) — dan batasnya

- Jalur yang terbukti ada: `UCheatManager::OnlyLoadLevel(FName)`
  (BFBB `0x6af588c`), `UGameplayStatics::OpenLevel` (`0x6cbeed0`),
  `APlayerController::ClientTravel` (`0x6fadec0`).
- Di UE, nama persistent level = nama map, jadi 57 nama di atas adalah
  **kandidat FName** untuk `OnlyLoadLevel` / `ClientTravel`.
- **Belum terbukti di perangkat** apakah `OnlyLoadLevel` menerima persis
  nama ini (perlu tes perangkat). Path `.umap` lengkap
  (`/Game/Maps/...`) masih butuh `.pak` untuk kepastian penuh.
- `PINE_UnlockAllLevels` (`0x5309d00`) tetap jadi prasyarat yang masuk
  akal: buka semua level dulu, baru pilih.

## TCS — tidak ada daftar level di `.so`

Sumber bukti: pencarian di `libUE4.so` TCS (strings ASCII + UTF-16 +
dynsym). **Tidak ada** enum level, **tidak ada** nama level `*_P`,
**tidak ada** path map. Nama titik travel/level TCS hidup di DataTable
(`FCS_TravelPointData` / `FCS_ResolvedTravelPointData`) di dalam `.pak`,
atau sebagai aktor `ACS_TravelPoint` di level yang sedang dimuat.

### Yang terbukti ada (taksonomi + mekanisme, bukan nama)

- Jenis titik travel (`ECS_TravelPointType`, 5 nilai, terverifikasi di
  binary mentah): `BossCheckpoint`, `DefaultStartPoint`,
  `IgnoreCheckpointForSaveGame`, `QuickTravelPoint`, `ResetCheckpoint`.
- Jenis entri travel (`ECS_TravelEntryType`, 5 nilai): `LevelSequence`,
  `NPC`, `NPCDialogue`, `Unknown`, `Video`.
- Alasan travel (`ECS_TravelReason`): `Quicktravel`, `Undefined`.
- UI game: `ECS_PauseMenuState::QuickTravel`, `::WorldMap`;
  `UCS_WorldMapWidget`, `UCS_QuickTravelComponent`,
  `UCS_TriggerQuickTravelActorAction`, `CS_LevelTravelEntry`.
- Mekanisme (alamat di laporan tahap 2):
  `UCS_TravelUtils::TeleportPlayerToLevelStart` (`0x98fd2b8`),
  `ACS_TravelPoint::TeleportToTravelPoint` (`0x98fa990`),
  `UCS_CheatManager::OnJumpToPoi` (`0x98ed608`,
  param `FPL_POIInfo`), `CS_UnlockAllTravelLocations`.
- String peringatan engine yang mengonfirmasi sistem ini:
  "Boss Checkpoint is also setup to be Quick Travel Point. This might
  indicate wrong setup or confliction behavior with Saving & Loading!"
  dan "Travel aborted - new world is the same as current world".

### Yang TIDAK dimasukkan (sengaja)

- Nama boss/tema dunia (`Karate`, `Halloween`, `Prehistoric`, `Western`,
  `Jellyfish`) hanya muncul sebagai nama kelas (`ACS_BossKarate`,
  `ACS_BossHalloween`, `ACS_Boss_Prehistoric`, `ACS_WesternTrain`, ...).
  Itu **bukan** nama level — tidak dimasukkan sebagai daftar level.

### Cara mengisi daftar TCS (masih kosong)

1. **Dari `.pak`** (utama): baca DataTable `FCS_TravelPointData` —
   di situlah nama titik travel + level tujuannya. Butuh file `.pak`
   (hanya ada di HP user).
2. **Dari runtime** (alternatif, tanpa `.pak`): enumerasi aktor
   `ACS_TravelPoint` di level yang sedang dimuat lewat `GWorld`, lalu
   tawarkan sebagai target teleport. Ini perlu kode payload tambahan
   (di luar tugas daftar ini).

## Yang masih butuh `.pak` (kedua game)

- (a) Path `.umap` lengkap (`/Game/Maps/...`) untuk semua level —
  tidak ada di `.so` kedua game.
- (b) Nama titik travel/POI TCS + level tujuannya
  (DataTable `FCS_TravelPointData`).
- (c) Isi DataTable `FPINE_WorldToLevelRow` BFBB (pemetaan nama level →
  `.umap`, termasuk singkatan level untuk
  `GetLevelNameFromAbbreviation`).
- (d) Status misi per level (mission-state editing) — tetap PENDING RE,
  bukan bagian daftar ini.

## Verifikasi (2026-12-12)

- BFBB: 57 nama enum → 57 unik → 57/57 cocok saat grep ulang di binary
  mentah `libUE4.so` BFBB.
- TCS: 10 nama taksonomi (5 jenis titik + 5 jenis entri) → 10/10 cocok
  saat grep ulang di binary mentah `libUE4.so` TCS.
- `.umap` / `/Game/Maps/`: 0 hasil di keempat file strings.
- Header C++ `maps_bfbb.h` / `maps_tcs.h`: sintaks diperiksa dengan
  compiler (lihat `notes.md` §8) — jumlah entri dihitung ulang dari file
  hasil.
