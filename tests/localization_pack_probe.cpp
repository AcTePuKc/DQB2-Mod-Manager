#include "../src/localization_pack.h"
#include <cassert>
#include <fstream>
#include <cstdio>
using namespace LocalizationPack;
static void file(const Path& p,const std::string& bytes){std::ofstream f(p,std::ios::binary);f<<bytes;assert(f.good());}
static Json manifest(const std::string& id,const std::string& locale){
 return {{"schema",1},{"type","language"},{"id",id},{"locale",locale},{"name","Test language"},{"version","1.0"},{"profile","steam-eu-1-7-3d"},{"restart_required",true},
         {"idx",{{"size",std::uint64_t{4}},{"sha256",std::string(64,'a')}}},{"bin",{{"size",std::uint64_t{5}},{"sha256",std::string(64,'b')}}}};
}
static void pack(const Path& root,const std::string& id,const std::string& lang){
 auto dir=root/id;assert(std::filesystem::create_directory(dir));
 file(dir/"manifest.json",manifest(id,lang).dump());file(dir/"LINKDATA_PATCH.IDX","1234");file(dir/"LINKDATA_PATCH.BIN","12345");
}
int main(int argc,char** argv){
 assert(argc==2);const auto root=std::filesystem::absolute(argv[1]);assert(std::filesystem::create_directory(root));
 pack(root,"turkish-test","tr");pack(root,"other-test","pt-br");
 file(root/"turkish-test"/"enabled",""); // packaging cannot activate itself
 auto packs=Discover(root);assert(packs.size()==2&&Selected(root,packs).empty());
 const auto* tr=&packs[1];assert(tr->id=="turkish-test");
 assert(Select(root,tr)&&Selected(root,packs)=="turkish-test");
 assert(Select(root,&packs[0])&&Selected(root,packs)=="other-test");
 assert(Select(root,nullptr)&&Selected(root,packs).empty());
 assert(Select(root,tr));
 auto modified=manifest("turkish-test","tr");modified["version"]="2.0";file(root/"turkish-test"/"manifest.json",modified.dump());
 auto fresh=Discover(root);assert(fresh.size()==2&&Selected(root,fresh).empty()&&!Select(root,tr));
 modified["id"]="../escape";file(root/"turkish-test"/"manifest.json",modified.dump());assert(Discover(root).size()==1);
 modified=manifest("turkish-test","tr");file(root/"turkish-test"/"manifest.json",modified.dump());file(root/"turkish-test"/"LINKDATA_PATCH.BIN","shorter");assert(Discover(root).size()==1);
 file(root/"selection.json",R"({"schema":1,"schema":1,"selected":null})");assert(Selected(root,packs).empty());
 std::puts("PASS: independent language manifests, no self-activation, exclusive selection, changed identity, path and size refusal");
}
