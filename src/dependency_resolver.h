#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>
namespace ModResolution {
enum class Phase { Startup=0, Runtime=1 };
struct Requirement {std::string id,minVersion,maxVersionExclusive;};
struct Mod {
 std::string id,version;
 Phase phase=Phase::Runtime;
 bool requested=true;
 bool legacy=false;
 int priority=0; // lower means earlier, only between dependency-ready nodes
 std::vector<Requirement> requires,optional;
 std::vector<std::string> before,after,conflicts;
};
enum class Reason { InvalidId, InvalidVersion, DuplicateId, Missing, Disabled, VersionMismatch, PhaseInversion, Conflict, Cycle, BlockedDependency, InvalidConstraint, ActivationFailed };
struct Block { Reason code; std::string related; };
struct Result {std::vector<std::string> order;std::map<std::string,Block> blocked;std::set<std::string> disabled;};
// Pure deterministic planner. No DLL discovery, callbacks, file or game access.
// Version constraints accept numeric dotted versions (1, 1.2, 1.2.3), lower
// bound inclusive and upper bound exclusive. Unsupported syntax is rejected.
Result Resolve(const std::vector<Mod>& mods);
const char* ReasonName(Reason reason);
}
