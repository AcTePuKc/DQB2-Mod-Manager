#include <Windows.h>
#include <d3d11.h>
#include <cstdio>
#include <string>
#include "native_chrome.h"
#include "imgui.h"
int wmain(int argc,wchar_t** argv){
    if(argc!=2)return 2;
    std::string error;
    if(NativeChrome::Prepare(L"?:\\invalid-native-chrome-test",error)){std::puts("Invalid path unexpectedly passed");return 3;}
    std::printf("Missing game correctly refused: %s\n",error.c_str());
    error.clear();if(!NativeChrome::Prepare(argv[1],error)){std::printf("Local archive verification failed: %s\n",error.c_str());return 4;}
    std::puts("Verified exact executable, atlas header and all 5 cropped BC3 hashes.");
    ID3D11Device* device=nullptr; ID3D11DeviceContext* context=nullptr;
    if(FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context)))return 5;
    if(!NativeChrome::Ready(device,false) || !NativeChrome::Ready(device,true))return 6;
    std::puts("Created all 5 BC3 linear and sRGB shader resource views on D3D11 WARP.");
    IMGUI_CHECKVERSION();ImGui::CreateContext(); auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize=ImVec2(1920,1080);io.DeltaTime=1.f/60;unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
    for(int pass=0;pass<2;++pass){ImGui::NewFrame();ImGui::SetNextWindowSize(ImVec2(480,300));ImGui::Begin("Native chrome test",nullptr,ImGuiWindowFlags_NoBackground);NativeChrome::WindowFrame(pass!=0);NativeChrome::HeadingDots(50,300,80);NativeChrome::ActionButton("Open Mod Manager",240,34);ImGui::End();ImGui::Render();if(!ImGui::GetDrawData() || ImGui::GetDrawData()->TotalVtxCount<40)return 7;}
    std::puts("Native frames, dots and button produced draw data in two offline frames.");ImGui::DestroyContext();context->Release();device->Release();return 0;
}