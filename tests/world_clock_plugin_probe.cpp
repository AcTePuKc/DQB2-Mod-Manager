#include <Windows.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <filesystem>
#include <cmath>
#include "dqb2_plugin_api.h"
#include "mod_locale.h"
namespace { bool bg=true; }
namespace ArchiveTrace { const char* EffectiveLocale(){return bg?"bg":"en";} }
struct Fake {
 ModLocale::Catalog catalog; float time=100; bool dawn=false,freeze=false,localText=false,hud=false,supported=true; unsigned calls=0;
};
static Fake& F(void* p){return *static_cast<Fake*>(p);}
static const char* Tr(void* p,const char* key,const char* fallback){return F(p).catalog.Tr(key,fallback);}
static uint32_t Get(void* p,DQB2ClockSnapshotV1* s){if(!F(p).supported)return 0;*s={1,F(p).time,1};return 1;}
static uint32_t Set(void* p,float v){F(p).time=v;return 1;}
static const char* Island(void*,uint32_t){return "Island";}
static void Text(void* p,const char* text,uint32_t){if(static_cast<unsigned char>(text[0])>=0x80)F(p).localText=true;}
static void Noop(void*){}
static uint32_t Check(void* p,const char* label,uint32_t* v){auto& f=F(p);if(f.freeze&&std::strcmp(label,f.catalog.Tr("freeze","Freeze Time of Day"))==0){*v=1;f.freeze=false;return 1;}return 0;}
static uint32_t Button(void* p,const char* label){auto& f=F(p);if(f.dawn&&std::strcmp(label,f.catalog.Tr("dawn","Dawn (06:00)"))==0){f.dawn=false;return 1;}return 0;}
static uint32_t Slider(void*,const char*,float*,float,float,const char*){return 0;}
static void Hud(void* p,const char* a,const char*){F(p).hud=true;Text(p,a,0);}
int wmain(int argc,wchar_t** argv){
 if(argc!=3)return 2;std::filesystem::path dir(argv[1]),mgrDir(argv[2]);Fake f;f.catalog.Load(dir/L"locales","time_and_clock");
 ModLocale::Catalog manager;manager.Load(mgrDir,"mod_manager");if(std::strcmp(manager.Tr("mods","Mods"),"Mods")==0||static_cast<unsigned char>(manager.Tr("mods","Mods")[0])<0x80)return 3;
 if(std::strcmp(f.catalog.Tr("not_there","English fallback"),"English fallback")!=0)return 4;
 if(std::strcmp(manager.Tr("island.Isle of Awakening","Isle of Awakening"),"Isle of Awakening")==0)return 17;
 bg=false;if(std::strcmp(f.catalog.Tr("hud_time","Time"),"Time")!=0)return 5;bg=true;
 const auto dll=LoadLibraryExW((dir/L"world_clock.dll").c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);if(!dll)return 6;
 const auto query=reinterpret_cast<DQB2QueryPluginV1>(GetProcAddress(dll,"DQB2Mod_QueryV1"));if(!query)return 7;
 DQB2HostApiV1 host{sizeof(DQB2HostApiV1),1,&f,&Tr,&Get,&Set,&Island,&Text,&Noop,&Noop,&Noop,&Check,&Button,&Slider,&Hud};
 host.abi=99;if(query(&host))return 8;host.abi=1;const auto api=query(&host);if(!api||std::strcmp(api->id,"time_and_clock")||api->abi!=1)return 9;
 api->load_config("{\"showHudClock\":true,\"timeScale\":3}");api->tick(.5f);if(std::fabs(f.time-101)>0.001f)return 10;
 f.dawn=true;api->render_tab();if(std::fabs(f.time-10)>0.001f||!f.localText)return 11;
 f.freeze=true;api->render_tab();if(!api->query_flag("time.frozen"))return 12;api->disable();if(api->query_flag("time.frozen"))return 13;
 api->render_hud();if(!f.hud)return 14;const auto n=api->save_config(nullptr,0);std::string config(n,'\0');if(n<2||api->save_config(&config[0],n)!=n||config.find("timeScale")==std::string::npos)return 15;
 bg=false;f.localText=false;api->render_tab();if(f.localText)return 16;
 const float last=f.time;f.supported=false;f.dawn=true;api->tick(1);api->render_tab();if(f.time!=last||!f.dawn)return 18;FreeLibrary(dll);
 std::puts("PASS: independent DLL, ABI rejection, time control, freeze capability, HUD, config, Bulgarian manager/clock catalogs, English and missing-key fallback, canonical island and unsupported build refusal");return 0;
}
