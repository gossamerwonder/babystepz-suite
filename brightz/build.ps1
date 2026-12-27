# Builds build\Brightz.toy (32-bit).
#
#   .\build.ps1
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

$out = Join-Path $build 'Brightz.toy'
Invoke-Tool 'cl' "/nologo /LD /MT /O2 /GS- /W4 /D_CRT_SECURE_NO_WARNINGS `"$root\src\brightz.c`" `"$root\src\bzpng.c`" /I`"$root\src`" /Fo`"$build\\`" /Fd`"$build\\`"" "/link /OUT:`"$out`" /SUBSYSTEM:WINDOWS /DLL kernel32.lib user32.lib gdi32.lib"
"built $out"
