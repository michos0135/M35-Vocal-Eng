# Compilación y empaquetado en Windows

## Ruta recomendada: GitHub Actions

No es necesario instalar Visual Studio en el PC. El workflow
`.github/workflows/build-windows.yml` utiliza un runner `windows-2022` y realiza
estas operaciones:

1. Configura CMake para Visual Studio en el runner y compila en Release.
2. Compila el objetivo `M35VocalEngine_VST3` y el núcleo de pruebas.
3. Ejecuta CTest.
4. Instala Inno Setup en el runner y genera el instalador.
5. Publica el VST3, el instalador, presets, samples y documentación como artefacto.

Abra **Actions** en el repositorio, ejecute **Build M35 Vocal Engine - Windows**
en la rama correspondiente y descargue `M35-Vocal-Engine-Windows-*` desde la
ejecución completada. El repositorio es privado: para descargar el artefacto es
necesario iniciar sesión con una cuenta que tenga acceso.

JUCE 8.0.9 se obtiene con CMake `FetchContent`. El VST3 SDK se distribuye con
JUCE; no se necesita registrar ni descargar otro SDK propietario. Para una
configuración offline, configure previamente JUCE 8.0.9 y pase
`-DFETCHCONTENT_SOURCE_DIR_JUCE=C:\rutas\JUCE-8.0.9` a CMake. El plugin no
requiere Internet al ejecutarse.

## Archivos generados

En el runner, el VST3 se genera en:

```text
build-windows/M35VocalEngine_artefacts/Release/VST3/M35 Vocal Engine.vst3
```

El instalador se genera en:

```text
dist/M35-Vocal-Engine-Setup-Win64.exe
```

Ambos se incluyen en el artefacto de Actions. El repositorio no almacena binarios
Windows precompilados.

## Instalación manual del VST3

Si prefiere no usar el instalador, copie el contenido del paquete `.vst3` a una
carpeta VST3 reconocida por FL Studio, por ejemplo:

```text
C:\Program Files\Common Files\VST3
```

Copie también `Presets` y `Samples` en una ubicación escribible, por ejemplo:

```text
C:\M35 Vocal Engine\
├── M35 Vocal Engine.vst3
├── Presets\
└── Samples\
```

En el plugin, pulse **LIBRARY**, seleccione `C:\M35 Vocal Engine` y después
**RESCAN**. Si la carpeta de programas requiere privilegios, use una carpeta del
usuario o de documentos.

## Instalador

El script fuente es `installer/Windows/M35VocalEngine.iss`. Actions instala Inno
Setup solamente en el runner; no requiere que usted instale Inno Setup o un
compilador en su PC. El instalador incluye el paquete VST3 completo, presets,
samples, README, `THIRD_PARTY.md` y documentación. Además de la carpeta de la
aplicación, copia el VST3 en `C:\Program Files\Common Files\VST3` para que FL
Studio pueda encontrarlo; después reinicie FL Studio y vuelva a escanear los
plugins si hace falta.

## Verificación en FL Studio

- Reinicie el escaneo de plugins de FL Studio después de copiar o instalar el
  VST3.
- Compruebe que **M35 Vocal Engine** aparece como instrumento y acepta MIDI.
- Seleccione la biblioteca y pulse **RESCAN**.
- Pruebe **IMPORT**, **SAVE**, **SAVE AS**, **DUPLICATE**, **DELETE** y **ADD SAMPLE**; la interfaz debe responder mientras el worker termina la operación.
- Cargue `Etherium.nka`, toque notas y modifique un efecto con automatización.
- Guarde y reabra el proyecto para comprobar la recuperación del preset, las
  rutas y los parámetros.
- Pruebe `Reversed Voice.nka` en `SLICES` y `Vocal Loop.nka` en `LOOPS` con
  cambios de BPM.

La compilación en Actions no equivale a una validación dentro de FL Studio; esa
prueba debe realizarse en Windows 10/11 con el host.
