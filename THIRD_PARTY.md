# Third-party components

## JUCE

The build downloads **JUCE 8.0.9** from `https://github.com/juce-framework/JUCE` using CMake `FetchContent`. JUCE is distributed under the JUCE Proprietary License or GPLv3, depending on the use and distribution model. Review the license at https://juce.com/legal/ before redistributing the plugin.

JUCE's distribution includes the Steinberg VST3 SDK headers and related notices under `modules/juce_audio_processors_headless/format_types/VST3_SDK`. Those notices remain applicable when the JUCE dependency is fetched.

## VST3

VST3 is a technology of Steinberg Media Technologies GmbH. This project uses the VST3 interfaces made available by JUCE; it does not include a separately downloaded proprietary SDK.

## Demo and converted assets

The eight WAV files in `Samples/` were generated specifically for this project by `tools/generate_demo_assets.py`. They are deterministic formant-synthesis demonstrations, not third-party recordings.

The 703 `.nka` files in `Presets/` are approximate M35 JSON conversions using preset names and mode metadata from the user-supplied EXHALE pack. They use the local demo WAV files and do not contain the original EXHALE audio or the proprietary NKA, NKI, NKC, NKX, or NKR arrays/containers. Native import of EXHALE NKA arrays is also approximate: it does not execute KSP or reproduce the original audio. Review the applicable rights before redistributing the supplied names or metadata.

No analytics, remote preset service, or mandatory internet connection is used by the plugin at runtime.
