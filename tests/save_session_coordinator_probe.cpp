#include "../src/save_session_coordinator.h"
#include <cassert>
#include <cstdio>
using namespace SaveRevision;
static std::string hex(char c,std::size_t n=64){return std::string(n,c);}
static Fingerprint f(Type t,char a,char b){return {t,t==Type::Manual?2:-1,hex(a),hex(b),250000,5200000};}
static VerifiedLoad loaded(Binding b,Fingerprint fp){
    return {{Signal::Candidate,fp.type,b,fp.stage,fp.commonBytes,fp.stageBytes,1,2},{hex('a'),b.slot},fp};
}
static Result result(Signal s,Binding b,Fingerprint fp,std::uint64_t start=110){
    return {s,fp.type,b,fp.stage,fp.commonBytes,fp.stageBytes,start,s==Signal::Candidate?200u:0u};
}
int main(){
    const Binding b{123,1,2},b2{123,2,2},other{123,2,1};
    const auto base=f(Type::Manual,'1','2'),manual=f(Type::Manual,'3','4'),autosave=f(Type::Auto,'5','6');
    const Json empty=Json::object(),v1={{"life_sim",{{"births",1}}}},v2={{"quests",{{"completed",3}}}};
    Catalog durable; unsigned published=0;
    auto publish=[&](const Catalog& c){durable=Catalog::Parse(c.Serialize());++published;return true;};
    auto failPublish=[](const Catalog&){return false;};
    auto cap1=[&](Json& j){j=v1;return true;};
    auto cap2=[&](Json& j){j=v2;return true;};
    SessionCoordinator c(Catalog{});
    assert(!c.Open(loaded(b,base))&&!c.Ready());
    assert(!c.BeginFresh(loaded(b,base),hex('a',32),empty,failPublish)&&!c.Ready()&&published==0);
    assert(c.BeginFresh(loaded(b,base),hex('a',32),empty,publish)&&c.Ready()&&published==1);
    assert(durable.OpenVerified({hex('a'),2},b2,base)==empty);
    assert(c.Prepare(11,Type::Manual,2,100,cap1));
    assert(c.Submit(11,101,true)&&c.Prepared(11,102,true)&&c.WriteStarted(result(Signal::Started,b,manual)));
    // Live state can subsequently change: the pre-save immutable snapshot wins.
    assert(c.Complete(result(Signal::Candidate,b,manual),manual,publish)&&published==2);
    assert(c.Prepare(12,Type::Auto,2,100,cap2)&&c.Submit(12,101,true)&&c.Prepared(12,102,true));
    assert(c.WriteStarted(result(Signal::Started,b,autosave))&&c.Complete(result(Signal::Candidate,b,autosave),autosave,publish)&&published==3);
    assert(c.Open(loaded(b2,manual))==v1);
    assert(c.Open(loaded(b2,autosave))==v2);
    assert(c.Open(loaded(b2,base))==empty);
    assert(!c.Open(loaded(other,base))&&!c.Ready()); // copy/slot isolation
    assert(c.Open(loaded(b2,manual))==v1);
    // Cancelled preparation and no native submission are not a commit.
    assert(c.Prepare(13,Type::Manual,2,100,cap2)&&c.Prepared(13,101,false)&&c.Ready()&&published==3);
    // Different parent, wrong slot, signal loss and wrong stage reject.
    assert(c.Prepare(14,Type::Manual,2,100,cap1)&&!c.Submit(15,101,true)&&!c.Ready());
    assert(c.Open(loaded(b2,manual))==v1);
    assert(!c.Prepare(15,Type::Manual,1,100,cap1)&&!c.Ready());
    assert(c.Open(loaded(b2,manual))==v1);
    assert(c.Prepare(16,Type::Manual,2,100,cap1)&&c.Submit(16,101,true)&&c.Prepared(16,102,true));
    assert(c.WriteStarted(result(Signal::Started,b2,manual)));
    assert(!c.Complete(result(Signal::Candidate,b2,manual,111),manual,publish)&&published==3);
    assert(c.Open(loaded(b2,manual))==v1);
    assert(c.Prepare(17,Type::Manual,2,100,cap1)&&!c.Expire(30101)&&!c.Ready());
    assert(c.Open(loaded(b2,manual))==v1);
    assert(c.Prepare(18,Type::Manual,2,100,cap1)&&c.Submit(18,101,true)&&c.Prepared(18,102,true));
    assert(c.WriteStarted(result(Signal::Started,b2,manual))&&!c.Complete(result(Signal::Candidate,b2,manual),manual,failPublish)&&published==3);
    assert(c.Open(loaded(b2,manual))==v1);
    std::thread wrong([&]{assert(!c.Prepare(19,Type::Manual,2,100,cap1));});wrong.join();
    assert(!c.Ready()&&published==3);
    assert(c.Open(loaded(b2,manual))==v1);
    assert(c.Prepare(20,Type::Manual,2,100,cap1)&&!c.Prepare(21,Type::Manual,2,101,cap2)&&!c.Ready());
    c.EndWorld();
    assert(!c.Ready()&&published==3);
    std::puts("PASS: owner-bound preparation/submission/write correlation, baseline, immutable revision, atomic publish, stale/foreign/overlap refusal");
}
