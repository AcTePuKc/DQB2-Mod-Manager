#pragma once
#include "save_session_coordinator.h"
#include "save_revision_catalog_file.h"
#include "revision_package_control.h"
#include <bcrypt.h>
#include <map>
#include <set>
#include <memory>
#pragma comment(lib,"bcrypt.lib")

// Experimental host: explicit in-world activation on an independently
// verified native save. Only mod-owned sidecar storage is ever written.
namespace SaveRevision {
class PersistentPreviewRuntime {
    struct Package {std::string version;IRevisionPackageControl* control=nullptr;};
    const std::thread::id owner_=std::this_thread::get_id();
    std::optional<VerifiedLoad> selected_;
    std::unique_ptr<CatalogFile> file_;
    std::unique_ptr<SessionCoordinator> session_;
    Json loaded_=Json::object();
    std::map<std::string,Package> armed_;
    std::set<std::string> retired_;
    bool blocked_=false;
    bool Owner()const{return owner_==std::this_thread::get_id();}
    static bool Directory(const std::filesystem::path& path){
        const auto flags=GetFileAttributesW(path.c_str());
        return flags!=INVALID_FILE_ATTRIBUTES&&(flags&FILE_ATTRIBUTE_DIRECTORY)&&!(flags&FILE_ATTRIBUTE_REPARSE_POINT);
    }
    static std::string RandomLineage(){
        unsigned char bytes[16]{};
        if(BCryptGenRandom(nullptr,bytes,sizeof(bytes),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)return {};
        std::string s(32,'0');const char* hex="0123456789abcdef";
        for(size_t i=0;i<16;++i){s[2*i]=hex[bytes[i]>>4];s[2*i+1]=hex[bytes[i]&15];}
        return s;
    }
    bool OpenStore(const std::filesystem::path& modsDir,bool allowFresh){
        if(!Owner()||!selected_||blocked_)return false;
        if(session_)return session_->Ready();
        try{
            if(!Directory(modsDir))return false;
            const auto dir=modsDir/L"revision-preview";
            if(!Directory(dir)){
                if(!allowFresh||!CreateDirectoryW(dir.c_str(),nullptr)||!Directory(dir))return false;
            }
            file_=std::make_unique<CatalogFile>(dir);
            auto catalog=file_->Load();if(!catalog){file_.reset();blocked_=true;return false;}
            session_=std::make_unique<SessionCoordinator>(std::move(*catalog));
            auto state=session_->Open(*selected_);
            if(state){loaded_=std::move(*state);return loaded_.is_object();}
            if(!allowFresh||!session_->BeginFresh(*selected_,RandomLineage(),Json::object(),[&](const Catalog& c){return file_->Publish(c);})){
                session_.reset();file_.reset();return false;
            }
            loaded_=Json::object();return true;
        }catch(...){session_.reset();file_.reset();blocked_=true;return false;}
    }
public:
    bool Bind(const VerifiedLoad& load){
        if(!Owner())return false;EndWorld();selected_=load;return true;
    }
    bool Available()const{return Owner()&&selected_.has_value()&&!blocked_&&(!session_||session_->Ready());}
    bool Busy()const{return Owner()&&session_&&session_->Busy();}
    bool Tracking()const{return Owner()&&session_!=nullptr;}
    bool Healthy()const{return Owner()&&!blocked_&&(!session_||session_->Ready());}
    bool Arm(const std::filesystem::path& modsDir,const std::string& id,const std::string& version,IRevisionPackageControl& control,bool allowFresh){
        if(!Available()||Busy()||armed_.count(id)||retired_.count(id)||!OpenStore(modsDir,allowFresh))return false;
        try{
            const Json* state=nullptr;
            if(loaded_.contains(id)){
                const auto& item=loaded_.at(id);
                if(!item.is_object()||item.size()!=2||item.at("version")!=version||!item.at("state").is_object())return false;
                state=&item.at("state");
            }else if(!allowFresh)return false;
            if(!control.Authorize(state))return false;
            try{armed_.emplace(id,Package{version,&control});}catch(...){control.Revoke();return false;}
            return true;
        }catch(...){return false;}
    }
    bool Disarm(const std::string& id){
        if(!Owner()||Busy())return false;
        auto it=armed_.find(id);if(it==armed_.end())return true;
        it->second.control->Revoke();armed_.erase(it);retired_.insert(id);return true;
    }
    void Fail(){
        if(!Owner())return;
        // A native hook can be nested in a companion callback. Never unload
        // a DLL on that call stack; defer revocation to the owner update.
        blocked_=true;if(session_)session_->Invalidate();
    }
    void DrainFailure(){
        if(!Owner()||!blocked_)return;
        for(auto& entry:armed_)entry.second.control->Revoke();
        armed_.clear();
    }
    void EndWorld(){
        if(!Owner())return;
        for(auto& entry:armed_)entry.second.control->Revoke();
        armed_.clear();retired_.clear();if(session_)session_->EndWorld();
        session_.reset();file_.reset();selected_.reset();loaded_=Json::object();blocked_=false;
    }
    bool PrepareBound(std::uint64_t serial,Type type,std::uint64_t tick){
        if(!Owner()||!session_||blocked_)return false;
        if(session_->PrepareBound(serial,type,tick,[&](Json& state){
            state=Json::object();
            for(auto& entry:armed_){
                Json value;
                // An authorized but failed activation must not produce a
                // silently incomplete snapshot.
                if(!entry.second.control->Active()||!entry.second.control->Capture(value)||!value.is_object())return false;
                state[entry.first]={{"version",entry.second.version},{"state",std::move(value)}};
            }
            return true;
        }))return true;
        Fail();return false;
    }
    bool Submit(std::uint64_t serial,std::uint64_t tick,bool result){
        if(!Owner()||!session_||blocked_)return false;
        if(session_->Submit(serial,tick,result))return true;Fail();return false;
    }
    bool Prepared(std::uint64_t serial,std::uint64_t tick,bool result){
        if(!Owner()||!session_||blocked_)return false;
        if(session_->Prepared(serial,tick,result))return true;Fail();return false;
    }
    bool Complete(const Result& boundary,const Fingerprint& fingerprint){
        if(!Owner()||!session_||blocked_)return false;
        auto started=boundary;started.signal=Signal::Started;started.endTick=0;
        if(session_->WriteStarted(started)&&session_->Complete(boundary,fingerprint,[&](const Catalog& c){return file_->Publish(c);}))return true;
        Fail();return false;
    }
    void Update(std::uint64_t tick,bool evidenceHealthy){
        if(!Owner()||!session_)return;
        if(!blocked_&&(!evidenceHealthy||!session_->Expire(tick)))Fail();
        if(!blocked_)for(auto& entry:armed_)if(!entry.second.control->Active()){Fail();break;}
        DrainFailure();
    }
};
}
