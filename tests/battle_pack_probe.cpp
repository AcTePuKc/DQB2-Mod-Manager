#include "../src/localization_pack.h"
#include <cassert>
#include <fstream>
#include <cstdio>
using namespace LocalizationPack;
static void Write(const Path& p,const std::string& value){
    std::ofstream f(p,std::ios::binary);f.write(value.data(),static_cast<std::streamsize>(value.size()));assert(f.good());
}
int main(int argc,char** argv){
    assert(argc==3);
    const Path root=std::filesystem::absolute(argv[1]),dir=root/"battle-test";
    assert(std::filesystem::create_directories(dir));
    Write(dir/"LINKDATA_PATCH.IDX","i");Write(dir/"LINKDATA_PATCH.BIN","b");
    auto manifest=Json{{"schema",3},{"type","language"},{"id","battle-test"},{"locale","xx"},{"name","Synthetic language"},
        {"version","1"},{"profile","steam-eu-1-7-3d"},{"restart_required",true},
        {"idx",{{"size",1},{"sha256",std::string(64,'a')}}},{"bin",{{"size",1},{"sha256",std::string(64,'b')}}},
        {"room_labels",Json::parse(std::ifstream(argv[2]))},
        {"battle_banner",{{"size",BattleTextureData::Bytes},{"sha256",std::string(64,'c')}}}};
    manifest["room_labels"]["field_gender"]="F";
    auto save=[&](const Json& j){Write(dir/"manifest.json",j.dump());return Parse(dir);};
    assert(!save(manifest)); // Missing asset.
    Write(dir/BattleTextureData::Filename,"too short");assert(!Parse(dir));
    Write(dir/BattleTextureData::Filename,std::string(BattleTextureData::Bytes,'z'));
    auto p=save(manifest);assert(p&&p->battleSha==std::string(64,'c')&&p->rooms&&p->rooms->fieldGender==1);
    auto packs=Discover(root);assert(packs.size()==1&&Selected(root,packs).empty());
    assert(Select(root,&*p)&&Selected(root,packs)==p->id);
    auto changed=manifest;changed["battle_banner"]["sha256"]=std::string(64,'d');
    auto q=save(changed);assert(q&&q->manifestSha!=p->manifestSha&&Selected(root,{*q}).empty()&&!Select(root,&*p));
    for(const auto& invalid : {Json("bad"),Json{{"size",1},{"sha256",std::string(64,'c')}},
            Json{{"size",BattleTextureData::Bytes},{"sha256","bad"}},
            Json{{"size",BattleTextureData::Bytes},{"sha256",std::string(64,'c')},{"path","another-file"}}}){
        changed=manifest;changed["battle_banner"]=invalid;assert(!save(changed));
    }
    changed=manifest;changed["profile"]="unknown";assert(!save(changed));
    changed=manifest;changed["schema"]=2;assert(!save(changed)); // No extra data in older schemas.
    changed.erase("battle_banner");auto old=save(changed);assert(old&&old->battleSha.empty()&&Selected(root,{*old}).empty());
    changed.erase("room_labels");changed["schema"]=1;old=save(changed);assert(old&&old->battleSha.empty());
    std::puts("PASS schema3 discovery, explicit selection, manifest binding, missing/invalid banner refusal, schema1/2 fallback");
}
