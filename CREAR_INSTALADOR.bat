@echo off
rem Crea VIBEMACHINE-WAVE-Instalador.html: el workbench de FM1 Open con VIBEMACHINE WAVE EDITION adentro
rem (y el firmware original V15 para volver atras). Se abre en Chrome o Edge.
setlocal
cd /d "%~dp0"
if "%FM1_PI32_TOOLCHAIN%"=="" set "FM1_PI32_TOOLCHAIN=C:\JL\pi32"
if not exist "%FM1_PI32_TOOLCHAIN%\bin\clang.exe" (
  echo No encuentro el compilador de JieLi en "%FM1_PI32_TOOLCHAIN%".
  pause
  exit /b 1
)
rem Enlace al codigo fuente que exige la licencia GPL. Para uso personal sirve este;
rem si compartes el instalador, cambialo por el enlace a tu copia del codigo.
if "%FM1_SOURCE_URL%"=="" set "FM1_SOURCE_URL=https://github.com/m-vave/fm1_open"
echo.
echo Creando el instalador. La primera vez descarga el WASI SDK (unos 500 MB);
echo puede tardar varios minutos.
echo.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0sdk\Build.ps1" -Package -Toolchain "%FM1_PI32_TOOLCHAIN%" -SourceUrl "%FM1_SOURCE_URL%"
if errorlevel 1 (
  echo.
  echo *** Fallo. Copia el texto de arriba y mandaselo a Claude. ***
  pause
  exit /b 1
)
copy /y "build\official-web\FM1-Official-Open-Source.html" "VIBEMACHINE-WAVE-Instalador.html" >nul
copy /y "build\dx7\generated\FM1_OFFICIAL_OPEN.fwsc" "VIBEMACHINE-WAVE.fwsc" >nul
echo.
echo LISTO: abre VIBEMACHINE-WAVE-Instalador.html con Chrome o Edge y ve a la pestana de actualizacion de dispositivo.
pause
