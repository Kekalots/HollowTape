@echo off
rem Build rule layer + tests only. Does not touch cocos.
rem vsdevcmd's SDK probe fails on this machine, so the SDK paths are appended by hand.
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars32.bat" >nul
set "SDKROOT=C:\Program Files (x86)\Windows Kits\10"
set "SDKVER=10.0.26100.0"
set "INCLUDE=%INCLUDE%;%SDKROOT%\Include\%SDKVER%\ucrt;%SDKROOT%\Include\%SDKVER%\shared;%SDKROOT%\Include\%SDKVER%\um;%SDKROOT%\Include\%SDKVER%\winrt"
set "LIB=%LIB%;%SDKROOT%\Lib\%SDKVER%\ucrt\x86;%SDKROOT%\Lib\%SDKVER%\um\x86"
cd /d "%~dp0.."
if not exist build\obj mkdir build\obj
cl /nologo /utf-8 /std:c++17 /EHsc /DHT_TEST_BUILD /W3 /FC /IClasses /Fobuild\obj\ /Febuild\ht_tests.exe "Classes\core\Battle.cpp" "Classes\core\CardTable.cpp" "Classes\core\CharacterTable.cpp" "Classes\core\Economy.cpp" "Classes\core\EventTable.cpp" "Classes\core\MapData.cpp" "Classes\core\RelicTable.cpp" "Classes\core\Rewards.cpp" "Classes\core\RunState.cpp" "Classes\core\RunHistory.cpp" "tests\main.cpp"
if errorlevel 1 goto :fail
echo BUILD_OK
goto :eof
:fail
echo BUILD_FAILED
