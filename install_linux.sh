#!/bin/bash
# Instala GetAKick (VST3 + Standalone) para el usuario actual en Linux.
# Uso: ./install_linux.sh   (desde la carpeta GetAKick-linux)
set -e
cd "$(dirname "$0")"
mkdir -p "$HOME/.vst3" "$HOME/.local/bin"
rm -rf "$HOME/.vst3/GetAKick.vst3"
cp -r GetAKick.vst3 "$HOME/.vst3/"
cp GetAKick-Standalone "$HOME/.local/bin/GetAKick" && chmod +x "$HOME/.local/bin/GetAKick"
echo "VST3 -> ~/.vst3/GetAKick.vst3   |   Standalone -> ~/.local/bin/GetAKick"
