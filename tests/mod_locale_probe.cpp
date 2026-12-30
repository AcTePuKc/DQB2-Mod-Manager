#include "../src/mod_locale.h"
#include <cassert>
#include <cstring>
#include <fstream>
#include <cstdio>
namespace { const char* active="en"; }
namespace ArchiveTrace { const char* EffectiveLocale(){return active;} }
int main(int argc,char** argv){
 assert(argc==2);const std::filesystem::path root=argv[1];assert(std::filesystem::create_directory(root));
 const auto write=[&](const char* file,const char* body){std::ofstream out(root/file,std::ios::binary);out<<body;assert(out.good());};
 write("example.en.json",R"({"label":"English","other":"English fallback"})");
 write("example.bg.json",R"({"label":"Bulgarian"})");
 write("example.tr.json",R"({"label":"Turkish"})");
 write("example.pt-br.json",R"({"label":"Portuguese"})");
 write("example.bad..json",R"({"label":"Invalid"})");
 write("wrong.fr.json",R"({"label":"Wrong mod"})");
 write("example.fr.json","not JSON");
 ModLocale::Catalog catalog;catalog.Load(root,"example");
 for(const auto* code:{"en","bg","tr","pt-br","fr","bad."}){
  active=code;const char* expected=std::strcmp(code,"bg")==0?"Bulgarian":std::strcmp(code,"tr")==0?"Turkish":std::strcmp(code,"pt-br")==0?"Portuguese":"English";
  assert(std::strcmp(catalog.Tr("label","built-in"),expected)==0);
  assert(std::strcmp(catalog.Tr("other","built-in"),"English fallback")==0);
  assert(std::strcmp(catalog.Tr("unknown","built-in"),"built-in")==0);
 }
 std::puts("PASS: generic language catalogs, mod identity, malformed locale refusal, English fallback");
}
