# REA — SpongeBob SquarePants: The Cosmic Shake (Android)

Tanggal analisis: 14 Des 2026. Sumber: `~/workspace/spongebob-rea/extract/Spongebob the cosmic shake.zip`
Ekstrak kerja: `~/workspace/spongebob-rea/cosmic/` (`split_config.arm64_v8a.apk` + `apk_unzip/`)
Alat: `unzip`, `aapt`/`apksigner` (build-tools 34.0.0), `readelf`, `strings` (ASCII + UTF-16LE), `llvm-objdump` (NDK r26d), `rabin2` 6.2.6, parser ELF Python sendiri. GitHub connector tidak dipakai.
`jadx` dan `Il2CppDumper` **tidak cocok/tidak dipakai**: tidak ada DEX dan bukan Unity/IL2CPP (lihat §3).

## 1. Isi arsip — HANYA split ABI, bukan APK utuh

Zip hanya berisi 1 berkas: `split_config.arm64_v8a.apk` (76.726.995 byte,
SHA-256 `3d692c18bd7afb0d93fe1f88ef5888cd837733685c241fa92d83188d61e1373c`).

Isi split (10 entri, total tak-terkompresi 271.465.154 byte):

| Berkas | Ukuran (byte) |
|---|---:|
| `AndroidManifest.xml` (binary XML) | 1.032 |
| `lib/arm64-v8a/libUE4.so` | 269.125.984 |
| `lib/arm64-v8a/libc++_shared.so` | 1.423.696 |
| `lib/arm64-v8a/libpairipcore.so` | 608.112 |
| `lib/arm64-v8a/libplaycore.so` | 297.040 |
| `lib/arm64-v8a/libtry-alloc-lib.so` | 5.824 |
| `stamp-cert-sha256` | 32 |
| `META-INF/BNDLTOOL.SF` / `.RSA` / `MANIFEST.MF` | 684 / 2.174 / 576 |

Konsekuensi: **tidak ada** `classes*.dex`, `assets/`, `res/`, `.pak`, `.obb`, atau
`global-metadata.dat` di bahan ini. Base APK + split aset (Play Asset Delivery/OBB)
tidak ikut, jadi struktur aset game dan versi tampilan (versionName) tidak bisa
dibuktikan dari bahan ini.

## 2. Identitas paket

`aapt dump badging` + `aapt dump xmltree`:

```
package: name='com.hg.cosmicshake' versionCode='60273' versionName='' split='config.arm64_v8a'
native-code: 'arm64-v8a'
manifest: splitTypes="base__abi", application hasCode=false, extractNativeLibs=true
meta-data com.android.vending.derived.apk.id = 3
```

- Package: **`com.hg.cosmicshake`** (`hg` = HandyGames, penerbit port mobile-nya).
- versionCode **60273**; versionName kosong di split ABI (normalnya ada di base APK — tidak tersedia).
- `hasCode=false`: split ini murni lib native, tanpa kode Java/Kotlin.
- Tanda tangan (`apksigner verify --print-certs`): skema v1+v2+v3 valid, 1 signer
  `CN=Android, OU=Android, O=Google Inc.` RSA-4096, cert SHA-256
  `a0beb0c627b886b14ada07563262d1c9ace6708bf9bf48806d944329d0acd173`;
  SourceStamp valid, stamp cert SHA-256
  `3257d599a49d2c961a471ca9843f59d341a405884583fc087df4237b733bbd6d`
  (sama persis dengan isi `stamp-cert-sha256`). Ini pola APK turunan Google Play
  (derived APK dari AAB, ditandatangani Play App Signing), bukan tanda tangan developer langsung.

## 3. Engine: Unreal Engine 4.27.2 (bukan Unity, bukan UE5)

Bukti berlapis dari `libUE4.so`:

1. Nama lib + 78 simbol JNI `Java_com_epicgames_ue4_GameActivity_*` dkk.
2. Disassembly `FGlobalEngineVersions::FGlobalEngineVersions` (`0xa0b5c9c`) memanggil
   `FEngineVersion(uint16, uint16, uint16, uint32, FString)` dengan argumen
   `w1=4, w2=0x1b=27, w3=2` → **UE 4.27.2**.
3. Simbol `GPackageFileUE4Version` di `0x6be6a70` bernilai **522**
   (`GPackageFileLicenseeUE4Version = 0`), konsisten dengan garis 4.27.
4. `BuildSettings::GetBuildVersion()` (`0x9e98080`) menunjuk string UTF-16 di
   `0x69af408`: **`++Spongebob2+main-CL-60273`** — changelist 60273 sama dengan
   versionCode, dan nama proyek internalnya `Spongebob2`.
5. String `CosmicShake-Android-Shipping.modules` → konfigurasi **Shipping** Android.
6. Fisika **PhysX** (`PhysXVehicles`, `PhysicsEngine/PhysScene_PhysX.cpp`) dan modul
   `GameplayCameras` — ciri UE4 (UE5 memakai Chaos, PhysX dicabut).
7. Path sumber bocor di string: `E:/Projects/SpongeBobCosmicShake/CosmicShake/Source/CosmicShake/...`
   dan `E:/Projects/SpongeBobCosmicShake/Engine/...` (engine ikut di dalam pohon proyek).

Tidak ada tanda Unity/IL2CPP sama sekali (tidak ada `libil2cpp.so`,
`global-metadata.dat`, `UnityPlayer`), jadi Il2CppDumper memang tidak relevan.

## 4. Arsitektur & lib native

Semua lib: ELF64, AArch64 (arm64-v8a), little-endian, stripped dari simbol lokal,
NX + full RELRO + stack canary (`rabin2 -I`).

| Lib | SHA-256 | Peran / dependensi |
|---|---|---|
| `libUE4.so` (269.125.984 B) | `139b326176c88610dbc6ab286e642061812c67d219363f258b23207de7a44bd0` | Engine + seluruh kode game monolitik. NEEDED: `libpairipcore.so`, `libplaycore.so`, `libc++_shared.so`, GLESv3/EGL/android/OpenSLES |
| `libc++_shared.so` (1.423.696 B) | `b5d97c38a728afe28d341cda3369f512d35eaf9c680c1b0563cd6a63e395230f` | Runtime C++ LLVM |
| `libpairipcore.so` (608.112 B) | `3e754ccba77c4dd2507e325f6e78b66b72ebbe615538409eaebb66b3eee82ba9` | PairIP (proteksi integritas Google Play); ekspor `ExecuteProgram`, `JNI_OnLoad` |
| `libplaycore.so` (297.040 B) | `930febad77c1810a73471296cdc10aacdc6860f2f0f841bf7bdc55e1dda46e0f` | Google Play Core (asset delivery/update/review); juga NEEDED `libpairipcore.so` |
| `libtry-alloc-lib.so` (5.824 B) | `aa3fa1095415524f38b8f78394acf881a969a1b98c48e5b1ce8aae72db1849f8` | Helper alokasi kecil bawaan UE4 Android |

Catatan proteksi: `libpairipcore.so` menjadi dependensi pertama `libUE4.so` dan
`.comment` libUE4 memuat clang 21.0.0/22.0.1 + LLD 21 (toolchain Google masa kini)
bercampur clang 6.0.2/9.0.8 lama, dan `.note.android.ident` menyebut NDK `r30`
(build 16248370, API 21). Ini konsisten dengan lib yang **ditulis ulang/di-relink
oleh PairIP** saat pemrosesan di Play, bukan hasil link asli developer (UE 4.27.2
aslinya era NDK r21–r23/clang 9–12). Implikasi praktis: patch biner libUE4 berisiko
ditolak pemeriksaan integritas PairIP saat runtime.

Meski `stripped`, `.dynsym` libUE4 sangat kaya: **618.879 entri** (`.dynstr` 53,4 MB,
`.text` 90,3 MB, `.rodata` 9,5 MB, `.data.rel.ro` 12,6 MB), ~607 ribu simbol mangled
C++ terbaca dari `strings`. Nama kelas/fungsi game bisa dipetakan hampir seperti
punya simbol penuh — modal besar untuk REA lanjutan (Ghidra/radare2).

## 5. Struktur kode game (dari simbol & string)

- 250 modul terdaftar (`IMPLEMENT_MODULE_*`), termasuk modul game `CosmicShake`
  (+ `CosmicShakeDeveloper`), plugin Purple Lamp (`PL_*`: `PL_SaveGame`, `PL_Camera`,
  `PL_Animation`, `PL_Balancing`, `PL_PhotoMode`, `PL_SpeechGraphics`,
  `PL_UserInterface`, `PL_Cheats`, dll.), plugin HandyGames
  (`HG_VirtualControllerHUD`, `HG_DynamicControlsSystem`), dan modul engine
  `GooglePAD`, `OnlineSubsystemGooglePlay`, `Niagara`, `GameplayAbilities`,
  `VulkanRHI`, `OpenGLDrv`, `PakFile`, `InstallBundleManager`, `ChunkDownloader`.
- Kelas UObject game: **1.322 kelas `UCS_*`** dan **327 kelas `UPL_*`** terdeteksi
  dari simbol `StaticClass<...>` (mis. `UCS_SaveGame`, `UCS_PersistenceSystem`,
  `UCS_AddCurrencyCheat`, `UCS_CurrencyCollectible`).
- Paket skrip `/Script/CosmicShake`, `/Script/PL_SaveGame`, `/Script/GooglePAD`, dll.
- Render: GLESv3 + VulkanRHI dua-duanya dikompilasi; audio OpenSLES + GoogleOboe.

## 6. Aset (tidak ada di bahan ini — jalur yang disiapkan engine)

Tidak ada `.pak`/`.utoc`/`.ucas`/OBB di split ini. Dari string libUE4:

- Format kontainer aset UE4: `*.pak`, `_P.pak` (patch pak), pola
  `{0}{1}/src/main/assets/{2}.pak`, variabel `GOBBMainFilePath/GOBBPatchFilePath/GOBBinAPK`.
- Modul **`GooglePAD`** (Play Asset Delivery) + `AssetPackManager_*` + `libplaycore.so`
  → aset besar hampir pasti dikirim sebagai asset pack Play (install-time/fast-follow),
  bukan di base APK. Ini kesimpulan dari kehadiran modul, **belum terbukti** tanpa
  base APK/asset pack-nya.
- Enkripsi pak: string AES/OpenSSL generik engine ada, tetapi tidak ditemukan bukti
  kunci enkripsi pak khusus proyek dari pemeriksaan string ini — status enkripsi
  `.pak` **belum bisa dipastikan** tanpa berkas pak-nya.

Untuk dump aset penuh dibutuhkan: base APK + asset pack (atau folder
`Android/obb/com.hg.cosmicshake/` / data PAD di perangkat).

## 7. Save & config

Tidak ada berkas save/config di dalam APK (wajar: dibuat saat runtime), tetapi
struktur save-nya terbaca jelas dari simbol:

- Sistem: plugin `PL_SaveGame` (`UPL_SaveGameSystem`, `UPL_SaveGame`,
  `UPL_ProjectSpecificSaveGameData`), kelas save game `UCS_SaveGame` dengan satu
  properti `PersistentPlayerData` bertipe struct `FCS_PersistentData`.
  `UPL_SaveGame` membawa `VersionNumber`, `FullVersionNumber`, `LastUpdate`,
  `bWasAutoSaved` (ada mekanisme upgrade save: `CS_SaveGameUa*`,
  `UpgradeSaveGameToLatestVersion`, status `CORRUPTED/EXISTS/NOT_FOUND`).
- Field `FCS_PersistentData` (dari simbol `NewProp_*`): `Doubloons`, `JellyBeans`,
  `MaxHealth`, `Tier`, `CurrentLevel`, `SavedLevel`, `CurrentCheckPoint`,
  `SavedCheckPoint`, `CurrentTravelCheckPoint`, `UnlockedTravelPoints`,
  `UnlockedAbilitiesFlags`, `OwnedCostumes`, `CostumeToApply`, `LevelsData`,
  `ObjectiveProgress`, `ConversationProgress`, `DialoguesStarted`,
  `AchievementProgressMap`, `AchievementCompleteTimeMap`, `Playtime`,
  `PlaythroughId`, `TravelLocationLevelName/Name/TargetName/Thumbnail`,
  `bIsPatrickVisible`, `PS4SaveIconPath`.
  → Mata uang yang bisa diedit kelak: **Doubloons** dan **JellyBeans**, plus
  `MaxHealth`, kostum, dan kemampuan terbuka.
- Format berkas: string UTF-16 `SaveGames`, `%s/%s.sav`, `Saved/`, `/Saved/Logs`
  → pola standar UE4 `Saved/SaveGames/<NamaSlot>.sav` (serialisasi biner UObject
  `USaveGame`, bukan JSON). Nama slot persisnya tidak terbaca dari string
  (ditentukan data aset/Blueprint di pak), begitu juga ada/tidaknya enkripsi save
  tambahan — **belum terbukti**.
- Jalur runtime yang diharapkan (pola baku UE4 Android, inferensi — bukan dari
  biner ini): `/storage/emulated/0/Android/data/com.hg.cosmicshake/files/UE4Game/CosmicShake/CosmicShake/Saved/SaveGames/*.sav`
  dan config di `.../Saved/Config/Android/` (`GameUserSettings.ini` dkk.; string
  `GameUserSettings`, `{PROJECT}/Config/Default{TYPE}.ini` ada di lib).
  Perlu sampel dari perangkat untuk memastikan.

## 8. Ringkasan & kekurangan bahan

| Aspek | Hasil |
|---|---|
| Package / versionCode | `com.hg.cosmicshake` / 60273 (versionName tidak ada di split) |
| Engine | Unreal Engine **4.27.2**, Shipping, proyek `Spongebob2`, CL-60273 |
| Arsitektur | arm64-v8a saja |
| Kode | Monolitik di `libUE4.so` 257 MB, 618.879 simbol dinamis; tanpa DEX |
| Proteksi | PairIP (`libpairipcore.so`) + tanda tangan Google Play |
| Aset | Tidak ikut; indikasi Play Asset Delivery (`GooglePAD` + Play Core) |
| Save | `PL_SaveGame`/`UCS_SaveGame`, biner `.sav`, field Doubloons/JellyBeans dll. |

Yang masih kurang untuk dump penuh: **base APK** (manifest utuh, DEX GameActivity,
versionName, `assets/UE4CommandLine.txt`) dan **asset pack/OBB** (`.pak`), serta
sampel save `.sav` dari perangkat untuk membuktikan jalur, nama slot, dan enkripsi.
