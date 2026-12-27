# Builds build\Skinz.toy (32-bit).
#
#   .\build.ps1
#   .\build.ps1 -DepsDir "C:\sdk\skinz-deps"
#
# -DepsDir   RmlUi and FreeType, built as third_party\README.md says; third_party\deps when left out
param([string]$DepsDir)

$ErrorActionPreference = 'Stop'
$root  = $PSScriptRoot
$build = Join-Path $root 'build'

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'Visual Studio with the C++ x86 tools is needed' }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Visual Studio with the C++ x86 tools is needed' }
$vc = Join-Path $vs 'VC\Auxiliary\Build\vcvarsall.bat'

New-Item -ItemType Directory -Force -Path $build | Out-Null

function Invoke-Tool([string]$tool, [string]$toolArgs, [string]$link = '') {
    $rsp = Join-Path $build 'args.rsp'
    [IO.File]::WriteAllText($rsp, $toolArgs, [Text.Encoding]::Default)
    Push-Location $build
    try {
        cmd /c "`"$vc`" x86 >nul 2>&1 && $tool `"@$rsp`" $link 2>&1"
        if ($LASTEXITCODE -ne 0) { throw "$tool failed (exit $LASTEXITCODE)" }
    } finally { Pop-Location }
}

if (-not $DepsDir) { $DepsDir = Join-Path $root 'third_party\deps' }
if (-not (Test-Path "$DepsDir\lib\rmlui.lib")) { throw 'RmlUi and FreeType are not built yet: see third_party\README.md' }

$out = Join-Path $build 'Skinz.toy'
Invoke-Tool 'cl' "/nologo /std:c++17 /EHsc /MT /O2 /W3 /DRMLUI_STATIC_LIB /D_CRT_SECURE_NO_WARNINGS /I`"$root\src`" /I`"$DepsDir\include`" /I`"$DepsDir\include\freetype2`" /LD `"$root\src\skinz.cpp`" /Fo`"$build\\`" /Fd`"$build\\`"" "/link /OUT:`"$out`" /SUBSYSTEM:WINDOWS /DLL rmlui.lib freetype.lib user32.lib gdi32.lib ole32.lib windowscodecs.lib dwmapi.lib /LIBPATH:`"$DepsDir\lib`""
"built $out"
