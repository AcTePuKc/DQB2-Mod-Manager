#pragma once
#include "revision_state_interface.h"
// Private loader-side interface exposed only by known same-SDK companions.
// Binding is explicit and single-use. It does not enable or tick a mod.
class IRevisionPackageControl {
public:
    virtual ~IRevisionPackageControl()=default;
    virtual bool Authorize(const nlohmann::json* snapshot)=0;
    virtual void Revoke()=0;
    virtual bool Active() const=0;
    virtual bool Capture(nlohmann::json& snapshot) const=0;
};
inline IRevisionPackageControl* RevisionPackageControl(IDQB2Mod* mod){
    return mod?static_cast<IRevisionPackageControl*>(mod->QueryInterface("save.package-control.v1")):nullptr;
}
