#pragma once
#include "companion_exports.h"

#include <string>
#include <vector>

namespace DQB2Log {

void Init(const std::wstring& logFilePath);
void Shutdown();
DQB2_COMPANION_API void Write(const char* fmt, ...);
std::vector<std::string> GetRecentLines();

} // namespace DQB2Log
