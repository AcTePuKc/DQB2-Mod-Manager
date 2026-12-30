#include "dependency_resolver.h"
#include <algorithm>
#include <array>
#include <functional>
#include <tuple>
#include <queue>
namespace ModResolution {
namespace {
using Version=std::array<unsigned,3>;
bool ParseVersion(const std::string& s,Version& v){
 v={};if(s.empty()||s.size()>32)return false;size_t pos=0;
 for(unsigned i=0;i<3;++i){if(pos>=s.size()||s[pos]<'0'||s[pos]>'9')return false;unsigned value=0;
  while(pos<s.size()&&s[pos]>='0'&&s[pos]<='9'){unsigned digit=s[pos++]-'0';if(value>(1000000000u-digit)/10u)return false;value=value*10+digit;}v[i]=value;
  if(pos==s.size())return true;if(s[pos++]!='.'||i==2)return false;
 }return false;
}
bool SafeId(const std::string& id){if(id.empty()||id.size()>64)return false;for(unsigned char c:id)if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.'))return false;return id!="."&&id!="..";}
bool Bounds(const Requirement& r,Version& lo,Version& hi){if(!SafeId(r.id))return false;if(!r.minVersion.empty()&&!ParseVersion(r.minVersion,lo))return false;if(!r.maxVersionExclusive.empty()&&!ParseVersion(r.maxVersionExclusive,hi))return false;return r.minVersion.empty()||r.maxVersionExclusive.empty()||lo<hi;}
bool Compatible(const Requirement& r,const Version& v){Version lo{},hi{};return Bounds(r,lo,hi)&&(r.minVersion.empty()||v>=lo)&&(r.maxVersionExclusive.empty()||v<hi);}
using Graph=std::map<std::string,std::set<std::string>>;
}
const char* ReasonName(Reason r){switch(r){case Reason::InvalidId:return "invalid_id";case Reason::InvalidVersion:return "invalid_version";case Reason::DuplicateId:return "duplicate_id";case Reason::Missing:return "missing_dependency";case Reason::Disabled:return "disabled_dependency";case Reason::VersionMismatch:return "version_mismatch";case Reason::PhaseInversion:return "phase_inversion";case Reason::Conflict:return "conflict";case Reason::Cycle:return "cycle";case Reason::BlockedDependency:return "blocked_dependency";case Reason::InvalidConstraint:return "invalid_constraint";case Reason::ActivationFailed:return "activation_failed";}return "unknown";}
Result Resolve(const std::vector<Mod>& mods){
 Result out;std::map<std::string,const Mod*> byId;std::map<std::string,Version> versions;std::map<std::string,unsigned> counts;
 auto block=[&](const std::string& id,Reason why,const std::string& related){out.blocked.emplace(id,Block{why,related});};
 for(const auto& m:mods)++counts[m.id];
 for(const auto& m:mods){
  if(!SafeId(m.id)){block(m.id,Reason::InvalidId,m.id);continue;}
  if(counts[m.id]>1){block(m.id,Reason::DuplicateId,m.id);continue;}
  byId[m.id]=&m;Version v{};
  if(!ParseVersion(m.version,v)){if(!m.legacy){block(m.id,Reason::InvalidVersion,m.version);continue;}}else versions[m.id]=v;
  if(!m.requested)out.disabled.insert(m.id);
 }
 auto eligible=[&](const std::string& id){return byId.count(id)&&byId.at(id)->requested&&!out.blocked.count(id);};
 auto late=[&](const Mod& a,const Mod& b){return static_cast<int>(a.phase)>static_cast<int>(b.phase);};
 // Evaluate hard requirements from immutable metadata; do not activate anything.
 for(const auto& kv:byId){const auto& m=*kv.second;if(!eligible(m.id))continue;
  auto req=m.requires;std::sort(req.begin(),req.end(),[](const auto& a,const auto& b){return std::tie(a.id,a.minVersion,a.maxVersionExclusive)<std::tie(b.id,b.minVersion,b.maxVersionExclusive);});
  for(const auto& r:req){Version lo{},hi{};if(!Bounds(r,lo,hi)){block(m.id,Reason::InvalidConstraint,r.id);break;}
   auto dep=byId.find(r.id);if(dep==byId.end()){block(m.id,counts.count(r.id)?Reason::BlockedDependency:Reason::Missing,r.id);break;}
   if(!dep->second->requested){block(m.id,Reason::Disabled,r.id);break;}
   if(late(*dep->second,m)){block(m.id,Reason::PhaseInversion,r.id);break;}
   if(!versions.count(r.id)&&(!r.minVersion.empty()||!r.maxVersionExclusive.empty())){block(m.id,Reason::VersionMismatch,r.id);break;}
   if(versions.count(r.id)&&!Compatible(r,versions.at(r.id))){block(m.id,Reason::VersionMismatch,r.id);break;}
  }
  for(const auto& r:m.optional){Version lo{},hi{};if(!Bounds(r,lo,hi)){block(m.id,Reason::InvalidConstraint,r.id);break;}}
  for(const auto& id:m.after){if(!SafeId(id)){block(m.id,Reason::InvalidConstraint,id);break;}if(byId.count(id)&&byId.at(id)->requested&&late(*byId.at(id),m)){block(m.id,Reason::PhaseInversion,id);break;}}
  for(const auto& id:m.before){if(!SafeId(id)){block(m.id,Reason::InvalidConstraint,id);break;}if(byId.count(id)&&byId.at(id)->requested&&late(m,*byId.at(id))){block(m.id,Reason::PhaseInversion,id);break;}}
  for(const auto& id:m.conflicts)if(!SafeId(id)){block(m.id,Reason::InvalidConstraint,id);break;}
 }
 auto propagate=[&](){bool changed;do{changed=false;for(const auto& kv:byId){const auto& m=*kv.second;if(!eligible(m.id))continue;for(const auto& r:m.requires)if(!eligible(r.id)){block(m.id,Reason::BlockedDependency,r.id);changed=true;break;}}}while(changed);};
 propagate();
 // Resolve conflicts from a snapshot, so A-B-C conflicts cannot depend on scan order.
 std::map<std::string,std::set<std::string>> conflicts;
 for(const auto& kv:byId){const auto& m=*kv.second;if(!eligible(m.id))continue;for(const auto& id:m.conflicts)if(eligible(id)){conflicts[m.id].insert(id);conflicts[id].insert(m.id);}}
 for(const auto& kv:conflicts)block(kv.first,Reason::Conflict,*kv.second.begin());propagate();
 auto graph=[&](){Graph g;for(const auto& kv:byId)if(eligible(kv.first))g[kv.first];
  auto edge=[&](const std::string& a,const std::string& b){if(g.count(a)&&g.count(b))g[a].insert(b);};
  for(const auto& kv:byId){const auto& m=*kv.second;if(!eligible(m.id))continue;
   for(const auto& r:m.requires)edge(r.id,m.id);
   for(const auto& r:m.optional)if(eligible(r.id)&&((versions.count(r.id)&&Compatible(r,versions.at(r.id)))||(!versions.count(r.id)&&r.minVersion.empty()&&r.maxVersionExclusive.empty()))&&!late(*byId.at(r.id),m))edge(r.id,m.id);
   for(const auto& id:m.after)edge(id,m.id);for(const auto& id:m.before)edge(m.id,id);
  }return g;
 };
 // Identify genuine cycle components. Ordering-only dependents can still run
 // once the blocked component has been removed; required dependents cannot.
 const auto first=graph();std::map<std::string,int> index,low;std::vector<std::string> stack;std::set<std::string> onStack;int next=0;
 std::function<void(const std::string&)> visit=[&](const std::string& v){index[v]=low[v]=next++;stack.push_back(v);onStack.insert(v);
  for(const auto& w:first.at(v)){if(!index.count(w)){visit(w);low[v]=(std::min)(low[v],low[w]);}else if(onStack.count(w))low[v]=(std::min)(low[v],index[w]);}
  if(low[v]!=index[v])return;std::vector<std::string> component;std::string w;
  do{w=stack.back();stack.pop_back();onStack.erase(w);component.push_back(w);}while(w!=v);
  if(component.size()>1||first.at(v).count(v)){std::sort(component.begin(),component.end());std::string members;for(const auto& id:component){if(!members.empty())members+=", ";members+=id;}for(const auto& id:component)block(id,Reason::Cycle,members);}
 };
 for(const auto& kv:first)if(!index.count(kv.first))visit(kv.first);propagate();
 const auto g=graph();std::map<std::string,size_t> indegree;for(const auto& kv:g)indegree[kv.first]=0;for(const auto& kv:g)for(const auto& w:kv.second)++indegree[w];
 using ReadyKey=std::tuple<int,int,std::string>;std::set<ReadyKey> ready;
 auto enqueue=[&](const std::string& id){const auto& m=*byId.at(id);ready.emplace(static_cast<int>(m.phase),m.priority,id);};
 for(const auto& kv:indegree)if(kv.second==0)enqueue(kv.first);
 while(!ready.empty()){const auto id=std::get<2>(*ready.begin());ready.erase(ready.begin());out.order.push_back(id);for(const auto& w:g.at(id))if(--indegree[w]==0)enqueue(w);}
 // Defensive check: no unexpected unplanned active node can be enabled.
 if(out.order.size()!=g.size())for(const auto& kv:indegree)if(kv.second)block(kv.first,Reason::Cycle,"unresolved ordering");
 return out;
}
}
