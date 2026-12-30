#include "native_chrome.h"
#include <Windows.h>
#include <bcrypt.h>
#include <d3d11.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>
#include "imgui.h"
#include "miniz.h"
#include "logger.h"
namespace NativeChrome {
namespace {
using Bytes=std::vector<uint8_t>;
constexpr size_t AtlasSize=56+8192ull*4096, AtlasId=787, MaxStored=40u*1024*1024, TableOffset=0xeb42b0;
struct Sprite {
    int id,x,y,w,h; const char* hash; Bytes blocks; ID3D11ShaderResourceView* view=nullptr;
    int pw()const{return ((x%4+w+3)/4)*4;} int ph()const{return ((y%4+h+3)/4)*4;}
    ImVec2 uv(float u,float v)const{return {(x%4+u*w)/pw(),(y%4+v*h)/ph()};}
};
std::array<Sprite,5> sprites{{
 {99,1942,2404,192,192,"b802240ee3f6c42988d6d1185a65a8090217bd12fd35be2133e89f28ca0687a9"},
 {102,2,3804,96,96,"d80107fa2c66ce88b19ca0aea117468789453c66d25166d0596737a542e77588"},
 {55,2066,2030,80,32,"5849a822af64b7321bac1736a085dc0936751450f343c3fa1cf38d2a23a42918"},
 {1405,7650,606,16,16,"f7ffa85ccad6dcc7bf3c0b9d0193e1b906e908e52a898902088b32b855cebb89"},
 {60,6574,1524,72,96,"e58261112fab5f7a2061a505efb3f8f855f1dd93decaba69356caec90b88a3e0"}
}};
std::atomic<bool> prepared{false}; ID3D11Device* lastDevice=nullptr; bool lastSrgb=false,attempted=false,gpuReady=false;
void Require(bool cond,const char* why){if(!cond)throw std::runtime_error(why);}
uint16_t U16(const uint8_t* p){return uint16_t(p[0])|(uint16_t(p[1])<<8);}
uint32_t U32(const uint8_t* p){return uint32_t(U16(p))|(uint32_t(U16(p+2))<<16);}
uint64_t U64(const uint8_t* p){return uint64_t(U32(p))|(uint64_t(U32(p+4))<<32);}
uint64_t Align128(uint64_t n){return (n+127)&~uint64_t(127);}
std::string Sha(const uint8_t* data,size_t size){
    Require(size<=ULONG_MAX,"hash size"); BCRYPT_ALG_HANDLE alg=nullptr;
    Require(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0,"hash provider");
    uint8_t hash[32]{}; auto status=BCryptHash(alg,nullptr,0,const_cast<PUCHAR>(data),static_cast<ULONG>(size),hash,sizeof(hash));
    BCryptCloseAlgorithmProvider(alg,0); Require(status>=0,"hash failure");
    std::string s; s.reserve(64); const char* hex="0123456789abcdef"; for(auto b:hash){s+=hex[b>>4];s+=hex[b&15];}return s;
}
struct File {
    std::ifstream stream; uint64_t size=0;
    explicit File(const std::filesystem::path& p):stream(p,std::ios::binary){Require(bool(stream),"archive or executable missing");stream.seekg(0,std::ios::end);auto n=stream.tellg();Require(n>=0,"file length");size=uint64_t(n);}
    Bytes at(uint64_t off,size_t n){Require(off<=size && n<=size-off,"file extent");Bytes b(n);stream.seekg(static_cast<std::streamoff>(off));if(n)stream.read(reinterpret_cast<char*>(b.data()),static_cast<std::streamsize>(n));Require(bool(stream),"short read");return b;}
};
Bytes DecodeRecord(const Bytes& stored,uint64_t raw,uint64_t flag){
    Require(raw==AtlasSize,"unexpected atlas size");if(flag==0){Require(stored.size()==raw,"raw length mismatch");return stored;}
    Require(flag==1 && stored.size()>=12,"unsupported record encoding");
    const auto cap=U32(stored.data()),count=U32(stored.data()+4),declared=U32(stored.data()+8);
    Require(cap>0 && cap<=4*1024*1024 && count>0 && count<=16384 && declared==raw && count==(raw+cap-1)/cap,"chunk header");
    Require(12ull+4ull*count<=stored.size(),"chunk table");uint64_t pos=Align128(12ull+4ull*count),outPos=0;Bytes out(static_cast<size_t>(raw));
    for(uint32_t i=0;i<count;++i){const size_t n=U32(stored.data()+12+4*i),expected=static_cast<size_t>((std::min)(uint64_t(cap),raw-outPos));
        Require(n>0 && pos<=stored.size() && n<=stored.size()-pos,"chunk bounds");const auto* b=stored.data()+pos;
        if(n==expected)std::memcpy(out.data()+outPos,b,n);
        else{Require(n>=4 && U32(b)==n-4,"compressed chunk length");mz_ulong input=static_cast<mz_ulong>(n-4),output=static_cast<mz_ulong>(expected);
            Require(mz_uncompress2(out.data()+outPos,&output,b+4,&input)==MZ_OK && output==expected && input==n-4,"invalid zlib chunk");}
        pos=Align128(pos+n);outPos+=expected;
    }
    Require(outPos==raw && pos==stored.size(),"record extent");return out;
}
Bytes LoadAtlas(const std::filesystem::path& dir){
    for(const wchar_t* prefix:{L"LINKDATA_PATCH",L"LINKDATA"}){
        auto idx=dir/(std::wstring(prefix)+L".IDX"),bin=dir/(std::wstring(prefix)+L".BIN");
        const bool hasIdx=std::filesystem::exists(idx),hasBin=std::filesystem::exists(bin);
        if(!hasIdx && !hasBin && std::wstring(prefix)==L"LINKDATA_PATCH")continue;
        Require(hasIdx && hasBin,"incomplete archive pair");File f(idx);Require(f.size%32==0,"invalid archive index");if(f.size<(AtlasId+1)*32)continue;
        auto rec=f.at(AtlasId*32,32);const auto offset=U64(rec.data()),raw=U64(rec.data()+8),stored=U64(rec.data()+16),flag=U64(rec.data()+24);
        if(!raw){Require(!stored,"empty patch record mismatch");continue;}
        Require(raw==AtlasSize && stored>0 && stored<=MaxStored,"atlas record limit");File data(bin);return DecodeRecord(data.at(offset,static_cast<size_t>(stored)),raw,flag);
    }throw std::runtime_error("atlas not found");
}
void ReleaseTextures(){for(auto& s:sprites){if(s.view)s.view->Release();s.view=nullptr;}}
ImTextureID Tex(const Sprite& s){return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(s.view));}
void Image(ImDrawList& d,const Sprite& s,ImVec2 a,ImVec2 b,float u0=0,float v0=0,float u1=1,float v1=1){d.AddImage(Tex(s),a,b,s.uv(u0,v0),s.uv(u1,v1));}
float Unit(){const auto sz=ImGui::GetIO().DisplaySize;return (std::max)(0.5f,(std::min)(sz.x/1920.f,sz.y/1080.f));}
}
bool Prepare(const std::wstring& gameDir,std::string& error){
    if(prepared.load())return true;
    try{
        const std::filesystem::path dir(gameDir);File exe(dir/L"DQB2_EU.exe");Require(exe.size==21840376,"unsupported executable size");auto bytes=exe.at(0,static_cast<size_t>(exe.size));
        Require(Sha(bytes.data(),bytes.size())=="7d4952a7e020e206836b4a52e31073ddf4480ab7951ac80bd6316d5ffea06d33","unsupported executable fingerprint");
        auto atlas=LoadAtlas(dir);Require(atlas.size()==AtlasSize && Sha(atlas.data(),56)=="8b4cc63a0df28c74559348aacc772ff2d75bc0bf3fc310d2e54e454ab169864d","unsupported atlas header");
        for(auto& s:sprites){const auto* t=bytes.data()+TableOffset+16*s.id;
            Require(U16(t)==0 && U16(t+2)==s.id && U16(t+4)==s.x && U16(t+6)==s.y && U16(t+8)==s.w && U16(t+10)==s.h && U16(t+12)==8192 && U16(t+14)==4096,"sprite directory mismatch");
            const size_t pitch=(s.pw()/4)*16;s.blocks.resize(pitch*(s.ph()/4));
            for(int y=0;y<s.ph()/4;++y){const size_t start=56+16ull*((s.y/4+y)*2048+s.x/4);std::memcpy(s.blocks.data()+y*pitch,atlas.data()+start,pitch);}
            Require(Sha(s.blocks.data(),s.blocks.size())==s.hash,"native chrome differs from verified profile");
        }prepared.store(true);return true;
    }catch(const std::exception& e){error=e.what();for(auto& s:sprites)s.blocks.clear();return false;}
}
bool Ready(ID3D11Device* device,bool srgb){
    if(!prepared.load()||!device)return false;if(lastDevice==device && attempted && lastSrgb==srgb)return gpuReady;
    ReleaseTextures();lastDevice=device;lastSrgb=srgb;attempted=true;gpuReady=false;
    const DXGI_FORMAT fmt=srgb?DXGI_FORMAT_BC3_UNORM_SRGB:DXGI_FORMAT_BC3_UNORM;
    for(auto& s:sprites){D3D11_TEXTURE2D_DESC d{};d.Width=s.pw();d.Height=s.ph();d.MipLevels=1;d.ArraySize=1;d.Format=fmt;d.SampleDesc.Count=1;d.Usage=D3D11_USAGE_IMMUTABLE;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data{s.blocks.data(),static_cast<UINT>(s.pw()/4*16),0};ID3D11Texture2D* tex=nullptr;
        if(FAILED(device->CreateTexture2D(&d,&data,&tex))||!tex){ReleaseTextures();DQB2Log::Write("Native chrome: GPU texture unavailable, using fallback.");return false;}
        auto rv=device->CreateShaderResourceView(tex,nullptr,&s.view);tex->Release();
        if(FAILED(rv)||!s.view){ReleaseTextures();DQB2Log::Write("Native chrome: GPU view unavailable, using fallback.");return false;}
    }gpuReady=true;DQB2Log::Write("Native chrome: 5 local atlas SRVs ready, sRGB=%d",srgb?1:0);return true;
}
void WindowFrame(bool inventory){
    if(!gpuReady)return;auto& s=sprites[inventory?1:0];const auto p=ImGui::GetWindowPos(),sz=ImGui::GetWindowSize();
    const float edge=(std::min)((inventory?22.f:32.f)*Unit(),(std::min)(sz.x,sz.y)/3.f);if(edge<=0)return;
    float x[]{p.x,p.x+edge,p.x+sz.x-edge,p.x+sz.x},y[]{p.y,p.y+edge,p.y+sz.y-edge,p.y+sz.y};
    const float cut=inventory?44.f/96.f:64.f/192.f,uv[]{0,cut,1-cut,1};auto* d=ImGui::GetWindowDrawList();const auto* vp=ImGui::GetMainViewport();
    d->PushClipRect(vp->Pos,{vp->Pos.x+vp->Size.x,vp->Pos.y+vp->Size.y},false);
    for(int j=0;j<3;++j)for(int i=0;i<3;++i)Image(*d,s,{x[i],y[j]},{x[i+1],y[j+1]},uv[i],uv[j],uv[i+1],uv[j+1]);d->PopClipRect();
}
bool HeadingDots(float left,float right,float centerY){if(!gpuReady)return false;auto* d=ImGui::GetWindowDrawList();const float u=Unit(),w=40*u,h=16*u;for(float x=left;x+w<=right;x+=w)Image(*d,sprites[2],{x,centerY-h/2},{x+w,centerY+h/2});return true;}
bool ActionButton(const char* label,float width,float height){
    if(!gpuReady)return ImGui::Button(label,{width,height});if(width<0)width=(std::max)(1.f,ImGui::GetContentRegionAvail().x);
    const bool pressed=ImGui::InvisibleButton(label,{width,height},ImGuiButtonFlags_EnableNav);auto a=ImGui::GetItemRectMin(),b=ImGui::GetItemRectMax();auto* d=ImGui::GetWindowDrawList();
    if(ImGui::IsItemHovered()||ImGui::IsItemFocused()||ImGui::IsItemActive()){Image(*d,sprites[3],a,b);const float scale=(std::min)(height/48.f,Unit());Image(*d,sprites[4],{a.x+8*scale,a.y+(height-48*scale)/2},{a.x+44*scale,a.y+(height+48*scale)/2});}
    const auto ts=ImGui::CalcTextSize(label);d->AddText({a.x+(width-ts.x)/2,a.y+(height-ts.y)/2},ImGui::GetColorU32(ImGuiCol_Text),label);return pressed;
}
}
