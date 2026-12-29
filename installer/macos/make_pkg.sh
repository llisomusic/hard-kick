#!/bin/bash
# Crea el instalador de macOS (GetAKick-macOS.pkg) con VST3, Audio Unit y la app Standalone.
# Uso: installer/macos/make_pkg.sh <carpeta con VST3/ AU/ Standalone/> <carpeta de salida> [version]
# (se ejecuta solo desde .github/workflows/build-macos.yml)
set -euo pipefail
ART="$(cd "$1" && pwd)"; OUT="$2"; VER="${3:-5.0}"
mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"
WORK="$(mktemp -d)"
mkdir -p "$WORK/r_vst3" "$WORK/r_au" "$WORK/r_app"
ditto "$ART/VST3/GetAKick.vst3"           "$WORK/r_vst3/GetAKick.vst3"
ditto "$ART/AU/GetAKick.component"        "$WORK/r_au/GetAKick.component"
ditto "$ART/Standalone/GetAKick.app"      "$WORK/r_app/GetAKick.app"
pkgbuild --root "$WORK/r_vst3" --identifier com.llisomusic.getakick.vst3 --version "$VER" --install-location "/Library/Audio/Plug-Ins/VST3"       "$WORK/GetAKick-VST3.pkg"
pkgbuild --root "$WORK/r_au"   --identifier com.llisomusic.getakick.au   --version "$VER" --install-location "/Library/Audio/Plug-Ins/Components" "$WORK/GetAKick-AU.pkg"
pkgbuild --root "$WORK/r_app"  --identifier com.llisomusic.getakick.app  --version "$VER" --install-location "/Applications"                       "$WORK/GetAKick-App.pkg"
cat > "$WORK/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
  <title>GetAKick</title>
  <organization>com.llisomusic</organization>
  <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>
  <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
  <choices-outline>
    <line choice="vst3"/>
    <line choice="au"/>
    <line choice="app"/>
  </choices-outline>
  <choice id="vst3" title="VST3 plug-in" description="GetAKick.vst3 en /Library/Audio/Plug-Ins/VST3 (Ableton Live, FL Studio, Cubase, Reaper, Bitwig...)">
    <pkg-ref id="com.llisomusic.getakick.vst3"/>
  </choice>
  <choice id="au" title="Audio Unit plug-in" description="GetAKick.component en /Library/Audio/Plug-Ins/Components (Logic Pro, GarageBand, MainStage...)">
    <pkg-ref id="com.llisomusic.getakick.au"/>
  </choice>
  <choice id="app" title="Aplicacion independiente" description="GetAKick.app en /Applications, para usarlo sin DAW">
    <pkg-ref id="com.llisomusic.getakick.app"/>
  </choice>
  <pkg-ref id="com.llisomusic.getakick.vst3" version="$VER" onConclusion="none">GetAKick-VST3.pkg</pkg-ref>
  <pkg-ref id="com.llisomusic.getakick.au"   version="$VER" onConclusion="none">GetAKick-AU.pkg</pkg-ref>
  <pkg-ref id="com.llisomusic.getakick.app"  version="$VER" onConclusion="none">GetAKick-App.pkg</pkg-ref>
</installer-gui-script>
XML
productbuild --distribution "$WORK/distribution.xml" --package-path "$WORK" "$OUT/GetAKick-macOS.pkg"
echo "Creado $OUT/GetAKick-macOS.pkg"
