# GetAKick (antes HardKick) – VST3 / Standalone para kicks de hardstyle (JUCE 8)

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
- 2 filtros (21 tipos distintos: LP/HP 12-24, Ladder, Diode Ladder, Sallen-Key, Acid 303, MS-20, Screech BP, Formant, Comb, Phaser, shelves reales…) con selección de fuentes por filtro y routing serie/paralelo.
- 8 LFOs (formas, custom dibujable, sync BPM, fade, smooth), 4 macros, matriz de 16 slots.
- Cadena de FX sin límite (arrastrar para reordenar, bypass, borrar): Distortion, Clipper (oversampling 2-8x, Hard Ceiling), Compressor, OTT multibanda, Reverb, **Reverb Punch** (gate + ducking), Delay, Chorus, Flanger, Phaser, Filter, **EQ visual de 8 bandas** con analizador FFT y M/S por banda, Utility.
- Master: volumen, pan, width, mid/side, mono-below, limitador con techo, DC blocker.
- **Kick de referencia** (pestaña MASTER, botón *LOAD REFERENCE KICK*): carga un WAV tuyo y se dibuja sobre el espectro (línea discontinua, mid y side) y el osciloscopio (contorno blanco), alineado en el inicio y con el mismo volumen que tu kick. Se recuerda entre sesiones; la X lo quita.
- 14 presets de fábrica (el 909 Kick de inicio + 13 modelados sobre kicks de referencia reales: ver *Presets v5.9* abajo), guardar/cargar `.hkp`, exportar kick a WAV 24-bit.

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

## Presets v5.9 (nuevos, medidos contra 14 kicks de referencia)
Se han **borrado los 16 presets anteriores** y se han rehecho desde cero a partir de un estudio de 14 kicks reales (cabeza, click, punch, cola, low end, distorsión, armónicos, crunch, reverb y mid/side). Resultados del estudio que guían los presets:
- **Cabeza** de 55-180 ms (mediana 133 ms); **click** de ~6-10 ms con ~-5 dB de energía por encima de 2 kHz; los medios de la cabeza quedan ~9 dB por debajo del grave del cuerpo.
- **Cuerpo** casi cuadrado y simétrico (más armónicos impares que pares en 10 de 14 kicks), caída de tono ~1,5x a los 50 ms, techo plano ~54 % del ciclo.
- **Cola**: 9 de 14 cortados con puerta a 0,37-0,5 s; los otros 5 con reverb de 2-3,5 s (y hasta 8 s de cola audible); 8 de 14 llevan **tonos de acorde** persistentes.
- **Mid/side**: graves en mono, medios anchos (S/M -10 dB en la cabeza), agudos de la cola casi tan anchos como el centro.
Los 13 presets: *Chord Tail (F Major)* (cola larga con acorde de Fa mayor, modelado sobre un kick hecho en Serum), *Color Kick (Chroma)*, *Epic Long Tail*, *Euphoric Long*, *Generic Hard Gated*, *Kortex Chop*, *Noise Head*, *Raw Classic*, *Raw Reverb Tail*, *Rumble Sub*, *Short Punch*, *Wide Even Punch*, *Zaag*. Cada uno se ajustó con un optimizador automático (espectro en 24 bandas × 6 ventanas de tiempo, curva de nivel completa + ~18 medidas) contra su kick de referencia; todo se midió **offline** (no se ha podido escuchar en FL Studio).
- **Hueco al principio de la cabeza** (1-2 ms) para que respire el transient y **EQ solo sobre la cabeza** (High Shelf que se va activando hacia el final del punch) para dejar sitio a la cola: así se trabaja a mano y ahora es parte de las recetas.
- **Automatización de volumen en las colas largas** (como se hace a mano): un Utility a -60 dB con su curva de actividad baja el volumen poco a poco siguiendo la caída del kick de referencia (antes la cola era una meseta plana que se cortaba de golpe).
- **Colas largas**: un Reverb de Size 1.0 llega a 7-8 s; para colas aún más largas junta Reverb + Convolver y automatiza sus volúmenes.
- Los graves se pasan a mono con *Util → Mono Below*, y la anchura de medios/agudos sale de unison desafinado en los Osc 1/2, el ruido ancho y un Hyper suave.
- **Punch con barrido de tono** (corrección de la prueba 4): las referencias tienen en los primeros 110-150 ms un barrido continuo de ~300 Hz a ~95 Hz más un tono de 600-800 Hz, y justo al acabar entra el cuerpo cuadrado de golpe. El Sub hace el barrido con la envolvente de tono global, el cuerpo (Osc 1) entra por compuerta (Env 3) y no por retardo, así puede entrar pasados los 100 ms.
- **Reverb que sube al final**: la reverb entra baja mientras suena el punch y sube hacia la cola (curva de actividad del efecto), en vez de sonar igual todo el rato.
- **Crunch que florece**: un clip duro en paralelo (techo -3 dB) cuyo nivel sube tras el punch (en las referencias los agudos de 1-8 kHz bajan al entrar el cuerpo y vuelven a subir ~10 dB hacia los 0,5 s) y, en las colas largas, una campana de EQ que ondula 2-5 dB (movimiento de la banda 1-6 kHz).
- **Match EQ por preset** (prueba 5): comparando el espectro de cada preset con el de su referencia por ventanas (cabeza, cuerpo, cola) faltaban 40-63 Hz en los primeros 130 ms (en las referencias el sub entra a los 45-60 ms y se queda en la nota; el barrido se quedaba en 70-140 Hz demasiado tiempo) y sobraba 100-125 Hz en el cuerpo. Ahora el optimizador mide también la envolvente de 30-70 Hz y 70-140 Hz en los primeros 160 ms y cada preset lleva un EQ final de 8 bandas fijas (40 Hz estante bajo, 100, 250, 600, 1500, 4000, 9000 Hz y 16 kHz estante alto) con la diferencia medida contra su referencia.
- **Crunch medido** (prueba 6): el optimizador compara ahora directamente el nivel de 2-8 kHz y de 8 kHz+ (entre 0,1 y 0,4 s, relativo al total) de cada preset con su referencia; el crunch queda a ~1 dB de la referencia en la mayoría de los presets.
- **Transients** (prueba 7): en las referencias el pico llega a 0 dBFS entre 0,3 y 9 ms y satura (cresta de ~2-3 dB en los primeros 10 ms); en los presets llegaba más tarde. Ahora varios presets llevan una *ráfaga*: un Utility con unos dB extra solo sobre cabeza + ruido + click (máscara de fuentes) cuya actividad baja en 3-8 ms, y el clip final la satura. Además hay un retardo opcional del Sub, un Transient Shaper y una ganancia solo del click que el optimizador puede usar.
- **Tails definidos y punch con contraste** (prueba 8, a partir de tu feedback con tus 9 exports): (1) en los tails largos (Chord, Epic, Euphoric, Raw Reverb) el cuerpo se mantiene toda la cola y la reverb va por encima; la bajada la hace una automatización de volumen suave y monótona, así la cola conserva la nota como en tus referencias (antes se desafinaba a 30-40 Hz cuando solo sonaba la reverb); (2) clip de cola (solo cuerpo y tono) para que los techos de la onda queden planos como en las referencias sin subir la cabeza; (3) el optimizador compara ahora el contraste cabeza→cola (la cabeza va 6-9 dB por debajo de la cola en las referencias) y la planitud de la onda; (4) Raw Reverb Tail afinado en F (estaba un semitono grave) y el cuerpo de Color Kick dura hasta ~0,37 s como el de la referencia.
- **Hueco de la cabeza y ondas más planas** (prueba 9): nuevo control interno `hdD/hdT0/hdRise` = un Utility sobre cabeza + ruido + sub (el click pasa entero) que baja la cabeza hdD dB tras el click y la devuelve en hdRise ms, como el hueco de 10-19 dB que tienen las referencias antes de entrar el cuerpo. Los 13 presets se reoptimizaron con dos criterios medidos contra su referencia: contraste cabeza→cola (error medio ~1 dB, antes 2-3 dB) y planitud de los techos de la onda.
- **Duración del punch y de la cola** (prueba 10): nuevo criterio del optimizador que compara con la referencia la curva agudos-menos-graves entre 60 y 200 ms (baja de golpe cuando el punch termina y entra el cuerpo). Cuerpo adelantado donde entraba más tarde que en la referencia (Chord 134→114 ms, Raw Classic 157→150, Color Kick 150→142, Noise Head 142→134, Epic 112→108, Raw Reverb 112→108; Kortex 127→138, como su referencia), con lo que la cola dura más cuando el punch era demasiado largo. Short Punch con menos desafinado en el cuerpo para mantener los graves en mono.
- **Volumen**: cada preset sale al RMS de los primeros 350 ms de su referencia (-2 a -5 dBFS, pico a 0 dBFS) con el **Inflator** del master activado (45 %), como se hace a mano al terminar el kick.

## Presets (v0.4, historico: estos 16 presets ya no están en la lista)
Los 16 presets de fábrica siguen la receta del kick de referencia (medida con análisis offline de su WAV):
- **Cabeza / punch** (~100 ms): tono de ~600 Hz con FM sobre un seno grave suave y click + ruido; termina de golpe y el **Sub se apaga justo antes** de que entre el cuerpo (si no, se suma y hace un "golpe" al empezar la cola).
- **Cuerpo / cola**: Osc 1 a tono fijo (F1), recortado en duro (2 clippers en serie solo sobre el Osc 1 y el osc de +3 semitonos, sin oversampling: el "hash" de aliasing es parte del carácter), EQ con una bajada de ~3 dB a 300 Hz.
- **Enriquecimiento de la cola**: un Osc 3 a +3 semitonos cuyo volumen controla un LFO (se desvanece y vuelve), y un **tono a ~440 Hz** (Osc 2) que nace en silencio al entrar el cuerpo y sube hacia los 400 ms (LFO en bucle).
- **Distorsión asimétrica**: warp de fase (Bend+ y Bend−) en el Osc 1 modulado por un LFO bipolar: el ancho de pulso oscila a ambos lados del 50 %.
- **Clipper final** (techo 0 dB, 100 %): solo recorta las "agujas" que dejan los EQ que suben agudos después de cada flanco; los techos planos quedan en el 10-35 % de la cola (32 % en el kick de referencia).
- Los presets que llevaban el compresor "Punch Glue" lo han perdido: su ataque de 20 ms dejaba pasar los primeros ms y bajaba la cola unos 9 dB.
- **Asistente (Wizard)**: el control de suciedad sube el drive de los clippers del cuerpo (no añade una distorsión que mezclaría cabeza y cuerpo).

## EQ en movimiento y cola evolutiva (v0.4)
Cualquier parámetro de un efecto (por ejemplo la frecuencia o la ganancia de una banda del EQ, o el techo de un Clip) se puede asignar a un **FX Auto** (clic derecho en el mando) y modular con un LFO, un envelope o una **curva dibujada** (LFO en modo *Custom* + *One-shot*, que recorre la curva una sola vez desde el inicio de la nota). Además cada efecto tiene su **envelope de actividad** ("dibuja cuándo está activo este efecto desde el inicio de la nota").

Los presets usan esto para reproducir la evolución de un kick real:
- **Barrido de paso bajo** (Low Pass 24 dB): la cola arranca limpia y se abre hasta 20 kHz en ~0,27 s.
- **Campana a 470 Hz** cuya ganancia sigue una curva dibujada: la cola gana cuerpo en medios hacia 0,4 s.
- **Hueco del fundamental** (solo *Rawstyle Reference Tail*): el techo del clipper del cuerpo baja y vuelve a subir en torno a 0,34–0,62 s, mientras el tono de ~440 Hz crece (como en el kick de referencia).
- **Corte del fundamental** (campana estrecha sobre la nota raíz, con ganancia dibujada): baja ~22 dB entre 0,34 y 0,62 s y vuelve, sin tocar los armónicos (como en el kick de referencia, donde 2-6 kHz no baja).
- **Brillo que sube despacio**: otra campana ancha en 3,5 kHz que gana +7 dB entre 0,2 y 0,55 s; la campana de 470 Hz mantiene su subida hasta ~0,9 s.
- **Curva del tono dibujada** (400-480 Hz): sube de 0,15 a 0,42 s, se mantiene hasta ~0,7 s y se apaga despacio (antes era un LFO de un solo ciclo).
- **Ruido de la cola dentro del clipper**: el ruido agudo del impacto, a bajo nivel, entra en el clipper del cuerpo desde que entra el cuerpo (la cabeza pasa sin tocar, gracias al envelope de actividad del efecto). Solo se nota en los cruces por cero: techos limpios y flancos "con grano", y sube un poco los agudos de la cola.
- **Inflator**: el mando *Effect* empieza ahora en 0 % (antes en 100 %), así que al encenderlo no cambia el sonido hasta que lo subes.
- **Flancos redondeados**: el clip duro de 28 dB por pasada dejaba flancos de ~1,4 ms (el kick de referencia tarda ~2,8 ms en subir y la onda parecía cuadrada). Los presets crudos y euforicos usan ahora ~7-8 dB por pasada con algo de suavidad (*Hardcore Gabber Slam* y *Frenchcore Crusher* 20 dB, para que sigan siendo brutales; *Old School Hardstyle*, *Clean Tight Punch* y *Euphoric Lead Tail* no cambian). El enriquecedor de +3 semitonos se limita a 0,3 de nivel para que todos los ciclos tengan una forma parecida, el tono de la cola entra dentro del clipper (techos planos) y hay más ruido de cola para que los agudos no caigan: flancos de 2-4 ms y la misma aspereza que la referencia.
- **La cola se redondea sola** (como la de tu kick): a partir de ~0,3 s el primer clipper del cuerpo se va desactivando con una curva (y en algunos presets también el segundo), de modo que la onda pasa de cuadrada a casi senoidal con grano sin perder todo el nivel. Entre 0,5 y 0,8 s los presets pasan ahora el 35-60 % del tiempo en la zona redonda de la onda (tu kick: 52-71 %). Aplicado a *Rawstyle Reference Tail*, *Screech Sweep*, *Growl Head*, *Uptempo Industrial Clang* (suave), *Hybrid Reverb Raw* (suave), *Modern Raw Mid Scoop*, *Long Tail Harmonic*, *Punch Shaper Raw* y *Asym Crunch Raw* (las distorsiones y el clip final se desactivan al 45 %). *Gabber*, *Frenchcore*, *Old School*, *Clean Tight Punch*, *Euphoric Punch Drop* y *Euphoric Lead Tail* no lo llevan.
- El grano de los flancos (ruido en el clipper) se aplica ahora a casi todos los presets crudos y euforicos (más fuerte en los rawstyle, más suave en *Euphoric Punch Drop*, *Frenchcore Crusher*, *Hardcore Gabber Slam* y *Long Tail Harmonic*); *Clean Tight Punch*, *Old School Hardstyle* y *Euphoric Lead Tail* se quedan limpios a propósito.
- *Rawstyle Screech Sweep* y *Rawstyle Growl Head* usan también el corte del fundamental (20 dB) y la curva del tono.
- Clip final algo más cerrado solo en *Rawstyle Reference Tail* (techos más planos, cresta cercana a la de la referencia).
- Tono de la cola más presente y con un LFO que lo hace crecer; *Euphoric Lead Tail* lleva un clip paralelo (crunch) para dar armónicos agudos.

## Correcciones v0.4
- Presets de fábrica del **EQ** (Kick Mid Scoop, Air Shelf, Top Click Boost…) usaban índices de parámetro antiguos (no hacían nada o silenciaban el audio): corregidos.
- **DC blocker** del master a ~0,5 Hz (antes ~4 Hz inclinaba las ondas cuadradas graves).
- Overlay del **kick de referencia** en espectro y osciloscopio, previsualización del Sampler, EQ de 24/48 dB.

## Instaladores
- **Windows**: el workflow de GitHub Actions genera `GetAKick-Setup.exe` (instalador Inno Setup: VST3 en la carpeta común de VST3 + Standalone con acceso directo). Script: `installer/GetAKick.iss`. Sin instalador: `install_windows.bat` tras compilar.
- **Linux**: `./install_linux.sh` dentro de `GetAKick-linux`.

## Compilar en Windows (si no tienes el .vst3)
Opción más fácil: doble clic en `build_windows.bat` (necesita VS 2022 + CMake + Git). Alternativa: sube la carpeta a un repositorio de GitHub: el workflow `.github/workflows/build-windows.yml` compila el VST3 y el .exe y los deja como artefacto "HardKick-Windows" (Actions > Run workflow). O localmente: VS 2022 + CMake, `cmake -B build -G "Visual Studio 17 2022" -A x64 && cmake --build build --config Release`.

## Limitaciones conocidas (honestas)
- Los parámetros de los FX no son automatizables directamente (cadena dinámica): usa los 8 "FX Auto" asignables con clic derecho. El resto de parámetros sí.
- El EQ es de fase mínima (sin modo fase lineal).
- Wavetables: 8 formas integradas + importación de cualquier WAV por oscilador (frames de 2048 muestras, hasta 64; un ciclo corto = 1 frame).
- El oversampling IIR no reporta latencia.
- Probado: motor/FX/estado con test offline. No he podido probarlo dentro de un DAW real.


## Novedades v5.8 (interfaz y rutas de FX)
- **Rutas de FX por fuente corregidas:** en una cadena con efectos que usan fuentes distintas (p. ej. A solo en Osc 1 y B solo en Osc 2), cada efecto procesa SOLO las fuentes que tiene encendidas; antes un efecto posterior también procesaba fuentes que un efecto anterior había mezclado. Test automático de cadena en `Tests/OfflineTest.cpp`.
- **Un efecto nuevo empieza sin fuentes encendidas** (no hace nada hasta que enciendas OSC 1-3 / NOISE / TRANSIENT / SUB abajo): ahora un aviso naranja sobre su gráfica lo dice.
- **Wave editor:** ya no hay pestaña WAVE (son 8 pestañas). Clic derecho sobre un oscilador (o su forma de onda) -> *Wave editor…*, *Rename…*, *Reset name*.
- **Nombres de osciladores en vivo:** al renombrar un oscilador, el nombre cambia al instante en todos los botones de fuente de todos los efectos.
- **Arrastrar y soltar** sobre la ventana: un `.hkp` carga el preset; un audio (wav/aiff/flac/mp3/ogg) abre un menú: *Transient sample*, *Osc N Sampler* u *Osc N Wavetable*.
- **FL Studio:** los nombres de nota usan la convención de FL (C5 = MIDI 60). Los presets nuevos tienen KEY TRACK apagado (suenan a su tono de diseño con cualquier nota); actívalo en GLOBAL para transponerlos.
- **Visuales de efectos rehechos:** cada gráfica tiene título, ejes con unidades, leyenda *before / after* y una frase que explica qué se ve (Distortion: curva + onda + armónicos; Bitcrusher/Decimator: escalones de muestra; Filter: respuesta en dB con punto arrastrable + espectro; Compressor/Gate/Limiter: nivel en el tiempo + ganancia; Compressor muestra solo los parámetros del modo elegido). Layered Distortion tiene su propia disposición por capas y valores por defecto suaves.
- **One-shot de verdad:** con ONE-SHOT activado (por defecto) la nota solo dispara el kick; ya no corta nada al soltarla. Antes las envolventes ENV 1-3 entraban en *Release* al soltar la nota (en FL las notas suelen ser cortas) y recortaban cabeza, ruido y modulaciones; también hacía que el export y lo que oías no coincidieran. Test automático: nota corta = nota mantenida.
- **Decimator y Bitcrusher** arrancan con valores que se oyen (6 kHz / 10 bits y 6 bits / downsample 3).
- **Chroma es ahora un resonador de verdad:** con *Chord* = Root (por defecto) o un acorde, y *Key* (C…B) + *Octave*, suena la nota o el acorde elegido sobre la cola del kick; *Ring* (0,05-4 s) es cuánto dura la resonancia y *Resonate* cuánto se oye. *Free (Hue)* mantiene el modo de color de antes. Presets nuevos: Resonator - Root F / F Major / F# Major Low y Color Kick - High Sus4 (E). Test automático: la resonancia aparece en la nota elegida, cambia con Key, el acorde mayor suma la tercera y Ring alarga la nota.
- **MASTER:** el osciloscopio tiene dos gráficas (kick completo con envolvente y zoom con rueda del ratón) y el espectro muestra la media de los primeros 0,8 s (la referencia, a la misma sonoridad).

## Cambio de nombre
El plugin se llama ahora **GetAKick**. Archivos: `GetAKick.vst3` / `GetAKick.exe`. La carpeta de datos `Documents/HardKick` (presets, wavetables, cadenas de FX, favoritos) se migra sola a `Documents/GetAKick`. El instalador borra el `HardKick.vst3` antiguo. El identificador interno del plugin no cambia, asi que tus proyectos antiguos siguen cargando.

## Efecto Tail Shaper (v0.5.7)
Un efecto más de la lista de FX (**+ ADD FX -> Tail Shaper (evolving tail)**, en orden alfabético) que hace evolucionar la cola del kick con el tiempo, como en un kick de referencia. No hay pestaña aparte: lo añades donde lo quieras en la cadena (lo normal es **después de la distorsión / el clipper**), lo guardas dentro de los presets y de las cadenas de FX, y se puede automatizar como cualquier otro efecto. Trae presets propios (Edge Grain Only, Gentle Round, Mid Tone Swell 450, Reference Style Tail, Round + Duck Fundamental, Slow Bloom).
- **Gráfica** con las curvas en el tiempo (0-1,6 s). Arrastra **START** (cuándo empieza el cambio) y **LENGTH END** (cuándo termina); doble clic = valores por defecto (0,30 s / 0,40 s). Cada curva muestra su cantidad en la leyenda.
- **Round** (0-100 %): la onda se va mezclando con su fundamental suavizada, así la cuadrada pasa a redonda sin perder el nivel.
- **Fundamental Dip** (0-30 dB): baja la fundamental de la nota tocada un rato (el hueco que deja respirar al tono de medios).
- **Mid Tone** (0-18 dB) y **Mid Tone Freq** (150-1500 Hz, 450 por defecto): sube un tono de medios que aparece y se mantiene.
- **Brightness** (0-12 dB): abre los agudos.
- **Grain** (0-100 %): ruido solo en los flancos de la onda (flancos sucios).
- **Mix**, selector de fuentes (OSC 1-3, Noise, Transient, Sub) y envelope de actividad como el resto de efectos.
- **En los presets:** los de cola larga (Asym Crunch Raw, Euphoric Lead Tail, Euphoric Punch Drop, Hybrid Reverb Raw, Long Tail Harmonic, Modern Raw Mid Scoop, Punch Shaper Raw, Rawstyle Growl Head, Rawstyle Screech Sweep, Uptempo Industrial Clang) y, en versión suave, Frenchcore Crusher y Old School Hardstyle llevan un Tail Shaper justo antes del clipper final. Empieza después de la cabeza (desde ~0,15 s), sube el tono de medios (hasta +18 dB), abre agudos y recupera el nivel de la cola de tu kick de referencia; el clipper final lo recorta al mismo techo que la cabeza. Rawstyle Reference Tail (ya muy cerca de la referencia), Hardcore Gabber Slam, Gated Rawstyle Chop y Clean Tight Punch (kicks cortos o limpios por diseño) no lo llevan. Se puede quitar o editar desde la pestaña FX como cualquier otro efecto.
- Test automático: con Mix 0 el sonido es idéntico al de sin el efecto, el hueco baja la fundamental, el redondeo redondea y todo al máximo no da NaN (además de los tests genéricos de todos los efectos: ayuda, presets, estado y fuzz).

## GetAKick para Mac (macOS)
Versión universal (Apple Silicon M1/M2/M3/M4 e Intel), macOS 10.15 o superior. La compila GitHub Actions (`.github/workflows/build-macos.yml`) y la descargas del artefacto **GetAKick-macOS-…** (se piden varios tipos de runner a la vez y el nombre termina con el que haya conseguido máquina; todos son equivalentes):
- `GetAKick-macOS.pkg`: instalador. Permite elegir qué instalar: **VST3** (`/Library/Audio/Plug-Ins/VST3`, para Ableton Live, FL Studio, Cubase, Reaper, Bitwig...), **Audio Unit** (`/Library/Audio/Plug-Ins/Components`, para Logic Pro, GarageBand, MainStage) y la **app independiente** (`/Applications/GetAKick.app`).
- `GetAKick-macOS-bundles.zip`: los mismos tres paquetes sueltos, por si prefieres copiarlos a mano.
- **Firma:** están firmados solo "ad-hoc" (sin cuenta de desarrollador de Apple, ni notarización). Al abrir el `.pkg` macOS puede avisar de que no puede verificar al desarrollador: clic derecho sobre el `.pkg` → **Abrir**, o *Ajustes del Sistema → Privacidad y seguridad → Abrir igualmente*. Si macOS bloquea el plugin al cargarlo, quita la cuarentena: `xattr -dr com.apple.quarantine /Library/Audio/Plug-Ins/VST3/GetAKick.vst3` (y lo mismo con el `.component` y la `.app`). Con un certificado Developer ID se podría firmar y notarizar para que no salga ningún aviso.
- Los presets, wavetables y cadenas de FX se guardan en `~/Documents/GetAKick`, igual que en Windows.
- Si el DAW no lo ve: reescanea plugins (Ableton: *Preferencias → Plug-ins → Rescan*) y, en Logic, *Ajustes → Plug-in Manager → Reset & Rescan Selection*.
- Los mismos tests offline que en Linux se ejecutan en un Mac (Intel) en cada compilación y la validación `auval` del Audio Unit queda en el artefacto `GetAKick-macOS-logs-…` (informativos).
- **Compilarlo tú en un Mac:** `./build_mac.sh` (necesita Xcode Command Line Tools y CMake) compila todo y crea `dist/GetAKick-macOS.pkg`.
