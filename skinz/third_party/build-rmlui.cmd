@echo off
rem Build RmlUi core (static, x86, static CRT, no samples) against the FreeType in deps\.
setlocal
call "%~dp0env.cmd"
set "S=%~dp0"

rem Apply patches\rmlui-6.3-skinz.patch to the pinned clone unless it is already applied (see README.md).
set "GIT=git"
where git >nul 2>&1 || set "GIT=C:\Program Files\Git\cmd\git.exe"
"%GIT%" -C "%S%rmlui-src" apply --reverse --check "%S%patches\rmlui-6.3-skinz.patch" >nul 2>&1
if errorlevel 1 (
  "%GIT%" -C "%S%rmlui-src" apply "%S%patches\rmlui-6.3-skinz.patch" || (echo RMLUI PATCH FAILED & exit /b 1)
  echo applied rmlui-6.3-skinz.patch
)

cmake -S "%S%rmlui-src" -B "%S%build-rml" -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_INSTALL_PREFIX="%S%deps" -DCMAKE_PREFIX_PATH="%S%deps" ^
  -DBUILD_SHARED_LIBS=OFF -DCMAKE_POLICY_DEFAULT_CMP0091=NEW -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded ^
  -DRMLUI_SAMPLES=OFF -DRMLUI_BACKEND=native -DRMLUI_FONT_ENGINE=freetype ^
  -DRMLUI_PRECOMPILED_HEADERS=OFF || exit /b 1
cmake --build "%S%build-rml" || exit /b 1
cmake --install "%S%build-rml" || exit /b 1
echo RMLUI OK
