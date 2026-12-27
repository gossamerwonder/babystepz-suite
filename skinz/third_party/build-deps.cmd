@echo off
rem Build FreeType (static, x86, no optional deps) then RmlUi (static, x86, no samples).
setlocal
call "%~dp0env.cmd"
set "S=%~dp0"

cmake -S "%S%freetype-src" -B "%S%build-ft" -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_INSTALL_PREFIX="%S%deps" -DBUILD_SHARED_LIBS=OFF ^
  -DCMAKE_POLICY_DEFAULT_CMP0091=NEW -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded ^
  -DFT_DISABLE_ZLIB=ON -DFT_DISABLE_BZIP2=ON -DFT_DISABLE_PNG=ON ^
  -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_BROTLI=ON || exit /b 1
cmake --build "%S%build-ft" || exit /b 1
cmake --install "%S%build-ft" || exit /b 1
echo FREETYPE OK
