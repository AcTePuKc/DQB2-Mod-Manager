#include "managed_mods.h"
#include "persistent_save_backup.h"
#include "revision_package_control.h"
#include <optional>
#include "dqb2_plugin_api.h"
#include "companion_api.h"
#include "game_profile.h"
#include "mod_locale.h"
#include "overlay.h"
#include "logger.h"
#include "imgui.h"
#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
namespace {
struct Descriptor {std::string id,name,version,author,description; ModWebLinks::Links links; std::filesystem::path dir,entry; bool enabled=false;bool companion=false;bool legacy=false;bool persistent=false;bool euProfile=false;ModResolution::Mod spec;};
bool SafeId(const std::string& s){if(s.empty()||s.size()>64)return false;for(unsigned char c:s)if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'||c=='-'))return false;return true;}
bool Plain(const std::filesystem::path& p,bool dir){const DWORD a=GetFileAttributesW(p.c_str());return a!=INVALID_FILE_ATTRIBUTES&&!(a&FILE_ATTRIBUTE_REPARSE_POINT)&&bool(a&FILE_ATTRIBUTE_DIRECTORY)==dir;}
bool ReadDescriptor(const std::filesystem::path& dir,Descriptor& d){
 try{
  const auto manifest=dir/L"manifest.json";if(!Plain(manifest,false))return false;
  std::ifstream f(manifest,std::ios::binary|std::ios::ate);if(!f)return false;const auto n=f.tellg();if(n<=0||n>16384)return false;f.seekg(0);
  nlohmann::json j;f>>j;
  if(!j.is_object()||j.value("type","")!="runtime-plugin"||j.value("lifecycle","")!="runtime")return false;
  const int api=j.value("api",0);if(api!=1&&api!=2&&api!=3)return false;
  d.companion=api==2;if(d.companion&&j.value("sdk","")!="companion-cpp-v1")return false;
  d.legacy=api==3;if(d.legacy&&j.value("sdk","")!="legacy-c-v1")return false;
  d.id=j.value("id","");d.name=j.value("name","");d.version=j.value("version","");d.author=j.value("author","");d.description=j.value("description","");// Third-party metadata cannot authorize executable code at discovery.
  d.enabled=false;
  for(const char* key:{"homepage","updatesPage"})if(j.contains(key)&&j[key].is_string()){
      const auto value=j[key].get<std::string>();
      if(ModWebLinks::Allowed(value)){if(std::strcmp(key,"homepage")==0)d.links.homepage=value;else d.links.updates=value;}
  }
  const auto impact=j.value("saveImpact","");
  if(!impact.empty()&&impact!="none"&&impact!="native"&&impact!="persistent")return false;
  d.persistent=impact=="persistent"||d.id=="villager_life_sim"||d.id=="villager_quests";
  const auto profile=j.value("gameProfile","");
  if(!profile.empty()&&profile!="any"&&profile!="steam-eu-1.7.3d")return false;
  d.euProfile=profile=="steam-eu-1.7.3d"||d.companion||d.id=="time_and_clock";
  const std::string entry=j.value("entrypoint","");
  if(!SafeId(d.id)||d.name.empty()||d.name.size()>128||d.version.empty()||d.version.size()>40||d.author.size()>128||d.description.size()>4096||entry.size()>80||entry.size()<5||entry.substr(entry.size()-4)!=".dll")return false;
  for(unsigned char c:entry)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.'))return false;
  if(entry.find("..")!=std::string::npos)return false;
  d.spec.id=d.id;d.spec.version=d.version;d.spec.phase=ModResolution::Phase::Runtime;d.spec.priority=j.value("priority",0);
  if(d.spec.priority < -10000 || d.spec.priority > 10000)return false;
  auto reqs=[&](const char* key,std::vector<ModResolution::Requirement>& out){
    if(!j.contains(key))return true;if(!j[key].is_array()||j[key].size()>128)return false;
    for(const auto& v:j[key]){ModResolution::Requirement r;if(v.is_string())r.id=v.get<std::string>();else if(v.is_object()){r.id=v.value("id","");r.minVersion=v.value("minVersion","");r.maxVersionExclusive=v.value("maxVersionExclusive","");}else return false;if(r.id.empty()||r.id.size()>64||r.minVersion.size()>32||r.maxVersionExclusive.size()>32)return false;out.push_back(std::move(r));}return true;};
  auto ids=[&](const char* key,std::vector<std::string>& out){if(!j.contains(key))return true;if(!j[key].is_array()||j[key].size()>128)return false;for(const auto& v:j[key]){if(!v.is_string())return false;auto id=v.get<std::string>();if(id.empty()||id.size()>64)return false;out.push_back(std::move(id));}return true;};
  if(!reqs("requires",d.spec.requires)||!reqs("optional",d.spec.optional)||!ids("before",d.spec.before)||!ids("after",d.spec.after)||!ids("conflicts",d.spec.conflicts))return false;
  d.dir=dir;d.entry=dir/entry;return Plain(d.entry,false);
 }catch(...){return false;}
}
class ManagedMod final:public IDQB2Mod,public IRevisionPackageControl {
 enum Phase : unsigned {None,Tick,Tab,Hud};
 using LegacyInfo=const ExternalModInfo* (*)();
 using LegacyEnable=void (*)();
 using LegacyTick=void (*)(float,uintptr_t,uintptr_t,uint32_t);
 Descriptor meta;ModLocale::Catalog catalog;HMODULE dll=nullptr;
 LegacyEnable legacyEnable=nullptr,legacyDisable=nullptr;LegacyTick legacyTick=nullptr;bool legacyLoaded=false;const DQB2PluginV1* plugin=nullptr;DQB2HostApiV1 host{};IDQB2Mod* companion=nullptr;CompanionDestroy destroy=nullptr;std::wstring modsDir;nlohmann::json settings=nlohmann::json::object();
 bool revisionAuthorized=false;std::optional<nlohmann::json> initialRevision;
 bool KnownRevisionPackage()const{return meta.persistent&&meta.companion&&(meta.id=="villager_life_sim"||meta.id=="villager_quests");}
 void DestroyCompanion(){if(companion&&destroy){destroy(companion);companion=nullptr;}if(dll){FreeLibrary(dll);dll=nullptr;}destroy=nullptr;}
 std::atomic<unsigned> phase{None};std::atomic<DWORD> owner{0};
 struct Scope{ManagedMod& m;Scope(ManagedMod& mod,Phase p):m(mod){m.owner.store(GetCurrentThreadId());m.phase.store(p);}~Scope(){m.phase.store(None);m.owner.store(0);}};
 static ManagedMod& Self(void* p){return *static_cast<ManagedMod*>(p);}
 bool In(Phase p)const{return owner.load()==GetCurrentThreadId()&&phase.load()==p;}
 bool InUi()const{return In(Tab)||In(Hud);}
 DQB2Mem::MemoryBridge& Mem(){return ModManager::Instance().Memory();}
 static const char* Tr(void* p,const char* key,const char* fallback){return Self(p).catalog.Tr(key,fallback);}
 static uint32_t ClockGet(void* p,DQB2ClockSnapshotV1* out){auto& m=Self(p);if(!out||!(m.In(Tick)||m.InUi()))return 0;const auto& s=m.Mem().GetSnapshot();if(s.exeName!="DQB2_EU.exe")return 0;*out={s.inGame?1u:0u,s.timeOfDay,s.currentIsland};return 1;}
 static uint32_t ClockSet(void* p,float v){auto& m=Self(p);if(!(m.In(Tick)||m.In(Tab))||!m.Mem().IsInGame()||m.Mem().GetSnapshot().exeName!="DQB2_EU.exe"||!std::isfinite(v)||v<0||v>=1200)return 0;return m.Mem().SetTimeOfDay(v)?1:0;}
 static const char* Island(void* p,uint32_t i){return (Self(p).In(Tick)||Self(p).InUi())&&i<=255?ModLocale::IslandName(DQB2Mem::MemoryBridge::GetIslandName(static_cast<uint8_t>(i))):"";}
 static void Text(void* p,const char* x,uint32_t role){if(!Self(p).InUi()||!x)return;if(role==1)ImGui::TextDisabled("%s",x);else if(role==2)ImGui::TextColored(DQB2Overlay::UiColor(0xFFE5A0),"%s",x);else ImGui::TextUnformatted(x);}
 static void Separator(void* p){if(Self(p).InUi())ImGui::Separator();}static void Spacing(void* p){if(Self(p).InUi())ImGui::Spacing();}static void SameLine(void* p){if(Self(p).InUi())ImGui::SameLine();}
 static uint32_t Checkbox(void* p,const char* label,uint32_t* v){if(!Self(p).In(Tab)||!v||!label)return 0;bool b=*v!=0;const bool c=ImGui::Checkbox(label,&b);*v=b?1:0;return c?1:0;}
 static uint32_t Button(void* p,const char* label){return Self(p).In(Tab)&&label&&ImGui::Button(label)?1:0;}
 static uint32_t Slider(void* p,const char* label,float* v,float lo,float hi,const char* format){if(!Self(p).In(Tab)||!label||!v||!std::isfinite(*v)||!std::isfinite(lo)||!std::isfinite(hi)||lo>=hi)return 0;const char* safe=format&&std::strcmp(format,"%.0f")==0?"%.0f":format&&std::strcmp(format,"%.1fx")==0?"%.1fx":"%.1f";return ImGui::SliderFloat(label,v,lo,hi,safe)?1:0;}
 static void CompactHud(void* p,const char* primary,const char* secondary){auto& m=Self(p);if(!m.In(Hud)||!primary)return;
  const auto id="##DQB2Hud_"+m.meta.id;auto& io=ImGui::GetIO();ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x*0.5f,10),ImGuiCond_Always,ImVec2(0.5f,0));ImGui::SetNextWindowBgAlpha(0.72f);
  const auto flags=ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoFocusOnAppearing|ImGuiWindowFlags_NoNav|ImGuiWindowFlags_NoInputs;
  if(ImGui::Begin(id.c_str(),nullptr,flags)){Text(p,primary,2);if(secondary&&*secondary){ImGui::SameLine();Text(p,secondary,1);}}ImGui::End();
 }
 bool EnsureLoaded(){
  if(plugin||companion||legacyLoaded)return true;
  // Refuse revision-persistent companions until the verified save coordinator
  // is hooked into the native save-start boundary. Never fall back to globals.
  if(meta.persistent&&(!KnownRevisionPackage()||!revisionAuthorized)){DQB2Log::Write("Managed mod %s: persistent save support not ready",meta.id.c_str());return false;}
  if(meta.euProfile&&!GameProfile::ExactEu()){DQB2Log::Write("Managed mod %s: unsupported game profile",meta.id.c_str());return false;}
  if(!Plain(meta.dir,true)||!Plain(meta.entry,false))return false;
  if(meta.companion&&Mem().GetSnapshot().exeName!="DQB2_EU.exe"){DQB2Log::Write("Companion %s: unsupported executable",meta.id.c_str());return false;}
  dll=LoadLibraryExW(meta.entry.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
  if(!dll){DQB2Log::Write("Managed mod %s: LoadLibrary failed (%lu)",meta.id.c_str(),GetLastError());return false;}
  if(meta.legacy){
    const auto query=reinterpret_cast<LegacyInfo>(GetProcAddress(dll,"DQB2Mod_GetInfo"));
    const auto info=query?query():nullptr;
    if(!info||!info->id||meta.id!=info->id||!info->version||meta.version!=info->version){
        FreeLibrary(dll);dll=nullptr;return false;
    }
    legacyEnable=reinterpret_cast<LegacyEnable>(GetProcAddress(dll,"DQB2Mod_OnEnable"));
    legacyDisable=reinterpret_cast<LegacyEnable>(GetProcAddress(dll,"DQB2Mod_OnDisable"));
    legacyTick=reinterpret_cast<LegacyTick>(GetProcAddress(dll,"DQB2Mod_OnTick"));
    legacyLoaded=true;DQB2Log::Write("Managed legacy mod %s: explicitly activated",meta.id.c_str());return true;
  }
  if(meta.companion){
    const auto create=reinterpret_cast<CompanionCreate>(GetProcAddress(dll,"DQB2Companion_CreateV1"));
    destroy=reinterpret_cast<CompanionDestroy>(GetProcAddress(dll,"DQB2Companion_DestroyV1"));
    const auto abi=CurrentCompanionAbi();
    companion=(create&&destroy)?create(&abi):nullptr;
    if(!companion||companion->GetId()!=meta.id||companion->GetVersion()!=meta.version){if(companion)destroy(companion);companion=nullptr;FreeLibrary(dll);dll=nullptr;DQB2Log::Write("Companion %s: ABI, ID or version mismatch",meta.id.c_str());return false;}
    try{
        auto* revision=meta.persistent?RevisionStateInterface(companion):nullptr;
        if(meta.persistent&&(!revision||!revision->SelectRevisionMode())){DestroyCompanion();return false;}
        companion->OnInit(modsDir);companion->LoadConfig(settings);
        if(meta.persistent&&!revision->PrepareRevision(initialRevision?&*initialRevision:nullptr)){DestroyCompanion();return false;}
        initialRevision.reset();
    }catch(...){DestroyCompanion();throw;}
    DQB2Log::Write("Companion %s: separate DLL loaded via private same-SDK interface",meta.id.c_str());return true;
  }
  const auto query=reinterpret_cast<DQB2QueryPluginV1>(GetProcAddress(dll,"DQB2Mod_QueryV1"));
  const auto o=query?query(&host):nullptr;
  if(!o||o->size<sizeof(DQB2PluginV1)||o->abi!=DQB2_PLUGIN_ABI_V1||!o->id||meta.id!=o->id){DQB2Log::Write("Managed mod %s: ABI or ID mismatch",meta.id.c_str());FreeLibrary(dll);dll=nullptr;return false;}
  plugin=o;if(plugin->load_config){const auto j=settings.dump();plugin->load_config(j.c_str());}DQB2Log::Write("Managed mod %s: separate DLL loaded via host ABI v1",meta.id.c_str());return true;
 }
 public:
 explicit ManagedMod(Descriptor d):meta(std::move(d)){
  catalog.Load(meta.dir/L"locales",meta.id);
  host={sizeof(DQB2HostApiV1),DQB2_PLUGIN_ABI_V1,this,&Tr,&ClockGet,&ClockSet,&Island,&Text,&Separator,&Spacing,&SameLine,&Checkbox,&Button,&Slider,&CompactHud};
 }
 ~ManagedMod()override{if(companion&&destroy){destroy(companion);companion=nullptr;}if(dll)FreeLibrary(dll);}
 void OnInit(const std::wstring& dir)override{modsDir=dir;}
 ModWebLinks::Links PublicLinks()const{return meta.links;}
 std::string ConsentIdentity()const{
    if(!KnownRevisionPackage())return {};
    const auto manifest=PersistentSaveBackup::Read(meta.dir/L"manifest.json",16384);
    const auto entry=PersistentSaveBackup::Read(meta.entry,64ull*1024*1024);
    return manifest&&entry?manifest->sha+entry->sha:std::string{};
 }

 std::string GetId()const override{return meta.id;}std::string GetName()const override{return catalog.Tr("mod.name",meta.name.c_str());}std::string GetAuthor()const override{return meta.author;}std::string GetVersion()const override{return meta.version;}std::string GetDescription()const override{return catalog.Tr("mod.description",meta.description.c_str());}bool DefaultEnabled()const override{return meta.enabled;}
 ModResolution::Mod GetLoadSpec()const override{return meta.spec;}

 void OnEnable()override{try{if(!EnsureLoaded()){m_enabled=false;return;}if(companion){companion->SetEnabled(true);m_enabled=companion->IsEnabled();}else if(legacyLoaded){if(legacyEnable)legacyEnable();}else if(plugin&&plugin->enable)plugin->enable();}catch(...){m_enabled=false;DQB2Log::Write("Managed mod %s: activation failed",meta.id.c_str());}}
 void OnDisable()override{if(meta.persistent){Revoke();return;}if(companion)companion->SetEnabled(false);else if(legacyLoaded){if(legacyDisable)legacyDisable();}else if(plugin&&plugin->disable)plugin->disable();}
 void OnTick(float dt,DQB2Mem::MemoryBridge& mem)override{if(companion){companion->OnTick(dt,mem);return;}if(legacyLoaded){if(legacyTick){const auto& snap=mem.GetSnapshot();if(snap.inGame)legacyTick(dt,snap.worldBase,snap.npcRecordBase,snap.npcStride);}return;}if(plugin&&plugin->tick){Scope scope(*this,Tick);plugin->tick(dt);}}
 void OnRenderTab(DQB2Mem::MemoryBridge& mem)override{if(companion){ImGui::PushID(meta.id.c_str());companion->OnRenderTab(mem);ImGui::PopID();return;}if(plugin&&plugin->render_tab){Scope scope(*this,Tab);ImGui::PushID(meta.id.c_str());plugin->render_tab();ImGui::PopID();}}
 void OnRenderHud(DQB2Mem::MemoryBridge& mem)override{if(companion){companion->OnRenderHud(mem);return;}if(plugin&&plugin->render_hud){Scope scope(*this,Hud);plugin->render_hud();}}
 void LoadConfig(const nlohmann::json& j)override{if(j.is_object())settings=j;if(companion){companion->LoadConfig(settings);return;}if(plugin&&plugin->load_config){const auto x=settings.dump();plugin->load_config(x.c_str());}}
 nlohmann::json SaveConfig()const override{try{if(companion)return companion->SaveConfig();if(!plugin||!plugin->save_config)return settings;const auto n=plugin->save_config(nullptr,0);if(n<2||n>1024*1024)return settings;std::vector<char> buf(n,0);if(plugin->save_config(buf.data(),n)!=n||buf.back()!=0)return settings;const auto j=nlohmann::json::parse(buf.data());return j.is_object()?j:settings;}catch(...){return settings;}}
 bool Authorize(const nlohmann::json* snapshot)override{
#ifdef DQB2_ENABLE_PERSISTENT_PREVIEW
    if(!KnownRevisionPackage()||revisionAuthorized||companion||IsEnabled()||!GameProfile::ExactEu()||!Mem().IsInGame())return false;
    try{if(snapshot){if(!snapshot->is_object()||snapshot->dump().size()>16u*1024u*1024u)return false;initialRevision=*snapshot;}
        else initialRevision.reset();revisionAuthorized=true;return true;}catch(...){return false;}
#else
    (void)snapshot;return false;
#endif
 }
 void Revoke()override{
    if(!meta.persistent)return;
    revisionAuthorized=false;initialRevision.reset();m_enabled=false;
    if(companion){
        try{settings=companion->SaveConfig();companion->SetEnabled(false);}catch(...){}
        DestroyCompanion();
    }
 }
 bool Active()const override{return meta.persistent&&revisionAuthorized&&IsEnabled()&&companion&&companion->IsEnabled();}
 bool Capture(nlohmann::json& snapshot)const override{
    if(!Active())return false;
    auto* state=RevisionStateInterface(companion);return state&&state->CaptureRevision(snapshot);
 }
 void* QueryInterface(const char* key)override{
    if(key&&std::strcmp(key,"save.package-control.v1")==0)return KnownRevisionPackage()?static_cast<IRevisionPackageControl*>(this):nullptr;
    return companion?companion->QueryInterface(key):nullptr;
 }
 bool QueryFlag(const char* name)const override{if(!name)return false;if(std::strcmp(name,"persistent_package")==0)return meta.persistent;if(std::strcmp(name,"persistent_save_pending")==0)return meta.persistent&&!revisionAuthorized;if(std::strcmp(name,"unsupported_game_profile")==0)return meta.euProfile&&!GameProfile::ExactEu();return IsEnabled()&&(companion?companion->QueryFlag(name):(plugin&&plugin->query_flag&&plugin->query_flag(name)!=0));}
};
}
std::string GetManagedConsentIdentity(const IDQB2Mod* mod){
    const auto* managed=dynamic_cast<const ManagedMod*>(mod);
    return managed?managed->ConsentIdentity():std::string{};
}
ModWebLinks::Links GetManagedModLinks(const IDQB2Mod* mod){
 const auto* managed=dynamic_cast<const ManagedMod*>(mod);
 return managed?managed->PublicLinks():ModWebLinks::Links{};
}
std::vector<std::unique_ptr<IDQB2Mod>> DiscoverManagedMods(const std::wstring& modsDir){
 std::vector<Descriptor> found;std::vector<std::unique_ptr<IDQB2Mod>> out;
 try{for(const auto& x:std::filesystem::directory_iterator(std::filesystem::path(modsDir))){if(!Plain(x.path(),true))continue;Descriptor d;if(ReadDescriptor(x.path(),d))found.push_back(std::move(d));}
 std::sort(found.begin(),found.end(),[](const auto& a,const auto& b){return a.id<b.id;});
 for(size_t i=0;i<found.size();++i){if((i&&found[i-1].id==found[i].id)||(i+1<found.size()&&found[i+1].id==found[i].id)){DQB2Log::Write("Managed mod %s: duplicate manifest blocked",found[i].id.c_str());continue;}DQB2Log::Write("Managed mod %s: discovered without loading DLL",found[i].id.c_str());out.push_back(std::make_unique<ManagedMod>(std::move(found[i])));}
 }catch(...){DQB2Log::Write("Managed mod discovery incomplete");}return out;
}
