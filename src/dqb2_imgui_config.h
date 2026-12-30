#pragma once
#include "companion_exports.h"
#define IMGUI_API DQB2_COMPANION_API
// Keep assertions enabled; preserve diagnostic evidence for a native overlay failure.
[[noreturn]] DQB2_COMPANION_API void DQB2ImGuiAssertion(const char* expression,const char* file,int line);
#define IM_ASSERT(_EXPR) do { if (!(_EXPR)) DQB2ImGuiAssertion(#_EXPR,__FILE__,__LINE__); } while (0)
