#pragma once
// Struktur umum entri pola byte (dipakai patterns_bfbb.h / patterns_tcs.h).
// Satu entri = satu fungsi target di libUE4.so.
//   va     : alamat virtual file (basis 0); runtime = base libUE4.so + va.
//   pat    : byte pola (panjang len).
//   mask   : 0xFF = byte harus cocok; 0x00 = wildcard (instruksi PC-relative).
//   unique : true bila pola bermasker muncul tepat 1x di seluruh file game
//            yang dianalisis. Pola TIDAK unik TIDAK BOLEH dipakai untuk
//            hook/patch — payload melaporkannya "gagal" dan tidak berbuat apa-apa.
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *id;        // nama target, mis. "set_invincibility"
    uintptr_t va;          // alamat virtual file
    const unsigned char *pat;
    const unsigned char *mask;
    size_t len;
    int unique;            // 1 = unik terverifikasi, 0 = tidak unik
} SpPattern;
