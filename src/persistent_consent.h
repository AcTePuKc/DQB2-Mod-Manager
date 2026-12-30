#pragma once
#include "local_json_store.h"
#include "save_revision_catalog.h"
#include <optional>
#include <set>
#include <vector>

namespace PersistentConsent {
using Json=nlohmann::json;
struct Choice{std::string identity;bool allowFresh=false;};
inline std::optional<Choice> Get(const Json& data,const std::string& account,const std::string& mod){
    if(!SaveRevision::IsHex(account,64)||mod.empty()||mod.size()>64)return {};
    try{
        const auto& entry=data.at(account).at(mod);
        if(!entry.is_object()||entry.size()!=2||!entry.at("identity").is_string()||!entry.at("allow_fresh").is_boolean())return {};
        Choice c{entry.at("identity").get<std::string>(),entry.at("allow_fresh").get<bool>()};
        if(!SaveRevision::IsHex(c.identity,128))return {};return c;
    }catch(...){return {};}
}
inline Json Load(const LocalJsonStore::Path& path){
    // Never recover an old consent file after a revocation or corruption.
    std::string bytes;Json result=Json::object();
    if(LocalJsonStore::Read(path,bytes)!=LocalJsonStore::ReadState::Valid)return result;
    try{
        std::vector<std::set<std::string>> objects;bool duplicate=false;
        auto cb=[&](int,Json::parse_event_t e,Json& value){
            if(e==Json::parse_event_t::object_start)objects.emplace_back();
            else if(e==Json::parse_event_t::key){if(objects.empty()||!objects.back().insert(value.get<std::string>()).second)duplicate=true;}
            else if(e==Json::parse_event_t::object_end){if(objects.empty())duplicate=true;else objects.pop_back();}
            return true;
        };
        auto root=Json::parse(bytes,cb);
        if(duplicate||!objects.empty()||root.size()!=2||root.at("schema")!=1||!root.at("accounts").is_object()||root.at("accounts").size()>64)return result;
        const auto& accounts=root.at("accounts");
        for(auto a=accounts.begin();a!=accounts.end();++a)if(SaveRevision::IsHex(a.key(),64)&&a.value().is_object()&&a.value().size()<=128)
            for(auto m=a.value().begin();m!=a.value().end();++m)if(auto choice=Get(accounts,a.key(),m.key()))
                result[a.key()][m.key()]={{"identity",choice->identity},{"allow_fresh",choice->allowFresh}};
    }catch(...){return Json::object();}
    return result;
}
inline bool Save(const LocalJsonStore::Path& path,const Json& data){
    try{
        if(!data.is_object()||data.size()>64||!LocalJsonStore::ParentOkay(path))return false;
        const auto root=Json{{"schema",1},{"accounts",data}}.dump(2);
        if(root.size()>LocalJsonStore::Limit)return false;
        std::lock_guard<std::mutex> lock(LocalJsonStore::writeMutex);
        std::string old;const auto state=LocalJsonStore::Read(path,old);
        if(state==LocalJsonStore::ReadState::Refused)return false;
        // Publish without retaining an old authorization copy.
        return LocalJsonStore::Publish(path,root,state!=LocalJsonStore::ReadState::Missing);
    }catch(...){return false;}
}
inline bool Change(const LocalJsonStore::Path& path,Json& data,const std::string& account,const std::string& mod,const std::optional<Choice>& choice){
    if(!SaveRevision::IsHex(account,64)||mod.empty()||mod.size()>64||(choice&&!SaveRevision::IsHex(choice->identity,128)))return false;
    try{
        // Serialize consent writes across local game processes, and refuse
        // overwriting a choice that was changed or revoked elsewhere.
        struct Lock {HANDLE h=INVALID_HANDLE_VALUE;~Lock(){if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);}} lock;
        const auto lockPath=path.wstring()+L".lock";
        lock.h=CreateFileW(lockPath.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(lock.h==INVALID_HANDLE_VALUE||!LocalJsonStore::SinglePlain(lock.h)||Load(path)!=data)return false;
        auto proposed=data;
        if(choice){proposed[account][mod]={{"identity",choice->identity},{"allow_fresh",choice->allowFresh}};}
        else if(proposed.contains(account)){proposed[account].erase(mod);if(proposed[account].empty())proposed.erase(account);}
        if(!Save(path,proposed))return false;data=std::move(proposed);return true;
    }catch(...){return false;}
}
}
