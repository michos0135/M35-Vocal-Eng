# Formatos NKA

M35 guarda presets como documentos JSON UTF-8 con `format: M35_NKA`. La extensión `.nka` es una convención del navegador.

El cargador también reconoce arrays EXHALE `%presets__buffer` de 3000 valores enteros para **importación aproximada**. Esos arrays no son JSON ni contienen waveform: el nombre se obtiene del archivo, el modo del campo de categoría y el resto del estado Kontakt no se reconstruye. La biblioteca intenta asociar un WAV/AIFF cuyo nombre coincida con el preset; si no existe, asigna un fallback local determinista. No se ejecuta KSP ni se reproduce el audio original de EXHALE. Para ello hacen falta los samples extraídos o renderizados desde Kontakt.

## Campos principales de M35_NKA

| Campo | Tipo | Descripción |
|---|---|---|
| `format` | string | Debe ser `M35_NKA`. |
| `version` | integer | Versión actual: `1`. |
| `name` | string | Nombre visible y nombre sugerido al guardar. |
| `category` | string | Categoría lógica; también puede ser una carpeta bajo `Presets/`. |
| `author` | string | Autor libre. |
| `description` | string | Texto mostrado en el navegador. |
| `engine` | string | `NOTES`, `SLICES` o `LOOPS`. |
| `playback` | string | `ONE_SHOT`, `LOOP` o `GATED`. |
| `samples` | array | Capas de audio externas. |
| `slices` | array | Mapeos explícitos para el motor `SLICES`. |
| `midi_mapping` | object | Claves MIDI como strings y valores de índice de slice. |
| `effects` | object | Mezclas y ajustes de los efectos. |
| `envelope` | object | ADSR en segundos y sustain normalizado. |
| `master_volume` | number | Ganancia general, de 0 a 4. |
| `pitch_shift` | number | Semitonos generales, de -48 a 48. |
| `time_stretch` | number | Factor granular de 0.05 a 16; `1.0` desactiva el time-stretch. |
| `loop_beats` | number | Duración del bucle en pulsos, de 0.001 a 64. |
| `slice_count` | integer | Número de slices implícitos, de 1 a 128. |
| `favorite` | boolean | Valor inicial; los favoritos del navegador también se guardan en sus ajustes. |

## Sample

```json
{
  "file": "Samples/Vocal/voice01.wav",
  "root_note": 60,
  "volume": 1.0,
  "pitch": 0.0,
  "pan": 0.0,
  "start": 0.0,
  "end": 1.0,
  "reverse": false,
  "loop": false
}
```

- `root_note`: nota MIDI que reproduce el sample sin transposición.
- `volume`: ganancia de la capa, de 0 a 4.
- `pitch`: transposición adicional en semitonos, de -48 a 48.
- `pan`: `-1` izquierda, `0` centro, `1` derecha.
- `start` y `end`: fracción del archivo, con `0 <= start < end <= 1`.
- `reverse`: reproduce el rango seleccionado en sentido inverso.
- `loop`: repite el rango seleccionado.

## Slices y MIDI mapping

```json
"slices": [
  { "note": 60, "sample_index": 0, "root_note": 60, "start": 0.0, "end": 0.25 },
  { "note": 62, "sample_index": 0, "root_note": 62, "start": 0.25, "end": 0.5 }
],
"midi_mapping": { "60": 0, "62": 1 }
```

Si no hay slices explícitos, `SLICES` divide el sample en `slice_count` partes iguales. El editor permite escribir mappings como `60=0` y `62=1`, uno por línea.

## Efectos

`reverb`, `delay`, `chorus`, `phaser`, `flanger`, `distortion`, `low_pass`, `high_pass` y `compressor` usan valores de 0 a 1; 0 desactiva el efecto. `eq_low`, `eq_mid` y `eq_high` aceptan valores de -1 a 1.

## Rutas

1. Una ruta absoluta se usa directamente.
2. Se prueban rutas relativas al directorio del preset.
3. Se prueban rutas relativas a la raíz de la biblioteca: `root/file` y `root/Samples/file`.
4. Se prueban ancestros del preset y sus directorios `Samples`.

Al importar, los samples disponibles se copian a `Samples/Imported` y el JSON se reescribe con la nueva ruta relativa. El borrado de un preset nunca borra samples.

## Validación y compatibilidad

El parser rechaza JSON inválido, números no finitos, versiones desconocidas, rangos ADSR inválidos (attack/decay de 0 a 5 s y release de 0 a 8 s) y mapeos fuera de rango. El archivo se escribe primero en un temporal y después se reemplaza el destino. La importación de arrays EXHALE exige el layout de 3000 enteros y una categoría de modo conocida; `--- SCAN ---.nka` se excluye de la lista.

No se implementan ni se declaran compatibilidad con `.NKI`, `.NKSN`, `.NCW`, `.NKX` o `.NKR`. El escaneo reporta los formatos propietarios no cargados separadamente de los presets NKA válidos. La lectura de un array EXHALE es una importación aproximada y no equivale a compatibilidad con el motor de audio de EXHALE.
