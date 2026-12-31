#pragma once
#include "battle_texture_data.h"
#include "local_json_store.h"
#include "overlay.h"
#include "logger.h"
#include "../vendor/minhook/MinHook.h"
#include <mutex>
#include <atomic>

// Startup-only opt-in data texture substitution. Hook only the exact known EU
// executable's resolved D3D11 import, then the returned native device method.
// Every mismatch calls the untouched native method with the original inputs.
namespace BattleTexture {
using CreateDeviceFn=decltype(&D3D11CreateDevice);
using CreateTextureFn=HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*,const D3D11_TEXTURE2D_DESC*,const D3D11_SUBRESOURCE_DATA*,ID3D11Texture2D**);
inline CreateDeviceFn originalDevice=nullptr;
inline CreateTextureFn originalTexture=nullptr;
inline std::mutex hookMutex;
inline void* hookedTexture=nullptr;
inline std::vector<unsigned char> pixels;
inline std::atomic<bool> active{false};
inline std::atomic<unsigned> replaced{0};
inline bool Prepare(const std::filesystem::path& root,const std::string& expected) noexcept {
 try {
  if(expected.empty())return true;
  if(active.load(std::memory_order_acquire)||expected.size()!=64||!pixels.empty())return false;
  // Exact-size, single-link, non-reparse file. Never execute data or follow an
  // arbitrary manifest path; copy only verified contents before activation.
  const auto path=root/BattleTextureData::Filename;
  if(!LocalJsonStore::ParentOkay(path))return false;
  HANDLE h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
  if(h==INVALID_HANDLE_VALUE)return false; LARGE_INTEGER len{};DWORD got=0;
  bool ok=LocalJsonStore::SinglePlain(h)&&GetFileSizeEx(h,&len)&&len.QuadPart==BattleTextureData::Bytes;
  if(ok)try{pixels.resize(BattleTextureData::Bytes);ok=ReadFile(h,pixels.data(),static_cast<DWORD>(pixels.size()),&got,nullptr)&&got==pixels.size()&&BattleTextureData::HashEquals(pixels.data(),static_cast<ULONG>(pixels.size()),expected.c_str());}catch(...){ok=false;}
  CloseHandle(h);if(!ok)pixels.clear();return ok;
 }catch(...){pixels.clear();return false;}
}
inline void Activate() noexcept {if(pixels.size()==BattleTextureData::Bytes)active.store(true,std::memory_order_release);}
inline HRESULT STDMETHODCALLTYPE CreateTexture(ID3D11Device* dev,const D3D11_TEXTURE2D_DESC* desc,const D3D11_SUBRESOURCE_DATA* init,ID3D11Texture2D** out){
 if(!originalTexture)return E_FAIL;
 if(out&&active.load(std::memory_order_acquire)&&BattleTextureData::Matches(desc,init)){
  std::array<D3D11_SUBRESOURCE_DATA,BattleTextureData::Mips> sub{};
  if(BattleTextureData::DescribeReplacement(pixels,sub)){
   ID3D11Texture2D* candidate=nullptr;const HRESULT result=originalTexture(dev,desc,sub.data(),&candidate);
   if(SUCCEEDED(result)&&candidate){*out=candidate;replaced.fetch_add(1);DQB2Log::Write("BattleTexture: exact verified 12-mip atlas replaced.");return result;}
   if(candidate)candidate->Release(); DQB2Log::Write("BattleTexture: replacement creation failed; original retained.");
  }
 }
 return originalTexture(dev,desc,init,out);
}
inline HRESULT WINAPI CreateDevice(IDXGIAdapter* a,D3D_DRIVER_TYPE t,HMODULE s,UINT f,const D3D_FEATURE_LEVEL* levels,UINT n,UINT sdk,ID3D11Device** device,D3D_FEATURE_LEVEL* actual,ID3D11DeviceContext** context){
 if(!originalDevice)return E_FAIL;
 const HRESULT hr=originalDevice(a,t,s,f,levels,n,sdk,device,actual,context);
 if(SUCCEEDED(hr)&&device&&*device){
  std::lock_guard<std::mutex> lock(hookMutex);auto* vtbl=*reinterpret_cast<void***>(*device);if(vtbl&&vtbl[5]&&vtbl[5]!=hookedTexture){
   if(hookedTexture){DQB2Log::Write("BattleTexture: second device implementation; original retained.");return hr;}
   if(!DQB2Overlay::EnsureMinHookInitialized())return hr;void* target=vtbl[5];
   if(MH_CreateHook(target,&CreateTexture,reinterpret_cast<void**>(&originalTexture))==MH_OK){
    if(MH_EnableHook(target)==MH_OK){hookedTexture=target;DQB2Log::Write("BattleTexture: native CreateTexture2D hook ready.");}
    else {MH_RemoveHook(target);originalTexture=nullptr;DQB2Log::Write("BattleTexture: hook enable failed.");}
   }else DQB2Log::Write("BattleTexture: hook conflict; original retained.");
  }
 }
 return hr;
}
// Call only after the verified exact Eu PE fingerprint check. Refuse an
// occupied import slot, and never modify the executable on disk.
inline bool Install(unsigned char* base) noexcept {
 constexpr size_t Slot=0x15f2fc8,Thunk=0x15f44d0,Name=0x15f55be;
 const auto* thunk=reinterpret_cast<const IMAGE_THUNK_DATA64*>(base+Thunk);
 if(thunk->u1.AddressOfData!=Name||std::memcmp(base+Name+2,"D3D11CreateDevice",18)!=0)return false;
 const auto module=GetModuleHandleW(L"d3d11.dll");if(!module)return false;
 const auto expected=reinterpret_cast<CreateDeviceFn>(GetProcAddress(module,"D3D11CreateDevice"));
 auto* slot=reinterpret_cast<PVOID volatile*>(base+Slot);if(!expected||*slot!=reinterpret_cast<PVOID>(expected))return false;
 DWORD protection=0;if(!VirtualProtect(const_cast<PVOID*>(slot),sizeof(PVOID),PAGE_READWRITE,&protection))return false;
 originalDevice=expected;
 const auto prior=InterlockedCompareExchangePointer(slot,reinterpret_cast<PVOID>(&CreateDevice),reinterpret_cast<PVOID>(expected));
 DWORD unused=0;const BOOL restored=VirtualProtect(const_cast<PVOID*>(slot),sizeof(PVOID),protection,&unused);
 if(prior!=reinterpret_cast<PVOID>(expected))return false;
 if(!restored)DQB2Log::Write("BattleTexture: import protection restore failed.");
 return true;
}
}
