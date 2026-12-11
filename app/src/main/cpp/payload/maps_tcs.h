#pragma once
// Daftar level/travel TCS untuk Level Select (fitur Level Select injector).
//
// SITUASI JUJUR — TCS TIDAK punya satu daftar level di libUE4.so:
// - Tidak ada enum level seperti EPINE_Level BFBB, tidak ada nama level
//   "*_P", tidak ada path /Game/Maps/*, tidak ada path *.umap (0 hasil di
//   strings ASCII + UTF-16). Nama titik travel/level TCS hidup di DataTable
//   (FCS_TravelPointData / FCS_ResolvedTravelPointData) di dalam .pak, atau
//   sebagai aktor ACS_TravelPoint di level yang sedang dimuat.
// - Karena itu kTcsLevels SENGAJA KOSONG (0 entri). Jangan isi dengan nama
//   karangan. Isi daftarnya dari .pak (DataTable FCS_TravelPointData) atau
//   dari enumerasi runtime aktor ACS_TravelPoint di level aktif.
//
// YANG TERBUKTI ADA (taksonomi sistem travel, BUKAN nama level):
// - ECS_TravelPointType (5 nilai) — JENIS titik travel.
// - ECS_TravelEntryType (5 nilai) — JENIS entri travel.
// - ECS_TravelReason (Quicktravel, Undefined).
// - Mekanisme: UCS_TravelUtils::TeleportPlayerToLevelStart (0x98fd2b8),
//   ACS_TravelPoint::TeleportToTravelPoint (0x98fa990),
//   UCS_CheatManager::OnJumpToPoi (0x98ed608),
//   CS_UnlockAllTravelLocations.
// - Semua nama di bawah diverifikasi ada di binary mentah TCS (grep ulang).
#include <stddef.h>

// Nama level TCS yang terbukti: TIDAK ADA (lihat di atas).
static const char *kTcsLevels[] = {
    // (kosong — isi dari .pak atau enumerasi runtime ACS_TravelPoint)
};
static const size_t kTcsLevelsCount =
    sizeof(kTcsLevels) / sizeof(kTcsLevels[0]);  // 0

// Jenis titik travel (ECS_TravelPointType) — untuk filter/klasifikasi, BUKAN
// nama level yang bisa dipilih.
static const char *kTcsTravelPointTypes[] = {
    "BossCheckpoint",
    "DefaultStartPoint",
    "IgnoreCheckpointForSaveGame",
    "QuickTravelPoint",
    "ResetCheckpoint",
};
static const size_t kTcsTravelPointTypesCount =
    sizeof(kTcsTravelPointTypes) / sizeof(kTcsTravelPointTypes[0]);  // 5

// Jenis entri travel (ECS_TravelEntryType).
static const char *kTcsTravelEntryTypes[] = {
    "LevelSequence",
    "NPC",
    "NPCDialogue",
    "Unknown",
    "Video",
};
static const size_t kTcsTravelEntryTypesCount =
    sizeof(kTcsTravelEntryTypes) / sizeof(kTcsTravelEntryTypes[0]);  // 5
