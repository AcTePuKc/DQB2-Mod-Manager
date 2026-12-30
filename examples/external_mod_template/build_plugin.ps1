$ErrorActionPreference = "Stop"
$dir = Split-Path -Parent $MyInvocation.MyCommand.Path

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vcvars  = $null
if (Test-Path $vswhere) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($vsPath) {
        $cand = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
        if (Test-Path $cand) { $vcvars = $cand }
    }
}
if (-not $vcvars) { throw "Could not locate Visual Studio x64 C++ tools (vcvars64.bat)." }

$cmd = "call `"$vcvars`" >nul 2>&1 && cl /nologo /O2 /MT /EHsc /std:c++17 /W3 /LD `"$dir\my_dqb2_mod.cpp`" /Fe:`"$dir\MyDQB2Mod.dll`""
cmd /c $cmd
if ($LASTEXITCODE -ne 0) { throw "Plugin build failed." }
Write-Host "Built external plugin: $dir\MyDQB2Mod.dll" -ForegroundColor Green
Write-Host "Install MyDQB2Mod.dll and manifest.json together in <DQB2>\mods\ExampleCommunity\, then explicitly enable the trusted plugin." -ForegroundColor Yellow
