#include "../src/mod_web_links.h"
#include <cassert>
#include <cstdio>
int main(){
 using ModWebLinks::Allowed;
 assert(Allowed("https://www.nexusmods.com/dragonquestbuilders2/mods/9"));
 assert(Allowed("https://github.com/example/repo/releases"));
 assert(Allowed("https://gitlab.com/example/repo/-/releases"));
 for(const auto* bad:{"http://github.com/x","file:///C:/foo","javascript:alert(1)","https://github.com.evil.com/x","https://github.com" "@evil.invalid/x","https://github.com//evil","https://github.com/a%0d%0a","https://github.com/a/../b","https://github.com/a\\evil","https://github.com/a b"})assert(!Allowed(bad));
 std::puts("PASS: explicit allowlisted HTTPS mod pages; protocol, spoofed-host and path rejection");
}
