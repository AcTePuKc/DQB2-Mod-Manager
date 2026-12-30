#include "mod_manager.h"
#include "imgui.h"
#include "imgui_internal.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
namespace fs=std::filesystem;
int main(int argc,char**argv){
 assert(argc==2);
 const auto dir=fs::absolute(argv[1]);fs::create_directories(dir);
 const auto config=dir/"mod_config.json";
 assert(!fs::exists(config));
 auto& mgr=ModManager::Instance();
 auto readPreference=[&](){std::ifstream f(config);nlohmann::json j;f>>j;return j.at("ui").at("titlePanelMinimized").get<bool>();};
 IMGUI_CHECKVERSION();ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize=ImVec2(1280,720);io.DeltaTime=1.0f/60;
 unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
 mgr.Initialize(dir.wstring());
 bool mini=false,full=false;int quick=0;
 auto frame=[&](){ImGui::NewFrame();mgr.Render(full,mini,quick);ImGui::Render();};
 for(int i=0;i<5;++i)frame();
 assert(mini&&readPreference());
 auto* small=ImGui::FindWindowByName("##DQB2ModsMini");assert(small&&small->Size.x>10);
 auto click=[&](float x,float y){io.AddMousePosEvent(x,y);frame();io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);frame();frame();};
 click(small->Pos.x+small->Size.x*0.5f,small->Pos.y+small->Size.y*0.5f);
 assert(!mini&&!readPreference());
 for(int i=0;i<4;++i)frame();
 auto* medium=ImGui::FindWindowByName("Dragon Quest Builders 2 - Mods");assert(medium);
 const auto pad=ImGui::GetStyle().WindowPadding;
 click(medium->Pos.x+medium->Size.x-pad.x-16.5f,medium->Pos.y+pad.y+17.f);
 assert(mini&&readPreference());
 mgr.Shutdown();mgr.Initialize(dir.wstring());mini=false;frame();assert(mini&&readPreference());mgr.Shutdown();
 ImGui::DestroyContext();
 std::puts("PASS: fresh minimized, expand saves normal, minimize saves collapsed, reload restores collapsed");
}
