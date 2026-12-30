#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <bcrypt.h>
#include <filesystem>
#include <map>
#include <vector>
#include <string>
#include <optional>
#include <set>
#include <algorithm>
#include <cstdio>
#include "save_revision_catalog.h"
#pragma comment(lib,"bcrypt.lib")

// Private, local-only copies. Never overwrite, move or open native saves for writing.
namespace PersistentSaveBackup {
using Path=std::filesystem::path;
using Bytes=std::vector<unsigned char>;
// Reset on a new verified world; never mark a failed attempt complete.
class Gate{
    bool backedUp_=false;
public:
    void Reset(){backedUp_=false;}
    template<class CreateBackup>bool Ensure(CreateBackup&& create){
        if(backedUp_)return true;
        if(!create())return false;
        backedUp_=true;return true;
    }
};

inline bool Directory(const Path& p) {
    const auto a=GetFileAttributesW(p.c_str());
    return a!=INVALID_FILE_ATTRIBUTES&&(a&FILE_ATTRIBUTE_DIRECTORY)&&!(a&FILE_ATTRIBUTE_REPARSE_POINT);
}
inline std::string Hex(const unsigned char* bytes,size_t n) {
    std::string out(n*2,'0');const char* h="0123456789abcdef";
    for(size_t i=0;i<n;++i){out[i*2]=h[bytes[i]>>4];out[i*2+1]=h[bytes[i]&15];}return out;
}
inline std::string Hash(const Bytes& bytes) {
    BCRYPT_ALG_HANDLE alg=nullptr;BCRYPT_HASH_HANDLE hash=nullptr;
    unsigned char out[32]{};std::string result;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return {};
    DWORD n=0,got=0;
    if(BCryptGetProperty(alg,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&n),sizeof(n),&got,0)>=0&&n&&n<=65536){
        unsigned char object[65536]{};
        if(BCryptCreateHash(alg,&hash,object,n,nullptr,0,0)>=0){
            if((bytes.empty()||BCryptHashData(hash,const_cast<PUCHAR>(bytes.data()),static_cast<ULONG>(bytes.size()),0)>=0)&&
               BCryptFinishHash(hash,out,sizeof(out),0)>=0)result=Hex(out,sizeof(out));
            BCryptDestroyHash(hash);
        }
    }
    BCryptCloseAlgorithmProvider(alg,0);return result;
}
struct Handle {HANDLE h=INVALID_HANDLE_VALUE;~Handle(){if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);} Handle()=default;Handle(const Handle&)=delete;};
struct Data {Bytes bytes;std::string sha;};
inline bool SameFile(const BY_HANDLE_FILE_INFORMATION& a,const BY_HANDLE_FILE_INFORMATION& b) {
    return a.dwVolumeSerialNumber==b.dwVolumeSerialNumber&&a.nFileIndexHigh==b.nFileIndexHigh&&a.nFileIndexLow==b.nFileIndexLow&&
           a.nFileSizeHigh==b.nFileSizeHigh&&a.nFileSizeLow==b.nFileSizeLow&&CompareFileTime(&a.ftLastWriteTime,&b.ftLastWriteTime)==0;
}
inline std::optional<Data> Read(const Path& p,std::uint64_t limit) {
    try{
        Handle file;file.h=CreateFileW(p.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
                                    FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
        BY_HANDLE_FILE_INFORMATION before{},after{};LARGE_INTEGER size{};
        if(file.h==INVALID_HANDLE_VALUE||!GetFileInformationByHandle(file.h,&before)||before.nNumberOfLinks!=1||
           (before.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))||!GetFileSizeEx(file.h,&size)||
           size.QuadPart<0||static_cast<std::uint64_t>(size.QuadPart)>limit)return {};
        Data data;data.bytes.resize(static_cast<size_t>(size.QuadPart));DWORD count=0;
        if(!data.bytes.empty()&&(!ReadFile(file.h,data.bytes.data(),static_cast<DWORD>(data.bytes.size()),&count,nullptr)||count!=data.bytes.size()))return {};
        if(!GetFileInformationByHandle(file.h,&after)||!SameFile(before,after))return {};
        data.sha=Hash(data.bytes);if(data.sha.empty())return {};return data;
    }catch(...){return {};}
}
inline bool WriteNew(const Path& p,const Bytes& bytes){
    Handle file;file.h=CreateFileW(p.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file.h==INVALID_HANDLE_VALUE)return false;
    DWORD count=0;return (bytes.empty()||(WriteFile(file.h,bytes.data(),static_cast<DWORD>(bytes.size()),&count,nullptr)&&count==bytes.size()))&&FlushFileBuffers(file.h);
}
inline std::string RandomId(){unsigned char bytes[16]{};return BCryptGenRandom(nullptr,bytes,sizeof(bytes),BCRYPT_USE_SYSTEM_PREFERRED_RNG)>=0?Hex(bytes,sizeof(bytes)):std::string{};}
inline bool IsSaveLeaf(const std::wstring& name){
    if(name==L"CMNDAT.BIN"||name==L"AUTOCMNDAT.BIN"||name==L"AUTOSTGDAT.BIN"||name==L"SCSHDAT.BIN")return true;
    return name.size()==12&&name.compare(0,6,L"STGDAT")==0&&name[6]>=L'0'&&name[6]<=L'9'&&name[7]>=L'0'&&name[7]<=L'9'&&name.compare(8,4,L".BIN")==0;
}
inline std::optional<std::set<std::wstring>> List(const Path& slot){
    try{
        if(!Directory(slot))return {};std::set<std::wstring> names;size_t count=0;
        for(const auto& file:std::filesystem::directory_iterator(slot)){
            if(++count>128)return {};
            const auto name=file.path().filename().wstring();
            if(IsSaveLeaf(name))names.insert(name);
            else if(_wcsicmp(file.path().extension().c_str(),L".BIN")==0)return {}; // unknown binary save format
        }
        if(!names.count(L"CMNDAT.BIN")&&!names.count(L"AUTOCMNDAT.BIN"))return {};
        if(names.count(L"AUTOCMNDAT.BIN")!=names.count(L"AUTOSTGDAT.BIN"))return {};
        return names;
    }catch(...){return {};}
}
// A successful snapshot contains all known files in precisely the selected slot,
// plus the prior catalog (if any). Failed/partial copies are never marked complete.
// The host supplies an independently verified world/disk-activity guard.
template<class Guard>
bool Create(const Path& slot,const Path& modsDir,const SaveRevision::Scope& scope,const SaveRevision::Fingerprint& selected,Guard&& guard){
    constexpr std::uint64_t MaxFile=256ull*1024*1024,MaxTotal=1024ull*1024*1024;
    try{
        if(!scope.Valid()||slot.filename().wstring()!=L"B0"+std::to_wstring(scope.slot)||!selected.Valid()||!Directory(modsDir)||!guard())return false;
        const auto names=List(slot);if(!names)return false;
        const auto common=selected.type==SaveRevision::Type::Manual?L"CMNDAT.BIN":L"AUTOCMNDAT.BIN";
        wchar_t stage[32]{};if(selected.type==SaveRevision::Type::Manual)swprintf_s(stage,L"STGDAT%02d.BIN",selected.stage);else wcscpy_s(stage,L"AUTOSTGDAT.BIN");
        if(!names->count(common)||!names->count(stage))return false;
        const auto base=modsDir/L"save-backups";if(!Directory(base)&&(!CreateDirectoryW(base.c_str(),nullptr)||!Directory(base)))return false;
        const auto id=RandomId();if(id.empty())return false;
        const auto pending=base/(std::wstring(id.begin(),id.end())+L".partial"),complete=base/std::wstring(id.begin(),id.end());
        if(!CreateDirectoryW(pending.c_str(),nullptr)||!Directory(pending))return false;
        auto native=pending/L"native";if(!CreateDirectoryW(native.c_str(),nullptr)||!Directory(native))return false;
        std::map<std::wstring,std::string> digests;
        std::uint64_t total=0;
        SYSTEMTIME now{};GetSystemTime(&now);
        char timestamp[32]{};sprintf_s(timestamp,"%04u-%02u-%02uT%02u:%02u:%02uZ",unsigned(now.wYear),unsigned(now.wMonth),unsigned(now.wDay),unsigned(now.wHour),unsigned(now.wMinute),unsigned(now.wSecond));
        SaveRevision::Json receipt={{"schema",1},{"slot",scope.slot},{"account_sha256",scope.root},{"created_utc",timestamp},
            {"selected",{{"type",selected.type==SaveRevision::Type::Manual?"manual":"auto"},{"stage",selected.stage},{"common_sha256",selected.commonSha},{"stage_sha256",selected.stageSha},{"common_bytes",selected.commonBytes},{"stage_bytes",selected.stageBytes}}},
            {"files",SaveRevision::Json::object()},{"catalog_present",false}};
        for(const auto& name:*names){
            auto data=Read(slot/name,MaxFile);if(!data||data->bytes.size()>MaxTotal-total||!WriteNew(native/name,data->bytes))return false;
            total+=data->bytes.size();auto copy=Read(native/name,MaxFile);if(!copy||copy->sha!=data->sha)return false;
            digests[name]=data->sha;receipt["files"][Path(name).string()]=data->sha;
        }
        // The selected pair must still be the exact independently observed native load.
        // If it was overwritten before activation, reload it first rather than guessing.
        if(digests.at(common)!=selected.commonSha||digests.at(stage)!=selected.stageSha)return false;
        // The source catalog is private and never automatically restored.
        const auto catalogDir=modsDir/L"revision-preview",catalog=catalogDir/L"catalog.json";
        const auto dirAttrs=GetFileAttributesW(catalogDir.c_str());
        const auto attrs=GetFileAttributesW(catalog.c_str());const DWORD catalogError=GetLastError();
        std::optional<Data> prior;
        if(dirAttrs!=INVALID_FILE_ATTRIBUTES&&!Directory(catalogDir))return false;
        if(attrs!=INVALID_FILE_ATTRIBUTES){
            prior=Read(catalog,64ull*1024*1024);if(!prior||!WriteNew(pending/L"catalog.json",prior->bytes))return false;
            const auto check=Read(pending/L"catalog.json",64ull*1024*1024);if(!check||check->sha!=prior->sha)return false;
            receipt["catalog_present"]=true;receipt["catalog_sha256"]=prior->sha;
        }else if(catalogError!=ERROR_FILE_NOT_FOUND&&catalogError!=ERROR_PATH_NOT_FOUND)return false;
        // Re-enumerate and re-hash; any intervening native or external mutation refuses activation.
        if(List(slot)!=names)return false;
        for(const auto& entry:digests){auto data=Read(slot/entry.first,MaxFile);if(!data||data->sha!=entry.second)return false;}
        if(prior){auto check=Read(catalog,64ull*1024*1024);if(!check||check->sha!=prior->sha)return false;}
        else if(GetFileAttributesW(catalog.c_str())!=INVALID_FILE_ATTRIBUTES)return false;
        if(!guard())return false;
        const auto metadata=receipt.dump(2);if(!WriteNew(pending/L"complete.json",Bytes(metadata.begin(),metadata.end()))||!guard())return false;
        return MoveFileExW(pending.c_str(),complete.c_str(),MOVEFILE_WRITE_THROUGH)!=FALSE;
    }catch(...){return false;}
}
}
