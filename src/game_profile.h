#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <bcrypt.h>
#include <array>
#include <cstring>
#include <cwchar>
#pragma comment(lib,"bcrypt.lib")

// Fail closed on any different executable. Hash the actual loaded module's
// local executable file, never a guessed game directory; no paths are logged.
namespace GameProfile {
inline bool VerifyEuFile(const wchar_t* file){
    if(!file)return false;
    HANDLE h=CreateFileW(file,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    if(h==INVALID_HANDLE_VALUE)return false;
    BY_HANDLE_FILE_INFORMATION pre{},post{};
    LARGE_INTEGER size{};
    const bool identity=GetFileInformationByHandle(h,&pre)&&
        !(pre.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))&&
        GetFileSizeEx(h,&size)&&size.QuadPart==21840376;
    bool ok=false;BCRYPT_ALG_HANDLE alg=nullptr;BCRYPT_HASH_HANDLE hash=nullptr;
    if(identity&&BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0){
        DWORD objLen=0,got=0;
        if(BCryptGetProperty(alg,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&objLen),sizeof(objLen),&got,0)>=0&&objLen&&objLen<=65536){
            std::array<unsigned char,65536> object{},buffer{};
            if(BCryptCreateHash(alg,&hash,object.data(),objLen,nullptr,0,0)>=0){
                ULONGLONG total=0;bool good=true;
                for(;;){
                    DWORD bytes=0;
                    if(!ReadFile(h,buffer.data(),static_cast<DWORD>(buffer.size()),&bytes,nullptr)){good=false;break;}
                    if(!bytes)break;
                    total+=bytes;
                    if(total>static_cast<ULONGLONG>(size.QuadPart)||BCryptHashData(hash,buffer.data(),bytes,0)<0){good=false;break;}
                }
                unsigned char digest[32]{};
                const unsigned char expected[32]={0x7d,0x49,0x52,0xa7,0xe0,0x20,0xe2,0x06,0x83,0x6b,0x4a,0x52,0xe3,0x10,0x73,0xdd,0xf4,0x48,0x0a,0xb7,0x95,0x1a,0xc8,0x0b,0xd6,0x31,0x6d,0x5f,0xfe,0xa0,0x6d,0x33};
                ok=good&&total==static_cast<ULONGLONG>(size.QuadPart)&&
                    BCryptFinishHash(hash,digest,sizeof(digest),0)>=0&&std::memcmp(digest,expected,sizeof(digest))==0&&
                    GetFileInformationByHandle(h,&post)&&
                    post.dwVolumeSerialNumber==pre.dwVolumeSerialNumber&&post.nFileIndexHigh==pre.nFileIndexHigh&&
                    post.nFileIndexLow==pre.nFileIndexLow&&CompareFileTime(&post.ftLastWriteTime,&pre.ftLastWriteTime)==0;
                BCryptDestroyHash(hash);
            }
        }
        BCryptCloseAlgorithmProvider(alg,0);
    }
    CloseHandle(h);return ok;
}
inline bool ExactEu(){
    static const bool verified=[](){
        wchar_t file[32768]{};const DWORD n=GetModuleFileNameW(nullptr,file,32768);
        if(!n||n>=32768)return false;
        const wchar_t* leaf=wcsrchr(file,L'\\');
        return leaf&&_wcsicmp(leaf+1,L"DQB2_EU.exe")==0&&VerifyEuFile(file);
    }();
    return verified;
}
}
