#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <filesystem>
#include <atomic>
#include <mutex>
#include <string>
#include "../vendor/json/json.hpp"

// Local configuration/legacy settings only, never a native save. Revision
// catalogs use their own stricter immutable storage. Same-user native plugins
// have arbitrary execution privileges; this is not an OS security sandbox.
namespace LocalJsonStore {
using Path=std::filesystem::path;
using Json=nlohmann::json;
inline constexpr DWORD Limit=16*1024*1024;
inline std::mutex writeMutex;
inline std::atomic<unsigned> nonce{0};
enum class ReadState { Missing, Valid, Invalid, Refused };
inline bool ParentOkay(const Path& p){
    const auto leaf=p.filename().wstring();
    if(leaf.empty()||leaf.find(L':')!=std::wstring::npos||!p.is_absolute())return false;
    const auto attrs=GetFileAttributesW(p.parent_path().c_str());
    return attrs!=INVALID_FILE_ATTRIBUTES&&(attrs&FILE_ATTRIBUTE_DIRECTORY)&&!(attrs&FILE_ATTRIBUTE_REPARSE_POINT);
}
inline bool SinglePlain(HANDLE h){
    BY_HANDLE_FILE_INFORMATION info{};
    return GetFileInformationByHandle(h,&info)&&info.nNumberOfLinks==1&&
        !(info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
}
inline bool ParseObject(const std::string& bytes,Json& out){
    if(bytes.empty()||bytes.size()>Limit)return false;
    try{auto j=Json::parse(bytes);if(!j.is_object())return false;out=std::move(j);return true;}catch(...){return false;}
}
inline ReadState Read(const Path& p,std::string& bytes){
    if(!ParentOkay(p))return ReadState::Refused;
    HANDLE h=CreateFileW(p.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(h==INVALID_HANDLE_VALUE)return GetLastError()==ERROR_FILE_NOT_FOUND?ReadState::Missing:ReadState::Refused;
    LARGE_INTEGER size{};DWORD got=0;
    bool ok=SinglePlain(h)&&GetFileSizeEx(h,&size)&&size.QuadPart>=0&&size.QuadPart<=Limit;
    if(ok)try{
        bytes.resize(static_cast<size_t>(size.QuadPart));
        ok=ReadFile(h,bytes.data(),static_cast<DWORD>(bytes.size()),&got,nullptr)&&got==bytes.size();
    }catch(...){ok=false;}
    if(!CloseHandle(h))ok=false;
    if(!ok)return ReadState::Refused;
    Json parsed;
    return ParseObject(bytes,parsed)?ReadState::Valid:ReadState::Invalid;
}
inline bool Publish(const Path& path,const std::string& bytes,bool replace){
    if(!ParentOkay(path))return false;
    const auto tmp=path.parent_path()/(path.filename().wstring()+L".tmp."+std::to_wstring(GetCurrentProcessId())+
        L"."+std::to_wstring(GetTickCount64())+L"."+std::to_wstring(nonce.fetch_add(1)));
    HANDLE h=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(h==INVALID_HANDLE_VALUE)return false;
    DWORD written=0;
    bool ok=WriteFile(h,bytes.data(),static_cast<DWORD>(bytes.size()),&written,nullptr)&&written==bytes.size()&&FlushFileBuffers(h);
    if(!CloseHandle(h))ok=false;
    if(ok)ok=MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_WRITE_THROUGH|(replace?MOVEFILE_REPLACE_EXISTING:0))!=FALSE;
    if(!ok)DeleteFileW(tmp.c_str()); // only the uniquely created temporary file
    return ok;
}
inline bool WriteAtomic(const Path& p,const std::string& content){
    std::lock_guard<std::mutex> lock(writeMutex);
    try{
        Json parsed;if(!ParentOkay(p)||!ParseObject(content,parsed))return false;
        const Path backup=p.wstring()+L".bak";
        std::string old,oldBackup;
        const auto state=Read(p,old),bakState=Read(backup,oldBackup);
        if(state==ReadState::Refused||bakState==ReadState::Refused)return false;
        // Do not replace a valid recovery backup with malformed primary JSON.
        if(state==ReadState::Valid&&!Publish(backup,old,bakState!=ReadState::Missing))return false;
        return Publish(p,content,state!=ReadState::Missing);
    }catch(...){return false;}
}
inline bool ReadWithBackup(const Path& p,Json& out,bool* recovered=nullptr){
    if(recovered)*recovered=false;
    try{
        std::string bytes;const auto state=Read(p,bytes);
        if(state==ReadState::Valid)return ParseObject(bytes,out);
        if(state==ReadState::Refused)return false;
        const Path backup=p.wstring()+L".bak";
        if(Read(backup,bytes)!=ReadState::Valid||!ParseObject(bytes,out))return false;
        if(recovered)*recovered=true;
        return true;
    }catch(...){return false;}
}
}
