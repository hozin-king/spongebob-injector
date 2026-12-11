package com.hozinking.spbobmod;

/**
 * Profil game SpongeBob — SATU APK, DUA profil.
 * Payload native memilih profil dari package proses (/proc/self/cmdline)
 * atau config target_package; sisi Java memakai profil yang sama untuk
 * tombol "Main", auto-inject, dan deteksi update.
 *
 * Package name: dari riset web — WAJIB dikonfirmasi dari game terpasang
 * (PackageManager) sebelum rilis; bila package berbeda, ubah di sini +
 * game_profiles.h (native) secara bersamaan.
 */
public final class GameProfile {
    private GameProfile() {}

    public static final class Profile {
        public final int id;            // 1=BFBB, 2=TCS (sama seperti native)
        public final String packageName;
        public final String label;
        public final String libName;    // lib UE4 di APK
        public final String libSha256;  // SHA-256 libUE4.so dari REA (prefix)

        Profile(int id, String packageName, String label,
                String libName, String libSha256) {
            this.id = id;
            this.packageName = packageName;
            this.label = label;
            this.libName = libName;
            this.libSha256 = libSha256;
        }
    }

    public static final Profile BFBB = new Profile(
            1, "com.hg.bfbb", "SpongeBob BFBB",
            "libUE4.so",
            "9eabf74a"); // 144 MB, BuildID 26e14177 (REA tahap 1)

    public static final Profile TCS = new Profile(
            2, "com.hg.cosmicshake", "SpongeBob Cosmic Shake",
            "libUE4.so",
            "139b3261"); // 269 MB, BuildID 1d95e910 (REA tahap 1)

    public static final Profile[] ALL = { BFBB, TCS };

    public static Profile forPackage(String pkg) {
        if (pkg == null) return null;
        for (Profile p : ALL) {
            if (p.packageName.equals(pkg)) return p;
        }
        return null;
    }
}
