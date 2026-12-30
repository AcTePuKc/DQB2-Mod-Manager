#pragma once
// Private same-build, owner-thread interface. A revision-managed instance is
// single use: select before OnInit, prepare once, retire on disable/failure.
#include "mod_manager.h"
#include <thread>
class IRevisionState {
public:
    virtual ~IRevisionState()=default;
    virtual bool SelectRevisionMode()=0;
    // nullptr means an explicit fresh-state decision, NEVER fallback.
    virtual bool PrepareRevision(const nlohmann::json* snapshot)=0;
    virtual bool CaptureRevision(nlohmann::json& snapshot) const=0;
};
inline IRevisionState* RevisionStateInterface(IDQB2Mod* m){
    return m?static_cast<IRevisionState*>(m->QueryInterface("save.revision-state.v1")):nullptr;
}
class RevisionStateGate {
    enum class State { Initial, Selected, Legacy, Unbound, Ready, Retired };
    State state_=State::Initial;
    std::thread::id owner_{};
public:
    bool Select(){if(state_!=State::Initial)return false;state_=State::Selected;return true;}
    bool Init(){
        if(state_==State::Initial){state_=State::Legacy;return true;}
        if(state_==State::Selected){state_=State::Unbound;return true;}
        return false;
    }
    bool Managed()const{return state_!=State::Initial&&state_!=State::Legacy;}
    bool Ready()const{return state_==State::Ready&&owner_==std::this_thread::get_id();}
    bool CanRun()const{return !Managed()||Ready();}
    bool BeginPrepare(){
        if(state_!=State::Unbound)return false;
        owner_=std::this_thread::get_id();state_=State::Retired;return true;
    }
    void Prepared(){state_=State::Ready;}
    void Retire(){if(Managed())state_=State::Retired;}
};
