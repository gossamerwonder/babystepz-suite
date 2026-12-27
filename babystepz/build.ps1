# Builds build\!Babystepz.toy (32-bit).
#
#   .\build.ps1 -GameDir "C:\Games\Babyz" -WebView2Dir "C:\sdk\webview2"
#
# -GameDir       a Babyz folder; the walking animation is made from its Resource\BabyzRez.dll
# -WebView2Dir   a folder with WebView2.h, WebView2EnvironmentOptions.h and the x86 WebView2LoaderStatic.lib
param([Parameter(Mandatory)][string]$GameDir, [Parameter(Mandatory)][string]$WebView2Dir)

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

$GameDir = (Resolve-Path $GameDir).Path
$WebView2Dir = (Resolve-Path $WebView2Dir).Path

$walk = Join-Path $build 'walkpack'
& python (Join-Path $root 'tools\gen_walkpack.py') --game $GameDir --out $walk
if ($LASTEXITCODE -ne 0) { throw 'gen_walkpack.py failed' }

$pza = Join-Path $root 'petzaport'
$embed = @(
    "emotion_map.txt=$root\derived\emotion_map.txt"
    "memoryz.ini=$root\defaults\memoryz.ini"
    "baby_dirty.bmp=$root\art\baby_dirty.bmp"
    "food_splat_small.bmp=$root\art\food_splat_small.bmp"
    "food_splat_medium.bmp=$root\art\food_splat_medium.bmp"
    "food_splat_large.bmp=$root\art\food_splat_large.bmp"
    "babybar.txt=$root\art\babybar\babybar.txt"
    "babybar.png=$root\art\babybar\babybar.png"
    "petzaport.ini=$pza\defaults\petzaport.ini"
)
if (Test-Path "$pza\data\PetzAHelp.chm") { $embed += "PetzAHelp.chm=$pza\data\PetzAHelp.chm" }
$embed += 'AdoptCntr.png', 'BackYard.png', 'Beach.png', 'FamilyRoom.png', 'familytree.gif', 'familytree2.bmp', 'Knight.png', 'OldWest.png' | ForEach-Object { "$_=$pza\data\$_" }
& python (Join-Path $root 'tools\gen_embedded.py') --out (Join-Path $build 'embedded.rc') $embed --glob (Join-Path $walk 'memoryz_walk*.scp') --glob (Join-Path $walk 'memoryz_walk*.bhd') --glob (Join-Path $walk 'memoryz_walk*.bdt')
if ($LASTEXITCODE -ne 0) { throw 'gen_embedded.py failed' }

function Build-Resource([string]$rc, [string]$res) {
    cmd /c "`"$vc`" x86 >nul 2>&1 && rc /nologo /i `"$root\src`" /fo `"$build\$res`" `"$rc`" 2>&1"
    if ($LASTEXITCODE -ne 0) { throw "rc failed on $rc" }
}
Build-Resource "$build\embedded.rc" 'embedded.res'
Build-Resource "$root\src\settingsdlg.rc" 'settingsdlg.res'
Build-Resource "$root\BabyBook-web\window\src\bookwindow.rc" 'babybook_part.res'
Build-Resource "$root\Planner-web\window\src\plannerwindow.rc" 'planner_part.res'

foreach ($p in 'babybook', 'planner') {
    Invoke-Tool 'cl' "/nologo /c /MT /O2 /EHsc /W4 /wd4100 /wd4505 /std:c++17 /utf-8 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /external:I `"$WebView2Dir`" /external:W0 `"$root\parts\${p}_part.cpp`" /Fo`"$build\${p}_part.obj`""
}

$sources = @(
    'src\memoryz.cpp'
    'src\anyscenes.cpp'
    'src\dressroom.cpp'
    'src\missingtoys.cpp'
    'src\patch.cpp'
    'src\trace.cpp'
    'src\board.cpp'
    'src\learn.cpp'
    'src\conceptclass.cpp'
    'src\toyscan.cpp'
    'src\favpick.cpp'
    'src\hate.cpp'
    'src\satisfy.cpp'
    'src\bytepatch.cpp'
    'src\crystub.cpp'
    'src\emotion.cpp'
    'src\social.cpp'
    'src\lists.cpp'
    'src\food.cpp'
    'src\goalpref.cpp'
    'src\mood.cpp'
    'src\voiceprobe.cpp'
    'src\motionprobe.cpp'
    'src\walkpack.cpp'
    'src\walkmain.cpp'
    'src\walkstage.cpp'
    'src\voicehost.cpp'
    'src\reach.cpp'
    'src\encounter.cpp'
    'src\likepull.cpp'
    'src\inplace.cpp'
    'src\tastestore.cpp'
    'src\flavor.cpp'
    'src\flavordraw.cpp'
    'src\loadprobe.cpp'
    'src\readerguard.cpp'
    'src\loadguard.cpp'
    'src\adoptcap.cpp'
    'src\areafix.cpp'
    'src\selffeed.cpp'
    'src\fetch.cpp'
    'src\behreg.cpp'
    'src\moodhist.cpp'
    'src\traits.cpp'
    'src\traitslnz.cpp'
    'src\nature.cpp'
    'src\babystepzmenu.cpp'
    'src\homeacts.cpp'
    'src\poopgate.cpp'
    'src\critters.cpp'
    'src\closetsort.cpp'
    'src\closettags.cpp'
    'src\adjheal.cpp'
    'src\aggro.cpp'
    'src\skills.cpp'
    'src\goalneeds.cpp'
    'src\infant.cpp'
    'src\infantstay.cpp'
    'src\favstore.cpp'
    'src\dirt.cpp'
    'src\dirtlook.cpp'
    'src\splat.cpp'
    'src\splatpal.cpp'
    'src\nurture.cpp'
    'src\comfort.cpp'
    'src\options.cpp'
    'src\embedded.cpp'
    'build\embedded.res'
    'src\settingscore.cpp'
    'src\settingsdlg.cpp'
    'src\seasons.cpp'
    'src\night.cpp'
    'src\nightscene.cpp'
    'src\scenemark.cpp'
    'src\scenelook.cpp'
    'src\waitlist.cpp'
    'src\roomswap.cpp'
    'build\settingsdlg.res'
    'src\babybar.cpp'
    'src\barlayout.cpp'
    'src\barpacks.cpp'
    'src\bargame.cpp'
    'src\barmenus.cpp'
    'src\roompics.cpp'
    'src\babywin.cpp'
    'src\gameopts.cpp'
    'src\foreignset.cpp'
    'src\brightzset.cpp'
    'src\oldtoys.cpp'
    'src\brainsliders.cpp'
    'src\runawayguard.cpp'
    'src\suckleprobe.cpp'
    'src\holdhand.cpp'
    'src\dropgrab.cpp'
    'src\menubar.cpp'
    'src\photodlg.cpp'
    'src\handoff.cpp'
    'src\infantplay.cpp'
    'src\liedown.cpp'
    'src\lieplay.cpp'
    'src\lielook.cpp'
    'src\landfix.cpp'
    'src\smallpic.cpp'
    'src\scroll.cpp'
    'src\crop.cpp'
    'src\lielash.cpp'
    'petzaport\src\petzaport.cpp'
    'petzaport\src\petzaoff.cpp'
    'petzaport\src\bigscenes.cpp'
    'petzaport\src\petzacheck.cpp'
    'petzaport\src\conflicts.cpp'
    'petzaport\src\pzform.cpp'
    'petzaport\src\petzawin.cpp'
    'petzaport\src\images.cpp'
    'petzaport\src\profiles.cpp'
    'petzaport\src\profilewin.cpp'
    'petzaport\src\camera.cpp'
    'petzaport\src\module.cpp'
)
$inputs = ($sources | ForEach-Object { "`"$root\$_`"" }) -join ' '
$inputs += " `"$build\babybook_part.obj`" `"$build\babybook_part.res`" `"$build\planner_part.obj`" `"$build\planner_part.res`""
$libs = "user32.lib gdi32.lib advapi32.lib `"$WebView2Dir\WebView2LoaderStatic.lib`" ole32.lib shell32.lib shlwapi.lib version.lib psapi.lib bcrypt.lib uuid.lib"
$out = Join-Path $build '!Babystepz.toy'
Invoke-Tool 'cl' "/nologo /std:c++17 /EHsc /MT /O2 /W3 /D_CRT_SECURE_NO_WARNINGS /I`"$root\src`" /MP /LD $inputs /Fo`"$build\\`" /Fd`"$build\\`"" "/link /OUT:`"$out`" /SUBSYSTEM:WINDOWS /DLL $libs"
"built $out"
