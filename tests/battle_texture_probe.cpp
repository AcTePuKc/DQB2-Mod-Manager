#include "../src/battle_texture.h"
#include <cassert>
#include <cstdio>
#include <fstream>
namespace DQB2Log { void Write(const char*,...) {} }
using namespace BattleTextureData;
static unsigned calls=0;
static const D3D11_SUBRESOURCE_DATA* observed=nullptr;
static HRESULT STDMETHODCALLTYPE Mock(ID3D11Device*,const D3D11_TEXTURE2D_DESC*,const D3D11_SUBRESOURCE_DATA* input,ID3D11Texture2D**){
    ++calls;observed=input;return S_OK;
}
int wmain(int argc,wchar_t** argv){
    assert(argc==2);
    const auto root=std::filesystem::absolute(argv[1]);assert(std::filesystem::create_directory(root));
    const auto asset=root/Filename;
    const std::vector<unsigned char> source(Bytes,0);
    std::array<D3D11_SUBRESOURCE_DATA,Mips> input{};
    assert(DescribeReplacement(source,input));
    size_t offset=0;
    for(UINT m=0;m<Mips;m++){
        const auto dim=Width>>m;
        assert(input[m].pSysMem==source.data()+offset&&input[m].SysMemPitch==dim*4&&input[m].SysMemSlicePitch==0);
        offset+=size_t(dim)*dim*4;
    }
    assert(offset==Bytes);
    const std::vector<unsigned char> wrongLength(100);
    std::array<D3D11_SUBRESOURCE_DATA,Mips> shortInput{};
    assert(!DescribeReplacement(wrongLength,shortInput));
    D3D11_TEXTURE2D_DESC d{};
    d.Width=Width;d.Height=Width;d.MipLevels=Mips;d.ArraySize=1;d.Format=DXGI_FORMAT_B8G8R8A8_TYPELESS;
    d.SampleDesc.Count=1;d.Usage=D3D11_USAGE_IMMUTABLE;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    assert(Descriptor(d)&&!Matches(&d,input.data()));
    auto wrong=d;wrong.Width=1;assert(!Descriptor(wrong)&&!Matches(&wrong,input.data()));
    assert(!Matches(nullptr,input.data())&&!Matches(&d,nullptr));
    assert(!BattleTexture::Prepare(root,std::string(64,'0')));
    {std::ofstream f(asset,std::ios::binary);f.write(reinterpret_cast<const char*>(source.data()),static_cast<std::streamsize>(source.size()));assert(f.good());}
    assert(!BattleTexture::Prepare(root,std::string(64,'0'))&&BattleTexture::pixels.empty());
    // SHA256 of a synthetic all-zero file: fixed, reproducible, contains no game art.
    const char* correct="8df7f7ff355e8cc1a100150d430e212523f2da3ed7a19c3902232145223db7ae";
    assert(BattleTexture::Prepare(root,correct)&&!BattleTexture::active);
    BattleTexture::originalTexture=&Mock;ID3D11Texture2D* result=nullptr;
    assert(BattleTexture::CreateTexture(nullptr,&d,input.data(),&result)==S_OK&&calls==1&&observed==input.data());
    BattleTexture::Activate();
    assert(BattleTexture::active&&BattleTexture::CreateTexture(nullptr,&d,input.data(),&result)==S_OK&&calls==2&&observed==input.data());
    assert(BattleTexture::replaced==0); // A descriptor match alone must not replace arbitrary texture bytes.
    assert(!BattleTexture::Prepare(root,correct)); // Already active.
    std::puts("PASS fixed 12 mip layout, size and hash rejection, explicit activation, foreign texture preserved");
}
