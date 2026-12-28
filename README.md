# M35 Vocal Engine

Instrumento virtual vocal modular para Windows 10 y Windows 11. El proyecto combina C++20, JUCE 8 y VST3 con un motor de samples, tres modos de reproducción, presets `.nka`, bibliotecas externas y un editor gráfico.

## Estado de validación

- El núcleo C++ compila y las pruebas pasan en Linux.
- Los 703 presets M35 aproximados y las referencias a samples incluidos fueron validados; no incluyen el audio original de EXHALE.
- El procesador y el editor se validaron sintácticamente contra las cabeceras de JUCE 8.0.9.
- GitHub Actions compila el VST3 Release en `windows-2022` y ejecuta CTest.
- El mismo workflow genera el instalador Inno Setup y publica el VST3, el instalador y los recursos como artefactos descargables.
- La carga y el funcionamiento dentro de FL Studio todavía deben validarse en Windows; la compilación no sustituye esa prueba.

## Funcionalidad implementada

### Motores de sonido

- **NOTES:** reproducción cromática mediante notas MIDI y `root_note`.
- **SLICES:** fragmentos asignables a notas, con slices explícitos o división automática.
- **LOOPS:** reproducción de frases completas sincronizada con el BPM del host.

### Presets y bibliotecas `.nka`

- JSON válido internamente, con extensión `.nka` y versión `M35_NKA` 1.
- Importación aproximada de arrays EXHALE `%presets__buffer`; no ejecuta KSP ni reproduce el audio original.
- Búsqueda en vivo por nombre, categoría, autor y descripción sin decodificar samples.
- En arrays Kontakt, el importador busca primero un WAV/AIFF con el mismo nombre que el preset; si no existe, elige un fallback local determinista. Ese fallback no equivale al sonido original de EXHALE.
- Carga, guardado, guardado como, duplicado y eliminación controlada.
- Importación de archivos y carpetas completas.
- Búsqueda por nombre o descripción, filtro por categoría y filtro de favoritos.
- Creación de categorías y botón **RESCAN**.
- Carpetas externas seleccionables y persistencia de raíces y favoritos.
- Resolución de rutas absolutas y relativas a presets, biblioteca y samples.

### Editor y audio

- Nombre, categoría, descripción, samples, root note, pitch, volumen, pan, Start/End, reverse, loop y ADSR.
- Mapeo MIDI editable con líneas `nota=slice`, por ejemplo `60=0`.
- Pitch shift, time-stretch granular, reverse, loop, reverb, delay, chorus, phaser, flanger, distortion, EQ, low pass, high pass y compressor.
- Controles registrados como parámetros automatizables mediante `AudioProcessorValueTreeState`.
- Recuperación del preset, las rutas y los parámetros al guardar y reabrir el proyecto.

### Interfaz

Panel azul noche con paneles redondeados, acentos violetas y cian, botones con estados hover/presionado, controles circulares, waveform y distribución en tres zonas:

- Izquierda: navegador de presets con contador, búsqueda, categorías, favoritos, nombre, categoría y modo de cada fila. Se actualiza automáticamente cuando termina el escaneo; incluye mensajes claros para biblioteca vacía y búsqueda sin resultados.
- Centro: sample, waveform, motor, ADSR y controles de capa.
- Derecha: efectos.
- Inferior: guardado y configuración avanzada.

En la primera ejecución, el plugin busca la biblioteca incluida en el directorio de trabajo y en `Program Files/M35 Vocal Engine` (Windows). También puedes seleccionar otra carpeta con **LIBRARY**.

## Estructura de la biblioteca

```text
M35 Vocal Engine/
├── M35 Vocal Engine.vst3       # generado al compilar
├── Presets/
│   ├── EXHALE Ambient/
│   ├── EXHALE Indie/
│   ├── EXHALE Loops/
│   ├── EXHALE Notes/
│   ├── EXHALE Slices/
│   └── Custom/
└── Samples/
    ├── Choir/
    ├── Vocal/
    ├── Atmosphere/
    ├── Loops/
    └── Custom/
```

La raíz de una biblioteca es la carpeta que contiene `Presets` y `Samples`. Ejemplo de referencia dentro de un preset:

```text
Samples/Vocal/voice01.wav
```

## Compilación en Windows con GitHub Actions

No es necesario instalar Visual Studio en el PC para obtener los binarios. El workflow `.github/workflows/build-windows.yml` usa un runner de Windows, configura CMake en Release, compila `M35VocalEngine_VST3`, ejecuta CTest y genera el instalador con Inno Setup.

1. Abra **Actions** en el repositorio y seleccione **Build M35 Vocal Engine - Windows**.
2. Ejecute el workflow en la rama correspondiente.
3. Descargue el artefacto `M35-Vocal-Engine-Windows-*` desde la ejecución completada.

El artefacto contiene el paquete VST3, el instalador `M35-Vocal-Engine-Setup-Win64.exe`, los presets, los samples y la documentación. JUCE 8.0.9 se descarga durante la configuración con `FetchContent`; el plugin no necesita Internet al ejecutarse. Para una compilación offline de dependencias use `-DFETCHCONTENT_SOURCE_DIR_JUCE` con una copia local de JUCE 8.0.9.

Para compilar solamente el núcleo y sus pruebas en un entorno que ya tenga CMake:

```powershell
cmake -S . -B build-core -DM35_BUILD_PLUGIN=OFF -DM35_BUILD_TESTS=ON
cmake --build build-core --config Release
ctest --test-dir build-core -C Release --output-on-failure
```

Consulte `docs/BUILD_WINDOWS.md` para instalación y verificación.

## Uso en FL Studio

1. Copie el `.vst3` a una carpeta VST3 reconocida por FL Studio y actualice el escaneo de plugins.
2. Abra **M35 Vocal Engine** como instrumento.
3. Pulse **LIBRARY** y seleccione la carpeta que contiene `Presets` y `Samples`.
4. Pulse **RESCAN** y haga clic en un preset para cargarlo sin reiniciar FL Studio.
5. Toque el teclado MIDI. En **LOOPS**, el bucle sigue el tempo del proyecto.
6. Use **NEW PRESET**, edite los controles y pulse **SAVE PRESET** o **SAVE AS**.
7. **ADD SAMPLE** copia un archivo de audio a `Samples/Custom` y lo asocia al preset.
8. **IMPORT NKA** e **IMPORT FOLDER** incorporan presets a la biblioteca. Los samples disponibles se copian a `Samples/Imported` y las rutas se actualizan.

WAV y AIFF se cargan mediante JUCE. También se registran los formatos básicos disponibles en la compilación de JUCE, como FLAC, OGG o MP3 según la plataforma.

Los formatos `.NKI`, `.NKSN` y `.NCW` se identifican como tipos separados, pero **no se declara compatibilidad con ellos**: su lectura propietaria no está implementada. Los arrays `.NKA` de EXHALE guardan estado de preset, no audio; para obtener un sonido original se necesitan samples WAV/AIFF extraídos o renderizados desde Kontakt. El motor busca assets por nombre de preset y, si no encuentra coincidencia, usa un fallback local claramente aproximado.

## Formato NKA

Ejemplo conceptual y válido:

```json
{
  "format": "M35_NKA",
  "version": 1,
  "name": "Etherium",
  "category": "Ambient",
  "author": "M35",
  "engine": "LOOPS",
  "playback": "LOOP",
  "samples": [
    {
      "file": "Samples/Atmosphere/etherium.wav",
      "root_note": 60,
      "volume": 0.82,
      "loop": true
    }
  ],
  "effects": {
    "reverb": 0.55,
    "delay": 0.25,
    "chorus": 0.18
  },
  "envelope": {
    "attack": 0.4,
    "decay": 0.5,
    "sustain": 0.75,
    "release": 1.8
  }
}
```

El esquema completo, incluidos `slices`, `midi_mapping`, rangos y resolución de rutas, está en `docs/NKA_FORMAT.md`.

## Arquitectura y tiempo real

- `src/Core/`: JSON, presets, bibliotecas y motor de audio sin dependencia de JUCE.
- `src/Plugin/`: procesador JUCE, carga asíncrona de samples, estado del host y editor.
- Las voces tienen capacidad fija de 64 y `processBlock` no realiza E/S de disco.
- El cargador trabaja en un hilo secundario; el audio usa punteros de lectura protegidos y nunca toca contadores `shared_ptr` en tiempo real.
- La decodificación se cancela por bloques si el usuario elige otro preset y limita la memoria residente a 64 MiB por preset.
- Las solicitudes de carga obsoletas se descartan para evitar condiciones de carrera.
- Los rescans de biblioteca se ejecutan en segundo plano y las categorías se mantienen en caché para no bloquear la interfaz.
- Importar, guardar, guardar como, duplicar, eliminar y copiar samples se encola en el worker de biblioteca; la GUI y las notificaciones al host se publican mediante el hilo de mensajes de JUCE.
- Los picos de waveform se calculan durante la carga asíncrona de samples, no al pulsar cada botón.
- Cada sample tiene un límite de 3 millones de frames y el preset completo un presupuesto de 64 MiB para evitar asignaciones excesivas en el DAW.
- El time-stretch usa granos solapados cuando el factor se aleja de 1.0; no es un phase-vocoder offline.
- En `low_pass` y `high_pass`, 0 significa bypass y 1 significa filtrado máximo.

## Pruebas y assets de demostración

```bash
ctest --test-dir build-core --output-on-failure
python3 tools/generate_demo_assets.py
```

Las pruebas cubren JSON/NKA y números no finitos, bibliotecas, favoritos, importación, rutas entre bibliotecas y fuera de registros, tareas asíncronas de biblioteca y sus errores/cierre, los tres motores, release, estéreo, conversión de sample rate, EQ, time-stretch granular y samples ausentes. También comprueban que los presets incluidos encuentran sus samples y que los presets convertidos están identificados como aproximaciones. Además de CTest, el núcleo se puede ejecutar con AddressSanitizer y UndefinedBehaviorSanitizer.

Se incluyen **703 presets M35 aproximados** basados en los nombres y la categoría de los archivos suministrados, y **8 samples sintetizados originales**. No se incluye el audio original de EXHALE ni se copian los arrays NKA, NKI, NKC, NKX o NKR. Se excluyen `--- SCAN ---.nka` y cuatro variantes duplicadas por espacios en el nombre. El generador de assets solo regenera los samples demo de forma predeterminada; `--demo-presets` es una opción explícita para generar los nueve presets demo antiguos.

Para repetir la conversión aproximada, el directorio de salida debe estar vacío o ser nuevo:

```bash
python3 tools/convert_exhale_presets.py \
  --source "/ruta/Library Data/Exhale Presets" \
  --metadata "/ruta/Library Data/Exhale Meta Data/name.nka" \
  --output "/ruta/temporal/Presets" \
  --samples Samples
```

## Instalador Windows

El workflow de GitHub Actions instala Inno Setup únicamente en el runner y genera `dist/M35-Vocal-Engine-Setup-Win64.exe`. El `.exe` se descarga desde la release de GitHub; el script fuente está en `installer/Windows/M35VocalEngine.iss`. El instalador incluye el VST3, presets, samples y documentación, y copia el VST3 también a `C:\Program Files\Common Files\VST3` para que FL Studio pueda escanearlo.

## Terceros

JUCE 8.0.9 se obtiene mediante FetchContent e incluye las cabeceras del VST3 SDK en su distribución. Revise `THIRD_PARTY.md` y las licencias de JUCE y Steinberg antes de redistribuir. El plugin no contiene analítica ni requiere servicios externos en tiempo de ejecución.
