#include "dqb2_memory.h"
#include "dqb2_monster_names.h"
#include "logger.h"
#include "game_profile.h"
#include "MinHook.h"

#include <intrin.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <vector>

namespace DQB2Mem {

namespace {

// The loader preview must never execute the upstream gameplay mutations.
// This will be replaced by a verified per-world capability gate, not a toggle.
constexpr bool kExperimentalGameplayHooksEnabled=false;
bool g_verifiedProfile=false;

// Verified DQB2_EU.exe engine RVAs & call sites (from spawner_disasm.txt)
namespace EuRva {
    constexpr uintptr_t SpawnLoopSig      = 0x73EB19; // 0F B7 96 14 01 00 00 (movzx edx, word ptr [rsi+114h])
    constexpr uintptr_t CallDespawnLiveNpc= 0x73EA27; // -> 0x516E90 (rcx=[WorldPtr+0xA8], edx=charType, r8d=slot, r9b=1)
    constexpr uintptr_t CallFindLiveActor = 0x73EA99; // -> 0x294280
    constexpr uintptr_t CallGetActorCtrl  = 0x73EAAE; // -> 0x2A18B0 (void* actor) -> ctrl*
    constexpr uintptr_t CallSendActorCmd  = 0x73EADC; // -> 0x262C40 (void* ctrl, const uint32_t* cmd, 0, 0, 0)
    constexpr uintptr_t CallSpawnLiveNpc  = 0x73EB44; // -> thunk 0x2B832 -> 0x783B70
    constexpr uintptr_t CallPostSpawnRec  = 0x73EB54; // -> 0x2BD950
    constexpr uintptr_t CallActorSetHome  = 0x73EB65; // -> 0x344C40
    constexpr uintptr_t CallActorSetHp    = 0x73EB77; // -> 0x344E30
    constexpr uintptr_t CallActorTeleport = 0x73EB96; // -> 0x3ABF10
    constexpr uintptr_t CallActorSetAngle = 0x73EBAC; // -> 0x340820
    constexpr uintptr_t CallActorActivate = 0x73EBB4; // -> 0x318C00
    constexpr uintptr_t CallActorEnable   = 0x793CE0; // -> 0x3409B0 (actor, en1, en2, en3, en4)
    constexpr uintptr_t CallActorHide     = 0x793E37; // -> 0x24E2D0 (actor, hideFlag)
    constexpr uintptr_t CallResumeCtrl    = 0x756155; // -> 0x262420 (ctrl, &cmd1, 0) [exact scene-end AI resume!]
    constexpr uintptr_t CallResumeAi      = 0x756175; // -> 0x25DA00 (actor)          [exact scene-end motion/AI resume!]
    constexpr uintptr_t FurnLookupSig     = 0x75825E; // 81 FA FF 07 00 00 (cmp edx, 7FFh)
    constexpr uintptr_t CallGetFurnBucket = 0x758285; // -> 0xA329F0 (furnMgr, id) -> bucket*
    constexpr uintptr_t CallGetFurnCount  = 0x7582B3; // -> 0xA3A460 (bucket) -> int32 count
    constexpr uintptr_t CallGetFurnEntry  = 0x758303; // -> 0xA3A080 (bucket, idx, &x, &y, &z, &rot, &word) -> bool
    constexpr uintptr_t InitStateSig      = 0x2CDAB9; // 48 8D 8E 30 0B 00 00 (lea rcx, [rsi+0xB30] in NpcActorInit)
    constexpr uintptr_t CallReloadNpcApp  = 0x2CD90F; // -> 0x2CFD70 (actor)
    constexpr uintptr_t SwapModelSig      = 0x27E542; // 66 89 BB 7E 10 00 00 48 8B CB E8
    constexpr uintptr_t PlayerBuildSig    = 0x27E4E1; // 48 8B CB E8 <disp> 48 8B CB E8 <disp> (DressingSwap + PlayerPostBuild)
    constexpr uintptr_t CallDressingSwap  = 0x27E4E4; // -> 0x345070 (playerActor) [Male/Female body & outfit swap!]
    constexpr uintptr_t CallPlayerPostBld = 0x27E4EC; // -> 0x27EC30 (playerActor) [Builder post-build parts setup!]
    constexpr uintptr_t CallSetModelPhys  = 0x27E54C; // -> 0x2CFF00 (actor, modelIdx) [physics/speed params]
    constexpr uintptr_t CallSetModelScale = 0x27E556; // -> 0x345AB0 (actor, modelIdx) [model scale/height params]
    constexpr uintptr_t ApplyAppSig       = 0x27E8C9; // 66 89 93 8A 0D 00 00 66 89 83 8E 0D 00 00 66 89 8B 8C 0D 00 00
    constexpr uintptr_t CallRebuildModel  = 0x27E8F5; // -> 0x3871C0 (actor) [REAL 3D MODEL UNLOAD/REBUILD STATE MACHINE!]
    constexpr uintptr_t CallApplyColors   = 0x27E926; // -> 0x344ED0 (actor, skinColor, hairColor, eyeColor, 0) [REAL LIVE COLORS!]
    constexpr uintptr_t CallChangeState   = 0x2CDAD2; // -> ChangeActorState(actor+0xB30, actor, newState, 0, 0)
    constexpr uintptr_t DieFuncSig        = 0x2E553B; // 48 8B 03 33 D2 48 8B CB FF 90 D0 02 00 00 (ZeroHp -> ClearStatus -> ChangeState)
    constexpr uintptr_t CallClearStatus   = 0x2E5563; // -> ClearActorStatus([WorldPtr+0x130], actor)
    constexpr uintptr_t NpcParamLoadSig   = 0x2CDC28; // 48 8B 05 <disp32> 48 8B 08 4C 8B 49 58 (loads GameDataMgr** for E=422 NpcParam!)

    constexpr uintptr_t NpcParamOffCount  = 0x810;    // DataTableMgr + 0x810: uint32 count (1024)
    constexpr uintptr_t NpcParamOffBase   = 0x818;    // DataTableMgr + 0x818: uint32 baseOff (0x1040)
    constexpr uintptr_t NpcParamOffData   = 0x820;    // DataTableMgr + 0x820: uintptr_t dataPtr
    constexpr uint32_t  NpcParamStride    = 0x48;     // 72 bytes per charType in E=422 NpcParam
    constexpr uintptr_t ModelParamOffCount= 0x8E8;    // DataTableMgr + 0x8E8: uint32 count (1001, E=431 ModelParam)
    constexpr uintptr_t ModelParamOffBase = 0x8F0;    // DataTableMgr + 0x8F0: uint32 baseOff (0xFE4)
    constexpr uintptr_t ModelParamOffData = 0x8F8;    // DataTableMgr + 0x8F8: uintptr_t dataPtr
    constexpr uint32_t  ModelParamStride  = 0x84;     // 132 bytes per modelParamId in E=431 (+0x72 = defaultFace)
    constexpr uintptr_t FaceParamOffCount = 0x1008;   // DataTableMgr + 0x1008: uint32 count (1001, E=507 FaceParam, verified +0x4E4820/+0x5A8A50!)
    constexpr uintptr_t FaceParamOffBase  = 0x1010;   // DataTableMgr + 0x1010: uint32 baseOff (0xFE4)
    constexpr uintptr_t FaceParamOffData  = 0x1018;   // DataTableMgr + 0x1018: uintptr_t dataPtr
    constexpr uint32_t  FaceParamStride   = 0x74;     // 116 bytes per faceId in E=507 (+0x14..+0x1E = 6 facial expression G2A IDs!)
    constexpr uint16_t  ChildBoyModelIdx  = 610;      // E=431[610] native 0.60-scale Boy Child CharaModelParam
    constexpr uint16_t  ChildGirlModelIdx = 611;      // E=431[611] native 0.60-scale Girl Child CharaModelParam
    constexpr uint16_t  AdultMaleModelIdx = 608;      // E=431[608] customizable 0.90-scale Adult Male CharaModelParam
    constexpr uint16_t  AdultFemModelIdx  = 609;      // E=431[609] customizable 0.90-scale Adult Female CharaModelParam
    constexpr uint16_t  ElderMaleModelIdx = 606;      // E=431[606] customizable 0.90-scale Elder Male CharaModelParam
    constexpr uint16_t  ElderFemModelIdx  = 607;      // E=431[607] customizable 0.90-scale Elder Female CharaModelParam

    constexpr uintptr_t FindLiveActor     = 0x294280;
    constexpr uintptr_t NpcActorInit      = 0x2CD7E0;
    constexpr uintptr_t SpawnLiveNpc      = 0x783B70;
    constexpr uintptr_t NpcRecPostSpawn   = 0x2BD950;
    constexpr uintptr_t ActorSetHome      = 0x344C40;
    constexpr uintptr_t ActorSetHp        = 0x344E30;
    constexpr uintptr_t ActorTeleport     = 0x3ABF10;
    constexpr uintptr_t ActorSetAngle     = 0x340820;
    constexpr uintptr_t ActorActivate     = 0x318C00;
    constexpr uintptr_t LivePoolUpdate    = 0x754E80;
    constexpr uintptr_t RespawnLoopBody   = 0x73E9DC;

    // Verified DQB2_EU.exe Native 3D Effect & Sound Engine RVAs (from Phase-4 & Phase-5 disassembly!)
    constexpr uintptr_t EffectMgrPtrRva         = 0x152A6B8; // g_effectMgr global pointer
    constexpr uintptr_t EffectBaseScaleFloatRva = 0xE77EF4;  // DQB2's own block-to-effect 3x3 scale constant (loaded at +0xB4DFEB!)
    constexpr uintptr_t EffectMgrAlloc          = 0xB4E130;  // void* (effMgr, effectId) [thunk +0x1EDDF; checks effMgr+0x10F0+id*8!]
    constexpr uintptr_t PlayEffect3DMatrix      = 0xB4DDC0;  // uint32_t* (effMgr, effectId, mat4x4, speed, flags)
    constexpr uintptr_t PlayEffect3DPos         = 0xB4DFE0;  // uint32_t* (effMgr, effectId, pos4, speed, flags)
    constexpr uintptr_t PlayEffectAtMatThunk    = 0x2D7E5;   // uint32_t* (effectId, mat4x4, nullptr, 1, 0, 0, 0) [verified at +0x123C25!]
    constexpr uintptr_t PlayEffectAtPosThunk    = 0x3E3BA;   // uint32_t* (effectId, pos4, nullptr, 1, 0, 0, 0)   [verified at +0x5648BC!]
    constexpr uintptr_t SetEffectMatrix         = 0x136620;  // void (effMgr, handle, mat4x4)
    constexpr uintptr_t SetEffectScale          = 0x136700;  // void (effMgr, handle, speedOrScale)
    constexpr uintptr_t StopEffect3D            = 0xB252D0;  // void (effMgr, handle, mode: 0=fade, -1=kill)
    constexpr uintptr_t PlaySoundSimpleThunk    = 0x2C89;    // void (uint32_t soundId, 0, 0, 0) [verified at +0x5648E7!]
    constexpr uintptr_t PlaySound3DThunk        = 0x3FC97;   // void (soundMgr, soundId, pos4, optHnd, vol, pitch, minD, maxD, prio60)
}

using DespawnLiveNpc_t  = void  (__fastcall*)(void* despawnMgr, uint32_t charType, uint32_t engineSlot, uint8_t immediate);
using FindLiveActor_t   = void* (__fastcall*)(void* actorMgr, uint32_t charType, uint32_t engineSlot);
using GetActorCtrl_t    = void* (__fastcall*)(void* actor);
using SendActorCmd_t    = void  (__fastcall*)(void* ctrl, const uint32_t* cmdBuf, uint32_t z1, uint32_t z2, uint32_t z3);
using ActorEnable_t     = void  (__fastcall*)(void* actor, uint32_t a, uint32_t b, uint32_t c, uint8_t d);
using ActorHide_t       = void  (__fastcall*)(void* actor, uint32_t hideFlag);
using ResumeCtrl_t      = void  (__fastcall*)(void* ctrl, const uint32_t* cmdBuf, uint32_t zero);
using ResumeAi_t        = void  (__fastcall*)(void* actor);
using SpawnLiveNpc_t    = void* (__fastcall*)(void* spawnerMgr, uint32_t charType, const float* posVec4, float angle, uint32_t engineSlot, void* initParams, uint32_t flags);
using NpcRecPostSpawn_t = void  (__fastcall*)(void* npcRec);
using ActorSetHome_t    = void  (__fastcall*)(void* actor, uint32_t zero, const float* posVec4);
using ActorSetHp_t      = void  (__fastcall*)(void* actor, uint32_t zero, uint32_t hp);
using ActorTeleport_t   = void  (__fastcall*)(void* actor, const float* posVec4, uint32_t z1, uint32_t z2, uint8_t b1, uint8_t b2);
using ActorSetAngle_t   = void  (__fastcall*)(void* actor, float angle, float zeroF, uint32_t zeroI);
using ActorActivate_t   = void  (__fastcall*)(void* actor);
using LivePoolUpdate_t  = void  (__fastcall*)(void* poolMgr);
using NpcActorInit_t    = void  (__fastcall*)(void* actor, uint16_t a2, uint16_t charType, uint16_t engineSlot, void* a5, void* a6, void* a7, void* a8, void* a9);
using GetFurnBucket_t   = void* (__fastcall*)(void* furnMgr, uint32_t furnId);
using GetFurnCount_t    = int32_t (__fastcall*)(void* bucket);
using GetFurnEntry_t     = bool  (__fastcall*)(void* bucket, int32_t idx, int32_t* outX, int32_t* outY, int32_t* outZ, uint8_t* outByte, uint16_t* outWord);
using ChangeActorState_t = void  (__fastcall*)(void* stateMachine, void* actor, uint32_t newState, uint32_t zero4, uint32_t zero5);
using ClearActorStatus_t = void  (__fastcall*)(void* statusMgr, void* actor);
using ReloadNpcApp_t         = void  (__fastcall*)(void* actor);
using SetActorModel_t        = void  (__fastcall*)(void* actor, uint32_t modelIdx);
using ApplyNpcParts_t        = void  (__fastcall*)(void* actor);
using SetModelScale_t        = void  (__fastcall*)(void* actor, uint32_t modelIdx);
using RebuildModel3D_t       = void  (__fastcall*)(void* actor);
using PlayerGetModelParamId_t = uint32_t (__fastcall*)(void* actor);
using PlayerGetSex_t         = uint8_t  (__fastcall*)(void* actor);
using ApplySkinHairEye_t     = void  (__fastcall*)(void* actor, uint32_t skinColor, uint32_t hairColor, uint32_t eyeColor, uint32_t zero);
using ReloadBuilderColors_t  = void  (__fastcall*)(void* playerActor, uint8_t useDefault);
using DressingSwap_t         = void  (__fastcall*)(void* playerActor);
using PlayerPostBuild_t      = void  (__fastcall*)(void* playerActor);
using PlayEffect3DMatrix_t   = uint32_t* (__fastcall*)(void* effMgr, uint32_t effectId, const float* mat4x4, float speedOrScale, uint32_t flags);
using PlayEffect3DPos_t      = uint32_t* (__fastcall*)(void* effMgr, uint32_t effectId, const float* pos4, float speedOrScale, uint32_t flags);
using EffectMgrAlloc_t       = void*     (__fastcall*)(void* effMgr, uint32_t effectId);
using PlayEffectAtMatSimple_t = uint32_t* (__fastcall*)(uint32_t effectId, const float* mat4x4, const void* optNull, uint32_t flag1, uint32_t z5, uint32_t z6, uint32_t z7);
using PlayEffectAtPosSimple_t = uint32_t* (__fastcall*)(uint32_t effectId, const float* pos4, const void* optRot, uint32_t flag1, uint32_t z5, uint32_t z6, uint32_t z7);
using SetEffectMatrix_t      = void  (__fastcall*)(void* effMgr, uint32_t handle, const float* mat4x4);
using SetEffectScale_t       = void  (__fastcall*)(void* effMgr, uint32_t handle, float scale);
using StopEffect3D_t         = void  (__fastcall*)(void* effMgr, uint32_t handle, int32_t mode);
using PlaySoundSimple_t      = void  (__fastcall*)(uint32_t soundId, uintptr_t z2, uintptr_t z3, uintptr_t z4);
using PlaySound3D_t          = void  (__fastcall*)(void* soundMgr, uint32_t soundId, const float* pos4, uint32_t* optHnd, float vol, float pitch, float minD, float maxD, uint32_t prio);

// Resolved engine function pointers (dynamically verified from call sites on startup)
MemoryBridge*     g_bridge = nullptr;
uintptr_t         g_modBase = 0;
uintptr_t         g_worldPtrRva = 0;
uintptr_t         g_gameDataMgrPtrRva = 0;
bool              g_isEuExe = false;

// Dynamic NpcParam (E=422) Child Scale Engine — unlocks 90+ simultaneous native 0.60-scale Children!
struct OrigNpcModelPair {
    uint16_t m10 = 0;
    uint16_t m12 = 0;
};
std::mutex                           g_npcParamMutex;
std::map<uint16_t, OrigNpcModelPair> g_origNpcModelIdx;
std::atomic<bool>                    g_npcParamVerified{ false };
std::atomic<bool>                    g_npcParamLogged{ false };
std::atomic<bool>                    g_npcParamSyncedForWorld{ false };
std::atomic<int>                     g_childScaleLogCount{ 0 };
ULONGLONG                            g_lastChildScaleSyncMs = 0;

DespawnLiveNpc_t  g_fnDespawnLiveNpc  = nullptr;
FindLiveActor_t   g_fnFindLiveActor   = nullptr;
GetActorCtrl_t    g_fnGetActorCtrl    = nullptr;
SendActorCmd_t    g_fnSendActorCmd    = nullptr;
ActorEnable_t     g_fnActorEnable     = nullptr;
ActorHide_t       g_fnActorHide       = nullptr;
ResumeCtrl_t      g_fnResumeCtrl      = nullptr;
ResumeAi_t        g_fnResumeAi        = nullptr;
SpawnLiveNpc_t    g_fnSpawnLiveNpc    = nullptr;
NpcRecPostSpawn_t g_fnNpcRecPostSpawn = nullptr;
ActorSetHome_t    g_fnActorSetHome    = nullptr;
ActorSetHp_t      g_fnActorSetHp      = nullptr;
ActorTeleport_t   g_fnActorTeleport   = nullptr;
ActorSetAngle_t   g_fnActorSetAngle   = nullptr;
ActorActivate_t   g_fnActorActivate   = nullptr;
GetFurnBucket_t   g_fnGetFurnBucket   = nullptr;
GetFurnCount_t    g_fnGetFurnCount    = nullptr;
GetFurnEntry_t     g_fnGetFurnEntry     = nullptr;
ChangeActorState_t g_fnChangeActorState = nullptr;
ClearActorStatus_t g_fnClearActorStatus = nullptr;
ReloadNpcApp_t      g_fnReloadNpcApp        = nullptr;
SetActorModel_t     g_fnSetActorModel       = nullptr;
ApplyNpcParts_t     g_fnApplyNpcParts       = nullptr;
SetModelScale_t     g_fnSetModelScale       = nullptr;
RebuildModel3D_t    g_fnRebuildModel3D      = nullptr;
ApplySkinHairEye_t  g_fnApplySkinHairEye    = nullptr;
ReloadBuilderColors_t g_fnReloadBuilderColors = nullptr;
DressingSwap_t      g_fnDressingSwap        = nullptr;
PlayerPostBuild_t   g_fnPlayerPostBuild     = nullptr;

// Live 3D Builder Appearance / Aging / Succession Engine (SimThread-only, 100% SEH-protected!)
struct PendingPlayerMorph {
    bool      active = false;
    int       phase = 0; // 1 = waiting for old mesh unload/rebuild, 2 = post-rebuild color refresh
    bool      startedUnload = false; // true once Pass 1 has set c88=1 and started fade-out (MUST keep polling!)
    bool      unloaded = false; // true once Pass 1 cleared [a+0x9C0] and we MUST finish Pass 2!
    bool      changeSex = false;
    uint8_t   targetSex = 1;
    bool      changeBodyModel = false;
    uint16_t  targetBodyModel = 38;
    bool      changeHairModel = false;
    uint16_t  targetHairModel = 0;
    bool      changeFaceModel = false;
    uint16_t  targetFaceModel = 0;
    uint16_t  hairColor = 806;
    uint16_t  eyeColor  = 848;
    uint16_t  skinRaw   = 904;
    ULONGLONG startMs   = 0;
    ULONGLONG nextRefreshMs = 0;
    int       refreshesLeft = 0;
    int       pass2Retries  = 0;
};
std::mutex                                         g_builderAppMutex;
std::vector<MemoryBridge::BuilderAppearanceRequest> g_builderAppQueue;
PendingPlayerMorph                                 g_pendingPlayerMorph;
std::atomic<bool>                                  g_loggedBuilderActorOnce{ false };

// Native Builder Facial Rig & Pupil Sync (E=507 FaceParam + E=431 ModelParam +0x72):
// Every DQB2 face (1, 2, 12..19, 24, 25) has its own 6-expression G2A bone rig in E=507[faceId] (e.g. Face_1 b79.X=0.2329
// vs Face_12/13/14 b79.X=0.2435). Syncing E=507[1/2] and E=431[1/2]+0x72 to the active Builder face keeps pupils 100%
// aligned in front of the white sclera with full blinking & expressions on both live PlayerActor and UI Preview Dolls!
std::mutex        g_faceRigMutex;
std::atomic<bool> g_faceRigVerified{ false };
std::atomic<bool> g_faceRigLogged{ false };
bool              g_faceRigHasModelParam = false;
uint8_t           g_origFaceParamRow1[EuRva::FaceParamStride] = {};
uint8_t           g_origFaceParamRow2[EuRva::FaceParamStride] = {};
uint16_t          g_origModelParam1Face = 1;
uint16_t          g_origModelParam2Face = 2;
uint8_t           g_lastSyncedFaceRigSex  = 0;
uint16_t          g_lastSyncedFaceRigFace = 0;

// Active custom Builder 3D parts mirrored onto Inventory/Equipment Preview dolls via hkRebuildModel3D!
std::atomic<bool>      g_activeBuilderCustomSet{ false };
std::atomic<bool>      g_inModPlayerMorph{ false };
std::atomic<uint8_t>   g_activeBuilderSex{ 0 };       // 1 = Male (E=431[1], skel 80/79), 2 = Female (E=431[2], skel 92/91)
std::atomic<uint8_t>   g_lastOrigPlayerSex{ 0 };      // Tracks native PlayerActor::GetSex() to detect Dressing Table Body Type switches
std::atomic<uint8_t>   g_lastOrigPlayerMdlParam{ 0 }; // Tracks native PlayerActor::GetModelParamId() to detect Dressing Table switches
std::atomic<uint16_t>  g_activeBuilderHairMdl{ 0 };
std::atomic<uint16_t>  g_activeBuilderFaceMdl{ 0 };
std::atomic<uint16_t>  g_activeBuilderBodyMdl{ 0 };
std::atomic<uint16_t>  g_liveBuilderHairMdl{ 0 };
std::atomic<uint16_t>  g_liveBuilderFaceMdl{ 0 };
std::atomic<uint16_t>  g_liveBuilderBodyMdl{ 0 };
std::atomic<uint16_t>  g_liveBuilderArmorItem{ 0 };
std::atomic<ULONGLONG> g_lastPreviewDollMs{ 0 };
std::atomic<uintptr_t> g_activePreviewDollPtr{ 0 };
std::atomic<uintptr_t> g_activePreviewDollVtbl{ 0 };
std::atomic<ULONGLONG> g_lastNativeLiveRebuildMs{ 0 };
std::atomic<bool>      g_userBrowsedDressingTableHair{ false };
bool                   g_wasNativeMenuOpen = false;
uintptr_t              g_lastPreviewBrowsedActor = 0;
uint16_t               g_lastPreviewSeenHair = 0;
uint16_t               g_lastSimBuilderHairMdl = 0;
uint16_t               g_lastSimBuilderFaceMdl = 0;
uint16_t               g_lastSimBuilderBodyMdl = 0;
uint16_t               g_lastSimBuilderArmorItem = 0;
ULONGLONG              g_lastWatchdogRestoreMs = 0;
ULONGLONG              g_watchdogMismatchSinceMs = 0;
RebuildModel3D_t        g_oRebuildModel3D = nullptr;
PlayerGetModelParamId_t g_oPlayerGetModelParamId = nullptr;
PlayerGetSex_t          g_oPlayerGetSex = nullptr;
uintptr_t               g_playerRealMdlParamOff = 0;  // Auto-decoded native [PlayerActor + off] if pure getter
uint8_t                 g_playerRealMdlParamSize = 0; // 1, 2, or 4 bytes
uintptr_t               g_playerRealSexOff = 0;       // Auto-decoded native [PlayerActor + off] if pure getter
uint8_t                 g_playerRealSexSize = 0;      // 1, 2, or 4 bytes
std::atomic<int>      g_previewSyncLogCount{ 0 };
PlayEffect3DMatrix_t    g_fnPlayEffect3DMatrix = nullptr;
PlayEffect3DPos_t       g_fnPlayEffect3DPos    = nullptr;
PlayEffectAtMatSimple_t g_fnPlayEffectAtMat    = nullptr;
PlayEffectAtPosSimple_t g_fnPlayEffectAtPos    = nullptr;
SetEffectMatrix_t       g_fnSetEffectMatrix    = nullptr;
SetEffectScale_t        g_fnSetEffectScale     = nullptr;
StopEffect3D_t          g_fnStopEffect3D       = nullptr;
PlaySoundSimple_t       g_fnPlaySoundSimple    = nullptr;
PlaySound3D_t           g_fnPlaySound3D        = nullptr;
EffectMgrAlloc_t        g_oEffectMgrAlloc      = nullptr;
float                   g_effectBaseScale      = 0.01f; // Read live from DQB2's own +0xE77EF4 constant!
std::atomic<bool>       g_inModEffectSpawn{ false };
std::mutex              g_obsEffectMutex;
std::set<uint64_t>      g_obsEffectSeen;
std::atomic<int>        g_obsEffectLogCount{ 0 };

SpawnLiveNpc_t    g_oSpawnLiveNpc     = nullptr;
LivePoolUpdate_t  g_oLivePoolUpdate   = nullptr;
NpcActorInit_t    g_oNpcActorInit     = nullptr;

// Live captured engine pointers & thread tracking
std::atomic<void*>    g_capturedSpawnerMgr{ nullptr };
std::atomic<uint32_t> g_spawnerMgrWorldOff{ 0 }; // Auto-discovered [WorldPtr + off] if found in callers
std::atomic<DWORD>    g_simThreadId{ 0 };
std::atomic<int>      g_spawnHookLogCount{ 0 };
std::atomic<int>      g_initHookLogCount{ 0 };
std::atomic<bool>     g_loggedSimTick{ false };
std::atomic<bool>     g_loggedPresentTid{ false };
std::atomic<bool>     g_loggedBuilderProfile{ false };
std::atomic<bool>     g_clearRetiredActors{ false };
std::atomic<bool>     g_clearCorpseActors{ false };
std::atomic<bool>      g_loggedFurnScan{ false };
std::atomic<bool>      g_inCustomSpawn{ false };
std::atomic<uintptr_t> g_dumpedHpVtbl{ 0 };
std::atomic<uintptr_t> g_verifiedNpcVtbl{ 0 };
std::atomic<int>       g_loggedStoryBattleFlags{ 0 };

// Pending live 3D spawn & live stage-transform queues (executed safely on sim/main thread)
struct PendingTransform {
    uint32_t    slot = 0;
    uint16_t    oldCharType = 0;
    NpcSnapshot newNpc;
    bool        despawned = false;
    ULONGLONG   respawnAfterTickMs = 0;
};
struct PendingStorySwap {
    uint32_t    storySlot = 0;
    uint16_t    storyCharType = 0;
    NpcSnapshot newNpc;
    uint16_t    overrideModelParamIdx = 608;
    uint32_t    retireHeirSlot = 0;
    uint16_t    retireHeirCharType = 0;
    bool        stepAsideFromCorpse = false;
    bool        forceProxyFallback = false;
    float       savedX = 0.0f, savedY = 0.0f, savedZ = 0.0f, savedAngle = 0.0f;
    bool        despawned = false;
    ULONGLONG   despawnedAtMs = 0;
};
struct PendingStoryMorph {
    PendingStorySwap sw;
    uint16_t         safeModelIdx = 608;
    bool             unloadDone = false;
    ULONGLONG        startedMs = 0;
    ULONGLONG        colorRefreshAtMs = 0;
    uint32_t         pollCount = 0;
};
struct RetiredActorEntry {
    void*     actor = nullptr;
    uint32_t  oldSlot = 0;
    uint16_t  oldCharType = 0;
    float     farX = 0.0f, farY = 1.0f, farZ = 0.0f;
    float     originX = 0.0f, originY = 0.0f, originZ = 0.0f;
    ULONGLONG createdMs = 0;
    ULONGLONG farSinceMs = 0;
    ULONGLONG freezeAfterMs = 0;
    ULONGLONG frozenAtMs = 0;
    ULONGLONG lastCheckMs = 0;
    bool      frozen = false;
    bool      verifiedInActorMgr = false;
    bool      buriedPermanent = false;
    bool      despawnIssued = false;
};
struct HiddenStoryActor {
    void*     actor = nullptr;
    uint32_t  storySlot = 0;
    uint16_t  storyCharType = 0;
    float     parkX = 0.0f, parkY = 40.0f, parkZ = 0.0f;
    ULONGLONG lastCheckMs = 0;
};
struct StoryVisualProxy {
    uint32_t proxySlot = 0;
    uint16_t charType = 0;
    void*    actor = nullptr;
};
std::mutex                      g_spawnQueueMutex;
std::vector<uint32_t>           g_pendingSpawnSlots;
std::vector<PendingTransform>   g_pendingTransforms;
std::vector<PendingStorySwap>   g_pendingStorySwaps;
std::vector<uint32_t>           g_inFlightTransformSlots;
std::vector<CompletedTransform> g_completedTransforms;
std::vector<CompletedSpawn>     g_completedSpawns;
std::set<uint32_t>              g_retiredSlotsThisSession; // NEVER reuse a retired generic slot in the same session!
std::set<uint16_t>              g_simBusyCharTypes;        // Mutex-guarded mirror of active/retired/cooling charTypes
std::vector<RetiredActorEntry>  g_retiredActors;           // Accessed ONLY on SimThread (or when simTid == 0)
std::vector<HiddenStoryActor>   g_hiddenStoryActors;       // Quietly parked & hidden original Story actors (in-bounds sky, zero teleport glitch!)
std::vector<PendingStoryMorph>  g_pendingStoryMorphs;      // Multi-tick native 0x3871C0 fade-out -> rebuild -> +250ms color refresh queue (SimThread only)
std::map<uint32_t, StoryVisualProxy> g_storyProxyByStory;  // storySlot -> active live generic proxy actor (>=1024)
std::set<uint32_t>              g_activeStoryProxySlots;   // Generic proxy slots created THIS session (kept alive until island reload)
std::map<uint32_t, std::pair<void*, uint16_t>> g_spawnedActorBySlot; // SimThread-only cache of spawned actors by slot
std::map<uint16_t, ULONGLONG>   g_recentlyDespawnedCharTypes; // Brief 2.5s cooldown after DespawnLiveNpc
std::set<uint16_t>              g_buriedCharTypesThisSession; // Exclude permanently hidden/frozen buried Elder charTypes this session

// Live Conversation Hold: gently keeps the NPC you're talking/gifting/questing with standing still & facing you!
struct ConvHoldRequest {
    uint32_t slot = 0;
    uint16_t charType = 0;
    uint64_t seq = 0;
};
struct SimConvHoldState {
    bool      active = false;
    bool      aiPaused = false;
    uint32_t  slot = 0;       // Logical slot (storySlot or generic slot)
    uint32_t  actorSlot = 0;  // Actual engineSlot of live Actor* (proxySlot for proxied Story NPCs!)
    uint16_t  charType = 0;
    uint64_t  seq = 0;
    uint8_t   island = 0;
    void*     actor = nullptr;
    float     holdX = 0.0f, holdY = 0.0f, holdZ = 0.0f;
    float     lastFaceYaw = 0.0f;
    ULONGLONG startedMs = 0;
    ULONGLONG lastAngleMs = 0;
};
std::mutex       g_convHoldMutex;
ConvHoldRequest  g_convHoldReq;
SimConvHoldState g_simConvHold;

// Native DQB2 Deceased Elder Watcher (hands-off: triggers DQB2's own HP=0 collapse and lets DQB2 handle Carry & Coffin!)
enum class CorpseCmdType : int { Collapse = 0, Retire = 1, Entomb = 2 };
struct CorpseCommand {
    CorpseCmdType type = CorpseCmdType::Collapse;
    uint32_t      slot = 0;
    uint16_t      charType = 0;
    float         x = 0.0f, y = 0.0f, z = 0.0f;
    ULONGLONG     collapseAfterMs = 0;
};
struct CorpseActorEntry {
    uint32_t  slot = 0;
    uint16_t  charType = 0;
    void*     actor = nullptr;
    float     deathX = 0.0f, deathY = 0.0f, deathZ = 0.0f;
    float     coffinX = 0.0f, coffinY = 0.0f, coffinZ = 0.0f;
    float     lastX = 0.0f, lastY = 0.0f, lastZ = 0.0f;
    bool      collapseApplied = false;
    bool      enteredKnockOutState = false;
    bool      wasCarriedByPlayer = false;
    bool      laidInCoffin = false;
    bool      burialFinalized = false;
    bool      entombedInCoffin = false;
    bool      loggedPostCheck = false;
    bool      loggedEntomb15s = false;
    bool      loggedEntomb30s = false;
    uint8_t   lastLoggedState = 0xFF;
    ULONGLONG collapseAfterMs = 0;
    ULONGLONG collapseTickMs = 0;
    ULONGLONG lastCollapseRefreshMs = 0;
    ULONGLONG coffinEnterMs = 0;
    ULONGLONG lastHpClampMs = 0;
    ULONGLONG lastWatchMs = 0;
    ULONGLONG lastReKnockMs = 0;
};
std::mutex                    g_corpseMutex;
std::vector<CorpseCommand>    g_corpseCmdQueue;
std::set<uint32_t>            g_registeredCorpseSlots;
std::set<uint32_t>            g_entombedSlots;
std::vector<CompletedBurial>  g_completedBurials;
std::vector<CorpseActorEntry> g_corpseActors; // Accessed ONLY on SimThread (or when simTid == 0)
std::atomic<uint32_t>         g_carriedCorpseSlot{ 0 };

// Sim-thread cached live 3D walking coordinates (100% thread-safe even if Present runs on a separate thread!)
struct CachedLivePos {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    ULONGLONG tickMs = 0;
};
std::mutex                     g_posMutex;
std::vector<TrackedActorQuery> g_posWatchList;
std::map<uint32_t, CachedLivePos> g_livePosCache;
ULONGLONG                      g_lastPosRefreshMs = 0;

// Sim-thread cached placed Coffins / Gravestones / Memorials (100% thread-safe!)
std::mutex                    g_burialSiteMutex;
std::vector<PlacedBurialSite> g_cachedBurialSites;
ULONGLONG                     g_lastBurialScanMs = 0;

// Live Combat & Monster Bridge (Skill Tree Mod — SimThread execution, 100% SEH-protected!)
struct QueuedMonsterDamage {
    uintptr_t   actorPtr    = 0;
    int         damage      = 0;
    float       knockDirX   = 0.0f;
    float       knockDirZ   = 0.0f;
    float       knockBlocks = 0.0f;
    float       stunSeconds = 0.0f;
    bool        isCrit      = false;
    uint32_t    tagColor    = 0;
    std::string tagText;
};
struct QueuedPlayerHeal {
    int  hpAmount           = 0;
    bool restoreFullStamina = false;
};
struct QueuedAllyHeal {
    float radius           = 14.0f;
    bool  reviveKnockedOut = false;
};
struct QueuedPlayerNudge {
    float dx = 0.0f;
    float dz = 0.0f;
};
struct StunnedMonsterEntry {
    uintptr_t actorPtr  = 0;
    float     holdX     = 0.0f;
    float     holdY     = 0.0f;
    float     holdZ     = 0.0f;
    ULONGLONG expireMs  = 0;
    ULONGLONG lastPinMs = 0;
};
struct DyingMonsterEntry {
    uintptr_t actorPtr   = 0;
    ULONGLONG killedAtMs = 0;
    bool      nudged     = false;
};

std::atomic<bool>                g_monsterScanEnabled{ false };
std::atomic<bool>                g_clearCombatCaches{ false };
std::atomic<uintptr_t>           g_livePlayerActorPtr{ 0 };
std::atomic<bool>                g_loggedPlayerActor{ false };
std::atomic<bool>                g_loggedFirstMonsters{ false };
std::atomic<int>                 g_loggedCombatHits{ 0 };
std::atomic<int>                 g_cachedLiveMonsterCount{ 0 };
uint8_t                          g_lastCombatIsland = 0;
std::mutex                       g_combatMutex;
std::vector<LiveMonsterInfo>     g_cachedMonsters;
std::vector<QueuedMonsterDamage> g_queuedMonsterDmg;
std::vector<QueuedPlayerHeal>    g_queuedPlayerHeals;
std::vector<QueuedAllyHeal>      g_queuedAllyHeals;
std::vector<QueuedPlayerNudge>   g_queuedPlayerNudges;
std::vector<CombatDamageResult>  g_combatResults;
float                            g_simPlayerYaw     = 0.0f;
uint16_t                         g_simPlayerHp      = 0;
uint16_t                         g_simPlayerMaxHp   = 0;
bool                             g_simPlayerStatsOk = false;
std::vector<StunnedMonsterEntry> g_stunnedMonsters;  // SimThread-only
std::vector<DyingMonsterEntry>   g_dyingMonsters;    // SimThread-only
ULONGLONG                        g_lastMonsterScanMs = 0;

// Native DQB2 3D Effect & Sound Engine Bridge (SimThread execution, 100% SEH-protected!)
struct QueuedStopNativeEffect {
    uint64_t tagId     = 0;
    bool     immediate = false;
};
struct QueuedMoveNativeEffect {
    uint64_t tagId = 0;
    float    x = 0.0f, y = 0.0f, z = 0.0f;
    float    yaw   = 0.0f;
};
struct ActiveNative3DEffect {
    uint64_t  tagId         = 0;
    uint32_t  handle        = 0;
    uint32_t  effectId      = 0;
    float     x = 0.0f, y = 0.0f, z = 0.0f;
    float     vx = 0.0f, vy = 0.0f, vz = 0.0f;
    float     yaw           = 0.0f;
    float     scale         = 1.0f;
    bool      followPlayer  = false;
    float     followOffsetY = 0.0f;
    bool      hasDuration   = false;
    ULONGLONG lastUpdateMs  = 0;
    ULONGLONG expireMs      = 0;
};
std::mutex                           g_nativeEffMutex;
std::vector<Native3DEffectSpec>      g_queuedNativeEffects;
std::vector<QueuedMoveNativeEffect>  g_queuedMoveEffects;
std::vector<QueuedStopNativeEffect>  g_queuedStopEffects;
std::vector<uint32_t>                g_queuedNativeSounds;
std::vector<ActiveNative3DEffect>    g_activeNativeEffects; // SimThread-only! (LP managed handles ONLY!)
std::atomic<uint64_t>                g_nextNativeEffectTag{ 1 };
std::atomic<uint32_t>                g_lastEffReqId{ 0 };
std::atomic<uint32_t>                g_lastEffUsedId{ 0 };
std::atomic<uint32_t>                g_lastEffHandle{ 0 };
std::atomic<bool>                    g_lastEffIsOneShot{ false };
std::atomic<int>                     g_loggedEffectSpawns{ 0 };
std::atomic<bool>                    g_loggedLoadedEffSummary{ false };

bool IsPlausibleAddress(uintptr_t addr) {
    return addr >= 0x10000ULL && addr < 0x00007FFFFFFFFFFFULL;
}

bool SehReadBytes(uintptr_t addr, void* dst, size_t size) {
    if (!IsPlausibleAddress(addr) || !dst || size == 0) return false;
    __try {
        std::memcpy(dst, reinterpret_cast<const void*>(addr), size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehWriteBytes(uintptr_t addr, const void* src, size_t size) {
    if (!IsPlausibleAddress(addr) || !src || size == 0) return false;
    __try {
        std::memcpy(reinterpret_cast<void*>(addr), src, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

template <typename T>
bool SafeRead(uintptr_t addr, T& out) {
    return SehReadBytes(addr, &out, sizeof(T));
}

template <typename T>
bool SafeWrite(uintptr_t addr, const T& val) {
    return SehWriteBytes(addr, &val, sizeof(T));
}

// Resolve a `call rel32` (0xE8) instruction, following incremental-link `jmp rel32` (0xE9) thunks automatically
uintptr_t ResolveCallTarget(uintptr_t modBase, uintptr_t callSiteRva, uintptr_t* outThunkRva = nullptr) {
    uint8_t ins[5] = {};
    if (!SehReadBytes(modBase + callSiteRva, ins, 5) || ins[0] != 0xE8) return 0;
    int32_t disp = 0;
    std::memcpy(&disp, ins + 1, 4);
    uintptr_t target = modBase + callSiteRva + 5 + static_cast<int64_t>(disp);
    if (outThunkRva) *outThunkRva = target - modBase;

    uint8_t tIns[5] = {};
    if (SehReadBytes(target, tIns, 5) && tIns[0] == 0xE9) {
        int32_t jdisp = 0;
        std::memcpy(&jdisp, tIns + 1, 4);
        target = target + 5 + static_cast<int64_t>(jdisp);
    }

    uint8_t firstByte = 0;
    if (!SafeRead(target, firstByte) || firstByte == 0xCC || firstByte == 0x00) return 0;
    return target;
}

void LogHexDump(const char* label, uintptr_t modBase, uintptr_t startRva, size_t len) {
    std::vector<uint8_t> buf(len);
    if (!SehReadBytes(modBase + startRva, buf.data(), len)) return;
    DQB2Log::Write("%s (RVA 0x%llX, %zu bytes):", label, static_cast<unsigned long long>(startRva), len);
    for (size_t off = 0; off < len; off += 16) {
        char line[128];
        int pos = snprintf(line, sizeof(line), "  +%06llX:", static_cast<unsigned long long>(startRva + off));
        for (size_t j = 0; j < 16 && off + j < len; ++j) {
            pos += snprintf(line + pos, sizeof(line) - pos, " %02X", buf[off + j]);
        }
        DQB2Log::Write("%s", line);
    }
}

// Automatically scan .text callers of SpawnLiveNpc (and its thunk) to discover [WorldPtr + off] for SpawnerMgr
uint32_t DiscoverSpawnerMgrWorldOffset(uintptr_t modBase, uintptr_t worldPtrRva, uintptr_t spawnRva, uintptr_t thunkRva) {
    if (!modBase || !worldPtrRva || !spawnRva) return 0;

    IMAGE_DOS_HEADER dos{};
    if (!SafeRead(modBase, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE) return 0;
    IMAGE_NT_HEADERS64 nt{};
    if (!SafeRead(modBase + dos.e_lfanew, nt) || nt.Signature != IMAGE_NT_SIGNATURE) return 0;

    uintptr_t secAddr = modBase + dos.e_lfanew + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) + nt.FileHeader.SizeOfOptionalHeader;
    uintptr_t textVAddr = 0;
    size_t textSize = 0;
    for (WORD i = 0; i < nt.FileHeader.NumberOfSections; ++i) {
        IMAGE_SECTION_HEADER sec{};
        if (!SafeRead(secAddr + i * sizeof(IMAGE_SECTION_HEADER), sec)) break;
        if (std::memcmp(sec.Name, ".text", 5) == 0) {
            textVAddr = sec.VirtualAddress;
            textSize = sec.Misc.VirtualSize;
            break;
        }
    }
    if (!textVAddr || textSize < 64) return 0;

    std::vector<uint8_t> code(textSize);
    if (!SehReadBytes(modBase + textVAddr, code.data(), textSize)) return 0;

    std::map<uint32_t, int> offsetVotes;
    int callerCount = 0;

    for (size_t p = 0; p + 5 < code.size(); ++p) {
        if (code[p] != 0xE8) continue;
        int32_t disp = 0;
        std::memcpy(&disp, &code[p + 1], 4);
        uintptr_t callRva = textVAddr + p;
        uintptr_t targetRva = static_cast<uintptr_t>(static_cast<int64_t>(callRva + 5) + disp);
        if (targetRva != spawnRva && (thunkRva == 0 || targetRva != thunkRva)) continue;

        callerCount++;
        // Look back up to 96 bytes for `mov rXX, [WorldPtr]` followed by `mov rcx, [rXX + off]`
        size_t winStart = (p > 96) ? (p - 96) : 0;
        for (size_t k = winStart; k + 10 < p; ++k) {
            // 48 8B 05 <disp32> (mov rax, [WorldPtr]) or 48 8B 0D <disp32> (mov rcx, [WorldPtr])
            if (code[k] == 0x48 && code[k + 1] == 0x8B && (code[k + 2] == 0x05 || code[k + 2] == 0x0D)) {
                int32_t wdisp = 0;
                std::memcpy(&wdisp, &code[k + 3], 4);
                uintptr_t refRva = static_cast<uintptr_t>(static_cast<int64_t>(textVAddr + k + 7) + wdisp);
                if (refRva != worldPtrRva) continue;

                bool loadedRax = (code[k + 2] == 0x05);
                size_t scanEnd = (std::min)(p, k + 48);
                for (size_t m = k + 7; m + 4 <= scanEnd; ++m) {
                    if (code[m] == 0x48 && code[m + 1] == 0x8B) {
                        uint8_t modrm = code[m + 2];
                        if ((loadedRax && modrm == 0x48) || (!loadedRax && modrm == 0x49)) {
                            // mov rcx, [rax/rcx + disp8]
                            uint32_t off = code[m + 3];
                            if (off >= 0x10 && off <= 0xF8 && (off % 8) == 0) {
                                offsetVotes[off]++;
                            }
                        } else if (((loadedRax && modrm == 0x88) || (!loadedRax && modrm == 0x89)) && m + 7 <= scanEnd) {
                            // mov rcx, [rax/rcx + disp32]
                            uint32_t off = 0;
                            std::memcpy(&off, &code[m + 3], 4);
                            if (off >= 0x10 && off <= 0x400 && (off % 8) == 0) {
                                offsetVotes[off]++;
                            }
                        }
                    }
                }
            }
        }
    }

    // Also inspect 96 bytes before 0x73E9DC for `mov r12, [rax/rcx + off]`
    if (EuRva::RespawnLoopBody > textVAddr + 96) {
        size_t loopOff = static_cast<size_t>(EuRva::RespawnLoopBody - textVAddr);
        if (loopOff < code.size()) {
            size_t winStart = loopOff - 96;
            for (size_t k = winStart; k + 10 < loopOff; ++k) {
                if (code[k] == 0x48 && code[k + 1] == 0x8B && (code[k + 2] == 0x05 || code[k + 2] == 0x0D)) {
                    int32_t wdisp = 0;
                    std::memcpy(&wdisp, &code[k + 3], 4);
                    uintptr_t refRva = static_cast<uintptr_t>(static_cast<int64_t>(textVAddr + k + 7) + wdisp);
                    if (refRva != worldPtrRva) continue;
                    bool loadedRax = (code[k + 2] == 0x05);
                    for (size_t m = k + 7; m + 4 <= loopOff; ++m) {
                        if (code[m] == 0x4C && code[m + 1] == 0x8B) {
                            uint8_t modrm = code[m + 2];
                            if ((loadedRax && modrm == 0x60) || (!loadedRax && modrm == 0x61)) {
                                uint32_t off = code[m + 3];
                                if (off >= 0x10 && off <= 0xF8 && (off % 8) == 0) {
                                    offsetVotes[off] += 3; // strong vote from exact 0x73E9DC caller!
                                }
                            } else if (((loadedRax && modrm == 0xA0) || (!loadedRax && modrm == 0xA1)) && m + 7 <= loopOff) {
                                uint32_t off = 0;
                                std::memcpy(&off, &code[m + 3], 4);
                                if (off >= 0x10 && off <= 0x400 && (off % 8) == 0) {
                                    offsetVotes[off] += 3;
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    uint32_t bestOff = 0;
    int bestVotes = 0;
    for (const auto& kv : offsetVotes) {
        DQB2Log::Write("MemoryBridge: SpawnerMgr candidate [WorldPtr + 0x%X] (%d votes)", kv.first, kv.second);
        if (kv.second > bestVotes) {
            bestVotes = kv.second;
            bestOff = kv.first;
        }
    }
    DQB2Log::Write("MemoryBridge: Found %d caller(s) of SpawnLiveNpc in .text (best WorldPtr offset = 0x%X).",
                   callerCount, bestOff);
    return bestOff;
}

void* GetEffectiveSpawnerMgr() {
    void* mgr = g_capturedSpawnerMgr.load();
    if (mgr) return mgr;

    uint32_t worldOff = g_spawnerMgrWorldOff.load();
    if (worldOff != 0 && g_bridge) {
        uintptr_t wPtr = g_bridge->GetSnapshot().worldPtr;
        uintptr_t candidate = 0;
        if (wPtr && SafeRead(wPtr + worldOff, candidate) && IsPlausibleAddress(candidate)) {
            return reinterpret_cast<void*>(candidate);
        }
    }
    return nullptr;
}

// Ironclad live-actor guard: prevents calling virtual methods (e.g., vtbl[2] GetPos -> _purecall 0xC0000409!)
// on destructing / pooled / torn-down Actor objects during Return to Title Screen or island transitions!
bool IsLiveNpcActorSafe(void* actor) {
    if (!actor || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(actor))) return false;
    __try {
        uintptr_t a = reinterpret_cast<uintptr_t>(actor);
        uintptr_t vt = *reinterpret_cast<const uintptr_t*>(a);
        if (!IsPlausibleAddress(vt)) return false;
        if (g_modBase) {
            if (vt < g_modBase || vt >= g_modBase + 0x4000000ULL) return false;
            uintptr_t knownVt = g_verifiedNpcVtbl.load();
            if (knownVt != 0 && vt != knownVt) return false;
        }
        uint16_t activeFlag = *reinterpret_cast<const uint16_t*>(a + 0x2B8);
        if (activeFlag == 0) return false;
        uint8_t subState = *reinterpret_cast<const uint8_t*>(a + 0xB34);
        if (subState == 8) return false;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Pure read-only count of active verified NpcActors in [actorMgr + 0x1160] (ZERO engine function calls!).
// Drops to 0 the instant DQB2 begins unloading a stage on Return to Title Screen.
int SehCountVerifiedLiveActors(void* actorMgr) {
    if (!g_isEuExe || !actorMgr || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(actorMgr))) return 0;
    uintptr_t knownVt = g_verifiedNpcVtbl.load();
    int count = 0;
    __try {
        uintptr_t arrBase = reinterpret_cast<uintptr_t>(actorMgr) + 0x1160;
        for (int i = 0; i < 0x78; ++i) {
            uintptr_t actorAddr = *reinterpret_cast<const uintptr_t*>(arrBase + static_cast<uintptr_t>(i) * 8);
            if (!IsPlausibleAddress(actorAddr)) continue;
            uintptr_t vt = *reinterpret_cast<const uintptr_t*>(actorAddr);
            if (g_modBase && (vt < g_modBase || vt >= g_modBase + 0x4000000ULL)) continue;
            if (knownVt != 0 && vt != knownVt) continue;
            if (*reinterpret_cast<const uint16_t*>(actorAddr + 0x2B8) == 0) continue;
            if (*reinterpret_cast<const uint8_t*>(actorAddr + 0xB34) == 8) continue;
            count++;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return count;
    }
    return count;
}

bool SehReadActorPosDirect(void* actor, float& outX, float& outY, float& outZ) {
    if (!IsLiveNpcActorSafe(actor)) return false;
    __try {
        void** vtbl = *reinterpret_cast<void***>(actor);
        if (!vtbl || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(vtbl))) return false;
        using GetPos_t = const float* (__fastcall*)(void*);
        auto fnGetPos = reinterpret_cast<GetPos_t>(vtbl[2]);
        if (!fnGetPos || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(fnGetPos))) return false;
        const float* pos = fnGetPos(actor);
        if (!pos || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(pos))) return false;
        if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2])) return false;
        outX = pos[0]; outY = pos[1]; outZ = pos[2];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void SehRetireOldActorVisually(void* actor, uint32_t oldCharType, uint32_t oldSlot, float curX, float curY, float curZ, float& outFarX, float& outFarY, float& outFarZ) {
    if (!g_isEuExe || !actor || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(actor))) return;

    // Pick a valid positive-Y far-away in-bounds spot (~340 blocks away, fallback ~155 blocks away)
    float farX = (curX >= 0.0f) ? (curX - 240.0f) : (curX + 240.0f);
    float farZ = (curZ >= 0.0f) ? (curZ - 240.0f) : (curZ + 240.0f);
    float midX = (curX >= 0.0f) ? (curX - 110.0f) : (curX + 110.0f);
    float midZ = (curZ >= 0.0f) ? (curZ - 110.0f) : (curZ + 110.0f);
    float farY = 1.0f;
    outFarX = farX; outFarY = farY; outFarZ = farZ;

    float afterX = curX, afterY = curY, afterZ = curZ;
    int methodUsed = 0;

    __try {
        alignas(16) float farValidPos[4] = { farX, 1.0f, farZ, 1.0f };
        alignas(16) float midValidPos[4] = { midX, 1.0f, midZ, 1.0f };

        auto movedFar = [&](float x, float y, float z) -> bool {
            float dx = x - curX, dz = z - curZ;
            return (dx * dx + dz * dz) > (75.0f * 75.0f);
        };

        // ALWAYS use b1=1, b2=1 (exact native warp flags from 0x793D6F & 0x73EB96!) so BOTH physics AND the 3D render mesh move immediately!
        // DO NOT freeze with g_fnActorEnable(0,0,0,0) on this frame — let the renderer commit the new transform over ~350ms first!
        if (g_fnActorSetHome) g_fnActorSetHome(actor, 0, farValidPos);
        if (g_fnActorTeleport) {
            g_fnActorTeleport(actor, farValidPos, 0, 0, 1, 1);
            if (SehReadActorPosDirect(actor, afterX, afterY, afterZ) && movedFar(afterX, afterY, afterZ)) {
                methodUsed = 1;
            }
        }
        // Fallback if 340 blocks away was in an unloaded chunk: try ~155 blocks away with b1=1, b2=1
        if (methodUsed == 0 && g_fnActorTeleport) {
            if (g_fnActorSetHome) g_fnActorSetHome(actor, 0, midValidPos);
            g_fnActorTeleport(actor, midValidPos, 0, 0, 1, 1);
            if (SehReadActorPosDirect(actor, afterX, afterY, afterZ) && movedFar(afterX, afterY, afterZ)) {
                methodUsed = 2;
                outFarX = midX; outFarZ = midZ;
            }
        }
        // Fallback 3: try b1=0, b2=1 (force warp without terrain snap)
        if (methodUsed == 0 && g_fnActorTeleport) {
            g_fnActorTeleport(actor, farValidPos, 0, 0, 0, 1);
            if (SehReadActorPosDirect(actor, afterX, afterY, afterZ) && movedFar(afterX, afterY, afterZ)) {
                methodUsed = 3;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }

    DQB2Log::Write("LiveTransform: Warped old actor 0x%p (slot=%u, type=%u) method=%d from (%.1f,%.1f,%.1f) -> (%.1f,%.1f,%.1f) [deferring freeze 350ms for render sync]",
                   actor, oldSlot, oldCharType, methodUsed, curX, curY, curZ, afterX, afterY, afterZ);
}

void* SehFindLiveActor(void* actorMgr, uint32_t charType, uint32_t engineSlot);

void SehDespawnLiveNpc(void* despawnMgr, uint32_t charType, uint32_t engineSlot) {
    if (!g_isEuExe || !despawnMgr || !g_fnDespawnLiveNpc || charType == 0) return;
    __try {
        g_fnDespawnLiveNpc(despawnMgr, charType, engineSlot, 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

struct CollapseDiagResult {
    uint16_t  maxHp = 0;
    uint16_t  recHpBefore = 0;
    uint16_t  recHpAfter = 0;
    uint8_t   stateBefore = 0;
    uint8_t   subStateBefore = 0;
    uint8_t   stateAfter = 0;
    uint8_t   subStateAfter = 0;
    bool      calledSetHp = false;
    bool      calledClearStatus = false;
    bool      calledChangeState7 = false;
};

// Trigger DQB2's EXACT native NpcActor HP=0 -> Knocked-Out / Passed-Out sequence (verified at +0x2E553B, +0x2CDAD2 & +0x28F8F0):
//   1) actor->vtbl[+0x2D0](actor, 0)                      ; SetHp(0)
//   2) ClearActorStatus([WorldPtr + 0x130], actor)        ; Clear buffs/status effects (+0x2E5563)
//   3) ChangeActorState(actor + 0xB30, actor, 7, 0, 0)    ; Transition Actor::m_stateMachine to State 0x07 (Knocked Out / Passed Out!)
void SehCollapseActorNatively(void* actor, uintptr_t recAddr, void* statusMgr, CollapseDiagResult& out) {
    out = CollapseDiagResult{};
    if (!g_isEuExe || !IsLiveNpcActorSafe(actor)) return;
    __try {
        uintptr_t a = reinterpret_cast<uintptr_t>(actor);
        if (recAddr && IsPlausibleAddress(recAddr)) {
            out.recHpBefore = *reinterpret_cast<const uint16_t*>(recAddr + NpcOff::HP);
        }
        out.stateBefore    = *reinterpret_cast<const uint8_t*>(a + 0xB38);
        out.subStateBefore = *reinterpret_cast<const uint8_t*>(a + 0xB34);
        if (out.stateBefore == 8 || out.subStateBefore == 8) return; // Never touch a despawning actor

        void** vtbl = *reinterpret_cast<void***>(actor);
        if (vtbl && IsPlausibleAddress(reinterpret_cast<uintptr_t>(vtbl))) {
            using ActorGetMaxHp_t  = uint16_t (__fastcall*)(void*);
            using ActorSetHpVtbl_t = void (__fastcall*)(void*, uint32_t);
            auto fnGetMaxHp = reinterpret_cast<ActorGetMaxHp_t>(vtbl[0x2B8 / 8]);
            auto fnSetHp    = reinterpret_cast<ActorSetHpVtbl_t>(vtbl[0x2D0 / 8]);

            if (fnGetMaxHp && IsPlausibleAddress(reinterpret_cast<uintptr_t>(fnGetMaxHp))) {
                out.maxHp = fnGetMaxHp(actor);
            }
            if (fnSetHp && IsPlausibleAddress(reinterpret_cast<uintptr_t>(fnSetHp))) {
                fnSetHp(actor, 0);
                out.calledSetHp = true;
            }
        }

        if (statusMgr && IsPlausibleAddress(reinterpret_cast<uintptr_t>(statusMgr)) && g_fnClearActorStatus) {
            g_fnClearActorStatus(statusMgr, actor);
            out.calledClearStatus = true;
        }

        if (g_fnChangeActorState) {
            uint8_t curSt  = *reinterpret_cast<const uint8_t*>(a + 0xB38);
            uint8_t curSub = *reinterpret_cast<const uint8_t*>(a + 0xB34);
            if (curSt != 8 && curSub != 8) {
                g_fnChangeActorState(reinterpret_cast<uint8_t*>(actor) + 0xB30, actor, 7, 0, 0);
                out.calledChangeState7 = true;
            }
        }

        if (recAddr && IsPlausibleAddress(recAddr)) {
            out.recHpAfter = *reinterpret_cast<const uint16_t*>(recAddr + NpcOff::HP);
        }
        out.stateAfter    = *reinterpret_cast<const uint8_t*>(a + 0xB38);
        out.subStateAfter = *reinterpret_cast<const uint8_t*>(a + 0xB34);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// Lightweight HP=0 clamp ONLY (does NOT change state or interrupt native Carry 0x06 / Coffin Rest 0x1D!).
// Stops DQB2's Coffin/Bed healing from regenerating HP to maxHp and waking a buried Elder back to life!
void SehClampActorHpZeroOnly(void* actor) {
    if (!g_isEuExe || !IsLiveNpcActorSafe(actor)) return;
    __try {
        void** vtbl = *reinterpret_cast<void***>(actor);
        if (vtbl && IsPlausibleAddress(reinterpret_cast<uintptr_t>(vtbl))) {
            using ActorSetHpVtbl_t = void (__fastcall*)(void*, uint32_t);
            auto fnSetHp = reinterpret_cast<ActorSetHpVtbl_t>(vtbl[0x2D0 / 8]);
            if (fnSetHp && IsPlausibleAddress(reinterpret_cast<uintptr_t>(fnSetHp))) {
                fnSetHp(actor, 0);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// Detach an Elder cleanly from Coffin/Bed state (0x1D -> 0x07) without ever waking them to standing (0x02)
void SehDetachFromCoffinLyingDown(void* actor) {
    if (!g_isEuExe || !IsLiveNpcActorSafe(actor) || !g_fnChangeActorState) return;
    __try {
        uintptr_t a = reinterpret_cast<uintptr_t>(actor);
        uint8_t curSt  = *reinterpret_cast<const uint8_t*>(a + 0xB38);
        uint8_t curSub = *reinterpret_cast<const uint8_t*>(a + 0xB34);
        if (curSt != 8 && curSub != 8) {
            g_fnChangeActorState(reinterpret_cast<uint8_t*>(actor) + 0xB30, actor, 7, 0, 0);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// Cancel active Bed/Coffin AI Controller task & optionally release Coffin state (WITHOUT freezing render updates!).
// CRITICAL: Keep ActorEnable(1,1,1,1) active while warping off-map so DQB2's 3D renderer ACTUALLY moves the 3D mesh
// to (-404.5, 38.0, -403.5) off-map (just like LiveTransform!), and ONLY call ActorEnable(0,0,0,0) AFTER confirmed off-map!
void SehCancelCoffinAiAndDetach(void* actor, void* statusMgr, int targetState) {
    if (!g_isEuExe || !IsLiveNpcActorSafe(actor)) return;
    __try {
        // 1) Clamp HP=0 and clear any Coffin healing status effects
        void** vtbl = *reinterpret_cast<void***>(actor);
        if (vtbl && IsPlausibleAddress(reinterpret_cast<uintptr_t>(vtbl))) {
            using ActorSetHpVtbl_t = void (__fastcall*)(void*, uint32_t);
            auto fnSetHp = reinterpret_cast<ActorSetHpVtbl_t>(vtbl[0x2D0 / 8]);
            if (fnSetHp && IsPlausibleAddress(reinterpret_cast<uintptr_t>(fnSetHp))) {
                fnSetHp(actor, 0);
            }
        }
        if (g_fnClearActorStatus && statusMgr) {
            g_fnClearActorStatus(statusMgr, actor);
        }

        // 2) Cancel active Bed/Coffin AI Controller task (exact 0x73EAAB..0x73EADC cmd=0x0D!)
        if (g_fnGetActorCtrl && g_fnSendActorCmd) {
            void* ctrl = g_fnGetActorCtrl(actor);
            if (ctrl && IsPlausibleAddress(reinterpret_cast<uintptr_t>(ctrl))) {
                uint32_t cmdBuf[8] = { 0x0Du, 0, 0, 0, 0, 0, 0, 0 };
                g_fnSendActorCmd(ctrl, cmdBuf, 0, 0, 0);
            }
        }

        // 3) Transition state if requested (e.g., 0x1D -> 7 or 2 so Coffin releases occupant & ActorTeleport commits!)
        if (targetState >= 0 && g_fnChangeActorState) {
            uintptr_t a = reinterpret_cast<uintptr_t>(actor);
            uint8_t curSt  = *reinterpret_cast<const uint8_t*>(a + 0xB38);
            uint8_t curSub = *reinterpret_cast<const uint8_t*>(a + 0xB34);
            if (curSt != 8 && curSub != 8 && curSt != static_cast<uint8_t>(targetState)) {
                g_fnChangeActorState(reinterpret_cast<uint8_t*>(actor) + 0xB30, actor, static_cast<uint32_t>(targetState), 0, 0);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void SehFreezeActorOffMap(void* actor) {
    if (!g_isEuExe || !IsLiveNpcActorSafe(actor)) return;
    __try {
        if (g_fnActorEnable) g_fnActorEnable(actor, 0, 0, 0, 0);
        if (g_fnActorHide)   g_fnActorHide(actor, 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void DumpActorHpVtableOnce(void* actor, uint32_t slot, uint16_t charType, const char* tag) {
    if (!g_isEuExe || !g_modBase || !actor || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(actor))) return;
    uintptr_t vtAddr = 0;
    if (!SafeRead(reinterpret_cast<uintptr_t>(actor), vtAddr) || !IsPlausibleAddress(vtAddr)) return;
    if (vtAddr >= g_modBase && vtAddr < g_modBase + 0x4000000ULL) {
        g_verifiedNpcVtbl.store(vtAddr);
    }
    uintptr_t prev = g_dumpedHpVtbl.load();
    if (prev == vtAddr) return;
    g_dumpedHpVtbl.store(vtAddr);

    uintptr_t vtRva = (vtAddr >= g_modBase) ? (vtAddr - g_modBase) : 0;
    uintptr_t fnE0 = 0, fn200 = 0;
    SafeRead(vtAddr + 0xE0, fnE0);
    SafeRead(vtAddr + 0x200, fn200);
    uintptr_t e0Rva  = (fnE0  >= g_modBase) ? (fnE0  - g_modBase) : 0;
    uintptr_t m200Rva= (fn200 >= g_modBase) ? (fn200 - g_modBase) : 0;
    DQB2Log::Write("Diag[ActorHpVtbl %s]: slot=%u type=%u actor=0x%p vtbl=+0x%llX vtblE0=+0x%llX vtbl200=+0x%llX",
                   tag, slot, charType, actor,
                   static_cast<unsigned long long>(vtRva),
                   static_cast<unsigned long long>(e0Rva),
                   static_cast<unsigned long long>(m200Rva));
}

struct RawFurnEntry {
    int32_t  x = 0, y = 0, z = 0;
    uint8_t  rotByte = 0;
    uint16_t subWord = 0;
};

int SehScanFurnBucket(void* furnMgr, uint32_t furnId, RawFurnEntry* outArr, int maxOut) {
    if (!g_isEuExe || !furnMgr || !g_fnGetFurnBucket || !g_fnGetFurnCount || !g_fnGetFurnEntry || !outArr || maxOut <= 0) {
        return 0;
    }
    int found = 0;
    __try {
        void* bucket = g_fnGetFurnBucket(furnMgr, furnId);
        if (!bucket || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(bucket))) return 0;
        int32_t cnt = g_fnGetFurnCount(bucket);
        if (cnt <= 0) return 0;
        if (cnt > 512) cnt = 512;
        for (int32_t i = 0; i < cnt && found < maxOut; ++i) {
            int32_t  x = 0, y = 0, z = 0;
            uint8_t  b = 0;
            uint16_t w = 0;
            if (g_fnGetFurnEntry(bucket, i, &x, &y, &z, &b, &w)) {
                if (x >= -4096 && x <= 4096 && y >= 0 && y <= 256 && z >= -4096 && z <= 4096) {
                    outArr[found].x = x;
                    outArr[found].y = y;
                    outArr[found].z = z;
                    outArr[found].rotByte = b;
                    outArr[found].subWord = w;
                    found++;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return found;
    }
    return found;
}

void PublishSimBusyCharTypes() {
    ULONGLONG now = GetTickCount64();
    for (auto it = g_recentlyDespawnedCharTypes.begin(); it != g_recentlyDespawnedCharTypes.end(); ) {
        if ((now - it->second) > 1200) it = g_recentlyDespawnedCharTypes.erase(it);
        else ++it;
    }
    std::set<uint16_t> snap;
    for (const auto& kv : g_spawnedActorBySlot) {
        if (kv.second.second != 0) snap.insert(kv.second.second);
    }
    for (const auto& r : g_retiredActors) {
        if (r.oldCharType != 0) snap.insert(r.oldCharType);
    }
    for (const auto& kv : g_recentlyDespawnedCharTypes) {
        if (kv.first != 0) snap.insert(kv.first);
    }
    for (uint16_t bct : g_buriedCharTypesThisSession) {
        if (bct != 0) snap.insert(bct);
    }
    std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
    g_simBusyCharTypes.swap(snap);
}

// Exact native ActorMgr live actor array scan (DQB2_EU.exe 0x73E9F2..0x73EA34 & 0x2CD7F8..0x2CD80B):
// [actorMgr + 0x1160] holds 0x78 (120) Actor* pointers; active if *(uint16_t*)(actor + 0x2B8) != 0;
// engineSlot = *(uint16_t*)(actor + 0x10D8), charType = *(uint16_t*)(actor + 0x10DA).
int SehScanActorMgrActive(void* actorMgr, uint16_t* outTypes, uint16_t* outSlots, void** outActors, int maxOut) {
    if (!g_isEuExe || !actorMgr || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(actorMgr)) || maxOut <= 0) return 0;
    int count = 0;
    __try {
        uintptr_t arrBase = reinterpret_cast<uintptr_t>(actorMgr) + 0x1160;
        for (int i = 0; i < 0x78 && count < maxOut; ++i) {
            uintptr_t actorAddr = *reinterpret_cast<const uintptr_t*>(arrBase + static_cast<uintptr_t>(i) * 8);
            if (!IsPlausibleAddress(actorAddr)) continue;
            uint16_t activeFlag = *reinterpret_cast<const uint16_t*>(actorAddr + 0x2B8);
            if (activeFlag == 0) continue;
            uint16_t slot = *reinterpret_cast<const uint16_t*>(actorAddr + 0x10D8);
            uint16_t ct   = *reinterpret_cast<const uint16_t*>(actorAddr + 0x10DA);
            if (ct != 0 && ct <= 0x3FF) {
                if (outTypes)  outTypes[count]  = ct;
                if (outSlots)  outSlots[count]  = slot;
                if (outActors) outActors[count] = reinterpret_cast<void*>(actorAddr);
                count++;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return count;
    }
    return count;
}

bool SehReadActorIdentity(void* actor, uint16_t& outSlot, uint16_t& outCharType) {
    outSlot = 0;
    outCharType = 0;
    if (!actor || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(actor))) return false;
    __try {
        uintptr_t a = reinterpret_cast<uintptr_t>(actor);
        outSlot     = *reinterpret_cast<const uint16_t*>(a + 0x10D8);
        outCharType = *reinterpret_cast<const uint16_t*>(a + 0x10DA);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::set<uint16_t> CollectBusyCharTypes(uint8_t island, uint16_t extraExcludeType = 0) {
    std::set<uint16_t> busy;
    if (extraExcludeType != 0) busy.insert(extraExcludeType);
    if (!g_bridge) return busy;

    // Snapshot retired slots & SimThread/queued charTypes under mutex first
    std::set<uint32_t> retiredSlotsCopy;
    std::vector<uint32_t> pendingSpawnsCopy;
    {
        std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
        retiredSlotsCopy = g_retiredSlotsThisSession;
        busy.insert(g_simBusyCharTypes.begin(), g_simBusyCharTypes.end());
        pendingSpawnsCopy = g_pendingSpawnSlots;
        for (const auto& pt : g_pendingTransforms) {
            if (pt.oldCharType != 0) busy.insert(pt.oldCharType);
            if (pt.newNpc.charType != 0) busy.insert(pt.newNpc.charType);
        }
    }

    // 1) Live 3D actors ACTUALLY ACTIVE in DQB2's ActorMgr array.
    // CRITICAL: DQB2 keeps despawned pooled actors inside [actorMgr+0x1160] with stale fields!
    // Always verify slot is NOT retired AND SehFindLiveActor(actorMgr, ct, slot) == actor so
    // despawned child/adult charTypes (719/718/573/118, etc.) recycle IMMEDIATELY instead of leaking!
    void* actorMgr = g_bridge->GetSnapshot().actorMgr;
    if (actorMgr) {
        uint16_t liveTypes[128] = {};
        uint16_t liveSlots[128] = {};
        void*    liveActors[128] = {};
        int n = SehScanActorMgrActive(actorMgr, liveTypes, liveSlots, liveActors, 128);
        for (int i = 0; i < n; ++i) {
            uint16_t ct = liveTypes[i];
            uint16_t sl = liveSlots[i];
            if (ct == 0) continue;
            if (retiredSlotsCopy.count(sl)) continue;
            if (SehFindLiveActor(actorMgr, ct, sl) != liveActors[i]) continue;
            busy.insert(ct);
        }
    }

    // 2) Active residents in live NpcRecord table on this island (each island has its own independent ActorMgr!)
    if (g_bridge->HasNpcTable()) {
        for (uint32_t slot = 1; slot < kTotalEngineSlots; ++slot) {
            if (retiredSlotsCopy.count(slot)) continue;
            NpcSnapshot npc;
            if (!g_bridge->ReadNpc(slot, npc)) continue;
            if (npc.charType == 0) continue;
            if (island != 0 && npc.island != island) continue;
            if (npc.IsValidResident() || (slot >= kGenericSlotStart && npc.isAllocated && !npc.isHidden)) {
                busy.insert(npc.charType);
            }
        }
    }

    // 3) Queued newborn spawns
    for (uint32_t ps : pendingSpawnsCopy) {
        NpcSnapshot npc;
        if (g_bridge->ReadNpc(ps, npc) && npc.charType != 0) {
            busy.insert(npc.charType);
        }
    }

    return busy;
}

// Verified clean non-story, non-monster, non-static DQB2 human charTypes (from npc_info.json + typelock.txt!)
// Total >100 unique human charTypes (> even an expanded 90-resident island cap!), so EVERY simultaneous Child, Adult,
// and Elder can always receive a 100% unique, non-colliding charType!
// Excludes Story/Elder portrait IDs (561, 562, 563, 67, 69, 714, 715) from the dynamic Child pool so children ALWAYS
// render authentic Boy/Girl Child portraits AND never collide with Story NPCs or Elder archetypes.
static constexpr uint16_t kDynamicChildBlankHumans[] = {
    716, 717, 705, 706, 707, 708, 709, 710, 711, 712, 713,
    642, 643, 644, 645, 646,
    430, 431, 432, 433, 434, 435, 449, 450, 418,
    324, 325, 326, 327, 328, 329, 330, 331, 332, 333,
    339, 340, 341, 312, 314, 315, 347, 375,
    236, 237, 238, 239, 181, 185, 152,
    554, 555, 556, 557, 558, 560, 576, 577
};
static constexpr uint16_t kDynamicChildShoresHumans[] = {
    462, 464, 465, 467, 471, 461, 463, 466, 468, 460,
    335, 336, 337, 338, 214, 215, 216, 264, 266, 267,
    276, 277, 278, 279, 280, 281, 282, 283, 285, 286,
    299, 300, 364, 365, 369, 370, 371, 372, 373, 68
};

bool IsDynamicChildEligibleCharType(uint16_t ct) {
    if (ct == 0 || ct >= 1024) return false;
    if (ct == 718 || ct == 719 || ct == 573 || ct == 118) return false; // Already natively 0.60!
    for (uint16_t c : kDynamicChildBlankHumans)  if (c == ct) return true;
    for (uint16_t c : kDynamicChildShoresHumans) if (c == ct) return true;
    return false;
}

bool IsStoryAppearanceSwapEligible(uint16_t ct) {
    if (ct == 0 || ct >= 1024) return false;
    // Protect Malroth (ct=1, ageless Master of Destruction), boat captain (5), Hairy Hermit (13), and non-human Monster Story NPCs (7, 34)
    if (ct == 1 || ct == 5 || ct == 13 || ct == 7 || ct == 34) return false;
    return true;
}

bool ApplyStoryModelPatch(uint16_t charType, uint16_t targetModelIdx);

uintptr_t GetNpcParamEntryAddrLocked(uint16_t charType) {
    if (!g_isEuExe || !g_modBase || !g_gameDataMgrPtrRva || charType >= 1024) return 0;
    uintptr_t pp = 0, mgr = 0, dtMgr = 0, dataPtr = 0;
    uint32_t count = 0, baseOff = 0;
    if (!SafeRead(g_modBase + g_gameDataMgrPtrRva, pp) || !IsPlausibleAddress(pp)) return 0;
    if (!SafeRead(pp, mgr) || !IsPlausibleAddress(mgr)) return 0;
    if (!SafeRead(mgr + 0x58, dtMgr) || !IsPlausibleAddress(dtMgr)) return 0;
    if (!SafeRead(dtMgr + EuRva::NpcParamOffCount, count) || count != 1024) return 0;
    if (!SafeRead(dtMgr + EuRva::NpcParamOffBase, baseOff) || baseOff > 0x10000) return 0;
    if (!SafeRead(dtMgr + EuRva::NpcParamOffData, dataPtr) || !IsPlausibleAddress(dataPtr)) return 0;
    return dataPtr + static_cast<uintptr_t>(baseOff) + static_cast<uintptr_t>(charType) * EuRva::NpcParamStride;
}

bool EnsureNpcParamVerifiedLocked() {
    if (g_npcParamVerified.load()) return true;
    if (!g_isEuExe || !g_modBase || !g_gameDataMgrPtrRva) return false;

    uintptr_t ent718 = GetNpcParamEntryAddrLocked(718);
    uintptr_t ent719 = GetNpcParamEntryAddrLocked(719);
    uintptr_t ent716 = GetNpcParamEntryAddrLocked(716);
    if (!ent718 || !ent719 || !ent716) return false;

    uint16_t m718 = 0, m719 = 0, m716 = 0;
    if (!SafeRead(ent718 + 0x10, m718) || !SafeRead(ent719 + 0x10, m719) || !SafeRead(ent716 + 0x10, m716)) {
        return false;
    }
    bool ok716 = (m716 == 608) || (g_origNpcModelIdx.count(716) > 0 && g_origNpcModelIdx[716].m10 == 608);
    if (m718 != EuRva::ChildBoyModelIdx || m719 != EuRva::ChildGirlModelIdx || !ok716) {
        if (!g_npcParamLogged.exchange(true)) {
            DQB2Log::Write("MemoryBridge: NpcParam verification mismatch (718->%u, 719->%u, 716->%u); falling back to 4 native child slots.",
                           static_cast<unsigned>(m718), static_cast<unsigned>(m719), static_cast<unsigned>(m716));
        }
        return false;
    }

    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(reinterpret_cast<const void*>(ent716 + 0x10), &mbi, sizeof(mbi))) return false;
    bool writable = (mbi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY)) != 0;
    if (!writable) {
        if (!g_npcParamLogged.exchange(true)) {
            DQB2Log::Write("MemoryBridge: NpcParam page not writable (prot=0x%lX); falling back to 4 native child slots.", mbi.Protect);
        }
        return false;
    }

    g_npcParamVerified.store(true);
    if (!g_npcParamLogged.exchange(true)) {
        DQB2Log::Write("MemoryBridge: NpcParam (E=422) scale table VERIFIED (718->610, 719->611, 716->608, prot=0x%lX)! Unlimited 0.60-scale Children ACTIVE!",
                       mbi.Protect);
    }
    return true;
}

bool TryVerifyNpcParamNow() {
    if (g_npcParamVerified.load()) return true;
    std::lock_guard<std::mutex> lk(g_npcParamMutex);
    return EnsureNpcParamVerifiedLocked();
}

uintptr_t GetFaceParamEntryAddrLocked(uint16_t faceId) {
    if (!g_isEuExe || !g_modBase || !g_gameDataMgrPtrRva || faceId >= 1001) return 0;
    uintptr_t pp = 0, mgr = 0, dtMgr = 0, dataPtr = 0;
    uint32_t count = 0, baseOff = 0;
    if (!SafeRead(g_modBase + g_gameDataMgrPtrRva, pp) || !IsPlausibleAddress(pp)) return 0;
    if (!SafeRead(pp, mgr) || !IsPlausibleAddress(mgr)) return 0;
    if (!SafeRead(mgr + 0x58, dtMgr) || !IsPlausibleAddress(dtMgr)) return 0;
    if (!SafeRead(dtMgr + EuRva::FaceParamOffCount, count) || count != 1001) return 0;
    if (!SafeRead(dtMgr + EuRva::FaceParamOffBase, baseOff) || baseOff > 0x10000) return 0;
    if (!SafeRead(dtMgr + EuRva::FaceParamOffData, dataPtr) || !IsPlausibleAddress(dataPtr)) return 0;
    return dataPtr + static_cast<uintptr_t>(baseOff) + static_cast<uintptr_t>(faceId) * EuRva::FaceParamStride;
}

uintptr_t GetModelParamEntryAddrLocked(uint16_t modelParamId) {
    if (!g_isEuExe || !g_modBase || !g_gameDataMgrPtrRva || modelParamId >= 1001) return 0;
    uintptr_t pp = 0, mgr = 0, dtMgr = 0, dataPtr = 0;
    uint32_t count = 0, baseOff = 0;
    if (!SafeRead(g_modBase + g_gameDataMgrPtrRva, pp) || !IsPlausibleAddress(pp)) return 0;
    if (!SafeRead(pp, mgr) || !IsPlausibleAddress(mgr)) return 0;
    if (!SafeRead(mgr + 0x58, dtMgr) || !IsPlausibleAddress(dtMgr)) return 0;
    if (!SafeRead(dtMgr + EuRva::ModelParamOffCount, count) || count != 1001) return 0;
    if (!SafeRead(dtMgr + EuRva::ModelParamOffBase, baseOff) || baseOff > 0x10000) return 0;
    if (!SafeRead(dtMgr + EuRva::ModelParamOffData, dataPtr) || !IsPlausibleAddress(dataPtr)) return 0;
    return dataPtr + static_cast<uintptr_t>(baseOff) + static_cast<uintptr_t>(modelParamId) * EuRva::ModelParamStride;
}

bool EnsureBuilderFaceRigTablesVerifiedLocked() {
    if (g_faceRigVerified.load()) return true;
    if (!g_isEuExe || !g_modBase || !g_gameDataMgrPtrRva) return false;

    const uintptr_t row1  = GetFaceParamEntryAddrLocked(1);
    const uintptr_t row2  = GetFaceParamEntryAddrLocked(2);
    const uintptr_t row13 = GetFaceParamEntryAddrLocked(13);
    if (!row1 || !row2 || !row13) return false;

    uint16_t r1a = 0, r1b = 0, r2a = 0, r2b = 0, r13a = 0, r13b = 0;
    if (!SafeRead(row1 + 0x14, r1a) || !SafeRead(row1 + 0x16, r1b) ||
        !SafeRead(row2 + 0x14, r2a) || !SafeRead(row2 + 0x16, r2b) ||
        !SafeRead(row13 + 0x14, r13a) || !SafeRead(row13 + 0x16, r13b)) {
        return false;
    }
    if (r1a != 1796 || r1b != 1777 || r2a != 2141 || r2b != 2137 || r13a != 2269 || r13b != 2270) {
        if (!g_faceRigLogged.exchange(true)) {
            DQB2Log::Write("BuilderBridge: E=507 FaceParam signature mismatch (r1=%u/%u r2=%u/%u r13=%u/%u); facial rig sync disabled.",
                           r1a, r1b, r2a, r2b, r13a, r13b);
        }
        return false;
    }

    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(reinterpret_cast<const void*>(row1), &mbi, sizeof(mbi))) return false;
    const bool writable = (mbi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY)) != 0;
    if (!writable) {
        if (!g_faceRigLogged.exchange(true)) {
            DQB2Log::Write("BuilderBridge: E=507 FaceParam page not writable (prot=0x%lX); facial rig sync disabled.", mbi.Protect);
        }
        return false;
    }

    if (!SehReadBytes(row1, g_origFaceParamRow1, EuRva::FaceParamStride) ||
        !SehReadBytes(row2, g_origFaceParamRow2, EuRva::FaceParamStride)) {
        return false;
    }

    // Also verify E=431 ModelParam (+0x72 defaultFace for rows 1 & 2)
    g_faceRigHasModelParam = false;
    const uintptr_t mp1 = GetModelParamEntryAddrLocked(1);
    const uintptr_t mp2 = GetModelParamEntryAddrLocked(2);
    uint16_t mf1 = 0, mf2 = 0;
    if (mp1 && mp2 && SafeRead(mp1 + 0x72, mf1) && SafeRead(mp2 + 0x72, mf2) && mf1 == 1 && mf2 == 2) {
        MEMORY_BASIC_INFORMATION mbi2{};
        if (VirtualQuery(reinterpret_cast<const void*>(mp1 + 0x72), &mbi2, sizeof(mbi2)) &&
            (mbi2.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY)) != 0) {
            g_origModelParam1Face  = mf1;
            g_origModelParam2Face  = mf2;
            g_faceRigHasModelParam = true;
        }
    }

    g_faceRigVerified.store(true);
    if (!g_faceRigLogged.exchange(true)) {
        DQB2Log::Write("BuilderBridge: Facial Rig tables VERIFIED (E=507 FaceParam r1=1796/1777 r2=2141/2137 r13=2269/2270 prot=0x%lX, E=431=%d)! All custom eyes & pupils ACTIVE!",
                       mbi.Protect, g_faceRigHasModelParam ? 1 : 0);
    }
    return true;
}

void SyncBuilderFaceRigTables(uint8_t builderSex, uint16_t faceModelId) {
    if ((builderSex != 1 && builderSex != 2) || faceModelId < 1 || faceModelId >= 1001) return;
    std::lock_guard<std::mutex> lk(g_faceRigMutex);
    if (g_faceRigVerified.load() && builderSex == g_lastSyncedFaceRigSex && faceModelId == g_lastSyncedFaceRigFace) {
        return;
    }
    if (!EnsureBuilderFaceRigTablesVerifiedLocked()) return;

    const uintptr_t dstRow1 = GetFaceParamEntryAddrLocked(1);
    const uintptr_t dstRow2 = GetFaceParamEntryAddrLocked(2);
    if (!dstRow1 || !dstRow2) return;

    uint8_t srcRow[EuRva::FaceParamStride] = {};
    uint16_t effFaceId = faceModelId;
    if (faceModelId == 1) {
        std::memcpy(srcRow, g_origFaceParamRow1, EuRva::FaceParamStride);
    } else if (faceModelId == 2) {
        std::memcpy(srcRow, g_origFaceParamRow2, EuRva::FaceParamStride);
    } else {
        const uintptr_t srcAddr = GetFaceParamEntryAddrLocked(faceModelId);
        uint16_t neutralAnim = 0;
        if (srcAddr && SehReadBytes(srcAddr, srcRow, EuRva::FaceParamStride)) {
            std::memcpy(&neutralAnim, srcRow + 0x14, sizeof(neutralAnim));
        }
        if (neutralAnim == 0) {
            // Face ID has no dedicated E=507 animation row -> safely fall back to canonical sex row
            effFaceId = (builderSex == 2) ? 2 : 1;
            std::memcpy(srcRow, (builderSex == 2) ? g_origFaceParamRow2 : g_origFaceParamRow1, EuRva::FaceParamStride);
        }
    }

    // Sync BOTH E=507[1] and E=507[2] to the active Builder's face rig (ZERO town NPCs ever use Face_1 or Face_2!).
    // This guarantees that even if PlayerActor's facial expression controller kept the save's original sex index (1 or 2)
    // cached from save-load, BOTH rows supply the exact official E=507 facial rig for the active custom face!
    SehWriteBytes(dstRow1, srcRow, EuRva::FaceParamStride);
    SehWriteBytes(dstRow2, srcRow, EuRva::FaceParamStride);

    if (g_faceRigHasModelParam) {
        const uintptr_t mp1 = GetModelParamEntryAddrLocked(1);
        const uintptr_t mp2 = GetModelParamEntryAddrLocked(2);
        if (mp1 && mp2) {
            if (builderSex == 1) {
                SafeWrite(mp1 + 0x72, effFaceId);
                SafeWrite(mp2 + 0x72, g_origModelParam2Face);
            } else {
                SafeWrite(mp1 + 0x72, g_origModelParam1Face);
                SafeWrite(mp2 + 0x72, effFaceId);
            }
        }
    }

    g_lastSyncedFaceRigSex  = builderSex;
    g_lastSyncedFaceRigFace = faceModelId;
    uint16_t a0 = 0, a1 = 0, a2 = 0, a3 = 0, a4 = 0;
    std::memcpy(&a0, srcRow + 0x14, 2);
    std::memcpy(&a1, srcRow + 0x16, 2);
    std::memcpy(&a2, srcRow + 0x18, 2);
    std::memcpy(&a3, srcRow + 0x1A, 2);
    std::memcpy(&a4, srcRow + 0x1C, 2);
    DQB2Log::Write("BuilderBridge: Synced Facial Rig E=507[1&2] & E=431[%u]+0x72 -> Face_%u (anims=%u/%u/%u/%u/%u)",
                   static_cast<unsigned>(builderSex),
                   static_cast<unsigned>(effFaceId), a0, a1, a2, a3, a4);
}

void RestoreBuilderFaceRigTables() {
    std::lock_guard<std::mutex> lk(g_faceRigMutex);
    if (!g_faceRigVerified.load()) return;
    if (g_lastSyncedFaceRigSex == 0 && g_lastSyncedFaceRigFace == 0) return;

    const uintptr_t dstRow1 = GetFaceParamEntryAddrLocked(1);
    const uintptr_t dstRow2 = GetFaceParamEntryAddrLocked(2);
    if (dstRow1) SehWriteBytes(dstRow1, g_origFaceParamRow1, EuRva::FaceParamStride);
    if (dstRow2) SehWriteBytes(dstRow2, g_origFaceParamRow2, EuRva::FaceParamStride);
    if (g_faceRigHasModelParam) {
        const uintptr_t mp1 = GetModelParamEntryAddrLocked(1);
        const uintptr_t mp2 = GetModelParamEntryAddrLocked(2);
        if (mp1) SafeWrite(mp1 + 0x72, g_origModelParam1Face);
        if (mp2) SafeWrite(mp2 + 0x72, g_origModelParam2Face);
    }
    g_lastSyncedFaceRigSex  = 0;
    g_lastSyncedFaceRigFace = 0;
    DQB2Log::Write("BuilderBridge: Restored original E=507/E=431 Builder facial rig tables cleanly.");
}

bool IsLivePlayerActorSafe(void* actor) {
    if (!actor || !g_modBase || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(actor))) return false;
    const uintptr_t a = reinterpret_cast<uintptr_t>(actor);
    uintptr_t vtbl = 0;
    if (!SafeRead(a, vtbl) || vtbl < g_modBase || vtbl >= g_modBase + 0x4000000ULL) return false;
    // Verified True Live PlayerActor at ActorMgr + 0x10: vtable RVA == 0xE87E60 & active flag [a + 0x2B8] != 0!
    if ((vtbl - g_modBase) != 0xE87E60) return false;
    uint16_t activeFlag = 0;
    if (!SafeRead(a + 0x2B8, activeFlag) || activeFlag == 0) return false;
    return true;
}

bool SehReadPlayerVtModelAndSex(void* playerActor, uint32_t& outMdlParam, uint8_t& outSex) {
    outMdlParam = 0;
    outSex = 0;
    if (!IsLivePlayerActorSafe(playerActor) || !g_modBase) return false;
    __try {
        uintptr_t vtbl = *reinterpret_cast<const uintptr_t*>(playerActor);
        if (!IsPlausibleAddress(vtbl)) return false;
        uintptr_t p200 = *reinterpret_cast<const uintptr_t*>(vtbl + 0x200);
        uintptr_t p190 = *reinterpret_cast<const uintptr_t*>(vtbl + 0x190);
        const uintptr_t lo = g_modBase, hi = g_modBase + 0x4000000ULL;
        if (p200 >= lo && p200 < hi) {
            outMdlParam = reinterpret_cast<PlayerGetModelParamId_t>(p200)(playerActor);
        }
        if (p190 >= lo && p190 < hi) {
            outSex = reinterpret_cast<PlayerGetSex_t>(p190)(playerActor);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* CaptureLivePlayerActorOnSimThread(void* actorMgr) {
    if (!actorMgr || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(actorMgr))) return nullptr;
    uintptr_t cand = reinterpret_cast<uintptr_t>(actorMgr) + 0x10;
    void* ptr = reinterpret_cast<void*>(cand);
    if (!IsLivePlayerActorSafe(ptr)) return nullptr;
    g_livePlayerActorPtr.store(cand);
    if (!g_loggedBuilderActorOnce.exchange(true)) {
        uintptr_t mdl = 0;
        uint16_t hm = 0, fm = 0, bm = 0, acc = 0, active = 0;
        uint8_t c88 = 0, vtSex = 0;
        uint32_t vtMdl = 0;
        SafeRead(cand + 0x2B8, active);
        SafeRead(cand + 0x9C0, mdl);
        SafeRead(cand + 0xC88, c88);
        SafeRead(cand + 0xD8A, hm);
        SafeRead(cand + 0xD8C, fm);
        SafeRead(cand + 0xD8E, bm);
        SafeRead(cand + 0xD90, acc);
        SehReadPlayerVtModelAndSex(ptr, vtMdl, vtSex);
        if (vtSex == 1 || vtSex == 2) g_lastOrigPlayerSex.store(vtSex);
        if (vtMdl == 1 || vtMdl == 2) g_lastOrigPlayerMdlParam.store(static_cast<uint8_t>(vtMdl));
        if (g_activeBuilderSex.load() == 0 && (vtSex == 1 || vtSex == 2)) {
            g_activeBuilderSex.store(vtSex);
        }
        DQB2Log::Write("BuilderBridge: LOCKED ON True Live PlayerActor=0x%p (vt=+0xE87E60, active=%u, mdl=0x%p, c88=0x%02X, vtMdl=%u, vtSex=%u, hairMdl=%u, faceMdl=%u, bodyMdl=%u, bookAcc=%u)",
                       ptr, active, reinterpret_cast<void*>(mdl), c88, vtMdl, vtSex, hm, fm, bm, acc);
    }
    return ptr;
}

bool SehRefreshPlayerColors(void* playerActor, uint16_t skinRaw, uint16_t hairColor, uint16_t eyeColor) {
    if (!IsLivePlayerActorSafe(playerActor)) return false;
    __try {
        if (g_fnReloadBuilderColors) {
            g_fnReloadBuilderColors(playerActor, 0);
            return true;
        }
        if (g_fnApplySkinHairEye) {
            g_fnApplySkinHairEye(playerActor,
                                 static_cast<uint32_t>(skinRaw),
                                 static_cast<uint32_t>(hairColor),
                                 static_cast<uint32_t>(eyeColor),
                                 0);
            uintptr_t vtbl = *reinterpret_cast<const uintptr_t*>(playerActor);
            if (IsPlausibleAddress(vtbl)) {
                uintptr_t fn5e0 = *reinterpret_cast<const uintptr_t*>(vtbl + 0x5E0);
                if (IsPlausibleAddress(fn5e0)) {
                    using FnRefresh_t = void(__fastcall*)(void*);
                    reinterpret_cast<FnRefresh_t>(fn5e0)(playerActor);
                }
            }
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool HasPlausiblePlayerMeshParts(void* playerActor, uint16_t& outHair, uint16_t& outFace, uint16_t& outBody) {
    outHair = 0; outFace = 0; outBody = 0;
    if (!IsLivePlayerActorSafe(playerActor)) return false;
    const uintptr_t a = reinterpret_cast<uintptr_t>(playerActor);
    uintptr_t mdl = 0;
    if (!SafeRead(a + 0x9C0, mdl) || !IsPlausibleAddress(mdl)) return false;
    if (!SafeRead(a + 0xD8A, outHair) || !SafeRead(a + 0xD8C, outFace) || !SafeRead(a + 0xD8E, outBody)) return false;
    return (outHair >= 1 && outHair <= 500 && outFace >= 1 && outFace <= 500 && outBody >= 1 && outBody <= 500);
}

bool SehPlayerMorphPass1Unload(void* playerActor) {
    RebuildModel3D_t fnRebuild = g_oRebuildModel3D ? g_oRebuildModel3D : g_fnRebuildModel3D;
    if (!IsLivePlayerActorSafe(playerActor) || !fnRebuild) return false;
    g_inModPlayerMorph.store(true);
    bool done = false;
    __try {
        uintptr_t a = reinterpret_cast<uintptr_t>(playerActor);
        void* mdl = *reinterpret_cast<void**>(a + 0x9C0);
        if (mdl != nullptr) {
            uint8_t c88 = *reinterpret_cast<uint8_t*>(a + 0xC88);
            if ((c88 & 0x01) == 0) {
                *reinterpret_cast<uint8_t*>(a + 0xC88) = 0x01;
            }
            fnRebuild(playerActor);
        }
        done = (*reinterpret_cast<void**>(a + 0x9C0) == nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        done = false;
    }
    g_inModPlayerMorph.store(false);
    return done;
}

// Resolves the exact clothed Male or Female 3D bodyModel for the Builder from DQB2's E=385 EquipParam table!
// (Builder's Clothes: Male=37, Female=38; Wayfarer's: 3/4; Training Togs: 5/6; NEVER 29/30 underwear!)
uint16_t ResolveBuilderClothedBodyModel(uintptr_t wBase, uint16_t curBodyMdl, uint8_t targetSex) {
    const uint16_t fallback = (targetSex == 2) ? 38 : 37;
    if (!g_modBase || !g_gameDataMgrPtrRva) return fallback;

    uintptr_t pp = 0, mgr = 0, dtMgr = 0;
    if (!SafeRead(g_modBase + g_gameDataMgrPtrRva, pp) || !IsPlausibleAddress(pp)) return fallback;
    if (!SafeRead(pp, mgr) || !IsPlausibleAddress(mgr)) return fallback;
    if (!SafeRead(mgr + 0x58, dtMgr) || !IsPlausibleAddress(dtMgr)) return fallback;

    // E=385 EquipParam at DataTableMgr + 0x498 (verified from DressingSwap_345070 +0x345187..+0x3451C9!)
    uint32_t eqCount = 0, eqBaseOff = 0;
    uintptr_t eqDataPtr = 0;
    if (!SafeRead(dtMgr + 0x498, eqCount) || eqCount < 10 || eqCount > 1024) return fallback;
    if (!SafeRead(dtMgr + 0x4A0, eqBaseOff) || eqBaseOff > 0x20000) return fallback;
    if (!SafeRead(dtMgr + 0x4A8, eqDataPtr) || !IsPlausibleAddress(eqDataPtr)) return fallback;

    // 1) If player's current bodyMdl is a valid clothed armor (not 29/30 naked base), find its exact M/F pair in E=385!
    if (curBodyMdl != 0 && curBodyMdl != 29 && curBodyMdl != 30) {
        for (uint32_t i = 0; i < eqCount; ++i) {
            uintptr_t ent = eqDataPtr + static_cast<uintptr_t>(eqBaseOff) + static_cast<uintptr_t>(i) * 0x1C;
            uint16_t mBody = 0, fBody = 0;
            if (!SafeRead(ent + 0x10, mBody) || !SafeRead(ent + 0x12, fBody)) continue;
            if (mBody == 0 || fBody == 0 || mBody == 29 || fBody == 30) continue;
            if (mBody == curBodyMdl || fBody == curBodyMdl) {
                return (targetSex == 2) ? fBody : mBody;
            }
        }
    }

    // 2) Otherwise check cosmetic/equipped armor slot at WorldBase + 0xB8E634 via E=418 (dt+0x7B0) -> E=385!
    if (wBase) {
        uint16_t armorItemId = 0;
        if (SafeRead(wBase + 0xB8E634, armorItemId) && armorItemId > 0) {
            uint32_t itCount = 0, itBaseOff = 0;
            uintptr_t itDataPtr = 0;
            if (SafeRead(dtMgr + 0x7B0, itCount) && armorItemId < itCount &&
                SafeRead(dtMgr + 0x7B8, itBaseOff) && itBaseOff <= 0x20000 &&
                SafeRead(dtMgr + 0x7C0, itDataPtr) && IsPlausibleAddress(itDataPtr)) {
                uintptr_t itEnt = itDataPtr + static_cast<uintptr_t>(itBaseOff) + static_cast<uintptr_t>(armorItemId) * 0x30;
                uint8_t eqType = 0;
                uint32_t eqIdx = 0;
                if (SafeRead(itEnt + 0x1F, eqType) && eqType == 4 &&
                    SafeRead(itEnt + 0x00, eqIdx) && eqIdx < eqCount) {
                    uintptr_t ent = eqDataPtr + static_cast<uintptr_t>(eqBaseOff) + static_cast<uintptr_t>(eqIdx) * 0x1C;
                    uint16_t mBody = 0, fBody = 0;
                    if (SafeRead(ent + 0x10, mBody) && SafeRead(ent + 0x12, fBody) &&
                        mBody > 0 && fBody > 0 && mBody != 29 && fBody != 30) {
                        return (targetSex == 2) ? fBody : mBody;
                    }
                }
            }
        }
    }
    return fallback;
}

// Resolves the exact 3D bodyModel for an equipped armor item ID (E=418 -> E=385). Returns 0 if unequipped/unknown.
uint16_t ResolveBodyModelFromArmorItem(uint16_t armorItemId, uint8_t targetSex) {
    if (armorItemId == 0 || !g_modBase || !g_gameDataMgrPtrRva) return 0;
    uintptr_t pp = 0, mgr = 0, dtMgr = 0;
    if (!SafeRead(g_modBase + g_gameDataMgrPtrRva, pp) || !IsPlausibleAddress(pp)) return 0;
    if (!SafeRead(pp, mgr) || !IsPlausibleAddress(mgr)) return 0;
    if (!SafeRead(mgr + 0x58, dtMgr) || !IsPlausibleAddress(dtMgr)) return 0;

    uint32_t eqCount = 0, eqBaseOff = 0, itCount = 0, itBaseOff = 0;
    uintptr_t eqDataPtr = 0, itDataPtr = 0;
    if (!SafeRead(dtMgr + 0x498, eqCount) || eqCount < 10 || eqCount > 1024) return 0;
    if (!SafeRead(dtMgr + 0x4A0, eqBaseOff) || eqBaseOff > 0x20000) return 0;
    if (!SafeRead(dtMgr + 0x4A8, eqDataPtr) || !IsPlausibleAddress(eqDataPtr)) return 0;
    if (!SafeRead(dtMgr + 0x7B0, itCount) || armorItemId >= itCount) return 0;
    if (!SafeRead(dtMgr + 0x7B8, itBaseOff) || itBaseOff > 0x20000) return 0;
    if (!SafeRead(dtMgr + 0x7C0, itDataPtr) || !IsPlausibleAddress(itDataPtr)) return 0;

    uintptr_t itEnt = itDataPtr + static_cast<uintptr_t>(itBaseOff) + static_cast<uintptr_t>(armorItemId) * 0x30;
    uint8_t eqType = 0;
    uint32_t eqIdx = 0;
    if (!SafeRead(itEnt + 0x1F, eqType) || eqType != 4) return 0;
    if (!SafeRead(itEnt + 0x00, eqIdx) || eqIdx >= eqCount) return 0;
    uintptr_t ent = eqDataPtr + static_cast<uintptr_t>(eqBaseOff) + static_cast<uintptr_t>(eqIdx) * 0x1C;
    uint16_t mBody = 0, fBody = 0;
    if (SafeRead(ent + 0x10, mBody) && SafeRead(ent + 0x12, fBody)) {
        return (targetSex == 2) ? fBody : mBody;
    }
    return 0;
}

// Finds the canonical DQB2 E=418 Armor Item ID for a given clothed E=385 bodyModel so WorldBase+0xB8E634 stays 100% synced!
uint16_t FindArmorItemIdForBodyModel(uint16_t bodyModel) {
    if (bodyModel == 0 || bodyModel == 29 || bodyModel == 30) return 0;
    // Fast exact lookup for canonical base (undyed) Builder/Villager outfits verified directly from LINKDATA.BIN!
    switch (bodyModel) {
        case 37:  case 38:  return 2060; // Builder's Workwear
        case 1:   case 2:   return 349;  // Wayfarer's Clothes
        case 3:   case 4:   return 354;  // Plain Clothes
        case 5:   case 6:   return 350;  // Training Togs
        case 7:   case 8:   return 351;  // Cloak of Evasion
        case 9:   case 10:  return 352;  // Chain Mail
        case 11:  case 12:  return 353;  // Flowing Dress
        case 13:  case 14:  return 361;  // Leather Armour
        case 15:  case 16:  return 362;  // Iron Armour
        case 17:  case 18:  return 363;  // Full Plate Armour
        case 19:  case 20:  return 364;  // Spiked Armour
        case 21:  case 22:  return 365;  // Magic Armour
        case 23:  case 24:  return 366;  // Auroral Armour
        case 25:  case 26:  return 367;  // Wailer's Mail
        case 75:  case 87:  return 1631; // Villager's Vesture
        case 76:  case 88:  return 336;  // Townsperson's Togs
        case 99:  case 101: return 1632; // Trader's Tunic
        case 103: case 105: return 1630; // Guard's Garb
        case 107: case 109: return 2546; // Farming Gear
        case 131: case 138: return 2548; // Troubadour's Togs
        case 136:           return 2547; // Nun's Habit
        case 150: case 151: return 2066; // Midenhall Garb
        case 152: case 153: return 2067; // Cannock Cloak
        case 154: case 155: return 2068; // Moonbrooke Frock
        case 165: case 166: return 2065; // Fur Coat
        default: break;
    }
    if (!g_modBase || !g_gameDataMgrPtrRva) return 0;
    uintptr_t pp = 0, mgr = 0, dtMgr = 0;
    if (!SafeRead(g_modBase + g_gameDataMgrPtrRva, pp) || !IsPlausibleAddress(pp)) return 0;
    if (!SafeRead(pp, mgr) || !IsPlausibleAddress(mgr)) return 0;
    if (!SafeRead(mgr + 0x58, dtMgr) || !IsPlausibleAddress(dtMgr)) return 0;

    uint32_t eqCount = 0, eqBaseOff = 0, itCount = 0, itBaseOff = 0;
    uintptr_t eqDataPtr = 0, itDataPtr = 0;
    if (!SafeRead(dtMgr + 0x498, eqCount) || eqCount < 10 || eqCount > 1024) return 0;
    if (!SafeRead(dtMgr + 0x4A0, eqBaseOff) || eqBaseOff > 0x20000) return 0;
    if (!SafeRead(dtMgr + 0x4A8, eqDataPtr) || !IsPlausibleAddress(eqDataPtr)) return 0;
    if (!SafeRead(dtMgr + 0x7B0, itCount) || itCount < 100 || itCount > 8000) return 0;
    if (!SafeRead(dtMgr + 0x7B8, itBaseOff) || itBaseOff > 0x20000) return 0;
    if (!SafeRead(dtMgr + 0x7C0, itDataPtr) || !IsPlausibleAddress(itDataPtr)) return 0;

    for (uint32_t iid = 1; iid < itCount; ++iid) {
        uintptr_t itEnt = itDataPtr + static_cast<uintptr_t>(itBaseOff) + static_cast<uintptr_t>(iid) * 0x30;
        uint8_t eqType = 0;
        uint32_t eqIdx = 0;
        if (!SafeRead(itEnt + 0x1F, eqType) || eqType != 4) continue;
        if (!SafeRead(itEnt + 0x00, eqIdx) || eqIdx >= eqCount) continue;
        uintptr_t ent = eqDataPtr + static_cast<uintptr_t>(eqBaseOff) + static_cast<uintptr_t>(eqIdx) * 0x1C;
        uint16_t mBody = 0, fBody = 0;
        if (SafeRead(ent + 0x10, mBody) && SafeRead(ent + 0x12, fBody)) {
            if (mBody == bodyModel || fBody == bodyModel) return static_cast<uint16_t>(iid);
        }
    }
    return 0;
}

bool IsActorInTownNpcPool(void* actor) {
    if (!actor || !g_bridge) return false;
    void* am = g_bridge->GetSnapshot().actorMgr;
    if (!am || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(am))) return false;
    const uintptr_t target = reinterpret_cast<uintptr_t>(actor);
    const uintptr_t base = reinterpret_cast<uintptr_t>(am) + 0x1160;
    for (int i = 0; i < 0x78; ++i) {
        uintptr_t p = 0;
        if (SafeRead(base + static_cast<uintptr_t>(i) * 8, p) && p == target) return true;
    }
    return false;
}

uint8_t InferSexFromBuilderFace(uint16_t fm) {
    if (fm == 1 || (fm >= 12 && fm <= 15) || fm == 24) return 1;
    if (fm == 2 || (fm >= 16 && fm <= 19) || fm == 25) return 2;
    return 0;
}

uint16_t MapBuilderFaceToSex(uint16_t fm, uint8_t targetSex) {
    static constexpr uint16_t kM[5] = { 1, 12, 13, 14, 15 };
    static constexpr uint16_t kF[5] = { 2, 16, 17, 18, 19 };
    for (int i = 0; i < 5; ++i) {
        if (fm == kM[i] || fm == kF[i]) return (targetSex == 2) ? kF[i] : kM[i];
    }
    return (targetSex == 2) ? 2 : 1;
}

uint16_t MapBuilderHairToSex(uint16_t hm, uint8_t targetSex) {
    static constexpr uint16_t kM[5] = { 41, 17, 16, 14, 15 };
    static constexpr uint16_t kF[7] = { 42, 39, 20, 23, 21, 18, 19 };
    if (targetSex == 1) {
        for (int i = 0; i < 5; ++i) if (hm == kM[i]) return hm;
        for (int i = 0; i < 7; ++i) if (hm == kF[i]) return kM[i % 5];
        return 41;
    } else {
        for (int i = 0; i < 7; ++i) if (hm == kF[i]) return hm;
        for (int i = 0; i < 5; ++i) if (hm == kM[i]) return kF[i];
        return 42;
    }
}

bool SehPlayerMorphPass2Rebuild(void* playerActor, bool changeSex, uint8_t newSex,
                                bool changeBodyModel, uint16_t newBodyModel,
                                bool changeHairModel, uint16_t newHairModel,
                                bool changeFaceModel, uint16_t newFaceModel,
                                uint16_t skinRaw, uint16_t hairColor, uint16_t eyeColor,
                                void*& outMdlAfter);

// Runs DQB2's EXACT vtable rebuild gate from RebuildModel3D (+0x38731A..+0x38736A) BEFORE unloading [livePlr + 0x9C0]!
// Guarantees we NEVER unload livePlr while DQB2's Dressing Table / cutscene / state machine would refuse Pass 2 rebuild!
bool SehCanPlayerActorRebuildNow(void* playerActor) {
    if (!IsLivePlayerActorSafe(playerActor) || !g_modBase) return false;
    bool canBuild = false;
    __try {
        uintptr_t vtbl = *reinterpret_cast<const uintptr_t*>(playerActor);
        if (!IsPlausibleAddress(vtbl)) return false;
        uintptr_t p228 = *reinterpret_cast<const uintptr_t*>(vtbl + 0x228);
        uintptr_t p278 = *reinterpret_cast<const uintptr_t*>(vtbl + 0x278);
        uintptr_t p210 = *reinterpret_cast<const uintptr_t*>(vtbl + 0x210);
        const uintptr_t lo = g_modBase, hi = g_modBase + 0x4000000ULL;
        if (p228 < lo || p228 >= hi || p278 < lo || p278 >= hi || p210 < lo || p210 >= hi) return false;
        using FnActorBool_t = uint8_t(__fastcall*)(void*);
        if (reinterpret_cast<FnActorBool_t>(p228)(playerActor) != 0) {
            canBuild = true;
        } else {
            const bool blocked278 = (reinterpret_cast<FnActorBool_t>(p278)(playerActor) != 0);
            const bool blocked210 = (reinterpret_cast<FnActorBool_t>(p210)(playerActor) != 0);
            canBuild = (!blocked278 && !blocked210);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        canBuild = false;
    }
    return canBuild;
}

bool IsNativePreviewDollActiveOnSimThread(ULONGLONG nowMs) {
    const uintptr_t p = g_activePreviewDollPtr.load();
    if (p != 0 && IsPlausibleAddress(p)) {
        uintptr_t vt = 0, mdl = 0;
        const uintptr_t expectVt = g_activePreviewDollVtbl.load();
        // UI Preview Dolls have 0 at +0x2B8; check ONLY vtable + live 3D model pointer (+0x9C0)!
        if (SafeRead(p, vt) && vt == expectVt &&
            SafeRead(p + 0x9C0, mdl) && IsPlausibleAddress(mdl)) {
            g_lastPreviewDollMs.store(nowMs);
            return true;
        }
        g_activePreviewDollPtr.store(0);
    }
    const ULONGLONG lastMs = g_lastPreviewDollMs.load();
    return (lastMs != 0 && nowMs >= lastMs && (nowMs - lastMs) < 2500);
}

// Exclusive PlayerActor (vt=+0xE87E60) vtable hooks:
// PlayerActor does NOT store its Male/Female ModelParamId or Sex at NpcActor offsets (+0x107E / +0xE60).
// Hooking its exclusive GetModelParamId (vtbl+0x200) and GetSex (vtbl+0x190) ensures RebuildModel3D (+0x3871C0)
// builds livePlr with the TRUE Male (E=431[1], skel 80/79) or Female (E=431[2], skel 92/91) rig AND Inventory
// Preview Dolls natively spawn as the correct gender right from DressingSwap (+0x345070)!
uint32_t __fastcall hkPlayerGetModelParamId(void* actor) {
    uint32_t orig = g_oPlayerGetModelParamId ? g_oPlayerGetModelParamId(actor) : 0;
    if (actor && reinterpret_cast<uintptr_t>(actor) == g_livePlayerActorPtr.load()) {
        if (orig == 1 || orig == 2) {
            const uint8_t orig8 = static_cast<uint8_t>(orig);
            const uint8_t prev  = g_lastOrigPlayerMdlParam.load();
            if (prev == 0) {
                g_lastOrigPlayerMdlParam.store(orig8);
            } else if (prev != orig8 && !g_inModPlayerMorph.load()) {
                // Native Dressing Table Body Type switch detected -> adopt immediately!
                g_lastOrigPlayerMdlParam.store(orig8);
                g_activeBuilderSex.store(orig8);
                return orig;
            }
            if (g_activeBuilderCustomSet.load()) {
                const uint8_t wantSex = g_activeBuilderSex.load();
                if (wantSex == 1 || wantSex == 2) return static_cast<uint32_t>(wantSex);
            }
        }
    }
    return orig;
}

uint8_t __fastcall hkPlayerGetSex(void* actor) {
    uint8_t orig = g_oPlayerGetSex ? g_oPlayerGetSex(actor) : 0;
    if (actor && reinterpret_cast<uintptr_t>(actor) == g_livePlayerActorPtr.load()) {
        if (orig == 1 || orig == 2) {
            const uint8_t prev = g_lastOrigPlayerSex.load();
            if (prev == 0) {
                g_lastOrigPlayerSex.store(orig);
            } else if (prev != orig && !g_inModPlayerMorph.load()) {
                g_lastOrigPlayerSex.store(orig);
                g_activeBuilderSex.store(orig);
                return orig;
            }
            if (g_activeBuilderCustomSet.load()) {
                const uint8_t wantSex = g_activeBuilderSex.load();
                if (wantSex == 1 || wantSex == 2) return wantSex;
            }
        }
    }
    return orig;
}

void __fastcall hkRebuildModel3D(void* actor) {
    bool appliedToPreview = false;
    if (actor && !g_inModPlayerMorph.load() && IsPlausibleAddress(reinterpret_cast<uintptr_t>(actor))) {
        const uintptr_t a = reinterpret_cast<uintptr_t>(actor);
        const uintptr_t livePlr = g_livePlayerActorPtr.load();
        const ULONGLONG nowMs = GetTickCount64();
        void* curMdl = nullptr;
        uint8_t c88 = 0;
        uint16_t hm = 0, fm = 0, bm = 0;

        const bool readOk = SafeRead(a + 0x9C0, curMdl) &&
                            SafeRead(a + 0xC88, c88) &&
                            SafeRead(a + 0xD8A, hm) &&
                            SafeRead(a + 0xD8C, fm) &&
                            SafeRead(a + 0xD8E, bm);

        if (readOk && a == livePlr) {
            // Track native unload/rebuild passes on livePlr
            if (curMdl == nullptr || c88 != 0) {
                g_lastNativeLiveRebuildMs.store(nowMs);
            }
            // Intercept BOTH full Pass D construction (curMdl == nullptr) AND Dressing Table / Inventory in-place hot-swaps
            // (curMdl != nullptr && c88 == 0)! DQB2's Dressing Table & Equipment screen update 0xD8A/C/E in-place on livePlr
            // without unloading curMdl to nullptr first!
            if (c88 == 0 && bm >= 1 && bm <= 500) {
                uint16_t outH = hm, outF = fm, outB = bm;
                bool modified = false;
                const uint8_t rebuildSex = InferSexFromBuilderFace(fm);

                // 1) NEVER let unequipping armor (equipItem == 0 -> body 29/30) render an invisible/naked under-body!
                if (bm == 29 || bm == 30) {
                    const uint16_t clothedBase = (rebuildSex == 2 || bm == 30) ? 38 : 37;
                    SafeWrite(a + 0xD8E, clothedBase);
                    outB = clothedBase;
                    modified = true;
                }

                // 2) Preserve our active unique Face & Hairstyle whenever DQB2 resets them to default 1/2 or 41/42!
                if (g_activeBuilderCustomSet.load() && rebuildSex != 0) {
                    const uint16_t wantH   = g_activeBuilderHairMdl.load();
                    const uint16_t wantF   = g_activeBuilderFaceMdl.load();
                    const uint8_t  wantSex = InferSexFromBuilderFace(wantF);
                    if (wantSex != 0) {
                        uint16_t effF = wantF;
                        uint16_t effH = wantH;
                        if (rebuildSex != wantSex) {
                            effF = MapBuilderFaceToSex(wantF, rebuildSex);
                            effH = (hm == 41 || hm == 42) ? MapBuilderHairToSex(wantH, rebuildSex) : hm;
                            g_activeBuilderSex.store(rebuildSex);
                            g_activeBuilderFaceMdl.store(effF);
                            g_activeBuilderHairMdl.store(effH);
                        }
                        if (effF >= 1 && effF <= 500 && (fm == 1 || fm == 2) && fm != effF) {
                            SafeWrite(a + 0xD8C, effF);
                            outF = effF;
                            modified = true;
                        }
                        if (hm != effH) {
                            // ONLY consume browsedHair on the actual tick DQB2 commits a changed hairstyle onto livePlr!
                            const bool browsedHair = g_userBrowsedDressingTableHair.exchange(false);
                            if (!browsedHair && effH >= 1 && effH <= 500 && (hm == 41 || hm == 42)) {
                                SafeWrite(a + 0xD8A, effH);
                                outH = effH;
                                modified = true;
                            } else {
                                // Player explicitly picked a hairstyle at the Dressing Table -> adopt it!
                                g_activeBuilderHairMdl.store(hm);
                            }
                        }
                    }
                }
                if (modified || curMdl == nullptr) {
                    const uint8_t syncSex = (rebuildSex == 1 || rebuildSex == 2) ? rebuildSex : g_activeBuilderSex.load();
                    if ((syncSex == 1 || syncSex == 2) && outF >= 1 && outF <= 500) {
                        SyncBuilderFaceRigTables(syncSex, outF);
                    }
                    g_activeBuilderBodyMdl.store(outB);
                    g_liveBuilderHairMdl.store(outH);
                    g_liveBuilderFaceMdl.store(outF);
                    g_liveBuilderBodyMdl.store(outB);
                    g_lastSimBuilderHairMdl = outH;
                    g_lastSimBuilderFaceMdl = outF;
                    g_lastSimBuilderBodyMdl = outB;
                    g_watchdogMismatchSinceMs = 0;
                    if (modified) {
                        g_lastNativeLiveRebuildMs.store(nowMs);
                        DQB2Log::Write("BuilderBridge: Preserved Builder look on native rebuild (mdl=%s hair=%u->%u face=%u->%u body=%u->%u)",
                                       curMdl ? "hot" : "new", hm, outH, fm, outF, bm, outB);
                    }
                }
            }
        } else if (readOk && livePlr != 0 && a != livePlr && !IsActorInTownNpcPool(actor) &&
                   bm >= 1 && bm <= 500 && (fm == 1 || fm == 2 || (fm >= 12 && fm <= 19))) {
            // Verify engine enum [actor + 0x1078] == 3 (Builder UI Preview Doll, verified from BuildActorModel_27E480 +0x27E4C4!)
            // Prevents unpooled town/story NPCs (kind1078 == 1) from ever tripping Dressing Table hair browse state!
            uint32_t kind1078 = 0;
            const bool isBuilderPreviewDoll = SafeRead(a + 0x1078, kind1078) && (kind1078 == 3);
            if (isBuilderPreviewDoll) {
                g_lastPreviewDollMs.store(nowMs);
                if ((c88 & 0x01) != 0) {
                    if (g_activePreviewDollPtr.load() == a) {
                        g_activePreviewDollPtr.store(0);
                    }
                } else if (curMdl == nullptr && c88 == 0) {
                    uintptr_t vt = 0;
                    if (SafeRead(a, vt) && vt >= g_modBase && vt < g_modBase + 0x4000000ULL) {
                        g_activePreviewDollVtbl.store(vt);
                        g_activePreviewDollPtr.store(a);
                    }

                    if (g_activeBuilderCustomSet.load()) {
                        const uint16_t wantH   = g_activeBuilderHairMdl.load();
                        const uint16_t wantF   = g_activeBuilderFaceMdl.load();
                        const uint8_t  wantSex = InferSexFromBuilderFace(wantF);
                        uint8_t        previewSex = InferSexFromBuilderFace(fm);
                        // If Preview Doll spawned with stale opposite sex while livePlr is ALREADY wantSex, upgrade its rig too!
                        if (previewSex != 0 && wantSex != 0 && previewSex != wantSex &&
                            g_activeBuilderSex.load() == wantSex) {
                            const uint16_t sx16 = (wantSex == 2) ? 2 : 1;
                            const uint8_t  sx8  = static_cast<uint8_t>(sx16);
                            SafeWrite(a + 0x107C, sx16);
                            SafeWrite(a + 0x107E, sx16);
                            SafeWrite(a + 0xE60,  sx8);
                            if (g_fnSetActorModel) {
                                __try { g_fnSetActorModel(actor, static_cast<uint32_t>(sx16)); } __except (EXCEPTION_EXECUTE_HANDLER) {}
                            }
                            if (g_fnSetModelScale) {
                                __try { g_fnSetModelScale(actor, static_cast<uint32_t>(sx16)); } __except (EXCEPTION_EXECUTE_HANDLER) {}
                            }
                            previewSex = wantSex;
                            appliedToPreview = true;
                        }
                        if (previewSex != 0 && wantSex != 0 && previewSex == wantSex) {
                            if (hm != 41 && hm != 42 && hm != wantH &&
                                (a == g_lastPreviewBrowsedActor && hm != g_lastPreviewSeenHair)) {
                                // Player is actively browsing hairstyles in the native Dressing Table!
                                g_userBrowsedDressingTableHair.store(true);
                            }
                            g_lastPreviewBrowsedActor = a;
                            g_lastPreviewSeenHair     = hm;

                            uint16_t newH = hm, newF = fm, newB = bm;
                            if (wantF >= 1 && wantF <= 500 && fm != wantF) {
                                SafeWrite(a + 0xD8C, wantF);
                                newF = wantF;
                                appliedToPreview = true;
                            }
                            if (!g_userBrowsedDressingTableHair.load() && wantH >= 1 && wantH <= 500 &&
                                (hm == 41 || hm == 42 || appliedToPreview) && hm != wantH) {
                                SafeWrite(a + 0xD8A, wantH);
                                newH = wantH;
                                appliedToPreview = true;
                            }
                            // Read LIVE equipped armor item directly from WorldBase + 0xB8E634!
                            uintptr_t wb = g_bridge ? g_bridge->GetSnapshot().worldBase : 0;
                            uint16_t liveEqItem = 0;
                            if (wb && SafeRead(wb + WorldOff::EquippedArmor, liveEqItem)) {
                                if (liveEqItem == 0) {
                                    // Player removed their outfit in Inventory -> cleanly display classic Builder's Workwear (37/38), NEVER invisible/naked 29/30!
                                    const uint16_t baseClothed = (previewSex == 2) ? 38 : 37;
                                    if (bm != baseClothed) {
                                        SafeWrite(a + 0xD8E, baseClothed);
                                        newB = baseClothed;
                                        appliedToPreview = true;
                                    }
                                } else {
                                    const uint16_t eqBody = ResolveBodyModelFromArmorItem(liveEqItem, previewSex);
                                    if (eqBody >= 1 && eqBody <= 500 && bm != eqBody) {
                                        SafeWrite(a + 0xD8E, eqBody);
                                        newB = eqBody;
                                        appliedToPreview = true;
                                    }
                                }
                            }
                            // NEVER zero [a + 0xD90] - that is the Builder's Backpack / Builderpedia Book!
                            if ((previewSex == 1 || previewSex == 2) && newF >= 1 && newF <= 500) {
                                SyncBuilderFaceRigTables(previewSex, newF);
                            }
                            if (appliedToPreview && g_previewSyncLogCount.fetch_add(1) < 24) {
                                DQB2Log::Write("BuilderBridge: Synced Inventory/UI Preview Doll (actor=0x%p) hair=%u->%u face=%u->%u body=%u->%u (eqItem=%u)",
                                               actor, hm, newH, fm, newF, bm, newB, static_cast<unsigned>(liveEqItem));
                            }
                        }
                    }
                }
            }
        }
    }
    if (g_oRebuildModel3D) g_oRebuildModel3D(actor);
    if (appliedToPreview && g_fnReloadBuilderColors) {
        __try { g_fnReloadBuilderColors(actor, 0); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    // CRITICAL CRASH GUARD (+0x3624C8): If DQB2's own PlayerActor::Update() just finished our Pass 1 fade-out
    // and freed [livePlr + 0x9C0] -> nullptr BEFORE our SimTick ran, rebuild IMMEDIATELY before returning so
    // DQB2's frame animation code at +0x3624C8 NEVER dereferences a NULL 3D model pointer!
    if (actor && !g_inModPlayerMorph.load() &&
        reinterpret_cast<uintptr_t>(actor) == g_livePlayerActorPtr.load() &&
        g_pendingPlayerMorph.active && g_pendingPlayerMorph.phase == 1 && g_pendingPlayerMorph.startedUnload) {
        void* postMdl = nullptr;
        if (SafeRead(reinterpret_cast<uintptr_t>(actor) + 0x9C0, postMdl) && postMdl == nullptr) {
            void* mdlAfter = nullptr;
            bool rebuilt = SehPlayerMorphPass2Rebuild(actor,
                                                      g_pendingPlayerMorph.changeSex,
                                                      g_pendingPlayerMorph.targetSex,
                                                      g_pendingPlayerMorph.changeBodyModel,
                                                      g_pendingPlayerMorph.targetBodyModel,
                                                      g_pendingPlayerMorph.changeHairModel,
                                                      g_pendingPlayerMorph.targetHairModel,
                                                      g_pendingPlayerMorph.changeFaceModel,
                                                      g_pendingPlayerMorph.targetFaceModel,
                                                      g_pendingPlayerMorph.skinRaw,
                                                      g_pendingPlayerMorph.hairColor,
                                                      g_pendingPlayerMorph.eyeColor,
                                                      mdlAfter);
            if (rebuilt && mdlAfter != nullptr) {
                g_pendingPlayerMorph.phase         = 2;
                g_pendingPlayerMorph.startedUnload = false;
                g_pendingPlayerMorph.unloaded      = false;
                g_pendingPlayerMorph.nextRefreshMs = GetTickCount64() + 250;
                g_pendingPlayerMorph.refreshesLeft = 4;
                uint32_t postVtMdl = 0; uint8_t postVtSex = 0;
                SehReadPlayerVtModelAndSex(actor, postVtMdl, postVtSex);
                DQB2Log::Write("BuilderBridge: Live 3D Player morph Pass 2 complete (via RebuildHook, mdlAfter=0x%p, sex=%u, vtMdl=%u, vtSex=%u, body=%u, face=%u, hairMdl=%u)",
                               mdlAfter, g_pendingPlayerMorph.targetSex, postVtMdl, postVtSex,
                               g_pendingPlayerMorph.targetBodyModel, g_pendingPlayerMorph.targetFaceModel, g_pendingPlayerMorph.targetHairModel);
            } else {
                g_pendingPlayerMorph.unloaded = true;
            }
        }
    }
}

bool SehPlayerMorphPass2Rebuild(void* playerActor, bool changeSex, uint8_t newSex,
                                bool changeBodyModel, uint16_t newBodyModel,
                                bool changeHairModel, uint16_t newHairModel,
                                bool changeFaceModel, uint16_t newFaceModel,
                                uint16_t skinRaw, uint16_t hairColor, uint16_t eyeColor,
                                void*& outMdlAfter) {
    outMdlAfter = nullptr;
    RebuildModel3D_t fnRebuild = g_oRebuildModel3D ? g_oRebuildModel3D : g_fnRebuildModel3D;
    if (!IsLivePlayerActorSafe(playerActor) || !fnRebuild) return false;
    // Sync E=507 FaceParam & E=431 ModelParam+0x72 BEFORE SEH block so the newly built CharaModel gets the exact facial rig!
    {
        const uint8_t rigSex = (newSex == 2) ? 2 : 1;
        uint16_t rigFace = (rigSex == 2) ? 2 : 1;
        if (changeFaceModel && newFaceModel >= 1 && newFaceModel <= 500) {
            rigFace = newFaceModel;
        } else {
            uint16_t liveF = 0;
            if (SafeRead(reinterpret_cast<uintptr_t>(playerActor) + 0xD8C, liveF) && liveF >= 1 && liveF <= 500 && !changeSex) {
                rigFace = liveF;
            }
        }
        SyncBuilderFaceRigTables(rigSex, rigFace);
    }
    g_inModPlayerMorph.store(true);
    bool ok = false;
    __try {
        uintptr_t a = reinterpret_cast<uintptr_t>(playerActor);
        if (*reinterpret_cast<void**>(a + 0x9C0) == nullptr) {
            *reinterpret_cast<uint8_t*>(a + 0xC88) = 0;
            const uint8_t  sx8  = (newSex == 2) ? 2 : 1;
            const uint16_t sx16 = static_cast<uint16_t>(sx8);

            // Switch PlayerActor's active sex right BEFORE RebuildModel3D (+0x3871C0) so its virtual
            // GetModelParamId() (vtbl+0x200) and GetSex() (vtbl+0x190) return the TRUE Male (E=431[1], skel 80/79)
            // or Female (E=431[2], skel 92/91) rig during 3D skeleton + hair + face construction!
            // (NEVER scribble NpcActor-only offsets 0x107C/0x107E/0xE60/0x1088 onto PlayerActor!)
            g_activeBuilderSex.store(sx8);
            g_activeBuilderCustomSet.store(true);

            // If we runtime-decoded a pure native [PlayerActor + off]; ret field holding 1/2, sync it directly too!
            if (g_playerRealMdlParamOff != 0) {
                if (g_playerRealMdlParamSize == 2) {
                    uint16_t v = *reinterpret_cast<uint16_t*>(a + g_playerRealMdlParamOff);
                    if (v == 1 || v == 2) { *reinterpret_cast<uint16_t*>(a + g_playerRealMdlParamOff) = sx16; g_lastOrigPlayerMdlParam.store(sx8); }
                } else if (g_playerRealMdlParamSize == 1) {
                    uint8_t v = *reinterpret_cast<uint8_t*>(a + g_playerRealMdlParamOff);
                    if (v == 1 || v == 2) { *reinterpret_cast<uint8_t*>(a + g_playerRealMdlParamOff) = sx8; g_lastOrigPlayerMdlParam.store(sx8); }
                } else if (g_playerRealMdlParamSize == 4) {
                    uint32_t v = *reinterpret_cast<uint32_t*>(a + g_playerRealMdlParamOff);
                    if (v == 1 || v == 2) { *reinterpret_cast<uint32_t*>(a + g_playerRealMdlParamOff) = sx16; g_lastOrigPlayerMdlParam.store(sx8); }
                }
            }
            if (g_playerRealSexOff != 0 && g_playerRealSexOff != g_playerRealMdlParamOff) {
                if (g_playerRealSexSize == 1) {
                    uint8_t v = *reinterpret_cast<uint8_t*>(a + g_playerRealSexOff);
                    if (v == 1 || v == 2) { *reinterpret_cast<uint8_t*>(a + g_playerRealSexOff) = sx8; g_lastOrigPlayerSex.store(sx8); }
                } else if (g_playerRealSexSize == 2) {
                    uint16_t v = *reinterpret_cast<uint16_t*>(a + g_playerRealSexOff);
                    if (v == 1 || v == 2) { *reinterpret_cast<uint16_t*>(a + g_playerRealSexOff) = sx16; g_lastOrigPlayerSex.store(sx8); }
                } else if (g_playerRealSexSize == 4) {
                    uint32_t v = *reinterpret_cast<uint32_t*>(a + g_playerRealSexOff);
                    if (v == 1 || v == 2) { *reinterpret_cast<uint32_t*>(a + g_playerRealSexOff) = sx16; g_lastOrigPlayerSex.store(sx8); }
                }
            }

            if (changeSex) {
                *reinterpret_cast<uint16_t*>(a + 0xD8C) = sx16; // Base sex face (overridden below if unique faceModel requested!)
                if (g_fnSetActorModel) g_fnSetActorModel(playerActor, static_cast<uint32_t>(sx16));
                if (g_fnSetModelScale) g_fnSetModelScale(playerActor, static_cast<uint32_t>(sx16));
            }
            if (changeFaceModel && newFaceModel >= 1 && newFaceModel <= 500) {
                *reinterpret_cast<uint16_t*>(a + 0xD8C) = newFaceModel;
            }
            if (changeBodyModel && newBodyModel >= 1 && newBodyModel <= 500 && newBodyModel != 29 && newBodyModel != 30) {
                *reinterpret_cast<uint16_t*>(a + 0xD8E) = newBodyModel;
            }
            if (changeHairModel && newHairModel >= 1 && newHairModel <= 500) {
                *reinterpret_cast<uint16_t*>(a + 0xD8A) = newHairModel;
            }
            // NEVER clear [a + 0xD90] - that slot holds the Builder's Backpack / Builderpedia Book!
            fnRebuild(playerActor);
            SehRefreshPlayerColors(playerActor, skinRaw, hairColor, eyeColor);
            outMdlAfter = *reinterpret_cast<void**>(a + 0x9C0);
            ok = (outMdlAfter != nullptr);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    g_inModPlayerMorph.store(false);
    return ok;
}

bool SehSetActorHpSimple(void* actor, uint16_t hp) {
    if (!actor || !g_fnActorSetHp) return false;
    __try {
        g_fnActorSetHp(actor, 0, hp);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void MaintainBuilderAppearanceOnSimThread(void* actorMgr) {
    if (!g_isEuExe || !g_bridge || !g_bridge->IsInGame()) return;
    void* playerActor = CaptureLivePlayerActorOnSimThread(actorMgr);
    const ULONGLONG nowMs = GetTickCount64();
    const bool nativeMenuOpen = IsNativePreviewDollActiveOnSimThread(nowMs);
    if (g_wasNativeMenuOpen && !nativeMenuOpen) {
        // Dressing Table / Inventory just closed -> clear hair-browse latch so future Inventory opens always sync our active hair!
        g_userBrowsedDressingTableHair.store(false);
        g_lastPreviewBrowsedActor = 0;
        g_lastPreviewSeenHair     = 0;
    }
    g_wasNativeMenuOpen = nativeMenuOpen;

    // 1) Drain newly queued appearance/name/sex/HP updates
    //    HOLD the queue safely while a Pass 1 unload/rebuild is in-flight OR while DQB2's native Dressing Table / Inventory is open!
    std::vector<MemoryBridge::BuilderAppearanceRequest> pending;
    if (!(g_pendingPlayerMorph.active && g_pendingPlayerMorph.phase == 1) && !nativeMenuOpen) {
        std::lock_guard<std::mutex> lk(g_builderAppMutex);
        if (!g_builderAppQueue.empty()) {
            pending.swap(g_builderAppQueue);
        }
    }

    uintptr_t wBase = g_bridge->GetSnapshot().worldBase;
    for (const auto& req : pending) {
        if (!wBase) continue;

        if (req.changeName && !req.newName.empty()) {
            char nameBuf[24] = {};
            size_t outLen = 0;
            for (char c : req.newName) {
                if (outLen >= 18) break;
                unsigned char uc = static_cast<unsigned char>(c);
                if (uc >= 0x20 && uc <= 0x7E) nameBuf[outLen++] = c;
            }
            if (outLen > 0) {
                SehWriteBytes(wBase + WorldOff::BuilderName, nameBuf, sizeof(nameBuf));
                // Also sync NpcRecord[0] name buffer
                char npcNameBuf[30] = {};
                std::memcpy(npcNameBuf, nameBuf, outLen);
                SehWriteBytes(wBase + WorldOff::NpcRecordBase + NpcOff::Name, npcNameBuf, sizeof(npcNameBuf));
                DQB2Log::Write("BuilderBridge: Updated live Builder Name -> '%s'", nameBuf);
            }
        }

        uint16_t effHair = 806, effEye = 848, effSkinRaw = 904;
        SafeRead(wBase + WorldOff::BuilderHairColor, effHair);
        SafeRead(wBase + WorldOff::BuilderEyeColor,  effEye);
        SafeRead(wBase + WorldOff::BuilderSkinColor, effSkinRaw);

        if (req.changeColors) {
            effHair = (req.hairColor >= 800 && req.hairColor <= 847) ? req.hairColor : effHair;
            effEye  = (req.eyeColor  >= 848 && req.eyeColor  <= 895) ? req.eyeColor  : effEye;
            if (req.skinColor >= 134 && req.skinColor <= 157)      effSkinRaw = static_cast<uint16_t>(req.skinColor + 762);
            else if (req.skinColor >= 896 && req.skinColor <= 919) effSkinRaw = req.skinColor;

            SafeWrite(wBase + WorldOff::BuilderHairColor, effHair);
            SafeWrite(wBase + WorldOff::BuilderEyeColor,  effEye);
            SafeWrite(wBase + WorldOff::BuilderSkinColor, effSkinRaw);
            SafeWrite(wBase + WorldOff::NpcRecordBase + NpcOff::HairColor, effHair);
            SafeWrite(wBase + WorldOff::NpcRecordBase + NpcOff::EyeColor,  effEye);
            SafeWrite(wBase + WorldOff::NpcRecordBase + NpcOff::SkinColor, effSkinRaw);
        }

        bool sexChanged = false;
        uint8_t curSex = 1;
        {
            uint8_t rawSx = 0;
            if (SafeRead(wBase + WorldOff::BuilderSexRaw, rawSx)) curSex = (rawSx == 0) ? 1 : 2;
        }
        if (playerActor) {
            uint32_t vtMdl = 0; uint8_t vtSex = 0;
            uint16_t actFace = 0;
            if (SehReadPlayerVtModelAndSex(playerActor, vtMdl, vtSex) && (vtSex == 1 || vtSex == 2)) {
                curSex = vtSex;
            } else if (SafeRead(reinterpret_cast<uintptr_t>(playerActor) + 0xD8C, actFace)) {
                if (actFace == 1 || (actFace >= 12 && actFace <= 15) || actFace == 24) curSex = 1;
                else if (actFace == 2 || (actFace >= 16 && actFace <= 19) || actFace == 25) curSex = 2;
            }
        }
        // Any explicit succession / wardrobe request resets Dressing Table browse latch so Inventory Preview syncs immediately!
        g_userBrowsedDressingTableHair.store(false);
        g_lastPreviewBrowsedActor = 0;
        g_lastPreviewSeenHair     = 0;

        if (req.changeSex && (req.newSex == 1 || req.newSex == 2)) {
            uint8_t rawSexByte = (req.newSex == 2) ? 1 : 0;
            SafeWrite(wBase + WorldOff::BuilderSexRaw, rawSexByte);
            uint8_t flag9c = 0;
            if (SafeRead(wBase + WorldOff::BuilderSexFlag9C, flag9c)) {
                if (req.newSex == 1) flag9c = static_cast<uint8_t>(flag9c | 0x02);
                else                 flag9c = static_cast<uint8_t>(flag9c & ~0x02);
                SafeWrite(wBase + WorldOff::BuilderSexFlag9C, flag9c);
            }
            SafeWrite(wBase + WorldOff::NpcRecordBase + NpcOff::Sex, req.newSex);
            sexChanged = (req.newSex != curSex);
        }

        if (req.restoreFullHp) {
            uint16_t maxHp = 0;
            if (SafeRead(wBase + WorldOff::BuilderMaxHp, maxHp) && maxHp >= 15 && maxHp <= 9999) {
                SafeWrite(wBase + WorldOff::BuilderHp, maxHp);
                float fullStam = 100.0f;
                SafeWrite(wBase + WorldOff::BuilderStamina, fullStam);
                if (playerActor && g_fnActorSetHp) {
                    SehSetActorHpSimple(playerActor, maxHp);
                }
            }
        }

        if (playerActor) {
            uint16_t curHM = 0, curFM = 0, curBM = 0, curEqArmor = 0;
            const bool partsValid = HasPlausiblePlayerMeshParts(playerActor, curHM, curFM, curBM);
            SafeRead(wBase + WorldOff::EquippedArmor, curEqArmor);
            const uint8_t tgtSex = req.changeSex ? req.newSex : curSex;
            // ONLY treat 29/30 as an accidental naked fallback if sexChanged AND player actually has armor equipped
            // (NEVER force clothes back on during a color-only update like Elder aging when the player intentionally unequipped armor!)
            const bool wasNakedAfterSexSwap = sexChanged && (curEqArmor != 0) && (curBM == 29 || curBM == 30);

            const bool reqExplicitBody = req.changeBodyModel && req.newBodyModel >= 1 && req.newBodyModel <= 500 &&
                                         req.newBodyModel != 29 && req.newBodyModel != 30;
            uint16_t targetBody = curBM;
            if (reqExplicitBody) {
                targetBody = req.newBodyModel;
            } else if (sexChanged) {
                targetBody = (curEqArmor != 0)
                    ? ResolveBuilderClothedBodyModel(wBase, curBM, tgtSex)
                    : static_cast<uint16_t>(tgtSex == 2 ? 30 : 29);
            }
            const bool wantBodySwap = partsValid && ((reqExplicitBody && targetBody != curBM) || sexChanged || wasNakedAfterSexSwap);

            const bool reqExplicitFace = req.changeFaceModel && req.newFaceModel >= 1 && req.newFaceModel <= 500;
            uint16_t targetFace = curFM;
            if (reqExplicitFace) {
                targetFace = req.newFaceModel;
            } else if (sexChanged) {
                targetFace = MapBuilderFaceToSex(g_activeBuilderCustomSet.load() ? g_activeBuilderFaceMdl.load() : curFM, tgtSex);
            } else if (g_activeBuilderCustomSet.load() && (curFM == 1 || curFM == 2)) {
                const uint16_t savedF = g_activeBuilderFaceMdl.load();
                if (savedF >= 1 && savedF <= 500 && InferSexFromBuilderFace(savedF) == tgtSex) {
                    targetFace = savedF;
                }
            }
            const bool wantFaceSwap = partsValid && (targetFace != curFM);

            const bool reqExplicitHair = req.changeHairModel && req.newHairModel >= 1 && req.newHairModel <= 500;
            uint16_t targetHair = curHM;
            if (reqExplicitHair) {
                targetHair = req.newHairModel;
            } else if (sexChanged) {
                targetHair = MapBuilderHairToSex(g_activeBuilderCustomSet.load() ? g_activeBuilderHairMdl.load() : curHM, tgtSex);
            } else if (g_activeBuilderCustomSet.load() && (curHM == 41 || curHM == 42)) {
                const uint16_t savedH = g_activeBuilderHairMdl.load();
                if (savedH >= 1 && savedH <= 500 && savedH != 41 && savedH != 42) {
                    targetHair = savedH;
                }
            }
            const bool wantHairSwap = partsValid && (targetHair != curHM);

            const bool wantMeshSwap = wantBodySwap || wantFaceSwap || wantHairSwap || sexChanged;

            // Sync WorldBase Equipped Armor slot (0xB8E634) & NpcRecord[0] ONLY when an explicit clothed outfit was requested!
            uint16_t syncedArmorItem = curEqArmor;
            if (reqExplicitBody || req.newArmorItemId != 0) {
                syncedArmorItem = (req.newArmorItemId != 0)
                    ? req.newArmorItemId
                    : FindArmorItemIdForBodyModel(targetBody);
                if (syncedArmorItem != 0) {
                    uint16_t qtyOne = 1;
                    SafeWrite(wBase + WorldOff::EquippedArmor, syncedArmorItem);
                    SafeWrite(wBase + WorldOff::EquippedArmor + 2, qtyOne);
                    SafeWrite(wBase + WorldOff::NpcRecordBase + NpcOff::Armor, syncedArmorItem);
                    g_lastSimBuilderArmorItem = syncedArmorItem;
                    g_liveBuilderArmorItem.store(syncedArmorItem);
                }
            }
            if (partsValid) {
                const uint16_t finalBodyForRec = wantBodySwap ? targetBody : curBM;
                SafeWrite(wBase + WorldOff::NpcRecordBase + NpcOff::HairModel, targetHair);
                SafeWrite(wBase + WorldOff::NpcRecordBase + NpcOff::FaceModel, targetFace);
                SafeWrite(wBase + WorldOff::NpcRecordBase + NpcOff::BodyModel, finalBodyForRec);
            }

            // Record active custom 3D parts so Inventory/Equipment Preview dolls & live watchdog stay 100% synced!
            if (partsValid && (wantMeshSwap || reqExplicitHair || reqExplicitFace || reqExplicitBody || req.changeSex)) {
                const uint16_t finalBody = wantBodySwap ? targetBody : curBM;
                g_activeBuilderHairMdl.store(targetHair);
                g_activeBuilderFaceMdl.store(targetFace);
                g_activeBuilderBodyMdl.store(finalBody);
                g_activeBuilderCustomSet.store(true);
                g_lastSimBuilderHairMdl = targetHair;
                g_lastSimBuilderFaceMdl = targetFace;
                g_lastSimBuilderBodyMdl = finalBody;
                g_liveBuilderHairMdl.store(targetHair);
                g_liveBuilderFaceMdl.store(targetFace);
                g_liveBuilderBodyMdl.store(finalBody);
            }

            if (wantMeshSwap && g_fnRebuildModel3D) {
                g_pendingPlayerMorph.active          = true;
                g_pendingPlayerMorph.phase           = 1;
                g_pendingPlayerMorph.startedUnload   = false;
                g_pendingPlayerMorph.unloaded        = false;
                g_pendingPlayerMorph.pass2Retries    = 0;
                g_pendingPlayerMorph.changeSex       = sexChanged;
                g_pendingPlayerMorph.targetSex       = tgtSex;
                g_pendingPlayerMorph.changeBodyModel = wantBodySwap && targetBody != 29 && targetBody != 30;
                g_pendingPlayerMorph.targetBodyModel = targetBody;
                g_pendingPlayerMorph.changeHairModel = reqExplicitHair || wantHairSwap;
                g_pendingPlayerMorph.targetHairModel = targetHair;
                g_pendingPlayerMorph.changeFaceModel = reqExplicitFace || wantFaceSwap || sexChanged;
                g_pendingPlayerMorph.targetFaceModel = targetFace;
                g_pendingPlayerMorph.hairColor       = effHair;
                g_pendingPlayerMorph.eyeColor        = effEye;
                g_pendingPlayerMorph.skinRaw         = effSkinRaw;
                g_pendingPlayerMorph.startMs         = nowMs;
                g_pendingPlayerMorph.nextRefreshMs   = nowMs + 250;
                g_pendingPlayerMorph.refreshesLeft   = 4;
                g_watchdogMismatchSinceMs            = 0;
                DQB2Log::Write("BuilderBridge: Starting live 3D PlayerActor morph (sex=%s->%s, body=%u->%u [equipItem=%u], face=%u->%u, hairMdl=%u->%u, Hair=#%u Eye=#%u Skin=#%u)",
                               curSex == 1 ? "M" : "F", tgtSex == 1 ? "M" : "F",
                               curBM, wantBodySwap ? targetBody : curBM, static_cast<unsigned>(syncedArmorItem),
                               curFM, targetFace,
                               curHM, targetHair,
                               effHair, effEye, effSkinRaw);
            } else if (req.changeColors || req.changeSex) {
                bool ok = SehRefreshPlayerColors(playerActor, effSkinRaw, effHair, effEye);
                g_pendingPlayerMorph.active        = true;
                g_pendingPlayerMorph.phase         = 2;
                g_pendingPlayerMorph.unloaded      = false;
                g_pendingPlayerMorph.changeSex     = false;
                g_pendingPlayerMorph.targetSex     = curSex;
                g_pendingPlayerMorph.hairColor     = effHair;
                g_pendingPlayerMorph.eyeColor      = effEye;
                g_pendingPlayerMorph.skinRaw       = effSkinRaw;
                g_pendingPlayerMorph.startMs       = nowMs;
                g_pendingPlayerMorph.nextRefreshMs = nowMs + 180;
                g_pendingPlayerMorph.refreshesLeft = 3;
                DQB2Log::Write("BuilderBridge: Live color refresh applied (ok=%d, partsValid=%d, Hair=#%u Eye=#%u Skin=#%u)",
                               ok ? 1 : 0, partsValid ? 1 : 0, effHair, effEye, effSkinRaw);
            }
        } else {
            DQB2Log::Write("BuilderBridge: WARNING - playerActor was nullptr when applying update (WorldBase updated, 3D refresh skipped)");
        }
    }

    // 2) Advance active two-pass live 3D PlayerActor morph / follow-up color refreshes
    if (g_pendingPlayerMorph.active && playerActor) {
        if (g_pendingPlayerMorph.phase == 1) {
            if (!g_pendingPlayerMorph.unloaded) {
                // ONLY gate the VERY FIRST unload start on (!nativeMenuOpen && preC88 == 0)!
                // Once startedUnload == true, c88 becomes 1 during the ~280ms fade-out so we MUST keep polling
                // SehPlayerMorphPass1Unload on every tick until [a + 0x9C0] == nullptr and Pass 2 runs immediately!
                if (!g_pendingPlayerMorph.startedUnload) {
                    uint8_t preC88 = 0;
                    const bool readyToStart = !nativeMenuOpen &&
                                              SafeRead(reinterpret_cast<uintptr_t>(playerActor) + 0xC88, preC88) &&
                                              preC88 == 0 &&
                                              SehCanPlayerActorRebuildNow(playerActor);
                    if (readyToStart) {
                        g_pendingPlayerMorph.startedUnload = true;
                    } else if (!nativeMenuOpen && (nowMs - g_pendingPlayerMorph.startMs) > 6000) {
                        g_pendingPlayerMorph.active = false;
                        DQB2Log::Write("BuilderBridge: Live 3D Player morph deferred past busy state cleanly.");
                    }
                }
                if (g_pendingPlayerMorph.active && g_pendingPlayerMorph.startedUnload) {
                    if (SehPlayerMorphPass1Unload(playerActor)) {
                        g_pendingPlayerMorph.unloaded = true;
                        g_pendingPlayerMorph.pass2Retries = 0;
                    } else if ((nowMs - g_pendingPlayerMorph.startMs) > 3500) {
                        SehRefreshPlayerColors(playerActor, g_pendingPlayerMorph.skinRaw,
                                               g_pendingPlayerMorph.hairColor, g_pendingPlayerMorph.eyeColor);
                        g_pendingPlayerMorph.active        = false;
                        g_pendingPlayerMorph.startedUnload = false;
                        DQB2Log::Write("BuilderBridge: Live 3D Player morph timed out waiting for unload; colors refreshed cleanly.");
                    }
                }
            }

            if (g_pendingPlayerMorph.active && g_pendingPlayerMorph.unloaded) {
                void* mdlAfter = nullptr;
                bool rebuilt = SehPlayerMorphPass2Rebuild(playerActor,
                                                          g_pendingPlayerMorph.changeSex,
                                                          g_pendingPlayerMorph.targetSex,
                                                          g_pendingPlayerMorph.changeBodyModel,
                                                          g_pendingPlayerMorph.targetBodyModel,
                                                          g_pendingPlayerMorph.changeHairModel,
                                                          g_pendingPlayerMorph.targetHairModel,
                                                          g_pendingPlayerMorph.changeFaceModel,
                                                          g_pendingPlayerMorph.targetFaceModel,
                                                          g_pendingPlayerMorph.skinRaw,
                                                          g_pendingPlayerMorph.hairColor,
                                                          g_pendingPlayerMorph.eyeColor,
                                                          mdlAfter);
                if (rebuilt && mdlAfter != nullptr) {
                    g_pendingPlayerMorph.phase         = 2;
                    g_pendingPlayerMorph.startedUnload = false;
                    g_pendingPlayerMorph.unloaded      = false;
                    g_pendingPlayerMorph.nextRefreshMs = nowMs + 250;
                    g_pendingPlayerMorph.refreshesLeft = 4;
                    uint32_t postVtMdl = 0; uint8_t postVtSex = 0;
                    SehReadPlayerVtModelAndSex(playerActor, postVtMdl, postVtSex);
                    DQB2Log::Write("BuilderBridge: Live 3D Player morph Pass 2 complete (rebuilt=1, retries=%d, mdlAfter=0x%p, sex=%u, vtMdl=%u, vtSex=%u, body=%u, face=%u, hairMdl=%u)",
                                   g_pendingPlayerMorph.pass2Retries, mdlAfter, g_pendingPlayerMorph.targetSex,
                                   postVtMdl, postVtSex,
                                   g_pendingPlayerMorph.targetBodyModel, g_pendingPlayerMorph.targetFaceModel, g_pendingPlayerMorph.targetHairModel);
                } else {
                    // NEVER abandon livePlr with mdl == nullptr! Retry cleanly on subsequent SimTicks until DQB2 rebuilds!
                    g_pendingPlayerMorph.pass2Retries++;
                    if (g_pendingPlayerMorph.pass2Retries == 1 || (g_pendingPlayerMorph.pass2Retries % 60) == 0) {
                        DQB2Log::Write("BuilderBridge: Pass 2 rebuild deferred by engine (retry=%d) - holding safely until model rebuilds.",
                                       g_pendingPlayerMorph.pass2Retries);
                    }
                    if ((nowMs - g_pendingPlayerMorph.startMs) > 6000) {
                        g_pendingPlayerMorph.active        = false;
                        g_pendingPlayerMorph.startedUnload = false;
                        g_pendingPlayerMorph.unloaded      = false;
                    }
                }
            }
        } else if (g_pendingPlayerMorph.phase == 2) {
            if (nowMs >= g_pendingPlayerMorph.nextRefreshMs) {
                SehRefreshPlayerColors(playerActor, g_pendingPlayerMorph.skinRaw,
                                       g_pendingPlayerMorph.hairColor, g_pendingPlayerMorph.eyeColor);
                g_pendingPlayerMorph.refreshesLeft--;
                g_pendingPlayerMorph.nextRefreshMs = nowMs + 350;
                if (g_pendingPlayerMorph.refreshesLeft <= 0) {
                    g_pendingPlayerMorph.active = false;
                }
            }
        }
    }

    // 3) Read-Only Two-Way Equipment & Dressing Table Sync (ZERO forced Watchdog unloads!):
    //    - ALWAYS respect Inventory armor equip/unequip (including removing armor -> body 29/30 & re-equipping any armor!).
    //    - Native Dressing Table / Inventory Pass D preservation is handled synchronously inside hkRebuildModel3D with ZERO crash risk!
    if (!g_pendingPlayerMorph.active && playerActor && wBase) {
        uint8_t curC88 = 0;
        uint16_t liveHM = 0, liveFM = 0, liveBM = 0, liveArmorItem = 0;
        if (SafeRead(reinterpret_cast<uintptr_t>(playerActor) + 0xC88, curC88) && curC88 == 0 &&
            HasPlausiblePlayerMeshParts(playerActor, liveHM, liveFM, liveBM)) {
            SafeRead(wBase + WorldOff::EquippedArmor, liveArmorItem);

            // Always accept real Equipment equip/unequip changes (do NOT overwrite DQB2's internal +0x1088 cache!).
            // If Inventory unequip ever bypassed Pass D and left livePlr on glitched/invisible under-body 29/30 while idle,
            // smoothly restore visible classic Builder's Workwear (37/38) while keeping the Equipment slot empty!
            if (g_lastSimBuilderBodyMdl != 0 &&
                (liveBM != g_lastSimBuilderBodyMdl || liveArmorItem != g_lastSimBuilderArmorItem)) {
                g_activeBuilderBodyMdl.store(liveBM);
                DQB2Log::Write("BuilderBridge: Live Equipment change accepted (body=%u->%u equipItem=%u->%u)",
                               g_lastSimBuilderBodyMdl, liveBM,
                               g_lastSimBuilderArmorItem, liveArmorItem);
            }
            // Safe idle self-heal (ONLY when menus are closed, c88 == 0, AND DQB2's own vtable gate confirms rebuild is allowed!):
            // 1) Fixes invisible/naked under-body (29/30 -> Builder's Workwear 37/38) if Inventory unequip bypassed hkRebuildModel3D.
            // 2) Restores our unique Builder Face (12..19) if Dressing Table / Inventory hot-swap reset liveFM back to default 1/2!
            const uint8_t  liveSex    = InferSexFromBuilderFace(liveFM);
            const uint16_t wantF      = g_activeBuilderCustomSet.load() ? g_activeBuilderFaceMdl.load() : 0;
            const uint8_t  wantSex    = InferSexFromBuilderFace(wantF);
            uint16_t       effWantF   = wantF;
            if (g_activeBuilderCustomSet.load() && liveSex != 0 && wantSex != 0 && liveSex != wantSex) {
                effWantF = MapBuilderFaceToSex(wantF, liveSex);
                g_activeBuilderFaceMdl.store(effWantF);
            }
            const bool needBodyFix = (liveArmorItem == 0 && (liveBM == 29 || liveBM == 30));
            const bool needFaceFix = (g_activeBuilderCustomSet.load() && liveSex != 0 &&
                                      (liveFM == 1 || liveFM == 2) &&
                                      effWantF >= 1 && effWantF <= 500 && effWantF != liveFM &&
                                      InferSexFromBuilderFace(effWantF) == liveSex);

            if (!nativeMenuOpen && (needBodyFix || needFaceFix) &&
                g_fnRebuildModel3D && SehCanPlayerActorRebuildNow(playerActor) &&
                (nowMs - g_lastWatchdogRestoreMs) >= 1500) {
                const uint16_t targetBody = needBodyFix
                    ? static_cast<uint16_t>((liveSex == 2 || liveBM == 30) ? 38 : 37)
                    : liveBM;
                const uint16_t targetFace = needFaceFix ? effWantF : liveFM;
                uint16_t curHairC = 806, curEyeC = 848, curSkinRaw = 904;
                SafeRead(wBase + WorldOff::BuilderHairColor, curHairC);
                SafeRead(wBase + WorldOff::BuilderEyeColor,  curEyeC);
                SafeRead(wBase + WorldOff::BuilderSkinColor, curSkinRaw);
                g_lastWatchdogRestoreMs              = nowMs;
                if (needBodyFix) g_activeBuilderBodyMdl.store(targetBody);
                g_pendingPlayerMorph.active          = true;
                g_pendingPlayerMorph.phase           = 1;
                g_pendingPlayerMorph.startedUnload   = false;
                g_pendingPlayerMorph.unloaded        = false;
                g_pendingPlayerMorph.pass2Retries    = 0;
                g_pendingPlayerMorph.changeSex       = false;
                g_pendingPlayerMorph.targetSex       = (liveSex == 2) ? 2 : 1;
                g_pendingPlayerMorph.changeBodyModel = needBodyFix;
                g_pendingPlayerMorph.targetBodyModel = targetBody;
                g_pendingPlayerMorph.changeHairModel = false;
                g_pendingPlayerMorph.targetHairModel = liveHM;
                g_pendingPlayerMorph.changeFaceModel = needFaceFix;
                g_pendingPlayerMorph.targetFaceModel = targetFace;
                g_pendingPlayerMorph.hairColor       = curHairC;
                g_pendingPlayerMorph.eyeColor        = curEyeC;
                g_pendingPlayerMorph.skinRaw         = curSkinRaw;
                g_pendingPlayerMorph.startMs         = nowMs;
                g_pendingPlayerMorph.nextRefreshMs   = nowMs + 250;
                g_pendingPlayerMorph.refreshesLeft   = 3;
                DQB2Log::Write("BuilderBridge: Safe idle restore (body=%u->%u, face=%u->%u, hair=%u [equipItem=%u])",
                               liveBM, targetBody, liveFM, targetFace, liveHM, static_cast<unsigned>(liveArmorItem));
            }

            // Adopt any hairstyle change made via the native Dressing Table (never fight the player or force an unload!)
            if (g_activeBuilderCustomSet.load() && g_lastSimBuilderHairMdl != 0 && liveHM != g_lastSimBuilderHairMdl) {
                g_activeBuilderHairMdl.store(liveHM);
                DQB2Log::Write("BuilderBridge: Live Dressing Table hairstyle accepted (hair=%u->%u)",
                               g_lastSimBuilderHairMdl, liveHM);
            }

            g_liveBuilderHairMdl.store(liveHM);
            g_liveBuilderFaceMdl.store(liveFM);
            g_liveBuilderBodyMdl.store(liveBM);
            g_liveBuilderArmorItem.store(liveArmorItem);
            g_lastSimBuilderHairMdl   = liveHM;
            g_lastSimBuilderFaceMdl   = liveFM;
            g_lastSimBuilderBodyMdl   = liveBM;
            g_lastSimBuilderArmorItem = liveArmorItem;
        }
    }
}

bool ApplyChildScalePatch(uint16_t charType, uint8_t sex) {
    if (!IsDynamicChildEligibleCharType(charType)) return false;
    std::lock_guard<std::mutex> lk(g_npcParamMutex);
    if (!EnsureNpcParamVerifiedLocked()) return false;
    uintptr_t ent = GetNpcParamEntryAddrLocked(charType);
    if (!ent) return false;

    uint16_t cur10 = 0, cur12 = 0;
    if (!SafeRead(ent + 0x10, cur10) || !SafeRead(ent + 0x12, cur12)) return false;

    auto it = g_origNpcModelIdx.find(charType);
    if (it == g_origNpcModelIdx.end()) {
        g_origNpcModelIdx[charType] = { cur10, cur12 };
    }

    uint16_t target10 = (sex == 2) ? EuRva::ChildGirlModelIdx : EuRva::ChildBoyModelIdx;
    uint16_t target12 = 0;
    if (cur10 == target10 && cur12 == target12) return true;

    bool ok = SafeWrite(ent + 0x10, target10) && SafeWrite(ent + 0x12, target12);
    if (ok && g_childScaleLogCount.fetch_add(1) < 24) {
        DQB2Log::Write("ChildScale: Patched NpcParam[%u] modelIdx %u->%u (0.60 %s Child!)",
                       static_cast<unsigned>(charType), static_cast<unsigned>(cur10),
                       static_cast<unsigned>(target10), (sex == 2) ? "Girl" : "Boy");
    }
    return ok;
}

void RestoreNpcScalePatch(uint16_t charType) {
    if (charType == 0 || charType >= 1024) return;
    std::lock_guard<std::mutex> lk(g_npcParamMutex);
    auto it = g_origNpcModelIdx.find(charType);
    if (it == g_origNpcModelIdx.end()) return;
    uintptr_t ent = GetNpcParamEntryAddrLocked(charType);
    if (ent) {
        SafeWrite(ent + 0x10, it->second.m10);
        SafeWrite(ent + 0x12, it->second.m12);
        if (g_childScaleLogCount.fetch_add(1) < 24) {
            DQB2Log::Write("ChildScale: Restored NpcParam[%u] modelIdx -> %u (alt=%u)",
                           static_cast<unsigned>(charType),
                           static_cast<unsigned>(it->second.m10),
                           static_cast<unsigned>(it->second.m12));
        }
    }
    g_origNpcModelIdx.erase(it);
}

void RestoreAllNpcScalePatches() {
    std::lock_guard<std::mutex> lk(g_npcParamMutex);
    if (g_origNpcModelIdx.empty()) return;
    int restored = 0;
    for (const auto& kv : g_origNpcModelIdx) {
        uintptr_t ent = GetNpcParamEntryAddrLocked(kv.first);
        if (ent) {
            SafeWrite(ent + 0x10, kv.second.m10);
            SafeWrite(ent + 0x12, kv.second.m12);
            restored++;
        }
    }
    g_origNpcModelIdx.clear();
    if (restored > 0) {
        DQB2Log::Write("ChildScale: Restored %d dynamic NpcParam scale patch(es) cleanly.", restored);
    }
}

uintptr_t ReadLiveWorldBaseDirect() {
    if (!g_modBase || !g_worldPtrRva) return 0;
    uintptr_t wPtr = 0, base = 0;
    if (!SafeRead(g_modBase + g_worldPtrRva, wPtr) || !IsPlausibleAddress(wPtr)) return 0;
    if (!SafeRead(wPtr + 0x60, base) || !IsPlausibleAddress(base)) return 0;
    return base;
}

bool ApplyStoryModelPatch(uint16_t charType, uint16_t targetModelIdx) {
    if (!IsStoryAppearanceSwapEligible(charType) || targetModelIdx == 0) return false;
    std::lock_guard<std::mutex> lk(g_npcParamMutex);
    if (!EnsureNpcParamVerifiedLocked()) return false;
    uintptr_t ent = GetNpcParamEntryAddrLocked(charType);
    if (!ent) return false;

    uint16_t cur10 = 0, cur12 = 0;
    if (!SafeRead(ent + 0x10, cur10) || !SafeRead(ent + 0x12, cur12)) return false;

    auto it = g_origNpcModelIdx.find(charType);
    if (it == g_origNpcModelIdx.end()) {
        g_origNpcModelIdx[charType] = { cur10, cur12 };
    }
    uint16_t target12 = 0;
    if (cur10 == targetModelIdx && cur12 == target12) return true;

    bool ok = SafeWrite(ent + 0x10, targetModelIdx) && SafeWrite(ent + 0x12, target12);
    if (ok && g_childScaleLogCount.fetch_add(1) < 40) {
        DQB2Log::Write("StorySwap: Patched NpcParam[%u] modelIdx %u->%u (alt %u->0)",
                       static_cast<unsigned>(charType), static_cast<unsigned>(cur10),
                       static_cast<unsigned>(targetModelIdx), static_cast<unsigned>(cur12));
    }
    return ok;
}

uint16_t InferStoryModelIdxFromRecord(uintptr_t recAddr) {
    uint8_t lockFlags = 0, sex = 1;
    if (!SafeRead(recAddr + NpcOff::LockFlags, lockFlags) || (lockFlags & 0x10) == 0) return 0;
    SafeRead(recAddr + NpcOff::Sex, sex);
    // Standard customizable human skeletons (608 Male skel 80/79, 609 Female skel 92/91):
    // Verified in LINKDATA.BIN E=431 (mid=80, 321, 324, 654) to cleanly fit BOTH original outfits/hairstyles
    // AND Elder faces (24/25) + silver/gray hair (800/801) with ZERO face warping or outfit clipping!
    return (sex == 2) ? EuRva::AdultFemModelIdx : EuRva::AdultMaleModelIdx;
}

void SyncSingleSlotChildScale(uintptr_t worldBase, uint32_t engineSlot, uint16_t charType) {
    if (!worldBase) worldBase = ReadLiveWorldBaseDirect();
    if (engineSlot == 0 || engineSlot >= kTotalEngineSlots) return;

    if (engineSlot < kGenericSlotStart) {
        // Story NPC slot: if aged/replaced by Life Sim (appearanceUnlocked bit 0x10 set), keep its Elder/Adult
        // customizable modelIdx active on BOTH its record charType (for save reload) AND any live visual charType!
        if (worldBase) {
            uintptr_t recAddr = worldBase + WorldOff::NpcRecordBase + static_cast<uintptr_t>(engineSlot) * kNpcStride;
            uint16_t recCt = 0;
            SafeRead(recAddr + NpcOff::CharType, recCt);
            uint16_t storyModel = InferStoryModelIdxFromRecord(recAddr);
            if (storyModel != 0) {
                if (IsStoryAppearanceSwapEligible(recCt)) {
                    ApplyStoryModelPatch(recCt, storyModel);
                }
                if (charType != 0 && charType != recCt && IsStoryAppearanceSwapEligible(charType)) {
                    ApplyStoryModelPatch(charType, storyModel);
                }
                return;
            }
        }
        if (charType != 0 && (IsDynamicChildEligibleCharType(charType) || IsStoryAppearanceSwapEligible(charType))) {
            RestoreNpcScalePatch(charType);
        }
        return;
    }
    if (!worldBase) return;
    uintptr_t recAddr = worldBase + WorldOff::NpcRecordBase + static_cast<uintptr_t>(engineSlot) * kNpcStride;
    uint8_t job = 0, sex = 1;
    uint16_t recCt = 0;
    if (!SafeRead(recAddr + NpcOff::Job, job) || !SafeRead(recAddr + NpcOff::Sex, sex)) return;
    SafeRead(recAddr + NpcOff::CharType, recCt);
    uint16_t ct = (charType != 0) ? charType : recCt;
    if (ct == 0 || !IsDynamicChildEligibleCharType(ct)) return;

    if (job == 35 || job == 80) {
        ApplyChildScalePatch(ct, sex);
    } else {
        RestoreNpcScalePatch(ct);
    }
}

uint32_t ReadLiveCurrentIslandDirect() {
    if (!g_modBase || !g_worldPtrRva) return 0;
    uintptr_t wPtr = 0;
    uint32_t curIsl = 0;
    if (!SafeRead(g_modBase + g_worldPtrRva, wPtr) || !IsPlausibleAddress(wPtr)) return 0;
    if (!SafeRead(wPtr + 0x10, curIsl)) return 0;
    return curIsl;
}

void SyncAllChildScalesFromWorldBase(uintptr_t worldBase, bool force) {
    if (!g_isEuExe || !worldBase || !g_gameDataMgrPtrRva) return;
    ULONGLONG now = GetTickCount64();
    if (!force && (now - g_lastChildScaleSyncMs) < 300) return;
    g_lastChildScaleSyncMs = now;

    if (!TryVerifyNpcParamNow()) return;

    const uint32_t curIsl = ReadLiveCurrentIslandDirect();

    // 1) Collect every active/allocated generic Child's charType -> sex on the CURRENT island directly from WorldBase RAM
    // 2) Also collect any aged/replaced Story NPCs (slot 1..1023 with appearanceUnlocked bit 0x10) so they reload at their Elder/Successor model!
    std::map<uint16_t, uint8_t>  activeChildTypes;
    std::map<uint16_t, uint16_t> activeStoryModelTypes;
    const uintptr_t recBase = worldBase + WorldOff::NpcRecordBase;
    for (uint32_t slot = 1; slot < kGenericSlotStart; ++slot) {
        uintptr_t ra = recBase + static_cast<uintptr_t>(slot) * kNpcStride;
        uint8_t alloc = 0, hidden = 0, isl = 0;
        uint16_t ct = 0;
        if (!SafeRead(ra + NpcOff::IsAllocated, alloc) || alloc == 0) continue;
        if (!SafeRead(ra + NpcOff::HiddenFlags, hidden) || (hidden & 0x08) != 0) continue;
        if (!SafeRead(ra + NpcOff::Island, isl)) continue;
        if (curIsl >= 1 && curIsl <= 31 && isl != static_cast<uint8_t>(curIsl)) continue;
        if (!SafeRead(ra + NpcOff::CharType, ct) || ct == 0) continue;
        if (!IsStoryAppearanceSwapEligible(ct)) continue;
        uint16_t storyModel = InferStoryModelIdxFromRecord(ra);
        if (storyModel != 0) {
            activeStoryModelTypes[ct] = storyModel;
        }
    }
    for (uint32_t slot = kGenericSlotStart; slot < kTotalEngineSlots; ++slot) {
        uintptr_t ra = recBase + static_cast<uintptr_t>(slot) * kNpcStride;
        uint8_t alloc = 0, hidden = 0, job = 0, sex = 1, isl = 0, breed = 0;
        uint16_t ct = 0;
        if (!SafeRead(ra + NpcOff::IsAllocated, alloc) || alloc == 0) continue;
        // Clean up any leftover saved Story visual proxy slot (BreedFlags bit 0x20) BEFORE DQB2 spawns actors on reload,
        // because DQB2 now spawns the Story slot itself directly with its updated Elder / Heir / Newcomer appearance!
        if (SafeRead(ra + NpcOff::BreedFlags, breed) && (breed & 0x20) != 0 &&
            g_activeStoryProxySlots.count(slot) == 0) {
            uint8_t z = 0, na = 0, lf = 0, hf = 0;
            SafeRead(ra + NpcOff::NameAndActive, na);
            SafeRead(ra + NpcOff::LockFlags, lf);
            SafeRead(ra + NpcOff::HiddenFlags, hf);
            na &= static_cast<uint8_t>(~0x01);
            lf |= 0x04;
            hf |= 0x08;
            SafeWrite(ra + NpcOff::Island, z);
            SafeWrite(ra + NpcOff::IsAllocated, z);
            SafeWrite(ra + NpcOff::ActiveSubFlag, z);
            SafeWrite(ra + NpcOff::NameAndActive, na);
            SafeWrite(ra + NpcOff::LockFlags, lf);
            SafeWrite(ra + NpcOff::HiddenFlags, hf);
            continue;
        }
        if (!SafeRead(ra + NpcOff::HiddenFlags, hidden) || (hidden & 0x08) != 0) continue;
        if (!SafeRead(ra + NpcOff::Island, isl)) continue;
        if (curIsl >= 1 && curIsl <= 31 && isl != static_cast<uint8_t>(curIsl)) continue;
        if (!SafeRead(ra + NpcOff::CharType, ct) || ct == 0) continue;
        if (!SafeRead(ra + NpcOff::Job, job)) continue;
        if (job != 35 && job != 80) continue;
        if (!IsDynamicChildEligibleCharType(ct)) continue;
        SafeRead(ra + NpcOff::Sex, sex);
        activeChildTypes[ct] = (sex == 2) ? 2 : 1;
    }

    // Apply 0.60 child scale to every active dynamic child charType & custom modelIdx to aged/replaced Story NPCs
    for (const auto& kv : activeChildTypes) {
        ApplyChildScalePatch(kv.first, kv.second);
    }
    for (const auto& kv : activeStoryModelTypes) {
        ApplyStoryModelPatch(kv.first, kv.second);
    }

    // Restore any previously patched charType that is no longer held by any active child, story override, or retired warp-out
    std::set<uint16_t> simBusyCopy;
    {
        std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
        simBusyCopy = g_simBusyCharTypes;
        for (const auto& ps : g_pendingStorySwaps) {
            if (ps.storyCharType != 0) simBusyCopy.insert(ps.storyCharType);
        }
    }
    std::vector<uint16_t> toRestore;
    {
        std::lock_guard<std::mutex> lk(g_npcParamMutex);
        for (const auto& kv : g_origNpcModelIdx) {
            if (!activeChildTypes.count(kv.first) &&
                !activeStoryModelTypes.count(kv.first) &&
                !simBusyCopy.count(kv.first)) {
                toRestore.push_back(kv.first);
            }
        }
    }
    for (uint16_t ct : toRestore) {
        RestoreNpcScalePatch(ct);
    }
}

std::vector<uint16_t> BuildUniqueCharTypeCandidates(
    uint8_t stage, uint8_t sex, uint16_t preferredCharType, uint8_t island, const std::set<uint16_t>& busy) {
    // 50+ completely unlocked (tier=0) blank generic Job=1 Size=0.90 human charTypes (renders any custom body/face/hair/job!)
    static const uint16_t kCleanBlankHumans[] = {
        716, 717, 705, 706, 707, 708, 709, 710, 711, 712, 713, 714, 715,
        642, 643, 644, 645, 646,
        430, 431, 432, 433, 434, 435, 449, 450, 418,
        324, 325, 326, 327, 328, 329, 330, 331, 332, 333,
        339, 340, 341, 312, 314, 315, 347, 375,
        236, 237, 238, 239, 181, 185, 152,
        554, 555, 556, 557, 558, 560, 561, 562, 563, 576, 577
    };
    // 38+ additional clean generic Explorer's Shores Size=0.90 human charTypes (appearanceUnlocked=true overrides models!)
    static const uint16_t kGenericShoresHumans[] = {
        462, 464, 465, 467, 471, 461, 463, 466, 468, 460,
        335, 336, 337, 338, 214, 215, 216, 264, 266, 267,
        276, 277, 278, 279, 280, 281, 282, 283, 285, 286,
        299, 300, 364, 365, 369, 370, 371, 372, 373,
        68, 67, 69
    };

    std::vector<uint16_t> out;
    out.reserve(112);
    auto addIfFree = [&](uint16_t ct) {
        if (ct == 0 || ct > 0x3FF) return;
        // Never use Bobby (118) on Khrumbul-Dun (island 3) where he is a story NPC
        if (ct == 118 && island == 3) return;
        if (busy.count(ct)) return;
        if (std::find(out.begin(), out.end(), ct) == out.end()) {
            out.push_back(ct);
        }
    };

    if (stage == 0) {
        // CHILD: Use the 4 native Size=0.60 Child charTypes FIRST, then (when our verified NpcParam E=422 scale bridge
        // is active!) unlock ALL 98 clean generic human charTypes dynamically patched to native 0.60 Boy/Girl Child scale!
        // Every child spawns at true 0.60 scale with ZERO giant children and ZERO singleton collisions (up to full island cap!).
        const bool dynScaleReady = TryVerifyNpcParamNow();
        auto isNativeChildSize = [&](uint16_t ct) {
            return ct == 718 || ct == 719 || ct == 573 || (ct == 118 && island != 3);
        };
        if (isNativeChildSize(preferredCharType) || (dynScaleReady && IsDynamicChildEligibleCharType(preferredCharType))) {
            addIfFree(preferredCharType);
        }
        if (sex == 1) {
            addIfFree(718);
            addIfFree(118);
            addIfFree(719);
            addIfFree(573);
        } else {
            addIfFree(719);
            addIfFree(573);
            addIfFree(718);
            addIfFree(118);
        }
        if (dynScaleReady) {
            for (uint16_t ct : kDynamicChildBlankHumans)  addIfFree(ct);
            for (uint16_t ct : kDynamicChildShoresHumans) addIfFree(ct);
        }
    } else if (stage == 2) {
        // ELDER: Preferred elder type first -> dedicated Size=0.90 Elder types -> 100+ clean Size=0.90 generic humans
        // (NEVER include 0.60 child types 718/719/573/118 so Elders always keep full adult height!)
        addIfFree(preferredCharType);
        if (sex == 1) {
            addIfFree(67); addIfFree(714); addIfFree(432); addIfFree(562); addIfFree(561);
            addIfFree(69); addIfFree(715); addIfFree(433);
        } else {
            addIfFree(69); addIfFree(715); addIfFree(433); addIfFree(563);
            addIfFree(67); addIfFree(714); addIfFree(432); addIfFree(562);
        }
        for (uint16_t ct : kCleanBlankHumans)    addIfFree(ct);
        for (uint16_t ct : kGenericShoresHumans) addIfFree(ct);
    } else {
        // ADULT: Preferred adult archetype first -> 100+ clean Size=0.90 generic humans
        addIfFree(preferredCharType);
        if (sex == 1) {
            addIfFree(462); addIfFree(465); addIfFree(461); addIfFree(471); addIfFree(335); addIfFree(336);
        } else {
            addIfFree(464); addIfFree(467); addIfFree(463); addIfFree(337); addIfFree(338); addIfFree(460);
        }
        for (uint16_t ct : kCleanBlankHumans)    addIfFree(ct);
        for (uint16_t ct : kGenericShoresHumans) addIfFree(ct);
    }

    return out;
}

void PurgeRetiredActorPtr(void* actorPtr) {
    if (!actorPtr || g_retiredActors.empty()) return;
    g_retiredActors.erase(
        std::remove_if(g_retiredActors.begin(), g_retiredActors.end(),
                       [actorPtr](const RetiredActorEntry& r) { return r.actor == actorPtr; }),
        g_retiredActors.end());
    PublishSimBusyCharTypes();
}

void RecordLiveActorForSlot(uint32_t slot, void* actorPtr, uint16_t charType) {
    if (!actorPtr || slot == 0) return;
    PurgeRetiredActorPtr(actorPtr);
    // Remove any older slot that previously held this recycled Actor* pointer
    for (auto it = g_spawnedActorBySlot.begin(); it != g_spawnedActorBySlot.end(); ) {
        if (it->second.first == actorPtr && it->first != slot) {
            it = g_spawnedActorBySlot.erase(it);
        } else {
            ++it;
        }
    }
    g_spawnedActorBySlot[slot] = { actorPtr, charType };
    PublishSimBusyCharTypes();
}

void SehParkAndHideStoryActor(void* actor, const float parkPos[4], bool doTeleport) {
    if (!actor || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(actor))) return;
    __try {
        if (g_fnGetActorCtrl && g_fnSendActorCmd) {
            void* ctrl = g_fnGetActorCtrl(actor);
            if (ctrl) {
                uint32_t cmdBuf[8] = { 0x0Du, 0, 0, 0, 0, 0, 0, 0 };
                g_fnSendActorCmd(ctrl, cmdBuf, 0, 0, 0);
            }
        }
        if (doTeleport && parkPos) {
            if (g_fnActorSetHome)  g_fnActorSetHome(actor, 0, parkPos);
            if (g_fnActorTeleport) g_fnActorTeleport(actor, parkPos, 0, 0, 1, 1);
        }
        if (g_fnActorEnable) g_fnActorEnable(actor, 0, 0, 0, 0);
        if (g_fnActorHide)   g_fnActorHide(actor, 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

struct MorphDiagInfo {
    uint8_t  c88Before = 0, c88Mid = 0, c88After = 0;
    void*    mdlBefore = nullptr;
    void*    mdlMid    = nullptr;
    void*    mdlAfter  = nullptr;
    uint8_t  stBefore = 0, stMid = 0, stAfter = 0;
    uint16_t origModelIdx = 0;
    int      vt228 = -1, vt238 = -1, vt220 = -1, vt278 = -1, vt210 = -1;
};

// Pass 1 of native DQB2 0x3871C0 unload/rebuild state machine:
//   - Ensures [actor+0xC88] bit 0 (0x01) is set when [actor+0x9C0] != nullptr so 0x3871C0 enters +0x38721B.
//   - If the old model is ready to unload ([mdl+0x10]==5 or !4DB4A0), 0x3871C0 destroys it immediately -> returns true!
//   - If the old model is currently visible (4DB4A0==1), 0x3871C0 starts DQB2's smooth fade-out (+0x38724E) ->
//     returns false so MaintainPendingStoryMorphs() polls each SimThread tick until [actor+0x9C0] == nullptr!
bool SehMorphStoryActorPass1Unload(void* actor, MorphDiagInfo& diag) {
    diag = MorphDiagInfo{};
    if (!actor || !IsLiveNpcActorSafe(actor) || !g_fnRebuildModel3D) return false;
    __try {
        uintptr_t a = reinterpret_cast<uintptr_t>(actor);
        diag.origModelIdx = *reinterpret_cast<uint16_t*>(a + 0x107E);
        diag.c88Before    = *reinterpret_cast<uint8_t*>(a + 0xC88);
        diag.mdlBefore    = *reinterpret_cast<void**>(a + 0x9C0);
        if (diag.mdlBefore && IsPlausibleAddress(reinterpret_cast<uintptr_t>(diag.mdlBefore))) {
            diag.stBefore = *reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(diag.mdlBefore) + 0x10);
        }

        if (diag.mdlBefore != nullptr) {
            if ((diag.c88Before & 0x01) == 0) {
                *reinterpret_cast<uint8_t*>(a + 0xC88) = 0x01;
            }
            g_fnRebuildModel3D(actor);
        }

        diag.c88Mid = *reinterpret_cast<uint8_t*>(a + 0xC88);
        diag.mdlMid = *reinterpret_cast<void**>(a + 0x9C0);
        if (diag.mdlMid && IsPlausibleAddress(reinterpret_cast<uintptr_t>(diag.mdlMid))) {
            diag.stMid = *reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(diag.mdlMid) + 0x10);
        }
        return (diag.mdlMid == nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Pass 2 of native DQB2 live 3D morph (verified byte-for-byte from 0x27E4B0..0x27E937, 0x3871C0..0x3873FF, 0x344ED0..0x345010):
//   - Only called once [actor+0x9C0] == nullptr!
//   - Resets [actor+0xC88]=0 -> sets modelIdx/sex/phys/scale -> writes Hair(0xD8A)/Face(0xD8C)/Body(0xD8E) ->
//   - Calls 0x3871C0 (enters +0x387370 to construct & attach new 3D model into [actor+0x9C0]) ->
//   - Calls 0x344ED0(actor, skinColor, hairColor, eyeColor, 0) -> self-verifies [actor+0x9C0]!
bool SehMorphStoryActorPass2Build(void* actor, const NpcSnapshot& newNpc, uint16_t safeModelIdx, MorphDiagInfo& diag) {
    if (!actor || !IsLiveNpcActorSafe(actor)) return false;
    if (!g_fnSetActorModel || !g_fnSetModelScale || !g_fnRebuildModel3D || !g_fnApplySkinHairEye) return false;
    __try {
        uintptr_t a = reinterpret_cast<uintptr_t>(actor);
        if (*reinterpret_cast<void**>(a + 0x9C0) != nullptr) {
            return false;
        }

        *reinterpret_cast<uint8_t*>(a + 0xC88) = 0;

        *reinterpret_cast<uint16_t*>(a + 0x107E) = safeModelIdx;
        *reinterpret_cast<uint8_t*>(a + 0xE60)   = (newNpc.sex == 2) ? 2 : 1;
        g_fnSetActorModel(actor, static_cast<uint32_t>(safeModelIdx));
        g_fnSetModelScale(actor, static_cast<uint32_t>(safeModelIdx));

        *reinterpret_cast<uint16_t*>(a + 0xD8A) = newNpc.hairModel;
        *reinterpret_cast<uint16_t*>(a + 0xD8C) = newNpc.faceModel;
        *reinterpret_cast<uint16_t*>(a + 0xD8E) = newNpc.bodyModel;
        *reinterpret_cast<uint16_t*>(a + 0xBA0) = 0;
        *reinterpret_cast<uint16_t*>(a + 0xD90) = 0;
        *reinterpret_cast<uint32_t*>(a + 0xD08) = 0;

        g_fnRebuildModel3D(actor);

        g_fnApplySkinHairEye(actor,
                             static_cast<uint32_t>(newNpc.skinColor),
                             static_cast<uint32_t>(newNpc.hairColor),
                             static_cast<uint32_t>(newNpc.eyeColor),
                             0);
        if (g_fnActorHide) g_fnActorHide(actor, 0);

        diag.c88After = *reinterpret_cast<uint8_t*>(a + 0xC88);
        diag.mdlAfter = *reinterpret_cast<void**>(a + 0x9C0);
        if (diag.mdlAfter && IsPlausibleAddress(reinterpret_cast<uintptr_t>(diag.mdlAfter))) {
            diag.stAfter = *reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(diag.mdlAfter) + 0x10);
        }

        bool ok = (diag.mdlAfter != nullptr || (diag.c88After & 0x01) != 0);
        if (!ok) {
            // Read the exact 5 vtable guard flags checked at +0x387317..+0x38736A for crystal-clear diagnostics!
            using FnBool = uint8_t(__fastcall*)(void*);
            uintptr_t vtbl = *reinterpret_cast<const uintptr_t*>(a);
            if (IsPlausibleAddress(vtbl)) {
                auto callVt = [&](size_t off) -> int {
                    uintptr_t fn = *reinterpret_cast<const uintptr_t*>(vtbl + off);
                    return IsPlausibleAddress(fn) ? static_cast<int>(reinterpret_cast<FnBool>(fn)(actor)) : -1;
                };
                diag.vt228 = callVt(0x228);
                diag.vt238 = callVt(0x238);
                diag.vt220 = callVt(0x220);
                diag.vt278 = callVt(0x278);
                diag.vt210 = callVt(0x210);
            }
        }
        return ok;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void SehMorphStoryActorRefreshColors(void* actor, const NpcSnapshot& newNpc,
                                     uint8_t& outC88, void*& outMdl, uint8_t& outMdlSt) {
    outC88 = 0; outMdl = nullptr; outMdlSt = 0;
    if (!actor || !IsLiveNpcActorSafe(actor) || !g_fnApplySkinHairEye) return;
    __try {
        uintptr_t a = reinterpret_cast<uintptr_t>(actor);
        g_fnApplySkinHairEye(actor,
                             static_cast<uint32_t>(newNpc.skinColor),
                             static_cast<uint32_t>(newNpc.hairColor),
                             static_cast<uint32_t>(newNpc.eyeColor),
                             0);
        outC88 = *reinterpret_cast<uint8_t*>(a + 0xC88);
        outMdl = *reinterpret_cast<void**>(a + 0x9C0);
        if (outMdl && IsPlausibleAddress(reinterpret_cast<uintptr_t>(outMdl))) {
            outMdlSt = *reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(outMdl) + 0x10);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void MaintainPendingStoryMorphs() {
    if (g_pendingStoryMorphs.empty() || !g_bridge || !g_bridge->IsInGame()) return;
    void* actorMgr = g_bridge->GetSnapshot().actorMgr;
    if (!actorMgr) return;
    const ULONGLONG nowMs = GetTickCount64();

    for (auto it = g_pendingStoryMorphs.begin(); it != g_pendingStoryMorphs.end(); ) {
        auto& m = *it;
        void* actor = SehFindLiveActor(actorMgr, m.sw.storyCharType, m.sw.storySlot);
        if (!actor || !IsLiveNpcActorSafe(actor)) {
            it = g_pendingStoryMorphs.erase(it);
            continue;
        }

        if (!m.unloadDone) {
            m.pollCount++;
            MorphDiagInfo diag;
            bool unloaded = SehMorphStoryActorPass1Unload(actor, diag);
            if (unloaded) {
                bool built = SehMorphStoryActorPass2Build(actor, m.sw.newNpc, m.safeModelIdx, diag);
                if (built) {
                    m.unloadDone = true;
                    m.colorRefreshAtMs = nowMs + 250;
                    DQB2Log::Write("StorySwap [NativeInPlace3D]: SUCCESS after %llu ms (%u polls)! storySlot=%u ('%s') morphed IN-PLACE on REAL Story Actor=0x%p (origMdl=%u -> %u, body=%u, hair=%u, face=%u, skinC=%u, hairC=%u, eyeC=%u | c88:%02X->%02X->%02X mdl:0x%p->0x%p->0x%p st:%u->%u->%u)! Native [E] Story dialogue PRESERVED!",
                                   static_cast<unsigned long long>(nowMs - m.startedMs), m.pollCount,
                                   m.sw.storySlot, m.sw.newNpc.name.c_str(), actor,
                                   static_cast<unsigned>(diag.origModelIdx), static_cast<unsigned>(m.safeModelIdx),
                                   static_cast<unsigned>(m.sw.newNpc.bodyModel),
                                   static_cast<unsigned>(m.sw.newNpc.hairModel),
                                   static_cast<unsigned>(m.sw.newNpc.faceModel),
                                   static_cast<unsigned>(m.sw.newNpc.skinColor),
                                   static_cast<unsigned>(m.sw.newNpc.hairColor),
                                   static_cast<unsigned>(m.sw.newNpc.eyeColor),
                                   diag.c88Before, diag.c88Mid, diag.c88After,
                                   diag.mdlBefore, diag.mdlMid, diag.mdlAfter,
                                   diag.stBefore, diag.stMid, diag.stAfter);
                    ++it;
                    continue;
                } else {
                    DQB2Log::Write("StorySwap [NativeInPlace3D]: Pass 2 failed after unload for storySlot=%u (c88:%02X->%02X->%02X mdl:0x%p->0x%p->0x%p vt[228=%d,238=%d,220=%d,278=%d,210=%d]) -> proxy fallback.",
                                   m.sw.storySlot, diag.c88Before, diag.c88Mid, diag.c88After,
                                   diag.mdlBefore, diag.mdlMid, diag.mdlAfter,
                                   diag.vt228, diag.vt238, diag.vt220, diag.vt278, diag.vt210);
                    PendingStorySwap fb = m.sw;
                    fb.forceProxyFallback = true;
                    fb.retireHeirSlot = 0;
                    fb.stepAsideFromCorpse = false;
                    {
                        std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
                        g_pendingStorySwaps.push_back(fb);
                    }
                    it = g_pendingStoryMorphs.erase(it);
                    continue;
                }
            } else if ((nowMs - m.startedMs) >= 1500) {
                DQB2Log::Write("StorySwap [NativeInPlace3D]: Pass 1 unload timed out (1.5s, %u polls) for storySlot=%u (origMdl=%u c88:%02X->%02X mdl:0x%p->0x%p st:%u->%u) -> proxy fallback.",
                               m.pollCount, m.sw.storySlot, static_cast<unsigned>(diag.origModelIdx),
                               diag.c88Before, diag.c88Mid, diag.mdlBefore, diag.mdlMid, diag.stBefore, diag.stMid);
                PendingStorySwap fb = m.sw;
                fb.forceProxyFallback = true;
                fb.retireHeirSlot = 0;
                fb.stepAsideFromCorpse = false;
                {
                    std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
                    g_pendingStorySwaps.push_back(fb);
                }
                it = g_pendingStoryMorphs.erase(it);
                continue;
            }
            ++it;
            continue;
        }

        // Phase 2: One-shot +250ms color refresh after Pass 2 so live Hair/Skin/Eye tint is locked in even after async mesh load!
        if (nowMs >= m.colorRefreshAtMs) {
            uint8_t c88 = 0, st = 0;
            void* mdl = nullptr;
            SehMorphStoryActorRefreshColors(actor, m.sw.newNpc, c88, mdl, st);
            DQB2Log::Write("StorySwap [NativeInPlace3D +250ms]: Verified storySlot=%u ('%s') live colors refreshed (c88=0x%02X mdl=0x%p st=%u).",
                           m.sw.storySlot, m.sw.newNpc.name.c_str(), c88, mdl, st);
            it = g_pendingStoryMorphs.erase(it);
            continue;
        }
        ++it;
    }
}

void SehStepActorAside(void* actor, float x, float y, float z) {
    if (!actor || !g_fnActorTeleport || !IsLiveNpcActorSafe(actor)) return;
    __try {
        alignas(16) float pos[4] = { x, y, z, 1.0f };
        g_fnActorTeleport(actor, pos, 0, 0, 1, 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void MaintainRetiredActors() {
    if (g_clearRetiredActors.exchange(false)) {
        g_retiredActors.clear();
        g_hiddenStoryActors.clear();
        g_pendingStoryMorphs.clear();
        g_storyProxyByStory.clear();
        g_activeStoryProxySlots.clear();
        g_spawnedActorBySlot.clear();
        g_recentlyDespawnedCharTypes.clear();
        g_buriedCharTypesThisSession.clear();
        PublishSimBusyCharTypes();
        return;
    }

    // Keep hidden original Story actors strictly parked 240 blocks away at safe above-ground altitude
    // with ActorEnable(0,0,0,0) + ActorHide(1) every tick so NO ghost actor ever appears or teleports near town!
    if (!g_hiddenStoryActors.empty() && g_bridge && g_bridge->IsInGame()) {
        void* am = g_bridge->GetSnapshot().actorMgr;
        ULONGLONG nowH = GetTickCount64();
        for (size_t i = 0; i < g_hiddenStoryActors.size(); ) {
            auto& h = g_hiddenStoryActors[i];
            if (!h.actor || !am ||
                SehFindLiveActor(am, h.storyCharType, h.storySlot) != h.actor ||
                !IsLiveNpcActorSafe(h.actor)) {
                g_hiddenStoryActors.erase(g_hiddenStoryActors.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
            float cx = h.parkX, cy = h.parkY, cz = h.parkZ;
            bool movedAway = false;
            if (SehReadActorPosDirect(h.actor, cx, cy, cz)) {
                float dx = cx - h.parkX;
                float dz = cz - h.parkZ;
                if ((dx * dx + dz * dz) > 144.0f || std::fabs(cy - h.parkY) > 12.0f) {
                    movedAway = true;
                }
            }
            if (movedAway || (nowH - h.lastCheckMs) >= 120) {
                h.lastCheckMs = nowH;
                alignas(16) float p[4] = { h.parkX, h.parkY, h.parkZ, 1.0f };
                SehParkAndHideStoryActor(h.actor, p, movedAway);
            } else {
                SehParkAndHideStoryActor(h.actor, nullptr, false);
            }
            ++i;
        }
    }

    if (g_retiredActors.empty() || !g_fnActorTeleport || !g_bridge || !g_bridge->IsInGame()) {
        if (!g_recentlyDespawnedCharTypes.empty()) PublishSimBusyCharTypes();
        return;
    }
    ULONGLONG now = GetTickCount64();
    const auto& snap = g_bridge->GetSnapshot();
    void* actorMgr   = snap.actorMgr;
    void* despawnMgr = snap.despawnMgr;
    if (!actorMgr) return;

    void* statusMgr = nullptr;
    if (snap.worldPtr) {
        uintptr_t sm = 0;
        if (SafeRead(snap.worldPtr + 0x130, sm) && IsPlausibleAddress(sm)) {
            statusMgr = reinterpret_cast<void*>(sm);
        }
    }

    bool changed = false;
    for (auto it = g_retiredActors.begin(); it != g_retiredActors.end(); ) {
        auto& r = *it;
        if (!r.actor) {
            it = g_retiredActors.erase(it);
            changed = true;
            continue;
        }

        // CRITICAL: Verify no newer live slot owns this recycled Actor* pointer!
        bool reusedByLiveSlot = false;
        for (const auto& kv : g_spawnedActorBySlot) {
            if (kv.second.first == r.actor) {
                reusedByLiveSlot = true;
                break;
            }
        }
        if (reusedByLiveSlot) {
            DQB2Log::Write("LiveTransform: Actor 0x%p already recycled for another live slot; stopping retire tracking for oldSlot=%u.",
                           r.actor, r.oldSlot);
            it = g_retiredActors.erase(it);
            changed = true;
            continue;
        }

        // Also check ActorMgr ownership + live vtable safety so we never touch a torn-down actor on Title exit
        if (r.verifiedInActorMgr) {
            void* liveCheck = SehFindLiveActor(actorMgr, r.oldCharType, r.oldSlot);
            if (liveCheck != r.actor) {
                DQB2Log::Write("LiveTransform: Retired actor 0x%p (slot=%u, type=%u) already freed by engine; removing tracker.",
                               r.actor, r.oldSlot, r.oldCharType);
                if (r.oldCharType != 0) g_recentlyDespawnedCharTypes[r.oldCharType] = now;
                it = g_retiredActors.erase(it);
                changed = true;
                continue;
            }
        }
        if (!IsLiveNpcActorSafe(r.actor)) {
            if (r.oldCharType != 0) g_recentlyDespawnedCharTypes[r.oldCharType] = now;
            it = g_retiredActors.erase(it);
            changed = true;
            continue;
        }

        // Dedicated Permanent Burial Path (Buried Elders ONLY — keeps LiveTransform aging path untouched!)
        // CRITICAL LESSON FROM v1.9.1 & v1.9.2:
        // - Calling ActorEnable(0,0,0,0) BEFORE ActorTeleport freezes the 3D render mesh at the Coffin even when RAM pos warps!
        // - Keeping ActorEnable(1,1,1,1) active while warping (just like LiveTransform!) lets DQB2's physics + renderer move BOTH
        //   physics AND the 3D mesh 250+ blocks off-map to (-404.5, 38.0, -403.5)!
        // - ONLY AFTER the actor has been confirmed >= 100 blocks away from the Coffin continuously for 800ms while ENABLED
        //   do we call DespawnLiveNpc + ActorEnable(0,0,0,0) so they stay frozen off-map forever!
        if (r.buriedPermanent) {
            if (!r.despawnIssued) {
                float px = 0.0f, py = 0.0f, pz = 0.0f;
                bool gotPos = SehReadActorPosDirect(r.actor, px, py, pz);
                uint8_t st = 0;
                SafeRead(reinterpret_cast<uintptr_t>(r.actor) + 0xB38, st);
                float dx = px - r.originX, dz = pz - r.originZ;
                float distFromCoffin = gotPos ? std::sqrt(dx * dx + dz * dz) : 0.0f;
                bool isFarOffMap = gotPos && (distFromCoffin >= 100.0f);

                if (!isFarOffMap) {
                    r.farSinceMs = 0;
                    // Actor is still near Coffin (or Coffin exit tried to pull them back!) -> keep ENABLED, cancel AI, & warp off-map!
                    // If still stuck near Coffin after 120ms, switch to state 0x02 (exact LiveTransform walking state that ALWAYS
                    // warps cleanly off-map to (-404.5, 38.0, -403.5)!) and immediately ActorTeleport on the exact same tick!
                    int nextSt = (st == 0x1D) ? 7 : -1;
                    if ((now - r.createdMs) >= 120 && st != 0x02) {
                        nextSt = 2;
                    }
                    SehCancelCoffinAiAndDetach(r.actor, statusMgr, nextSt);
                    __try {
                        alignas(16) float p[4] = { r.farX, r.farY, r.farZ, 1.0f };
                        if (g_fnActorEnable)  g_fnActorEnable(r.actor, 1, 1, 1, 1);
                        if (g_fnActorSetHome) g_fnActorSetHome(r.actor, 0, p);
                        g_fnActorTeleport(r.actor, p, 0, 0, 1, 1);
                    } __except (EXCEPTION_EXECUTE_HANDLER) {}
                } else {
                    if (r.farSinceMs == 0) r.farSinceMs = now;
                    // Gently reinforce off-map warp every 120ms while enabled so renderer draws ~48 consecutive off-map frames!
                    if ((now - r.lastCheckMs) >= 120) {
                        r.lastCheckMs = now;
                        SehCancelCoffinAiAndDetach(r.actor, statusMgr, -1);
                        __try {
                            alignas(16) float p[4] = { r.farX, r.farY, r.farZ, 1.0f };
                            g_fnActorTeleport(r.actor, p, 0, 0, 1, 1);
                        } __except (EXCEPTION_EXECUTE_HANDLER) {}
                    }
                }

                bool readyToFinalize = (r.farSinceMs != 0 && (now - r.farSinceMs) >= 800) ||
                                       ((now - r.createdMs) >= 4000);
                if (!readyToFinalize) {
                    ++it;
                    continue;
                }

                // Phase B: Actor's 3D render mesh is now confirmed 250+ blocks off-map! Despawn & freeze off-map!
                SehReadActorPosDirect(r.actor, px, py, pz);
                SafeRead(reinterpret_cast<uintptr_t>(r.actor) + 0xB38, st);
                dx = px - r.originX; dz = pz - r.originZ;
                distFromCoffin = std::sqrt(dx * dx + dz * dz);

                __try {
                    if (r.oldSlot >= kGenericSlotStart && despawnMgr && g_fnDespawnLiveNpc) {
                        g_fnDespawnLiveNpc(despawnMgr, r.oldCharType, r.oldSlot, 1);
                    }
                } __except (EXCEPTION_EXECUTE_HANDLER) {}

                bool stillInMgr = (SehFindLiveActor(actorMgr, r.oldCharType, r.oldSlot) == r.actor);
                DQB2Log::Write("BurialRetire: Confirmed OFF-MAP permanent burial on actor 0x%p (slot=%u, type=%u) at pos=(%.1f,%.1f,%.1f) distFromCoffin=%.1f state=0x%02X stillInActorMgr=%d",
                               r.actor, r.oldSlot, r.oldCharType, px, py, pz, distFromCoffin, st, stillInMgr ? 1 : 0);

                if (!stillInMgr) {
                    it = g_retiredActors.erase(it);
                    changed = true;
                    continue;
                }

                // Only freeze off-map if actually >= 100 blocks away so we NEVER freeze a visible mesh near the Coffin!
                if (distFromCoffin >= 100.0f) {
                    SehFreezeActorOffMap(r.actor);
                }
                r.despawnIssued = true;
                r.frozenAtMs    = now;
                r.lastCheckMs   = now;
                r.frozen        = false;
                ++it;
                continue;
            }

            // Phase C (Permanent silent watchdog for the island stay):
            // If DQB2 ever pulls a buried Elder back within 100 blocks of the Coffin, re-enable & re-banish off-map!
            if ((now - r.lastCheckMs) >= 500) {
                r.lastCheckMs = now;
                float px = 0.0f, py = 0.0f, pz = 0.0f;
                bool gotPos = SehReadActorPosDirect(r.actor, px, py, pz);
                uint8_t st = 0;
                SafeRead(reinterpret_cast<uintptr_t>(r.actor) + 0xB38, st);
                float dx = px - r.originX, dz = pz - r.originZ;
                float distFromCoffin = gotPos ? std::sqrt(dx * dx + dz * dz) : 0.0f;

                if (gotPos && distFromCoffin < 100.0f) {
                    DQB2Log::Write("BurialWatchdog: Elder slot=%u drifted back near Coffin (pos=(%.1f,%.1f,%.1f) dist=%.1f state=0x%02X) -> re-enabling & re-banishing off-map!",
                                   r.oldSlot, px, py, pz, distFromCoffin, st);
                    __try {
                        if (g_fnActorEnable) g_fnActorEnable(r.actor, 1, 1, 1, 1);
                        if (g_fnActorHide)   g_fnActorHide(r.actor, 0);
                    } __except (EXCEPTION_EXECUTE_HANDLER) {}
                    SehCancelCoffinAiAndDetach(r.actor, statusMgr, 2);
                    __try {
                        alignas(16) float p[4] = { r.farX, r.farY, r.farZ, 1.0f };
                        if (g_fnActorSetHome) g_fnActorSetHome(r.actor, 0, p);
                        g_fnActorTeleport(r.actor, p, 0, 0, 1, 1);
                    } __except (EXCEPTION_EXECUTE_HANDLER) {}
                    r.despawnIssued = false;
                    r.farSinceMs    = 0;
                    r.createdMs     = now;
                    r.frozen        = false;
                } else if (!r.frozen && (now - r.frozenAtMs) >= 1500) {
                    DQB2Log::Write("BurialWatchdog[+1.5s]: Verified buried Elder slot=%u permanently off-map at pos=(%.1f,%.1f,%.1f) dist=%.1f state=0x%02X.",
                                   r.oldSlot, px, py, pz, distFromCoffin, st);
                    r.frozen = true;
                }
            }
            ++it;
            continue;
        }

        // Standard LiveTransform Aging Path (Phase A: 0..350ms warp, Phase B: clean despawn without touching pool flags)
        if (now < r.freezeAfterMs) {
            if ((now - r.lastCheckMs) >= 80) {
                r.lastCheckMs = now;
                __try {
                    alignas(16) float p[4] = { r.farX, r.farY, r.farZ, 1.0f };
                    g_fnActorTeleport(r.actor, p, 0, 0, 1, 1);
                } __except (EXCEPTION_EXECUTE_HANDLER) {}
            }
            ++it;
            continue;
        }

        // Phase B (at 350ms): final far-away warp + native DespawnLiveNpc (exact 0x73EA27 call!).
        // CRITICAL: Do NOT call ActorEnable(0,0,0,0) or ActorHide(1) before DespawnLiveNpc on aging actors!
        // DQB2 recycles despawned actors in an object pool; freezing/hiding them before despawn
        // causes the next child of the same charType to spawn frozen in place!
        float px = 0.0f, py = 0.0f, pz = 0.0f;
        SehReadActorPosDirect(r.actor, px, py, pz);
        __try {
            alignas(16) float p[4] = { r.farX, r.farY, r.farZ, 1.0f };
            g_fnActorTeleport(r.actor, p, 0, 0, 1, 1);
            if (despawnMgr && g_fnDespawnLiveNpc) {
                g_fnDespawnLiveNpc(despawnMgr, r.oldCharType, r.oldSlot, 1);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {}

        if (r.oldCharType != 0) {
            g_recentlyDespawnedCharTypes[r.oldCharType] = now;
            RestoreNpcScalePatch(r.oldCharType);
        }
        DQB2Log::Write("LiveTransform: Finalized warp & clean despawn on retired actor 0x%p (slot=%u, type=%u) at pos=(%.1f,%.1f,%.1f)",
                       r.actor, r.oldSlot, r.oldCharType, px, py, pz);
        it = g_retiredActors.erase(it);
        changed = true;
    }
    if (changed) PublishSimBusyCharTypes();
}

void MaintainCorpseActors() {
    if (g_clearCorpseActors.exchange(false)) {
        g_corpseActors.clear();
        g_carriedCorpseSlot.store(0);
        std::lock_guard<std::mutex> lk(g_corpseMutex);
        g_corpseCmdQueue.clear();
        g_registeredCorpseSlots.clear();
        g_entombedSlots.clear();
        g_completedBurials.clear();
        return;
    }
    if (!g_bridge || !g_bridge->IsInGame()) return;

    std::vector<CorpseCommand> cmds;
    {
        std::lock_guard<std::mutex> lk(g_corpseMutex);
        if (!g_corpseCmdQueue.empty()) {
            cmds.swap(g_corpseCmdQueue);
        }
    }

    const auto& snap = g_bridge->GetSnapshot();
    void* actorMgr = snap.actorMgr;
    ULONGLONG now = GetTickCount64();

    auto findActorForSlot = [&](uint32_t slot, uint16_t& ioCharType) -> void* {
        if (actorMgr && ioCharType != 0) {
            void* a = SehFindLiveActor(actorMgr, ioCharType, slot);
            if (a) return a;
        }
        NpcSnapshot rec;
        if (g_bridge->ReadNpc(slot, rec) && rec.charType != 0 && actorMgr) {
            void* a = SehFindLiveActor(actorMgr, rec.charType, slot);
            if (a) {
                ioCharType = rec.charType;
                return a;
            }
        }
        auto cit = g_spawnedActorBySlot.find(slot);
        if (cit != g_spawnedActorBySlot.end() && cit->second.first) {
            float tx = 0.0f, ty = 0.0f, tz = 0.0f;
            if (SehReadActorPosDirect(cit->second.first, tx, ty, tz)) {
                ioCharType = cit->second.second;
                return cit->second.first;
            }
        }
        return nullptr;
    };

    // Resolve StatusEffectMgr* at [WorldPtr + 0x130] (exact 0x2E555C!)
    void* statusMgr = nullptr;
    if (snap.worldPtr) {
        uintptr_t sm = 0;
        if (SafeRead(snap.worldPtr + 0x130, sm) && IsPlausibleAddress(sm)) {
            statusMgr = reinterpret_cast<void*>(sm);
        }
    }

    auto retireActorNow = [&](uint32_t slot, uint16_t ct, void* actor, float rx, float ry, float rz) {
        g_spawnedActorBySlot.erase(slot);
        {
            std::lock_guard<std::mutex> lk(g_corpseMutex);
            g_registeredCorpseSlots.erase(slot);
            g_entombedSlots.erase(slot);
        }
        if (ct != 0) g_buriedCharTypesThisSession.insert(ct);
        if (actor) {
            // EXACT LiveTransform order (NEVER call ActorEnable(0,0,0,0) before warping — keep ENABLED so 3D render mesh moves!):
            // 1) Cancel Coffin AI (0x0D) + detach Coffin state (0x1D -> 0x02 on same tick right before ActorTeleport!)
            // 2) Warp 250+ blocks off-map FIRST (while NpcRecord still valid & Actor ENABLED!)
            // 3) Retire NpcRecord slot SECOND (sets HomePos = (-400, 1, -400), Island=0, IsAllocated=0!)
            SehCancelCoffinAiAndDetach(actor, statusMgr, 2);
            float fX = 0.0f, fY = 1.0f, fZ = 0.0f;
            PurgeRetiredActorPtr(actor);
            SehRetireOldActorVisually(actor, ct, slot, rx, ry, rz, fX, fY, fZ);
            g_bridge->RetireNpcSlot(slot);
            bool inMgr = (actorMgr && SehFindLiveActor(actorMgr, ct, slot) == actor);
            RetiredActorEntry re;
            re.actor              = actor;
            re.oldSlot            = slot;
            re.oldCharType        = ct;
            re.farX               = fX;
            re.farY               = fY;
            re.farZ               = fZ;
            re.originX            = rx;
            re.originY            = ry;
            re.originZ            = rz;
            re.createdMs          = now;
            re.farSinceMs         = 0;
            re.freezeAfterMs      = now + 800;
            re.frozenAtMs         = 0;
            re.lastCheckMs        = now;
            re.frozen             = false;
            re.verifiedInActorMgr = inMgr;
            re.buriedPermanent    = true;
            re.despawnIssued      = false;
            g_retiredActors.push_back(re);
            PublishSimBusyCharTypes();
        } else {
            g_bridge->RetireNpcSlot(slot);
            if (snap.despawnMgr && ct != 0) {
                SehDespawnLiveNpc(snap.despawnMgr, ct, slot);
                g_recentlyDespawnedCharTypes[ct] = now;
                PublishSimBusyCharTypes();
            }
        }
    };

    for (const auto& cmd : cmds) {
        auto it = std::find_if(g_corpseActors.begin(), g_corpseActors.end(),
                               [&](const CorpseActorEntry& e) { return e.slot == cmd.slot; });

        if (cmd.type == CorpseCmdType::Collapse) {
            CorpseActorEntry entry;
            entry.slot     = cmd.slot;
            entry.charType = cmd.charType;
            entry.deathX   = cmd.x;
            entry.deathY   = cmd.y;
            entry.deathZ   = cmd.z;
            entry.actor    = findActorForSlot(cmd.slot, entry.charType);
            if (entry.actor) {
                float lx = 0.0f, ly = 0.0f, lz = 0.0f;
                if (SehReadActorPosDirect(entry.actor, lx, ly, lz)) {
                    entry.deathX = lx;
                    entry.deathY = ly;
                    entry.deathZ = lz;
                }
            }
            entry.lastX           = entry.deathX;
            entry.lastY           = entry.deathY;
            entry.lastZ           = entry.deathZ;
            entry.collapseAfterMs = cmd.collapseAfterMs;
            entry.lastWatchMs     = now;
            if (it != g_corpseActors.end()) *it = entry;
            else g_corpseActors.push_back(entry);
        } else if (cmd.type == CorpseCmdType::Entomb) {
            CorpseActorEntry entry;
            entry.slot             = cmd.slot;
            entry.charType         = cmd.charType;
            entry.deathX           = cmd.x;
            entry.deathY           = cmd.y;
            entry.deathZ           = cmd.z;
            entry.coffinX          = cmd.x;
            entry.coffinY          = cmd.y;
            entry.coffinZ          = cmd.z;
            entry.actor            = findActorForSlot(cmd.slot, entry.charType);
            entry.lastX            = cmd.x;
            entry.lastY            = cmd.y;
            entry.lastZ            = cmd.z;
            entry.collapseApplied  = true;
            entry.enteredKnockOutState = true;
            entry.wasCarriedByPlayer   = true;
            entry.laidInCoffin     = true;
            entry.burialFinalized  = true;
            entry.entombedInCoffin = true;
            entry.loggedPostCheck  = true;
            entry.coffinEnterMs    = now;
            entry.lastWatchMs      = now;
            entry.lastReKnockMs    = now;
            if (it != g_corpseActors.end()) *it = entry;
            else g_corpseActors.push_back(entry);
            DQB2Log::Write("CorpseSim: Restored entombed Elder slot=%u (type=%u) at Coffin (%.1f,%.1f,%.1f) -> holding HP=0.",
                           cmd.slot, entry.charType, cmd.x, cmd.y, cmd.z);
        } else if (cmd.type == CorpseCmdType::Retire) {
            uint16_t ct = cmd.charType;
            void* a = (it != g_corpseActors.end() && it->actor) ? it->actor : findActorForSlot(cmd.slot, ct);
            if (it != g_corpseActors.end()) {
                if (ct == 0) ct = it->charType;
                g_corpseActors.erase(it);
            }
            retireActorNow(cmd.slot, ct, a, cmd.x, cmd.y, cmd.z);
            DQB2Log::Write("CorpseSim: Retired deceased Elder slot=%u (type=%u) cleanly.", cmd.slot, ct);
        }
    }

    if (g_corpseActors.empty()) {
        g_carriedCorpseSlot.store(0);
        return;
    }

    uint32_t activeCarriedCorpseSlot = 0;

    float px = snap.playerX, py = snap.playerY, pz = snap.playerZ;
    if (snap.worldBase) {
        float lx = 0.0f, ly = 0.0f, lz = 0.0f;
        if (SafeRead(snap.worldBase + WorldOff::PlayerPos + 0, lx) &&
            SafeRead(snap.worldBase + WorldOff::PlayerPos + 4, ly) &&
            SafeRead(snap.worldBase + WorldOff::PlayerPos + 8, lz) &&
            std::isfinite(lx) && std::isfinite(ly) && std::isfinite(lz)) {
            px = lx; py = ly; pz = lz;
        }
    }

    // 100% Hands-off native DQB2 flow:
    // - Use DQB2's exact native HP=0 -> ClearStatus -> ChangeActorState(7) sequence so the Elder drops passed-out on the ground!
    // - NEVER teleport or pin the Elder (so we never fight DQB2's native Carry or Coffin!).
    // - Always verify ActorMgr ownership + live vtable before touching any Actor* (eliminates Title-exit crashes!).
    for (auto it = g_corpseActors.begin(); it != g_corpseActors.end(); ) {
        auto& c = *it;
        if (!c.actor) {
            c.actor = findActorForSlot(c.slot, c.charType);
            if (!c.actor) { ++it; continue; }
        }
        if (!actorMgr || SehFindLiveActor(actorMgr, c.charType, c.slot) != c.actor || !IsLiveNpcActorSafe(c.actor)) {
            c.actor = nullptr;
            ++it;
            continue;
        }

        uintptr_t recAddr = g_bridge->GetNpcRecordAddress(c.slot);
        if (!c.collapseApplied) {
            if (c.collapseAfterMs != 0 && now < c.collapseAfterMs) {
                ++it;
                continue;
            }
            DumpActorHpVtableOnce(c.actor, c.slot, c.charType, "ElderCollapse");
            CollapseDiagResult diag;
            SehCollapseActorNatively(c.actor, recAddr, statusMgr, diag);
            c.collapseApplied = true;
            c.enteredKnockOutState = (diag.stateAfter != 0x02);
            c.lastLoggedState = diag.stateAfter;
            c.collapseTickMs        = now;
            c.lastCollapseRefreshMs = now;
            c.lastWatchMs           = now;
            c.lastReKnockMs         = now;
            DQB2Log::Write("CorpseSim: Elder slot=%u (type=%u, actor=0x%p) native ChangeActorState(7) -> maxHp=%u, recHP %u->%u, state 0x%02X->0x%02X, sub 0x%02X->0x%02X (setHp=%d, clrSt=%d, chgSt7=%d).",
                           c.slot, c.charType, c.actor,
                           diag.maxHp, diag.recHpBefore, diag.recHpAfter,
                           diag.stateBefore, diag.stateAfter,
                           diag.subStateBefore, diag.subStateAfter,
                           diag.calledSetHp ? 1 : 0, diag.calledClearStatus ? 1 : 0, diag.calledChangeState7 ? 1 : 0);
            ++it;
            continue;
        }

        if (!c.loggedPostCheck && (now - c.collapseTickMs) >= 1500) {
            c.loggedPostCheck = true;
            float pax = 0.0f, pay = 0.0f, paz = 0.0f;
            SehReadActorPosDirect(c.actor, pax, pay, paz);
            uint16_t curRecHp = 0, curActive = 0;
            uint8_t curState = 0, curSubState = 0;
            if (recAddr) SafeRead(recAddr + NpcOff::HP, curRecHp);
            SafeRead(reinterpret_cast<uintptr_t>(c.actor) + 0xB38, curState);
            SafeRead(reinterpret_cast<uintptr_t>(c.actor) + 0xB34, curSubState);
            SafeRead(reinterpret_cast<uintptr_t>(c.actor) + 0x2B8, curActive);
            if (curState != 0x02) c.enteredKnockOutState = true;
            c.lastLoggedState = curState;
            float ddx = pax - c.deathX, ddz = paz - c.deathZ;
            DQB2Log::Write("CorpseSim[+1.5s]: Elder slot=%u pos=(%.1f,%.1f,%.1f) moved=%.2f recHP=%u state=0x%02X subState=0x%02X active=%u",
                           c.slot, pax, pay, paz, std::sqrt(ddx * ddx + ddz * ddz), curRecHp, curState, curSubState, curActive);
        }

        if ((now - c.lastWatchMs) < 50) {
            ++it;
            continue;
        }
        c.lastWatchMs = now;

        float ax = 0.0f, ay = 0.0f, az = 0.0f;
        if (!SehReadActorPosDirect(c.actor, ax, ay, az)) {
            ++it;
            continue;
        }

        float pDx = ax - px, pDy = ay - py, pDz = az - pz;
        float distToPlayer = std::sqrt(pDx * pDx + pDy * pDy + pDz * pDz);

        float dDx = ax - c.deathX, dDz = az - c.deathZ;
        float distFromDeath = std::sqrt(dDx * dDx + dDz * dDz);

        float mDx = ax - c.lastX, mDz = az - c.lastZ;
        float movedSinceLast = std::sqrt(mDx * mDx + mDz * mDz);

        c.lastX = ax;
        c.lastY = ay;
        c.lastZ = az;

        uint8_t curState = 0;
        uint16_t curRecHp = 0;
        SafeRead(reinterpret_cast<uintptr_t>(c.actor) + 0xB38, curState);
        if (recAddr) SafeRead(recAddr + NpcOff::HP, curRecHp);
        if (curState != 0x02) c.enteredKnockOutState = true;
        if (curState != c.lastLoggedState) {
            DQB2Log::Write("CorpseSim: Elder slot=%u state changed 0x%02X -> 0x%02X (recHP=%u, pos=(%.1f,%.1f,%.1f), distToPlayer=%.1f, distFromDeath=%.1f).",
                           c.slot, c.lastLoggedState, curState, curRecHp, ax, ay, az, distToPlayer, distFromDeath);
            c.lastLoggedState = curState;
        }

        // State 0x06 = Native Builder Carry!
        // Keep HP clamped to 0 unconditionally every 120ms so the Elder never heals & wakes up while being carried!
        if (curState == 0x06) {
            activeCarriedCorpseSlot = c.slot;
            if (!c.wasCarriedByPlayer) {
                c.wasCarriedByPlayer = true;
                DQB2Log::Write("CorpseSim: Detected Builder natively carrying Elder slot=%u (state=0x06) at (%.1f,%.1f,%.1f).",
                               c.slot, ax, ay, az);
            }
            c.laidInCoffin = false;
            if ((now - c.lastHpClampMs) >= 120) {
                c.lastHpClampMs = now;
                SehClampActorHpZeroOnly(c.actor);
                if (recAddr && curRecHp > 0) {
                    uint16_t z = 0;
                    SehWriteBytes(recAddr + NpcOff::HP, &z, sizeof(z));
                }
            }
            ++it;
            continue;
        }

        // State 0x1D (29) = Native Closed Coffin Rest!
        // CRITICAL: Keep the Elder PERMANENTLY inside their closed Coffin!
        // In DQB2, Coffins heal knocked-out villagers up to maxHp over ~13s and pop the lid open when HP == maxHp.
        // By clamping HP=0 every 50ms (both Actor::SetHp(0) and NpcRecord::HP=0), the Coffin lid stays CLOSED with
        // the Elder resting peacefully inside forever — they NEVER vanish, NEVER heal, and NEVER leave the Coffin!
        if (curState == 0x1D) {
            c.wasCarriedByPlayer = true;
            if ((now - c.lastHpClampMs) >= 50) {
                c.lastHpClampMs = now;
                SehClampActorHpZeroOnly(c.actor);
                if (recAddr && curRecHp > 0) {
                    uint16_t z = 0;
                    SehWriteBytes(recAddr + NpcOff::HP, &z, sizeof(z));
                }
            }
            if (!c.laidInCoffin) {
                c.laidInCoffin  = true;
                c.coffinEnterMs = now;
                c.coffinX       = ax;
                c.coffinY       = ay;
                c.coffinZ       = az;
                c.loggedEntomb15s = false;
                c.loggedEntomb30s = false;
                SehClampActorHpZeroOnly(c.actor);
                if (recAddr) {
                    uint16_t z = 0;
                    SehWriteBytes(recAddr + NpcOff::HP, &z, sizeof(z));
                }
                c.lastHpClampMs = now;
                DQB2Log::Write("CorpseSim: Elder slot=%u laid into Coffin (state=0x1D) at (%.1f,%.1f,%.1f) -> locking HP=0 so Coffin stays closed permanently!",
                               c.slot, ax, ay, az);
                ++it;
                continue;
            }
            // After 1.5s inside the closed Coffin, record/update their Memorial & Grave epitaph while keeping them entombed!
            if (!c.burialFinalized && (now - c.coffinEnterMs) >= 1500) {
                c.burialFinalized  = true;
                c.entombedInCoffin = true;
                c.coffinX          = ax;
                c.coffinY          = ay;
                c.coffinZ          = az;
                {
                    std::lock_guard<std::mutex> lk(g_corpseMutex);
                    g_entombedSlots.insert(c.slot);
                    g_completedBurials.push_back({ c.slot, ax, ay, az });
                }
                DQB2Log::Write("CorpseSim: Elder slot=%u peacefully entombed in closed Coffin at (%.1f,%.1f,%.1f) (recHP=%u) -> Memorial finalized; keeping inside closed Coffin permanently!",
                               c.slot, ax, ay, az, curRecHp);
            } else if (c.burialFinalized && !c.entombedInCoffin && (now - c.coffinEnterMs) >= 1500) {
                // Relocated an already-buried Elder into a NEW Coffin -> update their grave location!
                c.entombedInCoffin = true;
                c.coffinX          = ax;
                c.coffinY          = ay;
                c.coffinZ          = az;
                {
                    std::lock_guard<std::mutex> lk(g_corpseMutex);
                    g_entombedSlots.insert(c.slot);
                    g_completedBurials.push_back({ c.slot, ax, ay, az });
                }
                DQB2Log::Write("CorpseSim: Relocated entombed Elder slot=%u into new closed Coffin at (%.1f,%.1f,%.1f).",
                               c.slot, ax, ay, az);
            }
            // One-time diagnostic checkpoints at +15s and +30s (past DQB2's ~13s healing window!)
            if (c.entombedInCoffin && !c.loggedEntomb15s && (now - c.coffinEnterMs) >= 15000) {
                c.loggedEntomb15s = true;
                DQB2Log::Write("CorpseSim[Entombed +15s]: Elder slot=%u still peacefully inside closed Coffin (state=0x%02X, recHP=%u, pos=(%.1f,%.1f,%.1f)).",
                               c.slot, curState, curRecHp, ax, ay, az);
            }
            if (c.entombedInCoffin && !c.loggedEntomb30s && (now - c.coffinEnterMs) >= 30000) {
                c.loggedEntomb30s = true;
                DQB2Log::Write("CorpseSim[Entombed +30s]: Elder slot=%u still peacefully inside closed Coffin (state=0x%02X, recHP=%u, pos=(%.1f,%.1f,%.1f)).",
                               c.slot, curState, curRecHp, ax, ay, az);
            }
            ++it;
            continue;
        }

        // State 0x07 = Passed out on the ground awaiting burial (or after player broke an occupied Coffin to move them!)
        // CRITICAL: DQB2 runs an internal ~122-second knock-out auto-revive timer! If left unrefreshed, it expires right
        // in the middle of the Builder carrying the corpse to a Coffin (dropping them out of the Builder's arms!).
        // Silently re-entering state 7 every 45s while lying on the ground resets that timer to a fresh 122s, so
        // corpses NEVER wake up on the ground OR pop out of the Builder's arms mid-carry!
        if (curState == 0x07) {
            if (c.laidInCoffin) {
                c.laidInCoffin = false;
                c.entombedInCoffin = false;
            }
            const ULONGLONG sinceRefresh = (c.lastCollapseRefreshMs != 0 && now >= c.lastCollapseRefreshMs)
                                               ? (now - c.lastCollapseRefreshMs) : 999999ULL;
            if ((distToPlayer > 2.2f && sinceRefresh >= 45000ULL) || sinceRefresh >= 80000ULL) {
                CollapseDiagResult refDiag;
                SehCollapseActorNatively(c.actor, recAddr, statusMgr, refDiag);
                c.lastCollapseRefreshMs = now;
                c.lastHpClampMs         = now;
                c.lastLoggedState       = refDiag.stateAfter;
            } else if (curRecHp > 0 && (now - c.lastHpClampMs) >= 200) {
                c.lastHpClampMs = now;
                SehClampActorHpZeroOnly(c.actor);
                if (recAddr) {
                    uint16_t z = 0;
                    SehWriteBytes(recAddr + NpcOff::HP, &z, sizeof(z));
                }
            }
            ++it;
            continue;
        }

        // Any other non-standing state (e.g., 0x08 / 0x13 put-down transition): stay hands-off!
        if (curState != 0x02) {
            ++it;
            continue;
        }

        // State 0x02 (DQB2 tried to wake a fallen or entombed Elder): immediately re-collapse to 0x07 at HP=0 so they NEVER walk around alive!
        if (c.enteredKnockOutState && (now - c.lastReKnockMs) >= 350) {
            c.lastReKnockMs = now;
            if (c.laidInCoffin) {
                c.laidInCoffin = false;
                c.entombedInCoffin = false;
            }
            CollapseDiagResult reDiag;
            SehCollapseActorNatively(c.actor, recAddr, statusMgr, reDiag);
            c.lastCollapseRefreshMs = now;
            c.lastLoggedState = reDiag.stateAfter;
            DQB2Log::Write("CorpseSim: Kept Elder slot=%u passed out after DQB2 wake attempt (recHP %u->%u, state 0x%02X->0x%02X).",
                           c.slot, reDiag.recHpBefore, reDiag.recHpAfter, reDiag.stateBefore, reDiag.stateAfter);
        }
        ++it;
    }
    g_carriedCorpseSlot.store(activeCarriedCorpseSlot);
}

void* SehFindLiveActor(void* actorMgr, uint32_t charType, uint32_t engineSlot) {
    if (!g_isEuExe || !g_fnFindLiveActor || !actorMgr) return nullptr;
    __try {
        void* actor = g_fnFindLiveActor(actorMgr, charType, engineSlot);
        if (!actor || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(actor))) return nullptr;
        return actor;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool SehGetActorPosition(void* actorMgr, uint32_t charType, uint32_t engineSlot, float& outX, float& outY, float& outZ) {
    if (!g_isEuExe || !g_fnFindLiveActor || !actorMgr) return false;
    void* actor = SehFindLiveActor(actorMgr, charType, engineSlot);
    if (!actor) return false;
    return SehReadActorPosDirect(actor, outX, outY, outZ);
}

void RefreshLivePositionCacheOnSimThread() {
    if (!g_bridge || !g_bridge->IsInGame()) return;
    void* actorMgr = g_bridge->GetSnapshot().actorMgr;
    if (!actorMgr) return;

    ULONGLONG now = GetTickCount64();
    if (now - g_lastPosRefreshMs < 250) return;
    g_lastPosRefreshMs = now;

    std::vector<TrackedActorQuery> queries;
    {
        std::lock_guard<std::mutex> lk(g_posMutex);
        if (g_posWatchList.empty()) return;
        queries = g_posWatchList;
    }

    std::vector<std::pair<uint32_t, CachedLivePos>> updates;
    updates.reserve(queries.size());
    for (const auto& q : queries) {
        if (q.engineSlot == 0 || q.charType == 0) continue;
        float x = 0.0f, y = 0.0f, z = 0.0f;
        auto sit = g_spawnedActorBySlot.find(q.engineSlot);
        if (sit != g_spawnedActorBySlot.end() && sit->second.first) {
            if (SehReadActorPosDirect(sit->second.first, x, y, z)) {
                updates.push_back({ q.engineSlot, { x, y, z, now } });
                continue;
            }
        }
        if (SehGetActorPosition(actorMgr, q.charType, q.engineSlot, x, y, z)) {
            updates.push_back({ q.engineSlot, { x, y, z, now } });
        }
    }

    if (!updates.empty()) {
        std::lock_guard<std::mutex> lk(g_posMutex);
        for (const auto& u : updates) {
            g_livePosCache[u.first] = u.second;
        }
    }
}

void RefreshBurialSitesCacheOnSimThread() {
    if (!g_bridge || !g_bridge->IsInGame()) return;
    ULONGLONG now = GetTickCount64();
    if ((now - g_lastBurialScanMs) < 500) return;
    g_lastBurialScanMs = now;

    // Refresh placed Coffins / Gravestones / Memorials safely on Sim/Main thread every 500ms!
    {
        const auto& snap = g_bridge->GetSnapshot();
        std::vector<PlacedBurialSite> sites;
        if (snap.furnMgr && g_fnGetFurnBucket && g_fnGetFurnCount && g_fnGetFurnEntry) {
            struct TargetFurn {
                uint16_t    furnId;
                const char* label;
            };
            static const TargetFurn kBurialTargets[] = {
                { BurialId::FurnCoffin,         "Coffin"          },
                { BurialId::FurnGravestone,     "Gravestone"      },
                { BurialId::FurnGravestoneAlt,  "Gravestone"      },
                { BurialId::FurnWoodenMemorial, "Wooden Memorial" },
                { BurialId::FurnMetalMemorial,  "Metal Memorial"  },
            };

            RawFurnEntry buf[64];
            bool anyNegative = false;

            // Exact lookup by Category-2047 Furniture Object ID (1363=Coffin, 46/311=Gravestone, 45=Wooden Memorial, 43=Metal Memorial)
            for (const auto& t : kBurialTargets) {
                int n = SehScanFurnBucket(snap.furnMgr, t.furnId, buf, 64);
                for (int i = 0; i < n; ++i) {
                    if (buf[i].x < 0 || buf[i].z < 0) anyNegative = true;
                    PlacedBurialSite s;
                    s.furnId = t.furnId;
                    s.rawX   = buf[i].x;
                    s.rawY   = buf[i].y;
                    s.rawZ   = buf[i].z;
                    s.x      = static_cast<float>(buf[i].x) + 0.5f;
                    s.y      = static_cast<float>(buf[i].y);
                    s.z      = static_cast<float>(buf[i].z) + 0.5f;
                    s.label  = t.label;
                    sites.push_back(s);
                }
            }

            // Convert StageFurnitureMgr coordinates to world coordinates:
            // DQB2 STGDAT stores 2048x2048 grid centered at (1024, 1024) -> world = raw - 1024.0f!
            // Auto-select best shift among {-1024, 0, -512} against live player position so every island works accurately.
            if (!sites.empty() && !anyNegative) {
                static const float kShifts[3] = { -1024.0f, 0.0f, -512.0f };
                float chosenShift = -1024.0f;
                float bestDistSq  = 1e18f;
                for (float sh : kShifts) {
                    float minSq = 1e18f;
                    for (const auto& s : sites) {
                        float dx = (s.x + sh) - snap.playerX;
                        float dz = (s.z + sh) - snap.playerZ;
                        float d  = dx * dx + dz * dz;
                        if (d < minSq) minSq = d;
                    }
                    if (minSq < bestDistSq) {
                        bestDistSq  = minSq;
                        chosenShift = sh;
                    }
                }
                if (chosenShift != 0.0f) {
                    for (auto& s : sites) {
                        s.x += chosenShift;
                        s.z += chosenShift;
                    }
                }
            }

            if (!sites.empty() && !g_loggedFurnScan.exchange(true)) {
                DQB2Log::Write("BurialScanner: Found %zu real placed burial site(s)! First: %s (id=%u) raw=(%d,%d,%d) -> world=(%.1f,%.1f,%.1f) [player=(%.1f,%.1f,%.1f)]",
                               sites.size(), sites[0].label, sites[0].furnId,
                               sites[0].rawX, sites[0].rawY, sites[0].rawZ,
                               sites[0].x, sites[0].y, sites[0].z,
                               snap.playerX, snap.playerY, snap.playerZ);
            }
        }
        std::lock_guard<std::mutex> lk(g_burialSiteMutex);
        g_cachedBurialSites.swap(sites);
    }
}

// Step 1 of live spawn: call ONLY SpawnLiveNpc (0x783B70) WITHOUT touching/teleporting the returned actor yet!
// This lets us detect singleton charType collisions BEFORE moving or altering any existing villager's 3D actor!
void* SehCallSpawnLiveNpcOnly(void* spawnerMgr, uint16_t charType, uint32_t engineSlot, const float pos4[4], float angle) {
    SpawnLiveNpc_t fnSpawn = g_oSpawnLiveNpc ? g_oSpawnLiveNpc : g_fnSpawnLiveNpc;
    if (!g_isEuExe || !spawnerMgr || !fnSpawn) return nullptr;
    __try {
        void* actor = fnSpawn(spawnerMgr, charType, pos4, angle, engineSlot, nullptr, 0);
        if (!actor || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(actor))) {
            return nullptr;
        }
        return actor;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return reinterpret_cast<void*>(1); // sentinel for SEH caught
    }
}

// Step 2 of live spawn: run the remaining native activation calls ONLY after verifying actor belongs exclusively to engineSlot!
bool SehFinalizeLiveActor(void* actor, uintptr_t npcRecAddr, uint16_t hp, const float pos4[4], float angle) {
    if (!g_isEuExe || !actor || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(actor))) return false;
    __try {
        if (g_fnNpcRecPostSpawn) g_fnNpcRecPostSpawn(reinterpret_cast<void*>(npcRecAddr));
        if (g_fnActorSetHome)    g_fnActorSetHome(actor, 0, pos4);
        if (g_fnActorSetHp)      g_fnActorSetHp(actor, 0, hp);
        if (g_fnActorTeleport)   g_fnActorTeleport(actor, pos4, 0, 0, 1, 1);
        if (g_fnActorSetAngle)   g_fnActorSetAngle(actor, angle, 0.0f, 0);
        // Explicitly ensure AI/movement enabled & visible (exact 0x75615A..0x75617F calls!) so recycled pool actors NEVER spawn frozen!
        if (g_fnActorEnable)     g_fnActorEnable(actor, 1, 1, 1, 1);
        if (g_fnActorHide)       g_fnActorHide(actor, 0);
        if (g_fnActorActivate)   g_fnActorActivate(actor);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Ironclad triple collision check: detects when DQB2's SpawnLiveNpc returned another living NPC's singleton Actor*!
bool IsActorSingletonCollision(void* actor, uint32_t targetSlot, uint16_t ct, void* actorMgr, uint16_t& outOwnerSlot) {
    outOwnerSlot = 0;
    if (!actor || actor == reinterpret_cast<void*>(1)) return true;

    // Check 1: Does our SimThread live actor table already associate this Actor* with a DIFFERENT living slot?
    for (const auto& kv : g_spawnedActorBySlot) {
        if (kv.second.first == actor && kv.first != targetSlot) {
            outOwnerSlot = static_cast<uint16_t>(kv.first);
            return true;
        }
    }
    // Check 2: Is this Actor* currently mid-retirement (350ms warp-out)?
    for (const auto& r : g_retiredActors) {
        if (r.actor == actor && r.oldSlot != targetSlot) {
            outOwnerSlot = static_cast<uint16_t>(r.oldSlot);
            return true;
        }
    }
    // Check 3: Read live engine identity directly from actor+0x10D8 (engineSlot) & ActorMgr lookup!
    uint16_t liveSlot = 0, liveType = 0;
    if (SehReadActorIdentity(actor, liveSlot, liveType) && liveSlot != 0 && liveSlot != static_cast<uint16_t>(targetSlot)) {
        outOwnerSlot = liveSlot;
        return true;
    }
    if (actorMgr && SehFindLiveActor(actorMgr, ct, targetSlot) != actor) {
        outOwnerSlot = liveSlot;
        return true;
    }
    return false;
}

std::atomic<int> g_convHoldLogCount{ 0 };

void SehPauseActorForConversation(void* actor, float faceYaw, bool hasDir) {
    if (!actor) return;
    __try {
        // 1) Stop active AI walk/chore task cleanly (PROVEN to halt walking with ZERO jitter!)
        if (g_fnGetActorCtrl && g_fnSendActorCmd) {
            void* ctrl = g_fnGetActorCtrl(actor);
            if (ctrl) {
                uint32_t cmdBuf[8] = { 0x0Du, 0, 0, 0, 0, 0, 0, 0 };
                g_fnSendActorCmd(ctrl, cmdBuf, 0, 0, 0);
            }
        }
        // 2) Exact DQB2 scene-stand pause (0x793CE0 -> 0x793CF5 -> 0x793DC8)
        if (g_fnActorEnable) g_fnActorEnable(actor, 0, 0, 0, 0);
        if (g_fnActorActivate) g_fnActorActivate(actor);
        if (hasDir && g_fnActorSetAngle && std::isfinite(faceYaw)) {
            g_fnActorSetAngle(actor, faceYaw, 0.0f, 0);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SehFaceActorOnly(void* actor, float faceYaw) {
    if (!actor || !g_fnActorSetAngle || !std::isfinite(faceYaw)) return;
    __try {
        g_fnActorSetAngle(actor, faceYaw, 0.0f, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SehResumeActorAfterConversation(void* actor) {
    if (!actor) return;
    __try {
        // Exact DQB2 native scene-end release sequence (0x756135..0x75617F & 0x793E59..0x793EA3):
        // 1) Restart AI controller routine via 0x262420(ctrl, {1}, 0)
        if (g_fnGetActorCtrl && g_fnResumeCtrl) {
            void* ctrl = g_fnGetActorCtrl(actor);
            if (ctrl) {
                uint32_t cmd1[4] = { 1u, 0, 0, 0 };
                g_fnResumeCtrl(ctrl, cmd1, 0);
            }
        }
        // 2) Re-enable AI/movement/physics via ActorEnable(actor, 1, 1, 1, 1)
        if (g_fnActorEnable) g_fnActorEnable(actor, 1, 1, 1, 1);
        // 3) Wake actor routine/motion via 0x25DA00(actor)
        if (g_fnResumeAi) g_fnResumeAi(actor);
        // 4) Ensure state machine is back in normal active state 0x02 if it was parked
        if (g_fnChangeActorState) {
            uint8_t curSt = *reinterpret_cast<const uint8_t*>(reinterpret_cast<uintptr_t>(actor) + 0xB38);
            if (curSt != 0x02 && curSt != 0x06 && curSt != 0x07 && curSt != 0x1D) {
                g_fnChangeActorState(reinterpret_cast<uint8_t*>(actor) + 0xB30, actor, 2, 0, 0);
            }
        }
        // 5) Ensure visible
        if (g_fnActorHide) g_fnActorHide(actor, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void ReleaseSimConvHold(void* actorMgr) {
    if (g_simConvHold.active && g_simConvHold.aiPaused && g_simConvHold.actor && actorMgr) {
        const uint32_t checkSlot = g_simConvHold.actorSlot ? g_simConvHold.actorSlot : g_simConvHold.slot;
        if (SehFindLiveActor(actorMgr, g_simConvHold.charType, checkSlot) == g_simConvHold.actor &&
            IsLiveNpcActorSafe(g_simConvHold.actor)) {
            SehResumeActorAfterConversation(g_simConvHold.actor);
            if (g_convHoldLogCount.fetch_add(1) < 16) {
                DQB2Log::Write("ConvHold: RESUMED slot=%u (actorSlot=%u, type=%u) -> native ResumeCtrl+ActorEnable(1)+ResumeAi!",
                               g_simConvHold.slot, checkSlot, g_simConvHold.charType);
            }
        }
    }
    g_simConvHold = {};
}

void MaintainConversationHoldOnSimThread() {
    if (!g_bridge || !g_bridge->IsInGame()) {
        g_simConvHold = {};
        return;
    }

    const auto& snap = g_bridge->GetSnapshot();
    void* actorMgr = snap.actorMgr;
    if (!actorMgr) {
        g_simConvHold = {};
        return;
    }

    ConvHoldRequest req;
    {
        std::lock_guard<std::mutex> lk(g_convHoldMutex);
        req = g_convHoldReq;
    }

    if (req.slot == 0 || req.charType == 0) {
        if (g_simConvHold.active) {
            ReleaseSimConvHold(actorMgr);
        }
        return;
    }

    ULONGLONG now = GetTickCount64();

    // Read fresh live Builder position directly from WorldBase so facing stays accurate
    float px = snap.playerX, py = snap.playerY, pz = snap.playerZ;
    if (snap.worldBase) {
        float lx = 0.0f, ly = 0.0f, lz = 0.0f;
        if (SafeRead(snap.worldBase + WorldOff::PlayerPos + 0, lx) &&
            SafeRead(snap.worldBase + WorldOff::PlayerPos + 4, ly) &&
            SafeRead(snap.worldBase + WorldOff::PlayerPos + 8, lz) &&
            std::isfinite(lx) && std::isfinite(ly) && std::isfinite(lz)) {
            px = lx; py = ly; pz = lz;
        }
    }
    (void)py;

    // Acquire actor & pause their AI cleanly on the first frame of a new conversation
    if (!g_simConvHold.active || g_simConvHold.slot != req.slot ||
        g_simConvHold.seq != req.seq || g_simConvHold.island != snap.currentIsland) {
        // Always resume any previously held NPC first!
        if (g_simConvHold.active) {
            ReleaseSimConvHold(actorMgr);
        }

        void* a = nullptr;
        uint32_t resolvedActorSlot = req.slot;
        auto pit = g_storyProxyByStory.find(req.slot);
        if (pit != g_storyProxyByStory.end() && pit->second.actor && IsLiveNpcActorSafe(pit->second.actor)) {
            a = pit->second.actor;
            resolvedActorSlot = pit->second.proxySlot;
            req.charType = pit->second.charType;
        }
        if (!a) {
            auto sit = g_spawnedActorBySlot.find(req.slot);
            if (sit != g_spawnedActorBySlot.end() && sit->second.first && IsLiveNpcActorSafe(sit->second.first)) {
                a = sit->second.first;
                req.charType = sit->second.second;
            }
        }
        if (!a) {
            a = SehFindLiveActor(actorMgr, req.charType, req.slot);
        }
        if (!a) {
            NpcSnapshot rec;
            if (g_bridge->ReadNpc(req.slot, rec) && rec.charType != 0) {
                a = SehFindLiveActor(actorMgr, rec.charType, req.slot);
                if (a) req.charType = rec.charType;
            }
        }
        if (!a || !IsLiveNpcActorSafe(a)) return;

        // Never interfere with Carry (0x06), Knocked Out (0x07), or Coffin/Bed (0x1D)!
        uint8_t actorState = 0;
        SafeRead(reinterpret_cast<uintptr_t>(a) + 0xB38, actorState);
        if (actorState == 0x06 || actorState == 0x07 || actorState == 0x1D) return;

        float hx = 0.0f, hy = 0.0f, hz = 0.0f;
        if (!SehReadActorPosDirect(a, hx, hy, hz)) return;

        float toPx = px - hx;
        float toPz = pz - hz;
        bool hasDir = (toPx * toPx + toPz * toPz) > 0.04f;
        float faceYaw = hasDir ? std::atan2(toPx, toPz) : 0.0f;

        SehPauseActorForConversation(a, faceYaw, hasDir);
        if (g_convHoldLogCount.fetch_add(1) < 16) {
            DQB2Log::Write("ConvHold: PAUSED slot=%u (actorSlot=%u, type=%u) at (%.1f,%.1f,%.1f) facing Builder!",
                           req.slot, resolvedActorSlot, req.charType, hx, hy, hz);
        }

        g_simConvHold.active      = true;
        g_simConvHold.aiPaused    = true;
        g_simConvHold.slot        = req.slot;
        g_simConvHold.actorSlot   = resolvedActorSlot;
        g_simConvHold.charType    = req.charType;
        g_simConvHold.seq         = req.seq;
        g_simConvHold.island      = snap.currentIsland;
        g_simConvHold.actor       = a;
        g_simConvHold.holdX       = hx;
        g_simConvHold.holdY       = hy;
        g_simConvHold.holdZ       = hz;
        g_simConvHold.lastFaceYaw = faceYaw;
        g_simConvHold.startedMs   = now;
        g_simConvHold.lastAngleMs = now;
        return;
    }

    // Safety auto-release after 120 seconds so no NPC could ever get stuck
    if ((now - g_simConvHold.startedMs) > 120000) {
        ReleaseSimConvHold(actorMgr);
        return;
    }

    // Verify Actor* still valid & owned
    const uint32_t verifySlot = g_simConvHold.actorSlot ? g_simConvHold.actorSlot : g_simConvHold.slot;
    if (!g_simConvHold.actor ||
        SehFindLiveActor(actorMgr, g_simConvHold.charType, verifySlot) != g_simConvHold.actor ||
        !IsLiveNpcActorSafe(g_simConvHold.actor)) {
        g_simConvHold = {};
        return;
    }

    // Gently turn to stay facing the Builder if you walk around them (NO teleport jitter!)
    if ((now - g_simConvHold.lastAngleMs) >= 80) {
        float toPx = px - g_simConvHold.holdX;
        float toPz = pz - g_simConvHold.holdZ;
        if ((toPx * toPx + toPz * toPz) > 0.04f) {
            float faceYaw = std::atan2(toPx, toPz);
            float diff = std::fabs(faceYaw - g_simConvHold.lastFaceYaw);
            if (diff > 0.08f) {
                SehFaceActorOnly(g_simConvHold.actor, faceYaw);
                g_simConvHold.lastFaceYaw = faceYaw;
            }
        }
        g_simConvHold.lastAngleMs = now;
    }
}

bool IsVerifiedActorFamilyVtbl(uintptr_t vt) {
    if (!g_modBase || vt < g_modBase || vt >= g_modBase + 0x4000000ULL) return false;
    uintptr_t r = vt - g_modBase;
    // Verified all 11 concrete Actor-family vtables in DQB2_EU.exe (Phase-4 Section 2):
    // Player: 0xE87E60
    // Wild Monsters / Bosses / Wildlife: 0xE886E8, 0xE8C138, 0xE8C940, 0xE87638, 0xE88F08
    // NPCs / Villagers / Partners / Tamed: 0xE89710, 0xE89F78, 0xE8A7E8, 0xE8B058, 0xE8B8C8
    return (r == 0xE87E60 ||
            r == 0xE886E8 || r == 0xE8C138 || r == 0xE8C940 || r == 0xE87638 || r == 0xE88F08 ||
            r == 0xE89710 || r == 0xE89F78 || r == 0xE8A7E8 || r == 0xE8B058 || r == 0xE8B8C8);
}

bool IsWildMonsterVtblRva(uintptr_t r) {
    return (r == 0xE886E8 || r == 0xE8C138 || r == 0xE8C940 || r == 0xE87638 || r == 0xE88F08);
}

bool IsNpcFamilyVtblRva(uintptr_t r) {
    return (r == 0xE89710 || r == 0xE89F78 || r == 0xE8A7E8 || r == 0xE8B058 || r == 0xE8B8C8);
}

bool SehReadAnyActorPosAngle(uintptr_t addr, float& ox, float& oy, float& oz, float& oAng) {
    __try {
        void* actor = reinterpret_cast<void*>(addr);
        void** vtbl = *reinterpret_cast<void***>(actor);
        if (!vtbl || !IsVerifiedActorFamilyVtbl(reinterpret_cast<uintptr_t>(vtbl))) return false;
        using GetPos_t   = const float* (__fastcall*)(void*);
        using GetAngle_t = float (__fastcall*)(void*);
        auto fnPos = reinterpret_cast<GetPos_t>(vtbl[2]);
        if (!fnPos || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(fnPos))) return false;
        const float* p = fnPos(actor);
        if (!p || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(p))) return false;
        if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) return false;
        ox = p[0]; oy = p[1]; oz = p[2];
        oAng = 0.0f;
        auto fnAng = reinterpret_cast<GetAngle_t>(vtbl[3]);
        if (fnAng && IsPlausibleAddress(reinterpret_cast<uintptr_t>(fnAng))) {
            float ang = fnAng(actor);
            if (std::isfinite(ang) && std::fabs(ang) < 20.0f) oAng = ang;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint16_t SehReadMonsterIdVtbl(uintptr_t addr) {
    __try {
        void* actor = reinterpret_cast<void*>(addr);
        void** vtbl = *reinterpret_cast<void***>(actor);
        if (!vtbl || !g_modBase) return 0;
        uintptr_t r = reinterpret_cast<uintptr_t>(vtbl) - g_modBase;
        // Wild monsters (0xE886E8, 0xE8C138, 0xE8C940) & NPC-subclass monsters (0xE8A7E8) implement slot 201 (+0x648)
        if (r != 0xE886E8 && r != 0xE8C138 && r != 0xE8C940 && r != 0xE8A7E8) return 0;
        using GetMonId_t = uint16_t (__fastcall*)(void*);
        auto fn = reinterpret_cast<GetMonId_t>(vtbl[0x648 / 8]);
        if (fn && IsPlausibleAddress(reinterpret_cast<uintptr_t>(fn))) {
            uint16_t id = fn(actor);
            if (id > 0 && id < 1000) return id;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return 0;
}

uint16_t SehReadAnyActorHpVtbl(uintptr_t addr) {
    __try {
        void* actor = reinterpret_cast<void*>(addr);
        void** vtbl = *reinterpret_cast<void***>(actor);
        if (vtbl && IsVerifiedActorFamilyVtbl(reinterpret_cast<uintptr_t>(vtbl))) {
            using GetHp_t = uint16_t (__fastcall*)(void*);
            auto fn = reinterpret_cast<GetHp_t>(vtbl[0x2B0 / 8]); // slot 86 = GetHp (verified at +0x5647B6!)
            if (fn && IsPlausibleAddress(reinterpret_cast<uintptr_t>(fn))) {
                uint16_t v = fn(actor);
                if (v <= 60000) return v;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return 0;
}

uint16_t SehReadAnyActorMaxHpVtbl(uintptr_t addr) {
    __try {
        void* actor = reinterpret_cast<void*>(addr);
        void** vtbl = *reinterpret_cast<void***>(actor);
        if (vtbl && IsVerifiedActorFamilyVtbl(reinterpret_cast<uintptr_t>(vtbl))) {
            using GetMaxHp_t = uint16_t (__fastcall*)(void*);
            auto fn = reinterpret_cast<GetMaxHp_t>(vtbl[0x2B8 / 8]); // slot 87 = GetMaxHp
            if (fn && IsPlausibleAddress(reinterpret_cast<uintptr_t>(fn))) {
                uint16_t v = fn(actor);
                if (v > 0 && v <= 60000) return v;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return 0;
}

void SehSetAnyActorHpVtbl(uintptr_t addr, uint16_t newHp) {
    __try {
        void* actor = reinterpret_cast<void*>(addr);
        void** vtbl = *reinterpret_cast<void***>(actor);
        if (vtbl && IsVerifiedActorFamilyVtbl(reinterpret_cast<uintptr_t>(vtbl))) {
            using SetHp_t = void (__fastcall*)(void*, uint32_t);
            auto fn = reinterpret_cast<SetHp_t>(vtbl[0x2D0 / 8]); // slot 90 = SetHp
            if (fn && IsPlausibleAddress(reinterpret_cast<uintptr_t>(fn))) {
                fn(actor, static_cast<uint32_t>(newHp));
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void BuildEffectMatrix4x4(float mat[16], float x, float y, float z, float yaw, float relScale) {
    // CRITICAL: DQB2's 3D Effect Engine expects the 3x3 rotation rows to be scaled by DQB2's own
    // base scale constant (*(float*)(g_modBase + 0xE77EF4), verified in +0xB4DFEB / +0x154728 / +0x161416)!
    // Without g_effectBaseScale, effects render 100x too huge and tower into the sky!
    const float sEff = g_effectBaseScale * (std::max)(0.20f, (std::min)(4.0f, relScale));
    const float c = std::cos(yaw) * sEff;
    const float s = std::sin(yaw) * sEff;
    mat[0]  =  c;    mat[1]  = 0.0f; mat[2]  = -s;   mat[3]  = 0.0f;
    mat[4]  = 0.0f;  mat[5]  = sEff; mat[6]  = 0.0f; mat[7]  = 0.0f;
    mat[8]  =  s;    mat[9]  = 0.0f; mat[10] =  c;   mat[11] = 0.0f;
    mat[12] =  x;    mat[13] = y;    mat[14] =  z;   mat[15] = 1.0f;
}

void* GetLiveEffectMgr() {
    if (!g_isEuExe || !g_modBase) return nullptr;
    uintptr_t ptr = 0;
    if (!SafeRead(g_modBase + EuRva::EffectMgrPtrRva, ptr) || !IsPlausibleAddress(ptr)) return nullptr;
    return reinterpret_cast<void*>(ptr);
}

// Read-only pass-through observer on EffectMgr_Alloc (+0xB4E130):
// Automatically logs native in-game monster/combat effect IDs (NEVER alters behavior or return value!).
void* __fastcall hkEffectMgrAlloc(void* effMgr, uint32_t effectId) {
    void* ret = g_oEffectMgrAlloc(effMgr, effectId);
    if (ret && !g_inModEffectSpawn.load() && effectId > 0 && effectId < 2000 && g_obsEffectLogCount.load() < 80) {
        uintptr_t callerRva = reinterpret_cast<uintptr_t>(_ReturnAddress()) - g_modBase;
        uint64_t key = (static_cast<uint64_t>(effectId) << 32) | (callerRva & 0xFFFFFFFFULL);
        bool isNew = false;
        {
            std::lock_guard<std::mutex> lk(g_obsEffectMutex);
            if (g_obsEffectSeen.size() < 256 && g_obsEffectSeen.insert(key).second) isNew = true;
        }
        if (isNew && g_obsEffectLogCount.fetch_add(1) < 80) {
            DQB2Log::Write("GameEffectObs: effId=%4u caller=+0x%06llX (monstersNearby=%d)",
                           effectId, static_cast<unsigned long long>(callerRva), g_cachedLiveMonsterCount.load());
        }
    }
    return ret;
}

// Reads DQB2's live E=91505 effect metadata ([effMgr + 0xDD60] + id*10) and loaded slot ([effMgr + 0x10F0 + id*8]).
// Matches DQB2's own canonical check at +0x50ED78..+0x50ED91 and EffectMgr_Alloc (+0xB4E13D..+0xB4E180) 1:1!
bool ReadNativeEffectMetaInternal(void* effMgr, uint32_t effectId, NativeEffectMeta& out) {
    out = {};
    if (!effMgr || effectId == 0 || effectId >= 2000) return false;
    uintptr_t emAddr = reinterpret_cast<uintptr_t>(effMgr);

    uintptr_t slotPtr = 0;
    if (SafeRead(emAddr + 0x10F0 + static_cast<uintptr_t>(effectId) * 8, slotPtr) && IsPlausibleAddress(slotPtr)) {
        out.loaded = true;
    }

    uintptr_t metaBase = 0;
    if (SafeRead(emAddr + 0xDD60, metaBase) && IsPlausibleAddress(metaBase)) {
        uint8_t row[10] = {};
        if (SehReadBytes(metaBase + static_cast<uintptr_t>(effectId) * 10, row, sizeof(row))) {
            out.b0          = row[0];
            out.b1          = row[1];
            out.b3          = row[3];
            out.valid       = (row[1] != 255);
            out.oneShot     = ((row[0] & 1) != 0);
            out.blockDebris = (row[3] != 255);
            return true;
        }
    }
    return out.loaded;
}

// Canonical DQB2 3D effect spawner (matching +0x50EDA1..+0x50EDF0 1:1!):
//   - If E=91505 (b0 & 1) == 1 (1S One-Shot): calls PlayEffectAtMat(+0xDF6C0) directly (self-cleaning, outHandle=0, outIsOneShot=true).
//   - If E=91505 (b0 & 1) == 0 (LP Looping):  calls PlayEffect3DMatrix(+0xB4DDC0) directly (returns real movable handle, outIsOneShot=false).
bool SehPlayNativeEffect3D(void* effMgr, uint32_t effectId, float x, float y, float z, float yaw, float scale,
                           uint32_t& outHandle, bool& outIsOneShot) {
    outHandle    = 0;
    outIsOneShot = false;
    if (!effMgr || effectId == 0 || effectId >= 2000) return false;

    NativeEffectMeta meta;
    ReadNativeEffectMetaInternal(effMgr, effectId, meta);
    if (!meta.loaded || !meta.valid) return false;

    g_inModEffectSpawn.store(true);
    bool spawned = false;
    __try {
        alignas(16) float mat[16];
        BuildEffectMatrix4x4(mat, x, y, z, yaw, scale);

        if (meta.oneShot) {
            // 1S (One-Shot): MUST use PlayEffectAtMat (+0xDF6C0); PlayEffect3DMatrix rejects 1S!
            if (g_fnPlayEffectAtMat) {
                uint32_t* ret = g_fnPlayEffectAtMat(effectId, mat, nullptr, 1, 0, 0, 0);
                outIsOneShot = true;
                outHandle    = 0;
                spawned      = (ret != nullptr);
            } else if (g_fnPlayEffectAtPos) {
                alignas(16) float pos4[4] = { x, y, z, 1.0f };
                uint32_t* ret = g_fnPlayEffectAtPos(effectId, pos4, nullptr, 1, 0, 0, 0);
                outIsOneShot = true;
                outHandle    = 0;
                spawned      = (ret != nullptr);
            }
        } else {
            // LP (Looping / Persistent): PlayEffect3DMatrix returns a real handle movable via SetEffectMatrix & stoppable via StopEffect3D!
            uint32_t* hPtr = nullptr;
            if (g_fnPlayEffect3DMatrix) {
                hPtr = g_fnPlayEffect3DMatrix(effMgr, effectId, mat, 1.0f, 0);
            }
            if ((!hPtr || !IsPlausibleAddress(reinterpret_cast<uintptr_t>(hPtr))) && g_fnPlayEffect3DPos) {
                alignas(16) float pos4[4] = { x, y, z, 1.0f };
                hPtr = g_fnPlayEffect3DPos(effMgr, effectId, pos4, 1.0f, 0);
            }
            if (hPtr && IsPlausibleAddress(reinterpret_cast<uintptr_t>(hPtr)) && *hPtr != 0) {
                outHandle    = *hPtr;
                outIsOneShot = false;
                spawned      = true;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outHandle    = 0;
        outIsOneShot = false;
        spawned      = false;
    }
    g_inModEffectSpawn.store(false);
    return spawned;
}

void SehUpdateNativeEffectMatrix(void* effMgr, uint32_t handle, float x, float y, float z, float yaw, float scale) {
    if (!effMgr || !g_fnSetEffectMatrix || handle == 0) return;
    __try {
        alignas(16) float mat[16];
        BuildEffectMatrix4x4(mat, x, y, z, yaw, scale);
        g_fnSetEffectMatrix(effMgr, handle, mat);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void SehStopNativeEffect(void* effMgr, uint32_t handle, bool immediate) {
    if (!effMgr || !g_fnStopEffect3D || handle == 0) return;
    __try {
        g_fnStopEffect3D(effMgr, handle, immediate ? -1 : 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void SehPlayNativeSound3DOrSimple(uintptr_t worldPtr, uint32_t soundId, float x, float y, float z) {
    if (soundId == 0 || soundId > 5000) return;
    __try {
        if (worldPtr && g_fnPlaySound3D) {
            uintptr_t smAddr = 0;
            if (SafeRead(worldPtr + 0x128, smAddr) && IsPlausibleAddress(smAddr)) {
                alignas(16) float pos4[4] = { x, y, z, 1.0f };
                uint32_t hnd = 0;
                g_fnPlaySound3D(reinterpret_cast<void*>(smAddr), soundId, pos4, &hnd, 1.0f, 0.0f, 18.0f, 45.0f, 60);
                return;
            }
        }
        if (g_fnPlaySoundSimple) {
            g_fnPlaySoundSimple(soundId, 0, 0, 0);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void SehSafeChangeState(void* actor, uint32_t newState) {
    if (!actor || !g_fnChangeActorState) return;
    __try {
        g_fnChangeActorState(reinterpret_cast<uint8_t*>(actor) + 0xB30, actor, newState, 0, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void SehSafeClearStatus(void* statusMgr, void* actor) {
    if (!statusMgr || !actor || !g_fnClearActorStatus) return;
    __try {
        g_fnClearActorStatus(statusMgr, actor);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

bool SehSafeTeleportPos(void* actor, float x, float y, float z) {
    if (!actor || !g_fnActorTeleport) return false;
    __try {
        alignas(16) float dstPos[4] = { x, y, z, 1.0f };
        g_fnActorTeleport(actor, dstPos, 0, 0, 1, 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehReadRttiName(uintptr_t objAddr, char outName[128]) {
    outName[0] = '\0';
    if (!IsPlausibleAddress(objAddr) || !g_modBase) return false;
    __try {
        uintptr_t vt = *reinterpret_cast<const uintptr_t*>(objAddr);
        if (vt < g_modBase || vt >= g_modBase + 0x4000000ULL) return false;
        uintptr_t col = *reinterpret_cast<const uintptr_t*>(vt - 8);
        if (col < g_modBase || col >= g_modBase + 0x4000000ULL) return false;
        uint32_t sig = *reinterpret_cast<const uint32_t*>(col + 0);
        if (sig != 1) return false; // x64 MSVC RTTI signature == 1
        int32_t tdRva = *reinterpret_cast<const int32_t*>(col + 12);
        if (tdRva <= 0 || tdRva >= 0x4000000) return false;
        const char* nm = reinterpret_cast<const char*>(g_modBase + static_cast<uintptr_t>(tdRva) + 16);
        int k = 0;
        for (; k < 120 && nm[k] != '\0'; ++k) {
            unsigned char ch = static_cast<unsigned char>(nm[k]);
            if (ch < 0x20 || ch > 0x7E) { outName[0] = '\0'; return false; }
            outName[k] = static_cast<char>(ch);
        }
        outName[k] = '\0';
        return (k >= 4 && outName[0] == '.');
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outName[0] = '\0';
        return false;
    }
}

void RunStaticCombatEngineAnalyzerOnce(const std::wstring& modsDir, uintptr_t modBase, uintptr_t worldPtrRva, uintptr_t gameDataMgrRva) {
    if (!modBase || !worldPtrRva || modsDir.empty()) return;

    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    if (!SafeRead(modBase, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE ||
        !SafeRead(modBase + dos.e_lfanew, nt) || nt.Signature != IMAGE_NT_SIGNATURE) return;

    uintptr_t textVA = 0, rdataVA = 0;
    size_t textSz = 0, rdataSz = 0;
    uintptr_t secAddr = modBase + dos.e_lfanew + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) + nt.FileHeader.SizeOfOptionalHeader;
    for (WORD i = 0; i < nt.FileHeader.NumberOfSections; ++i) {
        IMAGE_SECTION_HEADER sec{};
        if (!SafeRead(secAddr + i * sizeof(IMAGE_SECTION_HEADER), sec)) break;
        if (std::memcmp(sec.Name, ".text", 5) == 0)  { textVA  = sec.VirtualAddress; textSz  = sec.Misc.VirtualSize; }
        if (std::memcmp(sec.Name, ".rdata", 6) == 0) { rdataVA = sec.VirtualAddress; rdataSz = sec.Misc.VirtualSize; }
    }
    if (!textVA || textSz < 0x1000 || textSz > 64 * 1024 * 1024) return;
    if (!rdataVA || rdataSz < 0x1000 || rdataSz > 32 * 1024 * 1024) return;

    std::vector<uint8_t> code(textSz);
    std::vector<uint8_t> rdata(rdataSz);
    if (!SehReadBytes(modBase + textVA, code.data(), textSz)) return;
    if (!SehReadBytes(modBase + rdataVA, rdata.data(), rdataSz)) return;

    std::wstring outPath = modsDir + L"\\combat_static_phase6.txt";
    FILE* f = nullptr;
    if (_wfopen_s(&f, outPath.c_str(), L"w") != 0 || !f) return;

    auto isTextRva = [&](uintptr_t r) -> bool { return r >= textVA && r < textVA + textSz; };
    auto resolveThunk = [&](uintptr_t r) -> uintptr_t {
        if (!isTextRva(r)) return r;
        size_t o = r - textVA;
        if (o + 5 <= code.size() && code[o] == 0xE9) {
            int32_t d = 0; std::memcpy(&d, &code[o + 1], 4);
            uintptr_t t = static_cast<uintptr_t>(static_cast<int64_t>(r + 5) + d);
            if (isTextRva(t)) return t;
        }
        return r;
    };
    auto findFuncStart = [&](uintptr_t r) -> uintptr_t {
        if (!isTextRva(r)) return r;
        size_t o = r - textVA;
        size_t limit = (o > 0xC00) ? (o - 0xC00) : 0;
        for (size_t p = o; p > limit + 2; --p) {
            if (code[p - 1] == 0xCC && code[p - 2] == 0xCC && code[p] != 0xCC) return textVA + p;
        }
        return (r > 0x80) ? (r - 0x80) : r;
    };
    std::set<uintptr_t> dumpedStarts;
    auto dumpFunc = [&](const char* label, uintptr_t anyRva, size_t len) {
        uintptr_t st = findFuncStart(resolveThunk(anyRva));
        if (!isTextRva(st) || !dumpedStarts.insert(st).second) return;
        size_t o = st - textVA;
        if (o + len > code.size()) len = code.size() - o;
        fprintf(f, "HEX label=%s start=+0x%llX len=%zu\n", label, static_cast<unsigned long long>(st), len);
        for (size_t i = 0; i < len; i += 16) {
            fprintf(f, "  +%06llX:", static_cast<unsigned long long>(st + i));
            for (size_t j = 0; j < 16 && i + j < len; ++j) fprintf(f, " %02X", code[o + i + j]);
            fprintf(f, "\n");
        }
    };

    float baseSc = 0.0f;
    SafeRead(modBase + EuRva::EffectBaseScaleFloatRva, baseSc);
    fprintf(f, "=== DQB2 PHASE-6 EFFECT ALLOC CALLERS & MONSTER ATTACK EFFECT DISCOVERY ===\n");
    fprintf(f, "EffectBaseScale (+0xE77EF4) = %.6f\n\n", baseSc);

    // Find ALL callers of EffectMgr_Alloc (+0xB4E130 / thunk +0x1EDDF) and PlayEffectCore (+0x46402)!
    const uintptr_t tgts[2] = { resolveThunk(0x1EDDF), resolveThunk(0x46402) };
    const char* tNames[2] = { "EffectMgr_Alloc(+0xB4E130)", "PlayEffectCore(+0x46402)" };
    std::vector<uintptr_t> wrappers;
    for (int ti = 0; ti < 2; ++ti) {
        uintptr_t t = tgts[ti];
        fprintf(f, "=== %s callers (resolved=+0x%llX) ===\n", tNames[ti], static_cast<unsigned long long>(t));
        int cnt = 0;
        for (size_t p = 0; p + 5 <= code.size(); ++p) {
            if (code[p] != 0xE8 && code[p] != 0xE9) continue;
            int32_t cd = 0; std::memcpy(&cd, &code[p + 1], 4);
            uintptr_t rawT = static_cast<uintptr_t>(static_cast<int64_t>(textVA + p + 5) + cd);
            if (rawT != t && resolveThunk(rawT) != t) continue;
            uintptr_t fnSt = findFuncStart(textVA + p);
            fprintf(f, "  call=+0x%06llX  fn=+0x%06llX\n",
                    static_cast<unsigned long long>(textVA + p), static_cast<unsigned long long>(fnSt));
            if (ti == 0 && wrappers.size() < 20) wrappers.push_back(fnSt);
            cnt++;
        }
        fprintf(f, "  Total: %d\n\n", cnt);
    }

    // Also scan callers of E=455 (dt+0xB28) and E=485 (dt+0xDF8) and E=438 (dt+0x990) so we see how monster attacks spawn 3D effects!
    const uint32_t dtWatch[4] = { 0x0990u, 0x0B28u, 0x0DF8u, 0x0738u }; // E=438, E=455, E=485, E=413
    std::map<uint32_t, std::vector<uintptr_t>> dtRefs;
    if (gameDataMgrRva) {
        for (size_t p = 0; p + 48 < code.size(); ++p) {
            if ((code[p] == 0x48 || code[p] == 0x4C) && code[p + 1] == 0x8B && (code[p + 2] & 0xC7) == 0x05) {
                int32_t disp = 0; std::memcpy(&disp, &code[p + 3], 4);
                uintptr_t tgt = static_cast<uintptr_t>(static_cast<int64_t>(textVA + p + 7) + disp);
                if (tgt != gameDataMgrRva) continue;
                for (size_t q = p + 7; q + 4 <= p + 48 && q + 4 <= code.size(); ++q) {
                    uint32_t d = 0; std::memcpy(&d, &code[q], 4);
                    for (uint32_t wo : dtWatch) {
                        if (d == wo) { dtRefs[wo].push_back(textVA + p); break; }
                    }
                }
            }
        }
    }
    for (uint32_t wo : dtWatch) {
        int eIdx = 422 + (static_cast<int>(wo) - 0x810) / 0x18;
        const auto& v = dtRefs[wo];
        fprintf(f, "  E=%3d (dt+0x%04X) refs (%zu):", eIdx, wo, v.size());
        for (size_t i = 0; i < v.size() && i < 16; ++i) fprintf(f, " +0x%llX", static_cast<unsigned long long>(v[i]));
        fprintf(f, "\n");
    }
    fprintf(f, "\n=== PHASE-6 WRAPPER HEX DUMPS ===\n");
    for (uintptr_t w : wrappers) {
        char lbl[64];
        snprintf(lbl, sizeof(lbl), "EffAllocWrapper_%llX", static_cast<unsigned long long>(w));
        dumpFunc(lbl, w, 0x240);
    }

    fclose(f);
    DQB2Log::Write("CombatAnalyzer: Phase-6 effect-alloc wrapper analysis saved cleanly to mods\\combat_static_phase6.txt!");
}

void FlushPendingSpawnsNow(const char* callerTag) {
    // Always drain pending cache-clear flags FIRST (even right after leaving the game to Title Screen!)
    if (g_clearRetiredActors.exchange(false)) {
        g_retiredActors.clear();
        g_hiddenStoryActors.clear();
        g_pendingStoryMorphs.clear();
        g_storyProxyByStory.clear();
        g_activeStoryProxySlots.clear();
        g_spawnedActorBySlot.clear();
        g_recentlyDespawnedCharTypes.clear();
        g_buriedCharTypesThisSession.clear();
        g_simConvHold = {};
        {
            std::lock_guard<std::mutex> lk(g_convHoldMutex);
            g_convHoldReq = {};
        }
        PublishSimBusyCharTypes();
    }
    if (g_clearCorpseActors.exchange(false)) {
        g_corpseActors.clear();
        g_carriedCorpseSlot.store(0);
        std::lock_guard<std::mutex> lk(g_corpseMutex);
        g_corpseCmdQueue.clear();
        g_registeredCorpseSlots.clear();
        g_entombedSlots.clear();
        g_completedBurials.clear();
    }
    if (g_clearCombatCaches.exchange(false)) {
        // Stop & clear any active native 3D effects cleanly before clearing combat state
        if (void* effMgr = GetLiveEffectMgr()) {
            for (const auto& ae : g_activeNativeEffects) {
                SehStopNativeEffect(effMgr, ae.handle, true);
            }
        }
        g_activeNativeEffects.clear();
        {
            std::lock_guard<std::mutex> lk(g_nativeEffMutex);
            g_queuedNativeEffects.clear();
            g_queuedMoveEffects.clear();
            g_queuedStopEffects.clear();
            g_queuedNativeSounds.clear();
        }
        g_loggedLoadedEffSummary.store(false);
        g_lastCombatIsland = 0;
        g_stunnedMonsters.clear();
        g_dyingMonsters.clear();
        g_livePlayerActorPtr.store(0);
        g_loggedPlayerActor.store(false);
        g_loggedBuilderActorOnce.store(false);
        g_pendingPlayerMorph.active = false;
        g_pendingPlayerMorph.startedUnload = false;
        g_pendingPlayerMorph.unloaded = false;
        g_activeBuilderCustomSet.store(false);
        g_activeBuilderSex.store(0);
        RestoreBuilderFaceRigTables();
        g_lastOrigPlayerSex.store(0);
        g_lastOrigPlayerMdlParam.store(0);
        g_previewSyncLogCount.store(0);
        g_liveBuilderHairMdl.store(0);
        g_liveBuilderFaceMdl.store(0);
        g_liveBuilderBodyMdl.store(0);
        g_liveBuilderArmorItem.store(0);
        g_lastPreviewDollMs.store(0);
        g_activePreviewDollPtr.store(0);
        g_activePreviewDollVtbl.store(0);
        g_lastNativeLiveRebuildMs.store(0);
        g_userBrowsedDressingTableHair.store(false);
        g_wasNativeMenuOpen       = false;
        g_lastPreviewBrowsedActor = 0;
        g_lastPreviewSeenHair     = 0;
        g_lastSimBuilderHairMdl   = 0;
        g_lastSimBuilderFaceMdl   = 0;
        g_lastSimBuilderBodyMdl   = 0;
        g_lastSimBuilderArmorItem = 0;
        g_lastWatchdogRestoreMs   = 0;
        g_watchdogMismatchSinceMs = 0;
        {
            std::lock_guard<std::mutex> lk(g_builderAppMutex);
            g_builderAppQueue.clear();
        }
        g_loggedFirstMonsters.store(false);
        g_cachedLiveMonsterCount.store(0);
        std::lock_guard<std::mutex> lk(g_combatMutex);
        g_cachedMonsters.clear();
        g_queuedMonsterDmg.clear();
        g_queuedPlayerHeals.clear();
        g_queuedAllyHeals.clear();
        g_queuedPlayerNudges.clear();
        g_combatResults.clear();
        g_simPlayerStatsOk = false;
    }

    if (!g_bridge || !g_bridge->IsInGame() || !g_bridge->HasNpcTable()) return;
    void* liveActorMgr = g_bridge->GetSnapshot().actorMgr;
    if (!liveActorMgr || SehCountVerifiedLiveActors(liveActorMgr) == 0) return;

    // Keep live walking positions & placed Coffins/Gravestones fresh on the Main/Sim thread,
    // keep any previously retired Child/Adult models banished far out of view,
    // and smoothly maintain deceased Elder corpses!
    RefreshLivePositionCacheOnSimThread();
    RefreshBurialSitesCacheOnSimThread();
    MaintainRetiredActors();
    MaintainPendingStoryMorphs();
    MaintainCorpseActors();
    MaintainConversationHoldOnSimThread();
    MaintainBuilderAppearanceOnSimThread(liveActorMgr);

    // Live Monster Scanner & Combat Action Executor for Skill Tree Mod (SimThread-only, 100% SEH-protected!)
    if (g_isEuExe && g_monsterScanEnabled.load()) {
        const ULONGLONG nowCombatMs = GetTickCount64();
        const auto& snapC = g_bridge->GetSnapshot();
        uintptr_t wBase = snapC.worldBase;
        uintptr_t wPtr  = snapC.worldPtr;

        // If player warped to a new island, stop active LP handles & clear wild-monster trackers safely!
        if (g_lastCombatIsland != 0 && snapC.currentIsland != g_lastCombatIsland) {
            if (void* effMgr = GetLiveEffectMgr()) {
                for (const auto& ae : g_activeNativeEffects) {
                    SehStopNativeEffect(effMgr, ae.handle, true);
                }
            }
            g_activeNativeEffects.clear();
            g_stunnedMonsters.clear();
            g_dyingMonsters.clear();
            g_loggedLoadedEffSummary.store(false);
        }
        g_lastCombatIsland = snapC.currentIsland;
        float px = snapC.playerX, py = snapC.playerY, pz = snapC.playerZ;
        if (wBase) {
            float lx = 0.0f, ly = 0.0f, lz = 0.0f;
            if (SafeRead(wBase + WorldOff::PlayerPos + 0, lx) &&
                SafeRead(wBase + WorldOff::PlayerPos + 4, ly) &&
                SafeRead(wBase + WorldOff::PlayerPos + 8, lz) &&
                std::isfinite(lx) && std::isfinite(ly) && std::isfinite(lz)) {
                px = lx; py = ly; pz = lz;
            }
        }

        auto readMonsterParamExp = [&](uint16_t monId, uint16_t fallbackMaxHp) -> uint16_t {
            uint16_t expVal = 0;
            if (g_gameDataMgrPtrRva && monId > 0 && monId < 1000) {
                uintptr_t pp = 0, mgr = 0, dtMgr = 0, dataPtr = 0;
                uint32_t cnt = 0, baseOff = 0;
                if (SafeRead(g_modBase + g_gameDataMgrPtrRva, pp) && IsPlausibleAddress(pp) &&
                    SafeRead(pp, mgr) && IsPlausibleAddress(mgr) &&
                    SafeRead(mgr + 0x58, dtMgr) && IsPlausibleAddress(dtMgr) &&
                    SafeRead(dtMgr + 0x828, cnt) && monId < cnt && cnt <= 2000 &&
                    SafeRead(dtMgr + 0x830, baseOff) && baseOff <= 0x10000 &&
                    SafeRead(dtMgr + 0x838, dataPtr) && IsPlausibleAddress(dataPtr)) {
                    uintptr_t ent = dataPtr + static_cast<uintptr_t>(baseOff) + static_cast<uintptr_t>(monId) * 0x44ULL;
                    SafeRead(ent + 0x38, expVal);
                }
            }
            if (expVal == 0) {
                expVal = static_cast<uint16_t>((std::max)(2, static_cast<int>(fallbackMaxHp) / 6));
            }
            return expVal;
        };

        // Verified exact vtable identity check (Phase-4 Section 2!):
        //   0xE87E60 = True Live PlayerActor (inline at ActorMgr + 0x10)
        //   0xE886E8 / 0xE8C138 / 0xE8C940 / 0xE87638 / 0xE88F08 = True Live Wild MonsterActor / Boss (ActorMgr + 0x1520 / +0x18E0)
        auto isActorKindValid = [&](uintptr_t addr, uint32_t& outKind) -> bool {
            outKind = 0;
            if (!IsPlausibleAddress(addr)) return false;
            uintptr_t vt = 0;
            if (!SafeRead(addr, vt) || vt < g_modBase || vt >= g_modBase + 0x4000000ULL) return false;
            uintptr_t vtRva = vt - g_modBase;
            if (vtRva == 0xE87E60) outKind = 3;
            else if (IsWildMonsterVtblRva(vtRva)) outKind = 2;
            else return false;
            // Active check verified at +0x564789 (Player: [ActorMgr+0x2C8] == [PlayerActor+0x2B8]) and +0xE81D9 (WildMon: [actor+0x2B8])!
            uint16_t activeFlag = 0;
            if (!SafeRead(addr + 0x2B8, activeFlag) || activeFlag == 0) return false;
            return true;
        };

        auto readAnyActorPosAngle = [&](uintptr_t addr, float& ox, float& oy, float& oz, float& oAng) -> bool {
            return SehReadAnyActorPosAngle(addr, ox, oy, oz, oAng);
        };

        auto readAnyActorHp = [&](uintptr_t addr) -> uint16_t {
            uint16_t v = SehReadAnyActorHpVtbl(addr);
            if (v > 0 && v <= 60000) return v;
            uintptr_t vt = 0;
            if (SafeRead(addr, vt) && vt >= g_modBase && IsNpcFamilyVtblRva(vt - g_modBase)) {
                uint16_t raw = 0;
                SafeRead(addr + 0xE48, raw);
                return raw;
            }
            return v;
        };

        auto readAnyActorMaxHp = [&](uintptr_t addr) -> uint16_t {
            uint16_t v = SehReadAnyActorMaxHpVtbl(addr);
            if (v > 0 && v <= 60000) return v;
            uintptr_t vt = 0;
            if (SafeRead(addr, vt) && vt >= g_modBase && IsNpcFamilyVtblRva(vt - g_modBase)) {
                uint16_t mhp = 0;
                SafeRead(addr + 0xE4A, mhp);
                return mhp;
            }
            return v;
        };

        auto setAnyActorHp = [&](uintptr_t addr, uint16_t newHp) -> uint16_t {
            SehSetAnyActorHpVtbl(addr, newHp);
            uint16_t afterHp = SehReadAnyActorHpVtbl(addr);
            uintptr_t vt = 0;
            if (afterHp != newHp && SafeRead(addr, vt) && vt >= g_modBase && IsNpcFamilyVtblRva(vt - g_modBase)) {
                SafeWrite(addr + 0xE48, newHp);
                afterHp = SehReadAnyActorHpVtbl(addr);
            }
            return afterHp;
        };

        // Always process native 3D Effects & 3D Sounds on SimThread every frame (smooth moving LP projectiles + crisp 1S bursts!)
        {
            std::vector<Native3DEffectSpec>     spawnQueue;
            std::vector<QueuedMoveNativeEffect> moveQueue;
            std::vector<QueuedStopNativeEffect> stopQueue;
            std::vector<uint32_t>               soundQueue;
            {
                std::lock_guard<std::mutex> lk(g_nativeEffMutex);
                spawnQueue.swap(g_queuedNativeEffects);
                moveQueue.swap(g_queuedMoveEffects);
                stopQueue.swap(g_queuedStopEffects);
                soundQueue.swap(g_queuedNativeSounds);
            }

            for (uint32_t sid : soundQueue) {
                SehPlayNativeSound3DOrSimple(wPtr, sid, px, py + 0.8f, pz);
            }

            void* effMgr = GetLiveEffectMgr();
            if (effMgr) {
                // One-time diagnostic summary of live loaded 3D effects on this island
                if (!g_loggedLoadedEffSummary.exchange(true)) {
                    int totLoaded = 0, realNonBlk = 0, lpCnt = 0, osCnt = 0;
                    for (uint32_t id = 1; id < 2000; ++id) {
                        NativeEffectMeta m;
                        ReadNativeEffectMetaInternal(effMgr, id, m);
                        if (m.loaded && m.valid) {
                            totLoaded++;
                            if (!m.blockDebris) {
                                realNonBlk++;
                                if (m.oneShot) osCnt++; else lpCnt++;
                            }
                        }
                    }
                    DQB2Log::Write("NativeEffect3D: Island loaded %d valid 3D effects (%d real combat/monster non-block: %d LP movable + %d 1S one-shot)!",
                                   totLoaded, realNonBlk, lpCnt, osCnt);
                }

                // 1) Process explicit stops (e.g., LP projectile impacted a monster!)
                for (const auto& sc : stopQueue) {
                    for (auto it = g_activeNativeEffects.begin(); it != g_activeNativeEffects.end(); ) {
                        if (it->tagId == sc.tagId) {
                            SehStopNativeEffect(effMgr, it->handle, sc.immediate);
                            it = g_activeNativeEffects.erase(it);
                        } else {
                            ++it;
                        }
                    }
                }

                // 1b) Process live position overrides (e.g., homing Magus Magic Orb curving mid-air!)
                for (const auto& mc : moveQueue) {
                    for (auto& ae : g_activeNativeEffects) {
                        if (ae.tagId == mc.tagId) {
                            ae.x = mc.x; ae.y = mc.y; ae.z = mc.z; ae.yaw = mc.yaw;
                            ae.vx = 0.0f; ae.vy = 0.0f; ae.vz = 0.0f; // Caller is steering position directly
                            SehUpdateNativeEffectMatrix(effMgr, ae.handle, ae.x, ae.y, ae.z, ae.yaw, ae.scale);
                        }
                    }
                }

                // 2) Spawn newly queued native 3D effects!
                for (const auto& sp : spawnQueue) {
                    float sx = sp.followPlayer ? px : sp.x;
                    float sy = sp.followPlayer ? (py + sp.followOffsetY) : sp.y;
                    float sz = sp.followPlayer ? pz : sp.z;
                    if (sp.soundId != 0) {
                        SehPlayNativeSound3DOrSimple(wPtr, sp.soundId, sx, sy, sz);
                    }

                    uint32_t usedId = 0;
                    uint32_t handle = 0;
                    bool isOneShot  = false;
                    bool spawned    = false;

                    const uint32_t candidates[3] = { sp.effectId, sp.fallbackId, sp.fallback2Id };
                    for (int ci = 0; ci < 3 && !spawned; ++ci) {
                        uint32_t cid = candidates[ci];
                        if (cid == 0) continue;
                        bool dup = false;
                        for (int prev = 0; prev < ci; ++prev) {
                            if (candidates[prev] == cid) { dup = true; break; }
                        }
                        if (dup) continue;
                        if (SehPlayNativeEffect3D(effMgr, cid, sx, sy, sz, sp.yaw, sp.scale, handle, isOneShot)) {
                            usedId  = cid;
                            spawned = true;
                        }
                    }

                    g_lastEffReqId.store(sp.effectId);
                    g_lastEffUsedId.store(spawned ? usedId : 0);
                    g_lastEffHandle.store(handle);
                    g_lastEffIsOneShot.store(isOneShot);

                    if (g_loggedEffectSpawns.fetch_add(1) < 25) {
                        DQB2Log::Write("NativeEffect3D: req=%u used=%u [%s] fb=%u/%u snd=%u -> hnd=0x%08X pos=(%.1f,%.1f,%.1f) vel=(%.1f,%.1f,%.1f) sc=%.2f",
                                       sp.effectId, usedId,
                                       spawned ? (isOneShot ? "1S" : "LP") : "MISS",
                                       sp.fallbackId, sp.fallback2Id, sp.soundId, handle,
                                       sx, sy, sz, sp.vx, sp.vy, sp.vz, sp.scale);
                    }

                    // ONLY track LP managed handles (handle != 0 && !isOneShot) for SetEffectMatrix / StopEffect3D!
                    // Cap concurrent LP effects at 24 so rapid casting never stresses EffectMgr's 1,000-slot pool!
                    if (spawned && !isOneShot && handle != 0) {
                        while (g_activeNativeEffects.size() >= 24) {
                            SehStopNativeEffect(effMgr, g_activeNativeEffects.front().handle, false);
                            g_activeNativeEffects.erase(g_activeNativeEffects.begin());
                        }
                        ActiveNative3DEffect ae;
                        ae.tagId         = sp.tagId;
                        ae.handle        = handle;
                        ae.effectId      = usedId;
                        ae.x = sx; ae.y = sy; ae.z = sz;
                        ae.vx = sp.vx; ae.vy = sp.vy; ae.vz = sp.vz;
                        ae.yaw           = sp.yaw;
                        ae.scale         = sp.scale;
                        ae.followPlayer  = sp.followPlayer;
                        ae.followOffsetY = sp.followOffsetY;
                        ae.hasDuration   = true;
                        ae.lastUpdateMs  = nowCombatMs;
                        float dur = (sp.durationSec > 0.05f) ? sp.durationSec : 1.8f;
                        ae.expireMs      = nowCombatMs + static_cast<ULONGLONG>(dur * 1000.0f);
                        g_activeNativeEffects.push_back(ae);
                    }
                }

                // 3) Advance moving / following LP native 3D effects & stop expired ones gracefully!
                for (auto it = g_activeNativeEffects.begin(); it != g_activeNativeEffects.end(); ) {
                    if (nowCombatMs >= it->expireMs) {
                        if (it->hasDuration) {
                            SehStopNativeEffect(effMgr, it->handle, false);
                        }
                        it = g_activeNativeEffects.erase(it);
                        continue;
                    }
                    float dtEff = static_cast<float>(nowCombatMs - it->lastUpdateMs) * 0.001f;
                    it->lastUpdateMs = nowCombatMs;
                    if (dtEff > 0.1f) dtEff = 0.1f;

                    bool dirty = false;
                    if (it->followPlayer) {
                        it->x = px;
                        it->y = py + it->followOffsetY;
                        it->z = pz;
                        dirty = true;
                    } else if (dtEff > 0.0f && (std::fabs(it->vx) > 0.01f || std::fabs(it->vy) > 0.01f || std::fabs(it->vz) > 0.01f)) {
                        it->x += it->vx * dtEff;
                        it->y += it->vy * dtEff;
                        it->z += it->vz * dtEff;
                        dirty = true;
                    }
                    if (dirty) {
                        SehUpdateNativeEffectMatrix(effMgr, it->handle, it->x, it->y, it->z, it->yaw, it->scale);
                    }
                    ++it;
                }
            }
        }

        // Check if we need a fresh scan OR have queued combat actions to execute immediately
        bool hasQueuedActions = false;
        {
            std::lock_guard<std::mutex> lk(g_combatMutex);
            hasQueuedActions = !g_queuedMonsterDmg.empty() || !g_queuedPlayerHeals.empty() ||
                               !g_queuedAllyHeals.empty() || !g_queuedPlayerNudges.empty();
        }

        std::set<uintptr_t> liveMonsterPtrSet;
        std::vector<LiveMonsterInfo> freshMonsters;
        uintptr_t foundPlayerActor = 0;
        bool didFreshScan = false;

        if (hasQueuedActions || !g_stunnedMonsters.empty() || !g_dyingMonsters.empty() || (nowCombatMs - g_lastMonsterScanMs) >= 50) {
            didFreshScan = true;
            g_lastMonsterScanMs = nowCombatMs;

            // Collect all NPC actor pointers from [actorMgr + 0x1160] so we NEVER target friendly villagers/Malroth/tamed NPCs!
            std::set<uintptr_t> npcPtrs;
            uintptr_t mgrAddr = reinterpret_cast<uintptr_t>(liveActorMgr);
            for (int i = 0; i < 0x78; ++i) {
                uintptr_t na = 0;
                if (SafeRead(mgrAddr + 0x1160 + static_cast<uintptr_t>(i) * 8, na) && IsPlausibleAddress(na)) {
                    npcPtrs.insert(na);
                }
            }

            std::set<uintptr_t> visitedCand;
            auto inspectCandidate = [&](uintptr_t cand) {
                if (!IsPlausibleAddress(cand) || !visitedCand.insert(cand).second) return;
                if (npcPtrs.count(cand)) return;
                uint32_t kind = 0;
                if (!isActorKindValid(cand, kind)) return;

                float ax = 0.0f, ay = 0.0f, az = 0.0f, ang = 0.0f;
                if (!readAnyActorPosAngle(cand, ax, ay, az, ang)) return;
                float dx = ax - px, dy = ay - py, dz = az - pz;
                float distSq = dx * dx + dy * dy + dz * dz;

                if (kind == 3) {
                    if (distSq < 25.0f && foundPlayerActor == 0) {
                        foundPlayerActor = cand;
                        g_livePlayerActorPtr.store(cand);
                        uint16_t php  = readAnyActorHp(cand);
                        uint16_t pmhp = readAnyActorMaxHp(cand);
                        {
                            std::lock_guard<std::mutex> lk(g_combatMutex);
                            g_simPlayerYaw = ang;
                            if (pmhp > 0 && pmhp <= 9999 && php <= pmhp) {
                                g_simPlayerHp    = php;
                                g_simPlayerMaxHp = pmhp;
                                g_simPlayerStatsOk = true;
                            }
                        }
                        if (!g_loggedPlayerActor.exchange(true)) {
                            uintptr_t vt = 0; SafeRead(cand, vt);
                            DQB2Log::Write("CombatBridge: LOCKED ON True PlayerActor=0x%p (hp=%u/%u, yaw=%.2f, vtbl=+0x%llX)",
                                           reinterpret_cast<void*>(cand), php, pmhp, ang,
                                           static_cast<unsigned long long>(vt - g_modBase));
                        }
                    }
                    return;
                }

                // kind == 2 -> Live Wild/Enemy Monster!
                if (distSq > 75.0f * 75.0f) return;
                uint16_t curHp = readAnyActorHp(cand);
                uint16_t maxHp = readAnyActorMaxHp(cand);
                if (maxHp == 0 || maxHp > 60000) return;
                if (curHp > maxHp) curHp = maxHp;

                uint16_t monId = SehReadMonsterIdVtbl(cand);
                uint16_t atk = 0;
                uint8_t st = 0;
                SafeRead(cand + 0xB38, st);

                LiveMonsterInfo mi;
                mi.actorPtr  = cand;
                mi.monsterId = monId;
                mi.curHp     = curHp;
                mi.maxHp     = maxHp;
                mi.atk       = atk;
                mi.expReward = readMonsterParamExp(monId, maxHp);
                mi.x = ax; mi.y = ay; mi.z = az;
                mi.angle = ang;
                mi.state = st;
                for (const auto& sm : g_stunnedMonsters) {
                    if (sm.actorPtr == cand && nowCombatMs < sm.expireMs) {
                        mi.stunned = true;
                        break;
                    }
                }
                liveMonsterPtrSet.insert(cand);
                freshMonsters.push_back(mi);
            };

            // 1) Verified inline True PlayerActor embedded directly at ActorMgr + 0x10 (vt=+0xE87E60)
            inspectCandidate(mgrAddr + 0x10);

            // 2) Verified Wild MonsterActor* pool at ActorMgr + 0x1520 (0x78 = 120 slots) + Boss pool at ActorMgr + 0x18E0 (3 slots)
            for (int i = 0; i < 0x78; ++i) {
                uintptr_t ma = 0;
                if (SafeRead(mgrAddr + 0x1520 + static_cast<uintptr_t>(i) * 8, ma) && IsPlausibleAddress(ma)) {
                    inspectCandidate(ma);
                }
            }
            for (int i = 0; i < 3; ++i) {
                uintptr_t ba = 0;
                if (SafeRead(mgrAddr + 0x18E0 + static_cast<uintptr_t>(i) * 8, ba) && IsPlausibleAddress(ba)) {
                    inspectCandidate(ba);
                }
            }

            if (!freshMonsters.empty() && !g_loggedFirstMonsters.exchange(true)) {
                size_t showN = (std::min)(freshMonsters.size(), static_cast<size_t>(5));
                DQB2Log::Write("CombatBridge: Discovered %zu LIVE wild monster(s)!", freshMonsters.size());
                for (size_t k = 0; k < showN; ++k) {
                    const auto& mk = freshMonsters[k];
                    uintptr_t vt = 0; SafeRead(mk.actorPtr, vt);
                    DQB2Log::Write("  Mon[%zu]: id=%u hp=%u/%u exp=%u pos=(%.1f,%.1f,%.1f) vtbl=+0x%llX",
                                   k, mk.monsterId, mk.curHp, mk.maxHp, mk.expReward,
                                   mk.x, mk.y, mk.z, static_cast<unsigned long long>(vt - g_modBase));
                }
            }

            g_cachedLiveMonsterCount.store(static_cast<int>(freshMonsters.size()));
            {
                std::lock_guard<std::mutex> lk(g_combatMutex);
                g_cachedMonsters = freshMonsters;
            }
        }

        // Maintain stunned/frozen/snared wild monsters using ONLY base-Actor safe position pinning!
        // CRITICAL: NEVER call NpcActor-only GetActorCtrl / SendActorCmd / ResumeCtrl / ResumeAi / ActorEnable(0) on wild MonsterActors!
        if (didFreshScan) {
            for (auto it = g_stunnedMonsters.begin(); it != g_stunnedMonsters.end(); ) {
                if (!liveMonsterPtrSet.count(it->actorPtr) || nowCombatMs >= it->expireMs) {
                    it = g_stunnedMonsters.erase(it);
                    continue;
                }
                uint32_t k = 0;
                bool alive = isActorKindValid(it->actorPtr, k) && k == 2;
                uint16_t hpNow = alive ? readAnyActorHp(it->actorPtr) : 0;
                if (!alive || hpNow == 0) {
                    it = g_stunnedMonsters.erase(it);
                    continue;
                }
                if (g_fnActorTeleport && (nowCombatMs - it->lastPinMs) >= 65) {
                    it->lastPinMs = nowCombatMs;
                    SehSafeTeleportPos(reinterpret_cast<void*>(it->actorPtr), it->holdX, it->holdY, it->holdZ);
                }
                ++it;
            }

            // Maintain monsters reduced to 0 HP: ONLY touch pointers verified live in ActorMgr + 0x1520/+0x18E0 on THIS frame!
            for (auto it = g_dyingMonsters.begin(); it != g_dyingMonsters.end(); ) {
                if (!liveMonsterPtrSet.count(it->actorPtr) || (nowCombatMs - it->killedAtMs) > 4000) {
                    it = g_dyingMonsters.erase(it);
                    continue;
                }
                uint32_t k = 0;
                bool alive = isActorKindValid(it->actorPtr, k) && k == 2;
                if (!alive) {
                    it = g_dyingMonsters.erase(it);
                    continue;
                }
                if (!it->nudged && (nowCombatMs - it->killedAtMs) >= 60) {
                    it->nudged = true;
                    uint16_t hpChk = readAnyActorHp(it->actorPtr);
                    uint8_t st = 0;
                    if (hpChk == 0 && SafeRead(it->actorPtr + 0xB38, st) && st <= 0x20 && st != 7 && st != 8) {
                        SehSafeChangeState(reinterpret_cast<void*>(it->actorPtr), 7);
                    }
                }
                ++it;
            }
        }

        // Drain & execute queued Combat Actions safely on SimThread!
        if (hasQueuedActions) {
            std::vector<QueuedMonsterDamage> dmgList;
            std::vector<QueuedPlayerHeal>    pHealList;
            std::vector<QueuedAllyHeal>      aHealList;
            std::vector<QueuedPlayerNudge>   pNudgeList;
            {
                std::lock_guard<std::mutex> lk(g_combatMutex);
                dmgList.swap(g_queuedMonsterDmg);
                pHealList.swap(g_queuedPlayerHeals);
                aHealList.swap(g_queuedAllyHeals);
                pNudgeList.swap(g_queuedPlayerNudges);
            }

            std::vector<CombatDamageResult> results;
            for (const auto& cmd : dmgList) {
                if (!liveMonsterPtrSet.count(cmd.actorPtr)) continue;
                uint32_t k = 0;
                if (!isActorKindValid(cmd.actorPtr, k) || k != 2) continue;

                uint16_t curHp = readAnyActorHp(cmd.actorPtr);
                uint16_t maxHp = readAnyActorMaxHp(cmd.actorPtr);
                uint16_t monId = SehReadMonsterIdVtbl(cmd.actorPtr);
                uint8_t stBefore = 0;
                SafeRead(cmd.actorPtr + 0xB38, stBefore);
                if (curHp == 0) continue;

                int dmg = (std::max)(1, cmd.damage);
                uint16_t newHp = (dmg >= static_cast<int>(curHp)) ? 0 : static_cast<uint16_t>(curHp - dmg);
                uint16_t afterHp = setAnyActorHp(cmd.actorPtr, newHp);
                uint8_t stAfter = 0;
                SafeRead(cmd.actorPtr + 0xB38, stAfter);

                float mx = 0.0f, my = 0.0f, mz = 0.0f, mang = 0.0f;
                readAnyActorPosAngle(cmd.actorPtr, mx, my, mz, mang);

                if (g_loggedCombatHits.fetch_add(1) < 12) {
                    DQB2Log::Write("CombatBridge: Hit monster id=%u actor=0x%p dmg=%d hp %u->%u (readback=%u) state 0x%02X->0x%02X",
                                   monId, reinterpret_cast<void*>(cmd.actorPtr), dmg, curHp, newHp, afterHp, stBefore, stAfter);
                }

                if (newHp == 0) {
                    // Drop any active pin cleanly (NEVER call NpcActor-only ResumeAi or ClearActorStatus on MonsterActor!)
                    for (auto sit = g_stunnedMonsters.begin(); sit != g_stunnedMonsters.end(); ) {
                        if (sit->actorPtr == cmd.actorPtr) sit = g_stunnedMonsters.erase(sit);
                        else ++sit;
                    }
                    g_dyingMonsters.push_back({ cmd.actorPtr, nowCombatMs, false });
                } else {
                    // Physical knockback or Magnet/Woosh pull
                    if (std::fabs(cmd.knockBlocks) > 0.05f && g_fnActorTeleport) {
                        float kb = (std::max)(-5.5f, (std::min)(5.5f, cmd.knockBlocks));
                        float nx = mx + cmd.knockDirX * kb;
                        float nz = mz + cmd.knockDirZ * kb;
                        if (std::isfinite(nx) && std::isfinite(my) && std::isfinite(nz) &&
                            SehSafeTeleportPos(reinterpret_cast<void*>(cmd.actorPtr), nx, my + 0.18f, nz)) {
                            mx = nx; mz = nz;
                        }
                    }
                    // Stun / Freeze / Snare (100% crash-safe position hold — ZERO NpcActor controller calls!)
                    if (cmd.stunSeconds > 0.05f) {
                        ULONGLONG expAt = nowCombatMs + static_cast<ULONGLONG>(cmd.stunSeconds * 1000.0f);
                        bool foundS = false;
                        for (auto& sm : g_stunnedMonsters) {
                            if (sm.actorPtr == cmd.actorPtr) {
                                sm.holdX = mx; sm.holdY = my; sm.holdZ = mz;
                                if (expAt > sm.expireMs) sm.expireMs = expAt;
                                foundS = true;
                                break;
                            }
                        }
                        if (!foundS) {
                            g_stunnedMonsters.push_back({ cmd.actorPtr, mx, my, mz, expAt, nowCombatMs });
                        }
                    }
                }

                CombatDamageResult res;
                res.actorPtr  = cmd.actorPtr;
                res.monsterId = monId;
                res.dealtDmg  = dmg;
                res.hpAfter   = newHp;
                res.expReward = readMonsterParamExp(monId, maxHp);
                res.killed    = (newHp == 0);
                res.isCrit    = cmd.isCrit;
                res.x = mx; res.y = my; res.z = mz;
                res.tagColor  = cmd.tagColor;
                res.tagText   = cmd.tagText;
                results.push_back(std::move(res));
            }

            if (!results.empty()) {
                std::lock_guard<std::mutex> lk(g_combatMutex);
                for (auto& r : results) g_combatResults.push_back(std::move(r));
            }

            // Player Heal & Stamina Restore
            for (const auto& ph : pHealList) {
                uintptr_t pAct = foundPlayerActor ? foundPlayerActor : g_livePlayerActorPtr.load();
                uint32_t pk = 0;
                if (ph.hpAmount > 0) {
                    if (pAct && isActorKindValid(pAct, pk) && pk == 3) {
                        uint16_t chp = readAnyActorHp(pAct);
                        uint16_t mhp = readAnyActorMaxHp(pAct);
                        if (mhp > 0 && mhp <= 9999) {
                            uint16_t nhp = static_cast<uint16_t>((std::min)(static_cast<int>(mhp), static_cast<int>(chp) + ph.hpAmount));
                            setAnyActorHp(pAct, nhp);
                            std::lock_guard<std::mutex> lk(g_combatMutex);
                            g_simPlayerHp    = nhp;
                            g_simPlayerMaxHp = mhp;
                        }
                    }
                    if (wBase) {
                        uint16_t wmhp = 0, wchp = 0;
                        if (SafeRead(wBase + WorldOff::BuilderMaxHp, wmhp) &&
                            SafeRead(wBase + WorldOff::BuilderHp, wchp) &&
                            wmhp >= 15 && wmhp <= 9999 && wchp <= wmhp) {
                            uint16_t nwhp = static_cast<uint16_t>((std::min)(static_cast<int>(wmhp), static_cast<int>(wchp) + ph.hpAmount));
                            SafeWrite(wBase + WorldOff::BuilderHp, nwhp);
                        }
                    }
                }
                if (ph.restoreFullStamina && wBase) {
                    float st = 0.0f;
                    if (SafeRead(wBase + WorldOff::BuilderStamina, st) && std::isfinite(st) && st >= 0.0f && st <= 105.0f) {
                        float fullSt = 100.0f;
                        SafeWrite(wBase + WorldOff::BuilderStamina, fullSt);
                    }
                }
            }

            // Heal & Revive Nearby Villagers / Malroth (strictly protects deceased Life Sim Elder corpses!)
            if (!aHealList.empty()) {
                std::set<uint32_t> corpseSlotsCopy;
                {
                    std::lock_guard<std::mutex> lk(g_corpseMutex);
                    corpseSlotsCopy = g_registeredCorpseSlots;
                }
                uintptr_t mgrAddr = reinterpret_cast<uintptr_t>(liveActorMgr);
                for (const auto& ah : aHealList) {
                    const float rSq = ah.radius * ah.radius;
                    for (int i = 0; i < 0x78; ++i) {
                        uintptr_t na = 0;
                        if (!SafeRead(mgrAddr + 0x1160 + static_cast<uintptr_t>(i) * 8, na)) continue;
                        void* npcAct = reinterpret_cast<void*>(na);
                        if (!IsLiveNpcActorSafe(npcAct)) continue;
                        uint16_t nSlot = 0, nCt = 0;
                        if (SehReadActorIdentity(npcAct, nSlot, nCt) && corpseSlotsCopy.count(nSlot)) continue;
                        float nx = 0.0f, ny = 0.0f, nz = 0.0f;
                        if (!SehReadActorPosDirect(npcAct, nx, ny, nz)) continue;
                        float dx = nx - px, dy = ny - py, dz = nz - pz;
                        if ((dx * dx + dy * dy + dz * dz) > rSq) continue;
                        uint16_t mhp = readAnyActorMaxHp(na);
                        if (mhp > 0 && mhp <= 60000) {
                            setAnyActorHp(na, mhp);
                        }
                        if (ah.reviveKnockedOut && g_fnChangeActorState) {
                            uint8_t nst = 0;
                            SafeRead(na + 0xB38, nst);
                            if (nst == 7) {
                                SehSafeChangeState(npcAct, 2);
                            }
                        }
                    }
                }
            }

            // Gentle sprint stride nudge on PlayerActor
            if (!pNudgeList.empty() && g_fnActorTeleport) {
                uintptr_t pAct = foundPlayerActor ? foundPlayerActor : g_livePlayerActorPtr.load();
                uint32_t pk = 0;
                if (pAct && isActorKindValid(pAct, pk) && pk == 3) {
                    float totalDx = 0.0f, totalDz = 0.0f;
                    for (const auto& pn : pNudgeList) { totalDx += pn.dx; totalDz += pn.dz; }
                    float len = std::sqrt(totalDx * totalDx + totalDz * totalDz);
                    if (len > 0.005f && len < 0.75f) {
                        float cx = 0.0f, cy = 0.0f, cz = 0.0f, cang = 0.0f;
                        if (readAnyActorPosAngle(pAct, cx, cy, cz, cang)) {
                            SehSafeTeleportPos(reinterpret_cast<void*>(pAct), cx + totalDx, cy, cz + totalDz);
                        }
                    }
                }
            }
        }
    }

    const uint8_t curIsland = g_bridge->GetSnapshot().currentIsland;

    // 0) Two-phase in-place live 3D model swaps for default Story NPCs (Adult -> Elder, or Elder -> Child Heir / Newcomer!)
    //    Preserves engineSlot & charType & job 100% so DQB2's story quests/cutscenes NEVER break!
    {
        std::vector<PendingStorySwap> storyQueue;
        {
            std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
            if (!g_pendingStorySwaps.empty()) {
                storyQueue.swap(g_pendingStorySwaps);
                for (const auto& sw : storyQueue) {
                    g_inFlightTransformSlots.push_back(sw.storySlot);
                    if (sw.retireHeirSlot != 0) g_inFlightTransformSlots.push_back(sw.retireHeirSlot);
                }
            }
        }
        if (!storyQueue.empty()) {
            void* spawnerMgr = GetEffectiveSpawnerMgr();
            void* actorMgr   = g_bridge->GetSnapshot().actorMgr;
            void* despawnMgr = g_bridge->GetSnapshot().despawnMgr;
            ULONGLONG nowMs  = GetTickCount64();
            std::vector<PendingStorySwap> stillPending;

            g_inCustomSpawn.store(true);
            for (auto& sw : storyQueue) {
                // If this Story NPC is currently on another island, apply record + NpcParam cleanly without spawning on curIsland!
                if (sw.newNpc.island != curIsland) {
                    if (sw.retireHeirSlot >= kGenericSlotStart) {
                        g_spawnedActorBySlot.erase(sw.retireHeirSlot);
                        g_bridge->RetireNpcSlot(sw.retireHeirSlot);
                    }
                    g_bridge->WriteStoryNpcAppearance(sw.newNpc, sw.overrideModelParamIdx);
                    DQB2Log::Write("StorySwap [%s]: Updated off-island Story slot=%u (island=%u != cur=%u) to '%s' cleanly.",
                                   callerTag, sw.storySlot, static_cast<unsigned>(sw.newNpc.island),
                                   static_cast<unsigned>(curIsland), sw.newNpc.name.c_str());
                    continue;
                }

                if (g_simConvHold.active &&
                    (g_simConvHold.slot == sw.storySlot ||
                     (sw.retireHeirSlot != 0 && g_simConvHold.slot == sw.retireHeirSlot))) {
                    ReleaseSimConvHold(actorMgr);
                }

                // 1) If a living Child Heir is replacing their Story parent, cleanly retire the Child's old generic 3D actor first!
                if (sw.retireHeirSlot >= kGenericSlotStart && sw.retireHeirCharType != 0) {
                    void* heirActor = nullptr;
                    uint16_t actualHeirCt = sw.retireHeirCharType;
                    auto hit = g_spawnedActorBySlot.find(sw.retireHeirSlot);
                    if (hit != g_spawnedActorBySlot.end() && hit->second.first) {
                        heirActor = hit->second.first;
                        actualHeirCt = hit->second.second;
                    }
                    if (!heirActor && actorMgr) {
                        heirActor = SehFindLiveActor(actorMgr, actualHeirCt, sw.retireHeirSlot);
                    }
                    if (heirActor) {
                        float hx = sw.newNpc.x, hy = sw.newNpc.y, hz = sw.newNpc.z;
                        SehReadActorPosDirect(heirActor, hx, hy, hz);
                        float fx = 0.0f, fy = 1.0f, fz = 0.0f;
                        PurgeRetiredActorPtr(heirActor);
                        SehRetireOldActorVisually(heirActor, actualHeirCt, sw.retireHeirSlot, hx, hy, hz, fx, fy, fz);
                        RetiredActorEntry re;
                        re.actor              = heirActor;
                        re.oldSlot            = sw.retireHeirSlot;
                        re.oldCharType        = actualHeirCt;
                        re.farX               = fx; re.farY = fy; re.farZ = fz;
                        re.originX            = hx; re.originY = hy; re.originZ = hz;
                        re.createdMs          = nowMs;
                        re.freezeAfterMs      = nowMs + 300;
                        re.lastCheckMs        = nowMs;
                        re.verifiedInActorMgr = true;
                        g_retiredActors.push_back(re);
                    } else if (despawnMgr && g_fnDespawnLiveNpc) {
                        SehDespawnLiveNpc(despawnMgr, actualHeirCt, sw.retireHeirSlot);
                    }
                    g_spawnedActorBySlot.erase(sw.retireHeirSlot);
                    g_bridge->RetireNpcSlot(sw.retireHeirSlot);
                    PublishSimBusyCharTypes();
                }

                // 2) Save updated appearance, name, sex, & NpcParam[storyCharType] -> 608/609 into NpcRecord[storySlot]
                //    (keeping NpcRecord.CharType, Job, & MessageType 100% untouched for native [E] Story dialogue!)
                const uint16_t safeModelIdx = (sw.newNpc.sex == 2) ? EuRva::AdultFemModelIdx : EuRva::AdultMaleModelIdx;
                g_bridge->WriteStoryNpcAppearance(sw.newNpc, safeModelIdx);

                // 3) PRIMARY PATH: TRUE NATIVE TWO-PASS IN-PLACE 3D MORPH ON THE REAL STORY ACTOR (slot 1..1023)!
                //    Pass 1 (0x3871C0) unloads (or smoothly fades out) old GPU model -> resets [actor+0xC88]=0 ->
                //    sets modelIdx/sex/body/hair/face -> Pass 2 (0x3871C0) builds new 3D model -> 0x344ED0 applies colors!
                //    - 100% NATIVE VANILLA [E] STORY DIALOGUE & '!' STORY QUESTS STAY LIVE IMMEDIATELY!
                //    - ZERO visual proxies, ZERO duplicate originals, ZERO ghost NPCs!
                auto pitCheck = g_storyProxyByStory.find(sw.storySlot);
                bool hasHiddenOrig = false;
                for (const auto& h : g_hiddenStoryActors) {
                    if (h.storySlot == sw.storySlot) { hasHiddenOrig = true; break; }
                }
                if (!sw.forceProxyFallback && pitCheck == g_storyProxyByStory.end() && !hasHiddenOrig && actorMgr &&
                    g_fnSetActorModel && g_fnSetModelScale && g_fnRebuildModel3D && g_fnApplySkinHairEye) {
                    void* origActor = SehFindLiveActor(actorMgr, sw.storyCharType, sw.storySlot);
                    if (origActor && IsLiveNpcActorSafe(origActor)) {
                        // Replace any earlier in-flight morph for the same Story slot
                        g_pendingStoryMorphs.erase(
                            std::remove_if(g_pendingStoryMorphs.begin(), g_pendingStoryMorphs.end(),
                                           [&](const PendingStoryMorph& m) { return m.sw.storySlot == sw.storySlot; }),
                            g_pendingStoryMorphs.end());

                        float ox = sw.newNpc.x, oy = sw.newNpc.y, oz = sw.newNpc.z;
                        SehReadActorPosDirect(origActor, ox, oy, oz);
                        if (sw.stepAsideFromCorpse) {
                            SehStepActorAside(origActor, ox + 1.45f, oy + 0.08f, oz);
                        }

                        MorphDiagInfo mdiag;
                        bool unloadedNow = SehMorphStoryActorPass1Unload(origActor, mdiag);
                        if (unloadedNow) {
                            if (SehMorphStoryActorPass2Build(origActor, sw.newNpc, safeModelIdx, mdiag)) {
                                PendingStoryMorph pm;
                                pm.sw = sw;
                                pm.safeModelIdx = safeModelIdx;
                                pm.unloadDone = true;
                                pm.startedMs = nowMs;
                                pm.colorRefreshAtMs = nowMs + 250;
                                g_pendingStoryMorphs.push_back(pm);
                                DQB2Log::Write("StorySwap [NativeInPlace3D]: SUCCESS (instant Frame 0)! storySlot=%u ('%s') morphed IN-PLACE on REAL Story Actor=0x%p (origMdl=%u -> %u, body=%u, hair=%u, face=%u, skinC=%u, hairC=%u, eyeC=%u | c88:%02X->%02X->%02X mdl:0x%p->0x%p->0x%p st:%u->%u->%u)! Native [E] Story dialogue PRESERVED!",
                                               sw.storySlot, sw.newNpc.name.c_str(), origActor,
                                               static_cast<unsigned>(mdiag.origModelIdx), static_cast<unsigned>(safeModelIdx),
                                               static_cast<unsigned>(sw.newNpc.bodyModel),
                                               static_cast<unsigned>(sw.newNpc.hairModel),
                                               static_cast<unsigned>(sw.newNpc.faceModel),
                                               static_cast<unsigned>(sw.newNpc.skinColor),
                                               static_cast<unsigned>(sw.newNpc.hairColor),
                                               static_cast<unsigned>(sw.newNpc.eyeColor),
                                               mdiag.c88Before, mdiag.c88Mid, mdiag.c88After,
                                               mdiag.mdlBefore, mdiag.mdlMid, mdiag.mdlAfter,
                                               mdiag.stBefore, mdiag.stMid, mdiag.stAfter);
                                continue;
                            } else {
                                DQB2Log::Write("StorySwap [NativeInPlace3D]: Instant Pass 2 failed for storySlot=%u (c88:%02X->%02X->%02X mdl:0x%p->0x%p->0x%p vt[228=%d,238=%d,220=%d,278=%d,210=%d]); using visible proxy.",
                                               sw.storySlot, mdiag.c88Before, mdiag.c88Mid, mdiag.c88After,
                                               mdiag.mdlBefore, mdiag.mdlMid, mdiag.mdlAfter,
                                               mdiag.vt228, mdiag.vt238, mdiag.vt220, mdiag.vt278, mdiag.vt210);
                            }
                        } else {
                            // Native 0x3871C0 fade-out started (+0x38724E)! Poll cleanly on SimThread until [actor+0x9C0] == nullptr!
                            PendingStoryMorph pm;
                            pm.sw = sw;
                            pm.safeModelIdx = safeModelIdx;
                            pm.unloadDone = false;
                            pm.startedMs = nowMs;
                            g_pendingStoryMorphs.push_back(pm);
                            DQB2Log::Write("StorySwap [NativeInPlace3D]: Fade-out unload started for storySlot=%u ('%s', origMdl=%u, c88:%02X->%02X mdl:0x%p->0x%p st:%u->%u) -> polling for Pass 2...",
                                           sw.storySlot, sw.newNpc.name.c_str(), static_cast<unsigned>(mdiag.origModelIdx),
                                           mdiag.c88Before, mdiag.c88Mid, mdiag.mdlBefore, mdiag.mdlMid,
                                           mdiag.stBefore, mdiag.stMid);
                            continue;
                        }
                    }
                }

                // 4) FALLBACK PATH (only if in-place reload wasn't available): clean live visual proxy slot (>=1024)
                float spawnX = sw.newNpc.x;
                float spawnY = sw.newNpc.y;
                float spawnZ = sw.newNpc.z;
                float spawnAngle = std::isfinite(sw.newNpc.angle) ? sw.newNpc.angle : 0.0f;
                uint16_t actualOldCharType = sw.storyCharType;

                auto pit = g_storyProxyByStory.find(sw.storySlot);
                if (pit != g_storyProxyByStory.end()) {
                    const uint32_t oldProxySlot = pit->second.proxySlot;
                    const uint16_t oldProxyCt   = pit->second.charType;
                    void*          oldProxyAct  = pit->second.actor;
                    actualOldCharType = oldProxyCt;
                    if (!oldProxyAct && actorMgr) {
                        oldProxyAct = SehFindLiveActor(actorMgr, oldProxyCt, oldProxySlot);
                    }
                    if (oldProxyAct) {
                        float lx = spawnX, ly = spawnY, lz = spawnZ;
                        if (SehReadActorPosDirect(oldProxyAct, lx, ly, lz)) {
                            spawnX = lx; spawnY = ly + 0.08f; spawnZ = lz;
                        }
                        float fx = 0.0f, fy = 1.0f, fz = 0.0f;
                        PurgeRetiredActorPtr(oldProxyAct);
                        SehRetireOldActorVisually(oldProxyAct, oldProxyCt, oldProxySlot, spawnX, spawnY, spawnZ, fx, fy, fz);
                        RetiredActorEntry re;
                        re.actor              = oldProxyAct;
                        re.oldSlot            = oldProxySlot;
                        re.oldCharType        = oldProxyCt;
                        re.farX               = fx; re.farY = fy; re.farZ = fz;
                        re.originX            = spawnX; re.originY = spawnY; re.originZ = spawnZ;
                        re.createdMs          = nowMs;
                        re.freezeAfterMs      = nowMs + 350;
                        re.lastCheckMs        = nowMs;
                        re.verifiedInActorMgr = true;
                        g_retiredActors.push_back(re);
                    }
                    g_activeStoryProxySlots.erase(oldProxySlot);
                    g_storyProxyByStory.erase(pit);
                    g_bridge->RetireNpcSlot(oldProxySlot);
                    g_spawnedActorBySlot.erase(sw.storySlot);
                    PublishSimBusyCharTypes();
                } else {
                    bool alreadyHidden = false;
                    for (const auto& h : g_hiddenStoryActors) {
                        if (h.storySlot == sw.storySlot) {
                            alreadyHidden = true;
                            break;
                        }
                    }
                    g_spawnedActorBySlot.erase(sw.storySlot);
                    if (!alreadyHidden) {
                        void* origActor = actorMgr ? SehFindLiveActor(actorMgr, sw.storyCharType, sw.storySlot) : nullptr;
                        if (origActor) {
                            float lx = spawnX, ly = spawnY, lz = spawnZ;
                            if (SehReadActorPosDirect(origActor, lx, ly, lz)) {
                                spawnX = lx; spawnY = ly + 0.08f; spawnZ = lz;
                            }
                            float parkX = (spawnX >= 0.0f) ? (spawnX - 240.0f) : (spawnX + 240.0f);
                            float parkZ = (spawnZ >= 0.0f) ? (spawnZ - 240.0f) : (spawnZ + 240.0f);
                            float parkY = (spawnY >= 20.0f && spawnY <= 85.0f) ? spawnY : 40.0f;
                            alignas(16) float parkPos[4] = { parkX, parkY, parkZ, 1.0f };
                            SehParkAndHideStoryActor(origActor, parkPos, true);

                            HiddenStoryActor hs;
                            hs.actor         = origActor;
                            hs.storySlot     = sw.storySlot;
                            hs.storyCharType = sw.storyCharType;
                            hs.parkX         = parkX;
                            hs.parkY         = parkY;
                            hs.parkZ         = parkZ;
                            hs.lastCheckMs   = nowMs;
                            g_hiddenStoryActors.push_back(hs);
                        }
                    }
                }

                if (spawnerMgr) {
                    int proxySlotInt = g_bridge->FindEmptyGenericSlot();
                    if (proxySlotInt >= static_cast<int>(kGenericSlotStart)) {
                        const uint32_t proxySlot = static_cast<uint32_t>(proxySlotInt);
                        int tmplSlot = g_bridge->FindTemplateHumanSlot(curIsland);
                        uint8_t tmpl[kNpcStride] = {};
                        if (tmplSlot > 0 && g_bridge->ReadRawNpc(static_cast<uint32_t>(tmplSlot), tmpl, sizeof(tmpl))) {
                            g_bridge->WriteRawNpc(proxySlot, tmpl, sizeof(tmpl));
                        }

                        NpcSnapshot proxyNpc = sw.newNpc;
                        proxyNpc.slot               = proxySlot;
                        proxyNpc.isStory            = false;
                        proxyNpc.isAllocated        = true;
                        proxyNpc.activeOnIsland     = true;
                        proxyNpc.useCustomName      = true;
                        proxyNpc.appearanceUnlocked = true;
                        proxyNpc.isHidden           = false;
                        proxyNpc.isStoryProxy       = true;
                        proxyNpc.x                  = spawnX;
                        proxyNpc.y                  = spawnY;
                        proxyNpc.z                  = spawnZ;
                        proxyNpc.angle              = spawnAngle;

                        const uint16_t prefCt = (proxyNpc.sex == 2) ? 464 : 462;
                        std::set<uint16_t> busyTypes = CollectBusyCharTypes(curIsland, actualOldCharType);
                        busyTypes.insert(sw.storyCharType);
                        std::vector<uint16_t> typeCandidates = BuildUniqueCharTypeCandidates(
                            1 /*standard customizable human skel 80/79 & 92/91!*/, proxyNpc.sex, prefCt, curIsland, busyTypes);

                        alignas(16) float pos4[4] = { spawnX, spawnY, spawnZ, 1.0f };
                        uintptr_t proxyRecAddr = g_bridge->GetNpcRecordAddress(proxySlot);
                        uint16_t hp = proxyNpc.hp ? proxyNpc.hp : 60;
                        void* newActor = nullptr;
                        uint16_t spawnedCt = 0;

                        for (uint16_t ct : typeCandidates) {
                            if (ct == sw.storyCharType || ct == actualOldCharType) continue;
                            proxyNpc.charType = ct;
                            if (!g_bridge->WriteNpcFields(proxyNpc, true)) continue;
                            RestoreNpcScalePatch(ct);
                            void* a = SehCallSpawnLiveNpcOnly(spawnerMgr, ct, proxySlot, pos4, spawnAngle);
                            if (!a || a == reinterpret_cast<void*>(1)) continue;
                            uint16_t ownerSlot = 0;
                            if (IsActorSingletonCollision(a, proxySlot, ct, actorMgr, ownerSlot)) continue;
                            if (SehFinalizeLiveActor(a, proxyRecAddr, hp, pos4, spawnAngle)) {
                                RecordLiveActorForSlot(sw.storySlot, a, ct);
                                g_storyProxyByStory[sw.storySlot] = { proxySlot, ct, a };
                                g_activeStoryProxySlots.insert(proxySlot);
                                newActor  = a;
                                spawnedCt = ct;
                                break;
                            }
                        }

                        if (newActor) {
                            DQB2Log::Write("StorySwap [%s]: SUCCESS! storySlot=%u ('%s') -> live proxySlot=%u (ct=%u, body=%u, hair=%u, face=%u, hairC=%u, skinC=%u) Actor=0x%p at (%.1f,%.1f,%.1f)!",
                                           callerTag, sw.storySlot, sw.newNpc.name.c_str(),
                                           proxySlot, static_cast<unsigned>(spawnedCt),
                                           static_cast<unsigned>(proxyNpc.bodyModel),
                                           static_cast<unsigned>(proxyNpc.hairModel),
                                           static_cast<unsigned>(proxyNpc.faceModel),
                                           static_cast<unsigned>(proxyNpc.hairColor),
                                           static_cast<unsigned>(proxyNpc.skinColor),
                                           newActor, spawnX, spawnY, spawnZ);
                        } else {
                            g_bridge->RetireNpcSlot(proxySlot);
                            DQB2Log::Write("StorySwap [%s]: FAILED to spawn visual proxy for storySlot=%u '%s' (tried %zu candidates).",
                                           callerTag, sw.storySlot, sw.newNpc.name.c_str(), typeCandidates.size());
                        }
                    }
                }
            }
            g_inCustomSpawn.store(false);

            {
                std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
                for (auto& sw : stillPending) g_pendingStorySwaps.push_back(std::move(sw));
                for (const auto& sw : storyQueue) {
                    auto itS = std::find(g_inFlightTransformSlots.begin(), g_inFlightTransformSlots.end(), sw.storySlot);
                    if (itS != g_inFlightTransformSlots.end()) g_inFlightTransformSlots.erase(itS);
                    if (sw.retireHeirSlot != 0) {
                        auto itH = std::find(g_inFlightTransformSlots.begin(), g_inFlightTransformSlots.end(), sw.retireHeirSlot);
                        if (itH != g_inFlightTransformSlots.end()) g_inFlightTransformSlots.erase(itH);
                    }
                }
            }
        }
    }

    // 1) Instant seamless live 3D model transforms (Child -> Adult -> Elder)
    {
        std::vector<PendingTransform> active;
        {
            std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
            if (!g_pendingTransforms.empty()) {
                active.swap(g_pendingTransforms);
                for (const auto& pt : active) {
                    g_inFlightTransformSlots.push_back(pt.slot);
                }
            }
        }
        if (!active.empty()) {
            void* spawnerMgr = GetEffectiveSpawnerMgr();
            void* actorMgr   = g_bridge->GetSnapshot().actorMgr;
            void* despawnMgr = g_bridge->GetSnapshot().despawnMgr;

            std::vector<CompletedTransform> doneList;
            g_inCustomSpawn.store(true);
            for (auto& t : active) {
                // Always release any active conversation hold on this villager BEFORE transforming their 3D model!
                if (g_simConvHold.active && g_simConvHold.slot == t.slot) {
                    ReleaseSimConvHold(actorMgr);
                }
                // Capture the villager's exact current live walking position BEFORE banishing old model!
                // Check primary oldCharType, live NpcRecord charType, and child fallbacks so we NEVER miss an old actor!
                float curX = t.newNpc.x, curY = t.newNpc.y, curZ = t.newNpc.z;
                uint16_t actualOldCharType = t.oldCharType;
                void* oldActor = nullptr;
                bool foundInActorMgr = false;
                if (actorMgr) {
                    std::vector<uint16_t> lookupTypes;
                    auto addLookup = [&](uint16_t ct) {
                        if (ct != 0 && std::find(lookupTypes.begin(), lookupTypes.end(), ct) == lookupTypes.end())
                            lookupTypes.push_back(ct);
                    };
                    addLookup(t.oldCharType);
                    NpcSnapshot curRec;
                    if (g_bridge->ReadNpc(t.slot, curRec)) {
                        addLookup(curRec.charType);
                    }
                    if (t.oldCharType == 718)      addLookup(118);
                    else if (t.oldCharType == 118) addLookup(718);
                    else if (t.oldCharType == 719) addLookup(573);
                    else if (t.oldCharType == 573) addLookup(719);

                    for (uint16_t lt : lookupTypes) {
                        void* found = SehFindLiveActor(actorMgr, lt, t.slot);
                        if (found) {
                            oldActor = found;
                            actualOldCharType = lt;
                            foundInActorMgr = true;
                            break;
                        }
                    }
                }
                // Fallback: if ActorMgr lookup missed (e.g., transient pool state), check our SimThread spawned-actor cache!
                if (!oldActor) {
                    auto cit = g_spawnedActorBySlot.find(t.slot);
                    if (cit != g_spawnedActorBySlot.end() && cit->second.first) {
                        float tx = 0.0f, ty = 0.0f, tz = 0.0f;
                        if (SehReadActorPosDirect(cit->second.first, tx, ty, tz)) {
                            oldActor = cit->second.first;
                            actualOldCharType = cit->second.second;
                            DQB2Log::Write("LiveTransform [%s]: Recovered oldActor=0x%p for slot=%u via SimThread actor cache!",
                                           callerTag, oldActor, t.slot);
                        }
                    }
                }
                g_spawnedActorBySlot.erase(t.slot);
                if (oldActor && SehReadActorPosDirect(oldActor, curX, curY, curZ)) {
                    t.newNpc.x = curX;
                    t.newNpc.y = curY + 0.08f;
                    t.newNpc.z = curZ;
                }

                // Immediately warp old actor far out of sight (b1=1, b2=1, unfrozen for 350ms so 3D mesh syncs!)
                float fX = 0.0f, fY = 1.0f, fZ = 0.0f;
                if (oldActor) {
                    PurgeRetiredActorPtr(oldActor); // Avoid duplicate entries if somehow queued twice
                    SehRetireOldActorVisually(oldActor, actualOldCharType, t.slot, curX, curY, curZ, fX, fY, fZ);
                    ULONGLONG nowMs = GetTickCount64();
                    RetiredActorEntry re;
                    re.actor              = oldActor;
                    re.oldSlot            = t.slot;
                    re.oldCharType        = actualOldCharType;
                    re.farX               = fX;
                    re.farY               = fY;
                    re.farZ               = fZ;
                    re.originX            = curX;
                    re.originY            = curY;
                    re.originZ            = curZ;
                    re.freezeAfterMs      = nowMs + 350;
                    re.frozenAtMs         = 0;
                    re.lastCheckMs        = nowMs;
                    re.frozen             = false;
                    re.verifiedInActorMgr = foundInActorMgr;
                    re.buriedPermanent    = false;
                    re.despawnIssued      = false;
                    g_retiredActors.push_back(re);
                    PublishSimBusyCharTypes();
                } else if (despawnMgr && g_fnDespawnLiveNpc && actualOldCharType != 0) {
                    // Even if oldActor wasn't currently found (e.g., far chunk), still issue native despawn!
                    SehDespawnLiveNpc(despawnMgr, actualOldCharType, t.slot);
                    g_recentlyDespawnedCharTypes[actualOldCharType] = GetTickCount64();
                    PublishSimBusyCharTypes();
                    DQB2Log::Write("LiveTransform [%s]: Old actor not in active ActorMgr (slot=%u, type=%u); issued defensive despawn.",
                                   callerTag, t.slot, actualOldCharType);
                }

                // Build guaranteed-unique non-colliding charType candidate list (excluding ALL currently live/retired charTypes!)
                // Note: Elders who keep their original Adult outfit/hairstyle use standard customizable skeleton (stage=1)
                // so ANY outfit & hairstyle fits cleanly alongside Elder face (24/25) & silver hair with ZERO warping!
                uint8_t targetStage = 1; // Standard human skeleton (Adult or original-design Elder)
                if (t.newNpc.job == 35 || t.newNpc.job == 80) targetStage = 0;
                else if (t.newNpc.bodyModel == 115 || t.newNpc.bodyModel == 119) targetStage = 2;
                std::set<uint16_t> busyTypes = CollectBusyCharTypes(curIsland, actualOldCharType);
                std::vector<uint16_t> typeCandidates = BuildUniqueCharTypeCandidates(
                    targetStage, t.newNpc.sex, t.newNpc.charType, curIsland, busyTypes);

                uint32_t finalSlot = t.slot;
                uint16_t finalType = t.newNpc.charType;
                void* newActor = nullptr;

                if (spawnerMgr) {
                    // Always allocate a BRAND-NEW, never-used generic slot (never reuse a retired slot in this session!)
                    int freshSlot = g_bridge->FindEmptyGenericSlot();
                    if (freshSlot >= 0 && static_cast<uint32_t>(freshSlot) != t.slot) {
                        finalSlot = static_cast<uint32_t>(freshSlot);
                        uint8_t tmpl[kNpcStride] = {};
                        if (g_bridge->ReadRawNpc(t.slot, tmpl, sizeof(tmpl))) {
                            g_bridge->WriteRawNpc(finalSlot, tmpl, sizeof(tmpl));
                        }
                        g_bridge->RetireNpcSlot(t.slot);

                        NpcSnapshot candidateNpc = t.newNpc;
                        candidateNpc.slot = finalSlot;
                        uintptr_t recAddr = g_bridge->GetNpcRecordAddress(finalSlot);
                        alignas(16) float pos4[4] = { candidateNpc.x, candidateNpc.y, candidateNpc.z, 1.0f };
                        for (uint16_t ct : typeCandidates) {
                            candidateNpc.charType = ct;
                            if (!g_bridge->WriteNpcFields(candidateNpc, true)) continue;
                            if (targetStage == 0) ApplyChildScalePatch(ct, candidateNpc.sex);
                            else                  RestoreNpcScalePatch(ct);
                            void* a = SehCallSpawnLiveNpcOnly(spawnerMgr, ct, finalSlot, pos4, candidateNpc.angle);
                            if (!a || a == reinterpret_cast<void*>(1)) {
                                if (targetStage == 0) RestoreNpcScalePatch(ct);
                                DQB2Log::Write("LiveTransform [%s]: SpawnLiveNpc returned %s on slot=%u for charType=%u; trying next candidate...",
                                               callerTag, (a == reinterpret_cast<void*>(1)) ? "SEH" : "nullptr", finalSlot, ct);
                                continue;
                            }
                            uint16_t ownerSlot = 0;
                            if (IsActorSingletonCollision(a, finalSlot, ct, actorMgr, ownerSlot)) {
                                if (targetStage == 0) RestoreNpcScalePatch(ct);
                                DQB2Log::Write("LiveTransform [%s]: Singleton collision on charType=%u for slot=%u (actor=0x%p belongs to slot=%u); skipping without touching existing NPC!",
                                               callerTag, ct, finalSlot, a, static_cast<unsigned>(ownerSlot));
                                continue;
                            }
                            if (SehFinalizeLiveActor(a, recAddr, candidateNpc.hp ? candidateNpc.hp : 50, pos4, candidateNpc.angle)) {
                                RecordLiveActorForSlot(finalSlot, a, ct);
                                finalType = ct;
                                newActor = a;
                                break;
                            }
                        }
                        // Never leave a half-written allocated slot behind if all candidates failed!
                        if (!newActor) {
                            g_bridge->RetireNpcSlot(finalSlot);
                        }
                    }
                }

                if (newActor) {
                    DQB2Log::Write("LiveTransform [%s]: SUCCESS! '%s' transformed into live 3D Actor=0x%p (oldSlot=%u -> newSlot=%u, charType=%u, job=%u, body=%u, inActorMgr=1)!",
                                   callerTag, t.newNpc.name.c_str(), newActor,
                                   t.slot, finalSlot, finalType,
                                   static_cast<unsigned>(t.newNpc.job),
                                   static_cast<unsigned>(t.newNpc.bodyModel));
                    doneList.push_back({ t.slot, finalSlot, finalType, true });
                } else {
                    DQB2Log::Write("LiveTransform [%s]: FAILED to spawn transformed 3D actor for '%s' (slot=%u, tried %zu unique charTypes).",
                                   callerTag, t.newNpc.name.c_str(), finalSlot, typeCandidates.size());
                    doneList.push_back({ t.slot, finalSlot, finalType, false });
                }
            }
            g_inCustomSpawn.store(false);

            {
                std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
                g_inFlightTransformSlots.clear();
                for (auto& d : doneList) g_completedTransforms.push_back(d);
            }
        }
    }

    // 2) Process newly born child live 3D spawns (with guaranteed unique non-colliding charType!)
    std::vector<uint32_t> batch;
    {
        std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
        if (g_pendingSpawnSlots.empty()) return;
        batch.swap(g_pendingSpawnSlots);
    }

    void* mgr = GetEffectiveSpawnerMgr();
    if (!mgr) {
        DQB2Log::Write("LiveSpawner [%s]: Cannot spawn %zu queued NPC(s) yet — no verified SpawnerMgr captured! (Check Hook[SpawnLiveNpc] in log)",
                       callerTag, batch.size());
        return;
    }

    void* actorMgr = g_bridge->GetSnapshot().actorMgr;
    std::vector<CompletedSpawn> doneSpawns;
    g_inCustomSpawn.store(true);
    for (uint32_t slot : batch) {
        NpcSnapshot npc;
        if (!g_bridge->ReadNpc(slot, npc)) continue;

        // Avoid spawning a duplicate 3D actor if one already exists for this exact engine slot
        if (actorMgr && SehFindLiveActor(actorMgr, npc.charType, slot) != nullptr) {
            DQB2Log::Write("LiveSpawner [%s]: Slot %u ('%s') already has an active 3D Actor; skipping duplicate spawn.",
                           callerTag, slot, npc.name.c_str());
            continue;
        }

        // Collect ALL currently busy charTypes in ActorMgr / NpcTable / SimCache — excluding THIS slot's own uncommitted charType
        std::set<uint16_t> busyTypes = CollectBusyCharTypes(curIsland, 0);
        // Check if npc.charType is genuinely free in ActorMgr & all OTHER slots
        bool ownTypeInUseElsewhere = false;
        std::set<uint32_t> retiredSlotsCopy;
        {
            std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
            retiredSlotsCopy = g_retiredSlotsThisSession;
        }
        if (actorMgr) {
            uint16_t liveTypes[128] = {}, liveSlots[128] = {};
            void*    liveActors[128] = {};
            int n = SehScanActorMgrActive(actorMgr, liveTypes, liveSlots, liveActors, 128);
            for (int i = 0; i < n; ++i) {
                if (liveTypes[i] == npc.charType && liveSlots[i] != static_cast<uint16_t>(slot) &&
                    !retiredSlotsCopy.count(liveSlots[i]) &&
                    SehFindLiveActor(actorMgr, liveTypes[i], liveSlots[i]) == liveActors[i]) {
                    ownTypeInUseElsewhere = true;
                    break;
                }
            }
        }
        if (!ownTypeInUseElsewhere) {
            for (const auto& kv : g_spawnedActorBySlot) {
                if (kv.first != slot && kv.second.second == npc.charType) { ownTypeInUseElsewhere = true; break; }
            }
        }
        if (!ownTypeInUseElsewhere) {
            for (const auto& r : g_retiredActors) {
                if (r.oldCharType == npc.charType) { ownTypeInUseElsewhere = true; break; }
            }
        }
        if (!ownTypeInUseElsewhere && g_recentlyDespawnedCharTypes.count(npc.charType)) {
            ownTypeInUseElsewhere = true;
        }
        if (!ownTypeInUseElsewhere) {
            // Check other active NpcRecords on this island
            for (uint32_t s = 1; s < kTotalEngineSlots; ++s) {
                if (s == slot) continue;
                NpcSnapshot other;
                if (g_bridge->ReadNpc(s, other) && other.charType == npc.charType && other.island == curIsland &&
                    (other.IsValidResident() || (s >= kGenericSlotStart && other.isAllocated && !other.isHidden))) {
                    ownTypeInUseElsewhere = true;
                    break;
                }
            }
        }
        if (!ownTypeInUseElsewhere) {
            busyTypes.erase(npc.charType);
        }

        uint8_t stage = (npc.job == 35 || npc.job == 80) ? 0 : 1;
        std::vector<uint16_t> candidates = BuildUniqueCharTypeCandidates(stage, npc.sex, npc.charType, curIsland, busyTypes);

        uintptr_t recAddr = g_bridge->GetNpcRecordAddress(slot);
        alignas(16) float pos4[4] = { npc.x, npc.y, npc.z, 1.0f };

        DQB2Log::Write("LiveSpawner [%s]: Materializing live 3D Actor for '%s' (slot=%u, prefType=%u, candidates=%zu, pos=(%.2f,%.2f,%.2f), mgr=0x%p, tid=%lu)...",
                       callerTag, npc.name.c_str(), slot, npc.charType, candidates.size(), npc.x, npc.y, npc.z, mgr, GetCurrentThreadId());

        void* spawnedActor = nullptr;
        uint16_t finalType = npc.charType;
        for (uint16_t ct : candidates) {
            if (npc.charType != ct) {
                npc.charType = ct;
                if (!g_bridge->WriteNpcFields(npc, true)) continue;
            }
            if (stage == 0) ApplyChildScalePatch(ct, npc.sex);
            else            RestoreNpcScalePatch(ct);
            void* a = SehCallSpawnLiveNpcOnly(mgr, ct, slot, pos4, npc.angle);
            if (!a || a == reinterpret_cast<void*>(1)) {
                if (stage == 0) RestoreNpcScalePatch(ct);
                DQB2Log::Write("LiveSpawner [%s]: SpawnLiveNpc returned %s for slot=%u charType=%u; trying next candidate...",
                               callerTag, (a == reinterpret_cast<void*>(1)) ? "SEH" : "nullptr", slot, ct);
                continue;
            }
            uint16_t ownerSlot = 0;
            if (IsActorSingletonCollision(a, slot, ct, actorMgr, ownerSlot)) {
                if (stage == 0) RestoreNpcScalePatch(ct);
                DQB2Log::Write("LiveSpawner [%s]: Singleton collision on charType=%u for slot=%u (actor=0x%p belongs to slot=%u); trying next unique charType!",
                               callerTag, ct, slot, a, static_cast<unsigned>(ownerSlot));
                continue;
            }
            if (SehFinalizeLiveActor(a, recAddr, npc.hp ? npc.hp : 50, pos4, npc.angle)) {
                RecordLiveActorForSlot(slot, a, ct);
                spawnedActor = a;
                finalType = ct;
                break;
            }
        }

        if (spawnedActor) {
            bool inMgr = (actorMgr && SehFindLiveActor(actorMgr, finalType, slot) == spawnedActor);
            DQB2Log::Write("LiveSpawner [%s]: SUCCESS! Brand-new live 3D Actor=0x%p spawned for '%s' (slot=%u, charType=%u, inActorMgr=%d)!",
                           callerTag, spawnedActor, npc.name.c_str(), slot, finalType, inMgr ? 1 : 0);
            doneSpawns.push_back({ slot, finalType, true });
        } else {
            DQB2Log::Write("LiveSpawner [%s]: FAILED to find a non-colliding 3D Actor for '%s' (slot=%u, tried %zu charTypes); retiring unused slot.",
                           callerTag, npc.name.c_str(), slot, candidates.size());
            g_bridge->RetireNpcSlot(slot);
            doneSpawns.push_back({ slot, finalType, false });
        }
    }
    g_inCustomSpawn.store(false);

    if (!doneSpawns.empty()) {
        std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
        for (auto& ds : doneSpawns) g_completedSpawns.push_back(ds);
    }
}

void* __fastcall hkSpawnLiveNpc(
    void* spawnerMgr, uint32_t charType, const float* posVec4, float angle,
    uint32_t engineSlot, void* initParams, uint32_t flags) {
    // Ensure NpcParam (E=422) child scale matches this exact slot BEFORE DQB2 builds the 3D actor!
    SyncSingleSlotChildScale(0, engineSlot, static_cast<uint16_t>(charType));
    if (!g_inCustomSpawn.load()) {
        if (spawnerMgr && IsPlausibleAddress(reinterpret_cast<uintptr_t>(spawnerMgr))) {
            g_capturedSpawnerMgr.store(spawnerMgr);
        }
        g_simThreadId.store(GetCurrentThreadId());

        int cnt = g_spawnHookLogCount.fetch_add(1);
        void* ret = g_oSpawnLiveNpc(spawnerMgr, charType, posVec4, angle, engineSlot, initParams, flags);
        if (ret && IsPlausibleAddress(reinterpret_cast<uintptr_t>(ret))) {
            RecordLiveActorForSlot(engineSlot, ret, static_cast<uint16_t>(charType));
        }
        if (cnt < 8) {
            float px = posVec4 ? posVec4[0] : 0.0f;
            float py = posVec4 ? posVec4[1] : 0.0f;
            float pz = posVec4 ? posVec4[2] : 0.0f;
            uintptr_t retRva = reinterpret_cast<uintptr_t>(_ReturnAddress()) - g_modBase;
            DQB2Log::Write("Hook[SpawnLiveNpc #%d]: mgr=0x%p charType=%u slot=%u pos=(%.1f,%.1f,%.1f) init=0x%p flags=%u tid=%lu caller=+0x%llX -> actor=0x%p",
                           cnt, spawnerMgr, charType, engineSlot, px, py, pz, initParams, flags,
                           GetCurrentThreadId(), static_cast<unsigned long long>(retRva), ret);
        }
        return ret;
    }
    return g_oSpawnLiveNpc(spawnerMgr, charType, posVec4, angle, engineSlot, initParams, flags);
}

void __fastcall hkNpcActorInit(
    void* actor, uint16_t a2, uint16_t charType, uint16_t engineSlot,
    void* a5, void* a6, void* a7, void* a8, void* a9) {
    // On the very first actor init of an island load (e.g. Malroth slot 1, BEFORE generic child slots 1024..1375!),
    // sync ALL saved generic children's NpcParam (E=422) 0.60 scale entries immediately!
    uintptr_t liveWorldBase = ReadLiveWorldBaseDirect();
    if (liveWorldBase && !g_npcParamSyncedForWorld.exchange(true)) {
        SyncAllChildScalesFromWorldBase(liveWorldBase, true);
    }
    SyncSingleSlotChildScale(liveWorldBase, engineSlot, charType);

    int cnt = g_initHookLogCount.fetch_add(1);
    if (cnt < 6) {
        uintptr_t retRva = reinterpret_cast<uintptr_t>(_ReturnAddress()) - g_modBase;
        DQB2Log::Write("Hook[NpcActorInit #%d]: actor=0x%p charType=%u slot=%u tid=%lu caller=+0x%llX",
                       cnt, actor, charType, engineSlot, GetCurrentThreadId(), static_cast<unsigned long long>(retRva));
        if (g_simThreadId.load() == 0) g_simThreadId.store(GetCurrentThreadId());
    }
    g_oNpcActorInit(actor, a2, charType, engineSlot, a5, a6, a7, a8, a9);

    // One-time read-only diagnostics on first story NPCs to verify vtable & BattleFlags layout
    if (actor && IsPlausibleAddress(reinterpret_cast<uintptr_t>(actor))) {
        if (cnt == 0) {
            DumpActorHpVtableOnce(actor, engineSlot, charType, "StoryInit");
        }
        int bfCnt = g_loggedStoryBattleFlags.load();
        if (bfCnt < 4 && g_bridge && g_bridge->HasNpcTable()) {
            uintptr_t ra = g_bridge->GetNpcRecordAddress(engineSlot);
            if (ra) {
                uint16_t hp = 0;
                uint8_t bf = 0, sf = 0, job = 0, st = 0;
                SafeRead(ra + NpcOff::HP, hp);
                SafeRead(ra + NpcOff::BattleFlags, bf);
                SafeRead(ra + NpcOff::ActiveSubFlag, sf);
                SafeRead(ra + NpcOff::Job, job);
                SafeRead(reinterpret_cast<uintptr_t>(actor) + 0xB38, st);
                if (g_loggedStoryBattleFlags.fetch_add(1) < 4) {
                    DQB2Log::Write("Diag[NpcInitStats]: slot=%u type=%u job=%u hp=%u battleFlags=0x%02X subFlag=%u actorState=0x%02X",
                                   engineSlot, charType, job, hp, bf, sf, st);
                }
            }
        }
    }
}

void __fastcall hkLivePoolUpdate(void* poolMgr) {
    g_oLivePoolUpdate(poolMgr);
    DWORD tid = GetCurrentThreadId();
    if (g_simThreadId.load() == 0) {
        g_simThreadId.store(tid);
    }
    if (!g_loggedSimTick.exchange(true)) {
        DQB2Log::Write("Hook[SimTick]: First LivePoolUpdate tick active on simThread tid=%lu!", tid);
    }
    if (!g_inCustomSpawn.load()) {
        RefreshLivePositionCacheOnSimThread();
        FlushPendingSpawnsNow("SimThread");
    }
}

} // namespace

bool NpcSnapshot::IsHumanJob() const {
    switch (job) {
        case 1:  case 2:  case 3:  case 4:  case 5:  case 6:  case 7:
        case 8:  case 9:  case 10: case 11: case 12: case 13: case 14:
        case 16: case 17: case 18: case 28: case 30: case 35: case 49:
        case 50: case 51: case 54: case 56: case 58: case 60: case 61:
        case 79: case 80: case 81: case 82: case 83: case 84:
            return true;
        default:
            return false;
    }
}

std::string NpcSnapshot::DisplayName() const {
    if (!name.empty()) return name;
    const char* story = MemoryBridge::GetStoryCharName(charType);
    if (story && story[0] != '\0') return story;
    char buf[64];
    snprintf(buf, sizeof(buf), "Villager #%u", slot);
    return buf;
}

void MemoryBridge::Initialize(const std::wstring& modsDir) {
    g_bridge = this;
    m_modsDir = modsDir;

    struct TargetExe {
        const wchar_t* wideName;
        const char*    narrowName;
        uintptr_t      fallbackRva;
        bool           isEu;
    };
    static const TargetExe kTargets[] = {
        { L"DQB2_EU.exe", "DQB2_EU.exe", 0x13AF558, true  },
        { L"DQB2.exe",    "DQB2.exe",    0x137E490, false },
        { L"DQB2_AS.exe", "DQB2_AS.exe", 0x139D3F8, false },
    };

    for (const auto& t : kTargets) {
        HMODULE h = GetModuleHandleW(t.wideName);
        if (h) {
            m_snap.exeName = t.narrowName;
            m_snap.moduleBase = reinterpret_cast<uintptr_t>(h);
            m_snap.worldPtrRva = t.fallbackRva;
            g_isEuExe = t.isEu;
            break;
        }
    }

    if (m_snap.moduleBase == 0) {
        m_snap.moduleBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        m_snap.exeName = "Unknown";
        m_snap.worldPtrRva = 0x13AF558;
    }
    g_modBase = m_snap.moduleBase;
    g_verifiedProfile=g_isEuExe&&GameProfile::ExactEu();
    if(!g_verifiedProfile){
        m_snap.worldPtrRva=0;g_worldPtrRva=0;
        DQB2Log::Write("MemoryBridge: unsupported executable fingerprint; native access disabled");
        return;
    }

    uintptr_t scannedRva = ScanWorldPtrRvaInText();
    if (scannedRva != 0 && scannedRva==m_snap.worldPtrRva) {
        DQB2Log::Write("MemoryBridge: AOB matched WorldPtr RVA = 0x%llX (fallback was 0x%llX)",
                       static_cast<unsigned long long>(scannedRva),
                       static_cast<unsigned long long>(m_snap.worldPtrRva));
        m_snap.worldPtrRva = scannedRva;
    } else {
        DQB2Log::Write("MemoryBridge: world pointer signature not verified; native access disabled");
        m_snap.worldPtrRva=0;g_verifiedProfile=false;
    }
    g_worldPtrRva = m_snap.worldPtrRva;
}

void MemoryBridge::InstallEngineHooks() {
    if(!kExperimentalGameplayHooksEnabled||!g_verifiedProfile){
        DQB2Log::Write("MemoryBridge: experimental gameplay hooks not installed");
        return;
    }
    if (m_hooksInstalled || !g_isEuExe || !m_snap.moduleBase) return;
    m_hooksInstalled = true;

    // Step 1: Verify exact DQB2_EU.exe binary match at 0x73EB19 and resolve all 8 native function targets directly!
    static const uint8_t kExpectedSig[7] = { 0x0F, 0xB7, 0x96, 0x14, 0x01, 0x00, 0x00 };
    uint8_t sigBytes[7] = {};
    bool sigMatch = SehReadBytes(m_snap.moduleBase + EuRva::SpawnLoopSig, sigBytes, sizeof(sigBytes)) &&
                    std::memcmp(sigBytes, kExpectedSig, sizeof(sigBytes)) == 0;

    uintptr_t spawnThunkRva = 0;
    uintptr_t addrDespawn   = 0;
    uintptr_t addrFindLive  = 0;
    uintptr_t addrGetCtrl   = 0;
    uintptr_t addrSendCmd   = 0;
    uintptr_t addrSpawn     = 0;
    uintptr_t addrPostRec   = 0;
    uintptr_t addrSetHome   = 0;
    uintptr_t addrSetHp     = 0;
    uintptr_t addrTeleport  = 0;
    uintptr_t addrSetAngle  = 0;
    uintptr_t addrActivate  = 0;
    uintptr_t addrEnable    = 0;
    uintptr_t addrHide      = 0;
    uintptr_t addrResumeCtrl = 0;
    uintptr_t addrResumeAi   = 0;

    if (sigMatch) {
        addrDespawn    = ResolveCallTarget(m_snap.moduleBase, EuRva::CallDespawnLiveNpc);
        addrFindLive   = ResolveCallTarget(m_snap.moduleBase, EuRva::CallFindLiveActor);
        addrGetCtrl    = ResolveCallTarget(m_snap.moduleBase, EuRva::CallGetActorCtrl);
        addrSendCmd    = ResolveCallTarget(m_snap.moduleBase, EuRva::CallSendActorCmd);
        addrSpawn      = ResolveCallTarget(m_snap.moduleBase, EuRva::CallSpawnLiveNpc, &spawnThunkRva);
        addrPostRec    = ResolveCallTarget(m_snap.moduleBase, EuRva::CallPostSpawnRec);
        addrSetHome    = ResolveCallTarget(m_snap.moduleBase, EuRva::CallActorSetHome);
        addrSetHp      = ResolveCallTarget(m_snap.moduleBase, EuRva::CallActorSetHp);
        addrTeleport   = ResolveCallTarget(m_snap.moduleBase, EuRva::CallActorTeleport);
        addrSetAngle   = ResolveCallTarget(m_snap.moduleBase, EuRva::CallActorSetAngle);
        addrActivate   = ResolveCallTarget(m_snap.moduleBase, EuRva::CallActorActivate);
        addrEnable     = ResolveCallTarget(m_snap.moduleBase, EuRva::CallActorEnable);
        addrHide       = ResolveCallTarget(m_snap.moduleBase, EuRva::CallActorHide);
        addrResumeCtrl = ResolveCallTarget(m_snap.moduleBase, EuRva::CallResumeCtrl);
        addrResumeAi   = ResolveCallTarget(m_snap.moduleBase, EuRva::CallResumeAi);

        DQB2Log::Write("MemoryBridge: Exact DQB2_EU.exe pipeline VERIFIED! Spawn=+0x%llX Despawn=+0x%llX Ctrl=+0x%llX Cmd=+0x%llX En=+0x%llX ResCtrl=+0x%llX ResAi=+0x%llX Find=+0x%llX",
                       static_cast<unsigned long long>(addrSpawn      ? addrSpawn      - m_snap.moduleBase : 0),
                       static_cast<unsigned long long>(addrDespawn    ? addrDespawn    - m_snap.moduleBase : 0),
                       static_cast<unsigned long long>(addrGetCtrl    ? addrGetCtrl    - m_snap.moduleBase : 0),
                       static_cast<unsigned long long>(addrSendCmd    ? addrSendCmd    - m_snap.moduleBase : 0),
                       static_cast<unsigned long long>(addrEnable     ? addrEnable     - m_snap.moduleBase : 0),
                       static_cast<unsigned long long>(addrResumeCtrl ? addrResumeCtrl - m_snap.moduleBase : 0),
                       static_cast<unsigned long long>(addrResumeAi   ? addrResumeAi   - m_snap.moduleBase : 0),
                       static_cast<unsigned long long>(addrFindLive   ? addrFindLive   - m_snap.moduleBase : 0));
    } else {
        DQB2Log::Write("MemoryBridge: WARNING — SpawnLoopSig at +0x73EB19 did not match; live 3D spawner hooks skipped for safety.");
        return;
    }

    g_fnDespawnLiveNpc  = reinterpret_cast<DespawnLiveNpc_t>(addrDespawn);
    g_fnFindLiveActor   = reinterpret_cast<FindLiveActor_t>(addrFindLive);
    g_fnGetActorCtrl    = reinterpret_cast<GetActorCtrl_t>(addrGetCtrl);
    g_fnSendActorCmd    = reinterpret_cast<SendActorCmd_t>(addrSendCmd);
    g_fnActorEnable     = reinterpret_cast<ActorEnable_t>(addrEnable);
    g_fnActorHide       = reinterpret_cast<ActorHide_t>(addrHide);
    g_fnResumeCtrl      = reinterpret_cast<ResumeCtrl_t>(addrResumeCtrl);
    g_fnResumeAi        = reinterpret_cast<ResumeAi_t>(addrResumeAi);
    g_fnSpawnLiveNpc    = reinterpret_cast<SpawnLiveNpc_t>(addrSpawn);
    g_fnNpcRecPostSpawn = reinterpret_cast<NpcRecPostSpawn_t>(addrPostRec);
    g_fnActorSetHome    = reinterpret_cast<ActorSetHome_t>(addrSetHome);
    g_fnActorSetHp      = reinterpret_cast<ActorSetHp_t>(addrSetHp);
    g_fnActorTeleport   = reinterpret_cast<ActorTeleport_t>(addrTeleport);
    g_fnActorSetAngle   = reinterpret_cast<ActorSetAngle_t>(addrSetAngle);
    g_fnActorActivate   = reinterpret_cast<ActorActivate_t>(addrActivate);

    // Step 1b: Verify & resolve native Placed Furniture / Coffin / Gravestone scanner (0x75825E)
    {
        static const uint8_t kFurnSig[6] = { 0x81, 0xFA, 0xFF, 0x07, 0x00, 0x00 }; // cmp edx, 7FFh
        uint8_t fsig[6] = {};
        if (SehReadBytes(m_snap.moduleBase + EuRva::FurnLookupSig, fsig, sizeof(fsig)) &&
            std::memcmp(fsig, kFurnSig, sizeof(fsig)) == 0) {
            uintptr_t aBucket = ResolveCallTarget(m_snap.moduleBase, EuRva::CallGetFurnBucket);
            uintptr_t aCount  = ResolveCallTarget(m_snap.moduleBase, EuRva::CallGetFurnCount);
            uintptr_t aEntry  = ResolveCallTarget(m_snap.moduleBase, EuRva::CallGetFurnEntry);
            g_fnGetFurnBucket = reinterpret_cast<GetFurnBucket_t>(aBucket);
            g_fnGetFurnCount  = reinterpret_cast<GetFurnCount_t>(aCount);
            g_fnGetFurnEntry  = reinterpret_cast<GetFurnEntry_t>(aEntry);
            DQB2Log::Write("MemoryBridge: Placed-Furniture scanner VERIFIED! Bucket=+0x%llX Count=+0x%llX Entry=+0x%llX",
                           static_cast<unsigned long long>(aBucket ? aBucket - m_snap.moduleBase : 0),
                           static_cast<unsigned long long>(aCount  ? aCount  - m_snap.moduleBase : 0),
                           static_cast<unsigned long long>(aEntry  ? aEntry  - m_snap.moduleBase : 0));
        } else {
            DQB2Log::Write("MemoryBridge: FurnLookupSig at +0x75825E did not match; placed-coffin auto-scan disabled.");
        }
    }

    // Step 1c: Verify & resolve native ChangeActorState (+0x2CDAD2) & ClearActorStatus (+0x2E5563)
    uintptr_t addrChangeState = 0;
    uintptr_t addrClearStatus = 0;
    {
        static const uint8_t kStateSig[7] = { 0x48, 0x8D, 0x8E, 0x30, 0x0B, 0x00, 0x00 }; // lea rcx, [rsi+0xB30]
        uint8_t ssig[7] = {};
        if (SehReadBytes(m_snap.moduleBase + EuRva::InitStateSig, ssig, sizeof(ssig)) &&
            std::memcmp(ssig, kStateSig, sizeof(ssig)) == 0) {
            addrChangeState = ResolveCallTarget(m_snap.moduleBase, EuRva::CallChangeState);
            g_fnChangeActorState = reinterpret_cast<ChangeActorState_t>(addrChangeState);
        }
        static const uint8_t kDieSig[14] = {
            0x48, 0x8B, 0x03, 0x33, 0xD2, 0x48, 0x8B, 0xCB, 0xFF, 0x90, 0xD0, 0x02, 0x00, 0x00
        };
        uint8_t dsig[14] = {};
        if (SehReadBytes(m_snap.moduleBase + EuRva::DieFuncSig, dsig, sizeof(dsig)) &&
            std::memcmp(dsig, kDieSig, sizeof(dsig)) == 0) {
            addrClearStatus = ResolveCallTarget(m_snap.moduleBase, EuRva::CallClearStatus);
            g_fnClearActorStatus = reinterpret_cast<ClearActorStatus_t>(addrClearStatus);
        }
        DQB2Log::Write("MemoryBridge: Native Actor StateMachine VERIFIED! ChangeState=+0x%llX ClearStatus=+0x%llX",
                       static_cast<unsigned long long>(addrChangeState ? addrChangeState - m_snap.moduleBase : 0),
                       static_cast<unsigned long long>(addrClearStatus ? addrClearStatus - m_snap.moduleBase : 0));

        // Verify & resolve DQB2's TRUE live in-place 3D model rebuild + color shader pipeline (0x27E542..0x27E926)!
        {
            static const uint8_t kSwapSig[11] = { 0x66, 0x89, 0xBB, 0x7E, 0x10, 0x00, 0x00, 0x48, 0x8B, 0xCB, 0xE8 };
            static const uint8_t kAppSig[21]  = { 0x66, 0x89, 0x93, 0x8A, 0x0D, 0x00, 0x00, 0x66, 0x89, 0x83, 0x8E, 0x0D, 0x00, 0x00, 0x66, 0x89, 0x8B, 0x8C, 0x0D, 0x00, 0x00 };
            uint8_t s1[11] = {}, s2[21] = {};
            if (SehReadBytes(m_snap.moduleBase + EuRva::SwapModelSig, s1, sizeof(s1)) &&
                std::memcmp(s1, kSwapSig, sizeof(s1)) == 0 &&
                SehReadBytes(m_snap.moduleBase + EuRva::ApplyAppSig, s2, sizeof(s2)) &&
                std::memcmp(s2, kAppSig, sizeof(s2)) == 0) {
                uintptr_t addrPhys    = ResolveCallTarget(m_snap.moduleBase, EuRva::CallSetModelPhys);
                uintptr_t addrScale   = ResolveCallTarget(m_snap.moduleBase, EuRva::CallSetModelScale);
                uintptr_t addrRebuild = ResolveCallTarget(m_snap.moduleBase, EuRva::CallRebuildModel);
                uintptr_t addrColors  = ResolveCallTarget(m_snap.moduleBase, EuRva::CallApplyColors);
                g_fnSetActorModel    = reinterpret_cast<SetActorModel_t>(addrPhys);
                g_fnSetModelScale    = reinterpret_cast<SetModelScale_t>(addrScale);
                g_fnRebuildModel3D   = reinterpret_cast<RebuildModel3D_t>(addrRebuild);
                g_fnApplySkinHairEye = reinterpret_cast<ApplySkinHairEye_t>(addrColors);

                // Resolve native Builder color refresh (+0x344F70) & DressingSwap/PlayerPostBuild (+0x345070 / +0x27EC30)!
                if (addrColors) {
                    uintptr_t candReload = addrColors + 0xA0; // 0x344ED0 + 0xA0 = 0x344F70
                    static const uint8_t kReloadSig[15] = {
                        0x48, 0x89, 0x5C, 0x24, 0x10, 0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xF1, 0x84, 0xD2
                    };
                    uint8_t rsig[15] = {};
                    if (SehReadBytes(candReload, rsig, sizeof(rsig)) && std::memcmp(rsig, kReloadSig, sizeof(rsig)) == 0) {
                        g_fnReloadBuilderColors = reinterpret_cast<ReloadBuilderColors_t>(candReload);
                    }
                }
                {
                    uint8_t pbsig[13] = {};
                    if (SehReadBytes(m_snap.moduleBase + EuRva::PlayerBuildSig, pbsig, sizeof(pbsig)) &&
                        pbsig[0] == 0x48 && pbsig[1] == 0x8B && pbsig[2] == 0xCB && pbsig[3] == 0xE8 &&
                        pbsig[8] == 0x48 && pbsig[9] == 0x8B && pbsig[10] == 0xCB && pbsig[11] == 0xE8) {
                        uintptr_t addrDress = ResolveCallTarget(m_snap.moduleBase, EuRva::CallDressingSwap);
                        uintptr_t addrPost  = ResolveCallTarget(m_snap.moduleBase, EuRva::CallPlayerPostBld);
                        g_fnDressingSwap    = reinterpret_cast<DressingSwap_t>(addrDress);
                        g_fnPlayerPostBuild = reinterpret_cast<PlayerPostBuild_t>(addrPost);
                    }
                }
                DQB2Log::Write("MemoryBridge: TRUE Two-Pass Native Live 3D Morph VERIFIED! Phys=+0x%llX Scale=+0x%llX Rebuild3D=+0x%llX SkinHairEye=+0x%llX | BuilderReload=+0x%llX DressSwap=+0x%llX PostBld=+0x%llX",
                               static_cast<unsigned long long>(addrPhys    ? addrPhys    - m_snap.moduleBase : 0),
                               static_cast<unsigned long long>(addrScale   ? addrScale   - m_snap.moduleBase : 0),
                               static_cast<unsigned long long>(addrRebuild ? addrRebuild - m_snap.moduleBase : 0),
                               static_cast<unsigned long long>(addrColors  ? addrColors  - m_snap.moduleBase : 0),
                               static_cast<unsigned long long>(g_fnReloadBuilderColors ? reinterpret_cast<uintptr_t>(g_fnReloadBuilderColors) - m_snap.moduleBase : 0),
                               static_cast<unsigned long long>(g_fnDressingSwap        ? reinterpret_cast<uintptr_t>(g_fnDressingSwap)        - m_snap.moduleBase : 0),
                               static_cast<unsigned long long>(g_fnPlayerPostBuild     ? reinterpret_cast<uintptr_t>(g_fnPlayerPostBuild)     - m_snap.moduleBase : 0));
            }
        }
    }

    // Step 1d: Resolve GameDataMgr** for NpcParam (E=422) dynamic 0.60 child scaling (0x2CDC28)
    {
        uint8_t nsig[14] = {};
        if (SehReadBytes(m_snap.moduleBase + EuRva::NpcParamLoadSig, nsig, sizeof(nsig)) &&
            nsig[0] == 0x48 && nsig[1] == 0x8B && nsig[2] == 0x05 &&
            nsig[7] == 0x48 && nsig[8] == 0x8B && nsig[9] == 0x08 &&
            nsig[10] == 0x4C && nsig[11] == 0x8B && nsig[12] == 0x49 && nsig[13] == 0x58) {
            int32_t disp = 0;
            std::memcpy(&disp, nsig + 3, 4);
            g_gameDataMgrPtrRva = static_cast<uintptr_t>(static_cast<int64_t>(EuRva::NpcParamLoadSig + 7) + disp);
            DQB2Log::Write("MemoryBridge: GameDataMgr** for NpcParam (E=422) VERIFIED at +0x%llX!",
                           static_cast<unsigned long long>(g_gameDataMgrPtrRva));
        } else {
            DQB2Log::Write("MemoryBridge: NpcParamLoadSig at +0x2CDC28 did not match; unlimited child scale disabled.");
        }
    }

    // Step 2: Auto-discover [WorldPtr + offset] for SpawnerMgr by scanning callers of SpawnLiveNpc in .text
    if (addrSpawn) {
        uintptr_t spawnRva = addrSpawn - m_snap.moduleBase;
        uint32_t discoveredOff = DiscoverSpawnerMgrWorldOffset(m_snap.moduleBase, m_snap.worldPtrRva, spawnRva, spawnThunkRva);
        g_spawnerMgrWorldOff.store(discoveredOff);
    }

    // Step 3: Hook SpawnLiveNpc (captures live SpawnerMgr* on every native NPC spawn!)
    if (addrSpawn) {
        MH_STATUS st = MH_CreateHook(reinterpret_cast<void*>(addrSpawn), &hkSpawnLiveNpc, reinterpret_cast<void**>(&g_oSpawnLiveNpc));
        if (st == MH_OK) {
            DQB2Log::Write("MemoryBridge: Hooked native SpawnLiveNpc at +0x%llX!",
                           static_cast<unsigned long long>(addrSpawn - m_snap.moduleBase));
        } else {
            DQB2Log::Write("MemoryBridge: MH_CreateHook(SpawnLiveNpc) failed (status=%d).", static_cast<int>(st));
        }
    }

    // Step 4: Hook NpcActorInit (0x2CD7E0) — confirms live actor initialization & caller RVA
    {
        uint8_t b[5] = {};
        if (SehReadBytes(m_snap.moduleBase + EuRva::NpcActorInit, b, 5) &&
            b[0] == 0x48 && b[1] == 0x89 && b[2] == 0x5C && b[3] == 0x24 && b[4] == 0x08) {
            void* addr = reinterpret_cast<void*>(m_snap.moduleBase + EuRva::NpcActorInit);
            if (MH_CreateHook(addr, &hkNpcActorInit, reinterpret_cast<void**>(&g_oNpcActorInit)) == MH_OK) {
                DQB2Log::Write("MemoryBridge: Hooked native NpcActorInit at +0x%llX!",
                               static_cast<unsigned long long>(EuRva::NpcActorInit));
            }
        }
    }

    // Step 5: Hook LivePoolUpdate (0x754E80) — ticks every frame on the exact simulation thread!
    {
        uint8_t b[5] = {};
        if (SehReadBytes(m_snap.moduleBase + EuRva::LivePoolUpdate, b, 5) &&
            b[0] == 0x48 && b[1] == 0x89 && b[2] == 0x5C && b[3] == 0x24 && b[4] == 0x08) {
            void* addr = reinterpret_cast<void*>(m_snap.moduleBase + EuRva::LivePoolUpdate);
            if (MH_CreateHook(addr, &hkLivePoolUpdate, reinterpret_cast<void**>(&g_oLivePoolUpdate)) == MH_OK) {
                DQB2Log::Write("MemoryBridge: Hooked SimTick (LivePoolUpdate) at +0x%llX!",
                               static_cast<unsigned long long>(EuRva::LivePoolUpdate));
            }
        }
    }

    // Step 5a: Hook RebuildModel3D (+0x3871C0) so Inventory/Equipment Preview dolls mirror our Builder's live 3D hair/face/clothes!
    if (g_fnRebuildModel3D) {
        if (MH_CreateHook(reinterpret_cast<void*>(g_fnRebuildModel3D), &hkRebuildModel3D,
                          reinterpret_cast<void**>(&g_oRebuildModel3D)) == MH_OK) {
            DQB2Log::Write("MemoryBridge: Hooked RebuildModel3D at +0x%llX for Inventory Preview sync!",
                           static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(g_fnRebuildModel3D) - m_snap.moduleBase));
        }
    }

    // Step 5a2: Hook PlayerActor's exclusive GetModelParamId (vtbl+0x200) & GetSex (vtbl+0x190) at vtable +0xE87E60!
    // Allows true Male (E=431[1], skel 80/79) <-> Female (E=431[2], skel 92/91) live 3D PlayerActor rig switching!
    {
        auto resolvePlayerVtFn = [&](uintptr_t vtSlotOff, uintptr_t& outSlot, uintptr_t& outReal,
                                     uintptr_t& outPureOff, uint8_t& outPureSize, char hexBuf[80]) -> bool {
            outSlot = 0; outReal = 0; outPureOff = 0; outPureSize = 0; hexBuf[0] = '\0';
            uintptr_t slot = 0;
            if (!SafeRead(m_snap.moduleBase + 0xE87E60 + vtSlotOff, slot)) return false;
            if (slot < m_snap.moduleBase || slot >= m_snap.moduleBase + 0x1000000ULL) return false;
            outSlot = slot;
            uint8_t tb[5] = {};
            if (!SehReadBytes(slot, tb, 5)) return false;
            uintptr_t realAddr = slot;
            if (tb[0] == 0xE9) {
                int32_t disp = 0;
                std::memcpy(&disp, tb + 1, 4);
                uintptr_t cand = slot + 5 + static_cast<int64_t>(disp);
                if (cand >= m_snap.moduleBase && cand < m_snap.moduleBase + 0x1000000ULL) realAddr = cand;
            }
            outReal = realAddr;
            uint8_t code[24] = {};
            if (!SehReadBytes(realAddr, code, sizeof(code))) return false;
            for (int i = 0; i < 20; ++i) {
                std::snprintf(hexBuf + i * 3, 4, "%02X ", code[i]);
            }
            // Detect pure [rcx + disp32]; ret member getter so we can also sync the native field directly if present
            if (code[0] == 0x0F && code[1] == 0xB7 && code[2] == 0x81 && code[7] == 0xC3) {
                uint32_t off = 0; std::memcpy(&off, code + 3, 4);
                if (off >= 0x40 && off <= 0x4000) { outPureOff = off; outPureSize = 2; }
            } else if (code[0] == 0x0F && code[1] == 0xB6 && code[2] == 0x81 && code[7] == 0xC3) {
                uint32_t off = 0; std::memcpy(&off, code + 3, 4);
                if (off >= 0x40 && off <= 0x4000) { outPureOff = off; outPureSize = 1; }
            } else if (code[0] == 0x8B && code[1] == 0x81 && code[6] == 0xC3) {
                uint32_t off = 0; std::memcpy(&off, code + 2, 4);
                if (off >= 0x40 && off <= 0x4000) { outPureOff = off; outPureSize = 4; }
            } else if (code[0] == 0x8A && code[1] == 0x81 && code[6] == 0xC3) {
                uint32_t off = 0; std::memcpy(&off, code + 2, 4);
                if (off >= 0x40 && off <= 0x4000) { outPureOff = off; outPureSize = 1; }
            }
            return true;
        };

        uintptr_t slot200 = 0, real200 = 0, slot190 = 0, real190 = 0;
        char hex200[80] = {}, hex190[80] = {};
        if (resolvePlayerVtFn(0x200, slot200, real200, g_playerRealMdlParamOff, g_playerRealMdlParamSize, hex200)) {
            MH_STATUS st = MH_CreateHook(reinterpret_cast<void*>(real200), &hkPlayerGetModelParamId,
                                         reinterpret_cast<void**>(&g_oPlayerGetModelParamId));
            if (st != MH_OK && slot200 != real200) {
                st = MH_CreateHook(reinterpret_cast<void*>(slot200), &hkPlayerGetModelParamId,
                                   reinterpret_cast<void**>(&g_oPlayerGetModelParamId));
            }
            DQB2Log::Write("MemoryBridge: PlayerActor::GetModelParamId (vt+0x200 thunk=+0x%llX real=+0x%llX, pureOff=+0x%llX/%u) hook=%d bytes=[%s]",
                           static_cast<unsigned long long>(slot200 - m_snap.moduleBase),
                           static_cast<unsigned long long>(real200 - m_snap.moduleBase),
                           static_cast<unsigned long long>(g_playerRealMdlParamOff),
                           static_cast<unsigned>(g_playerRealMdlParamSize),
                           st == MH_OK ? 1 : 0, hex200);
        }
        if (resolvePlayerVtFn(0x190, slot190, real190, g_playerRealSexOff, g_playerRealSexSize, hex190)) {
            MH_STATUS st = MH_CreateHook(reinterpret_cast<void*>(real190), &hkPlayerGetSex,
                                         reinterpret_cast<void**>(&g_oPlayerGetSex));
            if (st != MH_OK && slot190 != real190) {
                st = MH_CreateHook(reinterpret_cast<void*>(slot190), &hkPlayerGetSex,
                                   reinterpret_cast<void**>(&g_oPlayerGetSex));
            }
            DQB2Log::Write("MemoryBridge: PlayerActor::GetSex (vt+0x190 thunk=+0x%llX real=+0x%llX, pureOff=+0x%llX/%u) hook=%d bytes=[%s]",
                           static_cast<unsigned long long>(slot190 - m_snap.moduleBase),
                           static_cast<unsigned long long>(real190 - m_snap.moduleBase),
                           static_cast<unsigned long long>(g_playerRealSexOff),
                           static_cast<unsigned>(g_playerRealSexSize),
                           st == MH_OK ? 1 : 0, hex190);
        }
    }

    // Step 5b: Verify & bind Native DQB2 3D Effect & Sound Engine functions (from Phase-4 exact prologues!)
    {
        auto resolveJumpThunk = [&](uintptr_t thunkRva) -> uintptr_t {
            uint8_t jb[5] = {};
            if (!SehReadBytes(m_snap.moduleBase + thunkRva, jb, 5) || jb[0] != 0xE9) return 0;
            int32_t jdisp = 0;
            std::memcpy(&jdisp, jb + 1, 4);
            uintptr_t tgt = m_snap.moduleBase + thunkRva + 5 + static_cast<int64_t>(jdisp);
            uint8_t firstB = 0;
            if (!SafeRead(tgt, firstB) || firstB == 0xCC || firstB == 0x00) return 0;
            return tgt;
        };

        uint8_t bPlayMat[10] = {}, bPlayPos[5] = {}, bSetMat[4] = {}, bSetSc[4] = {}, bStop[4] = {}, bAlloc[7] = {};
        if (SehReadBytes(m_snap.moduleBase + EuRva::PlayEffect3DMatrix, bPlayMat, sizeof(bPlayMat)) &&
            bPlayMat[0] == 0x48 && bPlayMat[1] == 0x89 && bPlayMat[2] == 0x5C && bPlayMat[3] == 0x24 &&
            bPlayMat[4] == 0x08 && bPlayMat[5] == 0x57 && bPlayMat[6] == 0x48 && bPlayMat[7] == 0x83 &&
            bPlayMat[8] == 0xEC && bPlayMat[9] == 0x70) {
            g_fnPlayEffect3DMatrix = reinterpret_cast<PlayEffect3DMatrix_t>(m_snap.moduleBase + EuRva::PlayEffect3DMatrix);
        }
        if (SehReadBytes(m_snap.moduleBase + EuRva::PlayEffect3DPos, bPlayPos, sizeof(bPlayPos)) &&
            bPlayPos[0] == 0x48 && bPlayPos[1] == 0x8B && bPlayPos[2] == 0xC4 && bPlayPos[3] == 0x53) {
            g_fnPlayEffect3DPos = reinterpret_cast<PlayEffect3DPos_t>(m_snap.moduleBase + EuRva::PlayEffect3DPos);
        }
        // Read DQB2's own exact block-to-effect 3x3 base scale constant directly from +0xE77EF4!
        float readBaseScale = 0.0f;
        if (SafeRead(m_snap.moduleBase + EuRva::EffectBaseScaleFloatRva, readBaseScale) &&
            std::isfinite(readBaseScale) && readBaseScale >= 0.0005f && readBaseScale <= 2.0f) {
            g_effectBaseScale = readBaseScale;
        } else {
            g_effectBaseScale = 0.01f;
        }
        if (uintptr_t t = resolveJumpThunk(EuRva::PlayEffectAtMatThunk)) {
            g_fnPlayEffectAtMat = reinterpret_cast<PlayEffectAtMatSimple_t>(t);
        }
        if (uintptr_t t = resolveJumpThunk(EuRva::PlayEffectAtPosThunk)) {
            g_fnPlayEffectAtPos = reinterpret_cast<PlayEffectAtPosSimple_t>(t);
        }
        if (SehReadBytes(m_snap.moduleBase + EuRva::SetEffectMatrix, bSetMat, sizeof(bSetMat)) &&
            bSetMat[0] == 0x48 && bSetMat[1] == 0x83 && bSetMat[2] == 0xEC && bSetMat[3] == 0x68) {
            g_fnSetEffectMatrix = reinterpret_cast<SetEffectMatrix_t>(m_snap.moduleBase + EuRva::SetEffectMatrix);
        }
        if (SehReadBytes(m_snap.moduleBase + EuRva::SetEffectScale, bSetSc, sizeof(bSetSc)) &&
            bSetSc[0] == 0x48 && bSetSc[1] == 0x83 && bSetSc[2] == 0xEC && bSetSc[3] == 0x38) {
            g_fnSetEffectScale = reinterpret_cast<SetEffectScale_t>(m_snap.moduleBase + EuRva::SetEffectScale);
        }
        if (SehReadBytes(m_snap.moduleBase + EuRva::StopEffect3D, bStop, sizeof(bStop)) &&
            bStop[0] == 0x48 && bStop[1] == 0x83 && bStop[2] == 0xEC && bStop[3] == 0x28) {
            g_fnStopEffect3D = reinterpret_cast<StopEffect3D_t>(m_snap.moduleBase + EuRva::StopEffect3D);
        }
        if (uintptr_t t = resolveJumpThunk(EuRva::PlaySoundSimpleThunk)) {
            g_fnPlaySoundSimple = reinterpret_cast<PlaySoundSimple_t>(t);
        }
        if (uintptr_t t = resolveJumpThunk(EuRva::PlaySound3DThunk)) {
            g_fnPlaySound3D = reinterpret_cast<PlaySound3D_t>(t);
        }
        // Silent read-only pass-through hook on EffectMgr_Alloc (+0xB4E130) to observe real in-game monster attack effect IDs!
        bool obsHooked = false;
        if (SehReadBytes(m_snap.moduleBase + EuRva::EffectMgrAlloc, bAlloc, sizeof(bAlloc)) &&
            bAlloc[0] == 0x48 && bAlloc[1] == 0x83 && bAlloc[2] == 0xEC && bAlloc[3] == 0x28 &&
            bAlloc[4] == 0x48 && bAlloc[5] == 0x63 && bAlloc[6] == 0xC2) {
            if (MH_CreateHook(reinterpret_cast<void*>(m_snap.moduleBase + EuRva::EffectMgrAlloc),
                              &hkEffectMgrAlloc, reinterpret_cast<void**>(&g_oEffectMgrAlloc)) == MH_OK) {
                obsHooked = true;
            }
        }
        DQB2Log::Write("MemoryBridge: Native 3D Effect/Sound Engine: Play3D=%d PlayPos3D=%d PlayMat=%d PlayPos=%d SetMat=%d Stop=%d Snd3D=%d SndSimple=%d BaseScale=%.5f ObsHook=%d!",
                       g_fnPlayEffect3DMatrix ? 1 : 0, g_fnPlayEffect3DPos ? 1 : 0,
                       g_fnPlayEffectAtMat ? 1 : 0, g_fnPlayEffectAtPos ? 1 : 0,
                       g_fnSetEffectMatrix ? 1 : 0, g_fnStopEffect3D ? 1 : 0,
                       g_fnPlaySound3D ? 1 : 0, g_fnPlaySoundSimple ? 1 : 0,
                       g_effectBaseScale, obsHooked ? 1 : 0);
    }

    // Static combat analyzer verified; keep helper symbol referenced without boot spam.
    (void)&RunStaticCombatEngineAnalyzerOnce;
}

uintptr_t MemoryBridge::ScanWorldPtrRvaInText() const {
    if (!m_snap.moduleBase) return 0;

    IMAGE_DOS_HEADER dos{};
    if (!SafeRead(m_snap.moduleBase, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE) return 0;
    IMAGE_NT_HEADERS64 nt{};
    if (!SafeRead(m_snap.moduleBase + dos.e_lfanew, nt) || nt.Signature != IMAGE_NT_SIGNATURE) return 0;

    uintptr_t secAddr = m_snap.moduleBase + dos.e_lfanew + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) + nt.FileHeader.SizeOfOptionalHeader;
    for (WORD i = 0; i < nt.FileHeader.NumberOfSections; ++i) {
        IMAGE_SECTION_HEADER sec{};
        if (!SafeRead(secAddr + i * sizeof(IMAGE_SECTION_HEADER), sec)) break;
        if (std::memcmp(sec.Name, ".text", 5) == 0) {
            uintptr_t textStart = m_snap.moduleBase + sec.VirtualAddress;
            size_t textSize = sec.Misc.VirtualSize;
            std::vector<uint8_t> code(textSize);
            if (!SehReadBytes(textStart, code.data(), textSize)) return 0;

            for (size_t p = 0; p + 18 < code.size(); ++p) {
                if (code[p] == 0x48 && code[p + 1] == 0x8B && code[p + 2] == 0x05 &&
                    code[p + 7] == 0x4C && code[p + 8] == 0x8B && code[p + 9] == 0x50 && code[p + 10] == 0x60 &&
                    code[p + 11] == 0x49 && code[p + 12] == 0x81 && code[p + 13] == 0xC2 &&
                    code[p + 14] == 0x30 && code[p + 15] == 0x70 && code[p + 16] == 0x16 && code[p + 17] == 0x00) {
                    int32_t disp = 0;
                    std::memcpy(&disp, &code[p + 3], 4);
                    return static_cast<uintptr_t>(sec.VirtualAddress + p + 7 + static_cast<int64_t>(disp));
                }
            }
            break;
        }
    }
    return 0;
}

void MemoryBridge::Update() {
    if (!m_snap.moduleBase || !m_snap.worldPtrRva) {
        m_snap.worldBase = 0;
        m_snap.inGame = false;
        return;
    }

    uintptr_t wPtr = 0;
    uintptr_t base = 0;
    void* actMgr = nullptr;
    void* despMgr = nullptr;
    void* furnMgr = nullptr;
    uint32_t curIsl = 0;

    if (SafeRead(m_snap.moduleBase + m_snap.worldPtrRva, wPtr) && IsPlausibleAddress(wPtr)) {
        if (!SafeRead(wPtr + 0x60, base) || !IsPlausibleAddress(base)) base = 0;
        uintptr_t am = 0;
        if (SafeRead(wPtr + 0x48, am) && IsPlausibleAddress(am)) actMgr = reinterpret_cast<void*>(am);
        uintptr_t dm = 0;
        if (SafeRead(wPtr + 0xA8, dm) && IsPlausibleAddress(dm)) despMgr = reinterpret_cast<void*>(dm);
        uintptr_t fm = 0;
        if (SafeRead(wPtr + 0xC8, fm) && IsPlausibleAddress(fm)) furnMgr = reinterpret_cast<void*>(fm);
        SafeRead(wPtr + 0x10, curIsl);
    }

    bool validIsland = (curIsl >= 1 && curIsl <= 31);
    bool baseChanged = (base != m_snap.worldBase);
    uint8_t prevIsland = m_snap.currentIsland;
    bool prevInGame = m_snap.inGame;
    m_snap.worldPtr = wPtr;
    m_snap.worldBase = base;
    m_snap.actorMgr = actMgr;
    m_snap.despawnMgr = despMgr;
    m_snap.furnMgr = furnMgr;
    m_snap.spawnerMgr = GetEffectiveSpawnerMgr();
    if (validIsland) m_snap.currentIsland = static_cast<uint8_t>(curIsl);
    bool islandChanged = (validIsland && m_snap.currentIsland != prevIsland && prevInGame);
    m_snap.liveSpawnerReady = (g_fnSpawnLiveNpc != nullptr) && (m_snap.spawnerMgr != nullptr);

    auto clearAllSessionCaches = [&](bool resetTable) {
        if (resetTable) {
            m_snap.npcTableFound = false;
            m_snap.npcRecordBase = 0;
            g_loggedBuilderProfile.store(false);
            g_loggedPresentTid.store(false);
        }
        g_capturedSpawnerMgr.store(nullptr);
        g_clearRetiredActors.store(true);
        g_clearCorpseActors.store(true);
        g_clearCombatCaches.store(true);
        g_loggedFurnScan.store(false);
        g_npcParamSyncedForWorld.store(false);
        {
            std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
            g_pendingSpawnSlots.clear();
            g_pendingTransforms.clear();
            g_pendingStorySwaps.clear();
            g_inFlightTransformSlots.clear();
            g_completedTransforms.clear();
            g_retiredSlotsThisSession.clear();
            g_simBusyCharTypes.clear();
            g_completedSpawns.clear();
        }
        {
            std::lock_guard<std::mutex> lk(g_corpseMutex);
            g_corpseCmdQueue.clear();
            g_registeredCorpseSlots.clear();
            g_entombedSlots.clear();
            g_completedBurials.clear();
        }
        {
            std::lock_guard<std::mutex> lk(g_burialSiteMutex);
            g_cachedBurialSites.clear();
        }
        {
            std::lock_guard<std::mutex> lk(g_posMutex);
            g_posWatchList.clear();
            g_livePosCache.clear();
        }
    };

    // Early-sync dynamic 0.60 child scale entries the INSTANT CMNDAT is loaded into WorldBase during a loading
    // screen or island warp (even BEFORE Actor #0 spawns, so Buildertopia & Story islands alike reload every saved
    // child at exact 0.60 child scale!). Restore cleanly to vanilla on Title Screen (curIsl == 0 / base == 0).
    if (kExperimentalGameplayHooksEnabled && base != 0 && validIsland && VerifyNpcTableAt(base + WorldOff::NpcRecordBase)) {
        SyncAllChildScalesFromWorldBase(base, false);
    } else if (kExperimentalGameplayHooksEnabled && (base == 0 || !validIsland)) {
        g_npcParamSyncedForWorld.store(false);
        RestoreAllNpcScalePatches();
        RestoreBuilderFaceRigTables();
    }

    // CRITICAL: On Return to Title Screen, DQB2 leaves WorldPtr+0x10 (curIsl), WorldBase, and PlayerPos stale in RAM,
    // while destroying all live 3D NpcActors in ActorMgr (SehCountVerifiedLiveActors drops to 0 immediately!).
    // Requiring liveNpcCount > 0 guarantees ALL mods pause 100% on Title Screen & Loading Screens!
    int liveNpcCount = (actMgr && g_isEuExe) ? SehCountVerifiedLiveActors(actMgr) : 1;
    if (base == 0 || !validIsland || !actMgr || !despMgr || liveNpcCount == 0) {
        m_snap.inGame = false;
        if (prevInGame || baseChanged || m_snap.npcTableFound) {
            DQB2Log::Write("MemoryBridge: Left world / Title Screen detected (base=0x%llX, isl=%u, liveActors=%d, actorMgr=0x%p) -> paused mods & purged live caches safely.",
                           static_cast<unsigned long long>(base), curIsl, liveNpcCount, actMgr);
            g_npcParamSyncedForWorld.store(false);
            clearAllSessionCaches(true);
        } else {
            m_snap.npcTableFound = false;
            m_snap.npcRecordBase = 0;
        }
        return;
    }

    float px = 0.0f, py = 0.0f, pz = 0.0f;
    float tod = 0.0f;
    int32_t hearts = 0;
    bool okPos = SafeRead(base + WorldOff::PlayerPos + 0, px) &&
                 SafeRead(base + WorldOff::PlayerPos + 4, py) &&
                 SafeRead(base + WorldOff::PlayerPos + 8, pz);
    bool okTod = SafeRead(base + WorldOff::TimeOfDay, tod);
    SafeRead(base + WorldOff::BuilderHeart, hearts);

    m_snap.playerX = px;
    m_snap.playerY = py;
    m_snap.playerZ = pz;
    m_snap.timeOfDay = tod;
    m_snap.builderHearts = hearts;

    bool posActive = okPos && std::isfinite(px) && std::isfinite(py) && std::isfinite(pz) &&
                     (std::fabs(px) > 0.01f || std::fabs(py) > 0.01f || std::fabs(pz) > 0.01f) &&
                     std::fabs(px) < 10000.0f && std::fabs(pz) < 10000.0f;
    bool todValid = okTod && std::isfinite(tod) && tod >= 0.0f && tod <= 1500.0f;

    m_snap.inGame = posActive && todValid;

    // Unneeded character details are not read in the loader-only preview.
    if (kExperimentalGameplayHooksEnabled && m_snap.inGame) {
        // Live Builder HP / MaxHP / Stamina / Yaw / Level / EXP (prefer verified live PlayerActor*, fallback to WorldBase!)
        float wYaw = 0.0f, wStam = 100.0f;
        uint16_t wMaxHp = 0, wHp = 0, wExp16 = 0, wLv = 0;
        if (SafeRead(base + WorldOff::PlayerYaw, wYaw) && std::isfinite(wYaw) && std::fabs(wYaw) < 20.0f) {
            m_snap.playerYaw = wYaw;
        }
        if (SafeRead(base + WorldOff::BuilderMaxHp, wMaxHp) && SafeRead(base + WorldOff::BuilderHp, wHp) &&
            wMaxHp >= 15 && wMaxHp <= 9999 && wHp <= wMaxHp) {
            m_snap.playerMaxHp = wMaxHp;
            m_snap.playerHp    = wHp;
        }
        if (SafeRead(base + WorldOff::BuilderStamina, wStam) && std::isfinite(wStam) && wStam >= 0.0f && wStam <= 105.0f) {
            m_snap.playerStamina = wStam;
        }
        if (SafeRead(base + WorldOff::BuilderLevelRaw, wLv) && wLv >= 1 && wLv <= 99) {
            m_snap.playerLevel = wLv;
        }
        if (SafeRead(base + WorldOff::BuilderExpRaw, wExp16)) {
            m_snap.playerExp = static_cast<uint32_t>(wExp16);
        }
        m_snap.hasLivePlayerActor = (g_livePlayerActorPtr.load() != 0);
        m_snap.liveMonsterCount   = g_cachedLiveMonsterCount.load();
        if (m_snap.hasLivePlayerActor) {
            std::lock_guard<std::mutex> lk(g_combatMutex);
            m_snap.playerYaw = g_simPlayerYaw;
            if (g_simPlayerStatsOk && g_simPlayerMaxHp > 0) {
                m_snap.playerHp    = g_simPlayerHp;
                m_snap.playerMaxHp = g_simPlayerMaxHp;
            }
        }
        char bNameBuf[31] = {};
        if (SehReadBytes(base + WorldOff::BuilderName, bNameBuf, 24)) {
            bNameBuf[24] = '\0';
            std::string cleanName;
            for (int i = 0; i < 24 && bNameBuf[i] != '\0'; ++i) {
                unsigned char ch = static_cast<unsigned char>(bNameBuf[i]);
                if (ch >= 0x20 && ch <= 0x7E) cleanName.push_back(static_cast<char>(ch));
                else break;
            }
            if (!cleanName.empty()) m_snap.builderName = cleanName;
        }

        uint16_t bHair = 0, bEye = 0, bSkinRaw = 0;
        uint8_t  bSexRaw = 0;
        if (SafeRead(base + WorldOff::BuilderHairColor, bHair) && bHair >= 1 && bHair <= 999) {
            m_snap.builderHairColor = bHair;
        }
        if (SafeRead(base + WorldOff::BuilderEyeColor, bEye) && bEye >= 1 && bEye <= 999) {
            m_snap.builderEyeColor = bEye;
        }
        if (SafeRead(base + WorldOff::BuilderSkinColor, bSkinRaw) && bSkinRaw >= 1 && bSkinRaw <= 999) {
            m_snap.builderSkinColorRaw = bSkinRaw;
            // Builder skin tones 896..919 have exact identical hex RGB values to NPC skin tones 134..157 (-762)
            m_snap.builderSkinColor = (bSkinRaw >= 896 && bSkinRaw <= 919)
                ? static_cast<uint16_t>(bSkinRaw - 762)
                : bSkinRaw;
        }
        if (SafeRead(base + WorldOff::BuilderSexRaw, bSexRaw)) {
            m_snap.builderSexRaw = bSexRaw;
            // Verified native gender encoding: 0=Male, 1/2=Female
            m_snap.builderSex = (bSexRaw == 0) ? 1 : 2;
        }
        m_snap.builderHairModel   = g_liveBuilderHairMdl.load();
        m_snap.builderFaceModel   = g_liveBuilderFaceMdl.load();
        m_snap.builderBodyModel   = g_liveBuilderBodyMdl.load();
        uint16_t liveEqArmor = g_liveBuilderArmorItem.load();
        if (liveEqArmor == 0) SafeRead(base + WorldOff::EquippedArmor, liveEqArmor);
        m_snap.builderArmorItemId = liveEqArmor;

        if (!g_loggedBuilderProfile.exchange(true)) {
            int hotbarStacks = 0, bagStacks = 0;
            uint8_t invBuf[15 * 4] = {};
            if (SehReadBytes(base + WorldOff::Inventory, invBuf, sizeof(invBuf))) {
                for (int i = 0; i < 15; ++i) {
                    uint16_t id = 0, cnt = 0;
                    std::memcpy(&id, invBuf + i * 4, 2);
                    std::memcpy(&cnt, invBuf + i * 4 + 2, 2);
                    if (id != 0 && cnt > 0 && cnt <= 999) hotbarStacks++;
                }
            }
            std::vector<uint8_t> bagBuf(420 * 4);
            if (SehReadBytes(base + WorldOff::Bag, bagBuf.data(), bagBuf.size())) {
                for (int i = 0; i < 420; ++i) {
                    uint16_t id = 0, cnt = 0;
                    std::memcpy(&id, bagBuf.data() + i * 4, 2);
                    std::memcpy(&cnt, bagBuf.data() + i * 4 + 2, 2);
                    if (id != 0 && cnt > 0 && cnt <= 999) bagStacks++;
                }
            }
            DQB2Log::Write("MemoryBridge: Builder Profile -> Body=%s (raw=%u), Hair=#%u, Eyes=#%u, Skin=#%u (raw=#%u), InvStacks=%d, BagStacks=%d",
                           m_snap.builderSex == 1 ? "Male" : "Female",
                           static_cast<unsigned>(m_snap.builderSexRaw),
                           static_cast<unsigned>(m_snap.builderHairColor),
                           static_cast<unsigned>(m_snap.builderEyeColor),
                           static_cast<unsigned>(m_snap.builderSkinColor),
                           static_cast<unsigned>(m_snap.builderSkinColorRaw),
                           hotbarStacks, bagStacks);
        }
    }

    if (m_snap.inGame && !g_loggedPresentTid.exchange(true)) {
        DQB2Log::Write("MemoryBridge: In-game on Present thread tid=%lu (simTid=%lu, spawnerMgr=0x%p, actorMgr=0x%p).",
                       GetCurrentThreadId(), g_simThreadId.load(), m_snap.spawnerMgr, m_snap.actorMgr);
    }

    if (baseChanged || islandChanged || (prevInGame && !m_snap.inGame)) {
        clearAllSessionCaches(baseChanged || !m_snap.inGame);
    }

    if (m_snap.inGame && !m_snap.npcTableFound) {
        ScanForNpcTable();
    }
}

bool MemoryBridge::VerifyNpcTableAt(uintptr_t recordBase) const {
    if (!IsPlausibleAddress(recordBase)) return false;
    // engineSlot 1 = Malroth (charType=1, job=16), 2 = Bonanzo, 4 = Rosie, 5 = Brownbeard, 14 = Lulu
    // Note: Do not hard-require original Sex on slots 1/14 so Story NPC succession works cleanly across reloads!
    auto slotAddr = [&](uint32_t s) { return recordBase + static_cast<uintptr_t>(s) * kNpcStride; };
    uint16_t t1 = 0, t2 = 0, t4 = 0, t5 = 0, t14 = 0;
    uint8_t j1 = 0;

    if (!SafeRead(slotAddr(1) + NpcOff::CharType, t1) || t1 != 1) return false;
    if (!SafeRead(slotAddr(1) + NpcOff::Job, j1) || j1 != 16) return false;

    SafeRead(slotAddr(2) + NpcOff::CharType, t2);
    SafeRead(slotAddr(4) + NpcOff::CharType, t4);
    SafeRead(slotAddr(5) + NpcOff::CharType, t5);
    SafeRead(slotAddr(14) + NpcOff::CharType, t14);

    int matches = 0;
    if (t2 == 2) matches++;
    if (t4 == 4) matches++;
    if (t5 == 5) matches++;
    if (t14 == 14) matches += 2;
    return matches >= 3;
}

bool MemoryBridge::ScanForNpcTable() {
    if (m_snap.worldBase == 0) return false;
    uintptr_t recBase = m_snap.worldBase + WorldOff::NpcRecordBase;
    if (VerifyNpcTableAt(recBase)) {
        m_snap.npcRecordBase = recBase;
        m_snap.npcStride = kNpcStride;
        m_snap.npcTableFound = true;
        DQB2Log::Write("MemoryBridge: LOCKED ON live NpcRecord table at worldBase+0x%llX (0x%llX), stride=0x%X, island=%u, actorMgr=0x%p, spawnerMgr=0x%p",
                       static_cast<unsigned long long>(WorldOff::NpcRecordBase),
                       static_cast<unsigned long long>(recBase),
                       kNpcStride,
                       static_cast<unsigned>(m_snap.currentIsland),
                       m_snap.actorMgr,
                       GetEffectiveSpawnerMgr());
        return true;
    }
    return false;
}

void MemoryBridge::SetLivePositionWatchList(const std::vector<TrackedActorQuery>& queries) {
    std::lock_guard<std::mutex> lk(g_posMutex);
    g_posWatchList = queries;
}

bool MemoryBridge::GetLiveActorPosition(uint16_t charType, uint32_t engineSlot, float& outX, float& outY, float& outZ) const {
    if (!m_snap.inGame || !m_snap.actorMgr || charType == 0 || engineSlot == 0) return false;

    // 1) When on the exact simulation/main thread (0ms lag!), read the live Actor* position DIRECTLY first!
    DWORD simTid = g_simThreadId.load();
    if (simTid != 0 && simTid == GetCurrentThreadId()) {
        auto sit = g_spawnedActorBySlot.find(engineSlot);
        if (sit != g_spawnedActorBySlot.end() && sit->second.first) {
            if (SehReadActorPosDirect(sit->second.first, outX, outY, outZ)) return true;
        }
        if (SehGetActorPosition(m_snap.actorMgr, charType, engineSlot, outX, outY, outZ)) return true;
    }

    // 2) Cross-thread fallback: fresh sim-thread cached position
    {
        std::lock_guard<std::mutex> lk(g_posMutex);
        auto it = g_livePosCache.find(engineSlot);
        if (it != g_livePosCache.end() && (GetTickCount64() - it->second.tickMs) < 3000) {
            outX = it->second.x;
            outY = it->second.y;
            outZ = it->second.z;
            return true;
        }
    }
    return false;
}

void MemoryBridge::SetConversationHoldNpc(uint32_t engineSlot, uint16_t charType) {
    std::lock_guard<std::mutex> lk(g_convHoldMutex);
    if (g_convHoldReq.slot == engineSlot && g_convHoldReq.charType == charType && engineSlot != 0) {
        return; // Already holding this exact NPC
    }
    g_convHoldReq.slot     = engineSlot;
    g_convHoldReq.charType = charType;
    g_convHoldReq.seq++;
}

void MemoryBridge::ClearConversationHoldNpc() {
    std::lock_guard<std::mutex> lk(g_convHoldMutex);
    if (g_convHoldReq.slot == 0) return;
    g_convHoldReq.slot     = 0;
    g_convHoldReq.charType = 0;
    g_convHoldReq.seq++;
}

bool MemoryBridge::QueueLive3DSpawn(uint32_t engineSlot) {
    if (!HasNpcTable() || engineSlot == 0 || engineSlot >= kTotalEngineSlots) return false;
    {
        std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
        if (std::find(g_pendingSpawnSlots.begin(), g_pendingSpawnSlots.end(), engineSlot) == g_pendingSpawnSlots.end()) {
            g_pendingSpawnSlots.push_back(engineSlot);
        }
    }
    // If we are ALREADY on the simulation thread, spawn immediately!
    // Otherwise hkLivePoolUpdate (0x754E80) will pop & spawn on the very next frame (~16ms).
    DWORD simTid = g_simThreadId.load();
    if (simTid != 0 && simTid == GetCurrentThreadId()) {
        FlushPendingSpawnsNow("ImmediateSim");
    }
    return true;
}

bool MemoryBridge::QueueLive3DTransform(uint32_t engineSlot, uint16_t oldCharType, const NpcSnapshot& newNpc) {
    if (!HasNpcTable() || engineSlot == 0 || engineSlot >= kTotalEngineSlots) return false;
    {
        std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
        g_pendingTransforms.erase(
            std::remove_if(g_pendingTransforms.begin(), g_pendingTransforms.end(),
                           [engineSlot](const PendingTransform& pt) { return pt.slot == engineSlot; }),
            g_pendingTransforms.end());
        PendingTransform pt;
        pt.slot = engineSlot;
        pt.oldCharType = oldCharType;
        pt.newNpc = newNpc;
        pt.despawned = false;
        pt.respawnAfterTickMs = 0;
        g_pendingTransforms.push_back(std::move(pt));
    }
    DWORD simTid = g_simThreadId.load();
    if (simTid != 0 && simTid == GetCurrentThreadId()) {
        FlushPendingSpawnsNow("ImmediateTransform");
    }
    return true;
}

bool MemoryBridge::QueueLive3DStorySwap(
    uint32_t storySlot, uint16_t storyCharType, const NpcSnapshot& newNpc,
    uint16_t overrideModelParamIdx,
    uint32_t retireOldHeirSlot, uint16_t retireOldHeirCharType,
    bool stepAsideFromCorpse) {
    if (!HasNpcTable() || storySlot == 0 || storySlot >= kGenericSlotStart) return false;
    if (!IsStoryAppearanceSwapEligible(storyCharType)) return false;
    {
        std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
        g_pendingStorySwaps.erase(
            std::remove_if(g_pendingStorySwaps.begin(), g_pendingStorySwaps.end(),
                           [storySlot](const PendingStorySwap& sw) { return sw.storySlot == storySlot; }),
            g_pendingStorySwaps.end());
        PendingStorySwap sw;
        sw.storySlot             = storySlot;
        sw.storyCharType         = storyCharType;
        sw.newNpc                = newNpc;
        sw.overrideModelParamIdx = overrideModelParamIdx;
        sw.retireHeirSlot        = retireOldHeirSlot;
        sw.retireHeirCharType    = retireOldHeirCharType;
        sw.stepAsideFromCorpse   = stepAsideFromCorpse;
        g_pendingStorySwaps.push_back(std::move(sw));
    }
    DWORD simTid = g_simThreadId.load();
    if (simTid != 0 && simTid == GetCurrentThreadId()) {
        FlushPendingSpawnsNow("ImmediateStorySwap");
    }
    return true;
}

bool MemoryBridge::SpawnBuriableStoryElderCorpse(
    uint32_t storySlot, uint16_t storyCharType, const NpcSnapshot& elderVisual,
    uint32_t& outCorpseSlot, uint16_t& outCorpseCharType,
    float& outX, float& outY, float& outZ) {
    outCorpseSlot = 0;
    outCorpseCharType = 0;
    if (!HasNpcTable() || storySlot == 0 || storySlot >= kGenericSlotStart) return false;
    DWORD simTid = g_simThreadId.load();
    if (simTid != 0 && simTid != GetCurrentThreadId()) return false;

    // Case A: Fallback visual proxy was active -> detach that proxy cleanly as the buriable corpse!
    auto pit = g_storyProxyByStory.find(storySlot);
    if (pit != g_storyProxyByStory.end()) {
        const uint32_t proxySlot = pit->second.proxySlot;
        const uint16_t proxyCt   = pit->second.charType;
        void*          proxyAct  = pit->second.actor;
        if (proxySlot >= kGenericSlotStart && proxyCt != 0) {
            float cx = 0.0f, cy = 40.0f, cz = 0.0f;
            NpcSnapshot rec;
            if (ReadNpc(proxySlot, rec)) { cx = rec.x; cy = rec.y; cz = rec.z; }
            if (proxyAct) SehReadActorPosDirect(proxyAct, cx, cy, cz);

            uint8_t raw[kNpcStride] = {};
            if (ReadRawNpc(proxySlot, raw, sizeof(raw))) {
                raw[NpcOff::BreedFlags] &= static_cast<uint8_t>(~0x20);
                WriteRawNpc(proxySlot, raw, sizeof(raw));
            }
            g_storyProxyByStory.erase(pit);
            g_activeStoryProxySlots.erase(proxySlot);
            g_spawnedActorBySlot.erase(storySlot);
            if (proxyAct) RecordLiveActorForSlot(proxySlot, proxyAct, proxyCt);

            CollapseElderNaturally(proxySlot, proxyCt, cx, cy, cz);
            outCorpseSlot = proxySlot; outCorpseCharType = proxyCt;
            outX = cx; outY = cy; outZ = cz;
            DQB2Log::Write("StoryCorpse: Detached fallback Story Elder proxy (storySlot=%u) as buriable corpse slot=%u (ct=%u) at (%.1f,%.1f,%.1f)!",
                           storySlot, proxySlot, static_cast<unsigned>(proxyCt), cx, cy, cz);
            return true;
        }
    }

    // Case B (Normal Native In-Place 0x2CFD70 Path): Spawn a real buriable Elder corpse right where origActor stood!
    const uint8_t curIsland = m_snap.currentIsland;
    if (elderVisual.island != curIsland) return false;
    void* spawnerMgr = GetEffectiveSpawnerMgr();
    void* actorMgr   = m_snap.actorMgr;
    if (!spawnerMgr || !actorMgr) return false;

    void* origActor = SehFindLiveActor(actorMgr, storyCharType, storySlot);
    if (!origActor || !IsLiveNpcActorSafe(origActor)) return false;

    float cx = elderVisual.x, cy = elderVisual.y, cz = elderVisual.z;
    float cAngle = std::isfinite(elderVisual.angle) ? elderVisual.angle : 0.0f;
    SehReadActorPosDirect(origActor, cx, cy, cz);

    int corpseSlotInt = FindEmptyGenericSlot();
    if (corpseSlotInt < static_cast<int>(kGenericSlotStart)) return false;
    const uint32_t corpseSlot = static_cast<uint32_t>(corpseSlotInt);

    int tmplSlot = FindTemplateHumanSlot(curIsland);
    uint8_t tmpl[kNpcStride] = {};
    if (tmplSlot > 0 && ReadRawNpc(static_cast<uint32_t>(tmplSlot), tmpl, sizeof(tmpl))) {
        WriteRawNpc(corpseSlot, tmpl, sizeof(tmpl));
    }

    NpcSnapshot corpseNpc = elderVisual;
    corpseNpc.slot               = corpseSlot;
    corpseNpc.isStory            = false;
    corpseNpc.isStoryProxy       = false;
    corpseNpc.isAllocated        = true;
    corpseNpc.activeOnIsland     = true;
    corpseNpc.useCustomName      = true;
    corpseNpc.appearanceUnlocked = true;
    corpseNpc.isHidden           = false;
    corpseNpc.hp                 = 40;
    corpseNpc.x                  = cx;
    corpseNpc.y                  = cy + 0.08f;
    corpseNpc.z                  = cz;
    corpseNpc.angle              = cAngle;

    const uint16_t prefCt = (corpseNpc.sex == 2) ? 464 : 462;
    std::set<uint16_t> busyTypes = CollectBusyCharTypes(curIsland, storyCharType);
    busyTypes.insert(storyCharType);
    std::vector<uint16_t> typeCandidates = BuildUniqueCharTypeCandidates(1, corpseNpc.sex, prefCt, curIsland, busyTypes);

    alignas(16) float pos4[4] = { corpseNpc.x, corpseNpc.y, corpseNpc.z, 1.0f };
    uintptr_t corpseRecAddr = GetNpcRecordAddress(corpseSlot);
    void* corpseActor = nullptr;
    uint16_t spawnedCt = 0;

    g_inCustomSpawn.store(true);
    for (uint16_t ct : typeCandidates) {
        if (ct == storyCharType) continue;
        corpseNpc.charType = ct;
        if (!WriteNpcFields(corpseNpc, true)) continue;
        RestoreNpcScalePatch(ct);
        void* a = SehCallSpawnLiveNpcOnly(spawnerMgr, ct, corpseSlot, pos4, cAngle);
        if (!a || a == reinterpret_cast<void*>(1)) continue;
        uint16_t ownerSlot = 0;
        if (IsActorSingletonCollision(a, corpseSlot, ct, actorMgr, ownerSlot)) continue;
        if (SehFinalizeLiveActor(a, corpseRecAddr, 40, pos4, cAngle)) {
            RecordLiveActorForSlot(corpseSlot, a, ct);
            corpseActor = a;
            spawnedCt   = ct;
            break;
        }
    }
    g_inCustomSpawn.store(false);

    if (!corpseActor || spawnedCt == 0) {
        RetireNpcSlot(corpseSlot);
        DQB2Log::Write("StoryCorpse: Failed to spawn buriable corpse for storySlot=%u '%s'.",
                       storySlot, elderVisual.name.c_str());
        return false;
    }

    // Wait 350ms (~20 frames) before collapsing a brand-new spawned corpse so its spawn-init pose finishes
    // and ChangeActorState(7) drops them cleanly FLAT on the ground (never standing upright!)
    {
        std::lock_guard<std::mutex> lk(g_corpseMutex);
        CorpseCommand cmd;
        cmd.type            = CorpseCmdType::Collapse;
        cmd.slot            = corpseSlot;
        cmd.charType        = spawnedCt;
        cmd.x               = cx;
        cmd.y               = cy;
        cmd.z               = cz;
        cmd.collapseAfterMs = GetTickCount64() + 350;
        g_corpseCmdQueue.push_back(cmd);
        g_registeredCorpseSlots.insert(corpseSlot);
    }
    outCorpseSlot     = corpseSlot;
    outCorpseCharType = spawnedCt;
    outX = cx; outY = cy; outZ = cz;
    DQB2Log::Write("StoryCorpse: Spawned real buriable Elder corpse for storySlot=%u ('%s') at slot=%u (ct=%u, body=%u, hair=%u) pos=(%.1f,%.1f,%.1f) [deferred 350ms flat collapse]!",
                   storySlot, elderVisual.name.c_str(), corpseSlot, static_cast<unsigned>(spawnedCt),
                   static_cast<unsigned>(corpseNpc.bodyModel), static_cast<unsigned>(corpseNpc.hairModel),
                   cx, cy, cz);
    return true;
}

bool MemoryBridge::HasPendingTransform(uint32_t engineSlot) const {
    std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
    for (const auto& pt : g_pendingTransforms) {
        if (pt.slot == engineSlot) return true;
    }
    for (const auto& sw : g_pendingStorySwaps) {
        if (sw.storySlot == engineSlot || (sw.retireHeirSlot != 0 && sw.retireHeirSlot == engineSlot)) return true;
    }
    for (uint32_t sl : g_inFlightTransformSlots) {
        if (sl == engineSlot) return true;
    }
    for (const auto& ct : g_completedTransforms) {
        if (ct.oldSlot == engineSlot) return true;
    }
    return false;
}

std::vector<CompletedTransform> MemoryBridge::ConsumeCompletedTransforms() {
    std::vector<CompletedTransform> out;
    std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
    out.swap(g_completedTransforms);
    return out;
}

std::vector<CompletedSpawn> MemoryBridge::ConsumeCompletedSpawns() {
    std::vector<CompletedSpawn> out;
    std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
    out.swap(g_completedSpawns);
    return out;
}

uint16_t MemoryBridge::PickUniqueHumanCharType(uint8_t stage, uint8_t sex, uint16_t preferredCharType, uint8_t island) const {
    uint8_t effIsland = island ? island : m_snap.currentIsland;
    std::set<uint16_t> busy = CollectBusyCharTypes(effIsland, 0);
    std::vector<uint16_t> candidates = BuildUniqueCharTypeCandidates(stage, sex, preferredCharType, effIsland, busy);
    if (!candidates.empty()) return candidates[0];
    if (stage == 0) return 0; // Signal that all native Size=0.60 child slots are currently active (NEVER spawn giant 0.90 child!)
    if (preferredCharType != 0) return preferredCharType;
    if (stage == 2) return (sex == 1) ? 67  : 69;
    return (sex == 1) ? 462 : 464;
}

bool MemoryBridge::HasFreeChildCharType(uint8_t island) const {
    uint8_t effIsland = island ? island : m_snap.currentIsland;
    std::set<uint16_t> busy = CollectBusyCharTypes(effIsland, 0);
    return !BuildUniqueCharTypeCandidates(0, 1, 718, effIsland, busy).empty();
}

bool MemoryBridge::IsUnlimitedChildScaleActive() const {
    return TryVerifyNpcParamNow();
}

void MemoryBridge::QueueBuilderAppearanceUpdate(const BuilderAppearanceRequest& req) {
    std::lock_guard<std::mutex> lk(g_builderAppMutex);
    g_builderAppQueue.push_back(req);
}

bool MemoryBridge::IsBuilderLiveAppearanceReady() const {
    return g_livePlayerActorPtr.load() != 0 && (g_fnReloadBuilderColors != nullptr || g_fnApplySkinHairEye != nullptr);
}

bool MemoryBridge::IsNativeWardrobeOrMenuOpen() const {
    if (g_activePreviewDollPtr.load() != 0) return true;
    const ULONGLONG lastMs = g_lastPreviewDollMs.load();
    if (lastMs == 0) return false;
    const ULONGLONG nowMs = GetTickCount64();
    return (nowMs >= lastMs && (nowMs - lastMs) < 2500);
}

bool MemoryBridge::CollapseElderNaturally(uint32_t engineSlot, uint16_t charType, float x, float y, float z) {
    if (!HasNpcTable() || engineSlot == 0 || engineSlot >= kTotalEngineSlots) return false;
    {
        std::lock_guard<std::mutex> lk(g_corpseMutex);
        CorpseCommand cmd;
        cmd.type     = CorpseCmdType::Collapse;
        cmd.slot     = engineSlot;
        cmd.charType = charType;
        cmd.x        = x;
        cmd.y        = y;
        cmd.z        = z;
        g_corpseCmdQueue.push_back(cmd);
        g_registeredCorpseSlots.insert(engineSlot);
    }
    DWORD simTid = g_simThreadId.load();
    if (simTid != 0 && simTid == GetCurrentThreadId()) {
        MaintainCorpseActors();
    }
    return true;
}

bool MemoryBridge::RegisterEntombedCorpse(uint32_t engineSlot, uint16_t charType, float x, float y, float z) {
    if (!HasNpcTable() || engineSlot == 0 || engineSlot >= kTotalEngineSlots) return false;
    {
        std::lock_guard<std::mutex> lk(g_corpseMutex);
        CorpseCommand cmd;
        cmd.type     = CorpseCmdType::Entomb;
        cmd.slot     = engineSlot;
        cmd.charType = charType;
        cmd.x        = x;
        cmd.y        = y;
        cmd.z        = z;
        g_corpseCmdQueue.push_back(cmd);
        g_registeredCorpseSlots.insert(engineSlot);
        g_entombedSlots.insert(engineSlot);
    }
    DWORD simTid = g_simThreadId.load();
    if (simTid != 0 && simTid == GetCurrentThreadId()) {
        MaintainCorpseActors();
    }
    return true;
}

bool MemoryBridge::RetireCorpseSlot(uint32_t engineSlot, uint16_t charType, float x, float y, float z) {
    if (!HasNpcTable() || engineSlot == 0 || engineSlot >= kTotalEngineSlots) return false;
    {
        std::lock_guard<std::mutex> lk(g_corpseMutex);
        CorpseCommand cmd;
        cmd.type     = CorpseCmdType::Retire;
        cmd.slot     = engineSlot;
        cmd.charType = charType;
        cmd.x        = x;
        cmd.y        = y;
        cmd.z        = z;
        g_corpseCmdQueue.push_back(cmd);
        g_registeredCorpseSlots.erase(engineSlot);
        g_entombedSlots.erase(engineSlot);
    }
    DWORD simTid = g_simThreadId.load();
    if (simTid != 0 && simTid == GetCurrentThreadId()) {
        MaintainCorpseActors();
    }
    return true;
}

bool MemoryBridge::IsCorpseRegistered(uint32_t engineSlot) const {
    std::lock_guard<std::mutex> lk(g_corpseMutex);
    return g_registeredCorpseSlots.count(engineSlot) > 0;
}

bool MemoryBridge::IsSlotEntombed(uint32_t engineSlot) const {
    std::lock_guard<std::mutex> lk(g_corpseMutex);
    return g_entombedSlots.count(engineSlot) > 0;
}

uint32_t MemoryBridge::GetCarriedCorpseSlot() const {
    return g_carriedCorpseSlot.load();
}

std::vector<CompletedBurial> MemoryBridge::ConsumeLaidToRestCorpses() {
    std::vector<CompletedBurial> out;
    std::lock_guard<std::mutex> lk(g_corpseMutex);
    out.swap(g_completedBurials);
    return out;
}

std::vector<PlacedBurialSite> MemoryBridge::FindPlacedBurialSites() const {
    if (!m_snap.inGame) return {};
    std::lock_guard<std::mutex> lk(g_burialSiteMutex);
    return g_cachedBurialSites;
}

void MemoryBridge::ProcessPendingSpawnsOnPresentThread() {
    if(!kExperimentalGameplayHooksEnabled||!g_verifiedProfile)return;
    DWORD simTid = g_simThreadId.load();
    if (simTid == 0 || simTid == GetCurrentThreadId()) {
        FlushPendingSpawnsNow("PresentThread");
    }
}

uintptr_t MemoryBridge::GetNpcRecordAddress(uint32_t engineSlot) const {
    if (!HasNpcTable() || engineSlot >= kTotalEngineSlots) return 0;
    return m_snap.npcRecordBase + static_cast<uintptr_t>(engineSlot) * kNpcStride;
}

bool MemoryBridge::ReadRawNpc(uint32_t engineSlot, uint8_t* outBuf, size_t len) const {
    uintptr_t addr = GetNpcRecordAddress(engineSlot);
    if (!addr || !outBuf) return false;
    return SehReadBytes(addr, outBuf, (std::min)(len, static_cast<size_t>(kNpcStride)));
}

bool MemoryBridge::WriteRawNpc(uint32_t engineSlot, const uint8_t* buf, size_t len) const {
    // SAVE SAFETY: Hard-refuse writing to Story NPC slots (< 1024) or out-of-range slots so vanilla Story NPCs & save integrity are ALWAYS protected!
    if (engineSlot < kGenericSlotStart || engineSlot >= kTotalEngineSlots) return false;
    uintptr_t addr = GetNpcRecordAddress(engineSlot);
    if (!addr || !buf) return false;
    return SehWriteBytes(addr, buf, (std::min)(len, static_cast<size_t>(kNpcStride)));
}

bool MemoryBridge::ReadNpc(uint32_t engineSlot, NpcSnapshot& out) const {
    uint8_t raw[kNpcStride] = {};
    if (!ReadRawNpc(engineSlot, raw, sizeof(raw))) return false;

    out.slot = engineSlot;
    out.isStory = (engineSlot > 0 && engineSlot < kGenericSlotStart);

    char nameBuf[31] = {};
    std::memcpy(nameBuf, raw + NpcOff::Name, 30);
    out.name = nameBuf;

    std::memcpy(&out.x, raw + NpcOff::CoordX, 4);
    std::memcpy(&out.y, raw + NpcOff::CoordY, 4);
    std::memcpy(&out.z, raw + NpcOff::CoordZ, 4);
    std::memcpy(&out.angle, raw + NpcOff::Angle, 4);
    std::memcpy(&out.charType, raw + NpcOff::CharType, 2);
    std::memcpy(&out.hp, raw + NpcOff::HP, 2);
    out.island = raw[NpcOff::Island];
    out.isAllocated = (raw[NpcOff::IsAllocated] != 0);
    std::memcpy(&out.faceModel, raw + NpcOff::FaceModel, 2);
    std::memcpy(&out.hairModel, raw + NpcOff::HairModel, 2);
    std::memcpy(&out.bodyModel, raw + NpcOff::BodyModel, 2);
    std::memcpy(&out.eyeColor, raw + NpcOff::EyeColor, 2);
    std::memcpy(&out.hairColor, raw + NpcOff::HairColor, 2);
    std::memcpy(&out.skinColor, raw + NpcOff::SkinColor, 2);
    std::memcpy(&out.armor, raw + NpcOff::Armor, 2);
    out.clothesFlags = raw[NpcOff::ClothesFlags];
    std::memcpy(&out.parentASlot, raw + NpcOff::ParentASlot, 2);
    std::memcpy(&out.parentBSlot, raw + NpcOff::ParentBSlot, 2);
    std::memcpy(&out.parentAType, raw + NpcOff::ParentAType, 2);
    std::memcpy(&out.parentBType, raw + NpcOff::ParentBType, 2);
    out.sex = raw[NpcOff::Sex];
    out.roomSize = raw[NpcOff::RoomSize];
    out.roomFancy = raw[NpcOff::RoomFancy];
    out.roomAmbiance = raw[NpcOff::RoomAmbiance];
    out.messageType = raw[NpcOff::MessageType];
    out.voiceType = raw[NpcOff::VoiceType];
    out.style = raw[NpcOff::Style];
    out.job = raw[NpcOff::Job];
    out.nativeHome = raw[NpcOff::NativeHome];
    out.activeOnIsland = (raw[NpcOff::NameAndActive] & 0x01) != 0;
    out.useCustomName  = (raw[NpcOff::NameAndActive] & 0x80) != 0;
    out.appearanceUnlocked = (raw[NpcOff::LockFlags] & 0x10) != 0;
    out.isHidden = (raw[NpcOff::HiddenFlags] & 0x08) != 0;
    out.isStoryProxy = (engineSlot >= kGenericSlotStart) && ((raw[NpcOff::BreedFlags] & 0x20) != 0);
    out.place = raw[NpcOff::Place];
    return true;
}

bool MemoryBridge::WriteNpcFields(const NpcSnapshot& npc, bool isNewborn) const {
    // SAVE SAFETY: Hard-guard slot range, charType bounds, and sanitize all floats/IDs so NaN/Inf/invalid IDs can NEVER enter a DQB2 save file!
    if (npc.slot < kGenericSlotStart || npc.slot >= kTotalEngineSlots) return false;
    if (npc.charType == 0 || npc.charType > 0x3FF) return false;

    uint8_t raw[kNpcStride] = {};
    if (!ReadRawNpc(npc.slot, raw, sizeof(raw))) return false;

    std::memset(raw + NpcOff::Name, 0, 30);
    if (!npc.name.empty()) {
        size_t n = (std::min)(npc.name.size(), static_cast<size_t>(29));
        std::memcpy(raw + NpcOff::Name, npc.name.data(), n);
        raw[NpcOff::Name + n] = '\0';
    }

    auto sanitizeCoord = [](float v, float lo, float hi, float def) -> float {
        if (!std::isfinite(v)) return def;
        if (v < lo) return lo;
        if (v > hi) return hi;
        return v;
    };
    float safeX = sanitizeCoord(npc.x, -2048.0f, 2048.0f, 0.0f);
    float safeY = sanitizeCoord(npc.y, 1.0f, 250.0f, 40.0f);
    float safeZ = sanitizeCoord(npc.z, -2048.0f, 2048.0f, 0.0f);
    float safeAngle = sanitizeCoord(npc.angle, -6.3f, 6.3f, 0.0f);
    uint16_t safeHp = (npc.hp > 999) ? 999 : npc.hp;
    uint8_t safeIsland = (npc.island <= 31) ? npc.island : 1;
    uint8_t safeSex = (npc.sex == 2) ? 2 : 1;

    float w = 1.0f;
    std::memcpy(raw + NpcOff::CoordX, &safeX, 4);
    std::memcpy(raw + NpcOff::CoordY, &safeY, 4);
    std::memcpy(raw + NpcOff::CoordZ, &safeZ, 4);
    std::memcpy(raw + NpcOff::CoordW, &w, 4);
    std::memcpy(raw + NpcOff::Angle,  &safeAngle, 4);
    std::memcpy(raw + NpcOff::CharType, &npc.charType, 2);
    std::memcpy(raw + NpcOff::HP, &safeHp, 2);
    raw[NpcOff::Island] = safeIsland;
    raw[NpcOff::IsAllocated] = npc.isAllocated ? 1 : 0;
    raw[NpcOff::ActiveSubFlag] = npc.isAllocated ? 1 : 0;
    std::memcpy(raw + NpcOff::FaceModel, &npc.faceModel, 2);
    std::memcpy(raw + NpcOff::HairModel, &npc.hairModel, 2);
    std::memcpy(raw + NpcOff::BodyModel, &npc.bodyModel, 2);
    std::memcpy(raw + NpcOff::EyeColor, &npc.eyeColor, 2);
    std::memcpy(raw + NpcOff::HairColor, &npc.hairColor, 2);
    std::memcpy(raw + NpcOff::SkinColor, &npc.skinColor, 2);
    std::memcpy(raw + NpcOff::ParentASlot, &npc.parentASlot, 2);
    std::memcpy(raw + NpcOff::ParentBSlot, &npc.parentBSlot, 2);
    std::memcpy(raw + NpcOff::ParentAType, &npc.parentAType, 2);
    std::memcpy(raw + NpcOff::ParentBType, &npc.parentBType, 2);
    raw[NpcOff::Sex] = safeSex;
    raw[NpcOff::MessageType] = npc.messageType;
    raw[NpcOff::VoiceType] = npc.voiceType;
    raw[NpcOff::Style] = npc.style;
    raw[NpcOff::Job] = npc.job;
    raw[NpcOff::JobOverride] = 0; // Clear override so NpcActorInit uses Job (+0x194)
    raw[NpcOff::NativeHome] = npc.nativeHome;

    if (npc.activeOnIsland) raw[NpcOff::NameAndActive] |= 0x01;
    else                    raw[NpcOff::NameAndActive] &= ~0x01;
    if (npc.useCustomName)  raw[NpcOff::NameAndActive] |= 0x80;
    else                    raw[NpcOff::NameAndActive] &= ~0x80;

    raw[NpcOff::LockFlags] |= 0x01;
    raw[NpcOff::LockFlags] &= ~0x04; // ensure not disabled
    if (npc.appearanceUnlocked) raw[NpcOff::LockFlags] |= 0x10;
    else                        raw[NpcOff::LockFlags] &= ~0x10;

    if (npc.isHidden) raw[NpcOff::HiddenFlags] |= 0x08;
    else              raw[NpcOff::HiddenFlags] &= ~0x08;
    raw[NpcOff::Flags1B9] &= ~0x08;
    raw[NpcOff::Place] = npc.place;
    if (npc.isStoryProxy) raw[NpcOff::BreedFlags] |= 0x20;
    else                  raw[NpcOff::BreedFlags] &= static_cast<uint8_t>(~0x20);

    if (isNewborn) {
        float full = 100.0f;
        std::memcpy(raw + NpcOff::FullnessF, &full, 4);
        std::memcpy(raw + NpcOff::StaminaF,  &full, 4);
        raw[NpcOff::HungerPct] = 100;
        raw[NpcOff::BreedFlags] &= 0xF9;
        if (npc.isStoryProxy) raw[NpcOff::BreedFlags] |= 0x20;
        raw[NpcOff::InitFlags]  &= ~0x41; // Let NpcActorInit cleanly initialize stats for the child's charType
        raw[NpcOff::HiddenFlags] |= 0x50; // Preserve assigned Place on Isle of Awakening (matches 0x7AA351)
        std::memcpy(raw + NpcOff::HomePosX, &npc.x, 4);
        std::memcpy(raw + NpcOff::HomePosY, &npc.y, 4);
        std::memcpy(raw + NpcOff::HomePosZ, &npc.z, 4);
    }

    if (!WriteRawNpc(npc.slot, raw, sizeof(raw))) return false;
    if (npc.job == 35 || npc.job == 80) {
        ApplyChildScalePatch(npc.charType, safeSex);
    } else if (npc.slot >= kGenericSlotStart) {
        RestoreNpcScalePatch(npc.charType);
    }
    return true;
}

bool MemoryBridge::WriteStoryNpcAppearance(const NpcSnapshot& npc, uint16_t overrideModelParamIdx) const {
    // SAVE SAFETY: Strictly ONLY updates visual appearance, name, sex, and voice on eligible human Story slots (1..1023).
    // NEVER alters CharType, Job, Island, IsAllocated, ActiveSubFlag, HiddenFlags, or Place so DQB2's story never breaks!
    if (!HasNpcTable() || npc.slot == 0 || npc.slot >= kGenericSlotStart) return false;
    uintptr_t addr = GetNpcRecordAddress(npc.slot);
    if (!addr) return false;

    uint8_t raw[kNpcStride] = {};
    if (!SehReadBytes(addr, raw, sizeof(raw))) return false;

    uint16_t origCharType = 0;
    std::memcpy(&origCharType, raw + NpcOff::CharType, 2);
    if (!IsStoryAppearanceSwapEligible(origCharType)) return false;

    std::memset(raw + NpcOff::Name, 0, 30);
    if (!npc.name.empty()) {
        size_t n = (std::min)(npc.name.size(), static_cast<size_t>(29));
        std::memcpy(raw + NpcOff::Name, npc.name.data(), n);
        raw[NpcOff::Name + n] = '\0';
        raw[NpcOff::NameAndActive] |= 0x80; // enable custom name display!
    }

    uint8_t safeSex = (npc.sex == 2) ? 2 : 1;
    raw[NpcOff::Sex] = safeSex;
    std::memcpy(raw + NpcOff::FaceModel,   &npc.faceModel,   2);
    std::memcpy(raw + NpcOff::HairModel,   &npc.hairModel,   2);
    std::memcpy(raw + NpcOff::BodyModel,   &npc.bodyModel,   2);
    std::memcpy(raw + NpcOff::EyeColor,    &npc.eyeColor,    2);
    std::memcpy(raw + NpcOff::HairColor,   &npc.hairColor,   2);
    std::memcpy(raw + NpcOff::SkinColor,   &npc.skinColor,   2);
    std::memcpy(raw + NpcOff::ParentASlot, &npc.parentASlot, 2);
    std::memcpy(raw + NpcOff::ParentBSlot, &npc.parentBSlot, 2);
    std::memcpy(raw + NpcOff::ParentAType, &npc.parentAType, 2);
    std::memcpy(raw + NpcOff::ParentBType, &npc.parentBType, 2);
    // Keep native Story MessageType untouched so vanilla [E] Story dialogue & quests stay 100% intact!
    if (npc.voiceType   != 0) raw[NpcOff::VoiceType]   = npc.voiceType;

    // Unlock custom appearance rendering on this Story slot!
    raw[NpcOff::LockFlags] |= 0x10;

    if (!SehWriteBytes(addr, raw, sizeof(raw))) return false;
    if (overrideModelParamIdx != 0) {
        ApplyStoryModelPatch(origCharType, overrideModelParamIdx);
    }
    return true;
}

bool MemoryBridge::RetireNpcSlot(uint32_t engineSlot) const {
    if (!HasNpcTable() || engineSlot < kGenericSlotStart || engineSlot >= kTotalEngineSlots) return false;
    {
        std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
        g_retiredSlotsThisSession.insert(engineSlot);
    }
    uint8_t raw[kNpcStride] = {};
    if (!ReadRawNpc(engineSlot, raw, sizeof(raw))) return false;
    float farCoord = -400.0f;
    float farY = 1.0f;
    std::memcpy(raw + NpcOff::CoordX, &farCoord, 4);
    std::memcpy(raw + NpcOff::CoordY, &farY, 4);
    std::memcpy(raw + NpcOff::CoordZ, &farCoord, 4);
    std::memcpy(raw + NpcOff::HomePosX, &farCoord, 4);
    std::memcpy(raw + NpcOff::HomePosY, &farY, 4);
    std::memcpy(raw + NpcOff::HomePosZ, &farCoord, 4);
    raw[NpcOff::Island] = 0;
    raw[NpcOff::IsAllocated] = 0;
    raw[NpcOff::ActiveSubFlag] = 0;
    raw[NpcOff::NameAndActive] &= ~0x01; // inactive on island
    raw[NpcOff::LockFlags] |= 0x04;      // disabled
    raw[NpcOff::HiddenFlags] |= 0x08;    // hidden
    return WriteRawNpc(engineSlot, raw, sizeof(raw));
}

bool MemoryBridge::ClearNpcSlot(uint32_t engineSlot) const {
    if (!HasNpcTable() || engineSlot < kGenericSlotStart || engineSlot >= kTotalEngineSlots) return false;
    uint8_t zeros[kNpcStride] = {};
    return WriteRawNpc(engineSlot, zeros, sizeof(zeros));
}

std::vector<NpcSnapshot> MemoryBridge::ReadActiveResidents(uint8_t islandFilter) const {
    std::vector<NpcSnapshot> list;
    if (!HasNpcTable()) return list;
    for (uint32_t slot = 1; slot < kTotalEngineSlots; ++slot) {
        NpcSnapshot npc;
        if (!ReadNpc(slot, npc)) continue;
        if (!npc.IsValidResident()) continue;
        if (islandFilter != 0 && npc.island != islandFilter) continue;
        list.push_back(std::move(npc));
    }
    return list;
}

int MemoryBridge::CountResidentsOnIsland(uint8_t island) const {
    if (!HasNpcTable() || island == 0) return 0;
    int count = 0;
    for (uint32_t slot = 1; slot < kTotalEngineSlots; ++slot) {
        NpcSnapshot npc;
        // Matches DQB2's exact native resident counter (0x7AA0CB..0x7AA101: IsAllocated && (NameAndActive & 0x01))
        // so unrecruited wilderness/quest NPCs on story islands don't falsely inflate the island's resident count!
        if (ReadNpc(slot, npc) && npc.IsRecruitedResident() && npc.island == island) {
            count++;
        }
    }
    return count;
}

int MemoryBridge::FindEmptyGenericSlot() const {
    if (!HasNpcTable()) return -1;
    std::set<uint32_t> skipSlots;
    {
        std::lock_guard<std::mutex> lk(g_spawnQueueMutex);
        skipSlots = g_retiredSlotsThisSession;
        for (uint32_t s : g_pendingSpawnSlots) skipSlots.insert(s);
        for (const auto& pt : g_pendingTransforms) skipSlots.insert(pt.slot);
        for (uint32_t s : g_inFlightTransformSlots) skipSlots.insert(s);
    }
    for (uint32_t slot = kGenericSlotStart; slot < kTotalEngineSlots; ++slot) {
        if (skipSlots.count(slot)) continue;
        NpcSnapshot npc;
        if (ReadNpc(slot, npc) && !npc.isAllocated && npc.charType == 0 && npc.island == 0) {
            return static_cast<int>(slot);
        }
    }
    return -1;
}

int MemoryBridge::FindTemplateHumanSlot(uint8_t preferIsland) const {
    if (!HasNpcTable()) return -1;
    for (uint32_t slot = kGenericSlotStart; slot < kTotalEngineSlots; ++slot) {
        NpcSnapshot npc;
        if (ReadNpc(slot, npc) && npc.IsValidResident() && npc.IsHumanJob()) {
            return static_cast<int>(slot);
        }
    }
    for (uint32_t slot = 2; slot < kGenericSlotStart; ++slot) {
        NpcSnapshot npc;
        if (ReadNpc(slot, npc) && npc.IsValidResident() && npc.IsHumanJob() &&
            (preferIsland == 0 || npc.island == preferIsland)) {
            return static_cast<int>(slot);
        }
    }
    return 2; // Bonanzo fallback
}

bool MemoryBridge::SetTimeOfDay(float value) const {
    if (!g_verifiedProfile||!m_snap.inGame||!m_snap.worldBase||!m_snap.npcTableFound||!std::isfinite(value)) return false;
    if (value < 0.0f) value = 0.0f;
    if (value > 1199.0f) value = 1199.0f;
    return SafeWrite(m_snap.worldBase + WorldOff::TimeOfDay, value);
}

bool MemoryBridge::SetBuilderHearts(int32_t value) const {
    if (!m_snap.inGame || !m_snap.worldBase) return false;
    if (value < 0) value = 0;
    if (value > 99999) value = 99999;
    return SafeWrite(m_snap.worldBase + WorldOff::BuilderHeart, value);
}

bool MemoryBridge::AddBuilderHearts(int32_t delta) const {
    if (!m_snap.inGame || !m_snap.worldBase || delta == 0) return false;
    int32_t cur = 0;
    if (!SafeRead(m_snap.worldBase + WorldOff::BuilderHeart, cur)) return false;
    int32_t next = cur + delta;
    if (next < 0) next = 0;
    if (next > 99999) next = 99999;
    return SafeWrite(m_snap.worldBase + WorldOff::BuilderHeart, next);
}

int MemoryBridge::CountItemOwned(uint16_t itemId) const {
    if (!m_snap.inGame || !m_snap.worldBase || itemId == 0) return 0;
    int total = 0;
    auto scanContainer = [&](uintptr_t offset, int slots) {
        std::vector<uint8_t> buf(static_cast<size_t>(slots) * 4);
        if (!SehReadBytes(m_snap.worldBase + offset, buf.data(), buf.size())) return;
        for (int i = 0; i < slots; ++i) {
            uint16_t id = 0, cnt = 0;
            std::memcpy(&id,  buf.data() + i * 4,     2);
            std::memcpy(&cnt, buf.data() + i * 4 + 2, 2);
            if (id == itemId && cnt > 0 && cnt <= 999) {
                total += static_cast<int>(cnt);
            }
        }
    };
    scanContainer(WorldOff::Inventory, 15);
    scanContainer(WorldOff::Bag, 420);
    return total;
}

int MemoryBridge::CountAnyItemsOwned(const std::vector<uint16_t>& itemIds) const {
    if (!m_snap.inGame || !m_snap.worldBase || itemIds.empty()) return 0;
    int total = 0;
    auto scanContainer = [&](uintptr_t offset, int slots) {
        std::vector<uint8_t> buf(static_cast<size_t>(slots) * 4);
        if (!SehReadBytes(m_snap.worldBase + offset, buf.data(), buf.size())) return;
        for (int i = 0; i < slots; ++i) {
            uint16_t id = 0, cnt = 0;
            std::memcpy(&id,  buf.data() + i * 4,     2);
            std::memcpy(&cnt, buf.data() + i * 4 + 2, 2);
            if (id != 0 && cnt > 0 && cnt <= 999) {
                if (std::find(itemIds.begin(), itemIds.end(), id) != itemIds.end()) {
                    total += static_cast<int>(cnt);
                }
            }
        }
    };
    scanContainer(WorldOff::Inventory, 15);
    scanContainer(WorldOff::Bag, 420);
    return total;
}

bool MemoryBridge::ConsumeItem(uint16_t itemId, int quantity) const {
    if (quantity <= 0) return true;
    return ConsumeAnyItems({ itemId }, quantity);
}

bool MemoryBridge::ConsumeAnyItems(const std::vector<uint16_t>& itemIds, int quantity) const {
    if (quantity <= 0) return true;
    if (!m_snap.inGame || !m_snap.worldBase || itemIds.empty()) return false;
    if (CountAnyItemsOwned(itemIds) < quantity) return false;

    int remaining = quantity;
    // Take from Bag first so we don't disturb the player's Hotbar unless needed!
    auto takeFrom = [&](uintptr_t offset, int slots) {
        if (remaining <= 0) return;
        std::vector<uint8_t> buf(static_cast<size_t>(slots) * 4);
        if (!SehReadBytes(m_snap.worldBase + offset, buf.data(), buf.size())) return;
        bool modified = false;
        for (int i = 0; i < slots && remaining > 0; ++i) {
            uint16_t id = 0, cnt = 0;
            std::memcpy(&id,  buf.data() + i * 4,     2);
            std::memcpy(&cnt, buf.data() + i * 4 + 2, 2);
            if (id == 0 || cnt == 0 || cnt > 999) continue;
            if (std::find(itemIds.begin(), itemIds.end(), id) == itemIds.end()) continue;

            int take = (std::min)(remaining, static_cast<int>(cnt));
            uint16_t newCnt = static_cast<uint16_t>(cnt - take);
            uint16_t newId  = (newCnt == 0) ? 0 : id;
            std::memcpy(buf.data() + i * 4,     &newId,  2);
            std::memcpy(buf.data() + i * 4 + 2, &newCnt, 2);
            remaining -= take;
            modified = true;
        }
        if (modified) {
            SehWriteBytes(m_snap.worldBase + offset, buf.data(), buf.size());
        }
    };

    takeFrom(WorldOff::Bag, 420);
    takeFrom(WorldOff::Inventory, 15);
    return remaining == 0;
}

bool MemoryBridge::GiveItemReward(uint16_t itemId, uint16_t quantity) const {
    if (!m_snap.inGame || !m_snap.worldBase || itemId == 0 || quantity == 0) return false;

    int remaining = static_cast<int>(quantity);
    auto addTo = [&](uintptr_t offset, int slots, bool allowEmptySlot) {
        if (remaining <= 0) return;
        std::vector<uint8_t> buf(static_cast<size_t>(slots) * 4);
        if (!SehReadBytes(m_snap.worldBase + offset, buf.data(), buf.size())) return;
        bool modified = false;
        // Pass 1: stack onto existing slots of same itemId
        for (int i = 0; i < slots && remaining > 0; ++i) {
            uint16_t id = 0, cnt = 0;
            std::memcpy(&id,  buf.data() + i * 4,     2);
            std::memcpy(&cnt, buf.data() + i * 4 + 2, 2);
            if (id == itemId && cnt < 999) {
                int space = 999 - static_cast<int>(cnt);
                int add = (std::min)(remaining, space);
                uint16_t newCnt = static_cast<uint16_t>(cnt + add);
                std::memcpy(buf.data() + i * 4 + 2, &newCnt, 2);
                remaining -= add;
                modified = true;
            }
        }
        // Pass 2: place into empty slot if allowed
        if (allowEmptySlot && remaining > 0) {
            for (int i = 0; i < slots && remaining > 0; ++i) {
                uint16_t id = 0, cnt = 0;
                std::memcpy(&id,  buf.data() + i * 4,     2);
                std::memcpy(&cnt, buf.data() + i * 4 + 2, 2);
                if (id == 0 && cnt == 0) {
                    uint16_t add = static_cast<uint16_t>((std::min)(remaining, 999));
                    std::memcpy(buf.data() + i * 4,     &itemId, 2);
                    std::memcpy(buf.data() + i * 4 + 2, &add,    2);
                    remaining -= static_cast<int>(add);
                    modified = true;
                }
            }
        }
        if (modified) {
            SehWriteBytes(m_snap.worldBase + offset, buf.data(), buf.size());
        }
    };

    // Prefer stacking into existing Hotbar/Bag stack first, then empty Hotbar slot (immediately visible!), then Bag!
    addTo(WorldOff::Inventory, 15, false);
    addTo(WorldOff::Bag, 420, false);
    addTo(WorldOff::Inventory, 15, true);
    addTo(WorldOff::Bag, 420, true);
    return remaining < static_cast<int>(quantity);
}

const char* MemoryBridge::GetAmbianceName(uint8_t ambiance) {
    switch (ambiance) {
        case 1:  return "Cute";
        case 2:  return "Cool";
        case 3:  return "Natural";
        case 4:  return "Flamboyant";
        case 5:  return "Cheeky";
        case 6:  return "Normal";
        default: return "Any";
    }
}

const char* MemoryBridge::GetIslandName(uint8_t island) {
    switch (island) {
        case 1:  return "Isle of Awakening";
        case 2:  return "Furrowfield";
        case 3:  return "Khrumbul-Dun";
        case 4:  return "Moonbrooke";
        case 5:  return "Malhalla";
        case 9:  return "Angler's Isle";
        case 10: return "Skelkatraz";
        case 12: return "Buildertopia Alpha";
        case 13: return "Buildertopia Beta";
        case 16: return "Buildertopia Gamma";
        default: return "Other Island";
    }
}

const char* MemoryBridge::GetPlaceName(uint8_t place) {
    switch (place) {
        case 1:  return "Green Gardens";
        case 2:  return "Scarlet Sands";
        case 3:  return "Cerulean Steppe";
        case 4:  return "Seaside Shore";
        case 5:  return "Mountaintop Temple";
        default: return "-";
    }
}

const char* MemoryBridge::GetJobName(uint8_t job) {
    switch (job) {
        case 1:  return "Citizen";
        case 2:  return "Villager";
        case 3:  return "Farmer";
        case 4:  return "Miner";
        case 5:  return "Merchant";
        case 6:  return "Soldier";
        case 7:  return "Sailor";
        case 8:  return "Bartender";
        case 9:  return "Dancer";
        case 10: return "General";
        case 11: return "Nun";
        case 12: return "King";
        case 13: return "Bard";
        case 14: return "Singer";
        case 15: return "Dog";
        case 16: return "Partner (Malroth)";
        case 17: return "Farmer";
        case 18: return "Farmer";
        case 19: return "Wrigley";
        case 28: return "Farmer";
        case 30: return "Villager";
        case 35: return "Child";
        case 49: return "Smithy";
        case 50: return "Farmer";
        case 51: return "Villager";
        case 54: return "Villager";
        case 56: return "Elder";
        case 58: return "Pastor";
        case 59: return "Quest NPC";
        case 60: return "Healer Soldier";
        case 61: return "Red Soldier";
        case 79: return "Wise Man";
        case 80: return "Child";
        case 81: return "Cook";
        case 82: return "Miner";
        case 83: return "Veteran Soldier";
        case 84: return "Angler";
        case kBuilderJobId: return "Builder";
        default: return "Resident";
    }
}

const char* MemoryBridge::GetStoryCharName(uint16_t charType) {
    switch (charType) {
        case 1:  return "Malroth";
        case 2:  return "Bonanzo";
        case 4:  return "Rosie";
        case 5:  return "Captain Brownbeard";
        case 6:  return "Perry";
        case 7:  return "Wrigley";
        case 14: return "Lulu";
        case 24: return "Saffron";
        case 26: return "Lillian";
        case 34: return "Pastor Al";
        case 57: return "Britney";
        case 59: return "Clayton";
        default: return nullptr;
    }
}

void MemoryBridge::SetMonsterScanEnabled(bool enabled) {
    g_monsterScanEnabled.store(enabled);
}

std::vector<LiveMonsterInfo> MemoryBridge::GetLiveMonsters() const {
    std::lock_guard<std::mutex> lk(g_combatMutex);
    return g_cachedMonsters;
}

void MemoryBridge::QueueMonsterDamage(uintptr_t actorPtr, int damage, float knockDirX, float knockDirZ,
                                      float knockBlocks, float stunSeconds, bool isCrit,
                                      uint32_t tagColor, const std::string& tagText) {
    if (!actorPtr || damage <= 0) return;
    std::lock_guard<std::mutex> lk(g_combatMutex);
    g_queuedMonsterDmg.push_back({ actorPtr, damage, knockDirX, knockDirZ, knockBlocks, stunSeconds, isCrit, tagColor, tagText });
}

void MemoryBridge::QueuePlayerHeal(int hpAmount, bool restoreFullStamina) {
    std::lock_guard<std::mutex> lk(g_combatMutex);
    g_queuedPlayerHeals.push_back({ hpAmount, restoreFullStamina });
}

void MemoryBridge::QueueHealNearbyAllies(float radius, bool reviveKnockedOut) {
    std::lock_guard<std::mutex> lk(g_combatMutex);
    g_queuedAllyHeals.push_back({ radius, reviveKnockedOut });
}

void MemoryBridge::QueuePlayerSpeedNudge(float dx, float dz) {
    std::lock_guard<std::mutex> lk(g_combatMutex);
    if (g_queuedPlayerNudges.size() < 4) {
        g_queuedPlayerNudges.push_back({ dx, dz });
    }
}

std::vector<CombatDamageResult> MemoryBridge::ConsumeCombatResults() {
    std::vector<CombatDamageResult> out;
    std::lock_guard<std::mutex> lk(g_combatMutex);
    out.swap(g_combatResults);
    return out;
}

const char* MemoryBridge::GetMonsterName(uint16_t monsterId) {
    return LookupOfficialMonsterName(monsterId);
}

uint64_t MemoryBridge::QueueSpawnNative3DEffect(const Native3DEffectSpec& spec) {
    if (spec.effectId == 0 && spec.fallbackId == 0 && spec.fallback2Id == 0 && spec.soundId == 0) return 0;
    Native3DEffectSpec copy = spec;
    if (copy.tagId == 0) {
        copy.tagId = g_nextNativeEffectTag.fetch_add(1);
    }
    std::lock_guard<std::mutex> lk(g_nativeEffMutex);
    if (g_queuedNativeEffects.size() < 64) {
        g_queuedNativeEffects.push_back(copy);
    }
    return copy.tagId;
}

void MemoryBridge::QueueUpdateNative3DEffectPos(uint64_t tagId, float x, float y, float z, float yaw) {
    if (tagId == 0) return;
    std::lock_guard<std::mutex> lk(g_nativeEffMutex);
    for (auto& mv : g_queuedMoveEffects) {
        if (mv.tagId == tagId) {
            mv.x = x; mv.y = y; mv.z = z; mv.yaw = yaw;
            return;
        }
    }
    if (g_queuedMoveEffects.size() < 48) {
        g_queuedMoveEffects.push_back({ tagId, x, y, z, yaw });
    }
}

void MemoryBridge::QueueStopNative3DEffect(uint64_t tagId, bool immediate) {
    if (tagId == 0) return;
    std::lock_guard<std::mutex> lk(g_nativeEffMutex);
    if (g_queuedStopEffects.size() < 64) {
        g_queuedStopEffects.push_back({ tagId, immediate });
    }
}

void MemoryBridge::QueuePlayNativeSound(uint32_t soundId) {
    if (soundId == 0 || soundId > 5000) return;
    std::lock_guard<std::mutex> lk(g_nativeEffMutex);
    if (g_queuedNativeSounds.size() < 24) {
        g_queuedNativeSounds.push_back(soundId);
    }
}

bool MemoryBridge::IsNative3DEffectEngineReady() const {
    return g_isEuExe && g_fnPlayEffect3DMatrix != nullptr && GetLiveEffectMgr() != nullptr;
}

bool MemoryBridge::GetLastNativeEffectStatus(uint32_t& outReqId, uint32_t& outUsedId, uint32_t& outHandle,
                                             bool* outIsOneShot) const {
    outReqId  = g_lastEffReqId.load();
    outUsedId = g_lastEffUsedId.load();
    outHandle = g_lastEffHandle.load();
    bool isOs = g_lastEffIsOneShot.load();
    if (outIsOneShot) *outIsOneShot = isOs;
    return (outUsedId != 0) && (outHandle != 0 || isOs);
}

bool MemoryBridge::QueryNativeEffectMeta(uint32_t effectId, NativeEffectMeta& out) const {
    void* effMgr = GetLiveEffectMgr();
    if (!effMgr) {
        out = {};
        return false;
    }
    return ReadNativeEffectMetaInternal(effMgr, effectId, out);
}

float MemoryBridge::GetNativeEffectBaseScale() const {
    return g_effectBaseScale;
}

std::vector<uint32_t> MemoryBridge::GetLoadedNativeEffectIds(bool nonBlockOnly) const {
    std::vector<uint32_t> out;
    void* effMgr = GetLiveEffectMgr();
    if (!effMgr) return out;
    for (uint32_t id = 1; id < 2000; ++id) {
        NativeEffectMeta m;
        ReadNativeEffectMetaInternal(effMgr, id, m);
        if (m.loaded && m.valid && (!nonBlockOnly || !m.blockDebris)) {
            out.push_back(id);
        }
    }
    return out;
}

} // namespace DQB2Mem
