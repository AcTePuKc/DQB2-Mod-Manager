#pragma once
#include "persistent_save_backup.h"

// Read-only recovery preflight and scope-specific catalog reconstruction.
// No native save or catalog writes. Applying a plan is a separate offline transaction.
namespace SaveRecoveryPlan {
using namespace PersistentSaveBackup;
using Json=SaveRevision::Json;
inline std::optional<Json> StrictJson(const Bytes& bytes){
    try{
        std::vector<std::set<std::string>> objects;bool duplicate=false;
        auto cb=[&](int,Json::parse_event_t e,Json& v){
            if(e==Json::parse_event_t::object_start)objects.emplace_back();
            else if(e==Json::parse_event_t::key){if(objects.empty()||!objects.back().insert(v.get<std::string>()).second)duplicate=true;}
            else if(e==Json::parse_event_t::object_end){if(objects.empty())duplicate=true;else objects.pop_back();}
            return true;
        };
        auto j=Json::parse(bytes.begin(),bytes.end(),cb);if(duplicate||!objects.empty()||!j.is_object())return {};return j;
    }catch(...){return {};}
}
struct Snapshot {
    SaveRevision::Scope scope;
    SaveRevision::Fingerprint selected;
    std::map<std::wstring,std::string> files;
    Json catalog=SaveRevision::Catalog{}.Serialize();
    bool catalogPresent=false;
};
inline std::optional<Snapshot> Inspect(const Path& folder,const SaveRevision::Scope& expected){
    try{
        if(!expected.Valid()||!Directory(folder)||!SaveRevision::IsHex(folder.filename().string(),32)||!Directory(folder/L"native"))return {};
        auto raw=Read(folder/L"complete.json",65536);
        if(!raw)return {};
        auto receipt=StrictJson(raw->bytes);
        if(!receipt||!receipt->at("schema").is_number_integer()||receipt->at("schema")!=1||receipt->at("account_sha256")!=expected.root||!receipt->at("slot").is_number_integer()||receipt->at("slot")!=expected.slot||
           !receipt->at("catalog_present").is_boolean()||!receipt->at("files").is_object())return {};
        const auto& f=receipt->at("selected");const auto type=f.at("type").get<std::string>();
        if((type!="manual"&&type!="auto")||!f.at("stage").is_number_integer()||!f.at("common_bytes").is_number_unsigned()||!f.at("stage_bytes").is_number_unsigned())return {};
        Snapshot snapshot;snapshot.scope=expected;
        snapshot.selected={type=="manual"?SaveRevision::Type::Manual:SaveRevision::Type::Auto,f.at("stage").get<int>(),
            f.at("common_sha256").get<std::string>(),f.at("stage_sha256").get<std::string>(),f.at("common_bytes").get<std::uint64_t>(),f.at("stage_bytes").get<std::uint64_t>()};
        if(!snapshot.selected.Valid())return {};
        const auto names=List(folder/L"native");if(!names||receipt->at("files").size()!=names->size())return {};
        size_t actualNative=0;
        for(const auto& item:std::filesystem::directory_iterator(folder/L"native"))
            if(++actualNative>names->size()||!names->count(item.path().filename().wstring()))return {};
        if(actualNative!=names->size())return {};
        std::uint64_t total=0;
        for(const auto& name:*names){
            const auto expectedHash=receipt->at("files").at(Path(name).string()).get<std::string>();
            const auto file=Read(folder/L"native"/name,256ull*1024*1024);
            if(!SaveRevision::IsHex(expectedHash,64)||!file||file->sha!=expectedHash||file->bytes.size()>1024ull*1024*1024-total)return {};
            snapshot.files[name]=expectedHash;total+=file->bytes.size();
        }
        const auto common=type=="manual"?L"CMNDAT.BIN":L"AUTOCMNDAT.BIN";
        wchar_t stage[32]{};if(type=="manual")swprintf_s(stage,L"STGDAT%02d.BIN",snapshot.selected.stage);else wcscpy_s(stage,L"AUTOSTGDAT.BIN");
        if(snapshot.files.at(common)!=snapshot.selected.commonSha||snapshot.files.at(stage)!=snapshot.selected.stageSha)return {};
        const auto commonData=Read(folder/L"native"/common,256ull*1024*1024),stageData=Read(folder/L"native"/stage,256ull*1024*1024);
        if(!commonData||!stageData||commonData->sha!=snapshot.selected.commonSha||stageData->sha!=snapshot.selected.stageSha||commonData->bytes.size()!=snapshot.selected.commonBytes||stageData->bytes.size()!=snapshot.selected.stageBytes)return {};
        snapshot.catalogPresent=receipt->at("catalog_present").get<bool>();
        if(snapshot.catalogPresent){
            const auto data=Read(folder/L"catalog.json",64ull*1024*1024);
            if(!data||receipt->at("catalog_sha256")!=data->sha)return {};
            const auto cat=StrictJson(data->bytes);if(!cat)return {};
            snapshot.catalog=SaveRevision::Catalog::Parse(*cat).Serialize();
        }else{
            const auto attrs=GetFileAttributesW((folder/L"catalog.json").c_str());const auto error=GetLastError();
            if(receipt->contains("catalog_sha256")||attrs!=INVALID_FILE_ATTRIBUTES||error!=ERROR_FILE_NOT_FOUND)return {};
        }
        // No unexpected output entries, even if not referenced by the receipt.
        std::set<std::wstring> expectedFiles{L"native",L"complete.json"};if(snapshot.catalogPresent)expectedFiles.insert(L"catalog.json");
        for(const auto& item:std::filesystem::directory_iterator(folder))if(!expectedFiles.erase(item.path().filename().wstring()))return {};
        if(!expectedFiles.empty())return {};
        return snapshot;
    }catch(...){return {};}
}
inline std::optional<Json> MergeCatalog(const Json& current,const Snapshot& snapshot){
    try{
        if(!snapshot.scope.Valid())return {};
        const auto latest=SaveRevision::Catalog::Parse(current).Serialize(),previous=SaveRevision::Catalog::Parse(snapshot.catalog).Serialize();
        auto slots=Json::array();
        const auto matches=[&](const Json& entry){return entry.at("root")==snapshot.scope.root&&entry.at("slot")==snapshot.scope.slot;};
        for(const auto& entry:latest.at("slots"))if(!matches(entry))slots.push_back(entry);
        for(const auto& entry:previous.at("slots"))if(matches(entry))slots.push_back(entry);
        auto merged=Json{{"schema",1},{"slots",slots}};
        return SaveRevision::Catalog::Parse(merged).Serialize(); // also refuses cross-scope lineage collisions
    }catch(...){return {};}
}
}
