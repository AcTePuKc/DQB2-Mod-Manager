#include "../src/save_revision_tracker.h"
#include <array>
#include <cassert>
#include <cstdio>
using namespace SaveRevision;
using Batch=std::array<Event,6>;
const Binding b{91,11,2};
Batch Pattern(Type t,std::uint64_t start=100000){
    const auto common=t==Type::Manual?File::ManualCommon:File::AutoCommon;
    const auto stage=t==Type::Manual?File::ManualStage:File::AutoStage;
    const int island=t==Type::Manual?2:-1;
    auto e=[&](int n,File f,Op op,Mode mode,int st,std::uint64_t bytes){
        Event v{};v.binding=b;v.tick=start+1000*n;v.thread=41468;v.handle=500+(n/2);
        v.file=f;v.op=op;v.mode=mode;v.stage=st;v.bytes=bytes;v.writes=op==Op::Close?1:0;return v;
    };
    const auto c=t==Type::Manual?251000:250000;
    const auto s=t==Type::Manual?5210000:5200000;
    return {e(0,common,Op::Open,Mode::CreateAlways,-1,0),e(1,common,Op::Close,Mode::CreateAlways,-1,c),
        e(2,stage,Op::Open,Mode::CreateAlways,island,0),e(3,stage,Op::Close,Mode::CreateAlways,island,s),
        e(4,common,Op::Open,Mode::OpenAlways,-1,0),e(5,common,Op::Close,Mode::OpenAlways,-1,64)};
}
Result Replay(BoundaryTracker& tracker,const Batch& p){
    Result r{};for(auto& e:p){auto q=tracker.Observe(e);if(q.signal!=Signal::None)r=q;}return r;
}
void Rejects(Batch p){
    BoundaryTracker t;t.BeginVerifiedWorld(b);int complete=0;
    for(auto& e:p)if(t.Observe(e).signal==Signal::Candidate)++complete;
    assert(!complete&&t.IsPoisoned());
    assert(Replay(t,Pattern(Type::Manual,900000)).signal==Signal::None);
}
int main(){
    BoundaryTracker t;t.BeginVerifiedWorld(b);
    auto a=Pattern(Type::Auto);auto m=Pattern(Type::Manual,150000);
    auto r=Replay(t,a);assert(r.signal==Signal::Candidate&&r.type==Type::Auto&&r.stage==-1&&r.commonBytes==250000&&r.stageBytes==5200000);
    r=Replay(t,m);assert(r.signal==Signal::Candidate&&r.type==Type::Manual&&r.stage==2&&r.commonBytes==251000&&r.stageBytes==5210000);
    // Recorded ordinary autosave and subsequent manual save, same world.
    t.BeginVerifiedWorld(b);assert(t.Observe(a[0]).signal==Signal::Started);assert(t.Observe(a[1]).signal==Signal::None);
    assert(t.Observe(m[0]).signal==Signal::Rejected); // travel: isolated auto common + manual
    for(auto& e:m)assert(t.Observe(e).signal!=Signal::Candidate);
    // Title previews never identify a save or complete a write.
    t.BeginVerifiedWorld(b);Event preview{};preview.mode=Mode::Read;preview.bytes=174592;preview.reads=1;
    assert(t.Observe(preview).signal==Signal::None);assert(Replay(t,a).signal==Signal::Candidate);
    auto x=m;x[3].error=5;Rejects(x);
    x=m;x[3].uncertain=1;Rejects(x);
    x=m;x[3].writes=2;Rejects(x);
    x=m;x[5].bytes=63;Rejects(x);
    x=m;x[5].bytes=65;Rejects(x);
    x=m;x[1].bytes=174592;Rejects(x);
    x=m;x[3].bytes=0;Rejects(x);
    x=m;x[3].handle++;Rejects(x);
    x=m;x[3].thread++;Rejects(x);
    x=m;x[3].stage++;Rejects(x);
    x=m;x[2].binding.slot=1;Rejects(x);
    x=m;x[2].binding.privateRoot++;Rejects(x);
    x=m;x[2].binding.worldEpoch++;Rejects(x);
    x=m;x[4].tick+=30001;Rejects(x);
    x=m;x[2].tick=x[0].tick-1;Rejects(x);
    x=m;x[2].file=File::AutoStage;Rejects(x);
    x=m;x[2].op=Op::Move;Rejects(x);
    x=m;x[2].op=Op::Delete;Rejects(x);
    x=m;x[2].op=Op::Loss;Rejects(x);
    x=m;x[2]=x[4];Rejects(x); // no stage
    t.BeginVerifiedWorld(b);for(int i=0;i<5;i++)assert(t.Observe(m[i]).signal!=Signal::Candidate);
    assert(t.Invalidate().signal==Signal::Rejected);assert(t.Observe(m[5]).signal==Signal::None);
    t.BeginVerifiedWorld({});assert(Replay(t,m).signal==Signal::None);
    t.BeginVerifiedWorld(b);assert(Replay(t,m).signal==Signal::Candidate);
    std::puts("PASS: ordinary manual/autosave candidates; compound travel, missing/reordered/failed IO, ambiguity, identity, timeout, loss and preview guards");
}
