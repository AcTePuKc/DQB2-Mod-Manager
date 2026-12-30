#include "imgui.h"
#include "mod_list_layout.h"
#include <cstdio>
#include <cmath>
int main(){
  for(const int h:{720,1080})for(const int count:{0,2,20,50,100}){
    IMGUI_CHECKVERSION();ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize=ImVec2(h*16.f/9.f,float(h));io.DeltaTime=1.f/60;
    unsigned char* pixels;int fw,fh;io.Fonts->GetTexDataAsRGBA32(&pixels,&fw,&fh);
    float listH=0,scroll=0,outerH=0,tableScroll=0;
    for(int k=0;k<8;++k){
      ImGui::NewFrame();ImGui::SetNextWindowPos(ImVec2(24,24));ImGui::SetNextWindowSize(ImVec2(480,0),ImGuiCond_Always);
      ImGui::Begin("compact",nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize);
      ImGui::Text("Installed mods: %d",count);ImGui::Separator();
      if(ModListLayout::BeginTitleList(float(h))){
        for(int i=0;i<count;++i){ImGui::PushID(i);bool enabled=true;ImGui::Checkbox("A representative mod name",&enabled);ImGui::PopID();}
        listH=ImGui::GetWindowHeight();scroll=ImGui::GetScrollMaxY();
      }ImGui::EndChild();ImGui::Button("Open Mod Manager",ImVec2(-1,34));ImGui::Text("Hotkeys F1, X");outerH=ImGui::GetWindowHeight();ImGui::End();
      ImGui::SetNextWindowPos(ImVec2(530,24));ImGui::SetNextWindowSize(ImVec2(700,(std::min)(660.f,float(h)-80)));ImGui::Begin("full");
      ImGui::Text("Search and fixed headings");
      if(ModListLayout::BeginRuntimeTable()){
        for(int j=0;j<5;++j)ImGui::TableSetupColumn("col");ImGui::TableSetupScrollFreeze(0,1);ImGui::TableHeadersRow();
        for(int i=0;i<count;++i){ImGui::TableNextRow();ImGui::TableSetColumnIndex(0);ImGui::Text("%d",i+1);ImGui::TableSetColumnIndex(1);ImGui::Text("Mod and author");}
        tableScroll=ImGui::GetScrollMaxY();ImGui::EndTable();
      }ImGui::End();ImGui::Render();
    }
    std::printf("%dp %3d mods: title child %.0f/%.0f scroll %.0f; outer %.0f; table scroll %.0f\n",h,count,listH,ModListLayout::TitleListMax(float(h)),scroll,outerH,tableScroll);
    if(listH>ModListLayout::TitleListMax(float(h))+1||outerH>h-24||(count>=50&&(scroll<=0||tableScroll<=0))||(count<=2&&scroll>1))return 1;
    ImGui::DestroyContext();
  }return 0;
}
