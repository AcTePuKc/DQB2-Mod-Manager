#include "companion_api.h"
#include "imgui.h"
#include "mods/villager_life_sim.h"
#include "mods/villager_quests_mod.h"
#include <Windows.h>
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>
namespace fs=std::filesystem;
int main(int argc,char** argv){
 assert(argc==2);
 const fs::path stateDir=fs::absolute(argv[1]);fs::create_directories(stateDir);
 IMGUI_CHECKVERSION();ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize=ImVec2(1280,720);io.DeltaTime=1.0f/60;
 unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
 DQB2Mem::MemoryBridge dummy;
 const auto root=fs::current_path();
 for(const auto& item:{std::pair<const char*,const char*>{"VillagerLifeSim/villager_life_sim.dll","villager_life_sim"},{"VillagerQuests/villager_quests.dll","villager_quests"}}){
  const auto path=root/"packages"/item.first;
  HMODULE lib=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);if(!lib){std::printf("Load failed %lu\n",GetLastError());return 1;}
  const auto create=reinterpret_cast<CompanionCreate>(GetProcAddress(lib,"DQB2Companion_CreateV1"));
  const auto destroy=reinterpret_cast<CompanionDestroy>(GetProcAddress(lib,"DQB2Companion_DestroyV1"));assert(create&&destroy);
  auto abi=CurrentCompanionAbi();auto wrong=abi;wrong.buildId[0]^=1;assert(!create(&wrong));
  auto* mod=create(&abi);assert(mod&&mod->GetId()==item.second&&!mod->IsEnabled());
  mod->OnInit(stateDir.wstring());auto before=mod->SaveConfig();assert(before.is_object());mod->LoadConfig(before);
  mod->SetEnabled(true);assert(mod->IsEnabled());
  if(mod->GetId()=="villager_life_sim"){auto* x=LifeSimInterface(mod);assert(x&&x->IsEnabled()&&!x->GetVillagerLifeContext(123456).found);}
  else {auto* x=QuestInterface(mod);assert(x&&x->IsEnabled()&&!x->HasActivePopup());}
  mod->OnTick(0.02f,dummy);
  ImGui::NewFrame();ImGui::Begin("Companion probe");mod->OnRenderTab(dummy);ImGui::End();mod->OnRenderHud(dummy);ImGui::Render();assert(ImGui::GetDrawData());
  mod->SetEnabled(false);assert(!mod->IsEnabled());destroy(mod);
  // Revision mode: never read or overwrite a global sidecar, even on disable.
  const auto revDir=stateDir/"revision";fs::create_directories(revDir);
  const bool life=std::string(item.second)=="villager_life_sim";
  const auto pathState=revDir/(life?"lifesim_state.json":"quests_state.json");
  const std::string marker=life?R"({"currentDay":499})":R"({"totalCompleted":499})";
  {std::ofstream f(pathState,std::ios::binary);f<<marker;}
  auto* fresh=create(&abi);assert(fresh);
  auto* revision=RevisionStateInterface(fresh);assert(revision&&revision->SelectRevisionMode());
  fresh->OnInit(revDir.wstring());assert(!revision->SelectRevisionMode());
  nlohmann::json snapshot;
  assert(!revision->CaptureRevision(snapshot));
  fresh->SetEnabled(true);assert(!fresh->IsEnabled());
  assert(revision->PrepareRevision(nullptr)&&revision->CaptureRevision(snapshot));
  assert(snapshot.is_object()&&snapshot[life?"currentDay":"totalCompleted"]!=499);
  assert(!revision->PrepareRevision(nullptr));
  bool capturedOffThread=true;
  std::thread other([&]{nlohmann::json x;capturedOffThread=revision->CaptureRevision(x);});other.join();
  assert(!capturedOffThread);
  fresh->SetEnabled(true);assert(fresh->IsEnabled());fresh->OnTick(0.02f,dummy);
  fresh->SetEnabled(false);assert(!revision->CaptureRevision(snapshot));
  fresh->SetEnabled(true);assert(!fresh->IsEnabled());destroy(fresh);
  // Freshly allocated instance restores only an exact matching snapshot.
  if(life)snapshot["currentDay"]=17;else{snapshot["totalCompleted"]=23;snapshot["nextQuestUid"]=77;}
  auto* restored=create(&abi);auto* r=RevisionStateInterface(restored);
  assert(r&&r->SelectRevisionMode());restored->OnInit(revDir.wstring());
  assert(r->PrepareRevision(&snapshot));
  nlohmann::json actual;assert(r->CaptureRevision(actual)&&actual==snapshot);
  destroy(restored);
  auto* invalid=create(&abi);auto* bad=RevisionStateInterface(invalid);
  assert(bad&&bad->SelectRevisionMode());invalid->OnInit(revDir.wstring());
  const auto partial=nlohmann::json::object();
  assert(!bad->PrepareRevision(&partial)&&!bad->PrepareRevision(nullptr));
  invalid->SetEnabled(true);assert(!invalid->IsEnabled());destroy(invalid);
  {std::ifstream f(pathState,std::ios::binary);std::string data((std::istreambuf_iterator<char>(f)),{});assert(data==marker);}
  assert(!fs::exists(pathState.wstring()+L".bak"));
  FreeLibrary(lib);
  std::printf("PASS: %s revision-state isolation, one-shot restore, owner thread, no global writes\n",item.second);
  std::printf("PASS: %s ABI rejection, independent instance, config, lifecycle, shared ImGui\n",item.second);
 }
 // Verify manifest discovery by the real manager, without loading the game.
 const auto discover=stateDir/"discovery";fs::create_directories(discover);
 for(const auto& name:{"VillagerLifeSim","VillagerQuests","WorldClock"}){
  fs::create_directories(discover/name);
  fs::copy(root/"packages"/name,discover/name,fs::copy_options::recursive|fs::copy_options::overwrite_existing);
 }
 // A DLL that sets a process-local marker from DllMain proves discovery
 // does not execute even a defaultEnabled=true package or a loose DLL.
 SetEnvironmentVariableW(L"DQB2_PROBE_ATTACHED",nullptr);SetEnvironmentVariableW(L"DQB2_PROBE_ENABLED",nullptr);
 const auto legacy=discover/"LegacyProbe";fs::create_directories(legacy);
 fs::copy_file(root/"legacy_dll_probe.dll",discover/"loose_probe.dll");
 fs::copy_file(root/"legacy_dll_probe.dll",legacy/"legacy_dll_probe.dll");
 {std::ofstream f(legacy/"manifest.json");f<<R"({"id":"legacy_probe","name":"Legacy probe","version":"1.0.0","author":"Test","description":"Synthetic","type":"runtime-plugin","api":3,"sdk":"legacy-c-v1","lifecycle":"runtime","entrypoint":"legacy_dll_probe.dll","defaultEnabled":true,"saveImpact":"none"})";}
 auto& mgr=ModManager::Instance();mgr.Initialize(discover.wstring());
 wchar_t markerBuf[16]{};
 assert(!GetEnvironmentVariableW(L"DQB2_PROBE_ATTACHED",markerBuf,16));
 auto* legacyMod=mgr.FindModById("legacy_probe");assert(legacyMod&&!legacyMod->DefaultEnabled()&&!legacyMod->IsEnabled());
 legacyMod->SetEnabled(true);assert(legacyMod->IsEnabled());
 assert(GetEnvironmentVariableW(L"DQB2_PROBE_ATTACHED",markerBuf,16)==3&&wcscmp(markerBuf,L"yes")==0);
 assert(GetEnvironmentVariableW(L"DQB2_PROBE_ENABLED",markerBuf,16)==3&&wcscmp(markerBuf,L"yes")==0);
 legacyMod->SetEnabled(false);assert(GetEnvironmentVariableW(L"DQB2_PROBE_ENABLED",markerBuf,16)==2&&wcscmp(markerBuf,L"no")==0);
 std::puts("PASS: native legacy code runs only after explicit manifest activation");
 auto* life=mgr.FindModById("villager_life_sim");auto* quests=mgr.FindModById("villager_quests");
 assert(life&&quests&&!life->IsEnabled()&&!quests->IsEnabled());
 assert(!life->QueryInterface("lifesim.interactions.v1")&&!quests->QueryInterface("quests.interactions.v1"));
 assert(life->GetLoadSpec().optional.at(0).id=="time_and_clock");
 assert(quests->GetLoadSpec().optional.at(0).id=="villager_life_sim");
 auto* clock=mgr.FindModById("time_and_clock");assert(clock&&clock->QueryFlag("unsupported_game_profile")&&!clock->IsEnabled());
 clock->SetEnabled(true);assert(!clock->IsEnabled()&&!GetModuleHandleW(L"world_clock.dll"));
 assert(!GetModuleHandleW(L"villager_life_sim.dll")&&!GetModuleHandleW(L"villager_quests.dll"));
 assert(life->QueryFlag("persistent_save_pending")&&quests->QueryFlag("persistent_save_pending"));
 life->SetEnabled(true);quests->SetEnabled(true);assert(!life->IsEnabled()&&!quests->IsEnabled());
 assert(!GetModuleHandleW(L"villager_life_sim.dll")&&!GetModuleHandleW(L"villager_quests.dll"));
 mgr.Shutdown();
 std::puts("PASS: manager discovers separate manifests without loading either DLL");
 ImGui::DestroyContext();return 0;
}
