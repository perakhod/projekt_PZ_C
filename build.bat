@echo off
rem Budowanie w Windows bez otwierania Visual Studio:
rem   build.bat            konfiguracja + kompilacja (Release) + testy
rem Wymaga: Visual Studio 2022+ / Build Tools z C++ (MSVC), vcpkg (zmienna VCPKG_ROOT).
setlocal
cd /d "%~dp0"
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
for /f "usebackq delims=" %%i in (`vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Nie znaleziono Visual Studio z narzedziami C++ & exit /b 1)
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul || exit /b 1
if not defined VCPKG_ROOT (echo Ustaw zmienna VCPKG_ROOT na katalog vcpkg & exit /b 1)
cmake --preset windows-release || exit /b 1
cmake --build --preset windows-release || exit /b 1
ctest --preset windows-release || exit /b 1
endlocal
