#pragma once
#include <cstddef>

// Proses perintah "memscan" dari cmd.json. Format: "<seq>:<perintah>".
void scanner_handle_cmd(const char *memscan_val);

// Versi async (F9a): antre perintah untuk worker thread, tidak blokir.
// Dipanggil dari read_flags() payload tiap iterasi loop.
void scanner_handle_cmd_async(const char *memscan_val);

// Jumlah hasil aktif.
size_t scanner_count();

// Tulis alamat 8 hasil pertama ("0x..,0x..") ke buf. Return jumlah ditulis.
size_t scanner_sample(char *buf, size_t bufsz);

// Apakah ada hasil aktif yang bisa di-refine.
bool scanner_active();
