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
inline bool DrawEnabledFilter(bool& value,const char* label="Enabled only"){return ImGui::Checkbox(label,&value);}
inline bool BeginRuntimeTable(){return ImGui::BeginTable("##runtime_mods",5,ImGuiTableFlags_RowBg|ImGuiTableFlags_BordersInnerH|ImGuiTableFlags_Resizable|ImGuiTableFlags_ScrollY|ImGuiTableFlags_SizingStretchProp,ImVec2(0,0));}
}
