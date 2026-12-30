#pragma once
#include "imgui.h"
#include <algorithm>
#include <cfloat>
namespace ModListLayout {
inline float TitleListMax(float displayHeight){return (std::max)(110.0f,(std::min)(360.0f,displayHeight*0.40f));}
inline bool BeginTitleList(float displayHeight){
    ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f,0.0f),ImVec2(FLT_MAX,TitleListMax(displayHeight)));
    ImGui::PushStyleColor(ImGuiCol_ChildBg,ImVec4(0,0,0,0));
    const bool visible=ImGui::BeginChild("TitleModList",ImVec2(0,0),ImGuiChildFlags_AutoResizeY,ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleColor();
    return visible;
}
inline float FullWindowDefaultHeight(float displayHeight){return (std::max)(280.0f,(std::min)(displayHeight*0.80f,displayHeight-48.0f));}
inline float FullWindowMaxHeight(float displayHeight){return (std::max)(FullWindowDefaultHeight(displayHeight),(std::min)(displayHeight*0.95f,displayHeight-24.0f));}
// Startup packages get at most a third of the space left below the heading.
inline float StartupListMax(float remaining){return (std::max)(4.0f,(std::min)(220.0f,remaining*0.34f));}
inline bool BeginStartupList(){
    ImGui::SetNextWindowSizeConstraints(ImVec2(0,0),ImVec2(FLT_MAX,StartupListMax(ImGui::GetContentRegionAvail().y)));
    ImGui::PushStyleColor(ImGuiCol_ChildBg,ImVec4(0,0,0,0));
    const bool visible=ImGui::BeginChild("StartupPackageList",ImVec2(0,0),ImGuiChildFlags_AutoResizeY,ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleColor();
    return visible;
}
inline bool DrawEnabledFilter(bool& value,const char* label="Enabled only"){return ImGui::Checkbox(label,&value);}
inline bool BeginRuntimeTable(){return ImGui::BeginTable("##runtime_mods",5,ImGuiTableFlags_RowBg|ImGuiTableFlags_BordersInnerH|ImGuiTableFlags_Resizable|ImGuiTableFlags_ScrollY|ImGuiTableFlags_SizingStretchProp,ImVec2(0,0));}
}
