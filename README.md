# fruity2vst

**fruity2vst** wraps an FL Studio native plugin so it can be loaded as a VST3 plugin in any VST3 host.

The native plugin DLL is not included. You need your own copy of the plugin you want to wrap.

## Features

- Self-contained: no VST3 SDK, no FL Studio SDK, no runtime dependencies beyond Windows
- Stereo in / stereo out, 32-bit float processing
- Two automatable parameters: **Amount** and **Mode**
- Native editor embedded in the host window (HWND)
- State save / restore through the VST3 component state
- One header (`src/config.h`) holds everything specific to a target plugin

## Limitations

- Windows x64 only
- Stereo only, one main bus
- MIDI, offline processing, sample-accurate automation and bus arrangement changes are not supported
- The editor has a fixed size and the plugin must own its `Data` folder for presets
- Only tested with a small number of plugins; see [docs/porting.md](docs/porting.md)

## Build

Requirements: CMake 3.20+ and Visual Studio 2019 or newer (x64 toolchain).

```
cmake -S . -B build -A x64
cmake --build build --config Release
```

The result is `build/Release/fruity2vst.vst3`.

## Install

1. Copy `fruity2vst.vst3` into a bundle folder:
   `<VST3 folder>/fruity2vst.vst3/Contents/x86_64-win/fruity2vst.vst3`
2. Put the native plugin DLL, its companion DLLs and its `Data` folder (with
   the preset files) either in the same folder or in a location listed in
   `kExtraDllDirs`. Copying the main DLL alone is not enough, see
   [Folder layout](docs/porting.md#folder-layout).
3. Rescan plugins in your DAW.

## Test

`tests/smoke_test.py` loads the VST3 without a DAW and runs a full plugin cycle
(instantiate, initialize, process audio, read parameters, save state, terminate).

```
python tests/smoke_test.py path/to/fruity2vst.vst3
```

## License

Released under the [MIT License](LICENSE).

The native plugin DLL is not part of this project and is not covered by this
license.

## Documentation

- [Architecture](docs/architecture.md)
- [Plugin and host ABI](docs/host-abi.md)
- [Adapting a target plugin](docs/porting.md)
- [State format](docs/state-format.md)
- [Testing](docs/testing.md)
