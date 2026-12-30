#include "mod_locale.h"
#include "archive_trace.h"
#include "json.hpp"
#include "logger.h"
#include <Windows.h>
#include <fstream>
#include <cstring>
#include <algorithm>
namespace ModLocale {
namespace {
Catalog manager;
bool ValidLocale(const std::string& code){
 if(code.size()<2||code.size()>16||code.front()<'a'||code.front()>'z'||code.back()=='-')return false;
 bool dash=false;
 for(char ch:code){if(ch=='-'){if(dash)return false;dash=true;}else if((ch>='a'&&ch<='z')||(ch>='0'&&ch<='9'))dash=false;else return false;}
 return true;
}
void LoadOne(const std::filesystem::path& path,std::map<std::string,std::string>& target){
 try{
  const DWORD attr=GetFileAttributesW(path.c_str());
  if(attr==INVALID_FILE_ATTRIBUTES||(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))return;
  std::ifstream f(path,std::ios::binary|std::ios::ate);if(!f)return;auto n=f.tellg();if(n<=0||n>1024*1024)return;f.seekg(0);
  nlohmann::json j;f>>j;if(!j.is_object()||j.size()>4096)return;
  for(auto it=j.begin();it!=j.end();++it)if(it.key().size()<=128&&it.value().is_string()){
   auto v=it.value().get<std::string>();if(!v.empty()&&v.size()<=4096&&v.find('\0')==std::string::npos)target.emplace(it.key(),std::move(v));
  }
 }catch(...){DQB2Log::Write("Locale: malformed catalog ignored");}
}
}
void Catalog::Load(const std::filesystem::path& dir,const std::string& id){
 languages.clear();
 try{
  const DWORD attr=GetFileAttributesW(dir.c_str());
  if(attr==INVALID_FILE_ATTRIBUTES||!(attr&FILE_ATTRIBUTE_DIRECTORY)||(attr&FILE_ATTRIBUTE_REPARSE_POINT))return;
  const auto prefix=id+".",suffix=std::string(".json");
  size_t scanned=0;
  for(const auto& entry:std::filesystem::directory_iterator(dir)){
   if(++scanned>512)break;
   const auto wide=entry.path().filename().wstring();
   if(std::any_of(wide.begin(),wide.end(),[](wchar_t c){return c>127;}))continue;
   std::string name;name.reserve(wide.size());for(wchar_t c:wide)name.push_back(static_cast<char>(c));
   if(name.size()<=prefix.size()+suffix.size()||name.compare(0,prefix.size(),prefix)!=0||name.compare(name.size()-suffix.size(),suffix.size(),suffix)!=0)continue;
   const auto code=name.substr(prefix.size(),name.size()-prefix.size()-suffix.size());
   if(!ValidLocale(code)||languages.count(code)||languages.size()>=64)continue;
   std::map<std::string,std::string> entries;LoadOne(entry.path(),entries);
   if(!entries.empty())languages.emplace(code,std::move(entries));
  }
 }catch(...){DQB2Log::Write("Locale: directory could not be enumerated");}
}
const char* Catalog::Tr(const char* key,const char* english)const{
 if(!key)return english?english:"";
 const auto code=ArchiveTrace::EffectiveLocale();
 if(code){auto lang=languages.find(code);if(lang!=languages.end()){auto i=lang->second.find(key);if(i!=lang->second.end())return i->second.c_str();}}
 const auto en=languages.find("en");
 if(en!=languages.end()){auto i=en->second.find(key);if(i!=en->second.end())return i->second.c_str();}
 return english?english:"";
}
void InitializeManager(const std::wstring& modsDir){manager.Load(std::filesystem::path(modsDir)/L"locales","mod_manager");}
const char* Manager(const char* key,const char* english){return manager.Tr(key,english);}
const char* IslandName(const char* english){if(!english)return "";const auto key=std::string("island.")+english;return manager.Tr(key.c_str(),english);}
}
