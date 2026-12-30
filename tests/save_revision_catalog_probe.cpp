#include "../src/save_revision_catalog.h"
#include <cassert>
#include <cstdio>
using namespace SaveRevision;
std::string hex(char c,size_t n=64){return std::string(n,c);}
Result complete(const Binding& b,const Fingerprint& f){
    return {Signal::Candidate,f.type,b,f.stage,f.commonBytes,f.stageBytes,100,200};
}
int main(){
    Catalog c;Scope slot{hex('a'),2},other{hex('a'),1},account{hex('b'),2};
    Binding b{123,10,2},b2{123,11,2},b3{123,12,2},bOther{123,12,1},bAccount{124,12,2};
    Fingerprint manual{Type::Manual,2,hex('1'),hex('2'),251000,5210000};
    Fingerprint autoSave{Type::Auto,-1,hex('3'),hex('4'),250000,5200000};
    Fingerprint newer{Type::Manual,2,hex('5'),hex('6'),251655,5235683};
    Json v1={{"life_sim",{{"births",1}}},{"quests",{{"completed",2}}}};
    Json v2={{"life_sim",{{"births",2}}},{"quests",{{"completed",3}}}};
    assert(!c.OpenVerified(slot,b,manual)&&!c.Bound());
    assert(!c.RecordVerified(complete(b,manual),manual,v1));
    assert(c.BeginFresh(slot,b,hex('1',32)));
    assert(c.RecordVerified(complete(b,manual),manual,v1));
    assert(c.RecordVerified(complete(b,manual),manual,v1)); // idempotent
    assert(!c.RecordVerified(complete(b,manual),manual,v2)); // immutable
    assert(c.RecordVerified(complete(b,autoSave),autoSave,v2));
    auto mismatch=complete(b,newer);mismatch.stageBytes++;
    assert(!c.RecordVerified(mismatch,newer,v2));
    assert(!c.RecordVerified(complete(b2,newer),newer,v2)); // stale epoch
    assert(c.RecordVerified(complete(b,newer),newer,v2));
    auto restored=Catalog::Parse(Json::parse(c.Serialize().dump()));
    assert(!restored.Bound());
    assert(restored.OpenVerified(slot,b2,autoSave)==v2); // auto resume
    assert(restored.OpenVerified(slot,b3,manual)==v1); // rollback exact revision
    assert(!restored.RecordVerified(complete(b2,newer),newer,v2));
    assert(!restored.OpenVerified(other,bOther,manual)); // copied slot not adopted
    assert(!restored.OpenVerified(account,bAccount,manual)); // other root isolated
    assert(!restored.Bound());
    auto unknown=manual;unknown.stageSha=hex('7');
    assert(!restored.OpenVerified(slot,b3,unknown));
    assert(restored.BeginFresh(slot,b3,hex('2',32))); // delete/recreate or chosen fresh
    assert(!restored.OpenVerified(slot,b3,manual)); // old lineage not adopted, even byte-identical
    assert(!restored.BeginFresh(slot,b3,hex('1',32))); // no reuse of old lineage ID
    assert(restored.BeginFresh(slot,b3,hex('3',32)));
    assert(restored.RecordVerified(complete(b3,manual),manual,Json::object()));
    auto archived=Catalog::Parse(Json::parse(restored.Serialize().dump()));
    assert(archived.OpenVerified(slot,b3,manual)==Json::object());
    assert(!archived.OpenVerified(slot,b3,autoSave)); // old auto remains archived
    auto bad=archived.Serialize();bad["slots"][0]["active"]=hex('f',32);
    bool threw=false;try{Catalog::Parse(bad);}catch(...){threw=true;}assert(threw);
    bad=archived.Serialize();bad["slots"].push_back(bad["slots"][0]);
    threw=false;try{Catalog::Parse(bad);}catch(...){threw=true;}assert(threw);
    bad=archived.Serialize();bad["slots"][0]["history"][0]["revisions"][0]["fingerprint"]["common_sha256"]="bad";
    threw=false;try{Catalog::Parse(bad);}catch(...){threw=true;}assert(threw);
    bad=archived.Serialize();bad["slots"][0]["slot"]=4294967298ull;
    threw=false;try{Catalog::Parse(bad);}catch(...){threw=true;}assert(threw);
    bad=archived.Serialize();bad["slots"][0]["history"][0]["revisions"][0]["fingerprint"]["stage"]=4294967298ull;
    threw=false;try{Catalog::Parse(bad);}catch(...){threw=true;}assert(threw);
    std::puts("PASS: immutable sidecar revisions, manual/auto isolation, save rollback, copied slots, root isolation, new lineage and strict catalog load");
}
