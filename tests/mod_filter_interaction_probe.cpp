#include "imgui.h"
#include "mod_list_layout.h"
#include <cstdio>
int main(){
 for(int count:{2,50}){
   IMGUI_CHECKVERSION();ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize=ImVec2(1920,1080);io.DeltaTime=1.f/60;
   unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
   bool enabledOnly=false;ImVec2 check{};int visible=0,changed=0;
   for(int i=0;i<12;++i){
     if(i==3||i==7)io.AddMousePosEvent(check.x,check.y);
     if(i==4||i==8)io.AddMouseButtonEvent(0,true);
     if(i==5||i==9)io.AddMouseButtonEvent(0,false);
     ImGui::NewFrame();ImGui::SetNextWindowPos(ImVec2(410,210));ImGui::SetNextWindowSize(ImVec2(1100,660));ImGui::Begin("manager");
     static ImGuiTextFilter search;search.Draw("Search",300);ImGui::SameLine();
     if(ModListLayout::DrawEnabledFilter(enabledOnly))++changed;
     auto a=ImGui::GetItemRectMin(),b=ImGui::GetItemRectMax();check=ImVec2((a.x+b.x)/2,(a.y+b.y)/2);
     visible=0;if(ModListLayout::BeginRuntimeTable()){
       for(int j=0;j<5;++j)ImGui::TableSetupColumn("Column");ImGui::TableSetupScrollFreeze(0,1);ImGui::TableHeadersRow();
       for(int n=0;n<count;++n){bool active=n%2==0;if(enabledOnly&&!active)continue;++visible;ImGui::TableNextRow();ImGui::TableSetColumnIndex(0);ImGui::Text("%d",n);ImGui::TableSetColumnIndex(1);ImGui::PushID(n);ImGui::Checkbox("Enabled",&active);ImGui::PopID();}
       ImGui::EndTable();
     }ImGui::End();ImGui::Render();
     if(i==6&&(!enabledOnly||visible!=count/2))return 1;
     if(i==10&&(enabledOnly||visible!=count))return 2;
   }
   std::printf("%d mods: two real mouse click sequences, %d changes, visible rows %d, no assertion\n",count,changed,visible);if(changed!=2)return 3;ImGui::DestroyContext();
 }return 0;
}
