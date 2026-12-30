param()
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'MSVC x64 compiler not found' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$out = Join-Path $root ('build\save-revision-probes-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $out | Out-Null
foreach ($name in @('save_revision_tracker_probe','save_load_tracker_probe','save_revision_catalog_probe','save_revision_catalog_file_probe','save_session_coordinator_probe')) {
    $src = Join-Path $PSScriptRoot ($name + '.cpp')
    $compile = Join-Path $out ($name + '.cmd')
    $exe = Join-Path $out ($name + '.exe')
    $obj = Join-Path $out ($name + '.obj')
    @"
@echo off
call "$vcvars" >nul 2>&1
if errorlevel 1 exit /b 1
cl /nologo /W4 /WX /std:c++17 /EHsc /MD "$src" /Fo"$obj" /Fe"$exe"
exit /b %errorlevel%
"@ | Set-Content -LiteralPath $compile -Encoding ascii
    & cmd.exe /d /c $compile
    if ($LASTEXITCODE -ne 0) { throw "Compilation failed: $name" }
    if ($name -eq 'save_revision_catalog_file_probe') { & $exe (Join-Path $out 'synthetic-state') }
    else { & $exe }
    if ($LASTEXITCODE -ne 0) { throw "Probe failed: $name" }
}
Write-Host 'All five save revision probes passed. No game files used.'
