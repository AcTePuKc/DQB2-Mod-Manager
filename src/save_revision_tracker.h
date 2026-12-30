#pragma once
// Offline prototype. No game integration or direct filesystem access.
// A completed pattern is a *candidate* until exact on-disk revisions and
// the native world transition have been independently verified.
#include <cstdint>

namespace SaveRevision {
enum class File { ManualCommon, ManualStage, AutoCommon, AutoStage, Other };
enum class Op { Open, Close, Delete, Move, Loss };
enum class Mode { Read, CreateAlways, OpenAlways, Other };
enum class Signal { None, Started, Candidate, Rejected };
enum class Type { Manual, Auto };
struct Binding {
    std::uint64_t privateRoot=0, worldEpoch=0;
    int slot=-1;
    bool Known() const { return privateRoot && worldEpoch && slot>=0 && slot<3; }
};
struct Event {
    Binding binding{};
    std::uint64_t tick=0, handle=0;
    std::uint32_t thread=0;
    File file=File::Other;
    Op op=Op::Open;
    Mode mode=Mode::Other;
    int stage=-1; // STGDATnn only. Auto stage is a separate fixed filename.
    std::uint64_t bytes=0;
    unsigned writes=0, reads=0, uncertain=0, error=0;
};
struct Result {
    Signal signal=Signal::None;
    Type type=Type::Manual;
    Binding binding{};
    int stage=-1;
    std::uint64_t commonBytes=0, stageBytes=0, startTick=0, endTick=0;
};
class BoundaryTracker {
    enum class Phase { Idle, CommonClose, StageOpen, StageClose, HeaderOpen, HeaderClose };
    Binding binding_{};
    Phase phase_=Phase::Idle;
    bool poisoned_=true;
    Type type_=Type::Manual;
    std::uint64_t handle_=0, started_=0, common_=0, stageBytes_=0, lastTick_=0;
    std::uint32_t thread_=0;
    int stage_=-1;
    static constexpr std::uint64_t MaxTransactionMs=30000; // refuse unusual/slow cases, not a game guarantee
    static bool Same(Binding a,Binding b) {return a.privateRoot==b.privateRoot&&a.worldEpoch==b.worldEpoch&&a.slot==b.slot;}
    static bool Common(File f) {return f==File::ManualCommon||f==File::AutoCommon;}
    File CommonFile() const {return type_==Type::Manual?File::ManualCommon:File::AutoCommon;}
    File StageFile() const {return type_==Type::Manual?File::ManualStage:File::AutoStage;}
    Result Reject() {
        poisoned_=true;phase_=Phase::Idle;
        return {Signal::Rejected,type_,binding_,stage_,common_,stageBytes_,started_,lastTick_};
    }
    bool Match(const Event& e,File file,Mode mode,Op op) const {
        return Same(e.binding,binding_)&&e.thread==thread_&&e.file==file&&e.mode==mode&&e.op==op&&e.handle!=0&&
            ((op==Op::Open&& !e.bytes&&!e.writes&&!e.reads)||(op==Op::Close&&e.handle==handle_&&e.writes==1&&!e.reads));
    }
    void Clear() {phase_=Phase::Idle;handle_=started_=common_=stageBytes_=lastTick_=0;thread_=0;stage_=-1;}
public:
    // Called only after independent evidence of actual native selected world.
    // Title previews, names and newest timestamps are NOT a binding.
    void BeginVerifiedWorld(Binding b) {binding_=b;Clear();poisoned_=!b.Known();}
    Result Invalidate() {return Reject();}
    bool IsPoisoned() const {return poisoned_;}
    bool IsIdle() const {return !poisoned_&&phase_==Phase::Idle;}
    Result Observe(const Event& e) {
        if(poisoned_)return {};
        if(e.op==Op::Loss||e.op==Op::Delete||e.op==Op::Move)return Reject();
        if(e.mode==Mode::Read) {
            // Read-only title previews are not evidence of load or save.
            // Caller must independently invalidate when a new load starts.
            return {};
        }
        if(!Same(e.binding,binding_)||!e.thread||!e.handle||e.error||e.uncertain||
            e.tick<lastTick_)return Reject();
        lastTick_=e.tick;
        if(phase_!=Phase::Idle&&e.tick-started_>MaxTransactionMs)return Reject();
        switch(phase_) {
        case Phase::Idle:
            if(e.op!=Op::Open||e.mode!=Mode::CreateAlways||!Common(e.file)||e.bytes||e.writes||e.reads||e.stage!=-1)return Reject();
            type_=e.file==File::ManualCommon?Type::Manual:Type::Auto;
            thread_=e.thread;handle_=e.handle;started_=e.tick;common_=stageBytes_=0;stage_=-1;phase_=Phase::CommonClose;
            return {Signal::Started,type_,binding_,stage_,0,0,started_,0};
        case Phase::CommonClose:
            if(!Match(e,CommonFile(),Mode::CreateAlways,Op::Close)||e.stage!=-1||e.bytes<=174592)return Reject();
            common_=e.bytes;phase_=Phase::StageOpen;return {};
        case Phase::StageOpen:
            if(!Match(e,StageFile(),Mode::CreateAlways,Op::Open)||
                (type_==Type::Manual?(e.stage<0||e.stage>99):e.stage!=-1))return Reject();
            stage_=e.stage;handle_=e.handle;phase_=Phase::StageClose;return {};
        case Phase::StageClose:
            if(!Match(e,StageFile(),Mode::CreateAlways,Op::Close)||e.stage!=stage_||e.bytes<=64)return Reject();
            stageBytes_=e.bytes;phase_=Phase::HeaderOpen;return {};
        case Phase::HeaderOpen:
            if(!Match(e,CommonFile(),Mode::OpenAlways,Op::Open)||e.stage!=-1)return Reject();
            handle_=e.handle;phase_=Phase::HeaderClose;return {};
        case Phase::HeaderClose:
            if(!Match(e,CommonFile(),Mode::OpenAlways,Op::Close)||e.stage!=-1||e.bytes!=64)return Reject();
            {Result result{Signal::Candidate,type_,binding_,stage_,common_,stageBytes_,started_,e.tick};phase_=Phase::Idle;return result;}
        }
        return Reject();
    }
};
} // namespace SaveRevision
