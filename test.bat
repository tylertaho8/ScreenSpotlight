@echo off
setlocal
cd /d "%~dp0"

echo ========================================
echo  [1/3] Building ScreenSpotlight.exe
echo ========================================
call build.bat || exit /b 1

echo.
echo ========================================
echo  [2/3] Running C Unit ^& Integration Tests
echo ========================================
gcc -O2 -Wall -Wextra -Werror tests\test_spotlight.c -o tests\test_spotlight.exe ^
    -luser32 -lgdi32 -lshell32 -lcomdlg32 -lm || exit /b 1
tests\test_spotlight.exe
set TEST_RC=%ERRORLEVEL%
del /f /q tests\test_spotlight.exe >nul 2>&1
if not "%TEST_RC%"=="0" exit /b %TEST_RC%

echo.
echo ========================================
echo  [3/3] Running PowerShell Binary Smoke Test
echo ========================================
powershell -NoProfile -ExecutionPolicy Bypass -File tests\smoke_test.ps1 || exit /b 1

echo.
echo ALL CHECKS PASSED!
endlocal
