# Instalador Windows

El archivo `M35VocalEngine.iss` es el script fuente para Inno Setup 6. No se incluye un instalador binario compilado en este repositorio.

## Pasos

1. Instalar Visual Studio 2022 con C++ y compilar `M35VocalEngine_VST3` en Release en `build-windows`.
2. Instalar Inno Setup 6.
3. Desde la raíz del repositorio ejecutar:

```powershell
iscc installer\Windows\M35VocalEngine.iss
```

4. El resultado será `dist\M35-Vocal-Engine-Setup-Win64.exe`.

El script empaqueta el VST3, las carpetas `Presets` y `Samples`, el README y la documentación. Después de instalar, abra el plugin en FL Studio, seleccione la carpeta de instalación como biblioteca con **LIBRARY** y pulse **RESCAN**.

Si usa otro nombre para el directorio de compilación, modifique las rutas de `[Files]` en el script.
