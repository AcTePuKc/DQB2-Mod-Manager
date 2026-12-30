param(
    [switch]$Install,
    [switch]$ReplaceExistingProxy,
    [switch]$TraceArchives,
    [switch]$TraceSaveStart,
    [switch]$PersistentPreview,
    [switch]$PersistentBeta,
    [int]$PersistentPreviewSlot = -1,
    [switch]$RedirectArchives,
    [string]$GameDir = "C:\Program Files (x86)\Steam\steamapps\common\DRAGON QUEST BUILDERS 2"
)

$ErrorActionPreference = "Stop"
$root   = Split-Path -Parent $MyInvocation.MyCommand.Path
$src    = Join-Path $root "src"
$vendor = Join-Path $root "vendor"
$obj    = Join-Path $root "build\obj"
$out    = Join-Path $root "out"

New-Item -ItemType Directory -Force -Path $obj, $out | Out-Null

# Auto-detect Visual Studio 2019/2022/2026+ (or Build Tools) via vswhere.exe
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vcvars  = $null
if (Test-Path $vswhere) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($vsPath) {
        $cand = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
        if (Test-Path $cand) { $vcvars = $cand }
    }
}
if (-not $vcvars) {
    throw "Could not find Visual Studio C++ x64 tools (vcvars64.bat). Install Visual Studio or VS Build Tools with 'Desktop development with C++'."
}

Write-Host "Using MSVC environment: $vcvars" -ForegroundColor Cyan
# Pin the private C++ ABI to all SDK headers, compiler/toolset and build recipe.
$hashInputs = @(Get-ChildItem -LiteralPath $src -Filter *.h -Recurse -File) + @(Get-Item "$vendor\imgui\imgui.h","$vendor\imgui\imconfig.h","$vendor\json\json.hpp",$PSCommandPath)
$hashText = ($hashInputs | Sort-Object FullName | ForEach-Object { $_.FullName.Substring($root.Length) + ":" + (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash }) -join "`n"
$hashText += "`n" + $vcvars
$hasher=[System.Security.Cryptography.SHA256]::Create()
$companionId=[BitConverter]::ToString($hasher.ComputeHash([Text.Encoding]::UTF8.GetBytes($hashText))).Replace("-","").ToLowerInvariant()
[IO.File]::WriteAllText((Join-Path $obj "companion_build_id.h"),"#pragma once`n#define DQB2_COMPANION_BUILD_ID `"$companionId`"`n")


$traceDefine = if ($RedirectArchives) { "/DDQB2_ENABLE_ARCHIVE_TRACE /DDQB2_ENABLE_ARCHIVE_REDIRECT" } elseif ($TraceArchives) { "/DDQB2_ENABLE_ARCHIVE_TRACE" } else { "" }
if($PersistentBeta -and $PersistentPreview){throw "Choose either the isolated preview or persistent beta."}
if($PersistentBeta -and $PersistentPreviewSlot -ne -1){throw "The beta binds only to independently verified worlds, not a fixed slot."}
if($PersistentBeta){
    if(!$TraceArchives -and !$RedirectArchives){$traceDefine += " /DDQB2_ENABLE_ARCHIVE_TRACE"}
    $TraceSaveStart=$true
    $traceDefine += " /DDQB2_ENABLE_PERSISTENT_PREVIEW /DDQB2_ENABLE_PERSISTENT_BETA"
}
if($TraceSaveStart){$traceDefine += " /DDQB2_ENABLE_SAVE_START_PROBE"}
if($PersistentPreview){if($PersistentPreviewSlot -lt 0 -or $PersistentPreviewSlot -gt 2){throw "Specify one backed-up native test slot: -PersistentPreviewSlot 0, 1, or 2."};if(!$TraceSaveStart -or !$RedirectArchives){throw "PersistentPreview requires both diagnostic save tracing and exact archive profile."};$traceDefine += " /DDQB2_ENABLE_PERSISTENT_PREVIEW /DDQB2_PERSISTENT_PREVIEW_SLOT=$PersistentPreviewSlot"}
$clockOut = Join-Path $out "packages\WorldClock"
$lifeOut=Join-Path $out "packages\VillagerLifeSim"
$questsOut=Join-Path $out "packages\VillagerQuests"
New-Item -ItemType Directory -Force -Path $lifeOut,$questsOut | Out-Null
New-Item -ItemType Directory -Force -Path $clockOut,(Join-Path $clockOut "locales") | Out-Null
$bat = @"
@echo off
call "$vcvars" >nul 2>&1
if errorlevel 1 exit /b 1
cd /d "$obj"

rem Keep assertion source paths relative to build\obj for distribution.
echo [1/3] Compiling MinHook (C)...
cl /nologo /MP /c /O2 /MD /W3 /DNOMINMAX /DWIN32_LEAN_AND_MEAN ^
  /I"..\..\vendor\minhook" /I"..\..\vendor\minhook\hde" ^
  "..\..\vendor\minhook\buffer.c" ^
  "..\..\vendor\minhook\hook.c" ^
  "..\..\vendor\minhook\trampoline.c" ^
  "..\..\vendor\minhook\hde\hde64.c"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /MD /W3 /DMINIZ_NO_ARCHIVE_APIS /DMINIZ_NO_DEFLATE_APIS /DMINIZ_NO_ZLIB_COMPATIBLE_NAMES "..\..\vendor\miniz\miniz.c"
if errorlevel 1 exit /b 1

echo [2/3] Compiling Dear ImGui + DQB2 Mod Manager (C++17)...
cl /nologo /MP /c /O2 /MD /EHsc /std:c++17 /FIrelease_assert.h /W3 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DDQB2_COMPANION_HOST /DIMGUI_USER_CONFIG=\"dqb2_imgui_config.h\" $traceDefine ^
  /I"." /I"..\..\src" /I"..\..\vendor\imgui" /I"..\..\vendor\minhook" /I"..\..\vendor\json" /I"..\..\vendor\miniz" /DMINIZ_NO_ARCHIVE_APIS /DMINIZ_NO_DEFLATE_APIS /DMINIZ_NO_ZLIB_COMPATIBLE_NAMES ^
  "..\..\vendor\imgui\imgui.cpp" ^
  "..\..\vendor\imgui\imgui_draw.cpp" ^
  "..\..\vendor\imgui\imgui_tables.cpp" ^
  "..\..\vendor\imgui\imgui_widgets.cpp" ^
  "..\..\vendor\imgui\imgui_impl_win32.cpp" ^
  "..\..\vendor\imgui\imgui_impl_dx11.cpp" ^
  "..\..\src\logger.cpp" ^
  "..\..\src\proxy.cpp" ^
  "..\..\src\dqb2_memory.cpp" ^
  "..\..\src\overlay.cpp" ^
  "..\..\src\native_chrome.cpp" ^
  "..\..\src\archive_trace.cpp" ^
  "..\..\src\save_start_probe.cpp" ^
  "..\..\src\mod_manager.cpp" ^
  "..\..\src\managed_mods.cpp" ^
  "..\..\src\dependency_resolver.cpp" ^
  "..\..\src\mod_locale.cpp" ^
  "..\..\src\mods\skill_tree_mod.cpp"
if errorlevel 1 exit /b 1

echo [3/3] Linking dinput8.dll...
link /nologo /DLL /OUT:"$out\dinput8.dll" /DEF:"..\..\src\dinput8.def" ^
  buffer.obj hook.obj trampoline.obj hde64.obj ^
  imgui.obj imgui_draw.obj imgui_tables.obj imgui_widgets.obj imgui_impl_win32.obj imgui_impl_dx11.obj ^
  logger.obj proxy.obj dqb2_memory.obj overlay.obj native_chrome.obj archive_trace.obj save_start_probe.obj mod_manager.obj miniz.obj ^
  managed_mods.obj dependency_resolver.obj mod_locale.obj skill_tree_mod.obj ^
  d3d11.lib dxgi.lib user32.lib gdi32.lib winmm.lib bcrypt.lib
if errorlevel 1 exit /b 1

dumpbin /EXPORTS "$out\dinput8.dll" | findstr /C:"DirectInput8Create" >nul
if errorlevel 1 (
  echo ERROR: DirectInput8Create export missing!
  exit /b 1
)
echo [4/4] Building independent World Clock mod...
cl /nologo /LD /O2 /MT /EHsc /std:c++17 /FIrelease_assert.h /W3 /DNOMINMAX /I"..\..\src" /I"..\..\vendor\json" "..\..\packages\WorldClock\world_clock.cpp" /Fe:"$clockOut\world_clock.dll"
if errorlevel 1 exit /b 1
dumpbin /EXPORTS "$clockOut\world_clock.dll" | findstr /C:"DQB2Mod_QueryV1" >nul
if errorlevel 1 exit /b 1
echo [5/6] Building independent Life Sim companion...
cl /nologo /LD /O2 /MD /EHsc /std:c++17 /FIrelease_assert.h /W3 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DDQB2_COMPANION_PLUGIN /DIMGUI_USER_CONFIG=\"dqb2_imgui_config.h\" /I"." /I"..\..\src" /I"..\..\vendor\imgui" /I"..\..\vendor\json" "..\..\packages\VillagerLifeSim\entry.cpp" "..\..\src\mods\villager_life_sim.cpp" "..\..\src\mods\villager_dialogue.cpp" "..\..\src\mods\villager_dialogue_expanded.cpp" "$out\dinput8.lib" user32.lib /Fe:"$lifeOut\villager_life_sim.dll"
if errorlevel 1 exit /b 1
echo [6/6] Building independent Quests companion...
cl /nologo /LD /O2 /MD /EHsc /std:c++17 /FIrelease_assert.h /W3 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DDQB2_COMPANION_PLUGIN /DIMGUI_USER_CONFIG=\"dqb2_imgui_config.h\" /I"." /I"..\..\src" /I"..\..\vendor\imgui" /I"..\..\vendor\json" "..\..\packages\VillagerQuests\entry.cpp" "..\..\src\mods\villager_quests_mod.cpp" "..\..\src\mods\villager_quest_catalog.cpp" "..\..\src\mods\villager_dialogue.cpp" "..\..\src\mods\villager_dialogue_expanded.cpp" "$out\dinput8.lib" user32.lib /Fe:"$questsOut\villager_quests.dll"
if errorlevel 1 exit /b 1
echo Build OK: core and three independent packages
"@

$batPath = Join-Path $root "build\run_build.cmd"
[System.IO.File]::WriteAllText($batPath, $bat)
cmd /c "`"$batPath`""
if ($LASTEXITCODE -ne 0) { throw "Build failed with exit code $LASTEXITCODE" }

New-Item -ItemType Directory -Force -Path (Join-Path $out "packages\ManagerLocales") | Out-Null
Copy-Item (Join-Path $root "packages\ManagerLocales\mod_manager.bg.json") (Join-Path $out "packages\ManagerLocales") -Force
Copy-Item (Join-Path $root "packages\WorldClock\manifest.json") $clockOut -Force
Copy-Item (Join-Path $root "packages\VillagerLifeSim\manifest.json") $lifeOut -Force
Copy-Item (Join-Path $root "packages\VillagerQuests\manifest.json") $questsOut -Force
Copy-Item (Join-Path $root "packages\VillagerLifeSim\locales") $lifeOut -Recurse -Force
Copy-Item (Join-Path $root "packages\VillagerQuests\locales") $questsOut -Recurse -Force
Copy-Item (Join-Path $root "packages\WorldClock\locales\time_and_clock.bg.json") (Join-Path $clockOut "locales") -Force

if ($Install) {
    # Developer-only installation of the proxy, not bundled packages or game data.
    $game = (Resolve-Path -LiteralPath $GameDir -ErrorAction Stop).Path
    if (!(Test-Path -LiteralPath (Join-Path $game 'DQB2_EU.exe') -PathType Leaf)) {
        throw 'Select a DQB2 EU game directory.'
    }
    if (Get-Process -Name 'DQB2*' -ErrorAction SilentlyContinue) {
        throw 'Close all DQB2 editions before installing.'
    }
    $source = Join-Path $out 'dinput8.dll'
    $target = Join-Path $game 'dinput8.dll'
    $expected = (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash
    if (Test-Path -LiteralPath $target) {
        $entry=Get-Item -LiteralPath $target
        if($entry.PSIsContainer -or ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint)){throw 'Refusing a linked or non-file proxy target.'}
        $previous=(Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash
        if($previous -eq $expected){Write-Host 'Proxy already matches this build.';return}
        if(!$ReplaceExistingProxy){throw 'A different dinput8.dll is installed. Back it up and explicitly use -ReplaceExistingProxy to replace it.'}
        $backupDir=Join-Path $out ('install-backups\'+[Guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Path $backupDir -ErrorAction Stop | Out-Null
        $backup=Join-Path $backupDir 'dinput8.dll'
        Copy-Item -LiteralPath $target -Destination $backup -ErrorAction Stop
        if((Get-FileHash -LiteralPath $backup -Algorithm SHA256).Hash -ne $previous){throw 'Backup verification failed.'}
    }
    $temp=Join-Path $game ('dinput8.install.'+[Guid]::NewGuid().ToString('N')+'.tmp')
    Copy-Item -LiteralPath $source -Destination $temp -ErrorAction Stop
    if((Get-FileHash -LiteralPath $temp -Algorithm SHA256).Hash -ne $expected){throw 'Staged hash mismatch.'}
    if(Get-Process -Name 'DQB2*' -ErrorAction SilentlyContinue){throw 'Game started during staging; no proxy replaced.'}
    if(Test-Path -LiteralPath $target){
        if(!$ReplaceExistingProxy -or !$previous -or (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $previous){throw 'Target changed while staging.'}
        [IO.File]::Replace($temp,$target,$null,$true)
    }else{
        [IO.File]::Move($temp,$target)
    }
    if((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $expected){throw 'Installed proxy verification failed; restore verified backup.'}
    Write-Host "Installed developer proxy to $game" -ForegroundColor Green
}
