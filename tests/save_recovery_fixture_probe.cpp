// Optional developer-only test with an explicitly supplied private save backup.
// Copies all three supplied slot directories to a newly created disposable root.
// Never use an installed native save directory as the destination.
#include "../tools/save_recovery_apply.h"
#include <cstdio>
using namespace SaveRecovery;
int main(int argc,char** argv){
    if(argc!=3)return 1;
    const auto fixture=std::filesystem::absolute(argv[1]),work=std::filesystem::absolute(argv[2]);
    if(!Directory(fixture)||std::filesystem::exists(work)||work==fixture||
       !std::filesystem::create_directories(work))return 2;
    const auto sd=work/L"SD",mods=work/L"mods";
    if(!std::filesystem::create_directory(sd)||!std::filesystem::create_directory(mods))return 2;
    std::map<int,Native> source;
    for(int i=0;i<3;++i){
        const auto name=L"B0"+std::to_wstring(i);const auto original=ReadNative(fixture/name);
        if(!original||!original->present||!std::filesystem::create_directory(sd/name)||!CopyNative(fixture/name,*original,sd/name))return 3;
        source[i]=*original;
    }
    const auto account=RootIdentity(sd);const SaveRevision::Scope scope{account,0};
    const auto common=Read(sd/L"B00"/L"CMNDAT.BIN",MaxRecoveryFile),stage=Read(sd/L"B00"/L"STGDAT01.BIN",MaxRecoveryFile);
    if(!scope.Valid()||!common||!stage)return 4;
    const SaveRevision::Fingerprint selected{SaveRevision::Type::Manual,1,common->sha,stage->sha,common->bytes.size(),stage->bytes.size()};
    if(!Create(sd/L"B00",mods,scope,selected,[]{return true;}))return 5;
    Path backup;for(const auto& p:std::filesystem::directory_iterator(mods/L"save-backups"))if(p.path().extension().empty())backup=p.path();
    if(backup.empty()||!Move(sd/L"B00",work/L"original-coded-slot")||!std::filesystem::create_directory(sd/L"B00")||!CopyNative(fixture/L"B02",source[2],sd/L"B00"))return 6;
    const auto substituted=ReadNative(sd/L"B00");if(!substituted)return 7;
    const auto plan=Inspect(backup,mods,sd);if(!plan)return 8;
    const auto restored=Apply(*plan,[]{return true;});
    if(!restored.ok||restored.undo.empty())return 9;
    auto expected=source[0];
    if(substituted->files.count(L"steam_autocloud.vdf"))expected.files[L"steam_autocloud.vdf"]=substituted->files.at(L"steam_autocloud.vdf");else expected.files.erase(L"steam_autocloud.vdf");
    if(!(*ReadNative(sd/L"B00")==expected)||!(*ReadNative(sd/L"B01")==source[1])||!(*ReadNative(sd/L"B02")==source[2]))return 10;
    const auto undo=Inspect(restored.undo,mods,sd);
    if(!undo||!Apply(*undo,[]{return true;}).ok||!(*ReadNative(sd/L"B00")==source[2]))return 11;
    for(int i=0;i<3;++i){
        auto original=ReadNative(fixture/(L"B0"+std::to_wstring(i)));
        if(!original||!(*original==source[i]))return 12;
    }
    std::printf("PASS: %zu original-slot files restored byte-exactly; verified Undo; both untouched slots and all fixture originals unchanged.\n",source[0].files.size());
    return 0;
}
