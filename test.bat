@echo off
rem Testy: kazdy test osobno, z wynikiem (najpierw build.bat).
setlocal
cd /d "%~dp0"
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
for /f "usebackq delims=" %%i in (`vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Nie znaleziono Visual Studio z narzedziami C++ & exit /b 1)
if not exist "build\release\tests\livesubs_tests.exe" (echo Brak zbudowanych testow: najpierw build.bat & exit /b 1)
"%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe" --preset windows-release
