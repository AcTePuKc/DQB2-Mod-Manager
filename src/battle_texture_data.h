#pragma once
#include <Windows.h>
#include <d3d11.h>
#include <bcrypt.h>
#include <array>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>
#pragma comment(lib,"bcrypt.lib")

// Verified Steam EU 1.7.3d animated battle banner. Data only, exact 12-mip
// BGRA fingerprint and D3D descriptor. No arbitrary texture or code loading.
namespace BattleTextureData {
inline constexpr UINT Width=2048, Mips=12;
inline constexpr size_t Bytes=22369620;
inline constexpr const wchar_t* Filename=L"battle_banner.bgra";
inline constexpr std::array<const char*,Mips> OriginalHashes{{
 "be65e53fbf423eede94c947fe61ca46ab979c9885fd7d0d69901f4d3b34a4c24",
 "90537f3d69d291ba1a7a4b2c4ae033d990bd8cbc4aceadd1b8e1d419472df7c5",
 "6b12e4de7e76b2d92f10c02522240dc36e761f6d4566dc56adcc3219002c5b57",
 "e344f3f146a28ac08c07cda0ae0008166571bbf6724d703b595780c2221e023c",
 "f65049b068203b2841a8dbb98bb4f420f1f57703f2a1563f63611da019f6b535",
 "4e84cf09e5c089f9456d75c006df8024ed17e81de2986957c8c195ff03e5f4ed",
 "1695d0a521f4f6aaa2082aec16945a22dd6312839161ed9f9900927dd62977c7",
 "471961717ba968a588afeb859b1a097d8f73bb140836758549e1a125e86d3be8",
 "544db09cc7958ba4533dac3cfd3dc9268cc074c11cb40f9776169d93f2118ce9",
 "d12e49692b97426999e9ceb25603f9ef4a4ea8fe749a6d7194bb3a537b03bbee",
 "cbc82526a4f526aba17fd901dc1ddc82182f2dcc68c54814ece4234e018f5c77",
 "9c62a4333a211430b500c4e86e8033295496b194bdd706c6c0527aef51c5d12f"}};
inline bool HashEquals(const void* ptr,ULONG bytes,const char* expected) noexcept {
 if(!ptr||!expected||!bytes)return false;
 BCRYPT_ALG_HANDLE alg=nullptr; unsigned char digest[32]{};
 if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return false;
 // The caller is either a verified local allocation or a game-provided buffer.
 NTSTATUS status=0;
 __try {status=BCryptHash(alg,nullptr,0,reinterpret_cast<PUCHAR>(const_cast<void*>(ptr)),bytes,digest,32);}
 __except(EXCEPTION_EXECUTE_HANDLER){status=-1;}
 BCryptCloseAlgorithmProvider(alg,0);
 if(status<0)return false; constexpr char hex[]="0123456789abcdef";
 char text[65]{};for(size_t i=0;i<32;i++){text[i*2]=hex[digest[i]>>4];text[i*2+1]=hex[digest[i]&15];}
 return std::strcmp(text,expected)==0;
}
inline bool Descriptor(const D3D11_TEXTURE2D_DESC& d) noexcept {
 return d.Width==Width&&d.Height==Width&&d.MipLevels==Mips&&d.ArraySize==1&&
 d.Format==DXGI_FORMAT_B8G8R8A8_TYPELESS&&d.SampleDesc.Count==1&&d.SampleDesc.Quality==0&&
 d.Usage==D3D11_USAGE_IMMUTABLE&&d.BindFlags==D3D11_BIND_SHADER_RESOURCE&&d.CPUAccessFlags==0&&d.MiscFlags==0;
}
inline bool Matches(const D3D11_TEXTURE2D_DESC* d,const D3D11_SUBRESOURCE_DATA* initial) noexcept {
 if(!d||!initial)return false;
 __try {
  if(!Descriptor(*d))return false;
  for(UINT m=0;m<Mips;m++){const UINT dim=Width>>m;const auto& s=initial[m];
   if(s.SysMemPitch!=dim*4||s.SysMemSlicePitch!=0||!HashEquals(s.pSysMem,dim*dim*4,OriginalHashes[m]))return false;
  }return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool DescribeReplacement(const std::vector<unsigned char>& data,std::array<D3D11_SUBRESOURCE_DATA,Mips>& ret) noexcept {
 if(data.size()!=Bytes)return false;size_t offset=0;
 for(UINT m=0;m<Mips;m++){const UINT dim=Width>>m;ret[m]={data.data()+offset,dim*4,0};offset+=size_t(dim)*dim*4;}
 return offset==data.size();
}
}
