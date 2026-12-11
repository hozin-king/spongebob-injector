# ProGuard minimal — aplikasi tidak memakai refleksi/library yang butuh keep.
# Semua logika penting ada di native (C++), bukan di bytecode Java.
-keep class com.hozinking.spbobmod.** { *; }
