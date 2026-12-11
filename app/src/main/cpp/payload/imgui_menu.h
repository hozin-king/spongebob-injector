#pragma once
// Menu ImGui in-game — render lewat hook eglSwapBuffers di konteks GL game,
// input sentuh lewat hook AInputQueue_preDispatchEvent (libandroid.so).
// HANYA menggambar + mengubah flag/request di shared_state.h. TIDAK PERNAH
// memanggil fungsi game langsung (itu tugas worker thread payload.cpp).
//
// Pilihan show/hide (keputusan desain):
//  - Menu OTOMATIS tampil saat pertama kali payload termuat.
//  - Tombol melayang kecil "SP" (bisa di-drag) tampil saat menu disembunyikan;
//    ketuk untuk menampilkan lagi. Tidak butuh keyboard/mouse/overlay Android.
//  - Aplikasi juga bisa menampilkan lagi lewat cmd.json {"menu_visible":true}
//    (tombol "Main" saat game sudah jalan memakai jalur ini).
#include <stdint.h>

// game_id: 1=BFBB, 2=TCS (lihat game_profiles.h).
void imgui_menu_init(uintptr_t lib_base, int game_id);
// Apakah hook input sentuh berhasil (false = menu tampil tapi tidak bisa
// disentuh; toggle tetap bisa lewat aplikasi/cmd.json).
bool imgui_input_ok(void);
