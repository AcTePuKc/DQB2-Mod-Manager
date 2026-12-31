param([string]$GameExe)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$vs){throw 'MSVC x64 compiler not found'}
$vcvars=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$out=Join-Path $root ('build\loader-probes-'+[Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $out | Out-Null
function Compile([string]$name,[string]$compilerArgs){
    $cmd=Join-Path $out ($name+'.cmd')
    @"
@echo off
call "$vcvars" >nul 2>&1
if errorlevel 1 exit /b 1
cl /nologo /MD /EHsc /std:c++17 $compilerArgs
exit /b %errorlevel%
"@ | Set-Content -LiteralPath $cmd -Encoding ascii
    & cmd.exe /d /c $cmd
    if($LASTEXITCODE -ne 0){throw "Compile failed: $name"}
}
& "$PSScriptRoot\run_save_revision_probes.ps1"
# Standalone ImGui regression: startup and runtime lists share a finite window.
$imguiArgs='/O2 /DNOMINMAX /I"'+$root+'\src" /I"'+$root+'\vendor\imgui"'
foreach($file in @('imgui.cpp','imgui_draw.cpp','imgui_widgets.cpp','imgui_tables.cpp')){
    $imguiArgs+=' "'+$root+'\vendor\imgui\'+$file+'"'
}
Compile 'mod_startup_list_probe' ($imguiArgs+' "'+$PSScriptRoot+'\mod_startup_list_probe.cpp" /Fo"'+$out+'\\" /Fe"'+$out+'\mod_startup_list_probe.exe"')
& (Join-Path $out 'mod_startup_list_probe.exe')
if($LASTEXITCODE -ne 0){throw 'Probe failed: mod_startup_list_probe'}
Compile 'persistent_consent_backup_probe' ('/W4 /WX /DNOMINMAX /I"'+$root+'\src" "'+$PSScriptRoot+'\persistent_consent_backup_probe.cpp" /Fo"'+$out+'\\" /Fe"'+$out+'\persistent_consent_backup_probe.exe"')
& (Join-Path $out 'persistent_consent_backup_probe.exe') (Join-Path $out 'consent-backup-synthetic')
if($LASTEXITCODE -ne 0){throw 'Probe failed: persistent_consent_backup_probe'}
Compile 'save_recovery_apply_probe' ('/W4 /WX /DNOMINMAX /I"'+$root+'\src" "'+$PSScriptRoot+'\save_recovery_apply_probe.cpp" /Fo"'+$out+'\\" /Fe"'+$out+'\save_recovery_apply_probe.exe"')
& (Join-Path $out 'save_recovery_apply_probe.exe') (Join-Path $out 'recovery-apply-synthetic')
if($LASTEXITCODE -ne 0){throw 'Probe failed: save_recovery_apply_probe'}



foreach($name in @('local_json_store_probe','game_profile_probe','save_trace_probe','room_archive_probe')){
    $extra=if($name -in @('save_trace_probe','room_archive_probe')){' "'+$root+'\src\logger.cpp"'}else{''}
    Compile $name ('/W4 /WX "'+$PSScriptRoot+'\'+$name+'.cpp"'+$extra+' /Fo"'+$out+'\\" /Fe"'+$out+'\'+$name+'.exe"')
    $exe=Join-Path $out ($name+'.exe')
    if($name -eq 'game_profile_probe'){
        if($GameExe){& $exe (Join-Path $out 'wrong-profile.exe') $GameExe}
        else{& $exe (Join-Path $out 'wrong-profile.exe')}
    }else{& $exe (Join-Path $out ($name+'-synthetic'))}
    if($LASTEXITCODE -ne 0){throw "Probe failed: $name"}
}
Compile 'localization_pack_probe' ('/W4 /WX "'+$PSScriptRoot+'\localization_pack_probe.cpp" /Fo"'+$out+'\\" /Fe"'+$out+'\localization_pack_probe.exe"')
& (Join-Path $out 'localization_pack_probe.exe') (Join-Path $out 'language-packs-synthetic')
if($LASTEXITCODE -ne 0){throw 'Probe failed: localization_pack_probe'}
Compile 'room_labels_probe' ('/utf-8 /W4 /WX "'+$PSScriptRoot+'\room_labels_probe.cpp" /Fo"'+$out+'\\" /Fe"'+$out+'\room_labels_probe.exe"')
& (Join-Path $out 'room_labels_probe.exe') (Join-Path $out 'room-labels-synthetic') (Join-Path $root 'docs\room-labels.example.json')
if($LASTEXITCODE -ne 0){throw 'Probe failed: room_labels_probe'}
Compile 'battle_pack_probe' ('/W4 /WX /DNOMINMAX /DWIN32_LEAN_AND_MEAN "'+$PSScriptRoot+'\battle_pack_probe.cpp" /Fo"'+$out+'\\" /Fe"'+$out+'\battle_pack_probe.exe"')
& (Join-Path $out 'battle_pack_probe.exe') (Join-Path $out 'battle-packs-synthetic') (Join-Path $root 'docs\room-labels.example.json')
if($LASTEXITCODE -ne 0){throw 'Probe failed: battle_pack_probe'}
Compile 'battle_texture_probe' ('/W4 /WX /DNOMINMAX /DWIN32_LEAN_AND_MEAN "'+$PSScriptRoot+'\battle_texture_probe.cpp" /Fo"'+$out+'\\" /Fe"'+$out+'\battle_texture_probe.exe"')
& (Join-Path $out 'battle_texture_probe.exe') (Join-Path $out 'battle-texture-synthetic')
if($LASTEXITCODE -ne 0){throw 'Probe failed: battle_texture_probe'}
$localeArgs='/W4 /WX /DNOMINMAX /I"'+$root+'\src" /I"'+$root+'\vendor\json" "'+$PSScriptRoot+'\mod_locale_probe.cpp" "'+$root+'\src\mod_locale.cpp" "'+$root+'\src\logger.cpp"'
Compile 'mod_locale_probe' ($localeArgs+' /Fo"'+$out+'\\" /Fe"'+$out+'\mod_locale_probe.exe"')
& (Join-Path $out 'mod_locale_probe.exe') (Join-Path $out 'locale-synthetic')
if($LASTEXITCODE -ne 0){throw 'Probe failed: mod_locale_probe'}
Compile 'mod_web_links_probe' ('/W4 /WX "'+$PSScriptRoot+'\mod_web_links_probe.cpp" /Fo"'+$out+'\\" /Fe"'+$out+'\mod_web_links_probe.exe"')
& (Join-Path $out 'mod_web_links_probe.exe')
if($LASTEXITCODE -ne 0){throw 'Probe failed: mod_web_links_probe'}
# Exercise real durable runtime against disposable synthetic files and controls.
$previewArgs='/W4 /WX /wd4100 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I"'+$root+'\src" /I"'+$root+'\vendor\json" /I"'+$root+'\vendor\imgui" "'+$PSScriptRoot+'\persistent_preview_runtime_probe.cpp"'
Compile 'persistent_preview_runtime_probe' ($previewArgs+' /Fo"'+$out+'\\" /Fe"'+$out+'\persistent_preview_runtime_probe.exe"')
& (Join-Path $out 'persistent_preview_runtime_probe.exe') (Join-Path $out 'preview-runtime-synthetic')
if($LASTEXITCODE -ne 0){throw 'Probe failed: persistent_preview_runtime_probe'}
# Synthetic candidate wrapper passes all arguments unchanged to a mock.
$probeArgs='/W4 /WX /I"'+$root+'\vendor\minhook" "'+$PSScriptRoot+'\save_start_passthrough_probe.cpp" "'+$root+'\src\logger.cpp"'
foreach($obj in @('buffer.obj','hook.obj','trampoline.obj','hde64.obj')){$probeArgs+=' "'+$root+'\build\obj\'+$obj+'"'}
Compile 'save_start_passthrough_probe' ($probeArgs+' /Fo"'+$out+'\\" /Fe"'+$out+'\save_start_passthrough_probe.exe"')
& (Join-Path $out 'save_start_passthrough_probe.exe')
if($LASTEXITCODE -ne 0){throw 'Probe failed: save_start_passthrough_probe'}
# All native test DLLs stay in disposable build/, not release out/.
foreach($required in @('out\dinput8.dll','out\dinput8.lib','build\obj\companion_build_id.h')){
    if(!(Test-Path -LiteralPath (Join-Path $root $required))){throw 'Build the matching core and companion packages before running these probes.'}
}
Copy-Item -LiteralPath "$root\out\dinput8.dll" -Destination $out
Copy-Item -LiteralPath "$root\out\packages" -Destination $out -Recurse
Compile 'legacy_dll_probe' ('/LD "'+$PSScriptRoot+'\legacy_dll_probe.cpp" /Fo"'+$out+'\\" /Fe"'+$out+'\legacy_dll_probe.dll"')
$includes='/DNOMINMAX /DWIN32_LEAN_AND_MEAN /DDQB2_COMPANION_PLUGIN /DIMGUI_USER_CONFIG=\"dqb2_imgui_config.h\" /I"'+$root+'\build\obj" /I"'+$root+'\src" /I"'+$root+'\vendor\imgui" /I"'+$root+'\vendor\json"'
foreach($name in @('companion_plugin_probe','title_panel_preference_probe')){
    Compile $name ('/O2 /W3 '+$includes+' "'+$PSScriptRoot+'\'+$name+'.cpp" "'+$root+'\out\dinput8.lib" /Fo"'+$out+'\\" /Fe"'+$out+'\'+$name+'.exe"')
    Push-Location $out
    try{& (Join-Path $out ($name+'.exe')) (Join-Path $out ($name+'-synthetic'));if($LASTEXITCODE -ne 0){throw "Probe failed: $name"}}finally{Pop-Location}
}
$clockArgs='/W3 /DNOMINMAX /I"'+$root+'\src" /I"'+$root+'\vendor\json" "'+$PSScriptRoot+'\world_clock_plugin_probe.cpp" "'+$root+'\src\mod_locale.cpp" "'+$root+'\src\logger.cpp"'
Compile 'world_clock_plugin_probe' ($clockArgs+' /Fo"'+$out+'\\" /Fe"'+$out+'\world_clock_plugin_probe.exe"')
& (Join-Path $out 'world_clock_plugin_probe.exe') (Join-Path $root 'out\packages\WorldClock') (Join-Path $root 'packages\ManagerLocales')
if($LASTEXITCODE -ne 0){throw 'Probe failed: world_clock_plugin_probe'}
Write-Host 'All loader safety probes passed. No native saves or installed game files were changed.'
