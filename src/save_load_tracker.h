#pragma once
// Candidate recognition from already-correlated native read handles.
// No gameplay state or native files are accessed here. The producer must
// verify the root namespace, exact file size and single offset-zero read
// using the real opened file handle, not path timestamps or total bytes.
#include "save_revision_tracker.h"

namespace SaveRevision {
struct LoadRead {
    Event event{}; // close matched to its unique open serial (not a reusable HANDLE)
    std::uint64_t fileBytes=0;
    bool exactOffsetZeroRead=false;
};
struct LoadResult {
    Signal signal=Signal::None;
    Type type=Type::Manual;
    Binding binding{};
    int stage=-1;
    std::uint64_t commonBytes=0,stageBytes=0,startTick=0,endTick=0;
};
class LoadTracker {
    enum class Phase { Idle, Stage, World, Rejected, Finished };
    Phase phase_=Phase::Rejected;
    Binding found_{};
    Type type_=Type::Manual;
    std::uint64_t epoch_=0, start_=0, last_=0, common_=0, stageBytes_=0;
    std::uint64_t commonHandle_=0;
    std::uint32_t thread_=0;
    int stage_=-1;
    static constexpr std::uint64_t MaxLoadMs=120000;
    static constexpr std::uint64_t PreviewBytes=174592;
    static bool Common(File f){return f==File::ManualCommon||f==File::AutoCommon;}
    static bool Same(Binding a,Binding b){
        return a.privateRoot==b.privateRoot&&a.slot==b.slot&&a.worldEpoch==b.worldEpoch;
    }
    LoadResult Reject(){
        phase_=Phase::Rejected;
        return {Signal::Rejected,type_,found_,stage_,common_,stageBytes_,start_,last_};
    }
public:
    // New title/load selection epoch, independently observed. Do not use the
    // player's name, guessed memory slot, or file timestamps to call this.
    void BeginTitle(std::uint64_t epoch){
        *this=LoadTracker{};
        epoch_=epoch;
        if(epoch)phase_=Phase::Idle;
    }
    LoadResult Invalidate(){return Reject();}
    bool Poisoned()const{return phase_==Phase::Rejected;}
    LoadResult Observe(const LoadRead& observation){
        const auto& e=observation.event;
        if(phase_==Phase::Rejected||phase_==Phase::Finished)return {};
        if(e.op==Op::Loss||e.op==Op::Move||e.op==Op::Delete)return Reject();
        if(e.op!=Op::Close||e.mode!=Mode::Read||e.writes)return Reject();
        if(e.tick<last_)return Reject();
        last_=e.tick;
        if(phase_!=Phase::Idle&&e.tick-start_>MaxLoadMs)return Reject();
        // Successful zero-byte metadata probes are not load reads. A failed
        // optional-file probe may occur on the title screen before selection.
        if(!e.bytes&&!e.reads&&!e.uncertain){
            if(!e.error||phase_==Phase::Idle)return {};
            return Reject();
        }
        if(!e.binding.Known()||e.binding.worldEpoch!=epoch_||!e.thread||!e.handle||
            e.error||e.uncertain||e.reads!=1||!observation.exactOffsetZeroRead)return Reject();
        // The fixed-size prefix is observed during title list refresh. It is
        // never proof of a load, even if a damaged file has this exact size.
        if(phase_==Phase::Idle&&Common(e.file)&&e.bytes==PreviewBytes)return {};
        if(e.bytes!=observation.fileBytes)return Reject();
        if(phase_==Phase::Idle){
            if(!Common(e.file)||e.stage!=-1||e.bytes<=PreviewBytes)return Reject();
            found_=e.binding;type_=e.file==File::ManualCommon?Type::Manual:Type::Auto;
            start_=e.tick;common_=e.bytes;thread_=e.thread;commonHandle_=e.handle;
            phase_=Phase::Stage;return {Signal::Started,type_,found_,-1,common_,0,start_,0};
        }
        if(phase_==Phase::Stage){
            const auto expected=type_==Type::Manual?File::ManualStage:File::AutoStage;
            if(!Same(e.binding,found_)||e.thread!=thread_||e.handle==commonHandle_||
                e.file!=expected||e.bytes<=64||
                (type_==Type::Manual?(e.stage<0||e.stage>99):e.stage!=-1))return Reject();
            stage_=e.stage;stageBytes_=e.bytes;phase_=Phase::World;return {};
        }
        // Any further content read before world entry makes selection ambiguous.
        return Reject();
    }
    // Independently detected actual world entry after the matching read pair.
    // stage is verified native stage index for manual loads, -1 for auto.
    LoadResult EnterWorld(std::uint64_t tick,Binding b,int verifiedStage){
        if(phase_!=Phase::World||!Same(b,found_)||tick<last_||
            tick-start_>MaxLoadMs||verifiedStage!=stage_)return Reject();
        phase_=Phase::Finished;
        return {Signal::Candidate,type_,found_,stage_,common_,stageBytes_,start_,tick};
    }
};
} // namespace SaveRevision
