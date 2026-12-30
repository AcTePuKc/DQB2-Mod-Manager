#pragma once
#include <map>
#include <string>
#include <filesystem>
namespace ModLocale {
class Catalog {
 public:
 void Load(const std::filesystem::path& directory,const std::string& id);
 const char* Tr(const char* key,const char* english) const;
 private:
 std::map<std::string,std::map<std::string,std::string>> languages;
};
void InitializeManager(const std::wstring& modsDir);
const char* Manager(const char* key,const char* english);
const char* IslandName(const char* english);
}
