@echo off
rem Wersja z karta graficzna (DirectML: AMD, NVIDIA, Intel) w Windows:
rem   build_gpu.bat        sherpa-onnx z DirectML (raz, ok. 10 min) + LiveSubs w build\gpu
rem Gotowe wydania sherpa-onnx dla Windows licza tylko na procesorze, wiec ta
rem biblioteka jest budowana ze zrodel (wersja ta sama co w cmake\Dependencies.cmake).
rem Wymaga tego samego co build.bat oraz git.
setlocal
cd /d "%~dp0"
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
for /f "usebackq delims=" %%i in (`vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Nie znaleziono Visual Studio z narzedziami C++ & exit /b 1)
set "VSLANG=1033"
set "USER_VCPKG_ROOT=%VCPKG_ROOT%"
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul || exit /b 1
if defined USER_VCPKG_ROOT set "VCPKG_ROOT=%USER_VCPKG_ROOT%"

set "SRC=%~dp0build\sherpa-onnx-src"
set "DML=%~dp0build\sherpa-onnx-dml"
if exist "%DML%\lib\DirectML.dll" goto livesubs
if not exist "%SRC%\CMakeLists.txt" git clone --depth 1 --branch v2.0.3 https://github.com/k2-fsa/sherpa-onnx "%SRC%" || exit /b 1
rem CMAKE_VS_PLATFORM_NAME: skrypt DirectML w sherpa-onnx sprawdza platforme generatora VS, tu jest Ninja
cmake -S "%SRC%" -B "%SRC%\build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON ^
  -DCMAKE_VS_PLATFORM_NAME=x64 -DSHERPA_ONNX_ENABLE_DIRECTML=ON -DSHERPA_ONNX_ENABLE_C_API=ON ^
  -DSHERPA_ONNX_ENABLE_TTS=OFF -DSHERPA_ONNX_ENABLE_SPEAKER_DIARIZATION=OFF -DSHERPA_ONNX_ENABLE_BINARY=OFF ^
  -DSHERPA_ONNX_ENABLE_PYTHON=OFF -DSHERPA_ONNX_ENABLE_TESTS=OFF -DSHERPA_ONNX_ENABLE_CHECK=OFF ^
  -DSHERPA_ONNX_ENABLE_PORTAUDIO=OFF -DSHERPA_ONNX_ENABLE_WEBSOCKET=OFF -DSHERPA_ONNX_ENABLE_JNI=OFF ^
  -DCMAKE_INSTALL_PREFIX="%DML%" || exit /b 1
cmake --build "%SRC%\build" || exit /b 1
cmake --install "%SRC%\build" || exit /b 1

:livesubs
cmake --preset windows-release -B build\gpu -DSHERPA_ONNX_ROOT="%DML%" || exit /b 1
cmake --build build\gpu || exit /b 1
cmake -DMODEL=parakeet-gpu -P cmake\download_model.cmake || exit /b 1
echo.
echo Gotowe: build\gpu\livesubs-gui.exe (okno: "Karta graficzna") i build\gpu\livesubs.exe --gpu
endlocal
