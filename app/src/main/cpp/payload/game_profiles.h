#pragma once
// Profil per game — SATU APK, DUA profil. Payload memilih profil dari
// /proc/self/cmdline (package proses) atau dari spbob_mod_config.json
// yang ditulis aplikasi (target_package). Tidak ada offset hardcode yang
// dipakai tanpa verifikasi pola dulu: semua alamat fungsi dicari lewat
// pattern-scan (patterns_bfbb.h / patterns_tcs.h), dan semua offset member
// di bawah ini sudah dibuktikan dari disassembly (laporan tahap 2 §2-§5).
// Yang BELUM terbukti ditandai 0 / "BELUM DIPETAKAN" dan kodenya toleran
// (fitur terkait nonaktif, tidak crash).
//
// Sumber: ~/workspace/spongebob-rea/REA-TAHAP2-CALL-METHOD.md
//         ~/workspace/spongebob-rea/REA-TAHAP1.md
#include <stdint.h>
#include <stddef.h>
#include <string.h>

typedef enum { GAME_NONE = 0, GAME_BFBB = 1, GAME_TCS = 2 } GameId;

typedef struct {
    GameId id;
    const char *name;            // "bfbb" / "tcs"
    const char *label;           // nama tampil
    const char *package;         // package Android (BFBB: perlu konfirmasi dari game terpasang)
    const char *lib_name;        // "libUE4.so"
    const char *lib_sha256_prefix; // prefix SHA-256 libUE4.so yang dianalisis
    const char *lib_buildid_prefix;

    // ---- global & offset member (TERBUKTI, laporan tahap 2 §2-§3) ----
    uintptr_t gworld_va;         // GWorld (UWorld*)
    uintptr_t guobject_va;       // GUObjectArray (FUObjectArray) — cadangan enumerasi
    uintptr_t proc_event_va;     // UObject::ProcessEvent
    uintptr_t get_first_pc_va;   // UWorld::GetFirstPlayerController (dipakai via pola juga)
    int pc_cheat_manager_off;    // APlayerController -> CheatManager
    int pc_cheat_class_off;      // APlayerController -> CheatClass
    int pc_pawn_off;             // APlayerController -> Pawn
    int pc_spectator_off;        // APlayerController -> SpectatorPawn
    int world_game_instance_off; // UWorld -> GameInstance

    // ---- karakter / movement (TERBUKTI §9.1) ----
    int char_movement_off;       // ACharacter -> MovementComponent
    // ---- god mode ----
    int char_invincible_off;     // BFBB: APineappleCharacter IsInvincible (+0x7a0); TCS: tidak dipakai (-1)
    int dmg_recv_block_off;      // TCS: DamageReceiverComponent bBlockAllDamage (+0x190); BFBB: -1
    int dmg_recv_health_off;     // TCS: DamageReceiverComponent health float (+0x1DC); BFBB: -1
    int cm_debug_cam_off;        // CheatManager -> ADebugCameraController (+0x28, TERBUKTI §9.3)
    // ---- ESP / enumerasi (BELUM DIPETAKAN — lihat bawah) ----
    int world_levels_off;        // UWorld -> Levels TArray (0 = belum dipetakan)
    int level_actors_off;        // ULevel -> Actors TArray (0 = belum dipetakan)
    // ---- StaticClass (alamat fungsi, TERBUKTI dari dynsym) ----
    uintptr_t staticclass_character_va; // BFBB APineappleCharacter / TCS ACS_BasePlayerCharacter (dipakai bila ada)
    uintptr_t staticclass_enemy_va;     // BFBB APINE_BaseEnemy / TCS (0 bila tidak dipakai)
    uintptr_t staticclass_dmg_recv_va;  // TCS UCS_DamageReceiverComponent / BFBB 0
    uintptr_t staticclass_enemy_dmg_recv_va; // TCS UCS_EnemyDamageReceiverComponent / BFBB 0
} GameProfile;

// BFBB — libUE4.so 144 MB, BuildID 26e14177, SHA-256 9eabf74a...
// Package com.hg.bfbb (perlu konfirmasi dari game terpasang).
static const GameProfile PROFILE_BFBB = {
    .id = GAME_BFBB,
    .name = "bfbb",
    .label = "SpongeBob BFBB",
    .package = "com.hg.bfbb",
    .lib_name = "libUE4.so",
    .lib_sha256_prefix = "9eabf74a",
    .lib_buildid_prefix = "26e14177",
    .gworld_va = 0x8b7e1e8,
    .guobject_va = 0x8a55390,
    .proc_event_va = 0x584877c,
    .get_first_pc_va = 0x728c868,
    .pc_cheat_manager_off = 0x2D0,
    .pc_cheat_class_off = 0x2B8,
    .pc_pawn_off = 0x270,
    .pc_spectator_off = 0x570,
    .world_game_instance_off = 0x170,
    .char_movement_off = 0x2a8,
    .char_invincible_off = 0x7a0,
    .dmg_recv_block_off = -1,
    .dmg_recv_health_off = -1,
    .cm_debug_cam_off = 0x28,
    .world_levels_off = 0,      // BELUM DIPETAKAN (Ghidra) — ESP pakai GUObjectArray
    .level_actors_off = 0,      // BELUM DIPETAKAN (Ghidra)
    .staticclass_character_va = 0x5444980, // StaticClass<APineappleCharacter>
    .staticclass_enemy_va = 0x5368a18,     // StaticClass<APINE_BaseEnemy>
    .staticclass_dmg_recv_va = 0,
    .staticclass_enemy_dmg_recv_va = 0,
};

// TCS — libUE4.so 269 MB, BuildID 1d95e910, SHA-256 139b3261...
// Package com.hg.cosmicshake.
static const GameProfile PROFILE_TCS = {
    .id = GAME_TCS,
    .name = "tcs",
    .label = "SpongeBob Cosmic Shake",
    .package = "com.hg.cosmicshake",
    .lib_name = "libUE4.so",
    .lib_sha256_prefix = "139b3261",
    .lib_buildid_prefix = "1d95e910",
    .gworld_va = 0xebbf398,
    .guobject_va = 0xea468e8,
    .proc_event_va = 0xa33d1d4,
    .get_first_pc_va = 0xca4a458,
    .pc_cheat_manager_off = 0x2B8,
    .pc_cheat_class_off = 0x2A0,
    .pc_pawn_off = 0x258,
    .pc_spectator_off = 0x560,
    .world_game_instance_off = 0x180,
    .char_movement_off = 0x290,
    .char_invincible_off = -1,
    .dmg_recv_block_off = 0x190,   // bBlockAllDamage (TERBUKTI §5.2)
    .dmg_recv_health_off = 0x1DC,  // health float (TERBUKTI §5.2)
    .cm_debug_cam_off = 0x28,
    .world_levels_off = 0,      // BELUM DIPETAKAN (Ghidra) — ESP pakai GUObjectArray
    .level_actors_off = 0,      // BELUM DIPETAKAN (Ghidra)
    .staticclass_character_va = 0, // (ACS_BasePlayerCharacter StaticClass — cari bila perlu)
    .staticclass_enemy_va = 0,
    .staticclass_dmg_recv_va = 0x9ba61b8,      // StaticClass<UCS_DamageReceiverComponent>
    .staticclass_enemy_dmg_recv_va = 0x9bef464, // StaticClass<UCS_EnemyDamageReceiverComponent>
};

static inline const GameProfile *profile_for_package(const char *pkg) {
    if (!pkg) return NULL;
    if (strcmp(pkg, PROFILE_BFBB.package) == 0) return &PROFILE_BFBB;
    if (strcmp(pkg, PROFILE_TCS.package) == 0) return &PROFILE_TCS;
    return NULL;
}
