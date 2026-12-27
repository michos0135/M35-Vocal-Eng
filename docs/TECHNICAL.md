# Documentación técnica

## Arquitectura

El proyecto tiene dos capas:

- `m35_core`: parser JSON, modelo/serialización NKA, gestión de bibliotecas y motor de audio. No depende de JUCE y se compila con C++20.
- `M35VocalEngine`: adaptador JUCE `AudioProcessor`, carga asíncrona de audio, estado del host y editor gráfico.

CMake genera un target VST3 con JUCE 8.0.9. Las pruebas del núcleo se pueden compilar con `M35_BUILD_PLUGIN=OFF`.

## Carga de presets y samples

`PresetLibrary` escanea recursivamente las carpetas `Presets` de cada raíz registrada. Cada entrada guarda su ruta, raíz de biblioteca y estado de favorito. Las raíces y favoritos se guardan en un archivo JSON de configuración del usuario. Cada snapshot publicado incrementa una revisión; el editor comprueba esa revisión en su temporizador y refresca la lista lateral sin hacer E/S en el hilo de la interfaz. En Windows, la primera ejecución también busca la biblioteca incluida en `Program Files/M35 Vocal Engine`.

Al cargar un preset, el worker de biblioteca lee el archivo NKA. Después, el cargador de samples resuelve las rutas y usa `AudioFormatManager` para decodificar WAV, AIFF y los formatos básicos disponibles, sin hacer esas consultas en el hilo de la interfaz. El worker crea un `Runtime` inmutable y lo publica con `std::atomic<std::shared_ptr<const Runtime>>`. Un contador de generación evita que una carga lenta pueda sobrescribir un preset más nuevo.

El hilo de audio no abre archivos ni reserva memoria para decodificar. Las voces tienen capacidad fija de 64. Las solicitudes obsoletas se descartan y los errores se muestran en la interfaz.

## Operaciones de biblioteca y hilo de mensajes

`PresetLibrary::runAsync` serializa el trabajo de archivos en el worker que ya utiliza para los rescans. Importación, guardado, guardado como, duplicado, borrado, favoritos y copia de samples no ejecutan esa E/S en el callback del botón. El worker no invoca callbacks mientras mantiene los locks; el editor publica los resultados con `MessageManager::callAsync` y usa `SafePointer` para evitar accesos a componentes destruidos. La aplicación del preset y las notificaciones de parámetros al host se hacen en ese hilo de mensajes, no dentro del callback original de FL Studio.

## Motores

### NOTES

Selecciona la capa cuya `root_note` está más cerca de la nota MIDI entrante. La velocidad de lectura se calcula con `2^((note-root+pitch)/12)`.

### SLICES

Usa los slices explícitos del preset o divide el sample en `slice_count` partes iguales. `midi_mapping` asocia una nota con un índice de slice. Las notas sin mapeo usan una selección modular determinista.

### LOOPS

Activa el bucle y calcula la velocidad para que el rango del sample dure `loop_beats` pulsos al BPM proporcionado por el indicador de posición de JUCE. El pitch adicional se mantiene como transposición del bucle. Con time-stretch granular, el avance entre granos conserva ese rate para no romper la sincronía con el BPM.

## Voz y DSP

Cada voz incluye interpolación lineal, conversión de sample rate de archivo a salida, paneo de potencia constante, ADSR, Start/End, reverse, loop y modo one-shot/loop/gated. El time-stretch utiliza dos granos con ventana Hann solapados cuando el factor es distinto de 1.0; es un enfoque granular en tiempo real, no un phase-vocoder offline.

El bus de efectos contiene:

- Delay con realimentación sincronizado al tempo.
- Reverb de comb filters y allpass.
- Chorus y flanger con delays modulados por LFO.
- Phaser con allpass modulados.
- Distorsión por `tanh`.
- EQ de shelf/pico en 200 Hz, 1 kHz y 8 kHz, y filtros low/high pass biquadráticos.
- Compressor con detector y ganancia suavizada.

Los parámetros se leen desde `AudioProcessorValueTreeState` en cada bloque, por lo que la automatización del host modifica el sonido sin recrear el preset.

## Estado del proyecto

`getStateInformation` guarda un XML con:

- JSON completo del preset.
- Ruta del preset, raíz de biblioteca e índice de la capa seleccionada.
- Árbol de parámetros de `AudioProcessorValueTreeState`.

`setStateInformation` restaura el árbol y vuelve a cargar los samples de forma asíncrona. Las rutas absolutas y relativas se resolvieron al guardar; si una biblioteca externa se movió, el usuario debe seleccionarla de nuevo.

## Límites y alcance

- Polifonía máxima: 64 voces.
- Carga defensiva máxima: 20 000 000 de frames por archivo.
- Los formatos propietarios `.NKI`, `.NKSN` y `.NCW` no son compatibles.
- El time-stretch granular es adecuado para texturas vocales, pero no sustituye un procesador offline de alta calidad.
- La compilación y las pruebas de integración con FL Studio deben ejecutarse en Windows; el repositorio no afirma haber generado un binario Windows en un entorno Linux.
