#include "mod_manager.h"
#include "logger.h"
#include "overlay.h"
#include "native_chrome.h"
#include "archive_trace.h"
#include "save_start_probe.h"
#include "local_json_store.h"
#include "persistent_consent.h"
#include "mod_list_layout.h"
#include "mods/villager_life_sim.h"
#include "mods/villager_quests_mod.h"
#include "managed_mods.h"
#include "manager_version.h"
#include <shellapi.h>
#include "mod_locale.h"
#include "mods/skill_tree_mod.h"
#include "imgui.h"

#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>

namespace {

// A global UI preference, not per-save gameplay state.
std::atomic<bool> titlePanelPreference{true};
const char* ML(const char* key,const char* fallback){return ModLocale::Manager(key,fallback);}
std::string MLID(const char* key,const char* fallback,const char* id){return std::string(ML(key,fallback))+"###"+id;}
bool OpenPublicModPage(const std::string& url){
    if(!ModWebLinks::Allowed(url))return false;
    const std::wstring wide(url.begin(),url.end());
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr,L"open",wide.c_str(),nullptr,nullptr,SW_SHOWNORMAL))>32;
}
void PublicPageButton(const char* label,const std::string& url,const char* id){
    if(!ModWebLinks::Allowed(url))return;
    ImGui::PushID(id);
    static std::set<std::string> failures;
    if(ImGui::Button(label)){if(OpenPublicModPage(url))failures.erase(url);else failures.insert(url);}
    if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",url.c_str());
    if(failures.count(url))ImGui::TextWrapped("%s",ML("link_failed","Could not open the browser."));
    ImGui::PopID();
}
void MutedWrapped(const char* text){ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));ImGui::TextWrapped("%s",text);ImGui::PopStyleColor();}

// Native-style heading drawn from the installed font and simple geometry.
void DrawMenuHeading(const char* label, float reservedRight = 0.0f) {
    const float width = (std::max)(40.0f, ImGui::GetContentRegionAvail().x - reservedRight);
    const ImVec2 start = ImGui::GetCursorScreenPos();
    ImFont* font = DQB2Overlay::GetDialogueFont();
    const float size = 27.0f;
    const ImVec2 textSize = font->CalcTextSizeA(size, FLT_MAX, 0.0f, label);
    const float h = 37.0f;
    const float x = start.x + (std::max)(0.0f, (width - textSize.x) * 0.5f);
    const float y = start.y + (h - textSize.y) * 0.5f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 dots = ImGui::ColorConvertFloat4ToU32(DQB2Overlay::UiColor(0x92918E, 0.75f));
    const ImU32 shadow = ImGui::ColorConvertFloat4ToU32(DQB2Overlay::UiColor(0x000000));
    const ImU32 ivory = ImGui::ColorConvertFloat4ToU32(DQB2Overlay::UiColor(0xF8F6EE));
    if (!NativeChrome::HeadingDots(start.x + 6.0f, x - 12.0f, start.y + h * 0.5f))
        for (float dx = start.x + 6.0f; dx < x - 12.0f; dx += 8.0f) dl->AddCircleFilled(ImVec2(dx, start.y + h * 0.5f), 2.0f, dots, 8);
    if (!NativeChrome::HeadingDots(x + textSize.x + 12.0f, start.x + width - 4.0f, start.y + h * 0.5f))
        for (float dx = x + textSize.x + 12.0f; dx < start.x + width - 4.0f; dx += 8.0f) dl->AddCircleFilled(ImVec2(dx, start.y + h * 0.5f), 2.0f, dots, 8);
    dl->AddText(font, size, ImVec2(x+1.5f,y+2.0f), shadow, label);
    dl->AddText(font, size, ImVec2(x,y), ivory, label);
    ImGui::Dummy(ImVec2(width, h));
}

// Startup-only packages are deliberately separate from IDQB2Mod::SetEnabled:
// the actual archive pair was selected before this UI existed.
void DrawStartupLocalization(const ArchiveTrace::LocalizationStatus& initial) {
    if (!initial.available && !initial.active) return;
    ImGui::PushID(initial.id.c_str());
    auto state=initial;
    static bool markerError=false;
    bool requested=state.requested;
    if (!state.available || !state.supported) ImGui::BeginDisabled();
    if (ImGui::Checkbox("##next_launch", &requested)) {
        markerError=!ArchiveTrace::SetLocalizationRequested(state.id,requested);
        for(const auto& updated:ArchiveTrace::GetLocalizationStatuses())if(updated.id==state.id){state=updated;break;}
    }
    if (!state.available || !state.supported) ImGui::EndDisabled();
    if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",ML("locale_tip","Enable or disable this language pack for the next game launch."));
    ImGui::SameLine();
    ImGui::TextWrapped("%s",state.name.c_str());
    ImGui::Indent(28.0f);
    ImGui::TextColored(DQB2Overlay::UiColor(state.active?0x72EEC6:0xB0B0B5),"%s",state.active?ML("locale_active","ACTIVE THIS SESSION"):ML("locale_inactive","NOT ACTIVE THIS SESSION"));
    ImGui::TextDisabled("v%s | %s",state.version.c_str(),state.locale.c_str());
    if(!state.supported){MutedWrapped(ML("unsupported_edition","Requires DQB2_EU.exe. This edition is not yet supported."));}
    else if(state.requested!=state.active){
        ImGui::PushStyleColor(ImGuiCol_Text,DQB2Overlay::UiColor(0xFFE5A0));
        ImGui::TextWrapped("%s",state.requested?ML("restart_enable","Restart required to enable the language pack."):ML("restart_disable","Restart required to disable the language pack."));
        ImGui::PopStyleColor();
    }else MutedWrapped(ML("restart_changes","Changes take effect after restarting the game."));
    if(state.supported&&state.requested&&!state.active&&state.startupDetail&&std::strcmp(state.startupDetail,"no selected language pack; original pair")!=0)
        ImGui::TextWrapped("Startup: %s",state.startupDetail);
    if(markerError)ImGui::TextColored(DQB2Overlay::UiColor(0xE69C8D),"%s",ML("save_error","Could not save the next-launch preference."));
    ImGui::Unindent(28.0f);
    ImGui::Spacing();
    ImGui::PopID();
}

} // namespace

ModManager& ModManager::Instance() {
    static ModManager inst;
    return inst;
}

void ModManager::Initialize(const std::wstring& modsDir) {
    if (m_initialized) return;
    m_modsDir = modsDir;
    m_configPath = modsDir + L"\\mod_config.json";

    m_mem.Initialize(m_modsDir);

    // Discover installed DQB2 mod packages (<DQB2>\mods\*.dqb2mod) and external C++ plugins (<DQB2>\mods\*.dll)
    ScanModPackages();
    for(auto& managed:DiscoverManagedMods(m_modsDir)){
        if(FindModById(managed->GetId())){DQB2Log::Write("Managed mod duplicate ID skipped: %s",managed->GetId().c_str());continue;}
        m_mods.push_back(std::move(managed));
    }
    ScanExternalMods();
    ModLocale::InitializeManager(m_modsDir);

    for (size_t i=0;i<m_mods.size();++i) {
        auto& m=m_mods[i];m_discoveryPriority[m->GetId()]=static_cast<int>(i);m->OnInit(m_modsDir);
    }

    LoadConfig();
#ifdef DQB2_ENABLE_PERSISTENT_BETA
    m_persistentConsent=PersistentConsent::Load(std::filesystem::path(m_modsDir)/L"persistent-consent.json");
#endif
    SaveConfig(); // ensure mod_config.json exists on first launch

    m_initialized = true;
    DQB2Log::Write("ModManager: Initialized with %zu installed mod(s).", m_mods.size());
}

void ModManager::Shutdown() {
    if (!m_initialized) return;
    SaveStartProbe::FinishShadow({},false);
    SaveConfig();
    for (auto it=m_mods.rbegin();it!=m_mods.rend();++it) {
        if ((*it)->IsEnabled()) (*it)->SetEnabled(false);
    }
    m_mods.clear();m_requested.clear();m_discoveryPriority.clear();m_blocked.clear();m_planDirty=false;
    m_initialized = false;
}

void ModManager::ScanModPackages() {
    std::set<std::string> foundIds;

    auto scanDir = [&](const std::wstring& dir) {
        std::wstring pattern = dir + L"\\*.dqb2mod";
        WIN32_FIND_DATAW fd{};
        HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
        if (hFind == INVALID_HANDLE_VALUE) return;
        do {
            if (fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) continue;
            std::wstring fullPath = dir + L"\\" + fd.cFileName;
            try {
                std::ifstream in(fullPath,std::ios::binary|std::ios::ate);
                if (!in.is_open()) continue;
                const auto bytes=in.tellg();if(bytes<=0||bytes>16384)continue;in.seekg(0);
                nlohmann::json j;
                in >> j;
                if (!j.is_object() || !j.contains("id") || !j["id"].is_string()) continue;
                std::string id = j["id"].get<std::string>();
                if (!id.empty() && id.size()<=64 && foundIds.insert(id).second) {
                    DQB2Log::Write("ModManager: Found legacy metadata-only package");
                }
            } catch (...) {
                DQB2Log::Write("ModManager: Skipping malformed .dqb2mod manifest.");
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    };

    // Primary location: <DQB2>\mods\*.dqb2mod
    scanDir(m_modsDir);

    // Friendly fallback: if a Nexus user unzipped a mod archive inside mods\ (creating mods\mods\ or mods\<ModFolder>\),
    // also scan one subfolder level deep so installation still works effortlessly!
    {
        std::wstring subPattern = m_modsDir + L"\\*";
        WIN32_FIND_DATAW fd{};
        HANDLE hFind = FindFirstFileW(subPattern.c_str(), &fd);
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)||(fd.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)) continue;
                if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0 ||
                    _wcsicmp(fd.cFileName, L"portraits") == 0) continue;
                std::wstring subDir = m_modsDir + L"\\" + fd.cFileName;
                scanDir(subDir);
                scanDir(subDir + L"\\mods");
            } while (FindNextFileW(hFind, &fd));
            FindClose(hFind);
        }
    }

    // Register installed packages in clean display order
    if (foundIds.count("villager_life_sim")) {
        DQB2Log::Write("Legacy Life Sim manifest found; install separate companion package");
    }
    if (foundIds.count("villager_quests")) {
        DQB2Log::Write("Legacy Quests manifest found; install separate companion package");
    }
    if (foundIds.count("time_and_clock")) DQB2Log::Write("Legacy World Clock manifest found; execution requires separate managed WorldClock package");
    if (foundIds.count("skill_tree")) {
        DQB2Log::Write("Legacy Skill Tree manifest ignored; no separate verified package yet");
    }
}

void ModManager::ScanExternalMods() {
    // Never execute DllMain just to discover metadata. Legacy DLLs need a
    // manifest (api 3, legacy-c-v1) and an explicit enable, just like v1/v2.
    WIN32_FIND_DATAW fd{};
    HANDLE h=FindFirstFileW((m_modsDir+L"\\*.dll").c_str(),&fd);
    if(h==INVALID_HANDLE_VALUE)return;
    unsigned count=0;
    do{if(!(fd.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))++count;}while(FindNextFileW(h,&fd));
    FindClose(h);
    if(count)DQB2Log::Write("ModManager: %u loose DLL file(s) ignored; manifest required",count);
}

std::vector<ModResolution::Mod> ModManager::BuildLoadSpecs(const std::map<std::string,bool>& desired) const {
    std::vector<ModResolution::Mod> specs;
    for(const auto& m:m_mods){auto spec=m->GetLoadSpec();const auto it=desired.find(spec.id);spec.requested=it!=desired.end()?it->second:m->DefaultEnabled();
        if(spec.legacy){auto p=m_discoveryPriority.find(spec.id);if(p!=m_discoveryPriority.end())spec.priority=p->second;}
        // Existing implementations tolerate absent providers; order them only when present.
        if(spec.legacy&&spec.id=="villager_life_sim")spec.optional.push_back({"time_and_clock","",""});
        if(spec.legacy&&spec.id=="villager_quests")spec.optional.push_back({"villager_life_sim","",""});
        specs.push_back(std::move(spec));
    }return specs;
}
std::vector<IDQB2Mod*> ModManager::DisplayMods() const {
    std::vector<IDQB2Mod*> rows;
    for(const auto& m:m_mods) rows.push_back(m.get());
    std::stable_sort(rows.begin(),rows.end(),[](const auto* a,const auto* b){return a->GetId()<b->GetId();});
    return rows;
}
bool ModManager::Requested(const IDQB2Mod& mod)const{auto it=m_requested.find(mod.GetId());return it!=m_requested.end()?it->second:mod.DefaultEnabled();}
std::string ModManager::BlockReason(const std::string& id)const{auto* mod=FindModById(id);
#ifdef DQB2_ENABLE_PERSISTENT_BETA
    if(mod&&mod->QueryFlag("persistent_package")&&IsOnTitleScreen())
        return ML("persistent_load_first","Load a verified save. Remembered choices activate after the load.");
#endif
    if(mod&&mod->QueryFlag("unsupported_game_profile"))return ML("unsupported_mod_profile","This mod requires the verified Steam EU executable. The loader itself supports other editions.");if(mod&&mod->QueryFlag("persistent_save_pending"))return SaveStartProbe::PersistentAvailable()?ML("persistent_preview_available","Experimental: explicit backup and activation confirmation required."):ML("persistent_pending","Persistent save support is not ready. This mod cannot be enabled safely yet.");auto it=m_blocked.find(id);if(it==m_blocked.end())return {};return std::string(ModResolution::ReasonName(it->second.code))+": "+it->second.related;}
bool ModManager::RequestedForUi(const IDQB2Mod& mod)const{
#ifdef DQB2_ENABLE_PERSISTENT_BETA
    if(mod.QueryFlag("persistent_package")&&PersistentConsent::Get(m_persistentConsent,m_persistentAccount,mod.GetId()))return true;
#endif
    return Requested(mod);
}
bool ModManager::RequestEnabled(const std::string& id,bool enabled,bool confirmed,bool allowFresh,bool remember,bool automatic){
    auto* requestedMod=FindModById(id);if(!requestedMod)return false;
    if(enabled&&requestedMod->QueryFlag("unsupported_game_profile")){
        m_requestFeedback=ML("unsupported_mod_profile","This mod requires the verified Steam EU executable. The loader itself supports other editions.");
        return false;
    }
    const bool persistent=requestedMod->QueryFlag("persistent_package");
    if(persistent&&SaveStartProbe::PersistentBusy()){m_requestFeedback=ML("persistent_busy","Wait for the current save to finish.");return false;}
    if(enabled&&persistent&&!SaveStartProbe::PersistentAvailable()){
        m_requestFeedback=BlockReason(id);
        if(m_requestFeedback.empty())m_requestFeedback=ML("persistent_pending","Persistent save support is not ready. This mod cannot be enabled safely yet.");
        return false;
    }
#ifdef DQB2_ENABLE_PERSISTENT_BETA
    std::string consentIdentity;
    if(enabled&&persistent&&!requestedMod->IsEnabled()){
        if(!confirmed){ClearPersistentConsent();m_pendingPersistent=id;m_requestFeedback.clear();return false;}
        if(m_persistentAccount.empty())return false;
        consentIdentity=GetManagedConsentIdentity(requestedMod);
        if(consentIdentity.empty())return false;
        if(automatic){
            m_persistentConsent=PersistentConsent::Load(std::filesystem::path(m_modsDir)/L"persistent-consent.json");
            const auto choice=PersistentConsent::Get(m_persistentConsent,m_persistentAccount,id);
            if(!choice||choice->identity!=consentIdentity||choice->allowFresh!=allowFresh)return false;
        }else if(!m_backupConfirmed||m_pendingPersistent!=id)return false;
    }
#else
    (void)confirmed;(void)remember;(void)automatic;allowFresh=true;
#endif
    auto proposed=m_requested;proposed[id]=enabled;
    const auto plan=ModResolution::Resolve(BuildLoadSpecs(proposed));std::set<std::string> planned(plan.order.begin(),plan.order.end());
    // A single toggle must not silently deactivate other running mods.
    for(const auto& m:m_mods)if(m->IsEnabled()&&m->GetId()!=id&&!planned.count(m->GetId())){
        m_requestFeedback=std::string("Change refused: would disable ")+m->GetName()+". Disable it first.";
        DQB2Log::Write("Mod change rejected: %s",m_requestFeedback.c_str());return false;
    }
    if(persistent){
        if(enabled&&!requestedMod->IsEnabled()){
            // Verified world, exact package consent and mandatory local backup.
            // Never permit a manifest or ordinary saved config to initialize state.
            if(!planned.count(id)||!SaveStartProbe::AuthorizePersistent(*requestedMod,m_modsDir,allowFresh)){
                m_requestFeedback=ML("persistent_refused","Persistent activation refused. Check the backup, exact save state, or allow a new state if appropriate.");return false;
            }
        }else if(!enabled){
#ifdef DQB2_ENABLE_PERSISTENT_BETA
            if(PersistentConsent::Get(m_persistentConsent,m_persistentAccount,id)&&
               !PersistentConsent::Change(std::filesystem::path(m_modsDir)/L"persistent-consent.json",m_persistentConsent,m_persistentAccount,id,{})){
                m_requestFeedback=ML("persistent_consent_write_failed","Could not save the remembered choice. The mod was not disabled.");return false;
            }
#endif
            if((requestedMod->IsEnabled()||Requested(*requestedMod))&&!SaveStartProbe::DisarmPersistent(id)){
                m_requestFeedback=ML("persistent_busy","Wait for the current save to finish.");return false;
            }
        }
    }
    m_requestFeedback.clear();
#ifdef DQB2_ENABLE_PERSISTENT_BETA
    if(persistent&&enabled&&remember&&!automatic&&!consentIdentity.empty()&&
       !PersistentConsent::Change(std::filesystem::path(m_modsDir)/L"persistent-consent.json",m_persistentConsent,m_persistentAccount,id,PersistentConsent::Choice{consentIdentity,allowFresh}))
        m_requestFeedback=ML("persistent_remember_failed","Enabled for this world only; could not remember your choice.");
#endif
    m_requested=std::move(proposed);m_planDirty=true;return true;
}
void ModManager::ActivateRememberedPersistent(){
#ifdef DQB2_ENABLE_PERSISTENT_BETA
    if(m_persistentAccount.empty()||!SaveStartProbe::PersistentAvailable())return;
    m_persistentConsent=PersistentConsent::Load(std::filesystem::path(m_modsDir)/L"persistent-consent.json");
    auto desired=m_requested;std::map<std::string,bool> candidates;
    for(auto& mod:m_mods){
        if(!mod->QueryFlag("persistent_package")||mod->IsEnabled())continue;
        const auto id=mod->GetId();const auto choice=PersistentConsent::Get(m_persistentConsent,m_persistentAccount,id);
        if(!choice)continue;
        if(GetManagedConsentIdentity(mod.get())!=choice->identity){
            // A replaced binary/manifest cannot inherit an older consent.
            PersistentConsent::Change(std::filesystem::path(m_modsDir)/L"persistent-consent.json",m_persistentConsent,m_persistentAccount,id,{});
            m_requestFeedback=ML("persistent_changed","A persistent package changed. Review and enable it again.");continue;
        }
        desired[id]=true;candidates[id]=choice->allowFresh;
    }
    const auto plan=ModResolution::Resolve(BuildLoadSpecs(desired));
    for(const auto& id:plan.order){
        const auto candidate=candidates.find(id);if(candidate==candidates.end())continue;
        if(RequestEnabled(id,true,true,candidate->second,false,true)){
            ApplyDependencyPlan();
            auto* mod=FindModById(id);
            if(!mod||!mod->IsEnabled())break;
            DQB2Log::Write("Persistent package: remembered consent activated in verified world");
        }
    }
    if(!candidates.empty())SaveConfig();
#endif
}
void ModManager::RenderPersistentConsent(){
#ifdef DQB2_ENABLE_PERSISTENT_BETA
    if(m_pendingPersistent.empty())return;
    auto* mod=FindModById(m_pendingPersistent);
    if(!mod||!SaveStartProbe::PersistentAvailable()){ClearPersistentConsent();return;}
    ImGui::Separator();
    ImGui::TextColored(DQB2Overlay::UiColor(0xFFE5A0),"%s: %s",ML("persistent_consent_title","Experimental persistent mod"),mod->GetName().c_str());
    ImGui::TextWrapped("%s",ML("persistent_consent_warning","This mod can permanently change game data. Removing it will not undo those changes. The manager creates a verified local backup before activation."));
    ImGui::Checkbox(MLID("persistent_backup_confirm","I understand and accept the risks","persistent_backup").c_str(),&m_backupConfirmed);
    ImGui::Checkbox(MLID("persistent_fresh_confirm","Allow new mod state if no exact snapshot exists","persistent_fresh").c_str(),&m_allowFresh);
    ImGui::TextWrapped("%s",ML("persistent_fresh_hint","Required when the selected save has no exact mod snapshot (including first use). Otherwise leave unchecked to restore only."));
    ImGui::TextWrapped("%s",ML("persistent_remember_hint","Remembering applies to this save account and this exact package. Future verified loads are backed up before the mod is enabled."));
    ImGui::BeginDisabled(!m_backupConfirmed||SaveStartProbe::PersistentBusy());
    const bool remember=ImGui::Button(MLID("persistent_remember_confirm","Enable and remember","persistent_remember").c_str());
    ImGui::SameLine();
    const bool once=ImGui::Button(MLID("persistent_enable_confirm","This world only","persistent_enable").c_str());
    if(remember||once){
        const auto id=m_pendingPersistent;
        if(RequestEnabled(id,true,true,m_allowFresh,remember)){
            SaveConfig();ClearPersistentConsent();
        }
    }
    ImGui::EndDisabled();ImGui::SameLine();
    if(ImGui::Button(MLID("persistent_cancel","Cancel","persistent_cancel").c_str()))ClearPersistentConsent();
    if(!m_requestFeedback.empty())ImGui::TextWrapped("%s",m_requestFeedback.c_str());
    ImGui::Separator();
#endif
}
void ModManager::ApplyDependencyPlan(){
    const auto specs=BuildLoadSpecs(m_requested);const auto result=ModResolution::Resolve(specs);m_blocked=result.blocked;
    std::set<std::string> planned(result.order.begin(),result.order.end());
    for(auto it=m_mods.rbegin();it!=m_mods.rend();++it)if((*it)->IsEnabled()&&!planned.count((*it)->GetId()))(*it)->SetEnabled(false);
    std::map<std::string,size_t> rank;for(size_t i=0;i<result.order.size();++i)rank[result.order[i]]=i;
    std::stable_sort(m_mods.begin(),m_mods.end(),[&](const auto& a,const auto& b){auto ai=rank.find(a->GetId()),bi=rank.find(b->GetId());if(ai==rank.end())return false;if(bi==rank.end())return true;return ai->second<bi->second;});
    for(auto& m:m_mods){const auto id=m->GetId();if(!planned.count(id))continue;
        const auto it=std::find_if(specs.begin(),specs.end(),[&](const auto& spec){return spec.id==id;});bool ready=true;
        if(it!=specs.end())for(const auto& req:it->requires){auto* dep=FindModById(req.id);if(!dep||!dep->IsEnabled()){ready=false;m_blocked[id]={ModResolution::Reason::BlockedDependency,req.id};break;}}
        if(!ready){if(m->IsEnabled())m->SetEnabled(false);continue;}
        if(!m->IsEnabled())m->SetEnabled(true);
        if(!m->IsEnabled())m_blocked[id]={ModResolution::Reason::ActivationFailed,id};
    }
    for(const auto& b:m_blocked)DQB2Log::Write("Mod resolver: %s blocked (%s: %s)",b.first.c_str(),ModResolution::ReasonName(b.second.code),b.second.related.c_str());
    m_planDirty=false;
}

void ModManager::Update(float dt) {
    if (!m_initialized) return;
    m_mem.Update();
    if(m_planDirty){
        if(!m_mem.IsInGame())for(auto& mod:m_mods)if(mod->QueryFlag("persistent_package")){
            m_requested[mod->GetId()]=false;
        }
        ApplyDependencyPlan();SaveConfig();
    }
    // Verify current native selection. Persistent preview packages require
    // verified in-world opt-in, or explicit account-specific remembered consent.
    const auto selectedRevision=ArchiveTrace::ObserveSaveWorld(m_mem.IsInGame(),m_mem.GetSnapshot().currentIsland);
    SaveStartProbe::Flush();
    SaveStartProbe::FinishShadow(ArchiveTrace::TakeVerifiedWrite(),m_mem.IsInGame());
    if(!SaveStartProbe::PersistentHealthy()){
        for(auto& mod:m_mods)if(mod->QueryFlag("persistent_package")){
            if(mod->IsEnabled())mod->SetEnabled(false);
            if(Requested(*mod)){m_requested[mod->GetId()]=false;m_planDirty=true;}
        }
    }
    if(!m_mem.IsInGame()||selectedRevision)ClearPersistentConsent();
    if(!m_mem.IsInGame())m_persistentAccount.clear();
    if(selectedRevision){
        SaveStartProbe::BindShadow(*selectedRevision);
        m_persistentAccount=selectedRevision->scope.root;
        ActivateRememberedPersistent();
        const auto& f=selectedRevision->fingerprint;
        DQB2Log::Write("SaveIdentity: slot=%d kind=%s stage=%d; private fingerprint ready",
            selectedRevision->scope.slot,f.type==SaveRevision::Type::Manual?"manual":"auto",f.stage);
    }

    // Track the Builder's live XZ walk direction so crowded NPC targeting prefers who you're actually facing!
    const auto& gs = m_mem.GetSnapshot();
    if (gs.inGame && std::isfinite(gs.playerX) && std::isfinite(gs.playerZ)) {
        if (!m_hasLastPlayerPos) {
            m_lastPlayerX = gs.playerX;
            m_lastPlayerZ = gs.playerZ;
            m_hasLastPlayerPos = true;
        } else {
            float mx = gs.playerX - m_lastPlayerX;
            float mz = gs.playerZ - m_lastPlayerZ;
            float stepSq = mx * mx + mz * mz;
            if (stepSq > 100.0f) {
                // Island warp / teleport: reset cleanly
                m_lastPlayerX = gs.playerX;
                m_lastPlayerZ = gs.playerZ;
            } else if (stepSq >= 0.03f * 0.03f) {
                float step = std::sqrt(stepSq);
                float nx = mx / step;
                float nz = mz / step;
                if (!m_hasPlayerFacing) {
                    m_playerFaceX = nx;
                    m_playerFaceZ = nz;
                    m_hasPlayerFacing = true;
                } else {
                    float bx = m_playerFaceX * 0.45f + nx * 0.55f;
                    float bz = m_playerFaceZ * 0.45f + nz * 0.55f;
                    float bLen = std::sqrt(bx * bx + bz * bz);
                    if (bLen > 0.01f) {
                        m_playerFaceX = bx / bLen;
                        m_playerFaceZ = bz / bLen;
                    }
                }
                m_lastPlayerX = gs.playerX;
                m_lastPlayerZ = gs.playerZ;
            }
        }
    } else {
        m_hasLastPlayerPos = false;
        m_hasPlayerFacing  = false;
    }

    for (auto& m : m_mods) {
        if (m->IsEnabled()) {
            m->OnTick(dt, m_mem);
        }
    }

    // Keep whichever villager you're currently talking/gifting/questing/proposing/titling with standing still & facing you!
    uint32_t holdSlot = 0;
    uint16_t holdCt   = 0;
    if (!IsOnTitleScreen()) {
        if (auto* ls = LifeSimInterface(FindModById("villager_life_sim"))) {
            if (ls->IsEnabled()) ls->GetActiveInteractionNpc(holdSlot, holdCt);
        }
        if (holdSlot == 0) {
            if (auto* qm = QuestInterface(FindModById("villager_quests"))) {
                if (qm->IsEnabled()) qm->GetActiveInteractionNpc(holdSlot, holdCt);
            }
        }
    }
    if (holdSlot != 0 && holdCt != 0) {
        m_mem.SetConversationHoldNpc(holdSlot, holdCt);
    } else {
        m_mem.ClearConversationHoldNpc();
    }

    // Tick toast notifications
    for (auto it = m_toasts.begin(); it != m_toasts.end(); ) {
        it->remainingSeconds -= dt;
        if (it->remainingSeconds <= 0.0f) it = m_toasts.erase(it);
        else ++it;
    }
}

void ModManager::PushToast(const std::string& title, const std::string& message, float durationSec) {
    m_toasts.push_back({ title, message, durationSec, durationSec });
    if (m_toasts.size() > 5) {
        m_toasts.erase(m_toasts.begin());
    }
}

bool ModManager::WantsModalCursor() const {
    if (auto* ls = LifeSimInterface(FindModById("villager_life_sim"))) {
        if (ls->IsEnabled() && (ls->IsBestowModalOpen() || ls->IsGiftModalOpen() || ls->IsSuccessionModalOpen())) return true;
    }
    return false;
}

void ModManager::CloseModalPopups() {
    if (auto* ls = LifeSimInterface(FindModById("villager_life_sim"))) {
        ls->CloseBestowModal();
        ls->CloseGiftModal();
    }
}

bool ModManager::HasAnyWorldPopupOpen() const {
    if (auto* ls = LifeSimInterface(FindModById("villager_life_sim"))) {
        if (ls->IsEnabled() && ls->HasWorldPopupOpen()) return true;
    }
    if (auto* qm = QuestInterface(FindModById("villager_quests"))) {
        if (qm->IsEnabled() && qm->HasActivePopup()) return true;
    }
    return false;
}

bool ModManager::HasNearbyTalkTarget() const {
    if (IsOnTitleScreen()) return false;
    if (auto* ls = LifeSimInterface(FindModById("villager_life_sim"))) {
        if (ls->IsEnabled()) {
            const auto& li = ls->GetNearbyActionInfo();
            if (li.chatSlot != 0 || li.graveIndex >= 0 || ls->HasWorldPopupOpen()) return true;
        }
    }
    return false;
}

void ModManager::DismissAllWorldPopups() {
    if (auto* ls = LifeSimInterface(FindModById("villager_life_sim"))) {
        ls->DismissWorldPopups();
    }
    if (auto* qm = QuestInterface(FindModById("villager_quests"))) {
        qm->DismissPopups();
    }
}

void ModManager::Render(bool& menuOpen, bool& titlePanelMinimized, int& quickPanel) {
    if (!m_initialized) return;
    titlePanelMinimized=titlePanelPreference.load();
    if(IsOnTitleScreen()||(!menuOpen&&quickPanel==0))ClearPersistentConsent();

    if (IsOnTitleScreen()) {
        quickPanel = 0;
        if (auto* ls = LifeSimInterface(FindModById("villager_life_sim"))) {
            ls->CloseBestowModal();
            ls->CloseGiftModal();
        }
    }

    // 1) Title Screen Mods Panel (automatically displayed right on the start/title screen!)
    if (IsOnTitleScreen() && !menuOpen) {
        RenderTitleScreenModPanel(titlePanelMinimized, menuOpen);
    }

    // 2) Full Tabbed Mod Manager (opened via Title Screen button or F1 / INSERT anytime)
    if (menuOpen) {
        quickPanel = 0;
        if (auto* ls = LifeSimInterface(FindModById("villager_life_sim"))) {
            ls->CloseBestowModal();
            ls->CloseGiftModal();
        }
        RenderFullManagerWindow(menuOpen);
    } else if (quickPanel != 0 && !IsOnTitleScreen()) {
        // 2b) Dedicated in-game interactive scrollable windows: [H] Villagers & Life Sim, [J] Quests Journal
        RenderQuickPanel(quickPanel, menuOpen);
    }

    // 2c) Interactive [K] Bestow Title & Profession modal + [U] Give Gift modal + Player Dynasty Succession modal!
    if (!IsOnTitleScreen()) {
        if (auto* ls = LifeSimInterface(FindModById("villager_life_sim"))) {
            if (ls->IsEnabled() && ls->IsBestowModalOpen()) {
                ls->RenderBestowTitleModal(m_mem);
            }
            if (ls->IsEnabled() && ls->IsGiftModalOpen()) {
                ls->RenderGiftModal(m_mem);
            }
            if (ls->IsEnabled() && ls->IsSuccessionModalOpen()) {
                ls->RenderSuccessionModal(m_mem);
            }
        }
    }

    // 3) Subtle in-game HUD overlays for enabled mods (permanent boxes OFF by default; popups only on demand!)
    m_leftHudBottomY = 0.0f;
    if (!IsOnTitleScreen()) {
        for (auto& m : m_mods) {
            if (m->IsEnabled()) m->OnRenderHud(m_mem);
        }
        if (!menuOpen && quickPanel == 0 && !WantsModalCursor()) {
            RenderNearbyNpcActionPill();
        }
    }

    // 4) Toast notifications (top-center clear sky, away from HP/Hearts & Minimap/Missions!)
    RenderToasts();
}

void ModManager::RenderTitleScreenModPanel(bool& titlePanelMinimized, bool& fullMenuOpen) {
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(24.0f, 24.0f), ImGuiCond_FirstUseEver);

    const bool native = DQB2Overlay::NativeChromeReady();
    const auto locales=ArchiveTrace::GetLocalizationStatuses();
    const bool hasLocale=!locales.empty();
    const auto activeLocales=static_cast<int>(std::count_if(locales.begin(),locales.end(),[](const auto& p){return p.active;}));
    if (titlePanelMinimized) {
        ImGuiWindowFlags miniFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                     ImGuiWindowFlags_NoSavedSettings;
        if (native) miniFlags |= ImGuiWindowFlags_NoBackground;
        ImGui::PushStyleColor(ImGuiCol_Border, DQB2Overlay::UiColor(0xF5F0E6));
        const bool miniVisible = ImGui::Begin("##DQB2ModsMini", nullptr, miniFlags);
        ImGui::PopStyleColor();
        if (miniVisible) {
            if (native) NativeChrome::WindowFrame(false);
            int enabledCount = 0;
            for (const auto& m : m_mods) if (m->IsEnabled()) enabledCount++;
            char label[64];
            snprintf(label, sizeof(label), "%s   %d/%zu  >###expand_mods", ML("mods","Mods"), enabledCount+activeLocales, m_mods.size()+locales.size());
            if (ImGui::Button(label)) {
                titlePanelMinimized = false;
                titlePanelPreference.store(false);
                SaveConfig();
            }
        }
        ImGui::End();
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(480.0f, 0.0f), ImGuiCond_Always);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;
    if (native) {
        flags |= ImGuiWindowFlags_NoBackground;
        // The original frame rim is inset from the window edge; reserve its
        // entire thickness plus breathing room instead of using the ImGui rim.
        const float unit = (std::max)(0.5f, (std::min)(io.DisplaySize.x / 1920.0f, io.DisplaySize.y / 1080.0f));
        const float inset = (std::max)(24.0f, 14.0f * unit + 10.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(inset, inset));
    }
    ImGui::PushStyleColor(ImGuiCol_Border, DQB2Overlay::UiColor(0xF5F0E6));
    const bool titleVisible = ImGui::Begin("Dragon Quest Builders 2 - Mods", nullptr, flags);
    ImGui::PopStyleColor();
    if (native) ImGui::PopStyleVar();
    if (titleVisible) {
        if (native) NativeChrome::WindowFrame(false);
        DrawMenuHeading(ML("mods","Mods"), 39.0f);
        ImGui::SameLine();
        if (ImGui::Button("-##MinimizeMods", ImVec2(29.0f, 34.0f))) {
            titlePanelMinimized=true;titlePanelPreference.store(true);SaveConfig();
        }
        int enabledCount = 0;
        for (const auto& m : m_mods) if (m->IsEnabled()) enabledCount++;

        ImGui::TextColored(DQB2Overlay::UiColor(0xFFE5A0), "%s (%d / %zu)",ML("installed","Installed Mods"),
                           enabledCount+activeLocales, m_mods.size()+locales.size());
        MutedWrapped(ML("enable_before_save","Toggle mods before loading a save."));
        if(hasLocale) MutedWrapped(ML("restart_packages","Language packages require a restart."));
        ImGui::Separator();

        const bool listVisible=ModListLayout::BeginTitleList(io.DisplaySize.y);
        bool changed=false;
        if(listVisible) {
        for(const auto& locale:locales)DrawStartupLocalization(locale);
        if (m_mods.empty() && !hasLocale) {
            ImGui::Spacing();
            ImGui::TextColored(DQB2Overlay::UiColor(0xFFE5A0), "DQB2 Mod Manager is active - no mods installed yet!");
            ImGui::TextWrapped("To install a mod from Nexus, extract its ZIP directly into your main Dragon Quest Builders 2 folder so its .dqb2mod package (or .dll plugin) lands inside mods\\, then restart the game.");
            ImGui::Spacing();
        }

        for (auto* m : DisplayMods()) {
            ImGui::PushID(m->GetId().c_str());
            bool en = RequestedForUi(*m);
            const bool active=m->IsEnabled();
            ImVec4 statusCol = active ? DQB2Overlay::UiColor(0x72EEC6) : DQB2Overlay::UiColor(0xB0B0B5);
            if (ImGui::Checkbox("##toggle", &en)) {
                changed = RequestEnabled(m->GetId(),en) || changed;
            }
            ImGui::SameLine();
            ImGui::TextWrapped("%s",m->GetName().c_str());
            const bool nameHovered=ImGui::IsItemHovered();
            ImGui::Indent(28.0f);
            const auto reason=BlockReason(m->GetId());
            ImGui::TextColored(statusCol,"%s",active?ML("live_enabled","ENABLED"):(reason.empty()?ML("live_disabled","DISABLED"):ML("blocked","BLOCKED")));
            if(!reason.empty()&&ImGui::IsItemHovered())ImGui::SetTooltip("%s",reason.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("v%s",m->GetVersion().c_str());
            if(m_mods.size()<=4)MutedWrapped(m->GetDescription().c_str());
            else if(nameHovered)ImGui::SetTooltip("%s",m->GetDescription().c_str());
            ImGui::Unindent(28.0f);
            ImGui::Spacing();
            ImGui::PopID();
        }
        }
        ImGui::EndChild();
        if (changed) SaveConfig();
        if(!m_requestFeedback.empty())ImGui::TextWrapped("%s",m_requestFeedback.c_str());

        ImGui::Separator();
        if (NativeChrome::ActionButton(ML("open","Open Mod Manager   [F1]"), -1.0f, 34.0f)) {
            fullMenuOpen = true;
        }
        // Status only: no hints for absent or disabled gameplay mods.
        const auto currentLocales=ArchiveTrace::GetLocalizationStatuses();
        const bool restart=std::any_of(currentLocales.begin(),currentLocales.end(),[](const auto& p){return p.available&&p.supported&&p.requested!=p.active;});
        if(restart||!m_blocked.empty()||!m_requestFeedback.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text,DQB2Overlay::UiColor(0xFFE5A0));
            if(restart) ImGui::TextWrapped("%s",ML("footer_restart","Game restart required."));
            if(!m_blocked.empty()) ImGui::TextWrapped(ML("footer_blocked","Blocked mods: %zu. See the mod list for details."),m_blocked.size());
            if(!m_requestFeedback.empty()) ImGui::TextWrapped("%s",ML("footer_refused","Change refused. Check dependencies."));
            ImGui::PopStyleColor();
        }
    }
    ImGui::End();
    (void)io;
}

void ModManager::RenderFullManagerWindow(bool& menuOpen) {
    ImGuiIO& io = ImGui::GetIO();
    const float winW=(std::max)(320.0f,(std::min)(1100.0f,io.DisplaySize.x-48.0f));
    const float winH=ModListLayout::FullWindowDefaultHeight(io.DisplaySize.y);
    ImGui::SetNextWindowSize(ImVec2(winW,winH),ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2((std::min)(640.0f,winW),(std::min)(400.0f,winH)),ImVec2((std::max)(winW,io.DisplaySize.x-24), ModListLayout::FullWindowMaxHeight(io.DisplaySize.y)));
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x*0.5f,io.DisplaySize.y*0.5f),ImGuiCond_FirstUseEver,ImVec2(0.5f,0.5f));
    ImGui::PushStyleColor(ImGuiCol_Border,DQB2Overlay::UiColor(0xF5F0E6));
    const bool native=DQB2Overlay::NativeChromeReady();
    const ImGuiWindowFlags flags=ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoCollapse|(native?ImGuiWindowFlags_NoBackground:0);
    const bool managerVisible=ImGui::Begin("DQB2 Mod Manager  [F1 / X to Close]",nullptr,flags);
    ImGui::PopStyleColor();
    static ImGuiTextFilter search;
    static bool enabledOnly=false;
    static std::string selectedId;
    static bool openDetails=false;
    if(managerVisible){
        if(native)NativeChrome::WindowFrame(true);
        DrawMenuHeading(ML("manager","Mod Manager"),138.0f);ImGui::SameLine();
        if(ImGui::Button(MLID("close","Close [X]","close_full").c_str(),ImVec2(128,34)))menuOpen=false;
        RenderPersistentConsent();
        if(ImGui::BeginTabBar("##MainModTabs")){
            if(ImGui::BeginTabItem(MLID("mods","Mods","tab_mods").c_str())){
                const auto locales=ArchiveTrace::GetLocalizationStatuses();
                if(!locales.empty()){
                    ImGui::TextColored(DQB2Overlay::UiColor(0xFFE5A0),"%s",ML("startup","Startup packages"));
                    if(ModListLayout::BeginStartupList()){
                        for(const auto& locale:locales)DrawStartupLocalization(locale);
                    }
                    ImGui::EndChild();
                    ImGui::Separator();
                }
                ImGui::TextColored(DQB2Overlay::UiColor(0xFFE5A0),"%s",ML("runtime","Runtime mods"));
                MutedWrapped(ML("order_hint","List positions are stable. Order shows the actual dependency-resolved loading order."));
                search.Draw(MLID("search","Search","mod_filter").c_str(),(std::min)(300.0f,ImGui::GetContentRegionAvail().x*0.55f));
                ImGui::SameLine();if(ModListLayout::DrawEnabledFilter(enabledOnly,MLID("enabled_only","Enabled only","enabled_filter").c_str())) DQB2Log::Write("Mod browser: enabled-only filter %s",enabledOnly?"on":"off");
                if(!m_requestFeedback.empty())ImGui::TextWrapped("%s",m_requestFeedback.c_str());
                bool changed=false;
                if(ModListLayout::BeginRuntimeTable()){
                    ImGui::TableSetupScrollFreeze(0,1);
                    ImGui::TableSetupColumn(ML("order","Order"),ImGuiTableColumnFlags_WidthFixed,54);
                    ImGui::TableSetupColumn(ML("mod_author","Mod / author"),ImGuiTableColumnFlags_WidthStretch,3.0f);
                    ImGui::TableSetupColumn(ML("version","Version"),ImGuiTableColumnFlags_WidthFixed,85);
                    ImGui::TableSetupColumn(ML("state","State"),ImGuiTableColumnFlags_WidthFixed,105);
                    ImGui::TableSetupColumn(ML("enabled","Enabled"),ImGuiTableColumnFlags_WidthFixed,78);
                    ImGui::TableHeadersRow();
                    std::map<std::string,size_t> activeOrder;size_t nextOrder=1;
                    for(const auto& m:m_mods) if(m->IsEnabled()) activeOrder[m->GetId()]=nextOrder++;
                    for(auto* m:DisplayMods()){
                        const auto name=m->GetName(),id=m->GetId(),author=m->GetAuthor(),version=m->GetVersion();
                        const auto haystack=name+" "+id+" "+author+" "+version;
                        if((enabledOnly&&!m->IsEnabled())||!search.PassFilter(haystack.c_str()))continue;
                        ImGui::PushID(m);ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);if(m->IsEnabled())ImGui::Text("%zu",activeOrder.at(id));else ImGui::TextDisabled("-");
                        ImGui::TableSetColumnIndex(1);
                        if(ImGui::Selectable(name.c_str(),selectedId==id)){selectedId=id;openDetails=true;}
                        if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",m->GetDescription().c_str());
                        ImGui::TextDisabled("%s",author.c_str());
                        ImGui::TableSetColumnIndex(2);ImGui::TextUnformatted(version.c_str());
                        ImGui::TableSetColumnIndex(3);const auto reason=BlockReason(id);ImGui::TextColored(DQB2Overlay::UiColor(m->IsEnabled()?0x72EEC6:reason.empty()?0xB0B0B5:0xFFE5A0),"%s",m->IsEnabled()?ML("active","Active"):reason.empty()?ML("inactive","Inactive"):ML("blocked","Blocked"));
                        if(!reason.empty()&&ImGui::IsItemHovered())ImGui::SetTooltip("%s",reason.c_str());
                        ImGui::TableSetColumnIndex(4);bool en=RequestedForUi(*m);if(ImGui::Checkbox("##enabled",&en)){changed=RequestEnabled(id,en)||changed;}
                        ImGui::PopID();
                    }
                    ImGui::EndTable();
                }
                if(changed)SaveConfig();
                ImGui::EndTabItem();
            }
            if(ImGui::BeginTabItem(MLID("settings","Settings","tab_settings").c_str())){
                ImGui::BeginChild("ManagerSettings",ImVec2(0,0),false);
                const auto* lifeSim=FindModById("villager_life_sim");
                const auto* quests=FindModById("villager_quests");
                const auto* skills=FindModById("skill_tree");
                const bool nearby=(lifeSim&&lifeSim->IsEnabled())||(quests&&quests->IsEnabled());
                if(nearby||(skills&&skills->IsEnabled())){
                    ImGui::TextColored(DQB2Overlay::UiColor(0xFFE5A0),"%s",ML("hotkeys","In-Game Quick Window Hotkeys"));RenderHotkeyPickers();ImGui::Spacing();
                    if(nearby){
                        ImGui::Separator();
                        if(!IsOnTitleScreen()){ImGui::TextWrapped("%s",ML("nearby_position","Nearby Villager Action Bar Position ([Q]/[T]/[U]/[K])"));RenderPromptBarPositionSettings();}
                        else MutedWrapped(ML("nearby_in_game","Nearby Villager settings are available in-game."));
                    }
                }else MutedWrapped(ML("settings_no_mods","No active mods with additional settings."));
                ImGui::EndChild();ImGui::EndTabItem();
            }
            if(ImGui::BeginTabItem(MLID("diagnostics","Diagnostics","tab_diagnostics").c_str())){RenderDiagnosticsTab();ImGui::EndTabItem();}
            const ImGuiTabItemFlags detailsFlags=openDetails?ImGuiTabItemFlags_SetSelected:0;openDetails=false;
            if(ImGui::BeginTabItem(MLID("details","Mod details","tab_details").c_str(),nullptr,detailsFlags)){
                IDQB2Mod* selected=FindModById(selectedId);
                if(!selected&&!m_mods.empty()){selected=DisplayMods().front();selectedId=selected->GetId();}
                const std::string preview=selected?selected->GetName():ML("no_mods","No runtime mods installed");
                ImGui::SetNextItemWidth((std::min)(420.0f,ImGui::GetContentRegionAvail().x));
                if(ImGui::BeginCombo(MLID("select_mod","Select mod","mod_selector").c_str(),preview.c_str())){
                    for(auto* m:DisplayMods()){ImGui::PushID(m);if(ImGui::Selectable(m->GetName().c_str(),selectedId==m->GetId())){selected=m;selectedId=m->GetId();}ImGui::PopID();}
                    ImGui::EndCombo();
                }
                if(selected){
                    ImGui::TextColored(DQB2Overlay::UiColor(0xFFE5A0),"%s v%s",selected->GetName().c_str(),selected->GetVersion().c_str());
                    ImGui::TextWrapped("%s: %s",ML("author","Author"),selected->GetAuthor().c_str());
                    ImGui::TextWrapped("%s",selected->GetDescription().c_str());
                    const auto links=GetManagedModLinks(selected);
                    if(!links.homepage.empty())PublicPageButton(ML("open_mod_page","Open mod page"),links.homepage,"mod_page");
                    if(!links.updates.empty())PublicPageButton(ML("view_releases","View releases on website"),links.updates,"mod_updates");
                    ImGui::Separator();
                    if(selected->IsEnabled())selected->OnRenderTab(m_mem);
                    else {ImGui::TextDisabled("%s",ML("enable_to_view","Enable this mod in the Mods tab to view its controls."));const auto reason=BlockReason(selectedId);if(!reason.empty())ImGui::TextWrapped("%s",reason.c_str());}
                }
                ImGui::EndTabItem();
            }
            if(ImGui::BeginTabItem(MLID("about","About","tab_about").c_str())){
                ImGui::TextColored(DQB2Overlay::UiColor(0xFFE5A0),"DQB2 Mod Manager v%s",DQB2ManagerVersion);
                ImGui::Separator();
                ImGui::TextWrapped("%s",ML("credit_original","Original SDK and gameplay mods by jerue963410Ai. Thank you for sharing the source and making this possible!"));
                ImGui::TextWrapped("%s",ML("credit_community","Community development and integration: AcTePuKc."));
                ImGui::TextWrapped("%s",ML("credit_license","MIT license. Third-party notices are included with the distribution."));
                PublicPageButton(ML("original_project_page","Original Mod Manager on Nexus"),"https://www.nexusmods.com/dragonquestbuilders2/mods/9","original_project");
                ImGui::Separator();
                MutedWrapped(ML("credit_updates","Versions and declared website links are shown in Mod details. Links open only when clicked; no automatic update checks or downloads."));
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
}

namespace {

struct HotkeyOption {
    int         vk;
    const char* label;
};

// Verified unused keys in DQB2 PC & Steam (never includes WASD, QERF, CVZX, IMB, 1-0, Tab, Esc, Space, Shift, Ctrl, Alt, F12)
constexpr HotkeyOption kSafeHotkeyOptions[] = {
    { 'H',        "H" },
    { 'J',        "J" },
    { 'K',        "K" },
    { 'L',        "L" },
    { 'O',        "O" },
    { 'P',        "P" },
    { 'U',        "U" },
    { VK_OEM_4,   "[" },
    { VK_OEM_6,   "]" },
    { VK_F2,      "F2" },
    { VK_F3,      "F3" },
    { VK_F4,      "F4" },
    { VK_F6,      "F6" },
    { VK_F7,      "F7" }
};
constexpr size_t kSafeHotkeyCount = sizeof(kSafeHotkeyOptions) / sizeof(kSafeHotkeyOptions[0]);

bool IsSafeHotkey(int vk) {
    for (size_t i = 0; i < kSafeHotkeyCount; ++i) {
        if (kSafeHotkeyOptions[i].vk == vk) return true;
    }
    return false;
}

} // namespace

const char* ModManager::GetKeyName(int vk) {
    for (size_t i = 0; i < kSafeHotkeyCount; ++i) {
        if (kSafeHotkeyOptions[i].vk == vk) return kSafeHotkeyOptions[i].label;
    }
    if (vk == VK_F1) return "F1";
    if (vk == VK_INSERT) return "Insert";
    return "?";
}

void ModManager::SetVillagersHotkey(int vk) {
    if (!IsSafeHotkey(vk)) return;
    if (vk == m_questsHotkey)    m_questsHotkey    = m_villagersHotkey;
    if (vk == m_skillTreeHotkey) m_skillTreeHotkey = m_villagersHotkey;
    m_villagersHotkey = vk;
    SaveConfig();
}

void ModManager::SetQuestsHotkey(int vk) {
    if (!IsSafeHotkey(vk)) return;
    if (vk == m_villagersHotkey) m_villagersHotkey = m_questsHotkey;
    if (vk == m_skillTreeHotkey) m_skillTreeHotkey = m_questsHotkey;
    m_questsHotkey = vk;
    SaveConfig();
}

void ModManager::SetSkillTreeHotkey(int vk) {
    if (!IsSafeHotkey(vk)) return;
    if (vk == m_villagersHotkey) m_villagersHotkey = m_skillTreeHotkey;
    if (vk == m_questsHotkey)    m_questsHotkey    = m_skillTreeHotkey;
    m_skillTreeHotkey = vk;
    SaveConfig();
}

void ModManager::SetNpcInteractRange(float blocks) {
    if (!std::isfinite(blocks)) return;
    m_npcInteractRange = (std::max)(1.3f, (std::min)(4.5f, blocks));
    SaveConfig();
}

void ModManager::SetPromptBarPosition(int anchor, float offsetX, float offsetY) {
    if (anchor < 0 || anchor > 4) anchor = 0;
    if (!std::isfinite(offsetX)) offsetX = 0.0f;
    if (!std::isfinite(offsetY)) offsetY = 0.0f;
    m_promptBarAnchor  = anchor;
    m_promptBarOffsetX = (std::max)(-600.0f, (std::min)(600.0f, offsetX));
    m_promptBarOffsetY = (std::max)(-400.0f, (std::min)(400.0f, offsetY));
    SaveConfig();
}

void ModManager::RenderPromptBarPositionSettings() {
    static const char* kAnchors[] = {
        "Top-Center (Default - Clear of Dialogue & Hotbar)",
        "Top-Left (Below HP & Hearts)",
        "Top-Right (Below Minimap)",
        "Bottom-Center (Classic)",
        "Hidden (Keys Still Work!)"
    };
    int a = m_promptBarAnchor;
    float ox = m_promptBarOffsetX;
    float oy = m_promptBarOffsetY;
    bool changed = false;

    ImGui::SetNextItemWidth(340.0f);
    if (ImGui::Combo("NPC Prompt Bar Location##GlobalPromptAnchor", &a, kAnchors, 5)) {
        changed = true;
    }
    if (a != 4) {
        ImGui::SetNextItemWidth(170.0f);
        if (ImGui::SliderFloat("Horizontal Offset (X)##GlobalPromptOffX", &ox, -500.0f, 500.0f, "%.0f px")) {
            changed = true;
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(170.0f);
        if (ImGui::SliderFloat("Vertical Offset (Y)##GlobalPromptOffY", &oy, -300.0f, 300.0f, "%.0f px")) {
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Reset##GlobalPromptReset")) {
            a = 0; ox = 0.0f; oy = 0.0f;
            changed = true;
        }
    }
    if (changed) {
        SetPromptBarPosition(a, ox, oy);
    }
}

float ModManager::ScoreNpcTarget(float px, float py, float pz, float nx, float ny, float nz, float& outDist) const {
    float dx = nx - px;
    float dy = ny - py;
    float dz = nz - pz;
    outDist = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (std::fabs(dy) > 1.85f || outDist > m_npcInteractRange) {
        return 9999.0f;
    }
    float score = outDist;
    if (m_hasPlayerFacing) {
        float hLen = std::sqrt(dx * dx + dz * dz);
        if (hLen > 0.05f) {
            float dot = (dx / hLen) * m_playerFaceX + (dz / hLen) * m_playerFaceZ;
            // Strong preference for the NPC you walked up to & are facing when villagers stand shoulder-to-shoulder!
            score -= 0.55f * dot;
        }
    }
    return score;
}

void ModManager::RenderHotkeyPickers() {
    const auto active=[this](const char* id){const auto* m=FindModById(id);return m&&m->IsEnabled();};
    if(active("villager_life_sim")){
    ImGui::SetNextItemWidth(100.0f);
    if (ImGui::BeginCombo(MLID("hotkey_villagers","Villagers Window Key","GlobalVilKey").c_str(), GetKeyName(m_villagersHotkey))) {
        for (size_t i = 0; i < kSafeHotkeyCount; ++i) {
            bool sel = (kSafeHotkeyOptions[i].vk == m_villagersHotkey);
            if (ImGui::Selectable(kSafeHotkeyOptions[i].label, sel)) {
                SetVillagersHotkey(kSafeHotkeyOptions[i].vk);
            }
        }
        ImGui::EndCombo();
    }
    }
    if(active("villager_quests")){
    ImGui::SetNextItemWidth(100.0f);
    if (ImGui::BeginCombo(MLID("hotkey_quests","Quests Journal Key","GlobalQstKey").c_str(), GetKeyName(m_questsHotkey))) {
        for (size_t i = 0; i < kSafeHotkeyCount; ++i) {
            bool sel = (kSafeHotkeyOptions[i].vk == m_questsHotkey);
            if (ImGui::Selectable(kSafeHotkeyOptions[i].label, sel)) {
                SetQuestsHotkey(kSafeHotkeyOptions[i].vk);
            }
        }
        ImGui::EndCombo();
    }
    }
    if(active("skill_tree")){
    ImGui::SetNextItemWidth(100.0f);
    if (ImGui::BeginCombo(MLID("hotkey_skills","Skill Tree Key","GlobalSklKey").c_str(), GetKeyName(m_skillTreeHotkey))) {
        for (size_t i = 0; i < kSafeHotkeyCount; ++i) {
            bool sel = (kSafeHotkeyOptions[i].vk == m_skillTreeHotkey);
            if (ImGui::Selectable(kSafeHotkeyOptions[i].label, sel)) {
                SetSkillTreeHotkey(kSafeHotkeyOptions[i].vk);
            }
        }
        ImGui::EndCombo();
    }
    }
}

void ModManager::RenderQuickPanel(int& quickPanel, bool& fullMenuOpen) {
    const bool isVillagers = (quickPanel == 1);
    const bool isQuests    = (quickPanel == 2);
    const bool isSkills    = (quickPanel == 3);
    const char* modId  = isVillagers ? "villager_life_sim" : (isQuests ? "villager_quests" : "skill_tree");
    const char* vilKey = GetKeyName(m_villagersHotkey);
    const char* qstKey = GetKeyName(m_questsHotkey);
    const char* sklKey = GetKeyName(m_skillTreeHotkey);

    char winTitle[128];
    if (isVillagers) {
        snprintf(winTitle, sizeof(winTitle), "Villagers & Life Sim  [%s / X to Close]###DQB2QuickPanel", vilKey);
    } else if (isQuests) {
        snprintf(winTitle, sizeof(winTitle), "Villager Quests Journal  [%s / X to Close]###DQB2QuickPanel", qstKey);
    } else {
        snprintf(winTitle, sizeof(winTitle), "Builder Skill Tree  [%s / X to Close]###DQB2QuickPanel", sklKey);
    }

    ImGuiIO& io = ImGui::GetIO();
    const float winW = (std::min)(1260.0f, (std::max)(760.0f, io.DisplaySize.x - 80.0f));
    const float winH = (std::min)(780.0f,  (std::max)(520.0f, io.DisplaySize.y - 80.0f));
    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f),
                            ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));

    bool open = true;
    if (ImGui::Begin(winTitle, &open, ImGuiWindowFlags_NoCollapse)) {
        // Quick switcher bar so the player can jump cleanly between Villagers, Quests, Skill Tree, and Mod Manager
        char switchBtn[64];
        bool needSameLine = false;
        if (!isVillagers) {
            snprintf(switchBtn, sizeof(switchBtn), "Villagers [%s]", vilKey);
            if (ImGui::SmallButton(switchBtn)) quickPanel = 1;
            needSameLine = true;
        }
        if (!isQuests) {
            if (needSameLine) ImGui::SameLine();
            snprintf(switchBtn, sizeof(switchBtn), "Quests [%s]", qstKey);
            if (ImGui::SmallButton(switchBtn)) quickPanel = 2;
            needSameLine = true;
        }
        if (!isSkills) {
            if (needSameLine) ImGui::SameLine();
            snprintf(switchBtn, sizeof(switchBtn), "Skill Tree [%s]", sklKey);
            if (ImGui::SmallButton(switchBtn)) quickPanel = 3;
            needSameLine = true;
        }
        if (needSameLine) ImGui::SameLine();
        if (ImGui::SmallButton("Full Mod Manager [F1]")) {
            quickPanel = 0;
            fullMenuOpen = true;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("  |  Mouse cursor & scroll active  |  Press [%s] or [X] to close",
                            isVillagers ? vilKey : (isQuests ? qstKey : sklKey));
        ImGui::Separator();

        IDQB2Mod* mod = FindModById(modId);
        if (!mod) {
            ImGui::Spacing();
            ImGui::TextColored(DQB2Overlay::UiColor(0xFFE5A0), "%s is not installed.",
                               isVillagers ? "Villager Life Sim" : (isQuests ? "Villager Quests & Requests" : "Builder Skill Tree"));
            ImGui::TextWrapped("Download its ZIP from Nexus and extract it into your Dragon Quest Builders 2 game folder (so its .dqb2mod file lands in mods\\), then restart the game.");
        } else if (!mod->IsEnabled()) {
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.36f, 1.0f), "%s is currently disabled.", mod->GetName().c_str());
            ImGui::Spacing();
            if (ImGui::Button("Enable Mod Now")) {
                if(RequestEnabled(mod->GetId(),true))SaveConfig();
            }
            RenderPersistentConsent();
            if(!m_requestFeedback.empty())ImGui::TextWrapped("%s",m_requestFeedback.c_str());
        } else {
            mod->OnRenderTab(m_mem);
        }
    }
    ImGui::End();

    if (!open) {
        quickPanel = 0;
    }
}

void ModManager::RenderDiagnosticsTab() {
    const auto& s = m_mem.GetSnapshot();
    ImGui::TextColored(DQB2Overlay::UiColor(0xFFE5A0), "DQB2 Live Memory & Loader Diagnostics");
    ImGui::TextWrapped("%s",ML("private_diagnostics","Diagnostics are local. Logs may contain save or character details; review and redact before sharing."));
    ImGui::Separator();

    ImGui::Text("Process: %s   (Module Base: 0x%llX)", s.exeName.c_str(), static_cast<unsigned long long>(s.moduleBase));
    ImGui::Text("WorldPtr RVA: 0x%llX   |   WorldBase: 0x%llX",
                static_cast<unsigned long long>(s.worldPtrRva),
                static_cast<unsigned long long>(s.worldBase));
    ImGui::Text("Detected State: %s", s.inGame ? "IN-GAME (Save Loaded)" : "TITLE SCREEN / LOADING");
    if (s.inGame) {
        ImGui::Text("Player Pos: (%.2f, %.2f, %.2f)   |   TimeOfDay: %.1f   |   Hearts: %d",
                    s.playerX, s.playerY, s.playerZ, s.timeOfDay, s.builderHearts);
    }
    ImGui::Text("NPC Table: %s  (Addr: 0x%llX, Stride: 0x%X, Island: %s)",
                s.npcTableFound ? "FOUND" : "NOT FOUND YET",
                static_cast<unsigned long long>(s.npcRecordBase),
                s.npcStride,
                DQB2Mem::MemoryBridge::GetIslandName(s.currentIsland));
    ImGui::Text("Live 3D Spawner: %s  (SpawnerMgr: 0x%p, ActorMgr: 0x%p)",
                s.liveSpawnerReady ? "READY (Auto-Spawn Active)" : "WAITING FOR SAVE LOAD",
                s.spawnerMgr,
                s.actorMgr);

    if (ImGui::Button("Rescan NPC Table in Memory")) {
        m_mem.ScanForNpcTable();
    }

    ImGui::Spacing();
    ImGui::Text("Recent Loader Log:");
    ImGui::BeginChild("LogBox", ImVec2(0, 260.0f), true);
    auto lines = DQB2Log::GetRecentLines();
    for (const auto& ln : lines) {
        ImGui::TextUnformatted(ln.c_str());
    }
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();
}

void ModManager::RenderNearbyNpcActionPill() {
    auto* lifeSim = LifeSimInterface(FindModById("villager_life_sim"));
    auto* quests  = QuestInterface(FindModById("villager_quests"));

    bool lsEnabled = (lifeSim && lifeSim->IsEnabled());
    bool qEnabled  = (quests && quests->IsEnabled());
    if (!lsEnabled && !qEnabled) return;

    // Hide the tiny hint pill whenever any mod popup box is already open!
    if ((lsEnabled && lifeSim->HasActivePopup()) || (qEnabled && quests->HasActivePopup())) {
        return;
    }

    std::string focusName;
    uint32_t    focusSlot = 0;
    std::vector<DQB2Overlay::NativeKeyHintItem> items;

    // If the Builder is carrying or standing next to a deceased Elder by a Gravestone/Coffin, show crisp burial action!
    if (lsEnabled) {
        const auto& li = lifeSim->GetNearbyActionInfo();
        if (li.burySlot != 0 && !li.buryName.empty()) {
            if (!li.burySiteOccupiedHint && !li.burySiteLabel.empty()) {
                std::vector<DQB2Overlay::NativeKeyHintItem> buryItems;
                buryItems.push_back({ "B", "Bury at " + li.burySiteLabel, IM_COL32(190, 232, 255, 255) });
                DQB2Overlay::RenderNativeNearbyActionBar(li.buryName, buryItems, m_promptBarAnchor, m_promptBarOffsetX, m_promptBarOffsetY);
                return;
            } else if (li.burySiteOccupiedHint) {
                std::vector<DQB2Overlay::NativeKeyHintItem> buryItems;
                std::string msg = "Occupied";
                if (!li.buryOccupiedByName.empty()) msg += " (" + li.buryOccupiedByName + ")";
                msg += " - place an empty Coffin or Gravestone";
                buryItems.push_back({ "!", msg, IM_COL32(255, 198, 130, 255) });
                DQB2Overlay::RenderNativeNearbyActionBar(li.buryName + " (Carried)", buryItems, m_promptBarAnchor, m_promptBarOffsetX, m_promptBarOffsetY);
                return;
            }
        }
    }

    // Pick ONE focused villager so [Q], [T], [U], [G], [K] never mix two different NPCs in a crowd!
    if (lsEnabled) {
        const auto& li = lifeSim->GetNearbyActionInfo();
        if (li.chatSlot != 0 && !li.chatName.empty()) {
            focusSlot = li.chatSlot;
            focusName = li.chatName;
        }
    }

    if (qEnabled) {
        const auto& qi = quests->GetNearbyQuestInfo();
        if (qi.slot != 0 && !qi.actionLabel.empty() && (focusSlot == 0 || qi.slot == focusSlot)) {
            if (focusName.empty()) focusName = qi.npcName;
            focusSlot = qi.slot;
            items.push_back({ "Q", qi.actionLabel, IM_COL32(255, 224, 86, 255) });
        }
    }
    if (lsEnabled) {
        const auto& li = lifeSim->GetNearbyActionInfo();
        if (li.chatSlot != 0 && !li.chatName.empty() && (focusSlot == 0 || li.chatSlot == focusSlot)) {
            if (focusName.empty()) focusName = li.chatName;
            items.push_back({ "T", "Talk", IM_COL32(255, 255, 255, 255) });
        } else if (focusSlot == 0 && li.graveIndex >= 0 && !li.graveName.empty()) {
            focusName = li.graveName + "'s " + li.graveSiteLabel;
            items.push_back({ "T", "Read Epitaph", IM_COL32(226, 236, 255, 255) });
        }
        if (li.giftSlot != 0 && !li.giftName.empty() && (focusSlot == 0 || li.giftSlot == focusSlot)) {
            if (focusName.empty()) focusName = li.giftName;
            items.push_back({ "U", "Give Gift", IM_COL32(150, 244, 204, 255) });
        }
        if (li.familySlot != 0 && !li.familyName.empty() && (focusSlot == 0 || li.familySlot == focusSlot)) {
            if (focusName.empty()) focusName = li.familyName;
            std::string baseLbl = li.familyActionLabel.empty() ? "Romance" : li.familyActionLabel;
            items.push_back({ "G", baseLbl, IM_COL32(255, 174, 210, 255) });
        }
        if (li.titleSlot != 0 && !li.titleName.empty() && (focusSlot == 0 || li.titleSlot == focusSlot)) {
            if (focusName.empty()) focusName = li.titleName;
            items.push_back({ "K", "Title / Job", IM_COL32(255, 216, 112, 255) });
        }
    }

    if (items.empty()) return;
    DQB2Overlay::RenderNativeNearbyActionBar(focusName, items, m_promptBarAnchor, m_promptBarOffsetX, m_promptBarOffsetY);
}

void ModManager::RenderToasts() {
    if (m_toasts.empty()) return;
    ImGuiIO& io = ImGui::GetIO();
    float y = 96.0f; // Top-center clear sky below Clock & Prompt Bar: never covers HP/Hearts or Minimap/Missions!

    for (size_t i = 0; i < m_toasts.size(); ++i) {
        const auto& t = m_toasts[i];
        float alpha = (std::min)(1.0f, t.remainingSeconds / 0.8f);
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, y), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(360.0f, 0.0f), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.88f * alpha);

        char id[32];
        snprintf(id, sizeof(id), "##Toast%zu", i);
        ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                                 ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoFocusOnAppearing;
        if (ImGui::Begin(id, nullptr, flags)) {
            ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, alpha), "%s", t.title.c_str());
            ImGui::TextWrapped("%s", t.message.c_str());
            y += ImGui::GetWindowHeight() + 8.0f;
        }
        ImGui::End();
    }
}

bool ModManager::WriteJsonAtomic(const std::wstring& path,const std::string& content){
    return LocalJsonStore::WriteAtomic(std::filesystem::path(path),content);
}
bool ModManager::ReadJsonWithBackup(const std::wstring& path,nlohmann::json& outJson){
    bool recovered=false;
    const bool ok=LocalJsonStore::ReadWithBackup(std::filesystem::path(path),outJson,&recovered);
    if(recovered)DQB2Log::Write("ModManager: Recovered local JSON configuration from backup");
    return ok;
}

void ModManager::SaveConfig() {
    if (m_configPath.empty()) return;
    try {
        // Preserve existing saved settings for any temporarily uninstalled mods!
        nlohmann::json root;
        ReadJsonWithBackup(m_configPath, root);
        if (!root.is_object()) root = nlohmann::json::object();

        if(!root.contains("ui")||!root["ui"].is_object())root["ui"]=nlohmann::json::object();
        root["ui"]["titlePanelMinimized"]=titlePanelPreference.load();
        root["hotkeys"] = {
            { "villagersKey",     m_villagersHotkey },
            { "questsKey",        m_questsHotkey },
            { "skillTreeKey",     m_skillTreeHotkey },
            { "npcInteractRange", m_npcInteractRange }
        };
        root["hud"] = {
            { "promptBarAnchor",  m_promptBarAnchor },
            { "promptBarOffsetX", m_promptBarOffsetX },
            { "promptBarOffsetY", m_promptBarOffsetY }
        };
        if (!root.contains("mods") || !root["mods"].is_object()) {
            root["mods"] = nlohmann::json::object();
        }
        for (const auto& m : m_mods) {
            root["mods"][m->GetId()] = {
                { "enabled",  Requested(*m) },
                { "settings", m->SaveConfig() }
            };
        }
        if (!WriteJsonAtomic(m_configPath, root.dump(2))) {
            DQB2Log::Write("ModManager: Failed to atomically save mod_config.json");
        }
    } catch (...) {
        DQB2Log::Write("ModManager: Failed to save mod_config.json");
    }
}

void ModManager::LoadConfig() {
    titlePanelPreference.store(true);
    nlohmann::json root=nlohmann::json::object();
    try {
        if(!m_configPath.empty()) ReadJsonWithBackup(m_configPath, root);
        if(!root.is_object())root=nlohmann::json::object();
        if(root.contains("ui")&&root["ui"].is_object()&&root["ui"].contains("titlePanelMinimized")&&root["ui"]["titlePanelMinimized"].is_boolean())titlePanelPreference.store(root["ui"]["titlePanelMinimized"].get<bool>());
        if (root.contains("hotkeys") && root["hotkeys"].is_object()) {
            const auto& hk = root["hotkeys"];
            int vKey = hk.value("villagersKey", static_cast<int>('H'));
            int qKey = hk.value("questsKey",    static_cast<int>('J'));
            int sKey = hk.value("skillTreeKey", static_cast<int>('L'));
            if (IsSafeHotkey(vKey)) m_villagersHotkey = vKey;
            if (IsSafeHotkey(qKey) && qKey != m_villagersHotkey) m_questsHotkey = qKey;
            if (IsSafeHotkey(sKey) && sKey != m_villagersHotkey && sKey != m_questsHotkey) m_skillTreeHotkey = sKey;
            if (hk.contains("npcInteractRange")) {
                float r = hk["npcInteractRange"].get<float>();
                if (std::isfinite(r) && r >= 1.3f && r <= 4.5f) m_npcInteractRange = r;
            }
        }
        if (root.contains("hud") && root["hud"].is_object()) {
            const auto& hud = root["hud"];
            int a = hud.value("promptBarAnchor", 0);
            float ox = hud.value("promptBarOffsetX", 0.0f);
            float oy = hud.value("promptBarOffsetY", 0.0f);
            if (a >= 0 && a <= 4) m_promptBarAnchor = a;
            if (std::isfinite(ox)) m_promptBarOffsetX = (std::max)(-600.0f, (std::min)(600.0f, ox));
            if (std::isfinite(oy)) m_promptBarOffsetY = (std::max)(-400.0f, (std::min)(400.0f, oy));
        }

    } catch (...) {
        DQB2Log::Write("ModManager: Could not parse global config; using defaults.");
    }
    std::vector<bool> desired;desired.reserve(m_mods.size());
    for(auto& m:m_mods){
        bool enabled=m->DefaultEnabled();
        try{
            if(root.contains("mods")&&root["mods"].is_object()&&root["mods"].contains(m->GetId())){
                const auto& entry=root["mods"][m->GetId()];
                if(entry.is_object()&&entry.contains("enabled"))enabled=entry["enabled"].is_boolean()&&entry["enabled"].get<bool>();
                if(entry.is_object()&&entry.contains("settings"))m->LoadConfig(entry["settings"]);
            }
        }catch(...){DQB2Log::Write("ModManager: invalid settings for %s",m->GetId().c_str());}
        if(m->QueryFlag("persistent_package"))enabled=false; // never auto-activate persistent preview
        desired.push_back(enabled);
    }
    // The saved enabled state and all settings are known before any activation.
    m_requested.clear();for(size_t i=0;i<m_mods.size();++i)m_requested[m_mods[i]->GetId()]=desired[i];
    ApplyDependencyPlan();
}
