#define DQB2_ENABLE_ARCHIVE_TRACE
#include "../src/archive_trace.cpp"
#include <cassert>
#include <filesystem>
#include <cstdio>
#include <thread>
#include <vector>
int main(int argc,char** argv){
 using namespace ArchiveTrace;
 assert(argc==2);
 assert(ClassifySave(L"C:\\local\\SD\\B00\\CMNDAT.BIN").slot==0);
 assert(ClassifySave(L"C:/local/SD/B01/AUTOCMNDAT.BIN").kind==2);
 assert(ClassifySave(L"C:/local/SD/B02/STGDAT01.BIN").kind==3&&ClassifySave(L"C:/local/SD/B02/STGDAT01.BIN").stage==1);
 assert(ClassifySave(L"C:/local/SD/B02/AUTOSTGDAT.BIN").kind==4);
 assert(ClassifySave(L"C:/local/SD/B03/CMNDAT.BIN").slot<0);
 assert(ClassifySave(L"C:/local/OTHER/B00/CMNDAT.BIN").slot<0);
 assert(ClassifySave(L"C:/local/SD/B00/CMNDAT.BIN.bak").slot<0);
 assert(ClassifySave(L"C:/local/SD/S00/SYDAT.BIN").slot<0);
 const auto dir=std::filesystem::absolute(argv[1])/"SD"/"B00";std::filesystem::create_directories(dir);
 const auto file=dir/"CMNDAT.BIN",moved=dir/"AUTOCMNDAT.BIN";
 assert(!std::filesystem::exists(file)&&!std::filesystem::exists(moved));
 original=&CreateFileW;originalRead=&ReadFile;originalWrite=&WriteFile;originalClose=&CloseHandle;originalDelete=&DeleteFileW;originalMove=&MoveFileW;
 HANDLE h=ObserveOpen(file.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
 assert(h!=INVALID_HANDLE_VALUE);DWORD n=0;const char data[]="fixture";
 assert(ObserveWrite(h,data,sizeof(data),&n,nullptr)&&n==sizeof(data));assert(ObserveClose(h));
 assert(saveEvents[1].written==sizeof(data)&&saveEvents[1].writes==1);
 h=ObserveOpen(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);assert(h!=INVALID_HANDLE_VALUE);
 char buf[sizeof(data)]{};assert(ObserveRead(h,buf,sizeof(buf),&n,nullptr)&&n==sizeof(buf)&&std::memcmp(buf,data,sizeof(data))==0);
 assert(ObserveClose(h));assert(saveEvents[3].read==sizeof(data)&&saveEvents[3].reads==1);
 assert(saveEvents[3].fileBytes==sizeof(data)&&saveEvents[3].zeroOffsetRead);
 assert(saveEvents[0].rootOrdinal&&saveEvents[0].rootOrdinal==saveEvents[3].rootOrdinal);
 assert(saveEvents[2].rootOrdinal==saveEvents[3].rootOrdinal);
 assert(saveEvents[0].rootDigest.valid&&SameDigest(saveEvents[0].rootDigest,saveEvents[3].rootDigest));
 assert(!saveEvents[3].digest.valid); // deliberately tiny fixture, not a real revision
 const char abc[]="abc";
 const unsigned char expected[32]={0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad};
 const auto hash=DigestBytes(abc,3);assert(hash.valid&&!std::memcmp(hash.bytes,expected,32));
 assert(saveEvents[0].serial==saveEvents[1].serial&&saveEvents[2].serial==saveEvents[3].serial&&saveEvents[0].serial!=saveEvents[2].serial);
 h=ObserveOpen(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);assert(h!=INVALID_HANDLE_VALUE);
 LARGE_INTEGER offset{};offset.QuadPart=1;assert(SetFilePointerEx(h,offset,nullptr,FILE_BEGIN));
 assert(ObserveRead(h,buf,sizeof(buf),&n,nullptr)&&n==sizeof(buf)-1);
 assert(ObserveClose(h));assert(!saveEvents[5].zeroOffsetRead&&saveEvents[5].fileBytes==sizeof(data));
 assert(ObserveMove(file.c_str(),moved.c_str()));assert(saveEvents[6].type.kind==1&&saveEvents[6].dest.kind==2);
 assert(ObserveDelete(moved.c_str()));assert(saveEvents[7].type.kind==2&&!std::filesystem::exists(moved));
 const auto second=std::filesystem::absolute(argv[1])/"second"/"SD"/"B00";
 std::filesystem::create_directories(second);
 const auto secondFile=second/"CMNDAT.BIN";
 h=ObserveOpen(secondFile.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
 assert(h!=INVALID_HANDLE_VALUE&&ObserveClose(h));
 assert(saveEvents[8].rootOrdinal&&saveEvents[8].rootOrdinal!=saveEvents[0].rootOrdinal);
 assert(saveEvents[8].rootDigest.valid&&!SameDigest(saveEvents[8].rootDigest,saveEvents[0].rootDigest));
 const auto full=dir/"AUTOSTGDAT.BIN";
 std::vector<unsigned char> payload(200000,0x6d),received(payload.size());
 h=ObserveOpen(full.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
 assert(h!=INVALID_HANDLE_VALUE&&ObserveWrite(h,payload.data(),static_cast<DWORD>(payload.size()),&n,nullptr)&&ObserveClose(h));
 const auto start=saveNext.load();
 h=ObserveOpen(full.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 assert(h!=INVALID_HANDLE_VALUE&&ObserveRead(h,received.data(),static_cast<DWORD>(received.size()),&n,nullptr)&&ObserveClose(h));
 assert(received==payload&&SameDigest(saveEvents[start+1].digest,DigestBytes(payload.data(),static_cast<DWORD>(payload.size()))));
 h=ObserveOpen(full.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 assert(h!=INVALID_HANDLE_VALUE&&ObserveRead(h,received.data(),174592,&n,nullptr)&&ObserveClose(h));
 assert(saveEvents[start+3].zeroOffsetRead&&!saveEvents[start+3].digest.valid);
 assert(ObserveDelete(full.c_str()));
 assert(ObserveDelete(secondFile.c_str()));
 assert(!saveDropped.load());FlushSaveTrace();
 // Full producer -> bounded stream -> world observer, using native I/O
 // against disposable synthetic saves, not the player's files.
 const auto makeFile=[&](const wchar_t* leaf,unsigned char value){
     const auto path=dir/leaf;const auto native=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
     assert(native!=INVALID_HANDLE_VALUE);std::vector<unsigned char> bytes(200000,value);
     DWORD written=0;assert(WriteFile(native,bytes.data(),static_cast<DWORD>(bytes.size()),&written,nullptr)&&written==bytes.size());
     assert(CloseHandle(native));return DigestHex(DigestBytes(bytes.data(),written));
 };
 const auto loadFile=[&](const wchar_t* leaf){
     const auto path=dir/leaf;const auto native=ObserveOpen(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
     assert(native!=INVALID_HANDLE_VALUE);DWORD got=0;
     assert(ObserveRead(native,received.data(),static_cast<DWORD>(received.size()),&got,nullptr)&&got==received.size()&&ObserveClose(native));
 };
 const auto manualCommon=makeFile(L"CMNDAT.BIN",1);
 const auto manualStage=makeFile(L"STGDAT02.BIN",2);
 const auto autoCommon=makeFile(L"AUTOCMNDAT.BIN",3);
 const auto autoStage=makeFile(L"AUTOSTGDAT.BIN",4);
 assert(!ObserveSaveWorld(false,0));
 loadFile(L"CMNDAT.BIN");FlushSaveTrace();loadFile(L"STGDAT02.BIN");
 auto selected=ObserveSaveWorld(true,2);
 assert(selected&&selected->scope.slot==0&&selected->fingerprint.stage==2&&selected->fingerprint.commonSha==manualCommon&&selected->fingerprint.stageSha==manualStage);
 const auto rootIdentity=selected->scope.root;
 // Actual full file writes plus final header overwrite, with exact proof
 // against the final bytes on disk. No fixture outside this temporary root.
 const auto writeFile=[&](const wchar_t* leaf,DWORD disposition,const std::vector<unsigned char>& bytes){
     const auto path=dir/leaf;const auto native=ObserveOpen(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,disposition,FILE_ATTRIBUTE_NORMAL,nullptr);
     assert(native!=INVALID_HANDLE_VALUE);DWORD nWritten=0;
     assert(ObserveWrite(native,bytes.data(),static_cast<DWORD>(bytes.size()),&nWritten,nullptr)&&nWritten==bytes.size()&&ObserveClose(native));
 };
 const std::vector<unsigned char> body(200000,0x21),writtenStage(200000,0x22),header(64,0x23);
 auto fullCommon=body;std::copy(header.begin(),header.end(),fullCommon.begin());
 const auto doWrite=[&](const wchar_t* commonName,const wchar_t* stageName){
     writeFile(commonName,CREATE_ALWAYS,body);writeFile(stageName,CREATE_ALWAYS,writtenStage);writeFile(commonName,OPEN_ALWAYS,header);
 };
 doWrite(L"CMNDAT.BIN",L"STGDAT02.BIN");FlushSaveTrace();
 auto written=TakeVerifiedWrite();assert(written&&written->scope.root==rootIdentity&&written->boundary.type==SaveRevision::Type::Manual&&
     written->fingerprint.commonSha==DigestHex(DigestBytes(fullCommon.data(),static_cast<DWORD>(fullCommon.size())))&&
     written->fingerprint.stageSha==DigestHex(DigestBytes(writtenStage.data(),static_cast<DWORD>(writtenStage.size()))));
 assert(!TakeVerifiedWrite());
 // A different writer alters content after the native close, before the
 // observer verifies. It must not publish a false match.
 doWrite(L"CMNDAT.BIN",L"STGDAT02.BIN");
 h=CreateFileW((dir/L"STGDAT02.BIN").c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 assert(h!=INVALID_HANDLE_VALUE);const unsigned char tampered=0xff;
 assert(WriteFile(h,&tampered,1,&n,nullptr)&&CloseHandle(h));
 FlushSaveTrace();assert(!TakeVerifiedWrite()&&writeBoundary.IsPoisoned());

 assert(!ObserveSaveWorld(true,2));assert(!ObserveSaveWorld(false,0));
 loadFile(L"AUTOCMNDAT.BIN");loadFile(L"AUTOSTGDAT.BIN");
 selected=ObserveSaveWorld(true,2);
 assert(selected&&selected->scope.root==rootIdentity&&selected->fingerprint.type==SaveRevision::Type::Auto&&selected->fingerprint.commonSha==autoCommon&&selected->fingerprint.stageSha==autoStage);
 doWrite(L"AUTOCMNDAT.BIN",L"AUTOSTGDAT.BIN");FlushSaveTrace();
 written=TakeVerifiedWrite();assert(written&&written->boundary.type==SaveRevision::Type::Auto&&written->fingerprint.stage==-1&&
     written->fingerprint.commonSha==DigestHex(DigestBytes(fullCommon.data(),static_cast<DWORD>(fullCommon.size()))));
 assert(!ObserveSaveWorld(false,0));loadFile(L"CMNDAT.BIN");loadFile(L"STGDAT02.BIN");
 assert(!ObserveSaveWorld(true,3)); // native world mismatch refuses
 SaveHandle marker{};
 for(unsigned i=0;i<3*SaveCapacity;++i){SaveRecord("synthetic",marker);if(i%64==63)FlushSaveTrace();}
 FlushSaveTrace();assert(saveFlushed.load()==saveNext.load()&&!saveDropped.load());
 // Concurrent producers reserve distinct slots; no event is lost within capacity.
 const auto beforeBurst=saveNext.load();
 std::vector<std::thread> producers;
 for(unsigned worker=0;worker<4;++worker)producers.emplace_back([&](){
     for(unsigned i=0;i<100;++i)SaveRecord("synthetic",marker);
 });
 for(auto& t:producers)t.join();
 FlushSaveTrace();assert(saveNext.load()==beforeBurst+400&&saveFlushed.load()==saveNext.load()&&!saveDropped.load());
 // An undrained burst is still bounded and the loss flag is sticky.
 for(unsigned i=0;i<SaveCapacity+1;++i)SaveRecord("synthetic",marker);
 assert(saveDropped.load());FlushSaveTrace();assert(saveFlushed.load()==saveNext.load());
 std::puts("PASS: stage/root/open identities, zero-offset reads, unchanged I/O, bounded event reuse and loss detection");
}
