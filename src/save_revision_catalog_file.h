#pragma once
#include "save_revision_catalog.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <filesystem>
#include <atomic>
#include <set>

// Prototype storage for the manager's private sidecar catalog, NOT save files.
// Cooperative single writer; never auto-recover an old catalog backup.
namespace SaveRevision {
class CatalogFile {
    using Path=std::filesystem::path;
    enum class ReadResult {Missing,Valid,Error};
    static constexpr std::uint64_t MaxFile=64u*1024u*1024u;
    Path dir_,file_;
    HANDLE lock_=INVALID_HANDLE_VALUE;
    bool loaded_=false,exists_=false;
    std::string previous_;
    inline static std::atomic<unsigned long> nonce_{0};
    static bool Plain(HANDLE h){
        BY_HANDLE_FILE_INFORMATION info{};
        return GetFileInformationByHandle(h,&info)&&info.nNumberOfLinks==1&&!(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY));
    }
    static ReadResult Read(const Path& p,std::string& bytes){
        HANDLE h=CreateFileW(p.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(h==INVALID_HANDLE_VALUE)return GetLastError()==ERROR_FILE_NOT_FOUND?ReadResult::Missing:ReadResult::Error;
        LARGE_INTEGER size{};DWORD got=0;bool ok=Plain(h)&&GetFileSizeEx(h,&size)&&size.QuadPart>=0&&static_cast<std::uint64_t>(size.QuadPart)<=MaxFile;
        if(ok){
            try{bytes.resize(static_cast<std::size_t>(size.QuadPart));ok=ReadFile(h,bytes.data(),static_cast<DWORD>(bytes.size()),&got,nullptr)&&got==bytes.size();}
            catch(...){ok=false;}
        }
        if(!CloseHandle(h))ok=false;
        return ok?ReadResult::Valid:ReadResult::Error;
    }
    static Catalog Decode(const std::string& bytes){
        // JSON duplicate keys could hide a stale lineage. Reject them before
        // semantic validation. The callback receives nested object events.
        std::vector<std::set<std::string>> objects;bool dup=false;
        auto cb=[&](int,Json::parse_event_t e,Json& value){
            if(e==Json::parse_event_t::object_start)objects.emplace_back();
            else if(e==Json::parse_event_t::key){if(objects.empty()||!objects.back().insert(value.get<std::string>()).second)dup=true;}
            else if(e==Json::parse_event_t::object_end){if(objects.empty())dup=true;else objects.pop_back();}
            return true;
        };
        Json decoded=Json::parse(bytes,cb);
        if(dup||!objects.empty())throw std::runtime_error("duplicate or invalid object keys");
        return Catalog::Parse(decoded);
    }
public:
    explicit CatalogFile(Path privateDir):dir_(std::move(privateDir)),file_(dir_/"catalog.json"){
        const auto a=GetFileAttributesW(dir_.c_str());
        if(a==INVALID_FILE_ATTRIBUTES||!(a&FILE_ATTRIBUTE_DIRECTORY)||(a&FILE_ATTRIBUTE_REPARSE_POINT))return;
        lock_=CreateFileW((dir_/"catalog.lock").c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(lock_!=INVALID_HANDLE_VALUE&&!Plain(lock_)){CloseHandle(lock_);lock_=INVALID_HANDLE_VALUE;}
    }
    ~CatalogFile(){if(lock_!=INVALID_HANDLE_VALUE)CloseHandle(lock_);}
    CatalogFile(const CatalogFile&)=delete;CatalogFile& operator=(const CatalogFile&)=delete;
    bool Locked()const{return lock_!=INVALID_HANDLE_VALUE;}
    std::optional<Catalog> Load(){
        loaded_=false;previous_.clear();exists_=false;if(!Locked())return {};
        const auto status=Read(file_,previous_);
        if(status==ReadResult::Missing){loaded_=true;return Catalog{};}
        if(status!=ReadResult::Valid)return {};
        try{auto catalog=Decode(previous_);exists_=true;loaded_=true;return catalog;}catch(...){return {};}
    }
    bool Publish(const Catalog& catalog){
        if(!Locked()||!loaded_)return false;
        try{
            std::string current;
            const auto state=Read(file_,current);
            if((exists_&&(state!=ReadResult::Valid||current!=previous_))||(!exists_&&state!=ReadResult::Missing)){loaded_=false;return false;}
            const auto payload=catalog.Serialize().dump();
            if(payload.size()>MaxFile)return false;
            (void)Decode(payload); // ensure complete and self-consistent before writing
            const Path temp=dir_/(L"catalog.tmp."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64())+L"."+std::to_wstring(nonce_.fetch_add(1)));
            HANDLE h=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(h==INVALID_HANDLE_VALUE)return false;
            DWORD written=0;
            bool ok=WriteFile(h,payload.data(),static_cast<DWORD>(payload.size()),&written,nullptr)&&written==payload.size()&&FlushFileBuffers(h);
            if(!CloseHandle(h))ok=false;
            if(ok)ok=MoveFileExW(temp.c_str(),file_.c_str(),MOVEFILE_WRITE_THROUGH|(exists_?MOVEFILE_REPLACE_EXISTING:0))!=FALSE;
            if(!ok){DeleteFileW(temp.c_str());return false;}
            std::string check;
            if(Read(file_,check)!=ReadResult::Valid||check!=payload){loaded_=false;return false;}
            previous_=std::move(check);exists_=true;return true;
        }catch(...){loaded_=false;return false;}
    }
};
} // namespace SaveRevision
