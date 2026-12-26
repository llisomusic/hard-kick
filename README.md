# HardKick – VST3 / Standalone para kicks de hardstyle (JUCE 8)

## Compilar
Requisitos: CMake ≥ 3.22, compilador C++17, JUCE 8 (se descarga solo, o pon la carpeta en `./JUCE`).

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --target HardKick_VST3 HardKick_Standalone
    cmake --build build --target HardKickTest && ./build/HardKickTest_artefacts/Release/HardKickTest

Windows: usa Visual Studio 2022 (el VST3 .dll solo se compila allí). macOS: añade `AU` a `FORMATS` en CMakeLists.txt.
Linux necesita: libasound2-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libfreetype-dev libfontconfig1-dev libgl-dev.

## Qué incluye
- 3 osciladores (Wavetable ⇄ Sampler): 8 formas, 12 warps (FM, Bend+/−/±, Sync, Mirror, Quantize, PD Skew, Twist, Wavefold, Bitcrush, PWM) x2 por osc, unison hasta 16 voces con detune/blend/stereo, fase y fase aleatoria.
- Noise (white/pink/brown + HP/LP), Transient (5 tipos + sample), Sub.
- Pitch envelope dibujable (puntos + curvatura), envolvente de amplitud ADHSR con curva, 3 envolventes de modulación.
- 2 filtros (11 tipos incl. comb, formant, ladder) con selección de fuentes por filtro y routing serie/paralelo.
- 8 LFOs (formas, custom dibujable, sync BPM, fade, smooth), 4 macros, matriz de 16 slots.
- Cadena de FX sin límite (arrastrar para reordenar, bypass, borrar): Distortion, Clipper (oversampling 2-8x, Hard Ceiling), Compressor, OTT multibanda, Reverb, **Reverb Punch** (gate + ducking), Delay, Chorus, Flanger, Phaser, Filter, **EQ visual de 8 bandas** con analizador FFT y M/S por banda, Utility.
- Master: volumen, pan, width, mid/side, mono-below, limitador con techo, DC blocker.
- 48 presets de fábrica (33 base + 15 variantes, todos con nivel igualado a ≈ −14 dBFS RMS), guardar/cargar `.hkp`, exportar kick a WAV 24-bit. El plugin arranca con el preset **909 Kick (Init)** y solo OSC 1 activo.

## Novedades v0.3
- **Convolver** (FX): IR sintéticos largos (Hall, Dark Hall, Bright Plate, Cathedral, hasta 10 s) o tu propio WAV ("Load IR..." + IR = Custom file). Úsalo junto al Reverb para colas ricas.
- **Distorsión**: 16 modos (asym tanh, diode, rectificadores, Chebyshev 3/5, sine fold, parabolic, tape, asym clip...) + control **Asymmetry** y bias.
- **Por oscilador**: INV (polaridad) y PE Stretch (estira/comprime en el tiempo la envolvente de pitch de ese oscilador).
- Pestaña **SCOPE**: osciloscopio grande del kick + espectro. ADSR de amplitud compacto en SOUND.

- **Automatización de FX**: 8 parámetros de host "FX Auto 1-8". En la ventana de FX, clic derecho sobre cualquier knob → asignarlo a un FX Auto; luego automatiza ese parámetro desde el DAW (el valor 0-1 se reparte en todo el rango del knob).

- **Más tipos**: Delay (Digital/Tape/Dark/Dual/Multi-tap + Wobble), Reverb (Hall/Room/Plate/Cathedral/Bright/Freeze), OTT (Classic/Soft/Hard/Upward/Downward + Upward/Downward amount), Distorsión con 22 modos.

- **FX nuevos**: Transient Shaper (attack/sustain) y Decimator (sample-rate + bits + jitter).

- **Más FX**: Compressor con 4 tipos (Clean, FET, Opto, Vari-Mu) + high-pass de sidechain, Gate, Limiter, Tremolo/Auto-Pan (sync BPM), Ring Mod.
- **Interfaz** rediseñada con estilo más cercano a Serum (paneles con cabecera, acento cian/violeta).

- **Tour de introducción**: se abre solo la primera vez y con el botón `?` de la barra superior; recorre cada sección resaltándola. Acento de la interfaz ahora en morado.

- **Feedback visual**: la vista previa de cada oscilador muestra en vivo Warp 1/2, FM, PWM, Unison (voces, detune, blend) y Position; al arrastrar cualquier knob aparece una burbuja con su valor. El tour de introducción está en inglés.

- **Transient ampliado**: vista previa en vivo, tipos Saw/Square Burst y FM Ping, y controles Pitch Drop, Drive, HP, Attack y Delay. Noise y Sub también tienen vista previa. **Arrastre directo** (estilo Serum): arrastra sobre la onda del oscilador (arriba/abajo = Position) o sobre las vistas de Transient/Noise/Sub (horizontal = Decay, vertical = Level).

- **Regla de tiempo** en la vista del Transient (ms, marcador de delay y de decay). Los controles de FM (fuente y ratio) solo aparecen cuando Warp 1 o 2 está en FM; si no, el oscilador gana espacio.

- **FX Mid/Side**: ganancia Mid/Side, width, low cut de Mid y de Side (graves en mono), high cut del Side, solo Mid/Side y mix. **Espectro M/S** en la pestaña SCOPE (MID / SIDE / MID + SIDE). Las líneas de delay y decay de la regla del Transient se arrastran con el ratón, y las vistas de envolvente (AMP ENV) se arrastran (horizontal = decay, vertical = sustain).

- **Más visual**: osciladores con color propio (lila / turquesa / rosa) con brillo y relleno degradado, knobs con cuerpo 3D y resplandor del arco, botones con degradado y fondo con gradiente.

## Novedades v3 – v4 (resumen)
- **Arranque limpio**: preset 909 Kick (Init), solo OSC 1 activo, Transient apagado. Variantes 909 Deep/Long/Short.
- **Tamaño y zoom**: 50 / 75 / 100 / 125 / 150 / 200 % (pestaña GLOBAL) y tamaño personalizado guardado entre sesiones.
- **Pestaña WAVE** (como en Serum): cascada 3D de la wavetable, editor de **24 armónicos** (nivel y **fase**), perfiles rápidos (Odd/Even/Saw/Square/Soften/Brighten/Random), **dibujo a mano alzada** de la forma de onda con deshacer/rehacer (Ctrl+Z), importar y **guardar wavetables** (WAV 32-bit float) y **analizador de espectro** real (actual frente a original).
- **Unison**: 7 tipos de detune (Classic, Exponential, Fifths, Inverse, Octaves, Random, Supersaw) en ADVANCED de cada oscilador.
- **Filtros**: visor interactivo (arrastra el punto: X = cutoff, Y = resonancia; doble clic = valores por defecto), rejilla con dB y Hz, sin línea plana en la zona eliminada; botones de fuente con el color de cada oscilador.
- **Exportación**: calidad Standard o **High quality** (render a 2x y diezmado con FIR de fase lineal). El botón DRAG usa las mismas opciones que Export WAV.
- **Voz**: SAME HIT (el ruido suena idéntico en cada golpe), **Glide** (portamento) y **LEGATO** en modo MONO.
- **Calidad de sonido**: oversampling en Saturator (4x), MbDist (2x), Layer (4x) y Distortion (2x por defecto); PolyBLEP en las ráfagas Saw/Square del Transient; Noise HP/LP de 12 dB/oct; todos los parámetros de FX se limitan a su rango.
- **Interfaz 3D**: knobs con relieve, doble clic = valor por defecto, Shift/Ctrl + arrastre = ajuste fino.
- **Pruebas automáticas** (`HardKickTest`): audio finito en todos los presets y FX, consistencia entre 44,1 / 48 / 96 kHz, zipper, destructor de parámetros extremos, armónicos, fase, detune, glide, legato. Modos de diagnóstico: `HK_LEVEL`, `HK_ALIAS`, `HK_FXALIAS`, `HK_AUDIT` (balance espectral de presets), `HK_STRESS32=N` (estrés por efecto con bloques pequeños).

## Instaladores
- **Windows**: el workflow de GitHub Actions genera `HardKick-Setup.exe` (instalador Inno Setup: VST3 en la carpeta común de VST3 + Standalone con acceso directo). Script: `installer/HardKick.iss`. Sin instalador: `install_windows.bat` tras compilar.
- **Linux**: `./install_linux.sh` dentro de `HardKick-linux`.

## Compilar en Windows (si no tienes el .vst3)
Opción más fácil: doble clic en `build_windows.bat` (necesita VS 2022 + CMake + Git). Alternativa: sube la carpeta a un repositorio de GitHub: el workflow `.github/workflows/build-windows.yml` compila el VST3 y el .exe y los deja como artefacto "HardKick-Windows" (Actions > Run workflow). O localmente: VS 2022 + CMake, `cmake -B build -G "Visual Studio 17 2022" -A x64 && cmake --build build --config Release`.

## Limitaciones conocidas (honestas)
- Los parámetros de los FX no son automatizables directamente (cadena dinámica): usa los 8 "FX Auto" asignables con clic derecho. El resto de parámetros sí.
- El EQ es de fase mínima (sin modo fase lineal).
- Wavetables: 8 formas integradas + importación de cualquier WAV por oscilador (frames de 2048 muestras, hasta 64; un ciclo corto = 1 frame).
- El oversampling IIR no reporta latencia.
- Probado: motor/FX/estado con test offline. No he podido probarlo dentro de un DAW real.
