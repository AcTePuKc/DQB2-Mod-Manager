#pragma once
#include "mod_manager.h"
#include "mod_web_links.h"
std::vector<std::unique_ptr<IDQB2Mod>> DiscoverManagedMods(const std::wstring& modsDir);
ModWebLinks::Links GetManagedModLinks(const IDQB2Mod* mod);
std::string GetManagedConsentIdentity(const IDQB2Mod* mod);
