@echo off
setlocal
echo ================================================
echo   RP2040 PS3 AutoHEN - Build Script
echo ================================================
echo.
:: ---- Pico SDK Environment Setup ----
for /f "delims=" %%i in ('dir /b /ad "%USERPROFILE%\.pico-sdk\sdk\"')       do set PICO_SDK_PATH=%USERPROFILE%\.pico-sdk\sdk\%%i
for /f "delims=" %%i in ('dir /b /ad "%USERPROFILE%\.pico-sdk\toolchain\"') do set PICO_TOOLCHAIN_PATH=%USERPROFILE%\.pico-sdk\toolchain\%%i
for /f "delims=" %%i in ('dir /b /ad "%USERPROFILE%\.pico-sdk\picotool\"')  do set PICOTOOL_PATH=%USERPROFILE%\.pico-sdk\picotool\%%i\picotool
for /f "delims=" %%i in ('dir /b /ad "%USERPROFILE%\.pico-sdk\cmake\"')     do set CMAKE_PATH=%USERPROFILE%\.pico-sdk\cmake\%%i\bin
for /f "delims=" %%i in ('dir /b /ad "%USERPROFILE%\.pico-sdk\ninja\"')     do set NINJA_PATH=%USERPROFILE%\.pico-sdk\ninja\%%i

set PATH=%PICO_TOOLCHAIN_PATH%\bin;%PICOTOOL_PATH%;%CMAKE_PATH%;%NINJA_PATH%;%PATH%

:: Create output folder for the final UF2 file
if not exist output mkdir output
set "LOG=output\build.log"

echo Building RP2040_PS3_AutoHEN...
echo -------------------------------------------------------
if exist build rmdir /s /q build
cmake -G Ninja -S . -B build > "%LOG%" 2>&1
if errorlevel 1 (
    echo.
    echo ERROR: CMake configuration failed!
    type "%LOG%"
    exit /b 1
)
ninja -C build >> "%LOG%" 2>&1
if errorlevel 1 (
    echo.
    echo ERROR: Ninja build failed!
    type "%LOG%"
    exit /b 1
)
findstr /i /c:"warning:" /c:"CMake Warning" "%LOG%" >nul
if not errorlevel 1 (
    echo.
    echo WARNING: The build gave warnings:
    type "%LOG%"
    exit /b 1
)
copy /y "build\RP2040_PS3_AutoHEN.uf2" "output\RP2040_PS3_AutoHEN.uf2" >nul

:: Clean up the build folder
rmdir /s /q build
del /q "%LOG%" >nul 2>&1

echo ================================================
echo   Build complete: output\RP2040_PS3_AutoHEN.uf2
echo ================================================
