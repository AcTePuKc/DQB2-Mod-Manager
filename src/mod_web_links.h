#pragma once
#include <string>
#include <string_view>

// Displayed public human-readable HTTPS pages only, never an executable,
// local path, shell command, authentication data, or automatic download.
namespace ModWebLinks {
inline bool Allowed(std::string_view url){
    if(url.empty()||url.size()>240)return false;
    constexpr std::string_view hosts[]={"https://www.nexusmods.com/","https://nexusmods.com/","https://github.com/","https://gitlab.com/"};
    size_t prefix=0;
    for(auto h:hosts)if(url.rfind(h,0)==0){prefix=h.size();break;}
    if(!prefix||prefix==url.size()||url[prefix]=='/')return false;
    for(char c:url.substr(prefix)){
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||
            c=='-'||c=='_'||c=='.'||c=='/'||c=='?'||c=='='||c=='&'||c=='#'))return false;
    }
    if(url.substr(prefix).find("..")!=std::string_view::npos)return false;
    return true;
}
struct Links{std::string homepage,updates;};
}
