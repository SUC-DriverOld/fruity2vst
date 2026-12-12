# Testing

## Smoke test

`tests/smoke_test.py` loads the built VST3 with `ctypes` and drives it the
same way a DAW does, without starting a DAW. It needs Python 3.8 or newer on
Windows and has no third-party dependencies.

```
python tests/smoke_test.py <path to fruity2vst.vst3>
```

The native plugin module must be reachable from that location (same folder or
parent folders, see [porting.md](porting.md)).

Steps:

| # | Step | Checks |
|---|---|---|
| 01 | `GetPluginFactory` | export present |
| 02 | `getClassInfo` (slot 5) | class data is filled in, class id read back |
| 02b | `getClassInfo2` (slot 7), `setHostContext` (slot 8) | extended class info: vendor, version, sub-categories |
| 02c | `getClassInfoUnicode` (slot 9) | UTF-16 class info |
| 03 | `createInstance` | instance created |
| 04 | `QueryInterface` | `IAudioProcessor`, `IEditController` |
| 04b | controller and processor vtable order | `setComponentHandler` (16), `getParameterCount` (8), `getParameterInfo` (9), `normalizedParamToPlain` (12), `getTailSamples` (10) |
| 04c | `createInstance` with a raw TUID | class id accepted in SDK byte form |
| 04d | `createView("editor")` | view created (lower-case name), `isPlatformType`, `getSize` |
| 05 | `initialize` | native module loaded, plugin instance created |
| 06 | `setBusArrangements` | stereo in / stereo out accepted |
| 07 | `setupProcessing` | 512 samples, 44100 Hz |
| 08 | `setActive(true)` | |
| 09 | `process` | output of a 440 Hz sine is finite and not silent |
| 10 | parameters | count matches the probe, `setParamNormalized` round trip |
| 11 | `getState` | plugin state saved with a 12 byte header |
| 12 | `getState` | chunk header parsed, size consistent |
| 12 | `setState` | restored into a second instance, chunk compared byte for byte |
| 13b | `attached` / `removed` | native editor attached to a scratch window and detached |
| 14 | `terminate`, `release` | clean shutdown, exit code 0 |

The process exit code is 0 when all steps pass.

The slot numbers in steps 02 to 04 are part of the VST3 ABI. The test was
deliberately written against the slot order real hosts use, because a wrong
order makes a plugin vanish from a host's scanner while every self-consistent
test still passes.

## Testing in a DAW

The smoke test does not open the editor and does not pump window messages.
Before shipping a target, check in a real host:

- The plugin appears after a rescan and loads without errors.
- The editor opens, is sized correctly and reacts to mouse input.
- The plugin's own editor changes the sound, and the state round trip keeps it.
- Saving and reloading a project restores the state.
- Removing the plugin instance does not crash the host.

## Known differences to a DAW session

- The smoke test never calls `createView` / `attached`, so editor embedding
  is only covered by a DAW session.
- The editor is not resizable (`canResize` returns false).
- The smoke test runs everything on one thread and does not exercise
  concurrent automation and audio.
