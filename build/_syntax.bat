@echo off
rem Syntax check for the scene/ui layer. /Zs parses only, no object files.
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars32.bat" >nul
set "SDKROOT=C:\Program Files (x86)\Windows Kits\10"
set "SDKVER=10.0.26100.0"
set "INCLUDE=%INCLUDE%;%SDKROOT%\Include\%SDKVER%\ucrt;%SDKROOT%\Include\%SDKVER%\shared;%SDKROOT%\Include\%SDKVER%\um;%SDKROOT%\Include\%SDKVER%\winrt"
set "LIB=%LIB%;%SDKROOT%\Lib\%SDKVER%\ucrt\x86;%SDKROOT%\Lib\%SDKVER%\um\x86"
cd /d "%~dp0.."
set "ENG=C:\Users\a\Desktop\cocos2d-x-4.0"
set "GLEW=%ENG%\external\win32-specific\gles\include\OGLES"
cl /nologo /utf-8 /std:c++17 /EHsc /W3 /Zs /D_WINDOWS /DWIN32 /IClasses /I"%ENG%" /I"%ENG%\cocos" /I"%ENG%\cocos\platform\win32" /I"%ENG%\extensions" /I"%GLEW%" /I"%ENG%\external" /I"%ENG%\external\glfw3\include\win32" "Classes\core\MapData.cpp" "Classes\core\Battle.cpp" "Classes\scenes\MapScene.cpp" "Classes\scenes\StartScene.cpp" "Classes\scenes\RewardScene.cpp" "Classes\scenes\BattleScene.cpp" "Classes\scenes\RestScene.cpp" "Classes\scenes\EventScene.cpp" "Classes\scenes\PassageScene.cpp" "Classes\scenes\ShopScene.cpp" "Classes\scenes\CharacterSelectScene.cpp" "Classes\scenes\HistoryScene.cpp" "Classes\scenes\CoopLobbyScene.cpp" "Classes\scenes\RunContext.cpp" "Classes\ui\UIKit.cpp" "Classes\ui\CardView.cpp" "Classes\ui\CardArtwork.cpp" "Classes\ui\DeckOverlay.cpp" "Classes\ui\DeckList.cpp" "Classes\ui\RelicBar.cpp" "Classes\audio\AudioManager.cpp" "Classes\coop\CoopSession.cpp" "Classes\coop\CoopContext.cpp" "Classes\net\Message.cpp" "Classes\net\Socket.cpp" "Classes\net\NetPeer.cpp" "Classes\net\GameProtocol.cpp" "Classes\AppDelegate.cpp"
if errorlevel 1 goto :fail
echo SYNTAX_OK
goto :eof
:fail
echo SYNTAX_FAILED
