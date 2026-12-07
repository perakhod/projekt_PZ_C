@echo off
rem Gotowa paczka do pobrania (np. GitHub Releases): dist\LiveSubs-<wersja>-win-x64.zip
rem (package.bat modele: takze dist\LiveSubs-models.zip z modelami).
setlocal
cd /d "%~dp0"
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
for /f "usebackq delims=" %%i in (`vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Nie znaleziono Visual Studio z narzedziami C++ & exit /b 1)
set "VSLANG=1033"
set "USER_VCPKG_ROOT=%VCPKG_ROOT%"
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul || exit /b 1
if defined USER_VCPKG_ROOT set "VCPKG_ROOT=%USER_VCPKG_ROOT%"
rem bez koncowego \ (inaczej zjada cudzyslow w wierszu polecen)
set "REDIST=%VCToolsRedistDir%"
if "%REDIST:~-1%"=="\" set "REDIST=%REDIST:~0,-1%"
cmake -DVARIANT=release "-DREDIST=%REDIST%" -P cmake\package.cmake || exit /b 1
rem modele (osobny zip, raz na wersje modeli): package.bat modele
if /i not "%~1"=="modele" goto :done
cmake -DVARIANT=models -P cmake\package.cmake || exit /b 1
:done
endlocal
