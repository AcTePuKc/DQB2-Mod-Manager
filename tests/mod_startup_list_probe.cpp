#include "imgui.h"
#include "mod_list_layout.h"
#include <cstdio>

int main() {
    for(int display : {720,1080,1440,2160}) {
        const float desired=ModListLayout::FullWindowDefaultHeight(float(display));
        const float maximum=ModListLayout::FullWindowMaxHeight(float(display));
        if(desired!=float(display)*0.80f || maximum>float(display)*0.95f || maximum<desired) return 2;
    }
    for(int height : {400,660,900}) for(int count : {0,1,2,20,50}) {
        IMGUI_CHECKVERSION(); ImGui::CreateContext();
        auto& io=ImGui::GetIO(); io.IniFilename=nullptr;
        io.DisplaySize=ImVec2(1920,1080); io.DeltaTime=1.f/60;
        unsigned char* pixels; int w,h; io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
        float startupHeight=0, startupMax=0, startupScroll=0, startupPosition=0, runtimeHeight=0, runtimeScroll=0;
        for(int frame=0;frame<10;++frame) {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(24,24)); ImGui::SetNextWindowSize(ImVec2(640,float(height)));
            ImGui::Begin("Manager",nullptr,ImGuiWindowFlags_NoTitleBar);
            ImGui::Text("Mod Manager");
            if(ImGui::BeginTabBar("tabs")) {
                if(ImGui::BeginTabItem("Mods")) {
                    if(count) {
                        ImGui::Text("Startup packages");
                        startupMax=ModListLayout::StartupListMax(ImGui::GetContentRegionAvail().y);
                        if(ModListLayout::BeginStartupList()) {
                            for(int n=0;n<count;++n) {
                                ImGui::PushID(n); bool selected=n==0; ImGui::Checkbox("Language package",&selected);
                                ImGui::Indent(28); ImGui::TextDisabled("Active this session");
                                ImGui::TextDisabled("v0.1.0 | bg");
                                ImGui::TextWrapped("Changes take effect after restarting the game.");
                                ImGui::Unindent(28); ImGui::Spacing(); ImGui::PopID();
                            }
                            startupHeight=ImGui::GetWindowHeight(); startupScroll=ImGui::GetScrollMaxY();
                            if(frame==6) ImGui::SetScrollY(startupScroll);
                            startupPosition=ImGui::GetScrollY();
                        }
                        ImGui::EndChild(); ImGui::Separator();
                    }
                    ImGui::Text("Runtime mods");
                    ImGui::TextWrapped("List positions are stable. Order shows the actual dependency-resolved loading order.");
                    ImGui::Text("Search"); ImGui::SameLine(); bool only=false; ImGui::Checkbox("Enabled only",&only);
                    if(ModListLayout::BeginRuntimeTable()) {
                        for(int j=0;j<5;++j) ImGui::TableSetupColumn("Column");
                        ImGui::TableSetupScrollFreeze(0,1); ImGui::TableHeadersRow();
                        for(int n=0;n<50;++n) {
                            ImGui::TableNextRow(); ImGui::TableSetColumnIndex(0); ImGui::Text("%d",n+1);
                            ImGui::TableSetColumnIndex(1); ImGui::Text("Runtime mod and author");
                        }
                        runtimeHeight=ImGui::GetWindowHeight(); runtimeScroll=ImGui::GetScrollMaxY();
                        ImGui::EndTable();
                    }
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
            ImGui::End(); ImGui::Render();
        }
        std::printf("%dpx, %d startup: height %.0f/%.0f scroll %.0f position %.0f; runtime %.0f scroll %.0f\n",
            height,count,startupHeight,startupMax,startupScroll,startupPosition,runtimeHeight,runtimeScroll);
        if(runtimeHeight<100 || runtimeScroll<=0 || startupHeight>startupMax+1 ||
            (count>=20 && (startupScroll<=0 || startupPosition<=0))) return 1;
        ImGui::DestroyContext();
    }
    return 0;
}
