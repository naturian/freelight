@echo off
rem Baut Freelight mit Visual Studio (statt MinGW). "bauen.bat test" baut die Tests.
set PATH=%SystemRoot%\System32;%SystemRoot%;%SystemRoot%\System32\WindowsPowerShell\v1.0
call "F:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0"
set FLAGS=/nologo /MP /std:c++17 /O2 /MT /EHsc /utf-8 /W3 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS
set LIBS=gdiplus.lib dwmapi.lib uxtheme.lib shcore.lib hid.lib setupapi.lib dxgi.lib comctl32.lib ole32.lib uuid.lib winmm.lib shell32.lib user32.lib gdi32.lib advapi32.lib
if "%1"=="test" goto test
if "%1"=="bilder" goto bilder
if not exist build\app mkdir build\app
if not exist dist mkdir dist
rc /nologo /I res /fo build\app\res.res res\freelight.rc || exit /b 1
cl %FLAGS% /Fobuild\app\ src\*.cpp build\app\res.res /Fe:dist\Freelight.exe /link /SUBSYSTEM:WINDOWS %LIBS%
exit /b %errorlevel%
:test
if not exist build\test mkdir build\test
cl %FLAGS% /Fobuild\test\ tests\test_presenter.cpp tests\mock_hid.cpp src\presenter.cpp src\hidpp.cpp src\hid_key.cpp src\log.cpp /Fe:build\test_presenter.exe /link /SUBSYSTEM:CONSOLE %LIBS% || exit /b 1
if not exist build\nav mkdir build\nav
cl %FLAGS% /Fobuild\nav\ tests\test_nav.cpp src\cursor.cpp src\log.cpp /Fe:build\test_nav.exe /link /SUBSYSTEM:CONSOLE %LIBS% || exit /b 1
if not exist build\engine mkdir build\engine
cl %FLAGS% /Fobuild\engine\ tests\test_engine.cpp src\engine.cpp src\demo.cpp src\settings.cpp src\log.cpp /Fe:build\test_engine.exe /link /SUBSYSTEM:CONSOLE %LIBS% || exit /b 1
if not exist build\steady mkdir build\steady
cl %FLAGS% /Fobuild\steady\ tests\test_steady.cpp /Fe:build\test_steady.exe /link /SUBSYSTEM:CONSOLE %LIBS% || exit /b 1
if not exist build\view mkdir build\view
cl %FLAGS% /Fobuild\view\ tests\test_find_slide.cpp /Fe:build\test_find_slide.exe /link /SUBSYSTEM:CONSOLE %LIBS% || exit /b 1
cl %FLAGS% /DFREELIGHT_ONE_SCREEN_TEST /Fobuild\view\ tests\test_presenter_view.cpp src\overlay.cpp src\presenter_view.cpp src\live_lens.cpp src\raster.cpp src\settings.cpp src\log.cpp /Fe:build\test_presenter_view.exe /link /SUBSYSTEM:CONSOLE %LIBS%
exit /b %errorlevel%
:bilder
if not exist build\bilder mkdir build\bilder
rc /nologo /I res /fo build\bilder\res.res res\freelight.rc || exit /b 1
cl %FLAGS% /DFREELIGHT_UI_PREVIEW /Fobuild\bilder\ tests\ui_preview.cpp src\ui.cpp src\demo.cpp src\timerwin.cpp src\settings.cpp src\log.cpp build\bilder\res.res /Fe:build\ui_preview.exe /link /SUBSYSTEM:CONSOLE /MANIFEST:NO %LIBS%
exit /b %errorlevel%
