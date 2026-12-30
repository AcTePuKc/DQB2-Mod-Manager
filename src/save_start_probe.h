#pragma once
#include "archive_trace.h"
#include <string>
class IDQB2Mod;
// Development-only candidate trace. No gameplay state or save files read.
namespace SaveStartProbe {
void Install();
void Flush();
// Diagnostic in-memory end-to-end session; no persistent mods or native writes.
void BindShadow(const SaveRevision::VerifiedLoad& load);
void FinishShadow(const std::optional<SaveRevision::VerifiedWrite>& write,bool inGame);
bool PersistentAvailable();
bool PersistentHealthy();
bool PersistentBusy();
bool AuthorizePersistent(IDQB2Mod& mod,const std::wstring& modsDir,bool allowFresh);
bool DisarmPersistent(const std::string& id);
}
