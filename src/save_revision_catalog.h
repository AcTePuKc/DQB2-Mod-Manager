#pragma once
#include "save_revision_tracker.h"
#include "../vendor/json/json.hpp"
#include <string>
#include <vector>
#include <optional>
#include <tuple>
#include <algorithm>
#include <stdexcept>

// Standalone catalog prototype. Runtime must supply verified native load/save
// evidence, stable private account/save-root namespace, and full file digests.
// No native game files or sidecars are accessed by this class.
namespace SaveRevision {
using Json=nlohmann::json;
inline bool IsHex(const std::string& s,std::size_t n) {
    return s.size()==n&&std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});
}
struct Scope {
    std::string root; // opaque locally generated namespace; never a user path
    int slot=-1;
    bool Valid() const {return IsHex(root,64)&&slot>=0&&slot<3;}
    bool operator==(const Scope& o)const{return root==o.root&&slot==o.slot;}
};
struct Fingerprint {
    Type type=Type::Manual;
    int stage=-1;
    std::string commonSha,stageSha;
    std::uint64_t commonBytes=0,stageBytes=0;
    bool Valid() const {
        return (type==Type::Manual?(stage>=0&&stage<=99):(type==Type::Auto&&stage==-1))&&
            IsHex(commonSha,64)&&IsHex(stageSha,64)&&commonBytes>174592&&stageBytes>64;
    }
    bool operator==(const Fingerprint& o)const{
        return std::tie(type,stage,commonSha,stageSha,commonBytes,stageBytes)==
               std::tie(o.type,o.stage,o.commonSha,o.stageSha,o.commonBytes,o.stageBytes);
    }
};
class Catalog {
    struct Entry{Fingerprint fingerprint;Json state;};
    struct Lineage{std::string id;std::vector<Entry> revisions;};
    struct Slot{Scope scope;std::string active;std::vector<Lineage> history;};
    struct Session{Scope scope;std::string lineage;Binding binding;};
    std::vector<Slot> slots_;
    std::optional<Session> session_; // always ephemeral; never serialized
    static bool Same(Binding a,Binding b){return a.privateRoot==b.privateRoot&&a.worldEpoch==b.worldEpoch&&a.slot==b.slot;}
    static bool Payload(const Json& s){return s.is_object()&&s.dump().size()<=16u*1024u*1024u;}
    Slot* FindScope(const Scope& s){for(auto& x:slots_)if(x.scope==s)return &x;return nullptr;}
    static Lineage* FindLineage(Slot& s,const std::string& id){for(auto& l:s.history)if(l.id==id)return &l;return nullptr;}
    static Entry* FindEntry(Lineage& l,const Fingerprint& f){for(auto& e:l.revisions)if(e.fingerprint==f)return &e;return nullptr;}
    bool HasId(const std::string& id)const{for(auto& s:slots_)for(auto& l:s.history)if(l.id==id)return true;return false;}
    static Json Encode(const Fingerprint& f){
        return {{"type",f.type==Type::Manual?"manual":"auto"},{"stage",f.stage},{"common_sha256",f.commonSha},
                {"stage_sha256",f.stageSha},{"common_bytes",f.commonBytes},{"stage_bytes",f.stageBytes}};
    }
    static int BoundedInt(const Json& j,int lo,int hi){
        if(!j.is_number_integer())throw std::runtime_error("expected integer");
        if(j.is_number_unsigned()){
            const auto v=j.get<std::uint64_t>();
            if(hi<0||v>static_cast<std::uint64_t>(hi)||(lo>0&&v<static_cast<std::uint64_t>(lo)))throw std::runtime_error("integer out of range");
            return static_cast<int>(v);
        }
        const auto v=j.get<std::int64_t>();if(v<lo||v>hi)throw std::runtime_error("integer out of range");
        return static_cast<int>(v);
    }
    static Fingerprint Decode(const Json& j){
        if(!j.is_object()||j.size()!=6||!j.at("stage").is_number_integer()||!j.at("common_bytes").is_number_unsigned()||!j.at("stage_bytes").is_number_unsigned())throw std::runtime_error("revision schema");
        auto typ=j.at("type").get<std::string>();if(typ!="manual"&&typ!="auto")throw std::runtime_error("revision type");
        Fingerprint f{typ=="manual"?Type::Manual:Type::Auto,BoundedInt(j.at("stage"),-1,99),j.at("common_sha256").get<std::string>(),
            j.at("stage_sha256").get<std::string>(),j.at("common_bytes").get<std::uint64_t>(),j.at("stage_bytes").get<std::uint64_t>()};
        if(!f.Valid())throw std::runtime_error("invalid revision fingerprint");return f;
    }
public:
    void EndWorld(){session_.reset();}
    // ONLY after confirmed new game, or explicit start-fresh/migration choice.
    // Existing old generations are preserved but are never automatically reused.
    bool BeginFresh(const Scope& scope,Binding binding,const std::string& randomLineage) {
        EndWorld();
        if(!scope.Valid()||!binding.Known()||binding.slot!=scope.slot||!IsHex(randomLineage,32)||HasId(randomLineage))return false;
        auto* slot=FindScope(scope);
        if(!slot){slots_.push_back({scope,{}, {}});slot=&slots_.back();}
        slot->history.push_back({randomLineage,{}});slot->active=randomLineage;
        session_=Session{scope,randomLineage,binding};return true;
    }
    // Explicitly created fresh lineage only. Bind the already verified native
    // baseline without pretending a new native save happened. This cannot
    // replace or add a baseline to an existing lineage.
    bool SeedVerifiedBaseline(const Scope& scope,Binding binding,const Fingerprint& f,const Json& state){
        if(!session_||!(scope==session_->scope)||!Same(binding,session_->binding)||
           !scope.Valid()||!f.Valid()||!Payload(state))return false;
        auto* s=FindScope(scope);if(!s||s->active!=session_->lineage)return false;
        auto* l=FindLineage(*s,session_->lineage);if(!l||!l->revisions.empty())return false;
        l->revisions.push_back({f,state});return true;
    }
    // Only a verified selected native world may open a revision. A mismatching
    // or absent fingerprint leaves persistent state unbound, including copies.
    std::optional<Json> OpenVerified(const Scope& scope,Binding binding,const Fingerprint& f) {
        EndWorld();if(!scope.Valid()||!binding.Known()||binding.slot!=scope.slot||!f.Valid())return {};
        auto* s=FindScope(scope);if(!s)return {};
        auto* l=FindLineage(*s,s->active);if(!l)return {};
        auto* e=FindEntry(*l,f);if(!e)return {};
        session_=Session{scope,l->id,binding};return e->state;
    }
    bool Bound() const {return session_.has_value();}
    // The candidate and independently hashed native pair must agree exactly.
    // Caller must independently verify native file identity and capture the
    // mod snapshot at the start boundary on the correct owner thread.
    // Existing revisions are immutable (idempotent exact replay allowed).
    bool RecordVerified(const Result& candidate,const Fingerprint& native,const Json& state) {
        if(!session_||candidate.signal!=Signal::Candidate||!Same(candidate.binding,session_->binding)||!native.Valid()||
            candidate.type!=native.type||candidate.stage!=native.stage||candidate.commonBytes!=native.commonBytes||
            candidate.stageBytes!=native.stageBytes||candidate.endTick<=candidate.startTick||!Payload(state))return false;
        auto* s=FindScope(session_->scope);if(!s||s->active!=session_->lineage)return false;
        auto* l=FindLineage(*s,session_->lineage);if(!l)return false;
        if(auto* e=FindEntry(*l,native))return e->state==state;
        l->revisions.push_back({native,state});return true;
    }
    Json Serialize()const{
        Json slots=Json::array();
        for(auto& s:slots_){
            Json history=Json::array();
            for(auto& l:s.history){
                Json revisions=Json::array();
                for(auto& e:l.revisions)revisions.push_back({{"fingerprint",Encode(e.fingerprint)},{"state",e.state}});
                history.push_back({{"lineage",l.id},{"revisions",revisions}});
            }
            slots.push_back({{"root",s.scope.root},{"slot",s.scope.slot},{"active",s.active},{"history",history}});
        }
        return {{"schema",1},{"slots",slots}};
    }
    // Strict parse into a clean catalog; corrupted or duplicate records are
    // rejected as a whole. A loaded catalog never carries a bound session.
    static Catalog Parse(const Json& j){
        if(!j.is_object()||j.size()!=2||!j.at("schema").is_number_integer()||j.at("schema")!=1||!j.at("slots").is_array())throw std::runtime_error("catalog schema");
        Catalog out;
        for(auto& sj:j.at("slots")){
            if(!sj.is_object()||sj.size()!=4||!sj.at("slot").is_number_integer()||!sj.at("history").is_array())throw std::runtime_error("slot schema");
            Scope scope{sj.at("root").get<std::string>(),BoundedInt(sj.at("slot"),0,2)};
            if(!scope.Valid()||out.FindScope(scope))throw std::runtime_error("invalid or duplicate scope");
            auto active=sj.at("active").get<std::string>();if(!IsHex(active,32))throw std::runtime_error("active lineage");
            out.slots_.push_back({scope,active,{}});auto& dest=out.slots_.back();
            for(auto& lj:sj.at("history")){
                if(!lj.is_object()||lj.size()!=2||!lj.at("revisions").is_array())throw std::runtime_error("lineage schema");
                auto id=lj.at("lineage").get<std::string>();if(!IsHex(id,32)||out.HasId(id))throw std::runtime_error("lineage collision");
                dest.history.push_back({id,{}});auto& l=dest.history.back();
                for(auto& ej:lj.at("revisions")){
                    if(!ej.is_object()||ej.size()!=2||!Payload(ej.at("state")))throw std::runtime_error("invalid snapshot");
                    auto f=Decode(ej.at("fingerprint"));if(FindEntry(l,f))throw std::runtime_error("duplicate revision");
                    l.revisions.push_back({f,ej.at("state")});
                }
            }
            if(!FindLineage(dest,active))throw std::runtime_error("missing active lineage");
        }
        return out;
    }
};
} // namespace SaveRevision
