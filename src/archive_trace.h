#pragma once
#include "save_load_identity.h"
#include <vector>
namespace SaveRevision {
struct VerifiedWrite { Result boundary;Scope scope;Fingerprint fingerprint; };
}
namespace ArchiveTrace {
// Optional diagnostic only. Never run from DllMain or change file paths.
void Start();
void ServiceRooms(bool shutdown);
void Mark(const char* phase);
void Flush();
// Owner-thread world update; result contains private digests, never log them.
// This only verifies a load, it cannot authorize a native save or activate mods.
std::optional<SaveRevision::VerifiedLoad> ObserveSaveWorld(bool inGame,int island);
// Single-use verified result; raw digests/paths are never logged.
std::optional<SaveRevision::VerifiedWrite> TakeVerifiedWrite();
// Current world write observer has not lost or rejected native evidence.
bool WriteEvidenceHealthy();
// Local-only snapshot of the verified native slot and prior private catalog.
bool BackupVerifiedWorld(const std::wstring& modsDir);
// A startup-only package is not a live plugin. Expose requested and actual
// state independently; only the next launch can apply a requested change.
struct LocalizationStatus {
    std::string id,name,version,locale;
    bool available=false;
    bool supported=false;
    bool requested=false;
    bool active=false;
    const char* startupDetail=nullptr;
};
std::vector<LocalizationStatus> GetLocalizationStatuses();
const char* EffectiveLocale();
bool SetLocalizationRequested(const std::string& id,bool enabled);
}
