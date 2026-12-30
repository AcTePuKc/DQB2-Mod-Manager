#include "../src/game_profile.h"
#include <cassert>
#include <filesystem>
#include <cstdio>
int wmain(int argc,wchar_t** argv){
    assert(argc==2||argc==3);
    const auto synthetic=std::filesystem::absolute(argv[1]);
    assert(!std::filesystem::exists(synthetic));
    HANDLE h=CreateFileW(synthetic.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    assert(h!=INVALID_HANDLE_VALUE);
    LARGE_INTEGER size{};size.QuadPart=21840376;
    assert(SetFilePointerEx(h,size,nullptr,FILE_BEGIN)&&SetEndOfFile(h)&&CloseHandle(h));
    assert(!GameProfile::VerifyEuFile(synthetic.c_str()));
    assert(!GameProfile::ExactEu()); // test executable, not the game
    if(argc==3)assert(GameProfile::VerifyEuFile(argv[2])); // authorized read-only stock file
    std::puts("PASS: correct size alone cannot authorize a native memory profile");
}
