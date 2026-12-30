@echo off
setlocal

echo ==================================================
echo   Building Resolume PDF Player (FFGL 2.2 x64)
echo ==================================================
echo.

where cmake >nul 2>nul
if errorlevel 1 (
    echo [ERROR] CMake not found in PATH.
    echo Please install CMake 3.20+ from https://cmake.org/download/
    pause
    exit /b 1
)

cmake -B build -A x64
if errorlevel 1 (
    echo [ERROR] CMake configuration failed.
    echo Make sure Visual Studio 2019/2022 with "Desktop development with C++" is installed.
    pause
    exit /b 1
)

cmake --build build --config Release --parallel
if errorlevel 1 (
    echo [ERROR] Build failed.
    pause
    exit /b 1
)

echo.
echo [SUCCESS] Built: build\bin\Release\PDFSource.dll
echo.
echo Copy PDFSource.dll to:
echo   %USERPROFILE%\Documents\Resolume Arena\Extra Effects\
echo   (or your configured FFGL plugins folder in Resolume Preferences)
echo.
pause
