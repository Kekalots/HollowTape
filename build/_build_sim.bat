@echo off
rem Balance simulator. Rule layer only, no cocos.
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars32.bat" >nul
set "SDKROOT=C:\Program Files (x86)\Windows Kits\10"
set "SDKVER=10.0.26100.0"
set "INCLUDE=%INCLUDE%;%SDKROOT%\Include\%SDKVER%\ucrt;%SDKROOT%\Include\%SDKVER%\shared;%SDKROOT%\Include\%SDKVER%\um;%SDKROOT%\Include\%SDKVER%\winrt"
set "LIB=%LIB%;%SDKROOT%\Lib\%SDKVER%\ucrt\x86;%SDKROOT%\Lib\%SDKVER%\um\x86"
cd /d "%~dp0.."
cl /nologo /utf-8 /std:c++17 /EHsc /DHT_TEST_BUILD /O2 /W3 /FC /IClasses /Fobuild\obj\ /Febuild\ht_sim.exe "Classes\core\Battle.cpp" "Classes\core\CardTable.cpp" "Classes\core\CharacterTable.cpp" "Classes\core\Economy.cpp" "Classes\core\MapData.cpp" "Classes\core\RelicTable.cpp" "Classes\core\Rewards.cpp" "Classes\core\RunState.cpp" "tests\sim.cpp"
if errorlevel 1 goto :fail
echo SIM_OK
goto :eof
:fail
echo SIM_FAILED
