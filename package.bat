@echo off
rem Gotowe paczki do pobrania (np. GitHub Releases): dist\LiveSubs-<wersja>-win-x64.zip
rem oraz dist\LiveSubs-<wersja>-win-x64-gpu.zip, jesli jest wersja z karta graficzna (build_gpu.bat).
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
if exist build\gpu\livesubs-gui.exe cmake -DVARIANT=gpu "-DREDIST=%REDIST%" -P cmake\package.cmake || exit /b 1
rem modele (osobny zip, raz na wersje modeli): package.bat modele
if /i not "%~1"=="modele" goto :done
cmake -DVARIANT=models -P cmake\package.cmake || exit /b 1
if not exist models\sherpa-onnx-nemo-parakeet-tdt-0.6b-v2-fp16\tokens.txt goto :done
cmake -DVARIANT=models-gpu -P cmake\package.cmake || exit /b 1
:done
endlocal
