#include "companion_api.h"
#include "mods/villager_life_sim.h"
extern "C" __declspec(dllexport) IDQB2Mod* DQB2Companion_CreateV1(const CompanionAbi* abi) {
    if(!abi||!CompatibleCompanionAbi(*abi))return nullptr;
    try{return new VillagerLifeSimMod();}catch(...){return nullptr;}
}
extern "C" __declspec(dllexport) void DQB2Companion_DestroyV1(IDQB2Mod* mod){delete mod;}
