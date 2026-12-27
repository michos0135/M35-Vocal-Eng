# Third-party components

## JUCE

The build downloads **JUCE 8.0.9** from `https://github.com/juce-framework/JUCE` using CMake `FetchContent`. JUCE is distributed under the JUCE Proprietary License or GPLv3, depending on the use and distribution model. Review the license at https://juce.com/legal/ before redistributing the plugin.

JUCE's distribution includes the Steinberg VST3 SDK headers and related notices under `modules/juce_audio_processors_headless/format_types/VST3_SDK`. Those notices remain applicable when the JUCE dependency is fetched.

## VST3

VST3 is a technology of Steinberg Media Technologies GmbH. This project uses the VST3 interfaces made available by JUCE; it does not include a separately downloaded proprietary SDK.

## Demo assets

The WAV files and NKA presets in `Presets/` and `Samples/` were generated specifically for this project by `tools/generate_demo_assets.py`. They are deterministic formant-synthesis demonstrations, not third-party recordings.

No analytics, remote preset service, or mandatory internet connection is used by the plugin at runtime.
