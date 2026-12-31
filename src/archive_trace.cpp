#include "archive_trace.h"
#include "logger.h"
#include "game_profile.h"
#ifdef DQB2_ENABLE_ARCHIVE_TRACE
#include "persistent_save_backup.h"
#endif
#include <Windows.h>
#include <atomic>
#include <cwchar>
#include <cstring>
#include <cstdio>
#include <bcrypt.h>
#include <vector>
#pragma comment(lib, "bcrypt.lib")
#ifdef DQB2_ENABLE_ARCHIVE_REDIRECT
#include "localization_pack.h"
#include "room_image.h"
#include "battle_texture.h"
#include <array>
#include <mutex>
#include <string>
#include <vector>
#endif

namespace ArchiveTrace {
#ifdef DQB2_ENABLE_ARCHIVE_TRACE
namespace {
using OpenFile = HANDLE(WINAPI*)(LPCWSTR,DWORD,DWORD,LPSECURITY_ATTRIBUTES,DWORD,DWORD,HANDLE);
OpenFile original = nullptr;
INIT_ONCE initOnce = INIT_ONCE_STATIC_INIT;
constexpr unsigned Capacity = 128;
struct Event {
    std::atomic<bool> ready{false};
    ULONGLONG tick=0;
    DWORD tid=0,access=0,disposition=0,result=0,share=0;
    const char* name=nullptr;
    bool open=false;
};
Event events[Capacity];
std::atomic<unsigned> next{0}; unsigned flushed=0;
std::atomic<bool> overflow{false}; bool reportedOverflow=false;
void Record(const char* name,bool open,DWORD access=0,DWORD disposition=0,DWORD result=0,DWORD share=0){
    const unsigned n=next.fetch_add(1,std::memory_order_relaxed);
    if(n>=Capacity){overflow.store(true);return;}
    Event& e=events[n];e.tick=GetTickCount64();e.tid=GetCurrentThreadId();e.name=name;e.open=open;e.access=access;e.disposition=disposition;e.result=result;e.share=share;e.ready.store(true,std::memory_order_release);
}
const char* Classify(LPCWSTR path){
    if(!path)return nullptr;
    const wchar_t* name=path;
    const wchar_t* c=path;
    size_t len=0;
    for(;len<32768 && *c;++c,++len)if(*c==L'\\'||*c==L'/')name=c+1;
    if(len==32768)return nullptr;
    if(_wcsicmp(name,L"LINKDATA.BIN")==0)return "LINKDATA.BIN";
    if(_wcsicmp(name,L"LINKDATA.IDX")==0)return "LINKDATA.IDX";
    if(_wcsicmp(name,L"LINKDATA_PATCH.BIN")==0)return "LINKDATA_PATCH.BIN";
    if(_wcsicmp(name,L"LINKDATA_PATCH.IDX")==0)return "LINKDATA_PATCH.IDX";
    return nullptr;
}
// Save I/O observation only. Never redirect or write native saves. Reopen only
// a fully observed written pair read-only to independently verify its bytes.
// Private digests are retained in memory, never logged.
// The native buffer is hashed synchronously before returning it to the caller.
struct SaveDigest { unsigned char bytes[32]{}; bool valid=false; };
SaveDigest DigestBytes(const void* data, DWORD size) {
    SaveDigest result{};
    if(!data||!size||size>256u*1024u*1024u)return result;
    BCRYPT_ALG_HANDLE alg=nullptr;BCRYPT_HASH_HANDLE hash=nullptr;
    DWORD objLen=0,got=0;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return result;
    if(BCryptGetProperty(alg,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&objLen),sizeof(objLen),&got,0)>=0&&objLen&&objLen<=65536){
        unsigned char object[65536]{};
        if(BCryptCreateHash(alg,&hash,object,objLen,nullptr,0,0)>=0){
            result.valid=BCryptHashData(hash,reinterpret_cast<PUCHAR>(const_cast<void*>(data)),size,0)>=0&&
                BCryptFinishHash(hash,result.bytes,sizeof(result.bytes),0)>=0;
            BCryptDestroyHash(hash);
        }
    }
    BCryptCloseAlgorithmProvider(alg,0);
    if(!result.valid)result=SaveDigest{};
    return result;
}
SaveDigest SafeDigestBytes(const void* data,DWORD size){
    __try{return DigestBytes(data,size);}__except(EXCEPTION_EXECUTE_HANDLER){return {};}
}
bool SameDigest(const SaveDigest& a,const SaveDigest& b){
    return a.valid&&b.valid&&std::memcmp(a.bytes,b.bytes,sizeof(a.bytes))==0;
}
struct SaveKind {int slot=-1;int kind=0;int stage=-1;};
const char* SaveLeaf(int kind){return kind==1?"CMNDAT.BIN":kind==2?"AUTOCMNDAT.BIN":kind==3?"STGDAT":kind==4?"AUTOSTGDAT.BIN":"other";}
bool Sep(wchar_t c){return c==L'\\'||c==L'/';}
SaveKind ClassifySave(LPCWSTR path){
    if(!path)return {};
    const wchar_t* end=path;size_t count=0;
    while(*end&&count++<32768)++end;
    if(count>=32768)return {};
    const wchar_t* leaf=end;while(leaf>path&&!Sep(leaf[-1]))--leaf;
    if(leaf-path<8)return {};
    const wchar_t* slot=leaf-4;
    if(!Sep(leaf[-1])||!Sep(slot[-1])||_wcsnicmp(slot,L"B0",2)!=0||slot[2]<L'0'||slot[2]>L'2')return {};
    // Only recognized SD/B0x paths, not arbitrary archives or root files.
    if(slot-path<3||_wcsnicmp(slot-3,L"SD",2)!=0||(slot-path>3&&!Sep(slot[-4])))return {};
    int kind=0;
    if(_wcsicmp(leaf,L"CMNDAT.BIN")==0)kind=1;
    else if(_wcsicmp(leaf,L"AUTOCMNDAT.BIN")==0)kind=2;
    else if(_wcsnicmp(leaf,L"STGDAT",6)==0&&wcslen(leaf)==12&&leaf[6]>=L'0'&&leaf[6]<=L'9'&&leaf[7]>=L'0'&&leaf[7]<=L'9'&&_wcsicmp(leaf+8,L".BIN")==0)kind=3;
    else if(_wcsicmp(leaf,L"AUTOSTGDAT.BIN")==0)kind=4;
    if(!kind)return {};
    return {static_cast<int>(slot[2]-L'0'),kind,kind==3?10*(leaf[6]-L'0')+leaf[7]-L'0':-1};
}
SaveKind SafeClassifySave(LPCWSTR path){__try{return ClassifySave(path);}__except(EXCEPTION_EXECUTE_HANDLER){return {};}}
using ReadFn=BOOL(WINAPI*)(HANDLE,LPVOID,DWORD,LPDWORD,LPOVERLAPPED);
using WriteFn=BOOL(WINAPI*)(HANDLE,LPCVOID,DWORD,LPDWORD,LPOVERLAPPED);
using CloseFn=BOOL(WINAPI*)(HANDLE);
using DeleteFn=BOOL(WINAPI*)(LPCWSTR);
using MoveFn=BOOL(WINAPI*)(LPCWSTR,LPCWSTR);
ReadFn originalRead=nullptr;WriteFn originalWrite=nullptr;CloseFn originalClose=nullptr;DeleteFn originalDelete=nullptr;MoveFn originalMove=nullptr;
// Save-operation call sites are diagnostic only. Keep only image-relative
// offsets belonging to the main executable; no raw pointers or paths.
struct NativeSaveStack { DWORD rva[12]{};unsigned count=0; };
NativeSaveStack CaptureNativeSaveStack(){
    NativeSaveStack result{};
    const auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if(!base)return result;
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew<=0||dos->e_lfanew>65536)return result;
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE)return result;
    void* frames[32]{};
    const USHORT count=CaptureStackBackTrace(0,32,frames,nullptr);
    for(USHORT i=0;i<count&&result.count<12;++i){
        const auto pc=reinterpret_cast<uintptr_t>(frames[i]);
        if(pc>=base&&pc-base<nt->OptionalHeader.SizeOfImage)
            result.rva[result.count++]=static_cast<DWORD>(pc-base);
    }
    return result;
}
struct WrittenProof {
    bool exact=false;
    ULONGLONG size=0;
    DWORD volume=0,indexHigh=0,indexLow=0;
    SaveDigest digest{};
};
bool SameFile(const WrittenProof& a,const WrittenProof& b){
    return a.exact&&b.exact&&a.volume==b.volume&&a.indexHigh==b.indexHigh&&a.indexLow==b.indexLow;
}
struct SaveHandle {
    HANDLE h=nullptr;SaveKind type{};DWORD access=0,disposition=0;
    ULONGLONG read=0,written=0,serial=0,fileBytes=0;
    unsigned reads=0,writes=0,uncertain=0,activeReads=0,rootOrdinal=0;
    bool zeroOffsetRead=false;
    SaveDigest digest{},rootDigest{};
    WrittenProof writeProof{};
    NativeSaveStack stack{};
};
std::atomic<ULONGLONG> nextSaveSerial{1};
struct ReadEvidence {
    LARGE_INTEGER position{},size{};BY_HANDLE_FILE_INFORMATION info{};
    bool known=false;
};
ReadEvidence ReadMetadata(HANDLE h){
    ReadEvidence r{};
    // A zero-distance FILE_CURRENT query is not a seek to another position.
    // Preserve the native caller's last error in ObserveRead.
    LARGE_INTEGER zero{};
    r.known=GetFileType(h)==FILE_TYPE_DISK&&GetFileInformationByHandle(h,&r.info)&&
        GetFileSizeEx(h,&r.size)&&r.size.QuadPart>=0&&
        SetFilePointerEx(h,zero,&r.position,FILE_CURRENT)&&r.position.QuadPart>=0;
    return r;
}
bool SameReadFile(const ReadEvidence& a,const ReadEvidence& b){
    return a.known&&b.known&&a.size.QuadPart==b.size.QuadPart&&
        a.info.dwVolumeSerialNumber==b.info.dwVolumeSerialNumber&&
        a.info.nFileIndexHigh==b.info.nFileIndexHigh&&a.info.nFileIndexLow==b.info.nFileIndexLow&&
        CompareFileTime(&a.info.ftLastWriteTime,&b.info.ftLastWriteTime)==0;
}
SRWLOCK saveLock=SRWLOCK_INIT;
SaveHandle saveHandles[64]{};
// Session-local, bounded identity evidence. No root paths or file IDs are
// emitted to logs; the ordinal is not a persistent save namespace.
constexpr unsigned MaxRootPath=4096, MaxRoots=8;
wchar_t observedRoots[MaxRoots][MaxRootPath]{};
SaveDigest RootDigest(const wchar_t* canonicalRoot){
    // Open only the directory metadata (not any save file), with permissive
    // sharing. The opaque ID binds the root to this volume/directory identity,
    // not the player name or the three slot names.
    HANDLE dir=CreateFileW(canonicalRoot,FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if(dir==INVALID_HANDLE_VALUE)return {};
    FILE_ID_INFO id{};BY_HANDLE_FILE_INFORMATION info{};
    wchar_t resolved[MaxRootPath]{};
    const DWORD count=GetFinalPathNameByHandleW(dir,resolved,MaxRootPath,FILE_NAME_NORMALIZED|VOLUME_NAME_GUID);
    const bool valid=count&&count<MaxRootPath&&wcscmp(resolved,canonicalRoot)==0&&
        GetFileInformationByHandleEx(dir,FileIdInfo,&id,sizeof(id))&&
        GetFileInformationByHandle(dir,&info)&&(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY);
    CloseHandle(dir);
    if(!valid)return {};
    // Explicit packed byte sequence, avoiding any padding or path text.
    unsigned char material[8+16+8]{};
    std::memcpy(material,&id.VolumeSerialNumber,8);
    std::memcpy(material+8,id.FileId.Identifier,16);
    std::memcpy(material+24,&info.ftCreationTime,8);
    return DigestBytes(material,sizeof(material));
}
unsigned ClassifyOpenedRoot(HANDLE h,SaveKind expected,SaveDigest& rootDigest){
    wchar_t path[MaxRootPath]{};
    const DWORD count=GetFinalPathNameByHandleW(h,path,MaxRootPath,FILE_NAME_NORMALIZED|VOLUME_NAME_GUID);
    if(!count||count>=MaxRootPath)return 0;
    const auto actual=SafeClassifySave(path);
    if(actual.slot!=expected.slot||actual.kind!=expected.kind||actual.stage!=expected.stage)return 0;
    wchar_t* leaf=path+count;while(leaf>path&&!Sep(leaf[-1]))--leaf;
    if(leaf-path<8)return 0;
    path[(leaf-path)-5]=0; // canonical SD directory, excluding B0x/leaf
    rootDigest=RootDigest(path);
    unsigned result=0;
    AcquireSRWLockExclusive(&saveLock);
    for(unsigned i=0;i<MaxRoots;++i){
        if(observedRoots[i][0]){
            if(wcscmp(observedRoots[i],path)==0){result=i+1;break;}
        }else{
            wcscpy_s(observedRoots[i],MaxRootPath,path);result=i+1;break;
        }
    }
    ReleaseSRWLockExclusive(&saveLock);
    return result;
}
struct SaveEvent {std::atomic<bool> ready{false};ULONGLONG tick=0,read=0,written=0,serial=0,fileBytes=0;
    DWORD tid=0,access=0,disposition=0,error=0;unsigned reads=0,writes=0,uncertain=0,rootOrdinal=0;
    bool zeroOffsetRead=false;SaveKind type{},dest{};const char* op=nullptr;SaveDigest digest{},rootDigest{};WrittenProof writeProof{};NativeSaveStack stack{};};
constexpr unsigned SaveCapacity=1024;
SaveEvent saveEvents[SaveCapacity]{};
std::atomic<ULONGLONG> saveNext{0},saveFlushed{0};
SRWLOCK saveFlushLock=SRWLOCK_INIT;
std::atomic<bool> saveDropped{false};bool saveReported=false;
void SaveRecord(const char* op,const SaveHandle& h,DWORD error=0,SaveKind dest={}){
    ULONGLONG i=saveNext.load(std::memory_order_relaxed);
    for(;;){
        const auto drained=saveFlushed.load(std::memory_order_acquire);
        if(i<drained){i=saveNext.load(std::memory_order_relaxed);continue;}
        if(i-drained>=SaveCapacity){saveDropped.store(true);return;}
        if(saveNext.compare_exchange_weak(i,i+1,std::memory_order_relaxed))break;
    }
    auto& e=saveEvents[i%SaveCapacity];e.tick=GetTickCount64();e.tid=GetCurrentThreadId();e.op=op;e.type=h.type;e.dest=dest;e.access=h.access;e.disposition=h.disposition;e.error=error;e.read=h.read;e.written=h.written;e.reads=h.reads;e.writes=h.writes;e.uncertain=h.uncertain+h.activeReads;e.serial=h.serial;e.fileBytes=h.fileBytes;e.rootOrdinal=h.rootOrdinal;e.zeroOffsetRead=h.zeroOffsetRead&&!e.uncertain;e.digest=e.zeroOffsetRead&&h.read==h.fileBytes?h.digest:SaveDigest{};e.rootDigest=h.rootDigest;e.writeProof=h.writeProof;e.stack=h.stack;e.ready.store(true,std::memory_order_release);
}
void TrackSaveOpen(SaveKind type,HANDLE h,DWORD access,DWORD disposition,DWORD error){
    if(type.slot<0)return;
    SaveHandle e{};e.h=h;e.type=type;e.access=access;e.disposition=disposition;e.serial=nextSaveSerial.fetch_add(1,std::memory_order_relaxed);
    if(h!=INVALID_HANDLE_VALUE&&h)e.rootOrdinal=ClassifyOpenedRoot(h,type,e.rootDigest);
    if((access&GENERIC_WRITE)&&type.kind>=1&&type.kind<=4)e.stack=CaptureNativeSaveStack();
    SaveRecord("open",e,error);
    if(h==INVALID_HANDLE_VALUE||!h)return;
    AcquireSRWLockExclusive(&saveLock);
    bool inserted=false;
    bool duplicate=false;
    for(auto& x:saveHandles)if(x.h==h){duplicate=true;break;}
    if(!duplicate)for(auto& x:saveHandles)if(!x.h){x=e;inserted=true;break;}
    ReleaseSRWLockExclusive(&saveLock);
    if(!inserted)saveDropped.store(true);
}
BOOL WINAPI ObserveRead(HANDLE h,LPVOID b,DWORD size,LPDWORD done,LPOVERLAPPED ov){
    const DWORD before=GetLastError();ULONGLONG serial=0;
    AcquireSRWLockExclusive(&saveLock);
    for(auto& x:saveHandles)if(x.h&&x.h==h){
        serial=x.serial;if(x.activeReads++)++x.uncertain;break;
    }
    ReleaseSRWLockExclusive(&saveLock);
    ReadEvidence pre{};
    if(serial&&!ov)pre=ReadMetadata(h);
    SetLastError(before);
    const BOOL ok=originalRead(h,b,size,done,ov);const DWORD after=GetLastError();
    if(serial){
        ReadEvidence post{};
        if(ok&&done&&!ov)post=ReadMetadata(h);
        SaveDigest digest{};
        if(ok&&done&&!ov&&SameReadFile(pre,post)&&pre.position.QuadPart==0&&
            post.position.QuadPart==*done&&*done<=size&&*done==pre.size.QuadPart&&*done>64)
            digest=SafeDigestBytes(b,*done);
        AcquireSRWLockExclusive(&saveLock);bool matched=false;
        for(auto& x:saveHandles)if(x.h==h&&x.serial==serial){
            matched=true;++x.reads;if(x.activeReads)--x.activeReads;else ++x.uncertain;
            if(ok&&done){
                x.read+=*done;
                x.fileBytes=pre.known?static_cast<ULONGLONG>(pre.size.QuadPart):0;
                x.zeroOffsetRead=x.reads==1&&!x.uncertain&&!x.activeReads&&!ov&&
                    SameReadFile(pre,post)&&pre.position.QuadPart==0&&
                    post.position.QuadPart==*done&&*done<=x.fileBytes;
                x.digest=x.zeroOffsetRead?digest:SaveDigest{};
            }else ++x.uncertain;
            break;
        }
        ReleaseSRWLockExclusive(&saveLock);if(!matched)saveDropped.store(true);
    }
    SetLastError(after);return ok;
}
BOOL WINAPI ObserveWrite(HANDLE h,LPCVOID b,DWORD size,LPDWORD done,LPOVERLAPPED ov){
    const DWORD before=GetLastError();ULONGLONG serial=0;SaveKind kind{};DWORD disp=0;
    AcquireSRWLockExclusive(&saveLock);
    for(auto& x:saveHandles)if(x.h==h){serial=x.serial;kind=x.type;disp=x.disposition;if(x.activeReads++)++x.uncertain;break;}
    ReleaseSRWLockExclusive(&saveLock);
    ReadEvidence pre{};if(serial&&!ov)pre=ReadMetadata(h);
    SetLastError(before);
    const BOOL ok=originalWrite(h,b,size,done,ov);const DWORD after=GetLastError();
    if(serial){
        ReadEvidence post{};if(ok&&done&&!ov)post=ReadMetadata(h);
        WrittenProof proof{};
        if(ok&&done&&!ov&&pre.known&&post.known&&pre.position.QuadPart==0&&*done==size&&size&&
           post.position.QuadPart==size&&post.size.QuadPart>=size&&
           pre.info.dwVolumeSerialNumber==post.info.dwVolumeSerialNumber&&pre.info.nFileIndexHigh==post.info.nFileIndexHigh&&
           pre.info.nFileIndexLow==post.info.nFileIndexLow){
            const bool common=kind.kind==1||kind.kind==2;
            if(disp==CREATE_ALWAYS&&post.size.QuadPart==size&&size>64){
                proof.digest=common?SafeDigestBytes(static_cast<const unsigned char*>(b)+64,size-64):SafeDigestBytes(b,size);
            }else if(disp==OPEN_ALWAYS&&common&&size==64&&post.size.QuadPart==pre.size.QuadPart){
                proof.digest=SafeDigestBytes(b,size);
            }
            proof.exact=proof.digest.valid;proof.size=static_cast<ULONGLONG>(post.size.QuadPart);
            proof.volume=post.info.dwVolumeSerialNumber;proof.indexHigh=post.info.nFileIndexHigh;proof.indexLow=post.info.nFileIndexLow;
        }
        AcquireSRWLockExclusive(&saveLock);bool matched=false;
        for(auto& x:saveHandles)if(x.h==h&&x.serial==serial){
            matched=true;++x.writes;if(x.activeReads)--x.activeReads;else ++x.uncertain;
            if(ok&&done)x.written+=*done;else ++x.uncertain;
            if(x.writes==1&&!x.activeReads&&!x.uncertain)x.writeProof=proof;else x.writeProof={};
            break;
        }
        ReleaseSRWLockExclusive(&saveLock);if(!matched)saveDropped.store(true);
    }
    SetLastError(after);return ok;
}
BOOL WINAPI ObserveClose(HANDLE h){
    const DWORD before=GetLastError();SaveHandle saved{};
    AcquireSRWLockExclusive(&saveLock);for(auto& x:saveHandles)if(x.h==h){saved=x;x=SaveHandle{};break;}ReleaseSRWLockExclusive(&saveLock);
    SetLastError(before);const BOOL ok=originalClose(h);const DWORD after=GetLastError();
    if(saved.type.slot>=0)SaveRecord("close",saved,ok?0:after);
    SetLastError(after);return ok;
}
BOOL WINAPI ObserveDelete(LPCWSTR path){
    const DWORD before=GetLastError();const auto type=SafeClassifySave(path);SetLastError(before);
    const BOOL ok=originalDelete(path);const DWORD after=GetLastError();if(type.slot>=0){SaveHandle e{};e.type=type;SaveRecord("delete",e,ok?0:after);}SetLastError(after);return ok;
}
BOOL WINAPI ObserveMove(LPCWSTR from,LPCWSTR to){
    const DWORD before=GetLastError();const auto type=SafeClassifySave(from),dest=SafeClassifySave(to);SetLastError(before);
    const BOOL ok=originalMove(from,to);const DWORD after=GetLastError();if(type.slot>=0||dest.slot>=0){SaveHandle e{};e.type=type;SaveRecord("move",e,ok?0:after,dest);}SetLastError(after);return ok;
}
void InstallSaveTrace(unsigned char* base,HMODULE k32){
    struct Hook {size_t slot,thunk,name;const char* symbol;PVOID replacement;PVOID original=nullptr;};
    Hook hooks[]={
      {0x15f23c8,0x15f38d0,0x15f4d0a,"ReadFile",reinterpret_cast<PVOID>(&ObserveRead)},
      {0x15f23d8,0x15f38e0,0x15f4d2c,"WriteFile",reinterpret_cast<PVOID>(&ObserveWrite)},
      {0x15f22a8,0x15f37b0,0x15f4a64,"CloseHandle",reinterpret_cast<PVOID>(&ObserveClose)},
      {0x15f2398,0x15f38a0,0x15f4c9c,"DeleteFileW",reinterpret_cast<PVOID>(&ObserveDelete)},
      {0x15f24f8,0x15f3a00,0x15f4fb8,"MoveFileW",reinterpret_cast<PVOID>(&ObserveMove)}};
    for(auto& h:hooks){
        const auto* thunk=reinterpret_cast<const IMAGE_THUNK_DATA64*>(base+h.thunk);
        h.original=reinterpret_cast<PVOID>(GetProcAddress(k32,h.symbol));
        if(thunk->u1.AddressOfData!=h.name||std::memcmp(base+h.name+2,h.symbol,std::strlen(h.symbol)+1)!=0||!h.original||*reinterpret_cast<PVOID volatile*>(base+h.slot)!=h.original){Record("save trace import guard refused",false);return;}
    }
    originalRead=reinterpret_cast<ReadFn>(hooks[0].original);originalWrite=reinterpret_cast<WriteFn>(hooks[1].original);originalClose=reinterpret_cast<CloseFn>(hooks[2].original);originalDelete=reinterpret_cast<DeleteFn>(hooks[3].original);originalMove=reinterpret_cast<MoveFn>(hooks[4].original);
    unsigned installed=0;
    for(auto& h:hooks){
        auto* slot=reinterpret_cast<PVOID volatile*>(base+h.slot);DWORD protect=0;
        if(!VirtualProtect(const_cast<PVOID*>(slot),sizeof(PVOID),PAGE_READWRITE,&protect))break;
        const auto previous=InterlockedCompareExchangePointer(slot,h.replacement,h.original);DWORD unused=0;VirtualProtect(const_cast<PVOID*>(slot),sizeof(PVOID),protect,&unused);
        if(previous!=h.original)break;++installed;
    }
    if(installed!=sizeof(hooks)/sizeof(hooks[0])){
        while(installed){auto& h=hooks[--installed];auto* slot=reinterpret_cast<PVOID volatile*>(base+h.slot);DWORD protect=0;if(VirtualProtect(const_cast<PVOID*>(slot),sizeof(PVOID),PAGE_READWRITE,&protect)){InterlockedCompareExchangePointer(slot,h.original,h.replacement);DWORD unused=0;VirtualProtect(const_cast<PVOID*>(slot),sizeof(PVOID),protect,&unused);}}
        Record("save trace partial install refused",false);return;
    }
    Record("save trace observation active",false);
}
// The flushed event stream and world observation share the same mutex.
SaveRevision::LoadIdentityTracker loadIdentity;
bool worldObserved=false,worldActive=false;
ULONGLONG titleEpoch=0;
std::string DigestHex(const SaveDigest& d){
    if(!d.valid)return {};
    std::string s(64,'0');const char* hex="0123456789abcdef";
    for(size_t i=0;i<32;++i){s[2*i]=hex[d.bytes[i]>>4];s[2*i+1]=hex[d.bytes[i]&15];}
    return s;
}
void FeedLoadIdentity(const SaveEvent& e){
    using namespace SaveRevision;
    if(!worldObserved||worldActive)return;
    if(std::strcmp(e.op,"delete")==0||std::strcmp(e.op,"move")==0){loadIdentity.Invalidate();return;}
    if(e.access!=GENERIC_READ||e.disposition!=OPEN_EXISTING){loadIdentity.Invalidate();return;}
    if(std::strcmp(e.op,"open")==0)return;
    if(std::strcmp(e.op,"close")!=0){loadIdentity.Invalidate();return;}
    SaveRevision::Event event{};
    event.binding={e.rootOrdinal,titleEpoch,e.type.slot};event.tick=e.tick;event.handle=e.serial;
    event.thread=e.tid;event.op=Op::Close;event.mode=Mode::Read;
    event.file=e.type.kind==1?File::ManualCommon:e.type.kind==2?File::AutoCommon:
        e.type.kind==3?File::ManualStage:e.type.kind==4?File::AutoStage:File::Other;
    event.stage=e.type.stage;event.bytes=e.read;event.writes=e.writes;event.reads=e.reads;
    event.uncertain=e.uncertain;event.error=e.error;
    loadIdentity.Observe({{event,e.fileBytes,e.zeroOffsetRead},DigestHex(e.rootDigest),DigestHex(e.digest)});
}
SaveRevision::BoundaryTracker writeBoundary;
std::optional<SaveRevision::VerifiedLoad> writeWorld;
WrittenProof commonBody{},stageBody{},headerBody{};
std::optional<SaveRevision::VerifiedWrite> verifiedWrite;
void RejectWrite(){
    writeBoundary.Invalidate();verifiedWrite.reset();commonBody={};stageBody={};headerBody={};
}
bool MatchesProof(const ReadEvidence& info,const WrittenProof& p){
    return info.known&&p.exact&&info.size.QuadPart>=0&&static_cast<ULONGLONG>(info.size.QuadPart)==p.size&&
        info.info.dwVolumeSerialNumber==p.volume&&info.info.nFileIndexHigh==p.indexHigh&&info.info.nFileIndexLow==p.indexLow;
}
struct ReadOnlySave {
    HANDLE h=INVALID_HANDLE_VALUE;
    ReadEvidence before{};
    std::vector<unsigned char> data;
    ~ReadOnlySave(){if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);}
    bool Open(const std::wstring& path,const WrittenProof& proof){
        // Share every access: verification must never block a native save.
        h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
            nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
        if(h==INVALID_HANDLE_VALUE||proof.size>256u*1024u*1024u||proof.size<=64)return false;
        wchar_t resolved[MaxRootPath]{};
        DWORD n=GetFinalPathNameByHandleW(h,resolved,MaxRootPath,FILE_NAME_NORMALIZED|VOLUME_NAME_GUID);
        if(!n||n>=MaxRootPath||_wcsicmp(path.c_str(),resolved)!=0)return false;
        before=ReadMetadata(h);
        if(!MatchesProof(before,proof)||before.position.QuadPart!=0)return false;
        data.resize(static_cast<size_t>(proof.size));
        DWORD actual=0;
        return ReadFile(h,data.data(),static_cast<DWORD>(data.size()),&actual,nullptr)&&actual==data.size()&&Stable();
    }
    bool Stable()const{
        auto current=ReadMetadata(h);return SameReadFile(before,current)&&current.position.QuadPart==static_cast<LONGLONG>(data.size());
    }
    SaveDigest Whole()const{return DigestBytes(data.data(),static_cast<DWORD>(data.size()));}
};
std::optional<SaveRevision::Fingerprint> VerifyWrittenPair(const SaveRevision::Result& r,const SaveRevision::Scope& scope){
    using namespace SaveRevision;
    if(!r.binding.Known()||r.binding.privateRoot>MaxRoots||!scope.Valid()||r.binding.slot!=scope.slot||
       !SameFile(commonBody,headerBody)||commonBody.size!=r.commonBytes||headerBody.size!=r.commonBytes||
       !stageBody.exact||stageBody.size!=r.stageBytes)return {};
    wchar_t root[MaxRootPath]{};
    AcquireSRWLockShared(&saveLock);wcscpy_s(root,MaxRootPath,observedRoots[r.binding.privateRoot-1]);ReleaseSRWLockShared(&saveLock);
    if(!root[0]||DigestHex(RootDigest(root))!=scope.root)return {};
    wchar_t slot[8]{},leaf[32]{};
    swprintf_s(slot,L"\\B0%d\\",r.binding.slot);
    if(r.type==Type::Manual)swprintf_s(leaf,L"STGDAT%02d.BIN",r.stage);
    else wcscpy_s(leaf,L"AUTOSTGDAT.BIN");
    const std::wstring folder=std::wstring(root)+slot;
    ReadOnlySave common,stage;
    const auto epoch=saveNext.load(std::memory_order_acquire);
    if(!common.Open(folder+(r.type==Type::Manual?L"CMNDAT.BIN":L"AUTOCMNDAT.BIN"),headerBody)||
       !stage.Open(folder+leaf,stageBody))return {};
    const auto commonHash=common.Whole(),stageHash=stage.Whole();
    if(!SameDigest(DigestBytes(common.data.data(),64),headerBody.digest)||
       !SameDigest(DigestBytes(common.data.data()+64,static_cast<DWORD>(common.data.size()-64)),commonBody.digest)||
       !SameDigest(stageHash,stageBody.digest)||!commonHash.valid||
       !common.Stable()||!stage.Stable()||saveNext.load(std::memory_order_acquire)!=epoch||saveDropped.load())return {};
    Fingerprint f{r.type,r.stage,DigestHex(commonHash),DigestHex(stageHash),r.commonBytes,r.stageBytes};
    if(!f.Valid())return {};
    return f;
}
void FeedWriteIdentity(const SaveEvent& e){
    using namespace SaveRevision;
    if(!worldActive||!writeWorld||writeBoundary.IsPoisoned())return;
    if(std::strcmp(e.op,"delete")==0||std::strcmp(e.op,"move")==0){RejectWrite();return;}
    if(e.access==GENERIC_READ&&e.disposition==OPEN_EXISTING)return;
    if(e.access!=GENERIC_WRITE||DigestHex(e.rootDigest)!=writeWorld->scope.root){RejectWrite();return;}
    SaveRevision::Event native{};
    native.binding={e.rootOrdinal,writeWorld->load.binding.worldEpoch,e.type.slot};
    native.tick=e.tick;native.handle=e.serial;native.thread=e.tid;
    native.op=std::strcmp(e.op,"open")==0?Op::Open:std::strcmp(e.op,"close")==0?Op::Close:Op::Loss;
    native.mode=e.disposition==CREATE_ALWAYS?Mode::CreateAlways:e.disposition==OPEN_ALWAYS?Mode::OpenAlways:Mode::Other;
    native.file=e.type.kind==1?File::ManualCommon:e.type.kind==2?File::AutoCommon:e.type.kind==3?File::ManualStage:e.type.kind==4?File::AutoStage:File::Other;
    native.stage=e.type.stage;native.bytes=e.written;native.writes=e.writes;native.reads=e.reads;native.uncertain=e.uncertain;native.error=e.error;
    if(native.op==Op::Close){
        if(!e.writeProof.exact){RejectWrite();return;}
        if(native.mode==Mode::CreateAlways&&(e.type.kind==1||e.type.kind==2))commonBody=e.writeProof;
        else if(native.mode==Mode::CreateAlways&&(e.type.kind==3||e.type.kind==4))stageBody=e.writeProof;
        else if(native.mode==Mode::OpenAlways&&(e.type.kind==1||e.type.kind==2))headerBody=e.writeProof;
    }
    const auto r=writeBoundary.Observe(native);
    if(r.signal==Signal::Rejected){RejectWrite();return;}
    if(r.signal==Signal::Started){commonBody={};stageBody={};headerBody={};verifiedWrite.reset();}
    if(r.signal==Signal::Candidate){
        auto exact=VerifyWrittenPair(r,writeWorld->scope);
        if(!exact){RejectWrite();DQB2Log::Write("SaveWriteIdentity: complete pattern but exact pair refused");return;}
        verifiedWrite=VerifiedWrite{r,writeWorld->scope,*exact};
        DQB2Log::Write("SaveWriteIdentity: slot=%d kind=%s stage=%d exact native pair verified",r.binding.slot,r.type==Type::Manual?"manual":"auto",r.stage);
        commonBody={};stageBody={};headerBody={};
    }
}
void FlushSaveTraceLocked(){
    const auto observed=saveNext.load(std::memory_order_acquire);
    auto cursor=saveFlushed.load(std::memory_order_relaxed);
    while(cursor<observed){auto& e=saveEvents[cursor%SaveCapacity];if(!e.ready.load(std::memory_order_acquire))break;
        DQB2Log::Write("SaveTrace tick=%llu tid=%lu %s slot=%d file=%s destSlot=%d dest=%s access=0x%08lX disposition=%lu readBytes=%llu writeBytes=%llu reads=%u writes=%u uncertain=%u error=%lu stage=%d destStage=%d serial=%llu fileBytes=%llu zeroOffsetRead=%d root=%u digest=%d rootId=%d",e.tick,e.tid,e.op,e.type.slot,SaveLeaf(e.type.kind),e.dest.slot,SaveLeaf(e.dest.kind),e.access,e.disposition,e.read,e.written,e.reads,e.writes,e.uncertain,e.error,e.type.stage,e.dest.stage,e.serial,e.fileBytes,int(e.zeroOffsetRead),e.rootOrdinal,int(e.digest.valid),int(e.rootDigest.valid));
        if(e.stack.count&&std::strcmp(e.op,"open")==0){
            // Bounded message, static image-relative addresses only.
            char stack[160]{};size_t used=0;
            for(unsigned n=0;n<e.stack.count&&used+12<sizeof(stack);++n){
                const int written=snprintf(stack+used,sizeof(stack)-used,"%s%08lX",n?",":"",e.stack.rva[n]);
                if(written<=0||static_cast<size_t>(written)>=sizeof(stack)-used)break;
                used+=static_cast<size_t>(written);
            }
            DQB2Log::Write("SaveTrace native write-open stack serial=%llu rvas=%s",e.serial,stack);
        }
        try{FeedLoadIdentity(e);FeedWriteIdentity(e);}catch(...){loadIdentity.Invalidate();RejectWrite();}
        e.ready.store(false,std::memory_order_relaxed);
        saveFlushed.store(++cursor,std::memory_order_release);
    }
    if(saveDropped.load()){
        loadIdentity.Invalidate();RejectWrite();
        if(!saveReported){DQB2Log::Write("SaveTrace: capacity exceeded; evidence incomplete");saveReported=true;}
    }
}
void FlushSaveTrace(){
    if(!TryAcquireSRWLockExclusive(&saveFlushLock))return;
    FlushSaveTraceLocked();
    ReleaseSRWLockExclusive(&saveFlushLock);
}
const char* SafeClassify(LPCWSTR path){
    __try { return Classify(path); } __except(EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
#ifdef DQB2_ENABLE_ARCHIVE_REDIRECT
// Disposable proof of concept: validates both local files and pins them before
// returning a single redirected handle. No original/archive writes or hot-swap.
enum class Decision { Pending, Vanilla, Redirect };
Decision decision=Decision::Pending;
std::mutex pairMutex;
std::atomic<unsigned> activeMask{0};
std::atomic<const char*> startupDetail{"Waiting for startup archive selection"};
bool baseIndexSeen=false;
std::wstring gameRoot,cacheIdx,cacheBin;
std::vector<LocalizationPack::Pack> packs;
bool packagesDiscovered=false;
std::string requestedPack,activePack;
std::optional<RoomLabels::Bank> startupRooms;
std::atomic<const char*> effectiveLanguage{"en"};
constexpr const char* supportedLanguageProfile="steam-eu-1-7-3d";
HANDLE pinIdx=INVALID_HANDLE_VALUE,pinBin=INVALID_HANDLE_VALUE;
void ClosePin(HANDLE& h){if(h!=INVALID_HANDLE_VALUE){CloseHandle(h);h=INVALID_HANDLE_VALUE;}}
void Vanilla(const char* reason){decision=Decision::Vanilla;startupDetail.store(reason);ClosePin(pinIdx);ClosePin(pinBin);Record(reason,false);}
std::wstring GameRoot(){wchar_t exe[1024]{};const DWORD n=GetModuleFileNameW(nullptr,exe,1024);if(!n||n>=1024)return {};std::wstring s(exe,n);const auto i=s.find_last_of(L"\\/");return i==std::wstring::npos?std::wstring{}:s.substr(0,i);}
std::filesystem::path PackageRoot(){
    if(gameRoot.empty())gameRoot=GameRoot();
    return gameRoot.empty()?std::filesystem::path{}:std::filesystem::path(gameRoot)/L"mods"/L"localization-cache";
}
void DiscoverPackages(){
    if(packagesDiscovered)return;
    packagesDiscovered=true;
    const auto root=PackageRoot();
    if(root.empty())return;
    packs=LocalizationPack::Discover(root);
    requestedPack=LocalizationPack::Selected(root,packs);
}
bool ExactPath(LPCWSTR path,const wchar_t* leaf){
    if(gameRoot.empty())gameRoot=GameRoot();if(gameRoot.empty())return false;
    wchar_t full[1024]{};const DWORD n=GetFullPathNameW(path,1024,full,nullptr);if(!n||n>=1024)return false;
    const std::wstring expected=gameRoot+L"\\"+leaf;return _wcsicmp(full,expected.c_str())==0;
}
bool PlainFile(const std::wstring& path){const DWORD a=GetFileAttributesW(path.c_str());return a!=INVALID_FILE_ATTRIBUTES && !(a&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));}
bool ReadOnlyRequest(DWORD access,DWORD share,DWORD disposition){return access==GENERIC_READ && (share&FILE_SHARE_READ)!=0 && disposition==OPEN_EXISTING;}
bool HashPinned(HANDLE h,const char* expected,ULONGLONG size){
    LARGE_INTEGER length{};if(!GetFileSizeEx(h,&length)||length.QuadPart<0||static_cast<ULONGLONG>(length.QuadPart)!=size)return false;
    BCRYPT_ALG_HANDLE alg=nullptr;BCRYPT_HASH_HANDLE hash=nullptr;DWORD objLen=0,got=0;bool ok=false;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return false;
    if(BCryptGetProperty(alg,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&objLen),sizeof(objLen),&got,0)>=0 && objLen>0 && objLen<65536){
        std::array<unsigned char,65536> obj{};
        if(BCryptCreateHash(alg,&hash,obj.data(),objLen,nullptr,0,0)>=0){
            std::array<unsigned char,65536> buffer{};ULONGLONG total=0;bool readOk=true;
            for(;;){DWORD n=0;if(!ReadFile(h,buffer.data(),static_cast<DWORD>(buffer.size()),&n,nullptr)){readOk=false;break;}if(!n)break;total+=n;if(total>size||BCryptHashData(hash,buffer.data(),n,0)<0){readOk=false;break;}}
            unsigned char digest[32]{};
            if(readOk&&total==size&&BCryptFinishHash(hash,digest,sizeof(digest),0)>=0){char actual[65]{};const char* hex="0123456789abcdef";for(size_t i=0;i<32;++i){actual[i*2]=hex[digest[i]>>4];actual[i*2+1]=hex[digest[i]&15];}ok=std::strcmp(actual,expected)==0;}
            BCryptDestroyHash(hash);hash=nullptr;
        }
    }
    BCryptCloseAlgorithmProvider(alg,0);return ok;
}
HANDLE OpenPinned(const std::wstring& path,const char* expected,ULONGLONG size){
    if(!PlainFile(path))return INVALID_HANDLE_VALUE;
    HANDLE h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(h==INVALID_HANDLE_VALUE)return h;if(!LocalJsonStore::SinglePlain(h)||!HashPinned(h,expected,size)){CloseHandle(h);return INVALID_HANDLE_VALUE;}return h;
}
bool ChooseCache(){
    DiscoverPackages();
    const auto it=std::find_if(packs.begin(),packs.end(),[](const auto& p){return p.id==requestedPack;});
    if(it==packs.end()){Vanilla("no selected language pack; original pair");return false;}
    if(it->profile!=supportedLanguageProfile||!GameProfile::ExactEu()){Vanilla("unsupported language pack profile; original pair");return false;}
    const auto current=LocalizationPack::Parse(it->root);
    if(!current||LocalizationPack::Identity(*current)!=LocalizationPack::Identity(*it)){Vanilla("language manifest changed; original pair");return false;}
    // The stock hashes belong to the verified native game profile, not to a
    // translation. Each independent data-only package declares its own pair.
    HANDLE stockIdx=OpenPinned(gameRoot+L"\\LINKDATA_PATCH.IDX","df8e27617f40316473b7b716b38e55b4cfca45493274c765b1538c93ec209905",2941184);
    HANDLE stockBin=OpenPinned(gameRoot+L"\\LINKDATA_PATCH.BIN","5cc4a96123b8ea984aff7f9b108768e1eb6790586e9cccb1f4b55c9e10366180",126286848);
    const bool clean=stockIdx!=INVALID_HANDLE_VALUE&&stockBin!=INVALID_HANDLE_VALUE;ClosePin(stockIdx);ClosePin(stockBin);
    if(!clean){Vanilla("clean original patch verification failed");return false;}
    cacheIdx=(it->root/L"LINKDATA_PATCH.IDX").wstring();cacheBin=(it->root/L"LINKDATA_PATCH.BIN").wstring();
    pinIdx=OpenPinned(cacheIdx,it->idxSha.c_str(),it->idxSize);
    pinBin=OpenPinned(cacheBin,it->binSha.c_str(),it->binSize);
    if(pinIdx==INVALID_HANDLE_VALUE||pinBin==INVALID_HANDLE_VALUE){Vanilla("local cache pair verification failed");return false;}
    if(!BattleTexture::Prepare(current->root,current->battleSha)){Vanilla("battle banner data verification failed; original pair");return false;}
    activePack=it->id;startupRooms=current->rooms;effectiveLanguage.store(it->locale.c_str(),std::memory_order_release);
    decision=Decision::Redirect;startupDetail.store("Local cache verified; opening archive pair");Record("verified clean original and pinned language cache pair",false);return true;
}
HANDLE RouteOpen(const char* name,LPCWSTR path,DWORD access,DWORD share,LPSECURITY_ATTRIBUTES sa,DWORD disposition,DWORD attrs,HANDLE tmpl,DWORD before){
    std::lock_guard<std::mutex> lock(pairMutex);
    const bool idx=std::strcmp(name,"LINKDATA_PATCH.IDX")==0,bin=std::strcmp(name,"LINKDATA_PATCH.BIN")==0;
    if(!idx&&!bin){
        const bool baseIdx=std::strcmp(name,"LINKDATA.IDX")==0&&ExactPath(path,L"LINKDATA.IDX");
        SetLastError(before);HANDLE h=original(path,access,share,sa,disposition,attrs,tmpl);const auto err=GetLastError();
        if(baseIdx&&h!=INVALID_HANDLE_VALUE)baseIndexSeen=true;SetLastError(err);return h;
    }
    if(!ExactPath(path,idx?L"LINKDATA_PATCH.IDX":L"LINKDATA_PATCH.BIN")){
        if(decision==Decision::Redirect){Record("unexpected patch path after cache selection; refused",false);SetLastError(ERROR_ACCESS_DENIED);return INVALID_HANDLE_VALUE;}
        if(decision==Decision::Pending)Vanilla("unexpected patch archive path; original pair");
        SetLastError(before);return original(path,access,share,sa,disposition,attrs,tmpl);
    }
    if(decision==Decision::Pending){if(!idx||!baseIndexSeen||!ReadOnlyRequest(access,share,disposition))Vanilla("startup order or read-share guard refused cache");else ChooseCache();}
    if(decision==Decision::Redirect){
        if(!ReadOnlyRequest(access,share,disposition)){Record("refused unexpected access to selected cache pair",false);SetLastError(ERROR_ACCESS_DENIED);return INVALID_HANDLE_VALUE;}
        SetLastError(before);HANDLE h=original((idx?cacheIdx:cacheBin).c_str(),access,share,sa,disposition,attrs,tmpl);const auto err=GetLastError();
        if(h!=INVALID_HANDLE_VALUE){
            const unsigned mask=activeMask.fetch_or(idx?1u:2u)|(idx?1u:2u);
            if(mask==3){startupDetail.store("Both language archives loaded");BattleTexture::Activate();}
            Record(idx?"redirected PATCH.IDX to language cache":"redirected PATCH.BIN to language cache",false);SetLastError(err);return h;
        }
        // Never fall back to one stock file after exposing the cache index.
        Record("selected cache open failed; no mixed pair",false);SetLastError(err);return INVALID_HANDLE_VALUE;
    }
    SetLastError(before);return original(path,access,share,sa,disposition,attrs,tmpl);
}
#endif
HANDLE WINAPI ObserveOpen(LPCWSTR path,DWORD access,DWORD share,LPSECURITY_ATTRIBUTES sa,DWORD disposition,DWORD attrs,HANDLE tmpl){
    const DWORD before=GetLastError();const char* name=SafeClassify(path);const auto saveType=SafeClassifySave(path);
    if(name)Record(name,true,access,disposition,0xFFFFFFFFu,share);
    SetLastError(before);
#ifdef DQB2_ENABLE_ARCHIVE_REDIRECT
    HANDLE h=INVALID_HANDLE_VALUE;
    try { h=name?RouteOpen(name,path,access,share,sa,disposition,attrs,tmpl,before):original(path,access,share,sa,disposition,attrs,tmpl); }
    catch(...) {
        std::lock_guard<std::mutex> lock(pairMutex);
        if(decision==Decision::Redirect){Record("cache route exception; refused mixed pair",false);SetLastError(ERROR_READ_FAULT);}
        else {Vanilla("cache validation exception; original pair");SetLastError(before);h=original(path,access,share,sa,disposition,attrs,tmpl);}
    }
#else
    const HANDLE h=original(path,access,share,sa,disposition,attrs,tmpl);
#endif
    const DWORD after=GetLastError();
    if(name)Record(name,true,access,disposition,h==INVALID_HANDLE_VALUE?after:0,share);
    TrackSaveOpen(saveType,h,access,disposition,h==INVALID_HANDLE_VALUE?after:0);
    SetLastError(after);return h;
}
// Exact EU build validated offline. Only its own CreateFileW import is observed;
// no OS export detour, worker-native atlas reads, other DLLs or save paths.
BOOL CALLBACK Install(PINIT_ONCE,PVOID,PVOID*){
    wchar_t path[MAX_PATH]{};const DWORD n=GetModuleFileNameW(nullptr,path,MAX_PATH);
    const wchar_t* baseName=wcsrchr(path,L'\\');
    if(!n||n>=MAX_PATH||!baseName||_wcsicmp(baseName+1,L"DQB2_EU.exe")!=0){Record("unsupported executable",false);return TRUE;}
    auto* base=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    if(!base){Record("missing module",false);return TRUE;}
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew!=0x190){Record("unexpected DOS header",false);return TRUE;}
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE||nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64||nt->FileHeader.TimeDateStamp!=0x66a30163||nt->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC||nt->OptionalHeader.SizeOfImage!=0x169f000){Record("unexpected PE identity",false);return TRUE;}
    if(!GameProfile::ExactEu()){Record("unsupported executable fingerprint",false);return TRUE;}
    constexpr size_t Slot=0x15f2340, Thunk=0x15f3848, Name=0x15f4bd4;
    const auto* thunk=reinterpret_cast<const IMAGE_THUNK_DATA64*>(base+Thunk);
    if(thunk->u1.AddressOfData!=Name||std::memcmp(base+Name+2,"CreateFileW",12)!=0){Record("import directory mismatch",false);return TRUE;}
    const auto k32=GetModuleHandleW(L"kernel32.dll");
    const auto expected=reinterpret_cast<OpenFile>(GetProcAddress(k32,"CreateFileW"));
    auto* slot=reinterpret_cast<PVOID volatile*>(base+Slot);
    if(!expected||*slot!=reinterpret_cast<PVOID>(expected)){Record("import occupied or unresolved",false);return TRUE;}
    DWORD protect=0;
    if(!VirtualProtect(const_cast<PVOID*>(slot),sizeof(PVOID),PAGE_READWRITE,&protect)){Record("import protection rejected",false);return TRUE;}
    original=expected;
    const auto prior=InterlockedCompareExchangePointer(slot,reinterpret_cast<PVOID>(&ObserveOpen),reinterpret_cast<PVOID>(expected));
    DWORD unused=0;const BOOL restored=VirtualProtect(const_cast<PVOID*>(slot),sizeof(PVOID),protect,&unused);
    if(prior!=reinterpret_cast<PVOID>(expected))Record("import changed; no hook",false);
    else {Record(restored?"CreateFileW observation active":"CreateFileW active; protection restore failed",false);InstallSaveTrace(base,k32);
#ifdef DQB2_ENABLE_ARCHIVE_REDIRECT
        try{std::lock_guard<std::mutex> guard(pairMutex);DiscoverPackages();const auto chosen=std::find_if(packs.begin(),packs.end(),[](const auto& p){return p.id==requestedPack;});
            if(chosen!=packs.end()&&!chosen->battleSha.empty())Record(BattleTexture::Install(base)?"BattleTexture: startup D3D11 import ready":"BattleTexture: startup import unavailable; original banner retained",false);
        }catch(...){Record("BattleTexture: startup preflight failed",false);}
#endif
    }
    return TRUE;
}
}
#ifdef DQB2_ENABLE_ARCHIVE_REDIRECT
const char* EffectiveLocale(){return activeMask.load(std::memory_order_acquire)==3?effectiveLanguage.load(std::memory_order_acquire):"en";}
std::vector<LocalizationStatus> GetLocalizationStatuses(){
    std::lock_guard<std::mutex> lock(pairMutex);
    std::vector<LocalizationStatus> states;
    try{
        DiscoverPackages();
        const bool eu=GameProfile::ExactEu();
        for(const auto& pack:packs){
            LocalizationStatus s;
            s.id=pack.id;s.name=pack.name;s.version=pack.version;s.locale=pack.locale;
            s.available=true;s.supported=eu&&pack.profile==supportedLanguageProfile;s.requested=pack.id==requestedPack;
            s.active=activeMask.load()==3&&pack.id==activePack;s.startupDetail=startupDetail.load();
            states.push_back(std::move(s));
        }
    }catch(...){states.clear();}
    return states;
}
bool SetLocalizationRequested(const std::string& id,bool enabled){
    std::lock_guard<std::mutex> lock(pairMutex);
    if(!GameProfile::ExactEu())return false;
    try{
        DiscoverPackages();
        const auto it=std::find_if(packs.begin(),packs.end(),[&](const auto& p){return p.id==id;});
        if(it==packs.end()||it->profile!=supportedLanguageProfile)return false;
        if(!enabled&&requestedPack!=id)return true;
        if(!LocalizationPack::Select(PackageRoot(),enabled?&*it:nullptr))return false;
        requestedPack=enabled?id:std::string{};
        DQB2Log::Write("Language package: selection updated for next launch; current session unchanged");
        return true;
    }catch(...){return false;}
}
#else
std::vector<LocalizationStatus> GetLocalizationStatuses(){return {};}
const char* EffectiveLocale(){return "en";}
bool SetLocalizationRequested(const std::string&,bool){return false;}
#endif
std::optional<SaveRevision::VerifiedLoad> ObserveSaveWorld(bool inGame,int island){
    std::optional<SaveRevision::VerifiedLoad> result;
    AcquireSRWLockExclusive(&saveFlushLock);
    try{
        // Drain preceding reads before resolving the independently observed
        // transition. An event gap or unobserved starting world fails closed.
        FlushSaveTraceLocked();
        if(!worldObserved||inGame!=worldActive){
            if(inGame){
                if(worldObserved&&!saveDropped.load()&&saveFlushed.load()==saveNext.load())
                    result=loadIdentity.EnterWorld(GetTickCount64(),island);
                writeWorld=result;verifiedWrite.reset();commonBody={};stageBody={};headerBody={};
                if(result)writeBoundary.BeginVerifiedWorld(result->load.binding);else RejectWrite();
                DQB2Log::Write("SaveIdentity: world entry %s",result?"verified exact native pair":"unbound; no verified pair");
            }else{
                loadIdentity.BeginTitle(++titleEpoch);writeWorld.reset();writeBoundary.Invalidate();
                if(saveDropped.load())loadIdentity.Invalidate();
            }
            worldObserved=true;worldActive=inGame;
        }
    }catch(...){loadIdentity.Invalidate();RejectWrite();result.reset();}
    ReleaseSRWLockExclusive(&saveFlushLock);
    return result;
}
bool WriteEvidenceHealthy(){
    AcquireSRWLockShared(&saveFlushLock);
    const bool ok=worldActive&&writeWorld.has_value()&&!writeBoundary.IsPoisoned()&&!saveDropped.load();
    ReleaseSRWLockShared(&saveFlushLock);return ok;
}
bool BackupVerifiedWorld(const std::wstring& modsDir){
    // Only a fully observed, idle native world may be copied. The observer
    // never blocks native writes; a change during copying refuses activation.
    try{
        std::optional<SaveRevision::VerifiedLoad> world;
        AcquireSRWLockShared(&saveFlushLock);
        try{world=writeWorld;}catch(...){ReleaseSRWLockShared(&saveFlushLock);return false;}
        const bool ready=worldActive&&world.has_value()&&writeBoundary.IsIdle()&&!saveDropped.load()&&saveFlushed.load()==saveNext.load();
        const auto epoch=saveNext.load();
        ReleaseSRWLockShared(&saveFlushLock);
        if(!ready||!world||!world->load.binding.Known()||world->load.binding.privateRoot>MaxRoots)return false;
        wchar_t root[MaxRootPath]{};
        AcquireSRWLockShared(&saveLock);
        wcscpy_s(root,MaxRootPath,observedRoots[world->load.binding.privateRoot-1]);
        ReleaseSRWLockShared(&saveLock);
        if(!root[0]||DigestHex(RootDigest(root))!=world->scope.root)return false;
        wchar_t leaf[8]{};swprintf_s(leaf,L"B0%d",world->scope.slot);
        const std::filesystem::path slot=std::filesystem::path(root)/leaf;
        const auto guard=[&](){
            AcquireSRWLockShared(&saveFlushLock);
            const bool valid=worldActive&&writeWorld&&writeWorld->load.binding.worldEpoch==world->load.binding.worldEpoch&&
                writeWorld->scope==world->scope&&writeBoundary.IsIdle()&&!saveDropped.load()&&saveNext.load()==epoch&&saveFlushed.load()==epoch;
            ReleaseSRWLockShared(&saveFlushLock);
            AcquireSRWLockShared(&saveLock);bool noWriter=true;
            for(const auto& h:saveHandles)if(h.h&&h.access!=GENERIC_READ){noWriter=false;break;}
            ReleaseSRWLockShared(&saveLock);
            return valid&&noWriter&&DigestHex(RootDigest(root))==world->scope.root;
        };
        return PersistentSaveBackup::Create(slot,modsDir,world->scope,world->fingerprint,guard);
    }catch(...){return false;}
}
std::optional<SaveRevision::VerifiedWrite> TakeVerifiedWrite(){
    AcquireSRWLockExclusive(&saveFlushLock);
    auto result=std::move(verifiedWrite);verifiedWrite.reset();
    ReleaseSRWLockExclusive(&saveFlushLock);return result;
}

void Start(){InitOnceExecuteOnce(&initOnce,Install,nullptr,nullptr);}
void Mark(const char* phase){Record(phase,false);}
void Flush(){
    const unsigned observed=next.load(std::memory_order_acquire);
    const unsigned count=observed<Capacity?observed:Capacity;
    while(flushed<count){const Event& e=events[flushed];if(!e.ready.load(std::memory_order_acquire))break;
        if(e.open)DQB2Log::Write("ArchiveTrace tick=%llu tid=%lu %s %s access=0x%08lX share=0x%08lX disposition=%lu result=%lu",e.tick,e.tid,e.result==0xFFFFFFFFu?"request":"return",e.name,e.access,e.share,e.disposition,e.result);
        else DQB2Log::Write("ArchiveTrace tick=%llu tid=%lu phase=%s",e.tick,e.tid,e.name);
        ++flushed;
    }
    if(overflow.load()&&!reportedOverflow){DQB2Log::Write("ArchiveTrace: event capacity exceeded; later events omitted");reportedOverflow=true;}
    FlushSaveTrace();
}
#else
void Start(){} void Mark(const char*){} void Flush(){}
std::optional<SaveRevision::VerifiedLoad> ObserveSaveWorld(bool,int){return {};}
std::optional<SaveRevision::VerifiedWrite> TakeVerifiedWrite(){return {};}
bool WriteEvidenceHealthy(){return false;}
bool BackupVerifiedWorld(const std::wstring&){return false;}
std::vector<LocalizationStatus> GetLocalizationStatuses(){return {};}
const char* EffectiveLocale(){return "en";}
bool SetLocalizationRequested(const std::string&,bool){return false;}
#endif
}

void ArchiveTrace::ServiceRooms(bool shutdown){
#if defined(DQB2_ENABLE_ARCHIVE_TRACE) && defined(DQB2_ENABLE_ARCHIVE_REDIRECT)
    static RoomLabels::Session<RoomLabels::Image> session;
    static RoomLabels::Image image;
    static bool refused=false,announced=false;
    std::lock_guard<std::mutex> lock(pairMutex);
    if(shutdown){
        if(!session.stop(image))startupDetail.store("Room label rollback incomplete or foreign owner");
        return;
    }
    if(!startupRooms||refused)return;
    const bool ready=RoomLabels::ArchivesReady(decision==Decision::Redirect,!activePack.empty(),
        pinIdx!=INVALID_HANDLE_VALUE,pinBin!=INVALID_HANDLE_VALUE,activeMask.load());
    if(!ready && !announced)return;
    if(!session.tick(image,&*startupRooms,ready)){
        refused=true;
        startupDetail.store("Room labels refused or ownership lost. Restart required");
    }else if(!announced){
        announced=true;
        startupDetail.store(startupRooms->fieldGender < 0 ? "Room labels active (27)" :
                                                           "Room labels active (27) with Field gender");
    }
#else
    (void)shutdown;
#endif
}
