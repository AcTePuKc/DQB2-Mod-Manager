#pragma once
#include "mod_manager.h"
#include <cstdint>
#include <cstring>
#include "companion_build_id.h"
// Private, same-build companion API. C++ types are deliberately not part of
// DQB2_PLUGIN_ABI_V1. Both sides use /MD and the same MSVC x64 toolset.
#define DQB2_COMPANION_ABI 1u
struct CompanionAbi {uint32_t abi, compiler, iteratorDebug, memorySize, managerSize, modSize;char buildId[65];};
inline CompanionAbi CurrentCompanionAbi(){return {DQB2_COMPANION_ABI,_MSC_VER,_ITERATOR_DEBUG_LEVEL,sizeof(DQB2Mem::MemoryBridge),sizeof(ModManager),sizeof(IDQB2Mod),DQB2_COMPANION_BUILD_ID};}
inline bool CompatibleCompanionAbi(const CompanionAbi& a){const auto b=CurrentCompanionAbi();return a.abi==b.abi&&a.compiler==b.compiler&&a.iteratorDebug==b.iteratorDebug&&a.memorySize==b.memorySize&&a.managerSize==b.managerSize&&a.modSize==b.modSize&&std::memcmp(a.buildId,b.buildId,sizeof(a.buildId))==0;}
using CompanionCreate=IDQB2Mod* (*)(const CompanionAbi*);
using CompanionDestroy=void (*)(IDQB2Mod*);
