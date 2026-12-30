// Synthetic ABI/observer test. No game executable or saves are opened.
#define DQB2_ENABLE_SAVE_START_PROBE
#include "../src/save_start_probe.cpp"
#include <cassert>
#include <cstdio>
using namespace SaveStartProbe;
namespace {
unsigned calls=0;
bool __fastcall FakeNative(void* p,void* serializer,uint32_t b,uint32_t c){
    assert(p==reinterpret_cast<void*>(uintptr_t{0x1234})&&serializer==reinterpret_cast<void*>(uintptr_t{7})&&b==2&&c==3&&GetLastError()==17);
    ++calls;SetLastError(23);return calls%2!=0;
}
bool __fastcall FakePrepare(void* p,uint32_t slot,uint32_t arg3,uint32_t type,int32_t detail,bool flag){
    assert(p==reinterpret_cast<void*>(uintptr_t{0x1234})&&slot==2&&arg3==9&&type==4&&detail==-1&&flag&&GetLastError()==17);
    assert(preparationSerial!=0);
    return Observe(p,reinterpret_cast<void*>(uintptr_t{7}),2,3);
}

}
int main(){
    g_original=&FakeNative;
    SetLastError(17);assert(Observe(reinterpret_cast<void*>(uintptr_t{0x1234}),reinterpret_cast<void*>(uintptr_t{7}),2,3));assert(GetLastError()==23);
    SetLastError(17);assert(!Observe(reinterpret_cast<void*>(uintptr_t{0x1234}),reinterpret_cast<void*>(uintptr_t{7}),2,3));assert(GetLastError()==23);
    assert(next.load()==4&&events[0].entry&&!events[1].entry&&events[1].result&&events[0].serial==events[1].serial&&events[0].caller==0&&events[0].b==2&&events[0].c==3);
    assert(events[2].serial!=events[0].serial&&!events[3].result);
    g_prepare=&FakePrepare;
    SetLastError(17);assert(ObservePreparation(reinterpret_cast<void*>(uintptr_t{0x1234}),2,9,4,-1,true));
    assert(GetLastError()==23&&preparationSerial==0&&next.load()==8);
    assert(events[4].preparation&&events[4].entry&&events[4].detail==-1&&events[4].extra==9&&events[4].flag);
    assert(!events[5].preparation&&events[5].parent==events[4].serial&&events[6].parent==events[4].serial);
    assert(events[7].preparation&&!events[7].entry&&events[7].result&&events[7].serial==events[4].serial);
    // Exercise the real shadow callbacks with a disposable in-memory lineage.
    const SaveRevision::Binding binding{1,1,2};
    const SaveRevision::Scope scope{std::string(64,'a'),2};
    const SaveRevision::Fingerprint before{SaveRevision::Type::Manual,2,std::string(64,'1'),std::string(64,'2'),200000,200000};
    const SaveRevision::Fingerprint after{SaveRevision::Type::Manual,2,std::string(64,'3'),std::string(64,'4'),200000,200000};
    const SaveRevision::VerifiedLoad load{{SaveRevision::Signal::Candidate,SaveRevision::Type::Manual,binding,2,200000,200000,1,2},scope,before};
    shadow=std::make_unique<SaveRevision::SessionCoordinator>(SaveRevision::Catalog{});
    assert(shadow->BeginFresh(load,std::string(32,'a'),SaveRevision::Json::object(),[](const auto&){return true;}));
    shadowOwner.store(GetCurrentThreadId());
    const auto tick=GetTickCount64();
    ShadowPrepare(123,tick,2,1,0,true);ShadowSubmit(123,tick+1,true);ShadowPrepared(123,tick+2,true);
    const SaveRevision::VerifiedWrite written{{SaveRevision::Signal::Candidate,SaveRevision::Type::Manual,binding,2,200000,200000,tick+3,tick+4},scope,after};
    FinishShadow(written,true);assert(shadow&&shadow->Ready());
    const SaveRevision::Fingerprint autoPair{SaveRevision::Type::Auto,-1,std::string(64,'5'),std::string(64,'6'),200000,200000};
    ShadowPrepare(124,tick+10,2,2,3,true);ShadowSubmit(124,tick+11,true);ShadowPrepared(124,tick+12,true);
    const SaveRevision::VerifiedWrite automatic{{SaveRevision::Signal::Candidate,SaveRevision::Type::Auto,binding,-1,200000,200000,tick+13,tick+14},scope,autoPair};
    FinishShadow(automatic,true);assert(shadow&&shadow->Ready());
    FinishShadow({},false);assert(!shadow&&!shadowOwner.load());
    Flush();assert(drained==8&&!lost.load());
    for(unsigned round=0;round<3;++round){
        for(unsigned i=0;i<Capacity/2;++i){SetLastError(17);Observe(reinterpret_cast<void*>(uintptr_t{0x1234}),reinterpret_cast<void*>(uintptr_t{7}),2,3);assert(GetLastError()==23);}
        Flush();assert(!lost.load()&&drained==8+(round+1)*Capacity);
    }
    const auto prior=drained;
    for(unsigned i=0;i<Capacity;++i){SetLastError(17);Observe(reinterpret_cast<void*>(uintptr_t{0x1234}),reinterpret_cast<void*>(uintptr_t{7}),2,3);assert(GetLastError()==23);}
    assert(lost.load()&&calls==Capacity+3+3*Capacity/2);
    Flush();assert(drained==prior+Capacity&&lossReported);
    std::puts("PASS: diagnostic wrapper preserves arguments, return and last error; bounded trace loss detected");
}
