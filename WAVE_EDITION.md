# VIBEMACHINE WAVE EDITION 1.4.4 para M-VAVE FM-1

La versión sintetizador de VIBEMACHINE: un groovebox de **3 pistas de sintetizador simultáneas** (sin batería), con el mismo secuenciador de patterns, modo SONG, PERFORM, rack de 11 efectos y sincronía MIDI que la BEAT EDITION. La interfaz está en inglés.

*Vibecoded by Naik.*

Pistas: **BASS, LEAD y KEYS** (acordes o arpegios). Los nombres son solo de referencia: **cada pista puede cargar cualquiera de los 40 sonidos** y editarlo entero.

## Novedades 1.4.4

- **Se instala encima de cualquier otro firmware.** El instalador web (`CREAR_INSTALADOR.bat`) reconoce si el FM-1 tiene el original V15 u otro firmware de la comunidad y lo reemplaza directamente, sin activar el "force flash". Solo pide confirmar. El otro firmware tiene que aceptar actualizaciones por USB-MIDI, como todos los del hub.
- **Identidad propia para The Firmware Hub: FM-1_8962452.**

## Novedades 1.4.3

- **Skin por defecto: PINK (rosado).** Se aplica la primera vez que se enciende; si ya tenías una skin guardada, la mantiene (se cambia en SETTINGS → THEME).
- **El Bluetooth se maneja con las perillas**: en CONNECT, BLUETOOTH enciende/apaga, MODE elige VISIBLE o SEARCH (y busca solo), DEVICE elige el equipo y LINK conecta o desconecta. Una línea en pantalla dice siempre el paso siguiente. Ver "Bluetooth con las perillas".

## Novedades 1.4.2

- **Bluetooth: se acabaron los BPM gigantes.** El Bluetooth entrega el clock a ráfagas (varios pulsos juntos), y el tempo se calculaba con los primeros 2 o 3 pulsos, que llegaban casi al mismo tiempo: de ahí salían lecturas como 5000 BPM. Ahora el tempo se mide sobre uno o dos tiempos completos, solo acepta valores entre 20 y 400 BPM, y los cambios reales de tempo se siguen al tiro.
- **El clock de salida ya no se corta**: si el Bluetooth se llenaba un instante, el firmware original mandaba un STOP al otro equipo y botaba los pulsos siguientes. Ahora el clock y el Start/Stop esperan su turno y salen todos, en orden.
- **Clock más parejo**: mientras se dibuja la pantalla, el MIDI se sigue enviando (antes podía esperar hasta 12 ms).

## Novedades 1.4.1

- **MIDI arreglado (USB y Bluetooth)**: el firmware original mandaba su propio clock a su propio tempo, mezclado con el de VIBEMACHINE, y por eso el otro equipo no se sincronizaba. Ahora sale un solo clock, el de VIBEMACHINE.
- Si llega un clock externo, VIBEMACHINE deja de mandar el suyo y solo reenvía el de afuera (CLOCK THRU). El reenvío nunca vuelve al puerto de donde vino, así que dos equipos conectados no se devuelven el clock entre ellos.
- **PORTS** en SETTINGS: ALL (por defecto, manda por USB, Bluetooth y DIN), USB o BLE.
- **Nombre Bluetooth: VM-W1**. Así lo ven Ableton, el celular u otro FM-1. Ver "Bluetooth con las perillas".

## Novedades 1.4

- **Síntesis a fondo en ENV y LFO**: ENV abre las envolventes y LFO abre el LFO, cada uno con su gráfico. Cada sonido pasa de 32 a 40 parámetros: key tracking, velocidad hacia el filtro y el volumen, pitch envelope con su propio decay, sustain en la envolvente de modulación, fade in del LFO y LFO que se reinicia con cada nota. Ver "Diseñar el sonido".
- MIXER y SOUNDS siguen ahí: se abren apretando ENV o LFO por segunda vez.

## Novedades 1.3

- **11 efectos, solo en las teclas negras**, y eliges qué efecto va en cada una. En la página FX las **blancas cambian de pattern**.
- La memoria de audio de los efectos de tiempo pasa de 8 a 16 bits (más limpio; dura 0,37 s).
- Los bancos guardados con versiones anteriores se siguen leyendo; de sus 27 efectos se conservan los de las teclas negras.

## Novedades 1.2

- **Efectos editables a fondo**: 29 tipos con 4 parámetros cada uno, más WET. Ver la sección FX.
- **Skin PINK** (SETTINGS → SKIN) y **VIBECODED BY NAIK** en el arranque y en SETTINGS.
- Código limpio y sin restos de la versión batería.
- Para que el firmware quepa en el FM-1 se quitaron tres partes del firmware original que VIBEMACHINE no usa: los proyectos de fábrica, el banco de samples y las librerías de voces DX7. Además se quitaron los proyectos del sintetizador original (guardar, cargar, importar y exportar). Por eso el workbench web ya no puede cargar samples, bancos DX7 ni proyectos en el equipo; la actualización de firmware sigue funcionando igual.

## El motor de cada pista

Cada pista es un sintetizador monofónico con acordes y unísono:
- **OSC A** con 12 formas de onda que se transforman con MORPH:
  - SAW y PULSE (ancho de pulso).
  - SHAPE: va de seno a triángulo, a sierra y a cuadrada, estilo wavetable.
  - FOLD: wavefolder, el growl.
  - FM, SYNC (hard sync) y PHASE (distorsión de fase).
  - CHIP (pulso 12,5/25/50 %) y NES TRI.
  - VOWEL: formantes A-E-I-O-U, para el "yoi" y voces de robot.
  - NOISE (ruido afinado) y BITS (sierra escalonada).
- **UNISON** de 1 a 4 voces con DETUNE y SPREAD estéreo (supersaw).
- **CHORD**: la pista toca acordes paralelos (octava, quinta, mayor, menor, menor 7, mayor 7, sus4).
- **OSC B** con otra onda, afinable ±24 semitonos; **SUB** una octava abajo; **NOISE**.
- **DRIVE**, **filtro** (LP 12, LP 24, banda, agudos u OFF) con resonancia, y **CRUSH** (bits y frecuencia de muestreo).
- **Envolvente de filtro**, que también mueve el MORPH (ENV>MORPH), y **envolvente de amplitud ADSR**.
- **LFO sincronizado al tempo** (2 compases … 1/32, con tresillos) o libre en Hz. Formas: seno, triángulo, sierra, cuadrada, random y rampa. Puede mover el corte (wobble), el MORPH (growl), la afinación (vibrato, láser) y el volumen (trémolo o efecto pump/sidechain con RAMP UP).
- **GLIDE** y **SLIDE** por paso, al estilo 303.

## Los 40 sonidos

| Familia | Sonidos |
|---|---|
| Bajos | WOBBLE, GROWL, YOI, REESE, SUB, ACID, FM BASS, CHIP BASS, ROUND BASS, NEURO |
| Leads | SUPERSAW, SYNC LEAD, CHIP LEAD, GLASS, FUZZ LEAD, PORTA LEAD, SCREECH, ROBOT VOX, VOWEL LEAD |
| Pads y acordes | DREAM PAD, FUTURE CHORD, WARM PAD, STRINGS, ORGAN, TAPE KEYS, GLITCH CHORD |
| Plucks | PLUCK, BELL FM, MARIMBA, ARP SAW, CRYSTAL |
| Chip | CHIP ARP, NES PULSE, CHIP BELL, POCKET WAVE |
| Computador y FX | BLEEPS, LASER, MODEM, SIREN, NOISE SWEEP |

**Sets** (3 sonidos listos, uno por pista): DUBSTEP, RIDDIM, FUTURE, CHIPTUNE, GLITCH POP, PSYCH POP, COMPUTER, ACID, TRANCE, SYNTHWAVE, DNB, AMBIENT.

Los sonidos y sets están en `tools/gen_sounds.py`. Si quieres cambiarlos, se editan ahí y se regeneran con `python tools/gen_sounds.py app/vd/vd_sounds.inc`.

## Botones y páginas

| Botón | Página |
|---|---|
| HOME | **VIBE**: osciloscopio y **teclado**. HOME otra vez abre **NOTES**, la grilla |
| EDIT | **SOUND**: osciladores, voz y filtro (5 páginas) |
| ENV | **ENVELOPES**: envolventes con gráfico (3 páginas). ENV otra vez abre **MIXER** |
| LFO | **LFO**: forma y destinos con gráfico animado (2 páginas). LFO otra vez abre **SOUNDS** |
| FX | **FX**: 11 efectos en las negras (29 tipos, 4 parámetros cada uno); las blancas cambian de pattern |
| ARP | **RANDOM**. Dentro de RANDOM, ARP genera y SEL+ARP muta |
| SEQ | **PATTERNS**. SEQ otra vez abre **SONG**. SEL+SEQ activa el modo canción |
| GLO | **SETTINGS**. GLO otra vez abre **CONNECT** |
| SEL (tocarlo solo) | **PERFORM** |
| SAVE | Guardar el banco (SEL+SAVE: ajustes) |
| PLAY / REC | Play/stop (SEL+PLAY: desde el paso 1) / grabar (SEL+REC: tap tempo) |

### VIBE: tocar y grabar
- **Las 27 teclas son un teclado** de la pista elegida. Las teclas de la escala quedan encendidas y la tónica parpadea.
- **SELECT** cambia de pista. **OCT− / OCT+** cambian la octava (cada pista guarda la suya).
- **REC con PLAY**: graba en vivo, cuantizado al paso más cercano.
- **REC con el secuenciador detenido**: grabación paso a paso. Cada tecla escribe una nota en el cursor y avanza; **SEL+tecla** deja un silencio.
- En SOUND y SOUNDS las teclas también tocan, así puedes ajustar el sonido mientras lo escuchas.

### NOTES: editar los pasos
- Arriba, las 3 pistas. Abajo, la pista elegida con el nombre de cada nota.
- **Negras 1–3**: elegir la pista.
- **Blanca (soltar)**: un paso vacío recibe la última nota usada. Otra vez: **roll**. Otra vez: borrar.
- **OCT− + blanca**: acento. **OCT+ + blanca**: **slide**. El slide liga la nota con la siguiente; con la misma nota, la deja sostenida.
- **Mantener una blanca y girar K1/K2/K3**: nota ±1 semitono, ±1 octava y tipo de paso (nota, acento, slide, roll).
- **Negras 7 y 8**: transponen la pista −1 / +1 semitono (con SEL: ±12).
- **Negras 9–11**: deshacer / mutar / copiar (SEL: pegar).
- OCT−/OCT+ solos: página de pasos.
- Perillas: K1 nivel, K2 transposición, K3 corte, K4 sonido. Con SEL: swing, largo, BPM, paneo.

### SOUNDS: qué suena en cada pista
- **SELECT** elige la pista y **ALGORITHM** cambia su sonido; se escucha al instante.
- **SEL+ALGORITHM** carga un set completo.
- ALGORITHM también cambia el sonido de la pista en NOTES, VIBE y SOUND.

### Diseñar el sonido: SOUND, ENVELOPES y LFO

Cada sonido tiene **40 parámetros**, repartidos en tres botones. En las tres páginas:
- **K1–K4** editan los 4 parámetros de la página; SEL+perilla es ajuste fino.
- **OCT− / OCT+** pasan de página.
- **SELECT** cambia de pista y **ALGORITHM** cambia el sonido; SEL+ALGORITHM lo vuelve a su versión original.
- **Las 27 teclas tocan** la pista, así escuchas cada cambio al instante.

**EDIT → SOUND**

| Página | K1 | K2 | K3 | K4 |
|---|---|---|---|---|
| OSC A | onda | morph | unísono (1–4) | detune |
| OSC B | onda | morph | afinación (±24) | mezcla A/B |
| VOICE | sub | ruido | acorde | glide |
| FILTER | tipo (LP12, LP24, banda, agudos, off) | corte | resonancia | drive |
| TONE | key tracking | velocidad → filtro | crush | spread estéreo |

**ENV → ENVELOPES** (con el dibujo de la envolvente)

| Página | K1 | K2 | K3 | K4 |
|---|---|---|---|---|
| AMP ENVELOPE | attack | decay | sustain | release |
| MOD ENVELOPE | attack | decay | sustain | cantidad hacia el corte del filtro |
| ENV ROUTING | envolvente → morph | **pitch envelope** (±24 semitonos) | decay del pitch | velocidad → volumen |

La envolvente de modulación ahora tiene sustain (pads que se abren y se quedan abiertos), y el pitch envelope sirve para golpes de bajo, zaps y láseres.

**LFO → LFO** (con el dibujo de la onda y un punto que recorre el ciclo)

| Página | K1 | K2 | K3 | K4 |
|---|---|---|---|---|
| LFO WAVE | velocidad (2 compases … 1/32 o libre en Hz) | forma | fade in | modo (FREE o RESTART en cada nota) |
| LFO ROUTING | → corte | → morph | → afinación | → volumen |

Con RESTART el wobble empieza siempre igual en cada nota; con FREE sigue al compás. El fade in sirve para vibratos que aparecen de a poco.

Los bancos guardados con versiones anteriores se leen bien: los 8 parámetros nuevos empiezan en un valor neutro y el sonido queda igual que antes.

### RANDOM: ideas completas
Escribe las 3 pistas de una vez, en tu tonalidad: bajo, melodía con pregunta y respuesta, y en KEYS acordes (sostenidos, golpes o con efecto pump) o arpegios, según el estilo.
- **K1** estilo (al cambiarlo se propone su escala), **K2** largo (16/32/64), **K3** densidad, **K4** variación.
- **SELECT**: tónica. **ALGORITHM**: escala (menor, mayor, dórica, frigia, armónica, pentatónicas, lidia).
- **SEL+ALGORITHM**: STYLE (carga el set y el tempo del estilo) o MINE (mantiene tus sonidos).
- 12 estilos: DUBSTEP, RIDDIM, FUTURE, CHIPTUNE, GLITCH POP, PSYCH POP, COMPUTER, ACID, TRANCE, SYNTHWAVE, DNB y AMBIENT.

## FX: 11 efectos en las teclas negras, 29 tipos, 4 parámetros cada uno

Las **11 teclas negras** son los 11 efectos. **Tú eliges qué efecto va en cada negra**, entre 29 tipos.

En la página **FX**:
- **Negra (mantener)**: el efecto suena. **SEL+negra**: queda fijo (latch). Al tocar una negra, ese efecto queda elegido para editarlo.
- **Blancas 1–16**: cambian de pattern (si está sonando, cambia al final del compás), igual que en PATTERNS.
- **ALGORITHM**: el tipo de efecto de la negra elegida. Al cambiarlo se cargan valores de partida pensados para ese tipo.
- **K1–K4**: los 4 parámetros del efecto (A–D). Con SEL+perilla el ajuste es fino.
- **OCT− / OCT+**: segunda página de perillas: WET (mezcla), TYPE, LATCH y RESET (vuelve a los valores de partida).
- **SELECT**: recorre las 11 negras sin hacerlas sonar.
- En PATTERNS y SONG las negras tocan los mismos 11 efectos.
- Por MIDI: CC 20–30 mantienen los efectos 1–11, CC 102–112 los fijan, y CC1/74/71/72 mueven los parámetros A–D del efecto que suena.

Por defecto, de izquierda a derecha: FILTER, SLICER, MANGLE, STUTTER, ROLL, DELAY, REVERB, PUMP, DIST, TAPE STOP y WAH.

| Efecto | A | B | C | D |
|---|---|---|---|---|
| DIST | drive | tono | tipo (soft, hard, fold, bite) | nivel |
| DELAY | tiempo (1/16 … 1/2) | feedback | tono de las repeticiones | modo (mono, wide, ping pong) |
| REVERB | tamaño | damp | ancho estéreo | corte de graves |
| CRUSH | bits | frecuencia | drive | suavizado |
| SHUTTER | ritmo | apertura | suavizado | profundidad |
| PHASER | velocidad | feedback | profundidad | centro |
| GATE | patrón (P1–P8) | suavizado | profundidad | largo |
| FILTER | barrido (lowpass ↔ hipass) | resonancia | drive | wobble a 1/8 |
| STUTTER | largo | decay | afinación (±12) | gate |
| RING | frecuencia | profundidad | forma (seno → cuadrada) | deriva |
| FLANGER | velocidad | profundidad | manual | estéreo |
| TAPE STOP | tiempo | curva | wobble | oscurecer |
| REVERSE | largo | decay | tono | swell |
| SCATTER | grano | probabilidad de reversa | rango | probabilidad de cambio de afinación |
| ROLL | inicio | aceleración | tono | largo mínimo |
| FREEZE | tamaño | tono | deriva | nivel |
| OCT DOWN | ventana | seco | tono | drive |
| SLICER | corte (1/8, 1/16, 1/32) | caos | probabilidad de reversa | rango |
| BITFLIP | bits | cantidad | velocidad | modo (xor, zero, set) |
| COMB | afinación | feedback | damp | apertura estéreo |
| MANGLE | corte | caos | silencios | stutter |
| **CHORUS** | velocidad | profundidad | voces (1–3) | ancho |
| **AUTO PAN** | ritmo (1 compás … 1/32) | profundidad | forma | fase |
| **PUMP** | ritmo (1/2 … 1/16) | profundidad | release | attack |
| **TAPE** | wow | flutter | saturación | tono |
| **WAH** | frecuencia | resonancia | recorrido | modo (LFO 1/4, 1/8, 1/16, envolvente) |
| **SQUASH** | cantidad | ratio | attack | release |
| **PITCH** | intervalo (−12 … +12) | seco | ventana | detune (±50 cents) |
| **FORMANT** | vocal (A-E-I-O-U) | movimiento (sincronizado) | resonancia | drive |

Los tipos en negrita son nuevos. PUMP hace el efecto sidechain al tempo, SQUASH es un compresor con ganancia automática, PITCH transpone o engrosa con detune y FORMANT convierte cualquier sonido en una vocal que se mueve.

Los FX no alteran la pantalla.

## PATTERNS y SONG (igual que la BEAT)

- 16 patterns por banco y **6 bancos (A–F)**: 96 patterns, igual que la BEAT.
- **Blanca**: elegir pattern; si está sonando, cambia al final del compás. Mantener una y tocar otra: copiar. **SEL+blanca**: borrar.
- **Negras**: los 11 FX de sus teclas (mantener = momentáneo, SEL+negra = latch). **ALGORITHM**: banco.
- **PRESETS** (perilla grande): siguiente pattern desde cualquier página.
- SONG: hasta 32 pasos de cadena, en LOOP o LINEAR. Las negras también tocan FX.

## PERFORM (tocar SEL solo)

- **Blancas 1–8 (mantener)**: HALF, ROLL ALL, REVERSE, REPEAT, RANDOM, **OCT UP** (todo una octava arriba), **BASS ONLY** (solo el bajo, para el drop) y **NO BASS**.
- **Blancas 9–16**: saltar a los patterns 1–8.
- **Negras 1–3**: mute (SEL: solo).

## MIDI

- **Entrada**: el canal N toca BASS, N+1 LEAD y N+2 KEYS. Con OMNI, cualquier canal toca la pista elegida. Por defecto N es 1, o sea canales 1–3.
- **NOTES OUT**: cada pista manda sus notas por su canal (N…N+2), con note off real según el largo de la nota.
- Clock, Start/Stop, SYNC AUTO/EXTERNAL y Program Change: igual que la BEAT.
- FX remotos: CC 20–30 mantienen los efectos 1–11, CC 102–112 los fijan, y CC 1/74/71/72 mueven los parámetros A–D. En la WAVE las notas tocan las pistas, así que los FX van solo por CC.
- Akai APC mini: igual que la BEAT, con filas = pistas (BASS abajo).
- USB MIDI y BT MIDI como en la BEAT (CONNECT). Por Bluetooth se anuncia como **VM-W1**.
- Mientras llega un clock externo no manda el suyo; CLOCK THRU lo reenvía a los otros puertos (nunca al de origen).

## Bluetooth con las perillas (página CONNECT)

GLO dos veces abre CONNECT. Todo se maneja con las 4 perillas de abajo, y la pantalla siempre dice en una línea qué hacer después.

| Perilla | Qué hace |
|---|---|
| **BLUETOOTH** (K1) | Derecha: encender. Izquierda: apagar |
| **MODE** (K2) | Derecha: **SEARCH** (busca otros equipos, la búsqueda parte sola). Izquierda: **VISIBLE** (otros lo encuentran a él) |
| **DEVICE** (K3) | Elige un equipo de la lista (SELECT también sirve) |
| **LINK** (K4) | Derecha: **conectar** al equipo elegido. Izquierda: desconectar |
| ALGO | Derecha: buscar de nuevo. Izquierda: borrar emparejamientos guardados |

Cada giro hace una sola acción, aunque gires rápido. Las teclas ya no hacen nada en CONNECT.

**Conectar dos FM-1:**

1. Los dos encendidos. Uno queda en **VISIBLE** (es como arrancan).
2. En el otro: CONNECT y gira **MODE a la derecha** (SEARCH). Busca durante 15 s.
3. En la lista aparece **VM-B1** (BEAT) o **VM-W1** (WAVE). Elígelo con **DEVICE** y gira **LINK a la derecha**. Cuando arriba diga MIDI READY, están conectados.
4. El que va a mandar el tempo queda con **SYNC AUTO** y **CLOCK OUT** encendido; el otro con SYNC AUTO o EXTERNAL. Al darle PLAY al maestro, el otro arranca solo.

Si dos equipos están en SEARCH no se ven: uno tiene que estar en VISIBLE.

## Memoria

- 6 bancos (A–F). Cada banco guarda 16 patterns, los 3 sonidos editados, los 11 efectos, la canción, la tónica y la escala.
- Copia doble con CRC y autoguardado con el equipo detenido.
- **Importante**: la BEAT y la WAVE usan la misma zona de memoria del FM-1 (los proyectos 1–14). Cada una reconoce solo sus propios bancos. Si instalas la WAVE y guardas, se borran los bancos de la BEAT, y al revés.

## Compilar e instalar

1. Instala el toolchain JieLi 2.5.3. Para eso hay que instalar Code::Blocks primero, abrirlo y cerrarlo una vez.
2. Ejecuta `CREAR_INSTALADOR.bat`. Genera `VIBEMACHINE-WAVE-Instalador.html` (y `VIBEMACHINE-WAVE.fwsc`). Con `COMPILAR.bat` sale solo el `.fwsc`.
3. Abre el HTML en Chrome o Edge y ve a Device Update. Ahí usa Connect device, luego Enable force flash, y después Force flash.
4. Desde esa misma página se puede volver al firmware original V15 o instalar la BEAT.

Si la compilación dice "does not fit", mándame la línea `FM1: … bytes app image`. Esa línea dice cuánto ocupa el firmware y con ella recorto lo justo.

**Rendimiento:** con 3 pistas, el peor caso (todas con 4 voces de unísono, filtro de 24 dB y notas en todos los pasos) usa en el simulador un 25 % más que la BEAT con todas sus partes sonando (antes, con 6 pistas, era el doble). No pude medirlo en el equipo.
