#pragma once
#include "save_load_tracker.h"
#include "save_revision_catalog.h"
// Joins exact native buffer digests with an independently observed live-world
// transition. No filesystem access or mod activation. Missing evidence refuses.
namespace SaveRevision {
struct IdentityRead {
    LoadRead read;
    std::string rootSha,contentSha;
};
struct VerifiedLoad {
    LoadResult load;
    Scope scope;
    Fingerprint fingerprint;
};
class LoadIdentityTracker {
    LoadTracker tracker_;
    Binding binding_{};
    Type type_=Type::Manual;
    std::string root_,common_,stage_;
    bool started_=false;
public:
    void BeginTitle(std::uint64_t epoch){
        *this=LoadIdentityTracker{};
        tracker_.BeginTitle(epoch);
    }
    void Invalidate(){tracker_.Invalidate();}
    void Observe(const IdentityRead& r){
        const auto result=tracker_.Observe(r.read);
        if(result.signal==Signal::Rejected){Invalidate();return;}
        const auto& e=r.read.event;
        if(result.signal==Signal::Started){
            if(!IsHex(r.rootSha,64)||!IsHex(r.contentSha,64)){Invalidate();return;}
            started_=true;binding_=result.binding;type_=result.type;
            root_=r.rootSha;common_=r.contentSha;return;
        }
        if(started_&&e.bytes){
            if(e.file!=(type_==Type::Manual?File::ManualStage:File::AutoStage)||
                r.rootSha!=root_||!IsHex(r.contentSha,64)||!stage_.empty()){Invalidate();return;}
            stage_=r.contentSha;
        }
    }
    std::optional<VerifiedLoad> EnterWorld(std::uint64_t tick,int liveIsland){
        if(!started_||liveIsland<1||liveIsland>31||stage_.empty()){
            Invalidate();return {};
        }
        const auto r=tracker_.EnterWorld(tick,binding_,type_==Type::Manual?liveIsland:-1);
        if(r.signal!=Signal::Candidate)return {};
        Scope scope{root_,binding_.slot};
        Fingerprint f{r.type,r.stage,common_,stage_,r.commonBytes,r.stageBytes};
        if(!scope.Valid()||!f.Valid())return {};
        return VerifiedLoad{r,scope,f};
    }
};
}
