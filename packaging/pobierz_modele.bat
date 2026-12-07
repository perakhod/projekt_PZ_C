@echo off
rem LiveSubs: pobiera modele rozpoznawania mowy do folderu models\ obok programu.
rem Raz, ok. 700 MB (wersja z karta graficzna: dodatkowo ok. 1,1 GB).
rem Wymaga Windows 10 1803+ (curl.exe i tar.exe sa w systemie).
setlocal
cd /d "%~dp0"
set "BASE=https://github.com/perakhod/projekt_PZ_C/releases/latest/download"
set NEED=0
if not exist "models\sherpa-onnx-nemo-streaming-fast-conformer-transducer-en-480ms-int8\tokens.txt" set NEED=1
if not exist "models\sherpa-onnx-nemo-parakeet-tdt-0.6b-ultra-int8\tokens.txt" set NEED=1
if "%NEED%"=="1" (
  call :get LiveSubs-models.zip || goto :error
) else (
  echo Modele juz sa.
)
if not exist DirectML.dll goto :ready
if exist "models\sherpa-onnx-nemo-parakeet-tdt-0.6b-v2-fp16\tokens.txt" goto :ready
call :get LiveSubs-models-gpu.zip || goto :error

:ready
echo.
echo Gotowe. Uruchom livesubs-gui.exe
pause
exit /b 0

:get
echo.
echo Pobieranie %~1 ...
curl.exe -L --fail --retry 3 -o "%~1" "%BASE%/%~1" || exit /b 1
echo Rozpakowywanie...
tar.exe -xf "%~1" || exit /b 1
del "%~1"
exit /b 0

:error
echo.
echo Pobieranie nie powiodlo sie. Sprawdz polaczenie z internetem i uruchom ponownie.
echo Modele mozna tez pobrac recznie: %BASE%/LiveSubs-models.zip
echo (rozpakuj tak, aby folder models\ byl obok livesubs-gui.exe).
pause
exit /b 1
