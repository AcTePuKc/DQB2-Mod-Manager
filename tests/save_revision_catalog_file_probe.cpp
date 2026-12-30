#include "../src/save_revision_catalog_file.h"
#include <cassert>
#include <cstdio>
#include <fstream>
using namespace SaveRevision;
int main(int argc,char** argv){
    assert(argc==2);
    auto dir=std::filesystem::absolute(argv[1]);
    assert(!std::filesystem::exists(dir));std::filesystem::create_directories(dir);
    Scope scope{std::string(64,'a'),2};Binding b{123,1,2};
    Fingerprint f{Type::Manual,2,std::string(64,'1'),std::string(64,'2'),251000,5210000};
    Result r{Signal::Candidate,Type::Manual,b,2,f.commonBytes,f.stageBytes,100,200};
    Json payload={{"life_sim",{{"births",2}}},{"quests",{{"completed",3}}}};
    {
        CatalogFile file(dir);assert(file.Locked());
        CatalogFile other(dir);assert(!other.Locked());
        auto c=file.Load();assert(c);
        assert(c->BeginFresh(scope,b,std::string(32,'a')));
        assert(c->RecordVerified(r,f,payload));
        assert(file.Publish(*c));
    }
    {
        CatalogFile file(dir);auto c=file.Load();assert(c);
        assert(c->OpenVerified(scope,{123,2,2},f)==payload);
        assert(c->BeginFresh(scope,{123,3,2},std::string(32,'b')));
        assert(file.Publish(*c));
    }
    {
        CatalogFile file(dir);auto c=file.Load();assert(c);
        assert(!c->OpenVerified(scope,{123,4,2},f)); // archived generation cannot bind
        // A noncooperating external writer invalidates the publication base.
        std::ofstream(dir/"catalog.json",std::ios::binary|std::ios::trunc)<<"broken";
        assert(!file.Publish(*c));assert(!file.Load());
        assert(!file.Publish(Catalog{})); // never recreate corrupt storage silently
    }
    {
        std::ofstream(dir/"catalog.json",std::ios::binary|std::ios::trunc)<<"{\"schema\":1,\"schema\":1,\"slots\":[]}";
        CatalogFile file(dir);assert(!file.Load());assert(!file.Publish(Catalog{})); // duplicate keys
    }
    std::puts("PASS: durable catalog roundtrip, immutable old generation, cooperative lock, changed/corrupt/duplicate-key state refused");
}
