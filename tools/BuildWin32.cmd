@echo off
setlocal
pushd "%~dp0.." || exit /b 1
if not exist "%COCOS2DX_ROOT%\cocos\CMakeLists.txt" (
    echo Enter the cocos2d-x-4.0 root directory without quotes.
    set /p "COCOS2DX_ROOT=SDK path: "
)
if not exist "%COCOS2DX_ROOT%\cocos\CMakeLists.txt" goto fail
where cmake >nul 2>&1
if not errorlevel 1 goto build
set "FINDER=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%FINDER%" goto fail
for /f "usebackq delims=" %%D in (`""%FINDER%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.CMake.Project -property installationPath"`) do set "VSROOT=%%D"
set "PATH=%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%PATH%"
:build
cmake -S . -B out\win32-v2 -G "Visual Studio 17 2022" -A Win32 -DCMAKE_POLICY_VERSION_MINIMUM=3.5 || goto fail
cmake --build out\win32-v2 --config Release --target ht_package --parallel 4 || goto fail
echo SUCCESS: out\win32-v2\HollowTape-Win32-v2.zip
popd
pause
exit /b 0
:fail
echo FAILED. Check CMake, VS2022 Desktop C++, cocos2d-x 4.0 and the first error above. Do not ship a previous ZIP.
popd
pause
exit /b 1
