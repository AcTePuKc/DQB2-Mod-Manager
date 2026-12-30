#pragma once
#include "../src/save_recovery_plan.h"
#include "../src/save_revision_catalog_file.h"
#include "../src/local_json_store.h"
#include <tlhelp32.h>
#include <cstring>
#include <utility>

// Offline restore transaction. Only the verified account/slot may change.
// No execution from the game or DLL, no network, no automatic overwrite.
namespace SaveRecovery {
using namespace PersistentSaveBackup;
using Json=SaveRevision::Json;
inline constexpr std::uint64_t MaxRecoveryFile=256ull*1024*1024,MaxRecoveryTotal=1024ull*1024*1024;
inline std::string RootIdentity(const Path& sd){
    if(!Directory(sd)||_wcsicmp(sd.filename().c_str(),L"SD")!=0)return {};
    Handle dir;dir.h=CreateFileW(sd.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    FILE_ID_INFO id{};BY_HANDLE_FILE_INFORMATION info{};
    if(dir.h==INVALID_HANDLE_VALUE||!GetFileInformationByHandleEx(dir.h,FileIdInfo,&id,sizeof(id))||
       !GetFileInformationByHandle(dir.h,&info)||!(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT))return {};
    Bytes material(32);std::memcpy(material.data(),&id.VolumeSerialNumber,8);
    std::memcpy(material.data()+8,id.FileId.Identifier,16);std::memcpy(material.data()+24,&info.ftCreationTime,8);
    return Hash(material);
}
inline bool GameClosed(){
    Handle snap;snap.h=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snap.h==INVALID_HANDLE_VALUE)return false;
    PROCESSENTRY32W process{};process.dwSize=sizeof(process);
    if(!Process32FirstW(snap.h,&process))return false;
    do{
        if(_wcsicmp(process.szExeFile,L"DQB2.exe")==0||_wcsicmp(process.szExeFile,L"DQB2_EU.exe")==0||
           _wcsicmp(process.szExeFile,L"DQB2_AS.exe")==0)return false;
    }while(Process32NextW(snap.h,&process));
    return GetLastError()==ERROR_NO_MORE_FILES;
}
inline bool MetadataLeaf(const std::wstring& name){return name==L"steam_autocloud.vdf";}
struct Native {
    bool present=false;
    std::map<std::wstring,std::string> files;
    bool operator==(const Native& other)const{return present==other.present&&files==other.files;}
};
inline std::optional<Native> ReadNative(const Path& dir){
    try{
        const auto attrs=GetFileAttributesW(dir.c_str());const auto error=GetLastError();
        if(attrs==INVALID_FILE_ATTRIBUTES)return error==ERROR_FILE_NOT_FOUND||error==ERROR_PATH_NOT_FOUND?std::optional<Native>(Native{}):std::nullopt;
        if(!Directory(dir))return {};
        Native out;out.present=true;std::uint64_t total=0;size_t count=0;
        for(const auto& item:std::filesystem::directory_iterator(dir)){
            const auto name=item.path().filename().wstring();
            if(++count>128||(!IsSaveLeaf(name)&&!MetadataLeaf(name)))return {};
            const auto data=Read(item.path(),MetadataLeaf(name)?65536:MaxRecoveryFile);
            if(!data||data->bytes.size()>MaxRecoveryTotal-total)return {};
            out.files.emplace(name,data->sha);total+=data->bytes.size();
        }
        return out;
    }catch(...){return {};}
}
inline bool CopyNative(const Path& source,const Native& from,const Path& dest){
    if(!from.present)return from.files.empty();
    if(!Directory(dest))return false;
    for(const auto& entry:from.files){
        const auto data=Read(source/entry.first,MetadataLeaf(entry.first)?65536:MaxRecoveryFile);
        if(!data||data->sha!=entry.second||!WriteNew(dest/entry.first,data->bytes))return false;
    }
    const auto check=ReadNative(dest);return check&&*check==from;
}
struct CatalogData {
    bool present=false;Bytes bytes;
    Json parsed=SaveRevision::Catalog{}.Serialize();
};
inline std::optional<CatalogData> ReadCatalog(const Path& dir){
    try{
        const auto attrs=GetFileAttributesW(dir.c_str());const auto error=GetLastError();
        if(attrs==INVALID_FILE_ATTRIBUTES)return error==ERROR_FILE_NOT_FOUND||error==ERROR_PATH_NOT_FOUND?std::optional<CatalogData>(CatalogData{}):std::nullopt;
        if(!Directory(dir))return {};
        const auto path=dir/L"catalog.json";const auto fileAttrs=GetFileAttributesW(path.c_str());const auto fileError=GetLastError();
        if(fileAttrs==INVALID_FILE_ATTRIBUTES)return fileError==ERROR_FILE_NOT_FOUND?std::optional<CatalogData>(CatalogData{}):std::nullopt;
        auto data=Read(path,64ull*1024*1024);if(!data)return {};
        auto parsed=SaveRecoveryPlan::StrictJson(data->bytes);if(!parsed)return {};
        return CatalogData{true,std::move(data->bytes),SaveRevision::Catalog::Parse(*parsed).Serialize()};
    }catch(...){return {};}
}
inline bool SameCatalog(const CatalogData& a,const CatalogData& b){return a.present==b.present&&a.bytes==b.bytes;}
struct Payload {
    SaveRevision::Scope scope;
    Native native;
    Json catalog=SaveRevision::Catalog{}.Serialize();
    bool undo=false;
};
inline std::optional<Payload> ReadPayload(const Path& folder,const SaveRevision::Scope& scope){
    if(auto snapshot=SaveRecoveryPlan::Inspect(folder,scope))return Payload{scope,{true,snapshot->files},snapshot->catalog,false};
    try{
        if(!scope.Valid()||!Directory(folder)||folder.extension()!=L".undo"||!SaveRevision::IsHex(folder.stem().string(),32))return {};
        auto raw=Read(folder/L"undo.json",65536);if(!raw)return {};
        auto j=SaveRecoveryPlan::StrictJson(raw->bytes);
        if(!j||j->at("schema")!=1||j->at("kind")!="undo"||j->at("account_sha256")!=scope.root||j->at("slot")!=scope.slot||
           !j->at("slot_present").is_boolean()||!j->at("catalog_present").is_boolean()||!j->at("files").is_object())return {};
        auto native=ReadNative(folder/L"native");if(!native||native->present!=j->at("slot_present")||native->files.size()!=j->at("files").size())return {};
        for(const auto& entry:native->files)if(j->at("files").at(Path(entry.first).string())!=entry.second)return {};
        auto catalog=ReadCatalog(folder);if(!catalog||catalog->present!=j->at("catalog_present"))return {};
        if(catalog->present&&j->at("catalog_sha256")!=Hash(catalog->bytes))return {};
        return Payload{scope,std::move(*native),catalog->parsed,true};
    }catch(...){return {};}
}
inline Json DigestMap(const Native& n){Json j=Json::object();for(const auto& entry:n.files)j[Path(entry.first).string()]=entry.second;return j;}
inline bool NewJson(const Path& p,const Json& value){const auto data=value.dump(2);return WriteNew(p,Bytes(data.begin(),data.end()));}
inline bool Journal(const Path& folder,const Json& info,const std::string& phase){
    auto j=info;j["phase"]=phase;
    const auto path=folder/L"transaction.json";
    std::string existing;const auto state=LocalJsonStore::Read(path,existing);
    if(state==LocalJsonStore::ReadState::Refused)return false;
    return LocalJsonStore::Publish(path,j.dump(2),state!=LocalJsonStore::ReadState::Missing);
}
struct Plan {
    Path backup,mods,sd,slot;
    Payload payload;
    Native current;
    CatalogData currentCatalog;
    Json merged;
};
inline std::optional<Plan> Inspect(const Path& backup,const Path& mods,const Path& sd){
    try{
        if(!Directory(mods)||!Directory(mods/L"save-backups")||!Directory(backup)||!Directory(sd)||
           std::filesystem::canonical(backup.parent_path())!=std::filesystem::canonical(mods/L"save-backups"))return {};
        const auto account=RootIdentity(sd);if(account.empty())return {};
        auto raw=Read(backup/(backup.extension()==L".undo"?L"undo.json":L"complete.json"),65536);if(!raw)return {};
        auto j=SaveRecoveryPlan::StrictJson(raw->bytes);
        if(!j||!j->at("slot").is_number_integer()||j->at("account_sha256")!=account)return {};
        const auto slotNumber=j->at("slot").get<int>();SaveRevision::Scope scope{account,slotNumber};if(!scope.Valid())return {};
        auto payload=ReadPayload(backup,scope);if(!payload)return {};
        const auto slot=sd/(L"B0"+std::to_wstring(scope.slot));auto current=ReadNative(slot);auto catalog=ReadCatalog(mods/L"revision-preview");
        if(!current||!catalog)return {};
        SaveRecoveryPlan::Snapshot selected;selected.scope=scope;selected.catalog=payload->catalog;
        auto merged=SaveRecoveryPlan::MergeCatalog(catalog->parsed,selected);if(!merged)return {};
        return Plan{backup,mods,sd,slot,std::move(*payload),std::move(*current),std::move(*catalog),std::move(*merged)};
    }catch(...){return {};}
}
struct Result{bool ok=false;bool rollbackComplete=false;Path undo;};
inline bool Move(const Path& src,const Path& dst){return MoveFileExW(src.c_str(),dst.c_str(),MOVEFILE_WRITE_THROUGH)!=FALSE;}
inline bool RemoveCopiedOld(const Path& dir,const Native& expected){
    // Only the uniquely renamed former slot, after its undo copy has verified.
    auto actual=ReadNative(dir);if(!actual||!(*actual==expected))return false;
    for(const auto& f:expected.files)if(!DeleteFileW((dir/f.first).c_str()))return false;
    return RemoveDirectoryW(dir.c_str())!=FALSE;
}
template<class Guard,class AfterSwap>
Result ApplyImpl(const Plan& expected,Guard&& guard,AfterSwap&& afterSwap){
    Result result;bool oldMoved=false,stageMoved=false;
    Path old,stage;Json journal;std::optional<SaveRevision::CatalogFile> locked;
    try{
        if(!guard())return result;
        const auto current=Inspect(expected.backup,expected.mods,expected.sd);
        if(!current||!(current->current==expected.current)||!SameCatalog(current->currentCatalog,expected.currentCatalog)||current->merged!=expected.merged||
           !(current->payload.scope==expected.payload.scope)||!(current->payload.native==expected.payload.native)||current->payload.catalog!=expected.payload.catalog)return result;
        const auto& p=*current;const auto catalogDir=p.mods/L"revision-preview";
        if(!Directory(catalogDir)&&(!CreateDirectoryW(catalogDir.c_str(),nullptr)||!Directory(catalogDir)))return result;
        locked.emplace(catalogDir);const auto loaded=locked->Load();
        auto liveCatalog=ReadCatalog(catalogDir);
        if(!loaded||!liveCatalog||!SameCatalog(*liveCatalog,p.currentCatalog)||loaded->Serialize()!=p.currentCatalog.parsed)return result;
        const auto id=RandomId();if(id.empty())return result;const auto wide=std::wstring(id.begin(),id.end());
        const auto base=p.mods/L"save-backups",pending=base/(wide+L".undo.partial"),undo=base/(wide+L".undo");
        if(!CreateDirectoryW(pending.c_str(),nullptr)||!Directory(pending))return result;
        if(p.current.present){
            if(!CreateDirectoryW((pending/L"native").c_str(),nullptr)||!CopyNative(p.slot,p.current,pending/L"native"))return result;
        }
        if(p.currentCatalog.present){
            if(!WriteNew(pending/L"catalog.json",p.currentCatalog.bytes))return result;
            const auto check=Read(pending/L"catalog.json",64ull*1024*1024);if(!check||check->bytes!=p.currentCatalog.bytes)return result;
        }
        const auto& scope=p.payload.scope;
        Json receipt={{"schema",1},{"kind","undo"},{"account_sha256",scope.root},{"slot",scope.slot},{"slot_present",p.current.present},
                      {"files",DigestMap(p.current)},{"catalog_present",p.currentCatalog.present}};
        if(p.currentCatalog.present)receipt["catalog_sha256"]=Hash(p.currentCatalog.bytes);
        if(!NewJson(pending/L"undo.json",receipt)||!Move(pending,undo))return result;
        const auto undoPayload=ReadPayload(undo,scope);
        if(!undoPayload||!(undoPayload->native==p.current)||undoPayload->catalog!=p.currentCatalog.parsed)return result;
        result.undo=undo;result.rollbackComplete=true; // no native mutation yet
        old=p.sd/(L".dqb2-recovery-"+wide+L".old");stage=p.sd/(L".dqb2-recovery-"+wide+L".stage");
        journal={{"schema",1},{"account_sha256",scope.root},{"slot",scope.slot},{"old_dir",old.filename().string()},{"stage_dir",stage.filename().string()},
                 {"restore_source",p.backup.filename().string()}};
        if(!Journal(undo,journal,"undo-verified"))return result;
        Native target=p.payload.native;
        // Ordinary backups do not contain Steam's account metadata. Keep it
        // from the current slot rather than replacing it with another user's.
        if(target.present&&!p.payload.undo){
            const auto meta=p.current.files.find(L"steam_autocloud.vdf");
            if(meta!=p.current.files.end())target.files.insert(*meta);
        }
        if(target.present){
            if(!CreateDirectoryW(stage.c_str(),nullptr)||!Directory(stage))return result;
            if(!CopyNative(p.backup/L"native",p.payload.native,stage))return result;
            if(!p.payload.undo&&target.files.count(L"steam_autocloud.vdf")){
                const auto data=Read(p.slot/L"steam_autocloud.vdf",65536);
                if(!data||data->sha!=target.files.at(L"steam_autocloud.vdf")||!WriteNew(stage/L"steam_autocloud.vdf",data->bytes))return result;
            }
            const auto staged=ReadNative(stage);if(!staged||!(*staged==target))return result;
        }
        const auto recheck=ReadNative(p.slot);liveCatalog=ReadCatalog(catalogDir);
        if(!guard()||!recheck||!(*recheck==p.current)||!liveCatalog||!SameCatalog(*liveCatalog,p.currentCatalog)||
           RootIdentity(p.sd)!=scope.root||!Journal(undo,journal,"before-native-swap"))return result;
        // Native slot directory moves are on its own volume, never cross-account.
        if(p.current.present){if(!Move(p.slot,old))return result;oldMoved=true;result.rollbackComplete=false;}
        if(target.present){
            if(!Move(stage,p.slot)){
                result.rollbackComplete=!oldMoved||Move(old,p.slot);Journal(undo,journal,result.rollbackComplete?"rolled-back":"manual-review");return result;
            }
            stageMoved=true;result.rollbackComplete=false;
        }
        auto rollback=[&](){
            bool ok=true;
            if(stageMoved){ok=Move(p.slot,stage);if(ok)stageMoved=false;}
            if(ok&&oldMoved){ok=Move(old,p.slot);if(ok)oldMoved=false;}
            const auto n=ReadNative(p.slot);result.rollbackComplete=ok&&n&&*n==p.current;
            Journal(undo,journal,result.rollbackComplete?"rolled-back":"manual-review");return result;
        };
        // Catalog scope publication is separate from the native rename. The
        // undo package and journal survive interruption between the two.
        if(!guard()){Journal(undo,journal,"manual-review");return result;}
        if(!Journal(undo,journal,"native-swapped")||!afterSwap())return rollback();
        const auto actual=ReadNative(p.slot);
        if(!actual||!(*actual==target))return rollback();
        if(p.merged!=p.currentCatalog.parsed){
            result.rollbackComplete=false;
            if(!locked->Publish(SaveRevision::Catalog::Parse(p.merged))){
                const auto state=ReadCatalog(catalogDir);
                if(!state||state->parsed!=p.merged){auto failed=rollback();if(!state||!SameCatalog(*state,p.currentCatalog)){failed.rollbackComplete=false;Journal(undo,journal,"manual-review");}return failed;}
            }
        }
        const auto published=ReadCatalog(catalogDir);
        if(!published||published->parsed!=p.merged){
            // Native rollback alone is not a successful recovery if sidecar
            // publication is uncertain. Preserve both copies for manual undo.
            auto failed=rollback();failed.rollbackComplete=false;Journal(undo,journal,"manual-review");return failed;
        }
        if(!Journal(undo,journal,"complete"))return result; // verified undo remains recoverable
        result.ok=true;
        if(oldMoved)(void)RemoveCopiedOld(old,p.current); // verified duplicate only; failure leaves a recoverable directory
        return result;
    }catch(...){
        // Never hide an interrupted transaction or erase any undo data.
        if(!result.undo.empty())Journal(result.undo,journal,"manual-review");
        return result;
    }
}
template<class Guard>
Result Apply(const Plan& expected,Guard&& guard){return ApplyImpl(expected,std::forward<Guard>(guard),[]{return true;});}
}
