#include "../src/save_load_tracker.h"
#include "../src/save_revision_catalog.h"
#include "../src/save_load_identity.h"
#include <cassert>
#include <cstdio>
using namespace SaveRevision;
const Binding b{91,11,2};
LoadRead Read(File f,std::uint64_t bytes,std::uint64_t tick,unsigned handle,int stage=-1,Binding binding=b){
    Event e{};e.binding=binding;e.file=f;e.mode=Mode::Read;e.op=Op::Close;e.thread=77;
    e.handle=handle;e.bytes=bytes;e.reads=1;e.stage=stage;e.tick=tick;
    return {e,bytes,true};
}
void Rejects(LoadRead a,LoadRead s){
    LoadTracker t;t.BeginTitle(b.worldEpoch);
    t.Observe(a);t.Observe(s);
    assert(t.EnterWorld(1007000,b,s.event.stage).signal==Signal::Rejected&&t.Poisoned());
}
int main(){
    // Synthetic complete autosave load: sizes, worker and
    // relative intervals model the observed protocol. Root, epoch and handle IDs are
    // synthetic; exact offset and handle size evidence is still required.
    auto a=Read(File::AutoCommon,250000,1004500,1);
    auto s=Read(File::AutoStage,5200000,1005500,2);
    LoadTracker t;t.BeginTitle(11);
    auto preview=Read(File::ManualCommon,174592,1000000,3,-1,{91,11,0});
    preview.fileBytes=280000;
    assert(t.Observe(preview).signal==Signal::None);
    assert(t.Observe(a).signal==Signal::Started);
    assert(t.Observe(s).signal==Signal::None);
    auto loaded=t.EnterWorld(1007000,b,-1);
    assert(loaded.signal==Signal::Candidate&&loaded.type==Type::Auto&&loaded.commonBytes==250000&&loaded.stageBytes==5200000);
    auto m=Read(File::ManualCommon,251000,1004500,1);
    auto ms=Read(File::ManualStage,5210000,1005500,2,2);
    t.BeginTitle(11);t.Observe(m);t.Observe(ms);
    auto manual=t.EnterWorld(1007000,b,2);
    assert(manual.signal==Signal::Candidate&&manual.type==Type::Manual&&manual.stage==2);
    t.BeginTitle(11);t.Observe(m);t.Observe(ms);assert(t.EnterWorld(1007000,b,1).signal==Signal::Rejected);
    t.BeginTitle(11);t.Observe(preview);assert(t.EnterWorld(1007000,b,-1).signal==Signal::Rejected);
    t.BeginTitle(11);t.Observe(a);assert(t.EnterWorld(1007000,b,-1).signal==Signal::Rejected);
    auto x=s;x.event.binding.slot=1;Rejects(a,x);
    x=s;x.event.binding.privateRoot++;Rejects(a,x);
    x=s;x.event.binding.worldEpoch++;Rejects(a,x);
    x=s;x.event.thread++;Rejects(a,x);
    x=s;x.event.uncertain=1;Rejects(a,x);
    x=s;x.event.error=5;Rejects(a,x);
    x=s;x.event.reads=2;Rejects(a,x);
    x=s;x.event.writes=1;Rejects(a,x);
    x=s;x.event.handle=a.event.handle;Rejects(a,x);
    x=s;x.event.tick=a.event.tick-1;Rejects(a,x);
    x=s;x.event.tick=a.event.tick+120001;Rejects(a,x);
    x=s;x.fileBytes++;Rejects(a,x);
    x=s;x.exactOffsetZeroRead=false;Rejects(a,x);
    x=s;x.event.op=Op::Loss;Rejects(a,x);
    Rejects(a,ms);
    t.BeginTitle(11);t.Observe(a);t.Observe(s);assert(t.Observe(ms).signal==Signal::Rejected);
    t.BeginTitle(11);t.Observe(a);t.Observe(s);t.Invalidate();assert(t.EnterWorld(1007000,b,-1).signal==Signal::Rejected);

    // Candidate shape is not sufficient to restore state. Only an exact
    // independently hashed pair in the same active lineage is eligible.
    Scope scope{std::string(64,'a'),2};Catalog c;
    Fingerprint af{Type::Auto,-1,std::string(64,'1'),std::string(64,'2'),250000,5200000};
    Fingerprint mf{Type::Manual,2,std::string(64,'3'),std::string(64,'4'),251000,5210000};
    Json old={{"life_sim",{{"marker",1}}},{"quests",{{"marker",10}}}};
    Json newer={{"life_sim",{{"marker",2}}},{"quests",{{"marker",20}}}};
    assert(c.BeginFresh(scope,b,std::string(32,'a')));
    // A load candidate is deliberately a different type from a completed
    // save transaction. Durable snapshots are created only by saves.
    Result saveAuto{Signal::Candidate,Type::Auto,b,-1,250000,5200000,100,200};
    Result saveManual{Signal::Candidate,Type::Manual,b,2,251000,5210000,300,400};
    assert(c.RecordVerified(saveAuto,af,old));assert(c.RecordVerified(saveManual,mf,newer));
    c.EndWorld();
    assert(loaded.binding.slot==scope.slot&&loaded.type==af.type&&loaded.commonBytes==af.commonBytes&&loaded.stageBytes==af.stageBytes);
    assert(manual.binding.slot==scope.slot&&manual.type==mf.type&&manual.commonBytes==mf.commonBytes&&manual.stageBytes==mf.stageBytes);
    assert(c.OpenVerified(scope,{91,12,2},af)==old);
    assert(c.OpenVerified(scope,{91,13,2},mf)==newer);
    assert(c.OpenVerified(scope,{91,14,2},af)==old);
    af.stageSha=std::string(64,'5');
    assert(!c.OpenVerified(scope,{91,15,2},af)&&!c.Bound());
    // Private root and content identities must follow the exact matched
    // native reads and never be reconstructed from file name or size.
    LoadIdentityTracker identity;const std::string rootHash(64,'a'),commonHash(64,'b'),stageHash(64,'c');
    identity.BeginTitle(11);identity.Observe({preview,rootHash,{}});
    identity.Observe({m,rootHash,commonHash});identity.Observe({ms,rootHash,stageHash});
    auto verified=identity.EnterWorld(1007000,2);
    assert(verified&&verified->scope.root==rootHash&&verified->fingerprint.commonSha==commonHash&&verified->fingerprint.stageSha==stageHash);
    identity.BeginTitle(11);identity.Observe({a,rootHash,commonHash});identity.Observe({s,rootHash,stageHash});
    verified=identity.EnterWorld(1007000,2);assert(verified&&verified->fingerprint.type==Type::Auto);
    identity.BeginTitle(11);identity.Observe({m,rootHash,commonHash});identity.Observe({ms,std::string(64,'e'),stageHash});
    assert(!identity.EnterWorld(1007000,2));
    identity.BeginTitle(11);identity.Observe({a,rootHash,commonHash});identity.Observe({s,rootHash,{}});
    assert(!identity.EnterWorld(1007000,2));
    identity.BeginTitle(11);identity.Observe({m,rootHash,commonHash});identity.Observe({ms,rootHash,stageHash});
    assert(!identity.EnterWorld(1007000,3));
    std::puts("PASS: exact candidate reads, private identity, preview exclusion, auto/manual/auto markers and ambiguous load refusal");
}
