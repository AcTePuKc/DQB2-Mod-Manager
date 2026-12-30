#pragma once
#include <string>
struct ID3D11Device;
namespace NativeChrome {
bool Prepare(const std::wstring& gameDir, std::string& error);
bool Ready(ID3D11Device* device, bool srgb);
void WindowFrame(bool inventory);
bool HeadingDots(float left, float right, float centerY);
bool ActionButton(const char* label, float width, float height);
}
