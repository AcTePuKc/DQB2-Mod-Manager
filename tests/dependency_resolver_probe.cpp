#include "dependency_resolver.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <random>
using namespace ModResolution;
static Mod node(const char* id,const char* v="1.0.0"){Mod m;m.id=id;m.version=v;return m;}
int main(){
 auto base=node("base"),child=node("child"),earlier=node("earlier"),late=node("late");child.requires.push_back({"base","1.0","2.0"});base.priority=90;child.priority=-100;earlier.phase=Phase::Startup;earlier.priority=1000;late.after={"child"};
 auto r=Resolve({late,child,base,earlier});assert((r.order==std::vector<std::string>{"earlier","base","child","late"}));
 auto bad=node("bad");bad.requires.push_back({"missing","",""});assert(Resolve({bad}).blocked.at("bad").code==Reason::Missing);
 base.requested=false;r=Resolve({base,child});assert(r.disabled.count("base")&&r.blocked.at("child").code==Reason::Disabled);
 base.requested=true;base.version="2.0.0";assert(Resolve({base,child}).blocked.at("child").code==Reason::VersionMismatch);base.version="1.0.0";
 auto startup=node("startup");startup.phase=Phase::Startup;startup.requires.push_back({"base","",""});assert(Resolve({startup,base}).blocked.at("startup").code==Reason::PhaseInversion);
 auto a=node("a"),b=node("b"),c=node("c"),d=node("d");a.requires.push_back({"b","",""});b.after={"a"};c.requires.push_back({"b","",""});d.after={"b"};r=Resolve({d,c,b,a});assert(r.blocked.at("a").code==Reason::Cycle&&r.blocked.at("b").code==Reason::Cycle&&r.blocked.at("c").code==Reason::BlockedDependency&&r.order==std::vector<std::string>{"d"});
 a=node("a");b=node("b");c=node("c");a.conflicts={"b"};b.conflicts={"c"};r=Resolve({c,a,b});assert(r.blocked.size()==3&&r.order.empty());
 r=Resolve({base,base,child});assert(r.blocked.at("base").code==Reason::DuplicateId&&r.blocked.count("child"));
 a=node("a");a.optional.push_back({"missing","1.0","2.0"});r=Resolve({a});assert(r.order==std::vector<std::string>{"a"});
 a.optional={{"missing","bad",""}};assert(Resolve({a}).blocked.at("a").code==Reason::InvalidConstraint);
 a=node("a","1.0-beta");assert(Resolve({a}).blocked.at("a").code==Reason::InvalidVersion);
 std::vector<Mod> chain;for(int i=0;i<100;++i){Mod n;n.id="mod_"+std::to_string(i);n.version="1.0.0";n.priority=-i;if(i)n.requires.push_back({"mod_"+std::to_string(i-1),"1.0","2.0"});chain.push_back(n);}const auto expected=Resolve(chain).order;assert(expected.size()==100);
 std::mt19937 rng(42);for(int i=0;i<50;++i){std::shuffle(chain.begin(),chain.end(),rng);assert(Resolve(chain).order==expected);}for(int i=0;i<100;++i)assert(expected[i]=="mod_"+std::to_string(i));
 std::puts("PASS: dependencies, phases, priorities, conflicts, missing/disabled/version failures, duplicate IDs, genuine cycles, optional constraints, 100 mods / 50 shuffled starts");
}
