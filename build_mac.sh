#!/bin/bash
# Compila GetAKick en un Mac y crea el instalador (dist/GetAKick-macOS.pkg).
# Necesita Xcode Command Line Tools (xcode-select --install) y CMake (brew install cmake). La primera vez descarga JUCE.
set -euo pipefail
cd "$(dirname "$0")"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET=10.15
cmake --build build --config Release --target HardKick_VST3 HardKick_AU HardKick_Standalone --parallel
A=build/HardKick_artefacts/Release
for b in "$A/VST3/GetAKick.vst3" "$A/AU/GetAKick.component" "$A/Standalone/GetAKick.app"; do
  codesign --force --deep --sign - "$b"
done
installer/macos/make_pkg.sh "$A" dist 5.0
echo "Listo: dist/GetAKick-macOS.pkg"
