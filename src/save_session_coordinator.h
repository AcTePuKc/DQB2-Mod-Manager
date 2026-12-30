#pragma once
#include "save_load_identity.h"
#include <thread>
#include <utility>
#include <atomic>

// Owner-thread, fail-closed transaction coordinator. No native game I/O.
// A runtime adapter must establish the verified load, early preparation,
// nested successful task submission, complete file boundary and exact
// native fingerprint independently. Preparation alone never publishes data.
namespace SaveRevision {
class SessionCoordinator {
    enum class Phase { Idle, Preparing, Submitted, Accepted, Writing };
    struct Pending {
        std::uint64_t serial=0, started=0, submitted=0, writeStart=0;
        Type type=Type::Manual;
        Json snapshot;
        Phase phase=Phase::Idle;
    };
    Catalog catalog_;
    std::optional<VerifiedLoad> world_;
    std::optional<Pending> pending_;
    const std::thread::id owner_=std::this_thread::get_id();
    std::atomic<bool> foreign_{false};
    bool poisoned_=true;
    static constexpr std::uint64_t LimitMs=30000;

    bool Owner()const{return owner_==std::this_thread::get_id();}
    static bool Same(const Binding& a,const Binding& b){
        return a.privateRoot==b.privateRoot&&a.worldEpoch==b.worldEpoch&&a.slot==b.slot;
    }
    static bool ValidWorld(const VerifiedLoad& w){
        return w.load.signal==Signal::Candidate&&w.load.binding.Known()&&w.scope.Valid()&&
            w.scope.slot==w.load.binding.slot&&w.fingerprint.Valid()&&
            w.load.type==w.fingerprint.type&&w.load.stage==w.fingerprint.stage&&
            w.load.commonBytes==w.fingerprint.commonBytes&&w.load.stageBytes==w.fingerprint.stageBytes;
    }
    bool Fail(){if(!Owner()){foreign_.store(true,std::memory_order_release);return false;}poisoned_=true;pending_.reset();return false;}
    bool Current(std::uint64_t tick) const{
        return Owner()&&!foreign_.load(std::memory_order_acquire)&&!poisoned_&&world_&&pending_&&tick>=pending_->started&&tick-pending_->started<=LimitMs;
    }
public:
    explicit SessionCoordinator(Catalog catalog):catalog_(std::move(catalog)){}
    // Must be called on the owner thread, after native world entry.
    std::optional<Json> Open(const VerifiedLoad& w){
        if(!Owner()){Fail();return {};}EndWorld();
        if(!ValidWorld(w))return {};
        auto snapshot=catalog_.OpenVerified(w.scope,w.load.binding,w.fingerprint);
        if(!snapshot)return {};
        world_=w;poisoned_=false;return snapshot;
    }
    // Explicitly approved fresh lineage for a verified selected world only.
    // Publish the exact empty/default baseline *before* permitting activation.
    template<class Publish>
    bool BeginFresh(const VerifiedLoad& w,const std::string& lineage,const Json& baseline,Publish&& publish){
        if(!Owner()){Fail();return {};}EndWorld();
        if(!ValidWorld(w))return false;
        try{
            auto proposedCatalog=catalog_;
            if(!proposedCatalog.BeginFresh(w.scope,w.load.binding,lineage)||
               !proposedCatalog.SeedVerifiedBaseline(w.scope,w.load.binding,w.fingerprint,baseline)||!publish(proposedCatalog))return false;
            catalog_=std::move(proposedCatalog);world_=w;poisoned_=false;return true;
        }catch(...){return false;}
    }
    void EndWorld(){if(!Owner()){Fail();return;}pending_.reset();world_.reset();catalog_.EndWorld();poisoned_=true;foreign_.store(false,std::memory_order_release);}
    bool Busy()const{return Owner()&&pending_.has_value();}
    bool Ready()const{return Owner()&&!foreign_.load(std::memory_order_acquire)&&!poisoned_&&world_&&catalog_.Bound();}
    bool Invalidate(){return Fail();}
    // Captures on the proven native owner before serializer preparation.
    // The callback owns validation of every active mod's immutable snapshot.
    template<class Capture>
    bool Prepare(std::uint64_t serial,Type type,int slot,std::uint64_t tick,Capture&& capture){
        if(!Ready()||pending_||!serial||!tick||slot!=world_->scope.slot)return Fail();
        try{
            Json state;
            if(!capture(state)||!state.is_object()||state.dump().size()>16u*1024u*1024u)return Fail();
            pending_=Pending{serial,tick,0,0,type,std::move(state),Phase::Preparing};return true;
        }catch(...){return Fail();}
    }
    // The native preparation argument is not a physical save slot. Capture
    // against the already verified world, and require the subsequent actual
    // write boundary to match that same root, epoch, slot and kind.
    template<class Capture>
    bool PrepareBound(std::uint64_t serial,Type type,std::uint64_t tick,Capture&& capture){
        if(!Owner()||!world_)return Fail();
        return Prepare(serial,type,world_->scope.slot,tick,std::forward<Capture>(capture));
    }
    // A failed preparation which never submitted discards only that attempt.
    // Any inconsistent success/failure ordering poisons the world binding.
    bool Submit(std::uint64_t parent,std::uint64_t tick,bool success){
        if(!Current(tick)||pending_->phase!=Phase::Preparing||parent!=pending_->serial||!success)return Fail();
        pending_->submitted=tick;pending_->phase=Phase::Submitted;return true;
    }
    bool Prepared(std::uint64_t serial,std::uint64_t tick,bool success){
        if(!Current(tick)||serial!=pending_->serial)return Fail();
        if(!success&&pending_->phase==Phase::Preparing){pending_.reset();return true;}
        if(!success||pending_->phase!=Phase::Submitted||tick<pending_->submitted)return Fail();
        pending_->phase=Phase::Accepted;return true;
    }
    bool WriteStarted(const Result& r){
        if(!Current(r.startTick)||pending_->phase!=Phase::Accepted||r.signal!=Signal::Started||
           !Same(r.binding,world_->load.binding)||r.type!=pending_->type||r.startTick<pending_->submitted)return Fail();
        pending_->writeStart=r.startTick;pending_->phase=Phase::Writing;return true;
    }
    template<class Publish>
    bool Complete(const Result& r,const Fingerprint& disk,Publish&& publish){
        if(!Current(r.endTick)||pending_->phase!=Phase::Writing||r.signal!=Signal::Candidate||
           !Same(r.binding,world_->load.binding)||r.type!=pending_->type||r.startTick!=pending_->writeStart)return Fail();
        try{
            auto proposedCatalog=catalog_;
            if(!proposedCatalog.RecordVerified(r,disk,pending_->snapshot)||!publish(proposedCatalog))return Fail();
            catalog_=std::move(proposedCatalog);pending_.reset();return true;
        }catch(...){return Fail();}
    }
    bool Expire(std::uint64_t tick){
        if(!Owner())return Fail();
        if(pending_&&!Current(tick))return Fail();
        return Ready();
    }
};
}
