#include "../src/local_json_store.h"
#include <cassert>
#include <fstream>
#include <cstdio>
int main(int argc,char** argv){
    using namespace LocalJsonStore;assert(argc==2);
    const auto dir=std::filesystem::absolute(argv[1]);std::filesystem::create_directories(dir);
    const auto file=dir/"mod_config.json",backup=dir/"mod_config.json.bak",other=dir/"unrelated.json";
    const auto fixedTemp=dir/"mod_config.json.tmp";
    assert(!std::filesystem::exists(file)&&!std::filesystem::exists(backup));
    Json j;bool recovered=false;
    {std::ofstream f(fixedTemp);f<<"untouched";}
    assert(WriteAtomic(file,R"({"value":1})"));assert(WriteAtomic(file,R"({"value":2})"));
    assert(ReadWithBackup(file,j,&recovered)&&j["value"]==2&&!recovered);
    {std::ofstream f(file,std::ios::trunc);f<<"corrupt";}
    assert(ReadWithBackup(file,j,&recovered)&&j["value"]==1&&recovered);
    assert(WriteAtomic(file,R"({"value":3})"));
    std::string before;assert(Read(backup,before)==ReadState::Valid&&Json::parse(before)["value"]==1);
    assert(!WriteAtomic(file,"invalid"));assert(ReadWithBackup(file,j)&&j["value"]==3);
    {std::ifstream f(fixedTemp);std::string text;f>>text;assert(text=="untouched");}
    {std::ofstream f(other);f<<R"({"external":9})";}
    assert(DeleteFileW(backup.c_str())&&CreateHardLinkW(backup.c_str(),other.c_str(),nullptr));
    assert(!WriteAtomic(file,R"({"value":4})"));
    {std::ifstream f(other);auto x=Json::parse(f);assert(x["external"]==9);}
    assert(ReadWithBackup(file,j)&&j["value"]==3);
    assert(!WriteAtomic(Path(L"relative.json"),R"({"value":1})"));
    std::puts("PASS: atomic configuration, valid backup preservation, malformed refusal, preexisting temp and hardlink protection");
}
