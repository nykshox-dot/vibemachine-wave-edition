@echo off
rem Compila VIBEMACHINE WAVE EDITION y deja VIBEMACHINE-WAVE.fwsc en esta carpeta.
setlocal
cd /d "%~dp0"
set "TC=%FM1_PI32_TOOLCHAIN%"
if "%TC%"=="" set "TC=C:\JL\pi32"
if not exist "%TC%\bin\clang.exe" (
  echo.
  echo No encuentro el compilador de JieLi en "%TC%".
  echo Instala el toolchain 2.5.3: https://jl-update.oss-cn-shenzhen.aliyuncs.com/2.5.3.exe
  echo Si lo instalaste en otra carpeta, arrastra la carpeta "pi32" sobre esta ventana y pulsa Enter:
  set /p TC=
)
set "TC=%TC:"=%"
echo.
echo Compilando VIBEMACHINE WAVE EDITION con "%TC%" ...
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0sdk\Build.ps1" -FirmwareOnly -Toolchain "%TC%"
if errorlevel 1 (
  echo.
  echo *** La compilacion fallo. Copia el texto de arriba y mandaselo a Claude. ***
  pause
  exit /b 1
)
copy /y "build\dx7\generated\FM1_OFFICIAL_OPEN.fwsc" "VIBEMACHINE-WAVE.fwsc" >nul
echo.
echo LISTO: VIBEMACHINE-WAVE.fwsc esta en esta carpeta.
echo Cargalo en el FM-1 desde https://open.m-vave.com/fm1-workbench (Chrome o Edge).
pause
