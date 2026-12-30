#include "persistent_save_backup.h"
#include "persistent_consent.h"
#include "save_recovery_plan.h"
#include <cstdio>
int main(int argc,char** argv){
    if(argc!=2)return 1;
    using namespace PersistentSaveBackup;
    Gate gate;int attempts=0;
    if(gate.Ensure([&]{++attempts;return false;})||!gate.Ensure([&]{++attempts;return true;})||
       !gate.Ensure([&]{++attempts;return true;})||attempts!=2)return 14;
    gate.Reset();if(!gate.Ensure([&]{++attempts;return true;})||attempts!=3)return 14;

    const auto root=std::filesystem::absolute(argv[1]);if(!std::filesystem::create_directory(root))return 2;
    const auto mods=root/"mods",slot=root/"B00",catalog=mods/"revision-preview";
    std::filesystem::create_directory(mods);std::filesystem::create_directory(slot);std::filesystem::create_directory(catalog);
    const Bytes common(180000,0x31),stage(250,0x42),screen(91,0x53);
    SaveRevision::Catalog empty;
    const auto initial=empty.Serialize().dump();const Bytes state(initial.begin(),initial.end());
    if(!WriteNew(slot/"CMNDAT.BIN",common)||!WriteNew(slot/"STGDAT01.BIN",stage)||!WriteNew(slot/"SCSHDAT.BIN",screen)||!WriteNew(catalog/"catalog.json",state))return 3;
    SaveRevision::Fingerprint f{SaveRevision::Type::Manual,1,Hash(common),Hash(stage),common.size(),stage.size()};
    const SaveRevision::Scope scope{std::string(64,'a'),0};
    if(!Create(slot,mods,scope,f,[]{return true;}))return 4;
    int completed=0;
    for(auto& dir:std::filesystem::directory_iterator(mods/"save-backups")){
        if(dir.path().extension()==".partial")continue;
        const auto c=Read(dir.path()/"native"/"CMNDAT.BIN",1024*1024),s=Read(dir.path()/"native"/"STGDAT01.BIN",1024*1024),sc=Read(dir.path()/"native"/"SCSHDAT.BIN",1024*1024),cat=Read(dir.path()/"catalog.json",1024*1024);
        if(!c||!s||!sc||!cat||c->bytes!=common||s->bytes!=stage||sc->bytes!=screen||cat->bytes!=state||!std::filesystem::exists(dir.path()/"complete.json"))return 5;
        const auto receipt=Read(dir.path()/"complete.json",65536);
        if(!receipt)return 5;
        const auto metadata=SaveRevision::Json::parse(receipt->bytes.begin(),receipt->bytes.end());
        if(metadata.at("slot")!=0||metadata.at("account_sha256")!=scope.root||metadata.at("selected").at("common_sha256")!=f.commonSha)return 5;
        const auto inspected=SaveRecoveryPlan::Inspect(dir.path(),scope);
        if(!inspected||SaveRecoveryPlan::Inspect(dir.path(),{std::string(64,'b'),0}))return 15;
        SaveRevision::Catalog latest;
        if(!latest.BeginFresh(scope,{1,1,0},std::string(32,'1'))||
           !latest.SeedVerifiedBaseline(scope,{1,1,0},f,SaveRevision::Json::object()))return 15;
        const SaveRevision::Scope other{scope.root,1};
        if(!latest.BeginFresh(other,{1,2,1},std::string(32,'2'))||
           !latest.SeedVerifiedBaseline(other,{1,2,1},f,SaveRevision::Json::object()))return 15;
        const auto before=latest.Serialize();const auto merged=SaveRecoveryPlan::MergeCatalog(before,*inspected);
        if(!merged||merged->at("slots").size()!=1||merged->at("slots").at(0)!=before.at("slots").at(1))return 15;
        auto scoped=*inspected;scoped.catalog=before;
        const auto restored=SaveRecoveryPlan::MergeCatalog(before,scoped);
        if(!restored||restored->at("slots").size()!=2||restored->at("slots").at(0)!=before.at("slots").at(1)||restored->at("slots").at(1)!=before.at("slots").at(0))return 15;
        const auto unexpected=dir.path()/"native"/"unexpected.txt";
        if(!WriteNew(unexpected,stage)||SaveRecoveryPlan::Inspect(dir.path(),scope)||!DeleteFileW(unexpected.c_str()))return 15;
        ++completed;
    }
    if(completed!=1||!Read(slot/"CMNDAT.BIN",1024*1024)||Read(slot/"CMNDAT.BIN",1024*1024)->bytes!=common)return 6;
    int calls=0;
    if(Create(slot,mods,scope,f,[&]{return ++calls<2;}))return 7;
    for(auto& dir:std::filesystem::directory_iterator(mods/"save-backups"))
        if(dir.path().extension()==".partial"&&std::filesystem::exists(dir.path()/"complete.json"))return 8;
    auto wrong=f;wrong.stageSha=std::string(64,'b');
    if(Create(slot,mods,scope,wrong,[]{return true;}))return 9;
    if(!WriteNew(slot/"UNKNOWN.BIN",stage)||Create(slot,mods,scope,f,[]{return true;}))return 9;
    const auto path=mods/"persistent-consent.json";
    const std::string a(64,'a'),b(64,'b'),identity(128,'c');
    auto consent=PersistentConsent::Load(path);
    if(!consent.empty()||!PersistentConsent::Change(path,consent,a,"life",PersistentConsent::Choice{identity,true}))return 10;
    consent=PersistentConsent::Load(path);auto choice=PersistentConsent::Get(consent,a,"life");
    if(!choice||choice->identity!=identity||!choice->allowFresh||PersistentConsent::Get(consent,b,"life")||PersistentConsent::Get(consent,a,"quests"))return 11;
    auto stale=consent;
    if(!PersistentConsent::Change(path,consent,a,"life",{})||!PersistentConsent::Load(path).empty())return 12;
    if(PersistentConsent::Change(path,stale,a,"quests",PersistentConsent::Choice{identity,true})||!PersistentConsent::Load(path).empty())return 12;
    if(std::filesystem::exists(path.wstring()+L".bak"))return 13;
    std::puts("PASS: selected slot and sidecar copied exactly, no source write, changing/unknown save refused, remembered consent account isolation and durable revocation; recovery preflight and selective catalog merge");
    return 0;
}
