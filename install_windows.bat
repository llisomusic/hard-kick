@echo off
REM Instalacion manual (sin Inno Setup): copia el VST3 compilado a la carpeta comun de VST3.
REM Ejecutar como administrador tras build_windows.bat.
set SRC=build\HardKick_artefacts\Release\VST3\HardKick.vst3
set DST=%CommonProgramFiles%\VST3\HardKick.vst3
if not exist "%SRC%" ( echo No encuentro %SRC%. Ejecuta primero build_windows.bat & pause & exit /b 1 )
xcopy "%SRC%" "%DST%\" /E /I /Y || ( echo Error copiando. Ejecuta como administrador. & pause & exit /b 1 )
echo Instalado en %DST%. Reescanea plugins en tu DAW.
pause
