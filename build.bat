@echo off
rem Budowanie w Windows bez otwierania Visual Studio:
rem   build.bat            konfiguracja + kompilacja (Release) + modele (raz) + testy
rem Wymaga: Visual Studio 2022+ / Build Tools z C++ (MSVC, CMake, vcpkg) i internetu.
setlocal
cd /d "%~dp0"
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
for /f "usebackq delims=" %%i in (`vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Nie znaleziono Visual Studio z narzedziami C++ & exit /b 1)
rem komunikaty kompilatora po angielsku (jesli jest angielski pakiet jezykowy): Ninja
rem rozpoznaje "Note: including file" i sledzi zaleznosci .cpp od naglowkow .hpp
set "VSLANG=1033"
rem VsDevCmd ustawia VCPKG_ROOT na vcpkg z Visual Studio: zachowaj wlasny, jesli jest
set "USER_VCPKG_ROOT=%VCPKG_ROOT%"
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul || exit /b 1
if defined USER_VCPKG_ROOT set "VCPKG_ROOT=%USER_VCPKG_ROOT%"
if not defined VCPKG_ROOT (echo Ustaw zmienna VCPKG_ROOT na katalog vcpkg & exit /b 1)
cmake --preset windows-release || exit /b 1
cmake --build --preset windows-release || exit /b 1
rem modele (raz, ok. 560 MB): zip z wydania na GitHubie, jak w gotowej paczce; curl i tar
rem z Windows (tar z Gita nie rozpakowuje zip)
set NEED=0
if not exist "models\sherpa-onnx-nemo-streaming-fast-conformer-transducer-en-480ms-int8\tokens.txt" set NEED=1
if not exist "models\sherpa-onnx-nemo-parakeet-tdt-0.6b-ultra-int8\tokens.txt" set NEED=1
if "%NEED%"=="1" (
  echo Pobieranie modeli, ok. 560 MB, tylko za pierwszym razem...
  "%SystemRoot%\System32\curl.exe" -L --fail --retry 3 -o models.zip https://github.com/perakhod/projekt_PZ_C/releases/latest/download/LiveSubs-models.zip || exit /b 1
  "%SystemRoot%\System32\tar.exe" -xf models.zip || exit /b 1
  del models.zip
)
ctest --preset windows-release || exit /b 1
endlocal
