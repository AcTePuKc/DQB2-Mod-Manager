#pragma once
#include "local_json_store.h"
#include <algorithm>
#include <cstdint>
#include <optional>
#include <set>
#include <vector>

// A data-only, startup-only language package. The loader supplies the
// supported stock profile; a package supplies its own cache identity.
// No DLL loading, script execution, arbitrary paths or automatic activation.
namespace LocalizationPack {
using Path=std::filesystem::path;
using Json=nlohmann::json;
struct Pack {
    std::string id,locale,name,version,profile,idxSha,binSha;
    std::uint64_t idxSize=0,binSize=0;
    Path root;
};
inline bool PlainDirectory(const Path& p){
    const auto a=GetFileAttributesW(p.c_str());
    return a!=INVALID_FILE_ATTRIBUTES&&(a&FILE_ATTRIBUTE_DIRECTORY)&&!(a&FILE_ATTRIBUTE_REPARSE_POINT);
}
inline bool Token(const std::string& s,std::size_t max,bool locale=false){
    if(s.empty()||s.size()>max||(locale&&s.size()<2)||s.front()<'a'||s.front()>'z'||s.back()=='-')return false;
    bool dash=false;
    for(char c:s){
        if(c=='-'){if(dash)return false;dash=true;}
        else if((c>='a'&&c<='z')||(c>='0'&&c<='9'))dash=false;
        else return false;
    }
    return true;
}
inline bool Digest(const std::string& s){
    return s.size()==64&&std::all_of(s.begin(),s.end(),[](char c){return (c>='a'&&c<='f')||(c>='0'&&c<='9');});
}
inline bool Text(const std::string& s,std::size_t limit){
    return !s.empty()&&s.size()<=limit&&std::none_of(s.begin(),s.end(),[](unsigned char c){return c<32||c==127;});
}
inline std::optional<Json> Read(const Path& path){
    std::string bytes;
    if(LocalJsonStore::Read(path,bytes)!=LocalJsonStore::ReadState::Valid||bytes.size()>32768)return {};
    try{
        std::vector<std::set<std::string>> objects;bool duplicate=false;
        auto cb=[&](int,Json::parse_event_t e,Json& value){
            if(e==Json::parse_event_t::object_start)objects.emplace_back();
            else if(e==Json::parse_event_t::key){if(objects.empty()||!objects.back().insert(value.get<std::string>()).second)duplicate=true;}
            else if(e==Json::parse_event_t::object_end){if(objects.empty())duplicate=true;else objects.pop_back();}
            return true;
        };
        auto j=Json::parse(bytes,cb);
        if(duplicate||!objects.empty()||!j.is_object())return {};
        return j;
    }catch(...){return {};}
}
inline bool HasSize(const Path& path,std::uint64_t bytes){
    HANDLE h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(h==INVALID_HANDLE_VALUE)return false;
    LARGE_INTEGER size{};const bool ok=LocalJsonStore::SinglePlain(h)&&GetFileSizeEx(h,&size)&&size.QuadPart>0&&static_cast<std::uint64_t>(size.QuadPart)==bytes;
    CloseHandle(h);return ok;
}
inline std::optional<Pack> Parse(const Path& root){
    if(!PlainDirectory(root))return {};
    try{
        auto j=Read(root/L"manifest.json");if(!j||j->size()!=10||j->at("schema")!=1||j->at("type")!="language")return {};
        Pack p; p.root=root;p.id=j->at("id").get<std::string>();p.locale=j->at("locale").get<std::string>();
        p.name=j->at("name").get<std::string>();p.version=j->at("version").get<std::string>();p.profile=j->at("profile").get<std::string>();
        const auto& idx=j->at("idx");const auto& bin=j->at("bin");
        if(idx.size()!=2||bin.size()!=2||!idx.at("size").is_number_unsigned()||!bin.at("size").is_number_unsigned())return {};
        p.idxSha=idx.at("sha256").get<std::string>();p.binSha=bin.at("sha256").get<std::string>();p.idxSize=idx.at("size").get<std::uint64_t>();p.binSize=bin.at("size").get<std::uint64_t>();
        // The extra manifest field is a required, explicit restart policy.
        if(j->at("restart_required")!=true||!Token(p.id,64)||p.id!=root.filename().string()||!Token(p.locale,16,true)||
           !Text(p.name,128)||!Text(p.version,32)||!Token(p.profile,64)||!Digest(p.idxSha)||!Digest(p.binSha)||
           !p.idxSize||p.idxSize>64u*1024u*1024u||!p.binSize||p.binSize>4ull*1024ull*1024ull*1024ull)return {};
        if(!HasSize(root/L"LINKDATA_PATCH.IDX",p.idxSize)||!HasSize(root/L"LINKDATA_PATCH.BIN",p.binSize))return {};
        return p;
    }catch(...){return {};}
}
inline std::vector<Pack> Discover(const Path& root){
    std::vector<Pack> packs;
    if(!PlainDirectory(root)||!PlainDirectory(root.parent_path()))return packs;
    try{
        size_t scanned=0;
        for(const auto& e:std::filesystem::directory_iterator(root)){
            if(++scanned>256||packs.size()>=64){packs.clear();return packs;}
            if(auto p=Parse(e.path()))packs.push_back(std::move(*p));
        }
        std::sort(packs.begin(),packs.end(),[](const Pack& a,const Pack& b){return a.id<b.id;});
        for(size_t i=1;i<packs.size();++i)if(packs[i-1].id==packs[i].id){packs.clear();break;}
    }catch(...){packs.clear();}
    return packs;
}
inline Json Identity(const Pack& p){
    return {{"id",p.id},{"locale",p.locale},{"version",p.version},{"profile",p.profile},
            {"idx_sha256",p.idxSha},{"bin_sha256",p.binSha},{"idx_size",p.idxSize},{"bin_size",p.binSize}};
}
inline std::string Selected(const Path& root,const std::vector<Pack>& packs){
    if(!PlainDirectory(root)||!PlainDirectory(root.parent_path()))return {};
    const auto j=Read(root/L"selection.json");
    if(!j||j->size()!=2||!j->contains("schema")||j->at("schema")!=1||!j->contains("selected"))return {};
    for(const auto& p:packs)if(j->at("selected")==Identity(p))return p.id;
    return {};
}
inline bool Select(const Path& root,const Pack* pack){
    if(!PlainDirectory(root)||!PlainDirectory(root.parent_path()))return false;
    // Revalidate manifest and pair identity before user selection. A changed
    // pack requires a fresh explicit choice after the next restart.
    if(pack){if(pack->root.parent_path()!=root)return false;auto p=Parse(pack->root);if(!p||Identity(*p)!=Identity(*pack))return false;}
    const Json j={{"schema",1},{"selected",pack?Identity(*pack):Json(nullptr)}};
    return LocalJsonStore::WriteAtomic(root/L"selection.json",j.dump());
}
}
