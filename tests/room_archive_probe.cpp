// Exercise the real startup guards without installing hooks or loading a game.
#define DQB2_ENABLE_ARCHIVE_TRACE
#define DQB2_ENABLE_ARCHIVE_REDIRECT
#include "../src/archive_trace.cpp"
// Unsupported-host probe must never install graphics hooks.
namespace DQB2Overlay { bool EnsureMinHookInitialized(){return false;} }
extern "C" MH_STATUS WINAPI MH_CreateHook(LPVOID,LPVOID,LPVOID*){return MH_ERROR_NOT_INITIALIZED;}
extern "C" MH_STATUS WINAPI MH_EnableHook(LPVOID){return MH_ERROR_NOT_INITIALIZED;}
extern "C" MH_STATUS WINAPI MH_RemoveHook(LPVOID){return MH_ERROR_NOT_INITIALIZED;}
#include <cassert>
#include <fstream>

int main(int argc, char **argv)
{
    using namespace ArchiveTrace;
    assert(argc == 2);
    const auto root = std::filesystem::absolute(argv[1]);
    assert(std::filesystem::create_directory(root));
    const auto idx = root / "synthetic.idx", bin = root / "synthetic.bin";
    std::ofstream(idx) << "i";
    std::ofstream(bin) << "b";
    const char *idxSha = "de7d1b721a1e0632b7cf04edf5032c8ecffa9f9a08492152b926f1a5a7e765d7";
    const char *binSha = "3e23e8160039594a33894f6564e1b1348bbd7a0088d42c4acb73eeaed59c009d";
    assert(OpenPinned(bin.wstring(), idxSha, 1) == INVALID_HANDLE_VALUE);
    assert(OpenPinned(idx.wstring(), idxSha, 2) == INVALID_HANDLE_VALUE);
    pinIdx = OpenPinned(idx.wstring(), idxSha, 1);
    pinBin = OpenPinned(bin.wstring(), binSha, 1);
    assert(pinIdx != INVALID_HANDLE_VALUE && pinBin != INVALID_HANDLE_VALUE);
    // Pinned handles must deny a competing writer.
    HANDLE h = CreateFileW(bin.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    assert(h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION);
    decision = Decision::Redirect;
    activePack = "synthetic";
    const char *initial = startupDetail.load();
    activeMask.store(3);
    ServiceRooms(false); // Legacy session
    assert(startupDetail.load() == initial);
    startupRooms.emplace();
    for (unsigned opened : {0u, 1u, 2u})
    {
        activeMask.store(opened);
        ServiceRooms(false);
        assert(startupDetail.load() == initial);
    }
    // Even both pins and a complete mask must not authorize this test executable.
    assert(!GameProfile::ExactEu());
    activeMask.store(3);
    ServiceRooms(false);
    assert(strstr(startupDetail.load(), "refused"));
    ServiceRooms(true);
    ClosePin(pinIdx);
    ClosePin(pinBin);
    assert(std::filesystem::file_size(idx) == 1 && std::filesystem::file_size(bin) == 1);
    puts("PASS: archive digest, size, write denial, inactive schema, partial opens and unsupported host refusal");
}
