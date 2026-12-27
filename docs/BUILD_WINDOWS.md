# Compilación y empaquetado en Windows

## Requisitos

- Windows 10 o Windows 11 de 64 bits.
- Visual Studio 2022 con la carga de trabajo **Desktop development with C++**.
- CMake 3.22 o posterior y Git.
- Opcional: Inno Setup 6 para crear el instalador.

JUCE 8.0.9 se descarga durante la configuración con CMake `FetchContent`. El VST3 SDK se distribuye con JUCE; no se necesita registrar ni descargar otro SDK propietario. Para compilar sin Internet, descomprima o clone JUCE 8.0.9 previamente y pase `-DFETCHCONTENT_SOURCE_DIR_JUCE=C:\rutas\JUCE-8.0.9` a CMake.

## Compilar el VST3

Abrir **Developer Command Prompt for VS 2022** y ejecutar desde la raíz del repositorio:

```powershell
cmake -S . -B build-windows -G "Visual Studio 17 2022" -A x64 -DM35_BUILD_PLUGIN=ON -DM35_BUILD_TESTS=ON
cmake --build build-windows --config Release --target M35VocalEngine_VST3
ctest --test-dir build-windows -C Release --output-on-failure
```

El plugin se genera en:

```text
build-windows/M35VocalEngine_artefacts/Release/VST3/M35 Vocal Engine.vst3
```

Para una compilación del núcleo sin JUCE:

```powershell
cmake -S . -B build-core -DM35_BUILD_PLUGIN=OFF -DM35_BUILD_TESTS=ON
cmake --build build-core --config Release
ctest --test-dir build-core -C Release --output-on-failure
```

## Instalar manualmente

Copiar el archivo `.vst3` en `C:\Program Files\Common Files\VST3` o en la carpeta VST3 configurada en FL Studio. Copiar también las carpetas `Presets` y `Samples` en una ubicación escribible, por ejemplo:

```text
C:\Program Files\M35 Vocal Engine\
├── M35 Vocal Engine.vst3
├── Presets\
└── Samples\
```

En el plugin, pulse **LIBRARY**, seleccione `C:\Program Files\M35 Vocal Engine` y después **RESCAN**. Si la carpeta de Programas requiere privilegios, use `C:\M35 Vocal Engine` o la carpeta de documentos del usuario.

## Crear el instalador

1. Compilar el VST3 en Release como se indica arriba.
2. Instalar Inno Setup.
3. Desde la raíz del repositorio, ejecutar:

```powershell
iscc installer\Windows\M35VocalEngine.iss
```

El script busca el artefacto en `build-windows` y genera:

```text
dist\M35-Vocal-Engine-Setup-Win64.exe
```

El instalador incluye el VST3, los presets, los samples y la documentación. No se incluye un `.exe` precompilado en el repositorio.

## Verificación en FL Studio

- Reiniciar el escaneo de plugins de FL Studio después de copiar el VST3.
- Comprobar que el plugin aparece como instrumento y acepta MIDI.
- Seleccionar la biblioteca y pulsar **RESCAN**.
- Cargar `Etherium.nka`, tocar notas y modificar un efecto con automatización.
- Guardar y reabrir el proyecto para comprobar la recuperación del preset y de los parámetros.
- Probar `Reversed Voice.nka` en `SLICES` y `Vocal Loop.nka` en `LOOPS` con cambios de BPM.
