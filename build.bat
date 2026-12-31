@echo off
setlocal
cd /d "%~dp0"
set "ROOT=..\nmrih2_unchained"
if exist ..\..\sdk\unchained.h set "ROOT=..\.."
if not exist "%ROOT%\sdk\unchained.h" (echo Clone https://github.com/dysphie/nmrih2_unchained next to this folder & exit /b 1)
if "%1"=="zip" goto zip
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
for /f "usebackq delims=" %%i in (`vswhere.exe -latest -products * -property installationPath`) do set "VS=%%i"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if "%1"=="test" goto test
cl /nologo /std:c++20 /O2 /W4 /EHsc /MT /DNOMINMAX /DUNICODE /D_UNICODE /utf-8 /I "%ROOT%" /LD src\mod.cpp /Fe:mod.dll /link shlwapi.lib user32.lib gdi32.lib gdiplus.lib ole32.lib advapi32.lib || exit /b 1
del /q mod.obj mod.lib mod.exp 2>nul
exit /b 0

:test
if not exist build mkdir build
cl /nologo /std:c++20 /O2 /W4 /EHsc /MT /DNOMINMAX /DUNICODE /D_UNICODE /utf-8 /I "%ROOT%" /Fobuild\ tests\test_skill_multiplier.cpp /Fe:build\test_skill_multiplier.exe || exit /b 1
build\test_skill_multiplier.exe || exit /b 1
exit /b 0

:zip
if not exist mod.dll (echo Run "build.bat" first & exit /b 1)
del /q skill-multiplier.zip 2>nul
git archive --format=zip --prefix=skill-multiplier/ --add-file=mod.dll -o skill-multiplier.zip HEAD || exit /b 1
echo Packed skill-multiplier.zip
exit /b 0
