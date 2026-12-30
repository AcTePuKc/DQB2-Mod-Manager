#include "dqb2_plugin_api.h"
#include "json.hpp"
#include <cstdio>
#include <cstring>
#include <string>
#include <cmath>
#include <algorithm>
namespace {
const DQB2HostApiV1* h=nullptr;uint32_t show=1,freeze=0;float frozen=400,scale=1;
const char* T(const char* k,const char* en){return h->tr(h->context,k,en);}
void Text(const char* s,uint32_t role=0){h->text(h->context,s,role);}
void Tick(float dt){DQB2ClockSnapshotV1 s{};if(!h->clock_get(h->context,&s)||!s.in_game)return;if(freeze)h->clock_set(h->context,frozen);else if(scale>1.05f&&std::isfinite(dt)){float next=s.time_of_day+(scale-1)*dt;if(next>=1199)next=std::fmod(next,1199.f);h->clock_set(h->context,next);}}
void Tab(){
 DQB2ClockSnapshotV1 s{};const bool supported=h->clock_get(h->context,&s)!=0;Text(T("heading","World Clock & Time Controls"),2);h->separator(h->context);
 if(!supported){Text(T("unsupported_build","This game executable is not yet supported by the clock."),1);return;}
 h->checkbox(h->context,T("show_clock","Show compact Clock HUD in-game"),&show);
 if(!s.in_game){h->spacing(h->context);Text(T("load_save","Load a save file to adjust live time of day."),1);return;}
 float time=s.time_of_day;const int mins=static_cast<int>(time/1200.f*1440.f+360.f)%1440;char buf[256];std::snprintf(buf,sizeof(buf),"%s %02d:%02d (%.1f / 1200)",T("current_time","Current In-Game Time:"),mins/60,mins%60,time);Text(buf);
 if(h->slider_float(h->context,T("set_time","Set Time of Day"),&time,0,1195,"%.0f")){h->clock_set(h->context,time);if(freeze)frozen=time;}
 const char* keys[]={"dawn","noon","dusk","night"};const char* en[]={"Dawn (06:00)","Noon (12:00)","Dusk (18:00)","Night (22:00)"};const float v[]={10,300,650,900};
 for(int i=0;i<4;++i){if(i)h->same_line(h->context);if(h->button(h->context,T(keys[i],en[i]))){h->clock_set(h->context,v[i]);frozen=v[i];}}
 h->spacing(h->context);if(h->checkbox(h->context,T("freeze","Freeze Time of Day"),&freeze))frozen=s.time_of_day;
 if(!freeze){h->slider_float(h->context,T("speed","Day Speed Multiplier"),&scale,1,20,"%.1fx");Text(T("tip","Tip: Speeding up days also accelerates Villager Life Sim aging!"),1);}
}
void Hud(){DQB2ClockSnapshotV1 s{};if(!show||!h->clock_get(h->context,&s)||!s.in_game)return;const int mins=static_cast<int>(s.time_of_day/1200.f*1440.f+360.f)%1440;char buf[128],island[128];std::snprintf(buf,sizeof(buf),"%s %02d:%02d",T("hud_time","Time"),mins/60,mins%60);std::snprintf(island,sizeof(island),"| %s",h->island_name(h->context,s.island));h->compact_hud(h->context,buf,island);}
void Load(const char* raw){try{if(!raw)return;const auto j=nlohmann::json::parse(raw);if(j.contains("showHudClock")&&j["showHudClock"].is_boolean())show=j["showHudClock"].get<bool>()?1:0;if(j.contains("timeScale")&&j["timeScale"].is_number()){const float x=j["timeScale"].get<float>();if(std::isfinite(x))scale=(std::max)(1.f,(std::min)(20.f,x));}}catch(...) {}}
uint32_t Save(char* out,uint32_t cap){try{const auto s=nlohmann::json{{"showHudClock",show!=0},{"timeScale",scale}}.dump();const uint32_t n=static_cast<uint32_t>(s.size()+1);if(out&&cap>=n)std::memcpy(out,s.c_str(),n);return n;}catch(...){return 0;}}
uint32_t Flag(const char* k){return k&&std::strcmp(k,"time.frozen")==0&&freeze?1:0;}
void Disable(){freeze=0;}
const DQB2PluginV1 api={sizeof(DQB2PluginV1),DQB2_PLUGIN_ABI_V1,"time_and_clock",nullptr,&Disable,&Tick,&Tab,&Hud,&Load,&Save,&Flag};
}
extern "C" __declspec(dllexport) const DQB2PluginV1* DQB2Mod_QueryV1(const DQB2HostApiV1* host){if(!host||host->abi!=DQB2_PLUGIN_ABI_V1||host->size<sizeof(DQB2HostApiV1)||!host->tr||!host->clock_get||!host->clock_set||!host->island_name||!host->text||!host->separator||!host->spacing||!host->same_line||!host->checkbox||!host->button||!host->slider_float||!host->compact_hud)return nullptr;h=host;return &api;}
