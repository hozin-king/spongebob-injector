# REA — SpongeBob BFBB (base.apk)

Tanggal analisis: 14 Des 2026 (WIB, sesuai konteks sesi)
Sumber: `~/workspace/spongebob-rea/extract/Spongebob bfbb.zip`
Hasil ekstrak: `~/workspace/spongebob-rea/bfbb/`
- `base.apk` — APK asli dari zip
- `unpacked/` — isi APK terurai (unzip)
- `jadx/` — hasil dekompilasi JADX (`sources/` + `resources/`)
- `analysis/` — string dump & ringkasan (`libUE4.strings.txt`, `libUE4.utf16.txt`, `summary.txt`, `save-classes.txt`, `modules.txt`)

> Catatan penting sejak awal: zip ini **hanya berisi `base.apk`**. Aset game (pak/OBB) **tidak ada** di dalamnya. Jadi dump ini lengkap untuk APK-nya, tetapi struktur aset cooked, isi pak, config `.ini` cooked, dan contoh save **tidak bisa dibuktikan dari berkas ini** — yang bisa dibuktikan adalah nama/ukuran OBB yang diharapkan aplikasi, jalur save dari string native, dan kelas save dari simbol. Lihat §6–§8.

---

## 1. Ringkasan eksekutif

| Item | Nilai | Bukti |
|---|---|---|
| Label aplikasi | `SpongeBob BFBB` | `aapt dump badging`, `res/values/strings.xml: app_name` |
| Package | `com.hg.bfbb` | AndroidManifest / aapt |
| versionName | `1.3.3` | AndroidManifest / aapt |
| versionCode | `53133` (`0xcf8d`) | AndroidManifest / aapt |
| Engine | **Unreal Engine 4.23.1** (bukan Unity, bukan IL2CPP) | meta-data `EngineVersion=4.23.1`, `libUE4.so`, `com.epicgames.ue4.GameActivity` |
| EngineBranch | `++Spongebob+main` | meta-data manifest |
| ProjectName | `Pineapple` | meta-data manifest; `assets/UE4CommandLine.txt` |
| ProjectVersion | `2010592` (`0x1eade0`) | meta-data manifest |
| BuildConfiguration | `Shipping` | meta-data manifest |
| CookedFlavors | `ASTC` | meta-data manifest; `supports-gl-texture GL_KHR_texture_compression_astc_ldr` |
| Arsitektur native | **arm64-v8a saja** (AArch64, ELF64 LE) | hanya `lib/arm64-v8a/*.so` (5 berkas) |
| minSdk / targetSdk / compileSdk | 26 / 36 / 36 (codename 16) | aapt |
| Data game di APK? | **Tidak** — `bPackageDataInsideApk=false`, `bHasOBBFiles=true`, `bVerifyOBBOnStartUp=true` | meta-data manifest |
| OBB yang diharapkan | `main.53133.com.hg.bfbb.obb` **2.145.519.951 byte** + `patch.53133.com.hg.bfbb.obb` **546.212.816 byte** | `jadx/sources/com/hg/bfbb/a.java` + penamaan di `L/d.java` |
| Save | UE4 SaveGame (`.sav`, magic `GVAS` ada di `libUE4.so` @`0x3a2dfb8`), kelas `UPINE_SaveGame`, manajer `UPINE_SaveManager`, plus Google Play cloud save | string ASCII+UTF-16 `libUE4.so` |
| IL2CPP / Unity metadata | **Tidak ada** — tidak ada `global-metadata.dat`, `libil2cpp.so`, `assets/bin/Data`, `sharedassets*`, `Assembly-CSharp*` | daftar isi APK (508 entri) |
| Il2CppDumper / Cpp2IL | **Tidak cocok / tidak dijalankan** — tidak ada metadata IL2CPP untuk didump | konsekuensi baris di atas |

Kesimpulan: ini port Android UE4.23.1 (Shipping, ASTC, Vulkan+OpenGL) dari proyek `Pineapple`, dibungkus ulang dengan target/compile SDK 36 dan Android Gradle Plugin 8.9.1 (lihat §3), dengan seluruh konten cooked berada di dua OBB eksternal total ±2,69 GB yang tidak ikut dalam zip.

---

## 2. Berkas sumber, hash, ukuran

Perintah:
```bash
sha256sum "Spongebob bfbb.zip" base.apk
md5sum base.apk
stat -c '%n %s bytes' base.apk "Spongebob bfbb.zip"
unzip -l "Spongebob bfbb.zip"
```

Hasil:
```text
Spongebob bfbb.zip   42.986.975 byte
  SHA-256 dc3b5d207645a931df8b6a135fe206a6c963ef3dedc7661cc87537594ae4ec32
  isi: 1 berkas — base.apk 149.060.336 byte (compressed 42.986.861, CRC32 0xdb46b405)

base.apk             149.060.336 byte
  SHA-256 e041c1862c991e28664005404c89b23ca563c0137cea15272cd56100713dce2b
  MD5     0adf3b5248ad91ba7ed2b0f281f6a9e9
  file: Android package (APK), with AndroidManifest.xml
```

Ekstrak:
```bash
mkdir -p ~/workspace/spongebob-rea/bfbb
cd ~/workspace/spongebob-rea/bfbb && unzip -o "../extract/Spongebob bfbb.zip"
mkdir -p unpacked && cd unpacked && unzip -o -q ../base.apk
```

Isi APK (Python `zipfile`, 508 entri, total uncompressed 150.605.269 byte, compressed 148.954.182 byte):

| Top-level | Jumlah | Ukuran uncompressed |
|---|---:|---:|
| `lib/` | 5 | 146.431.648 |
| `(root)` | 16 | 2.939.016 |
| `res/` | 449 | 1.143.001 |
| `META-INF/` | 37 | 91.431 |
| `assets/` | 1 | 173 |

Per ekstensi: `.so` 5 (146.431.648), `.dex` 1 (2.502.436), `.png` 293 (1.001.049), `.arsc` 1 (420.812), `.xml` 157 (156.752), sisanya `.sf/.mf/.rsa/.properties/.version/.txt/.textproto` kecil.

Berkas terbesar:
```text
144.357.432  lib/arm64-v8a/libUE4.so        (stored, method 0)
  2.502.436  classes.dex                    (deflate)
  1.014.704  lib/arm64-v8a/libc++_shared.so  (stored)
    985.368  lib/arm64-v8a/libOVRPlugin.so   (stored)
    420.812  resources.arsc                 (stored)
     47.560  lib/arm64-v8a/libvrapi.so
     26.584  lib/arm64-v8a/libvrintegrationloader.so
     14.800  AndroidManifest.xml
        173  assets/UE4CommandLine.txt       <- satu-satunya aset
```

Method ZIP: 299 stored (0), 209 deflate (8). Semua `.so` + `resources.arsc` stored (konsisten dengan `extractNativeLibs=false` — lib dimuat langsung dari APK). Timestamp ZIP: mayoritas `1981-01-01` (normalisasi build), `AndroidManifest.xml`/`stamp-cert-sha256` bertanggal 2026-03-18 di dalam zip (dicatat apa adanya, tidak ditafsirkan).

Hash berkas kunci:
```text
b75f4439af76a359c2d5dec4a3be947926a7a43bf09ed23ec3e5cebb9b369dad  classes.dex            2.502.436
984dbe4f12c1bda62e3a83917d18817628795f0fdfd0170541c286ee4cc92ea9  AndroidManifest.xml       14.800
7f6ec31c6ad64e1f7be608fe7256d51fff0b2ef29f43491f3a5c7a03bf91f335  resources.arsc           420.812
9eabf74a56d0447ce70dab69997388f0c285b73b3eed906b43afb0a10d8ac2ab  lib/arm64-v8a/libUE4.so 144.357.432
41447603146d9d2c88b70a053eca4f47a48d8018c1256ed5ac294ccd13e81396  lib/arm64-v8a/libc++_shared.so 1.014.704
7f7ff16405d9df1862948a88f4af8b1b75a0be7e3fcfd4b125fa09dc33613b6b  lib/arm64-v8a/libOVRPlugin.so    985.368
dcef963c673c8263c1c11b20c3c95580b7aa932bd962e3213e40ae439a1f1d29  lib/arm64-v8a/libvrapi.so         47.560
4ec0b54d43f791f2e2d66c6389fe57babe1663c5f95dd600d03a906a3d958d0a  lib/arm64-v8a/libvrintegrationloader.so 26.584
```

Tanda tangan (`apksigner verify --print-certs -v`, JDK 21):
```text
Verifies
v1 (JAR): false   v2: true   v3: true   v3.1: false   v4: false   SourceStamp: true
Signer #1 DN: CN=Android, OU=Android, O=Google Inc., L=Mountain View, ST=California, C=US
Signer #1 cert SHA-256: 62fee0a6defef14f7f28989ac6ad5583d8d2550062a3443bade2be14c6232be2
Signer #1 key: RSA 4096
Source Stamp cert SHA-256: 3257d599a49d2c961a471ca9843f59d341a405884583fc087df4237b733bbd6d
```
Sertifikat `CN=Android, O=Google Inc.` + `GOOGPLAY.SF/RSA` + `stamp-cert-sha256` = pola APK hasil distribusi Google Play (app signing by Google Play), bukan keystore developer asli. `META-INF/com/android/build/gradle/app-metadata.properties`: `androidGradlePluginVersion=8.9.1`.

---

## 3. Manifest

Perintah:
```bash
~/workspace/tools/android-sdk/build-tools/34.0.0/aapt dump badging base.apk
~/workspace/tools/android-sdk/build-tools/34.0.0/aapt dump xmltree base.apk AndroidManifest.xml
```

Fakta:
- `package=com.hg.bfbb`, `versionCode=53133`, `versionName=1.3.3`, `installLocation=preferExternal`
- `minSdk=26`, `targetSdk=36`, `compileSdk=36`
- Izin: `INTERNET`, `READ_EXTERNAL_STORAGE` (maxSdk 31), `ACCESS_NETWORK_STATE`, `WAKE_LOCK`, `com.android.vending.CHECK_LICENSE`, `ACCESS_WIFI_STATE`, `MODIFY_AUDIO_SETTINGS`, `VIBRATE`, `com.google.android.c2dm.permission.RECEIVE`
- Fitur: OpenGL ES `0x30001` (3.1) required, `GL_KHR_texture_compression_astc_ldr`, landscape, faketouch
- Application: `com.epicgames.ue4.GameApplication`, `extractNativeLibs=false`, `requestLegacyExternalStorage=true`, `hardwareAccelerated=true`, `appComponentFactory=androidx.core.app.CoreComponentFactory`, `pageSizeCompat=0x20`
- Activity utama (launcher): `com.epicgames.ue4.SplashActivity` → `com.epicgames.ue4.GameActivity` (`android.app.lib_name=UE4`, landscape, `launchMode=singleTask`-setara nilai 2)
- Activity/service khusus game: `com.hg.bfbb.DownloaderActivity`, `com.hg.bfbb.OBBDownloaderService`, `com.hg.bfbb.AlarmReceiver`
- Play Games: meta-data `com.google.android.gms.games.APP_ID=@string/app_id`; nilai dari `jadx/resources/res/values/strings.xml`: `app_id=528342408427`, `app_name=SpongeBob BFBB`
- Meta-data UE4 lengkap:
  - `EngineVersion=4.23.1`
  - `EngineBranch=++Spongebob+main`
  - `ProjectVersion=2010592`
  - `ProjectName=Pineapple`
  - `BuildConfiguration=Shipping`
  - `CookedFlavors=ASTC`
  - `bPackageDataInsideApk=false`
  - `bHasOBBFiles=true`
  - `bVerifyOBBOnStartUp=true`
  - `bUseExternalFilesDir=true`
  - `bSupportsVulkan=true`
  - `bValidateTextureFormats=true`, `bShouldHideUI=true`, `bAllowIMU=true`, `bUseDisplayCutout=false`, `bPublicLogFiles=false`, `DepthBufferPreference=0`

Satu-satunya aset:
```text
assets/UE4CommandLine.txt (173 byte):
../../../Pineapple/Pineapple.uproject   -Messaging -SessionId=7BF3B62F4FD9B0C904D7708129B24D4B -SessionOwner="vitalij.trinkenschuh" -SessionName="Spongebob Android Shipping"
```
Ini sisa command-line packaging UE4 (nama proyek `Pineapple`, sesi "Spongebob Android Shipping"); bukan config gameplay.

---

## 4. DEX / lapisan Java

Perintah:
```bash
export JAVA_HOME=$HOME/workspace/tools/jdk21
~/workspace/tools/jadx/bin/jadx --show-bad-code -d ~/workspace/spongebob-rea/bfbb/jadx base.apk
# hasil: 2112 kelas diproses, selesai dengan 6 error dekompilasi, exit 0
# jadx/sources: 2596 berkas .java (~15 MB); jadx/resources: ~144 MB (termasuk lib)
~/workspace/tools/android-sdk/build-tools/34.0.0/dexdump -f unpacked/classes.dex
```

Header DEX: magic `dex\n038`, `file_size=2.502.436`, `string_ids=16.758`, `type_ids=4.651`, `proto_ids=5.611`, `field_ids=9.261`, `method_ids=22.078`, `class_defs=3.550`. Satu `classes.dex` saja (tidak ada `classes2.dex`).

Komposisi paket hasil JADX (jumlah `.java`):
- `com/google/**`: 2.156 (Play Services / Play Games / vending expansion downloader — dominan)
- `androidx/**`: 162 (appcompat 1.0.0, core 1.2.0, lifecycle 2.0.0, fragment 1.0.0, dll. — versi lama, sesuai era UE4.23)
- `com/epicgames/ue4`: 35 (`GameActivity`, `SplashActivity`, `GameApplication`, `GooglePlayGamesWrapper`, `AudioDecoder`, `VideoDecoder`, `WebViewControl`, receiver baterai/headset/volume/notifikasi, dll.)
- `com/hg/bfbb`: 5 (`DownloaderActivity`, `OBBDownloaderService`, `AlarmReceiver`, `R`, `a` = tabel OBB)
- `com/oculus/**`: 5 (VR API Java)
- sisanya paket ter-obfuscate satu huruf (`A`–`z`, `p002a`…): library Google yang di-shrink/R8.

Play Services (dari `play-services-*.properties` di root APK): auth 20.7.0, auth-base 18.0.4, base/basement 18.0.1/18.2.0, drive 17.0.0, fido 20.0.1, **games-v2 19.0.0**, gcm/iid 17.0.0, stats 17.0.0, tasks 18.0.1, auth-api-phone 18.0.1.

Alur jalan (dari sumber JADX):
1. `SplashActivity` (launcher) membaca meta-data, lalu `Intent` ke `GameActivity`.
2. `GameActivity` static-init: `System.loadLibrary("UE4"); System.loadLibrary("c++_shared");`
3. `nativeSetGlobalActivity(..., getFilesDir(), getExternalFilesDir(null), OBBinAPK, packageResourcePath)` dan `nativeSetObbInfo(..., packageName, VersionCode, 0, ...)` menyerahkan jalur internal/eksternal + info OBB ke native.
4. Bila OBB belum ada/valid, `DownloaderActivity` (warisan Google vending expansion downloader) mengunduh lewat `OBBDownloaderService`; verifikasi ukuran + CRC32 tiap entri ZIP di dalam OBB (`LVLDL: CRC does not match for entry: ...`), lalu menulis berkas penanda berisi nama OBB + `lastModified`.

`GameActivity` mendeklarasikan ±35 method `native` (antara lain `nativeSetObbInfo`, `nativeSetObbFilePaths`, `nativeIsShippingBuild`, `nativeConsoleCommand`, `nativeSetConfigRulesVariables`, `nativeVirtualKeyboard*`, `nativeCrashContextSet*`). Di native, ekspor JNI yang cocok ada, mis. `Java_com_epicgames_ue4_GameActivity_nativeSetObbInfo` dan `JNI_OnLoad`.

Catatan obfuscation: nama kelas game di DEX utuh (`com.hg.bfbb.*`, `com.epicgames.ue4.*`), tetapi library Google/AndroidX sebagian ter-shrink. Logika game **tidak** di Java — Java hanya shell UE4 + downloader + Play Games.

---

## 5. Native libraries

Perintah:
```bash
file lib/arm64-v8a/*.so
readelf -h/-d/-S -W lib/arm64-v8a/libUE4.so
~/workspace/tools/radare2/bin/rabin2 -I lib/arm64-v8a/libUE4.so   # dan .so lain
strings -n 6 libUE4.so > analysis/libUE4.strings.txt        # 454.613 baris, ~31 MB
strings -e l -n 6 libUE4.so > analysis/libUE4.utf16.txt    # 30.348 baris (UTF-16LE, string FString UE)
```

Semua 5 `.so`: ELF64, little-endian, AArch64, `DYN`, stripped, PIC, NX, canary, full RELRO (rabin2).

| Lib | Ukuran | BuildID (sha1) | Peran / NEEDED |
|---|---:|---|---|
| `libUE4.so` | 144.357.432 | `26e1417796602d0381223078acfba4589036059a` | Engine + seluruh kode game C++ ter-link statis. NEEDED: `libGLESv2, libEGL, libandroid, libOpenSLES, libc, libdl, liblog, libm, libz, libOVRPlugin, libvrapi, libvrintegrationloader, libc++_shared`. SONAME `libUE4.so`. Entry `0x4cbdf60`. |
| `libc++_shared.so` | 1.014.704 | `25b13e08a3a359bf0ac835176dfbc89a7b30c1c4` | STL LLVM (NDK r23-era, clang 12.0.9) |
| `libOVRPlugin.so` | 985.368 | `4877b849b27b048305353adcf3ab7b6f1760b894` | Plugin Oculus VR UE4 (NEEDED `libvrapi`, `libvrintegrationloader`, GLESv3/EGL) |
| `libvrapi.so` | 47.560 | `b180eb4d8b7c6cb0dc5e62b68fd014bf0a8c2c27` | Oculus VrApi shim |
| `libvrintegrationloader.so` | 26.584 | `b32687aba3aab168ff1f7e336e7b0692aa3b81c1` | Loader integrasi VR |

`libUE4.so` detail:
- 26 section header; yang besar: `.text` `0x3524cb4` (±55,7 MB) @ VA `0x4cbdf60`, `.rodata` `0x7c0e5b` (±7,6 MB), `.dynstr` `0x1d20003` (±30,6 MB — nama simbol sangat banyak), `.dynsym` `0x8b4850`, `.rela.dyn` `0x10bad28`, `.data.rel.ro` `0x72a678`, `.eh_frame` `0x89b87c`, `.bss` `0x212810`.
- `readelf --dyn-syms` = **380.337 baris** — meski stripped dari `.symtab`, dynamic symbol table-nya tetap memuat nama C++ ter-mangle lengkap (pola UE4 Android Shipping: simbol ekspor tidak di-strip). Ini tambang utama REA: nama kelas/fungsi game terbaca tanpa decompiler.
- rabin2 compiler string campuran: clang 3.5/3.6/3.8 (objek lama), Android clang 12.0.9 (NDK r416183/r23) + LLD 12.0.9 untuk link akhir — konsisten dengan proyek UE4.23 lama yang di-relink dengan NDK lebih baru.
- Modul terdaftar (`IMPLEMENT_MODULE_*` di string): **173 modul**, termasuk `Pineapple` (modul game), `AndroidPlatformFeatures`, `GooglePlaySavedGame`, `CloudSavedGameCore`, `OnlineSubsystemGooglePlay`, `OculusHMD`, `OculusInput`, `VulkanRHI`, `OpenGLDrv`, `AndroidAudio/AudioMixerAndroid`, `AndroidMoviePlayer`, `AndroidDeviceProfileSelector(Runtime)`. Tidak ada Wwise/FMOD (`Wwise|AkAudio|FMOD` = 0 hit) — audio memakai jalur bawaan UE4/Android.
- Jalur sumber build bocor di string assert: `E:/Projects/SpongeBob/Engine/...` (250 string unik) dan `E:/Projects/SpongeBob/Pineapple/...` (mis. `Pineapple/Plugins/LoadingScreen/...`, `Pineapple/Source/Pineapple/Controllers/PINE_PlayerController.cpp`). Engine adalah fork/branch sendiri (`++Spongebob+main`), bukan vanilla 4.23.1 murni — tetapi versi yang dilaporkan manifest tetap 4.23.1.
- Kelas game berprefix `PINE_`/`APINE_`/`UPINE_`/`FPINE_`/`EPINE_`: 538 nama unik di string UTF-16 (daftar di `analysis/save-classes.txt`), mis. `APineappleCharacter`, `APINE_PlayerController`, `APINE_Collectible`, `APINE_SpikeTrap`, `UPINE_SaveManager`, `EPINE_PlayableCharacter`, `EPINE_Level`. Blueprint native-generated juga ada (`ABP_PineappleCharacter_C`, `UAnimBP_Patrick_C`, `UAnimBP_Sandy_C` — nativized Blueprint).
- Referensi aset `/Game/...` di UTF-16: 160 string unik — `Blueprints` 67, `Characters` 46, `UI` 34, `Models` 5, `Sounds` 2, `Dialogues` 2, lain-lain. Ini hanya referensi yang ter-hardcode di kode; daftar aset sebenarnya ada di pak OBB.

VR: keberadaan OVR/VrApi + `OculusHMD` adalah bawaan template/plugin UE4.23; manifest tidak mendeklarasikan mode VR (`com.samsung.android.vr.application.mode` tidak ada; kode `GameActivity` mengeceknya dan akan mencatat "No Oculus Mobile mode detected"). Jadi VR **tidak aktif** untuk build ponsel ini — lib-nya ikut ter-link saja.

---

## 6. Aset & OBB (yang tidak ada di APK)

Bukti negatif di APK (pencarian nama di 508 entri): tidak ada `.pak`, `.obb`, `.uasset`, `.umap`, `.ini`, `.sav`, `global-metadata.dat`, `libil2cpp.so`, `assets/bin/Data`, `sharedassets*`, `Assembly-CSharp*`. `assets/` hanya `UE4CommandLine.txt`. `res/` (449 berkas; ter-decode JADX jadi drawable/layout/values/anim/color standar AndroidX + ikon + layout downloader) adalah resource Android shell, bukan aset game.

Bukti positif OBB:
- Manifest: `bHasOBBFiles=true`, `bPackageDataInsideApk=false`, `bVerifyOBBOnStartUp=true`, `bUseExternalFilesDir=true`.
- `jadx/sources/com/hg/bfbb/a.java` (tabel expansion file):
  ```java
  public static final C0033a[] f5852a = {
      new C0033a(true,  "53133", 2145519951),   // main, 2.145.519.951 byte
      new C0033a(false, "53133",  546212816)};  // patch,  546.212.816 byte
  ```
- Penamaan di `jadx/sources/L/d.java`: `i()` membentuk `(main.|patch.) + versi + "." + packageName + ".obb"`; `k()` = `<externalStorage>/Android/obb/<package>/`, `l()` = `<externalStorage>/obb/<package>/` (jalur cadangan lama). Jadi berkas yang diharapkan:
  - `/storage/emulated/0/Android/obb/com.hg.bfbb/main.53133.com.hg.bfbb.obb` (2.145.519.951 byte)
  - `/storage/emulated/0/Android/obb/com.hg.bfbb/patch.53133.com.hg.bfbb.obb` (546.212.816 byte)
- Native juga mengenal pola yang sama: string UTF-16 `main.%d.%s.obb`, `patch.%d.%s.obb`, `/Android/obb/`, `Mounted OBB '%s'`, `Mounted Patch OBB in APK: %s`, `%sPaks/`, `pakchunk`, `Mounting pak file: %s`, `FPakPlatformFile` (150 hit ASCII), `FAES` (28 hit), `EncryptionKey` (108 hit), `signedpak`/`checkpak` (UTF-16). Artinya: OBB adalah kontainer ZIP (expansion file Google) yang di dalamnya berisi pak UE4 (`Pineapple/Content/Paks/*.pak` pola standar UE4 — nama persisnya **belum terbukti** tanpa OBB), dan engine mendukung pak terenkripsi/bertanda tangan. **Apakah pak BFBB ini benar-benar terenkripsi dan apa kuncinya: belum terbukti** — string kemampuan engine bukan bukti pemakaian; perlu OBB-nya.

Konsekuensi untuk REA lanjutan: tanpa kedua OBB (±2,69 GB) tidak bisa menginventarisasi `Content/Paks`, `.uasset/.umap`, `DefaultEngine.ini` cooked, lokalisasi, audio bank, atau shader library. Yang dibutuhkan untuk melengkapi dump: kedua berkas OBB di atas (ukuran persis sebagai cek), lalu buka sebagai ZIP → ekstrak `.pak` → daftar isi pak (UE4.23 pak v8-ish; verifikasi dari footer pak saat berkas ada).

---

## 7. Save & config (dari APK + string native)

Tidak ada contoh save/config di dalam APK. Yang terbukti dari kode/string:

### Save lokal
- Format UE4 SaveGame standar: string UTF-16 `%sSaveGames/%s.sav` dan `%s/%s.sav`; magic `GVAS` ditemukan sebagai byte di `libUE4.so` offset `0x3a2dfb8` (1 kemunculan). Jadi save adalah serialisasi `USaveGame` UE4 (header GVAS + properti ter-tag), bukan JSON/SQLite/PlayerPrefs.
- Kelas save game: `UPINE_SaveGame` (turunan `USaveGame`), `UPINE_SaveManager` (`SaveState`, `LoadState`, `SaveStateToSlot(FString)`, `LoadStateFromSlot`, `GetSave`, `GetRawSave`, `HasSave`, `QuerySaveGameStatus`, `QueueAutoSave`, `SaveStateWithIndicator`), `UPINE_SaveUtils`/`UPINE_SaveGameUtils`, `UPINE_AutoSaveComponent` (`OnPlayerDied`, `IgnoreNextAutoSave`), `UPINE_StatsSaveGameFile`, `UInputMappingSaveGame`, `PINE_SaveGameInfoData`, `PINE_ESaveGameStatus` (`EXISTS`/`NOT_FOUND`/`CORRUPTED`), `UPINE_SaveGameUpgradeDataAsset` + banyak `UPINE_SGUA_*` (upgrade/migrasi save antarversi, mis. `SGUA_BB_QuestSpatulas`, `SGUA_BB_PatrickSocksQuest`, `SGUA_MakeBossesReplayable`) — save punya versioning + migrasi, editor save harus menghormati itu.
- Lapisan platform: `FAndroidSaveGameSystem` (`SaveGame/LoadGame/DeleteGame/DoesSaveGameExist/EnumerateSaveGames/GetSaveGamePath`, varian `SaveNoCloud/LoadGameNoCloud`), `AndroidSaveGameSystem_Internal::GetSaveGameDir`. Jalur persis di perangkat **belum terbukti dari APK saja**; pola UE4.23 Android + `bUseExternalFilesDir=true` + `nativeSetGlobalActivity(filesDir, externalFilesDir, ...)` mengarah ke direktori eksternal aplikasi (`Android/data/com.hg.bfbb/files/UE4Game/Pineapple/Pineapple/Saved/SaveGames/*.sav` adalah pola standarnya) — **tandai sebagai dugaan pola standar, wajib diverifikasi dari perangkat/OBB**, bukan fakta dump ini. String pendukung: `UE4Game` (UTF-16 @`0x3a1cb52`), `Saved/`, `SaveGames`, dan di Java: `getExternalFilesDir(null) + "/UE4Game/" + project + "/UE4CommandLine.txt"`.
- Nama slot persis (argumen `SaveStateToSlot`) tidak ditemukan sebagai string polos yang meyakinkan di dump ini — kemungkinan di Blueprint/DataAsset di dalam pak. **Belum terbukti.**

### Cloud save
- `UGooglePlayCloudSaveGame`, modul `GooglePlaySavedGame` + `CloudSavedGameCore`, `GooglePlayGamesWrapper` (Java+JNI `nativeSnapshotOpenSuccess` dll.), `/Game/UI/Widgets/HG_CloudSaveWindowStates`, `ECloudSavedGamePolicy`, `CanSaveGameBeCloudSave`. Jadi ada sinkronisasi Google Play Games Saved Games (snapshot) di samping save lokal; konflik cloud ditangani engine (`OnCloudSaveGameConflictPrompt`).

### Config
- Tidak ada `.ini` di APK. String engine menunjukkan sistem config UE4 biasa: `%sDefault%s.ini`, `{PROJECT}{ED}{EF}Default{TYPE}.ini`, `Config/CoalescedSourceConfigs/`, `Deviceprofiles.ini`, `Scalability` (`GScalabilityIni`, `Scalability::LoadState/SaveState`), `AndroidDeviceProfileSelector`. Config cooked (`DefaultEngine.ini`, `DefaultGame.ini`, `AndroidEngine.ini`, dst.) berada di dalam pak OBB; config tersimpan pengguna (`Saved/Config/Android/*.ini` pola standar) dibuat saat runtime. Isi/nilai config apa pun **belum terbukti** tanpa OBB/perangkat.
- `configrules.bin.png` dirujuk Java (`/UE4Game/<project>/configrules.bin.png` di external storage) untuk dialog config-rules non-Shipping; di build Shipping jalur itu dilewati (`nativeIsShippingBuild()`).

---

## 8. Yang belum terbukti / butuh berkas lain

1. **Isi OBB/pak** — daftar aset, peta/level, Blueprint, audio, lokalisasi, shader: butuh `main.53133.com.hg.bfbb.obb` + `patch.53133.com.hg.bfbb.obb`.
2. **Enkripsi pak** — kemampuan ada di engine; pemakaian + kunci belum terbukti.
3. **Jalur & nama slot save persis di perangkat**, serta isi properti `UPINE_SaveGame` (field spatula/sock/shiny dll. hanya terlihat dari nama fungsi upgrade) — butuh contoh `.sav` dari perangkat dan/atau pak.
4. **Config cooked** — butuh OBB.
5. Fungsi native per-fungsi (decompile Ghidra/r2 `aaa` atas `.text` 55 MB) tidak dikerjakan di dump ini; simbol dinamis 380k sudah memberi peta nama. Itu langkah lanjutan bila perlu offset fungsi tertentu (mis. `UPINE_SaveManager::SaveStateToSlot`).

## 9. Perintah utama yang dipakai (reproduksi)

```bash
unzip -l "Spongebob bfbb.zip"
cd ~/workspace/spongebob-rea/bfbb && unzip -o "../extract/Spongebob bfbb.zip"
mkdir unpacked && cd unpacked && unzip -o -q ../base.apk && cd ..
sha256sum ../extract/"Spongebob bfbb.zip" base.apk unpacked/classes.dex unpacked/lib/arm64-v8a/*.so
~/workspace/tools/android-sdk/build-tools/34.0.0/aapt dump badging base.apk
~/workspace/tools/android-sdk/build-tools/34.0.0/aapt dump xmltree base.apk AndroidManifest.xml
export JAVA_HOME=$HOME/workspace/tools/jdk21; export PATH=$JAVA_HOME/bin:$PATH
~/workspace/tools/android-sdk/build-tools/34.0.0/apksigner verify --print-certs -v base.apk
~/workspace/tools/jadx/bin/jadx --show-bad-code -d jadx base.apk
file unpacked/lib/arm64-v8a/*.so
readelf -h -d -S -W unpacked/lib/arm64-v8a/libUE4.so
~/workspace/tools/radare2/bin/rabin2 -I unpacked/lib/arm64-v8a/libUE4.so
strings -n 6 unpacked/lib/arm64-v8a/libUE4.so > analysis/libUE4.strings.txt
strings -e l -n 6 unpacked/lib/arm64-v8a/libUE4.so > analysis/libUE4.utf16.txt
# inventaris ZIP/ekstensi/marker: python3 zipfile atas base.apk (508 entri)
```
GitHub connector tidak dipakai. Il2CppDumper/Cpp2IL tidak dijalankan karena bukan Unity/IL2CPP (tidak ada `global-metadata.dat`/`libil2cpp.so`).

## 10. Peta hasil dump

```text
~/workspace/spongebob-rea/
  REA-BFBB.md                 <- laporan ini
  extract/Spongebob bfbb.zip  <- sumber (tidak diubah)
  bfbb/
    base.apk                  <- 149.060.336 byte, SHA-256 e041c186...
    unpacked/                 <- isi APK (AndroidManifest.xml, classes.dex, lib/arm64-v8a/*.so, res/, assets/UE4CommandLine.txt, META-INF/)
    jadx/sources/             <- 2.596 .java (com/hg/bfbb, com/epicgames/ue4, com/google, androidx, com/oculus, obfuscated)
    jadx/resources/           <- manifest + res ter-decode + lib
    analysis/
      libUE4.strings.txt      <- 454.613 string ASCII
      libUE4.utf16.txt        <- 30.348 string UTF-16LE
      summary.txt             <- inventaris entri/ekstensi/marker
      save-classes.txt        <- nama PINE_/save dari UTF-16
      modules.txt             <- 173 modul IMPLEMENT_MODULE_*
```
