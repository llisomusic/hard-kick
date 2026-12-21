@echo off
REM Requisitos: Visual Studio 2022 (carga de trabajo "Desarrollo de escritorio con C++"), CMake y Git en el PATH.
REM Doble clic o ejecutar desde "x64 Native Tools Command Prompt for VS 2022".
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 || goto :err
cmake --build build --config Release --target HardKick_VST3 HardKick_Standalone --parallel || goto :err
echo.
echo LISTO: build\HardKick_artefacts\Release\VST3\HardKick.vst3  (copiala a C:\Program Files\Common Files\VST3)
echo        build\HardKick_artefacts\Release\Standalone\HardKick.exe
pause
exit /b 0
:err
echo ERROR en la compilacion. Copia el mensaje y mandamelo.
pause
exit /b 1
