#include "mod_manager.h"
#include <cassert>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>
struct ProbeMod:IDQB2Mod{
 ModResolution::Mod spec;std::vector<std::string>& events;bool fail=false;
 ProbeMod(std::string id,std::vector<std::string>& e,int priority=0):events(e){spec.id=std::move(id);spec.version="1.0.0";spec.priority=priority;}
 std::string GetId()const override{return spec.id;}std::string GetName()const override{return spec.id;}std::string GetVersion()const override{return spec.version;}std::string GetAuthor()const override{return "probe";}std::string GetDescription()const override{return "probe";}
 ModResolution::Mod GetLoadSpec()const override{return spec;}
 void OnEnable()override{events.push_back("+"+spec.id);if(fail)m_enabled=false;}void OnDisable()override{events.push_back("-"+spec.id);}
};
struct ModManagerPlanProbe{
 static void Run(){
   ModManager m;std::vector<std::string> events;
   auto a=std::make_unique<ProbeMod>("dependent",events,-100);a->spec.requires.push_back({"provider","1.0","2.0"});
   auto b=std::make_unique<ProbeMod>("provider",events,90);auto c=std::make_unique<ProbeMod>("other",events,100);
   m.m_mods.push_back(std::move(a));m.m_mods.push_back(std::move(b));m.m_mods.push_back(std::move(c));m.m_requested={{"dependent",true},{"provider",true},{"other",true}};
   m.ApplyDependencyPlan();assert((events==std::vector<std::string>{"+provider","+dependent","+other"}));
   auto displayIds=[&](){std::vector<std::string> ids;for(auto* mod:m.DisplayMods())ids.push_back(mod->GetId());return ids;};
   const auto initialDisplay=displayIds();assert((initialDisplay==std::vector<std::string>{"dependent","other","provider"}));
   assert(!m.RequestEnabled("provider",false)&&m.FindModById("provider")->IsEnabled());
   assert(m.RequestEnabled("dependent",false));m.ApplyDependencyPlan();assert(events.back()=="-dependent");
   assert(m.RequestEnabled("provider",false));m.ApplyDependencyPlan();assert(events.back()=="-provider");assert(displayIds()==initialDisplay);
   assert(m.RequestEnabled("dependent",true));m.ApplyDependencyPlan();assert(!m.FindModById("dependent")->IsEnabled()&&m.m_requested.at("dependent")&&m.BlockReason("dependent").find("disabled_dependency")!=std::string::npos);
   assert(m.RequestEnabled("provider",true));m.ApplyDependencyPlan();assert(events[events.size()-2]=="+provider"&&events.back()=="+dependent");assert(displayIds()==initialDisplay);
   auto fail=std::make_unique<ProbeMod>("fail",events);fail->fail=true;
   auto skipped=std::make_unique<ProbeMod>("skipped",events);skipped->spec.requires.push_back({"fail","",""});
   m.m_mods.push_back(std::move(skipped));m.m_mods.push_back(std::move(fail));m.m_requested["fail"]=true;m.m_requested["skipped"]=true;m.ApplyDependencyPlan();assert(!m.FindModById("skipped")->IsEnabled()&&m.BlockReason("skipped").find("blocked_dependency")!=std::string::npos);
   assert(m.BlockReason("fail").find("activation_failed")!=std::string::npos);
   std::puts("PASS: actual manager activation order, refusal to disable provider, requested vs blocked, recovery after dependency enabled, callback failure propagation");
 }
};
int main(){ModManagerPlanProbe::Run();}
