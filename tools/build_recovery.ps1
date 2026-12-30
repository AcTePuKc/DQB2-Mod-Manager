$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$vswhere=Join-Path ([Environment]::GetEnvironmentVariable('ProgramFiles(x86)')) 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$vs){throw 'MSVC x64 compiler not found'}
$vc=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$obj=Join-Path $root 'build\recovery-tool'
$out=Join-Path $root 'out'
New-Item -ItemType Directory -Force -Path $obj,$out|Out-Null
$cmd=Join-Path $obj 'compile.cmd'
@"
@echo off
call "$vc" >nul 2>&1
if errorlevel 1 exit /b 1
cd /d "$root" || exit /b 1
cl /nologo /MT /O2 /EHsc /std:c++17 /FIrelease_assert.h /W4 /WX /DNOMINMAX /I"src" "tools\save_recovery.cpp" /Fo"$obj\\" /Fe"$out\DQB2-Save-Recovery.exe"
exit /b %errorlevel%
"@ | Set-Content -LiteralPath $cmd -Encoding ascii
& cmd.exe /d /c $cmd
if($LASTEXITCODE -ne 0){throw 'Recovery application build failed'}
Write-Host 'Built standalone offline DQB2-Save-Recovery.exe. No game files touched.'
