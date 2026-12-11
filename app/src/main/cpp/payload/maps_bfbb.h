#pragma once
// Daftar level BFBB untuk Level Select (fitur Level Select injector).
//
// Sumber: enum EPINE_Level di libUE4.so BFBB — 57 nilai, semuanya
// diverifikasi ada di binary mentah (grep ulang di libUE4.so, 57/57 cocok).
// Suffix "_P" = persistent level (nama package map di UE).
// Urutan array = urutan kemunculan string di binary (apa adanya).
//
// CATATAN JUJUR:
// - Nama-nama ini adalah identifier level milik game sendiri (dipakai sistem
//   FPINE_WorldToLevelRow / UPINE_LevelInformation::GetLevelNameFromAbbreviation
//   untuk memetakan ke .umap). Di UE, nama persistent level = nama map, jadi
//   nama-nama ini adalah kandidat FName untuk OnlyLoadLevel / ClientTravel.
// - BELUM TERBUKTI di perangkat apakah OnlyLoadLevel menerima persis nama ini
//   (perlu tes perangkat; dan path .umap lengkap /Game/Maps/... TIDAK ada di
//   .so — 0 hasil di strings ASCII + UTF-16 kedua game — jadi masih butuh
//   .pak untuk kepastian penuh).
// - Jangan tambah nama di luar daftar ini tanpa bukti di binary.
#include <stddef.h>

static const char *kBfbbLevels[] = {
    "RestHome_P",
    "BikiniBottom_P",
    "ChumBucketLab_01_P",
    "SpongeBobDream_04_P",
    "DutchmanGraveyard_02_P",
    "SandMountain_03_P",
    "RockBottom_03_P",
    "DownTownBikiniBottom_01_P",
    "IntroCutscene_P",
    "SpongeBobDream_03_P",
    "ChumBucketLab_03_P",
    "KelpForest_01_P",
    "Mermalair_02_P",
    "PatrickHouse_P",
    "PoliceStation_P",
    "DownTownBikiniBottom_03_P",
    "KelpForest_03_P",
    "ChumBucket_P",
    "IndustrialPark_01_P",
    "KrustyKrab_P",
    "Mermalair_03_P",
    "DutchmanGraveyard_01_P",
    "Poseidome_01_P",
    "SpongeBobDream_01_P",
    "MainMenu_P",
    "Mermalair_04_P",
    "SandyHouse_P",
    "SpongeBobDream_02_P",
    "JellyfishFields_01_P",
    "JellyfishFields_04_P",
    "SandMountain_01_P",
    "SandMountain_04_P",
    "KelpForest_04_P",
    "SpongeBobHouse_P",
    "JellyfishFields_03_P",
    "DownTownBikiniBottom_02_P",
    "Mermalair_05_P",
    "RockBottom_01_P",
    "SpongeBobDream_05_P",
    "SpongeBobDream_06_P",
    "ShowRoom_P",
    "GooLagoon_01_P",
    "GooLagoon_02_P",
    "RockBottom_02_P",
    "SandMountain_02_P",
    "ChumBucketLab_02_P",
    "DutchmanGraveyard_04_P",
    "KelpForest_02_P",
    "Theater_P",
    "GooLagoon_03_P",
    "SpecialEnding_KrustyKrab_P",
    "DownTownBikiniBottom_04_P",
    "JellyfishFields_02_P",
    "Mermalair_01_P",
    "SkatePark_01_P",
    "DutchmanGraveyard_03_P",
    "SquidwardHouse_P",
};
static const size_t kBfbbLevelsCount =
    sizeof(kBfbbLevels) / sizeof(kBfbbLevels[0]);  // 57
