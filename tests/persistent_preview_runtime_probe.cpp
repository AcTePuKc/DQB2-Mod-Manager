#include "../src/persistent_preview_runtime.h"
#include <cassert>
#include <cstdio>
using namespace SaveRevision;
struct TestControl : IRevisionPackageControl {
    bool armed=false,active=false;
    Json data=Json::object();
    bool Authorize(const Json* snapshot)override{if(armed)return false;armed=true;data=snapshot?*snapshot:Json::object();return true;}
    void Revoke()override{armed=false;active=false;}
    bool Active()const override{return armed&&active;}
    bool Capture(Json& snapshot)const override{if(!Active())return false;snapshot=data;return true;}
};
static Fingerprint fp(Type type,char a,char b){return {type,type==Type::Manual?2:-1,std::string(64,a),std::string(64,b),250000,5200000};}
static VerifiedLoad load(Binding binding,Fingerprint f){return {{Signal::Candidate,f.type,binding,f.stage,f.commonBytes,f.stageBytes,10,20},{std::string(64,'a'),binding.slot},f};}
static Result done(Binding b,Fingerprint f){return {Signal::Candidate,f.type,b,f.stage,f.commonBytes,f.stageBytes,110,200};}
int main(int argc,char** argv){
    assert(argc==2);const auto root=std::filesystem::absolute(argv[1]);assert(std::filesystem::create_directory(root));
    const Binding b{1,2,2},b2{1,3,2},copy{1,4,1};
    const auto base=fp(Type::Manual,'1','2'),manual=fp(Type::Manual,'3','4'),automatic=fp(Type::Auto,'5','6');
    TestControl life,quests;
    PersistentPreviewRuntime live;
    assert(live.Bind(load(b,base)));
    assert(!live.Arm(root,"life","1",life,false)&&!life.armed);
    assert(live.Arm(root,"life","1",life,true)&&live.Arm(root,"quests","1",quests,true));
    life.active=quests.active=true;life.data={{"day",10}};quests.data={{"completed",5}};
    assert(live.PrepareBound(12,Type::Manual,100)&&live.Busy()&&!live.Disarm("life"));
    life.data={{"day",11}};quests.data={{"completed",6}}; // after initial capture
    assert(live.Submit(12,101,true)&&live.Prepared(12,102,true)&&live.Complete(done(b,manual),manual));
    assert(live.Disarm("quests")&&!quests.Active()&&!live.Arm(root,"quests","1",quests,true)); // no stale reuse
    assert(live.PrepareBound(13,Type::Auto,100)&&live.Submit(13,101,true)&&live.Prepared(13,102,true)&&live.Complete(done(b,automatic),automatic));
    live.EndWorld();assert(!life.Active()&&!quests.Active());
    PersistentPreviewRuntime restored;assert(restored.Bind(load(b2,manual)));
    assert(restored.Arm(root,"life","1",life,false)&&life.data==Json({{"day",10}}));
    assert(restored.Arm(root,"quests","1",quests,false)&&quests.data==Json({{"completed",5}}));
    restored.EndWorld();assert(restored.Bind(load(b2,automatic)));
    assert(restored.Arm(root,"life","1",life,false)&&life.data==Json({{"day",11}}));
    assert(!restored.Arm(root,"quests","1",quests,false)); // disabled mod not carried
    restored.EndWorld();assert(restored.Bind(load(copy,manual)));
    assert(!restored.Arm(root,"life","1",life,false));restored.EndWorld(); // copied slot not adopted
    assert(restored.Bind(load(b2,manual))&&!restored.Arm(root,"life","2",life,false)); // incompatible codec version
    restored.EndWorld();assert(restored.Bind(load(b2,manual))&&restored.Arm(root,"life","1",life,false));life.active=true;
    assert(restored.PrepareBound(14,Type::Manual,100)&&!restored.Submit(99,101,true)); // no unloading inside hook
    assert(life.Active());restored.Update(102,true);assert(!life.Active()&&!restored.Healthy());
    restored.EndWorld();
    // Capture from the verified world, not the ambiguous native argument.
    // A complete write targeting another slot must still never publish.
    assert(restored.Bind(load(b2,manual))&&restored.Arm(root,"life","1",life,false));life.active=true;
    assert(restored.PrepareBound(15,Type::Manual,100)&&restored.Submit(15,101,true)&&restored.Prepared(15,102,true));
    const auto other=fp(Type::Manual,'7','8');
    assert(!restored.Complete(done(Binding{1,3,1},other),other)&&!restored.Healthy());
    restored.Update(201,true);assert(!life.Active());restored.EndWorld();
    assert(restored.Bind(load(b2,manual))&&restored.Arm(root,"life","1",life,false)&&life.data==Json({{"day",10}}));
    restored.EndWorld();
    std::puts("PASS: opt-in bound packages, durable manual/auto isolation, exact restore, disabled omission, version/copy refusal, deferred revocation");
}
