# fruity2vst

**fruity2vst** wraps an FL Studio native plugin so it can be loaded as a VST3 plugin in any VST3 host.

The native plugin DLL is not included. You need your own copy of the plugin you want to wrap.

## Features

- Self-contained: no VST3 SDK, no FL Studio SDK, no runtime dependencies beyond Windows
- Stereo in / stereo out, 32-bit float processing
- One VST3 parameter per plugin knob, discovered from the plugin itself,
  so the host can automate and record them
- Native editor embedded in the host window (HWND)
- State save / restore through the VST3 component state, so a projects keeps
  the sound after the editor is closed or the project is reopened
- One header (`src/config.h`) holds everything specific to a target plugin

## Limitations

- Windows x64 only
- Stereo only, one main bus
- MIDI, offline processing and bus arrangement changes are not supported
- Parameter names come from the plugin only as indices, so the host shows
  `Param 1`, `Param 2`, ... instead of the knob names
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

The supported layout is flat: one folder per plugin, the `.vst3` directly
inside it, next to the native DLL and its data folders.

```
<VST3 folder>/<Plugin name>/
    <Plugin name>.vst3        the shell
    <Plugin>_x64.dll          native plugin module
    engine_x64.dll            engine module, when the plugin uses one
    Artwork/ Data/            plugin resources, copied as they are
<VST3 folder>/                shared DLLs used by all plugins (Blend2D,
                              dsp_ippv2_x64, freetype_x64, ...)
```

Copy the contents of the `dist` folder (built locally, see `tools/`) over, then rescan plugins in your DAW. The shell
registers its own folder and its parents as DLL search paths, so the shared
DLLs are resolved from the parent folder and kept only once.

## Test

`tests/smoke_test.py` loads the VST3 without a DAW and runs a full plugin cycle
(instantiate, initialize, process audio, save/restore state, terminate).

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
