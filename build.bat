@echo off
setlocal
cd /d "%~dp0"

echo [1/2] Compiling Windows resources...
windres -I assets assets\app.rc -O coff -o app.res || exit /b 1

echo [2/2] Compiling ScreenSpotlight.exe...
gcc -O2 -s -Wall -Wextra -Werror -mwindows -municode -static ^
    src\ScreenSpotlight.c app.res -o ScreenSpotlight.exe ^
    -luser32 -lgdi32 -lshell32 -lcomdlg32 -lm || exit /b 1

del /f /q app.res >nul 2>&1
echo Built: %~dp0ScreenSpotlight.exe
endlocal
