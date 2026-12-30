#include "save_recovery_apply.h"
#include <shobjidl.h>
#include <iostream>
#include <conio.h>
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"uuid.lib")

using namespace SaveRecovery;
std::optional<Path> PickFolder(const wchar_t* title){
    IFileDialog* dialog=nullptr;
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog))))return {};
    DWORD flags=0;dialog->GetOptions(&flags);dialog->SetOptions(flags|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST);
    dialog->SetTitle(title);std::optional<Path> folder;
    if(SUCCEEDED(dialog->Show(nullptr))){
        IShellItem* item=nullptr;if(SUCCEEDED(dialog->GetResult(&item))){
            PWSTR path=nullptr;if(SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&path))){folder=Path(path);CoTaskMemFree(path);}
            item->Release();
        }
    }
    dialog->Release();return folder;
}
std::wstring Summary(const Plan& p){
    return L"Verified local account and save slot "+std::to_wstring(p.payload.scope.slot+1)+L".\n"
           L"Saved native files: "+std::to_wstring(p.payload.native.files.size())+L".\n"
           L"Current native files: "+std::to_wstring(p.current.files.size())+L".\n\n"
           L"Only this slot and its matching mod catalog scope will be changed. An Undo copy of the current state is created first.\n"
           L"Close the game, wait for Steam Cloud sync to finish, and do not start the game during recovery.\n"
           L"To keep a restored save clean, disable remembered persistent mods first. This tool does not change mod consent.";
}
std::wstring Outcome(const Result& result){
    if(result.ok)return L"Recovery verified. Undo copy:\n"+result.undo.wstring();
    if(result.rollbackComplete)return L"Recovery failed; the original slot was restored. The undo copy is preserved:\n"+result.undo.wstring();
    if(result.undo.empty())return L"Recovery was refused before replacing the save. Nothing was applied.";
    return L"Recovery could not be fully verified. Do not open the game yet. Close it if running, and select this verified Undo copy to recover:\n"+result.undo.wstring();
}
int Gui(){
    if(!GameClosed()){MessageBoxW(nullptr,L"Close Dragon Quest Builders 2 before using recovery.",L"DQB2 Save Recovery",MB_ICONWARNING);return 1;}
    const auto hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
    if(FAILED(hr))return 1;
    const auto backup=PickFolder(L"Choose a completed backup or Undo folder in mods\\save-backups");
    if(!backup){CoUninitialize();return 0;}
    const auto sd=PickFolder(L"Choose the original account's SD save directory (containing B00/B01/B02)");
    if(!sd){CoUninitialize();return 0;}
    const auto mods=backup->parent_path().parent_path();const auto plan=Inspect(*backup,mods,*sd);
    if(!plan){MessageBoxW(nullptr,L"Backup is incomplete, damaged, or does not belong to that account. Nothing was changed.",L"DQB2 Save Recovery",MB_ICONWARNING);CoUninitialize();return 1;}
    const auto summary=Summary(*plan)+L"\n\nApply this recovery now?";
    if(MessageBoxW(nullptr,summary.c_str(),L"DQB2 Save Recovery - confirm",MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)!=IDYES){CoUninitialize();return 0;}
    const auto result=Apply(*plan,GameClosed);const auto outcome=Outcome(result);
    MessageBoxW(nullptr,outcome.c_str(),L"DQB2 Save Recovery",result.ok?MB_ICONINFORMATION:MB_ICONWARNING);
    CoUninitialize();return result.ok?0:1;
}
int wmain(int argc,wchar_t** argv){
    if(argc==1)return Gui();
    if(argc!=4||(_wcsicmp(argv[1],L"--inspect")&&_wcsicmp(argv[1],L"--apply"))){
        std::wcerr<<L"Usage: DQB2-Save-Recovery.exe --inspect|--apply BACKUP_DIR SD_DIR\n";
        return 2;
    }
    if(!GameClosed()){std::wcerr<<L"Close the game first.\n";return 1;}
    const Path backup=std::filesystem::absolute(argv[2]),sd=std::filesystem::absolute(argv[3]);
    const auto plan=Inspect(backup,backup.parent_path().parent_path(),sd);
    if(!plan){std::wcerr<<L"Backup refused; nothing changed.\n";return 1;}
    std::wcout<<Summary(*plan)<<L"\n";
    if(_wcsicmp(argv[1],L"--apply"))return 0;
    const auto confirmation=L"RESTORE "+std::to_wstring(plan->payload.scope.slot+1);
    std::wcout<<L"To apply, type "<<confirmation<<L": "<<std::flush;
    std::wstring answer;std::getline(std::wcin,answer);
    if(answer!=confirmation){std::wcout<<L"Cancelled.\n";return 0;}
    const auto result=Apply(*plan,GameClosed);std::wcout<<Outcome(result)<<L"\n";return result.ok?0:1;
}
