# Instalador Windows

El script `M35VocalEngine.iss` es la fuente de Inno Setup 6 utilizada por el
workflow de GitHub Actions. El workflow instala Inno Setup únicamente en el
runner de Windows; no es necesario instalarlo en el PC.

## Descarga

1. Abra **Actions** en el repositorio y ejecute **Build M35 Vocal Engine - Windows**.
2. Espere a que la compilación, CTest y la generación del instalador terminen.
3. Descargue el artefacto `M35-Vocal-Engine-Windows-*`.

El instalador se encuentra dentro del artefacto como
`dist/M35-Vocal-Engine-Setup-Win64.exe`. También se incluyen el VST3, los
presets, los samples y la documentación.

## Contenido del instalador

El script empaqueta recursivamente el paquete `M35 Vocal Engine.vst3` y las
carpetas `Presets` y `Samples`, además del README, `THIRD_PARTY.md` y la
documentación. Además de la carpeta de la aplicación, instala una copia del VST3
en `C:\Program Files\Common Files\VST3`, que es la carpeta que FL Studio suele
escanear. Después de instalar, reinicie FL Studio y, si es necesario, use
**Options → File settings → Manage plugins** para volver a escanear. Seleccione
la carpeta de la aplicación como biblioteca con **LIBRARY** y pulse **RESCAN**.

La validación del instalador y del plugin dentro de FL Studio debe realizarse en
Windows 10/11; la compilación en Actions no confirma por sí sola el funcionamiento
dentro del host.
