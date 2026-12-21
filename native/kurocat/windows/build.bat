@echo off
setlocal
cd /d "%~dp0"

echo ==^> Building OfflineCompanionNative.exe (Windows native C++17 / Win32 + GDI+ + Raw Input)...

where cl >nul 2>nul
if %ERRORLEVEL%==0 (
    rc /nologo /fo resource.res resource.rc
    if errorlevel 1 exit /b 1
    cl /nologo /std:c++17 /O2 /MT /EHsc /utf-8 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0601 /DWINVER=0x0601 ^
       /W3 src\main.cpp src\Smtc.cpp resource.res /Fe:OfflineCompanionNative.exe ^
       /link /SUBSYSTEM:WINDOWS,6.01 /MANIFEST:EMBED /MANIFESTINPUT:app.manifest ^
       user32.lib gdi32.lib gdiplus.lib shell32.lib advapi32.lib wtsapi32.lib ole32.lib oleaut32.lib winmm.lib
    if errorlevel 1 exit /b 1
    del /q main.obj Smtc.obj resource.res 2>nul
    echo ==^> Built successfully with MSVC: %~dp0OfflineCompanionNative.exe
    exit /b 0
)

where g++ >nul 2>nul
if %ERRORLEVEL%==0 (
    windres resource.rc -O coff -o resource.o
    if errorlevel 1 exit /b 1
    g++ -std=c++17 -O2 -mwindows -municode -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 -static ^
        src\main.cpp src\Smtc.cpp resource.o -o OfflineCompanionNative.exe ^
        -luser32 -lgdi32 -lgdiplus -lshell32 -ladvapi32 -lwtsapi32 -lole32 -loleaut32 -lhid -lwinmm
    if errorlevel 1 exit /b 1
    del /q resource.o 2>nul
    echo ==^> Built successfully with MinGW: %~dp0OfflineCompanionNative.exe
    exit /b 0
)

echo [ERROR] Neither MSVC (cl.exe) nor MinGW (g++.exe) found in PATH.
echo Please run from "x64 Native Tools Command Prompt for VS" or install Visual Studio Build Tools.
exit /b 1
