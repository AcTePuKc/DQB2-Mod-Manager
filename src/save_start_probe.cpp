#include "save_start_probe.h"
#ifdef DQB2_ENABLE_SAVE_START_PROBE
#include "game_profile.h"
#include "logger.h"
#include "MinHook.h"
#include <Windows.h>
#include <atomic>
#include <cstring>
#include <cstdint>
#include <intrin.h>
#include <memory>
#include "save_session_coordinator.h"
#ifdef DQB2_ENABLE_PERSISTENT_PREVIEW
#include "persistent_preview_runtime.h"
#include "persistent_save_backup.h"
#endif

namespace SaveStartProbe {
namespace {
// AEAE70 sets the actual file worker mode (1/4) and submits its task.
// The caller and ownership of the earlier native snapshot remain unverified.
using NativeFn=bool(__fastcall*)(void*,void*,uint32_t,uint32_t);
NativeFn g_original=nullptr;
using PrepareFn=bool(__fastcall*)(void*,uint32_t,uint32_t,uint32_t,int32_t,bool);
PrepareFn g_prepare=nullptr;
thread_local ULONGLONG preparationSerial=0;
uintptr_t imageBase=0;
// Shadow mode only: prove owner-thread correlation end-to-end with a
// synthetic snapshot in RAM. Do not activate persistent mods or write sidecars.
std::unique_ptr<SaveRevision::SessionCoordinator> shadow;
std::atomic<DWORD> shadowOwner{0};
std::atomic<bool> foreignShadow{false};
bool ShadowOnOwner(){
    const auto owner=shadowOwner.load(std::memory_order_acquire);
    if(!owner)return false;
    if(owner!=GetCurrentThreadId()){foreignShadow.store(true,std::memory_order_release);return false;}
    return shadow&&!foreignShadow.load(std::memory_order_acquire);
}
void ShadowPrepare(ULONGLONG serial,ULONGLONG tick,uint32_t /*nativeArg*/,uint32_t type,int32_t detail,bool flag){
    if(!ShadowOnOwner())return;
    // Both patterns were observed on the owner thread in the same exact EU
    // build, followed by complete native manual/auto writes respectively.
    // Never infer the meaning of other modes, including compound travel.
    const bool manual=type==1&&detail==0;
    const bool automatic=type==2&&detail==3;
    if((!manual&&!automatic)||!flag){shadow->Invalidate();return;}
    if(shadow->PrepareBound(serial,automatic?SaveRevision::Type::Auto:SaveRevision::Type::Manual,tick,[&](SaveRevision::Json& out){
        out={{"diagnostic_capture",serial}};return true;
    }))DQB2Log::Write("SaveSession: shadow captured on native owner");
}
void ShadowSubmit(ULONGLONG parent,ULONGLONG tick,bool ok){
    if(ShadowOnOwner())shadow->Submit(parent,tick,ok);
}
void ShadowPrepared(ULONGLONG serial,ULONGLONG tick,bool ok){
    if(ShadowOnOwner())shadow->Prepared(serial,tick,ok);
}
#ifdef DQB2_ENABLE_PERSISTENT_PREVIEW
std::unique_ptr<SaveRevision::PersistentPreviewRuntime> persistent;
PersistentSaveBackup::Gate persistentBackup;
std::atomic<DWORD> persistentOwner{0};
std::atomic<bool> foreignPersistent{false};
bool PersistentOnOwner(){
    const auto owner=persistentOwner.load(std::memory_order_acquire);
    if(!owner)return false;
    if(owner!=GetCurrentThreadId()){foreignPersistent.store(true,std::memory_order_release);return false;}
    return persistent!=nullptr;
}
void PersistentPrepare(ULONGLONG serial,ULONGLONG tick,uint32_t /*nativeArg*/,uint32_t type,int32_t detail,bool flag){
    if(!PersistentOnOwner()||!persistent->Tracking())return;
    const bool manual=type==1&&detail==0;
    const bool automatic=type==2&&detail==3;
    if((!manual&&!automatic)||!flag||foreignPersistent.load()){persistent->Fail();DQB2Log::Write("SaveSession: unsupported native preparation refused");return;}
    if(persistent->PrepareBound(serial,automatic?SaveRevision::Type::Auto:SaveRevision::Type::Manual,tick))
        DQB2Log::Write("SaveSession: actual companion snapshot captured");
    else DQB2Log::Write("SaveSession: companion snapshot refused");
}
void PersistentSubmit(ULONGLONG parent,ULONGLONG tick,bool result){
    if(PersistentOnOwner()&&persistent->Tracking())persistent->Submit(parent,tick,result);
}
void PersistentPrepared(ULONGLONG serial,ULONGLONG tick,bool result){
    if(PersistentOnOwner()&&persistent->Tracking())persistent->Prepared(serial,tick,result);
}
#else
void PersistentPrepare(ULONGLONG,ULONGLONG,uint32_t,uint32_t,int32_t,bool){}
void PersistentSubmit(ULONGLONG,ULONGLONG,bool){}
void PersistentPrepared(ULONGLONG,ULONGLONG,bool){}
#endif
struct Event {
    std::atomic<bool> ready{false};
    ULONGLONG tick=0,serial=0,parent=0;
    DWORD tid=0;
    uint32_t caller=0,b=0,c=0;
    int32_t detail=0;
    uint32_t extra=0;
    bool entry=false,result=false,preparation=false,flag=false;
};
constexpr unsigned Capacity=256;
Event events[Capacity]{};
std::atomic<ULONGLONG> next{0},flushed{0};
std::atomic<ULONGLONG> sequence{1};
std::atomic<bool> lost{false};
ULONGLONG drained=0;bool lossReported=false;
SRWLOCK drainLock=SRWLOCK_INIT;
void Record(ULONGLONG serial,bool entry,uint32_t caller,uint32_t b,uint32_t c,bool result,bool preparation=false,int32_t detail=0,uint32_t extra=0,bool flag=false){
    auto i=next.load(std::memory_order_relaxed);
    for(;;){
        const auto consumed=flushed.load(std::memory_order_acquire);
        if(i<consumed){i=next.load(std::memory_order_relaxed);continue;}
        if(i-consumed>=Capacity){lost.store(true,std::memory_order_release);return;}
        if(next.compare_exchange_weak(i,i+1,std::memory_order_relaxed))break;
    }
    auto& e=events[i%Capacity];e.tick=GetTickCount64();e.serial=serial;e.tid=GetCurrentThreadId();
    e.entry=entry;e.caller=caller;e.b=b;e.c=c;e.result=result;e.parent=preparationSerial;e.preparation=preparation;e.detail=detail;e.extra=extra;e.flag=flag;e.ready.store(true,std::memory_order_release);
}
bool __fastcall Observe(void* context,void* serializer,uint32_t b,uint32_t c){
    const auto address=reinterpret_cast<uintptr_t>(_ReturnAddress());
    const uint32_t caller=imageBase&&address>=imageBase+0x1000&&address<imageBase+0xe6c581?static_cast<uint32_t>(address-imageBase):0;
    const auto before=GetLastError();
    const auto serial=sequence.fetch_add(1,std::memory_order_relaxed);
    Record(serial,true,caller,b,c,false);SetLastError(before);
    const bool result=g_original(context,serializer,b,c);
    const auto after=GetLastError();Record(serial,false,caller,b,c,result);
    try{ShadowSubmit(preparationSerial,GetTickCount64(),result);PersistentSubmit(preparationSerial,GetTickCount64(),result);}catch(...){if(ShadowOnOwner())shadow->Invalidate();}
    SetLastError(after);
    return result;
}
// Entry precedes the verified native serializer preparation; the primary
// unwind record and six-argument callsite were checked against runtime code.
bool __fastcall ObservePreparation(void* context,uint32_t slot,uint32_t arg3,uint32_t type,int32_t detail,bool flag){
    const auto before=GetLastError();
    const auto address=reinterpret_cast<uintptr_t>(_ReturnAddress());
    const uint32_t caller=imageBase&&address>=imageBase+0x1000&&address<imageBase+0xe6c581?static_cast<uint32_t>(address-imageBase):0;
    const auto serial=sequence.fetch_add(1,std::memory_order_relaxed);
    const auto outer=preparationSerial;
    preparationSerial=serial;
    Record(serial,true,caller,slot,type,false,true,detail,arg3,flag);
    try{ShadowPrepare(serial,GetTickCount64(),slot,type,detail,flag);PersistentPrepare(serial,GetTickCount64(),slot,type,detail,flag);}catch(...){if(ShadowOnOwner())shadow->Invalidate();}
    SetLastError(before);
    const bool result=g_prepare(context,slot,arg3,type,detail,flag);
    const auto after=GetLastError();
    Record(serial,false,caller,slot,type,result,true,detail,arg3,flag);
    try{ShadowPrepared(serial,GetTickCount64(),result);PersistentPrepared(serial,GetTickCount64(),result);}catch(...){if(ShadowOnOwner())shadow->Invalidate();}
    preparationSerial=outer;
    SetLastError(after);return result;
}
bool Matches(const void* p,const unsigned char* expected,size_t length){
    __try{return std::memcmp(p,expected,length)==0;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
}
void Install(){
    if(!GameProfile::ExactEu())return;
    const auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if(!base)return;
    constexpr uintptr_t entry=0xaeae70;
    static constexpr unsigned char prologue[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x20};
    static constexpr unsigned char mode4[]={0xc7,0x43,0x18,0x04,0,0,0};
    static constexpr unsigned char mode1[]={0xc7,0x43,0x18,0x01,0,0,0};
    static constexpr unsigned char submit[]={0xe8,0x18,0x38,0x55,0xff};
    if(!Matches(reinterpret_cast<void*>(base+entry),prologue,sizeof(prologue))||
       !Matches(reinterpret_cast<void*>(base+0xaeaeaa),mode4,sizeof(mode4))||
       !Matches(reinterpret_cast<void*>(base+0xaeaeb3),mode1,sizeof(mode1))||
       !Matches(reinterpret_cast<void*>(base+0xaeaee0),submit,sizeof(submit))){
        DQB2Log::Write("SaveStartProbe: exact runtime signature refused");return;
    }
    imageBase=base;
    auto* target=reinterpret_cast<void*>(base+entry);
    if(MH_CreateHook(target,&Observe,reinterpret_cast<void**>(&g_original))!=MH_OK){
        DQB2Log::Write("SaveStartProbe: hook creation refused");return;
    }
    // The overlay owns MH_EnableHook. No game callback is invoked here.
    DQB2Log::Write("SaveStartProbe: verified save submission trace created (development only)");
    constexpr uintptr_t prepare=0x712a00;
    static constexpr unsigned char prepareHead[]={0x40,0x56,0x57,0x41,0x55,0x41,0x56,0xb8,0x98,0x28,0,0,0xe8,0x77,0x33,0x91,0xff,0x48,0x2b,0xe0};
    static constexpr unsigned char prepareCall[]={0xe8,0x19,0x73,0x90,0xff};
    static constexpr unsigned char submitCall[]={0xff,0x90,0x98,0,0,0};
    static constexpr unsigned char sixArgCaller[]={0xe8,0x20,0x3f,0x5b,0xff};
    if(!Matches(reinterpret_cast<void*>(base+prepare),prepareHead,sizeof(prepareHead))||
       !Matches(reinterpret_cast<void*>(base+0x712b43),prepareCall,sizeof(prepareCall))||
       !Matches(reinterpret_cast<void*>(base+0x713828),submitCall,sizeof(submitCall))||
       !Matches(reinterpret_cast<void*>(base+0xa60302),sixArgCaller,sizeof(sixArgCaller))){
        DQB2Log::Write("SaveStartProbe: early preparation signature refused");return;
    }
    if(MH_CreateHook(reinterpret_cast<void*>(base+prepare),&ObservePreparation,reinterpret_cast<void**>(&g_prepare))!=MH_OK){
        DQB2Log::Write("SaveStartProbe: early preparation hook refused");return;
    }
    DQB2Log::Write("SaveStartProbe: verified early preparation trace created (development only)");
}
void BindShadow(const SaveRevision::VerifiedLoad& load){
    if(!GameProfile::ExactEu()||!g_prepare||!g_original)return;
#ifdef DQB2_ENABLE_PERSISTENT_PREVIEW
    if(!persistentOwner.load()||PersistentOnOwner()){
        try{
            if(persistent)persistent->EndWorld();
            persistent.reset();persistentOwner.store(0,std::memory_order_release);foreignPersistent.store(false);
#ifdef DQB2_ENABLE_PERSISTENT_BETA
            if(load.scope.Valid()){
#else
            if(load.scope.slot==DQB2_PERSISTENT_PREVIEW_SLOT){
#endif
                persistent=std::make_unique<SaveRevision::PersistentPreviewRuntime>();
                persistentBackup.Reset();persistent->Bind(load);persistentOwner.store(GetCurrentThreadId(),std::memory_order_release);
#ifdef DQB2_ENABLE_PERSISTENT_BETA
                DQB2Log::Write("SaveSession: explicit persistent beta available for verified world");
#else
                DQB2Log::Write("SaveSession: explicit persistent preview available for isolated test slot");
#endif
            }
        }catch(...){persistent.reset();persistentOwner.store(0);}
    }
#endif
    if(shadowOwner.load()&&shadowOwner.load()!=GetCurrentThreadId()){foreignShadow.store(true);return;}
    try{
        shadowOwner.store(0,std::memory_order_release);
        shadow=std::make_unique<SaveRevision::SessionCoordinator>(SaveRevision::Catalog{});
        foreignShadow.store(false);
        // Synthetic, ephemeral baseline only; this is not user-authorized
        // activation or migration of real mod states.
        if(shadow->BeginFresh(load,std::string(32,'a'),SaveRevision::Json::object(),[](const auto&){return true;})){
            shadowOwner.store(GetCurrentThreadId(),std::memory_order_release);
            DQB2Log::Write("SaveSession: shadow bound to verified native world");
        }
    }catch(...){shadow.reset();shadowOwner.store(0);}
}
void FinishShadow(const std::optional<SaveRevision::VerifiedWrite>& write,bool inGame){
#ifdef DQB2_ENABLE_PERSISTENT_PREVIEW
    if(PersistentOnOwner()){
        try{
            if(foreignPersistent.load()||lost.load())persistent->Fail();
            if(write&&persistent->Tracking()&&persistent->Healthy()){
                const bool ok=persistent->Complete(write->boundary,write->fingerprint);
                DQB2Log::Write("SaveSession: durable companion transaction %s",ok?"verified":"refused");
            }
            if(!inGame){persistent->EndWorld();persistentOwner.store(0,std::memory_order_release);persistent.reset();}
            else persistent->Update(GetTickCount64(),ArchiveTrace::WriteEvidenceHealthy());
        }catch(...){if(persistent){persistent->Fail();persistent->DrainFailure();}}
    }
#endif
    if(!shadowOwner.load())return;
    if(shadowOwner.load()!=GetCurrentThreadId()){foreignShadow.store(true);return;}
    try{
        if(foreignShadow.load()||lost.load())shadow->Invalidate();
        if(write&&shadow->Ready()){
            auto started=write->boundary;started.signal=SaveRevision::Signal::Started;started.endTick=0;
            const bool ok=shadow->WriteStarted(started)&&shadow->Complete(write->boundary,write->fingerprint,[](const auto&){return true;});
            DQB2Log::Write("SaveSession: shadow transaction %s",ok?"verified":"refused");
        }
        if(!inGame){shadow->EndWorld();shadowOwner.store(0,std::memory_order_release);shadow.reset();}
        else shadow->Expire(GetTickCount64());
    }catch(...){if(shadow)shadow->Invalidate();}
}
bool PersistentAvailable(){
#ifdef DQB2_ENABLE_PERSISTENT_PREVIEW
    return PersistentOnOwner()&&!foreignPersistent.load()&&ArchiveTrace::WriteEvidenceHealthy()&&persistent->Available();
#else
    return false;
#endif
}
bool PersistentHealthy(){
#ifdef DQB2_ENABLE_PERSISTENT_PREVIEW
    return PersistentOnOwner()&&!foreignPersistent.load()&&persistent->Healthy();
#else
    return false;
#endif
}
bool PersistentBusy(){
#ifdef DQB2_ENABLE_PERSISTENT_PREVIEW
    return PersistentOnOwner()&&persistent->Busy();
#else
    return false;
#endif
}
bool AuthorizePersistent(IDQB2Mod& mod,const std::wstring& modsDir,bool allowFresh){
#ifdef DQB2_ENABLE_PERSISTENT_PREVIEW
    auto* control=RevisionPackageControl(&mod);
    if(!control||!PersistentAvailable()||PersistentBusy())return false;
#ifdef DQB2_ENABLE_PERSISTENT_BETA
    if(!persistentBackup.Ensure([&](){
        const bool ok=ArchiveTrace::BackupVerifiedWorld(modsDir);
        DQB2Log::Write(ok?"SaveSession: verified local backup complete before activation":"SaveSession: verified local backup refused; no persistent activation");
        return ok;
    }))return false;
#endif
    return PersistentAvailable()&&persistent->Arm(modsDir,mod.GetId(),mod.GetVersion(),*control,allowFresh);
#else
    (void)mod;(void)modsDir;(void)allowFresh;return false;
#endif
}
bool DisarmPersistent(const std::string& id){
#ifdef DQB2_ENABLE_PERSISTENT_PREVIEW
    return PersistentOnOwner()&&persistent->Disarm(id);
#else
    (void)id;return false;
#endif
}
void Flush(){
    if(!TryAcquireSRWLockExclusive(&drainLock))return;
    const auto count=next.load(std::memory_order_acquire);
    while(drained<count){
        auto& e=events[drained%Capacity];if(!e.ready.load(std::memory_order_acquire))break;
        if(e.preparation){
            DQB2Log::Write("SaveStartProbe tick=%llu serial=%llu thread=%lu kind=prepare event=%s callerRva=%08X slotArg=%u typeArg=%u detail=%d arg3=%u flag=%d result=%d",
              e.tick,e.serial,e.tid,e.entry?"entry":"return",e.caller,e.b,e.c,e.detail,e.extra,int(e.flag),int(e.result));
        }else{
            DQB2Log::Write("SaveStartProbe tick=%llu serial=%llu parent=%llu thread=%lu kind=submit event=%s callerRva=%08X count=%u mode=%u result=%d",
              e.tick,e.serial,e.parent,e.tid,e.entry?"entry":"return",e.caller,e.b,e.c,int(e.result));
        }
        e.ready.store(false,std::memory_order_relaxed);
        flushed.store(++drained,std::memory_order_release);
    }
    if(lost.load(std::memory_order_acquire)&&!lossReported){DQB2Log::Write("SaveStartProbe: trace capacity exceeded; candidate evidence incomplete");lossReported=true;}
    ReleaseSRWLockExclusive(&drainLock);
}
}
#else
namespace SaveStartProbe {void Install(){} void Flush(){} void BindShadow(const SaveRevision::VerifiedLoad&){} void FinishShadow(const std::optional<SaveRevision::VerifiedWrite>&,bool){} bool PersistentAvailable(){return false;} bool PersistentHealthy(){return false;} bool PersistentBusy(){return false;} bool AuthorizePersistent(IDQB2Mod&,const std::wstring&,bool){return false;} bool DisarmPersistent(const std::string&){return false;}}
#endif
