#include "../tools/save_recovery_apply.h"
#include <cstdio>
using namespace SaveRecovery;
bool ReplaceTestFile(const Path& p,const Bytes& bytes){
    return DeleteFileW(p.c_str())&&WriteNew(p,bytes);
}
int main(int argc,char** argv){
    if(argc!=2)return 1;
    const auto work=std::filesystem::absolute(argv[1]);
    if(!std::filesystem::create_directory(work))return 2;
    const auto sd=work/L"SD",mods=work/L"mods",slot=sd/L"B00",other=sd/L"B01",catDir=mods/L"revision-preview";
    for(const auto& p:{sd,mods,slot,other,catDir})if(!std::filesystem::create_directory(p))return 2;
    const auto account=RootIdentity(sd);if(account.empty())return 3;
    const SaveRevision::Scope scope{account,0},otherScope{account,1};
    const Bytes aCommon(180000,11),aStage(250,12),bCommon(181000,13),bStage(251,14),cloud={'v','d','f'};
    if(!WriteNew(slot/L"CMNDAT.BIN",aCommon)||!WriteNew(slot/L"STGDAT01.BIN",aStage)||!WriteNew(slot/L"steam_autocloud.vdf",cloud)||
       !WriteNew(other/L"CMNDAT.BIN",bCommon)||!WriteNew(other/L"STGDAT01.BIN",bStage))return 4;
    const SaveRevision::Fingerprint oldPair{SaveRevision::Type::Manual,1,Hash(aCommon),Hash(aStage),aCommon.size(),aStage.size()},
        newPair{SaveRevision::Type::Manual,1,Hash(bCommon),Hash(bStage),bCommon.size(),bStage.size()};
    SaveRevision::Catalog archive;
    if(!archive.BeginFresh(scope,{1,1,0},std::string(32,'a'))||!archive.SeedVerifiedBaseline(scope,{1,1,0},oldPair,Json{{"old",true}})||
       !archive.BeginFresh(otherScope,{1,2,1},std::string(32,'b'))||!archive.SeedVerifiedBaseline(otherScope,{1,2,1},oldPair,Json{{"other_old",true}}))return 5;
    auto encoded=archive.Serialize().dump();if(!WriteNew(catDir/L"catalog.json",Bytes(encoded.begin(),encoded.end())))return 5;
    if(!Create(slot,mods,scope,oldPair,[]{return true;}))return 6;
    Path backup;
    for(const auto& item:std::filesystem::directory_iterator(mods/L"save-backups"))if(item.path().extension().empty())backup=item.path();
    if(backup.empty())return 7;
    // Mutate synthetic current state to a later revision, including a different
    // other-slot history. Recovery must preserve that unrelated scope exactly.
    if(!ReplaceTestFile(slot/L"CMNDAT.BIN",bCommon)||!ReplaceTestFile(slot/L"STGDAT01.BIN",bStage))return 8;
    SaveRevision::Catalog current;
    if(!current.BeginFresh(scope,{1,3,0},std::string(32,'c'))||!current.SeedVerifiedBaseline(scope,{1,3,0},newPair,Json{{"new",true}})||
       !current.BeginFresh(otherScope,{1,4,1},std::string(32,'d'))||!current.SeedVerifiedBaseline(otherScope,{1,4,1},newPair,Json{{"other_new",true}}))return 9;
    encoded=current.Serialize().dump();if(!ReplaceTestFile(catDir/L"catalog.json",Bytes(encoded.begin(),encoded.end())))return 9;
    const auto unaffected=ReadNative(other);const auto plan=Inspect(backup,mods,sd);
    if(!unaffected||!plan)return 10;
    const auto denied=Apply(*plan,[]{return false;});
    if(denied.ok||!denied.undo.empty()||ReadNative(slot)->files.at(L"CMNDAT.BIN")!=Hash(bCommon))return 10;
    const auto fault=ApplyImpl(*plan,[]{return true;},[]{return false;});
    if(fault.ok||!fault.rollbackComplete||fault.undo.empty()||ReadNative(slot)->files.at(L"CMNDAT.BIN")!=Hash(bCommon)||
       ReadCatalog(catDir)->parsed!=current.Serialize()||!(*ReadNative(other)==*unaffected))return 11;
    const auto result=Apply(*plan,[]{return true;});
    if(!result.ok||result.undo.empty()||ReadNative(slot)->files.at(L"CMNDAT.BIN")!=Hash(aCommon)||
       ReadNative(slot)->files.at(L"steam_autocloud.vdf")!=Hash(cloud)||!(*ReadNative(other)==*unaffected))return 12;
    auto after=ReadCatalog(catDir);
    if(!after||after->parsed.at("slots").size()!=2||after->parsed.at("slots").at(0)!=current.Serialize().at("slots").at(1)||
       after->parsed.at("slots").at(1)!=archive.Serialize().at("slots").at(0))return 13;
    const auto undoPlan=Inspect(result.undo,mods,sd);if(!undoPlan)return 14;
    const auto undone=Apply(*undoPlan,[]{return true;});
    if(!undone.ok||ReadNative(slot)->files.at(L"CMNDAT.BIN")!=Hash(bCommon)||!(*ReadNative(other)==*unaffected)||
       ReadCatalog(catDir)->parsed.at("slots").at(0)!=current.Serialize().at("slots").at(1)||
       ReadCatalog(catDir)->parsed.at("slots").at(1)!=current.Serialize().at("slots").at(0))return 15;
    // A deleted/missing slot can be restored, and Undo returns it to absent.
    const auto deleted=sd/L"synthetic-deleted-B00";
    if(!Move(slot,deleted))return 18;
    const auto missingPlan=Inspect(backup,mods,sd);
    if(!missingPlan||missingPlan->current.present)return 18;
    const auto recovered=Apply(*missingPlan,[]{return true;});
    if(!recovered.ok||!ReadNative(slot)->present||ReadNative(slot)->files.at(L"CMNDAT.BIN")!=Hash(aCommon))return 19;
    const auto deletedUndo=Inspect(recovered.undo,mods,sd);
    if(!deletedUndo||deletedUndo->payload.native.present)return 19;
    if(!Apply(*deletedUndo,[]{return true;}).ok||ReadNative(slot)->present||!(*ReadNative(other)==*unaffected))return 19;
    // Wrong account / changed snapshot are refused before any writes.
    const auto wrong=work/L"foreign"/L"SD";std::filesystem::create_directories(wrong);
    if(Inspect(backup,mods,wrong))return 16;
    if(!ReplaceTestFile(backup/L"native"/L"STGDAT01.BIN",bStage)||Inspect(backup,mods,sd))return 17;
    std::puts("PASS: offline restore, verified undo, injected failure rollback, unrelated slot/catalog preservation, wrong account and tampered backup refusal.");
    return 0;
}
