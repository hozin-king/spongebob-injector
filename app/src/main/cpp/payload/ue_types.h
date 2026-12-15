#pragma once
// Tipe UE minimal + signature fungsi native yang dipanggil payload.
// Semua fungsi di sini adalah method C++ biasa (this di x0) — TERBUKTI dari
// disassembly (laporan tahap 2 §4): tidak ada yang memakai x1 sebagai FFrame,
// jadi panggil langsung aman. Fungsi exec (FFrame) TIDAK dipanggil langsung;
// yang exec hanya dipakai lewat ProcessEvent bila perlu (K2_GetActorLocation,
// SetActorEnableCollision TCS).
//
// Perhatian ABI AAPCS64: struct kecil (FVector/FRotator 12 byte) yang
// dilewat BY VALUE ditulis apa adanya di deklarasi — kompiler yang mengatur
// register (x1/x2). Jangan "mengakali" dengan pointer bila signature aslinya
// by value.
#include <stdint.h>

typedef struct { float x, y, z; } FVector;      // 12 byte
typedef struct { float x, y; } FVector2D;       // 8 byte
typedef struct { float pitch, yaw, roll; } FRotator; // 12 byte (Pitch,Yaw,Roll)
typedef struct { int32_t index, number; } FName; // 8 byte (Index, Number)
typedef struct { const char16_t *data; /* TCHAR UE4 Android = UTF-16 */ int32_t num, max; } FString; // 16 byte (Data, Num, Max)
typedef struct { uint32_t a, b, c, d; } FGuid;   // 16 byte

// UWorld::GetFirstPlayerController() — this = UWorld*
typedef void *(*GetFirstPlayerController_t)(void *world);
// APlayerController::EnableCheats() — this = PC; spawn CheatManager bila NULL
typedef void (*EnableCheats_t)(void *pc);
// --- BFBB UPINE_CheatManager (this = CheatManager) ---
typedef void (*AddItemAmount_t)(void *cm, int type, int amount); // type 1=spatula 2=shiny 3=sock
typedef void (*CheatInt_t)(void *cm, int value);                  // AddShiny/Spatula/Sock/Health
typedef void (*CheatVoid_t)(void *cm);                            // KillAllEnemies/UnlockAllLevels/AwardAllAbilities
typedef void (*SetMaxSpeed_t)(void *cm, float speed);             // (cadangan, belum ada tombol)
// --- karakter ---
typedef void (*SetInvincibility_t)(void *ch, bool inv);           // BFBB (this=karakter)
typedef void (*SetBit_t)(void *obj);                              // SetBit engine: mov w8,#1; strb [x0,#off]; ret
// --- movement / collision ---
typedef void (*SetMovementMode_t)(void *comp, int mode, unsigned char custom); // MOVE_Flying=5
typedef void (*SetActorEnableCollision_t)(void *actor, bool enable);           // BFBB native
// --- TCS ---
typedef void (*CollectedCurrency_t)(void *sys, int type, int amount);
typedef void *(*GetPersistenceSystem_t)(const void *ctx);
typedef void (*TeleportTo_t)(void *ch, const FVector *loc, const FRotator *rot, bool b1, bool b2);
// --- cheat umum ---
typedef void (*Slomo_t)(void *cm, float scale);                   // UCheatManager::Slomo
typedef void (*DebugCamera_t)(void *cm);                          // Toggle/Enable/DisableDebugCamera
// --- ESP / aimbot (native, TERBUKTI ada di dynsym) ---
// bool UGameplayStatics::ProjectWorldToScreen(PC, const FVector&, FVector2D&, bool)
typedef bool (*ProjectWorldToScreen_t)(void *pc, FVector world, FVector2D *screen, bool viewport_relative);
// bool AController::LineOfSightTo(const AActor*, FVector ViewPoint, bool) const
typedef bool (*LineOfSightTo_t)(const void *ctrl, const void *other, FVector viewpoint, bool alt);
// FRotator AController::GetControlRotation() const
typedef FRotator (*GetControlRotation_t)(const void *ctrl);
// void AController::SetControlRotation(const FRotator&)
typedef void (*SetControlRotation_t)(void *ctrl, const FRotator *rot);
// bool AActor::SetActorLocation(const FVector&, bool, FHitResult*, ETeleportType)
typedef bool (*SetActorLocation_t)(void *actor, const FVector *loc, bool sweep, void *hit, int teleport);
// void AActor::SetActorRotation(FRotator, ETeleportType)
typedef void (*SetActorRotation_t)(void *actor, FRotator rot, int teleport);
// UActorComponent* AActor::GetComponentByClass(TSubclassOf<UActorComponent>) const
typedef void *(*GetComponentByClass_t)(const void *actor, void *cls);
// UClass* StaticClass<T>() — fungsi tanpa argumen, kembalikan UClass*
typedef void *(*StaticClass_t)(void);
// void UObject::ProcessEvent(UObject*, UFunction*, void*)
typedef void (*ProcessEvent_t)(void *obj, void *func, void *parms);
// UFunction* Z_Construct_UFunction_...() — kembalikan objek UFunction (untuk ProcessEvent)
typedef void *(*ZConstructUFunction_t)(void);
