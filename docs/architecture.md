# Architecture

## Overview

```
VST3 host (DAW)
   |  VST3 interfaces (IPluginFactory, IComponent, IAudioProcessor, IEditController, IPlugView)
   v
fruity2vst.vst3
   +- ShellFactory          plugin factory, exposes one class
   +- ShellProcessor        single component: component + processor + controller
   +- ShellPlugView         embeds the native editor into the host window
   +- FruityPlugHostImpl    acts as the FL Studio host for the native plugin
   |  FruityPlug ABI (CreatePlugInstance, vtable calls, host callbacks)
   v
Native plugin DLL (not part of this project)
```

## Source files

| File | Contents |
|---|---|
| `src/dllmain.cpp` | `DllMain`, `InitDll`, `ExitDll`, `GetPluginFactory` |
| `src/processor.cpp` | `ShellProcessor`, `ShellPlugView`, `ShellFactory`, GUID parsing |
| `src/hostimpl.cpp` | `FruityPlugHostImpl`: loader, callback tables, audio bridge, parameters, state, editor |
| `src/shell.h` | class declarations, layout of the host object |
| `src/config.h` | all `F2V_*` build options and their defaults |
| `src/vst3_min.h` | minimal VST3 3.7 ABI (no SDK) |
| `src/fruityplug.h` | the part of the native plugin ABI that is used |

## Life cycle

1. The host calls `GetPluginFactory` and `createInstance` with the class id.
2. `initialize` loads the native module, creates the plugin instance and
   applies the initial configuration (sample rate, block size, editor visibility,
   preset 0). If the module cannot be loaded, `initialize` returns `kResultFalse`.
3. The host negotiates buses (`setBusArrangements`) and calls `setupProcessing`.
   Sample rate and block size are forwarded to the plugin.
4. `setActive(true)` / `setProcessing(true)` are accepted; they carry no state.
5. Each `process` call first applies parameter changes, then converts the
   planar stereo buffers to interleaved float, calls the plugin, and converts back.
6. `getState` / `setState` (also used for `setComponentState`) save and restore
   the plugin state, see [state-format.md](state-format.md).
7. `createView("Editor")` returns a view that parents the native editor window
   to the window handed over in `attached`.
8. `terminate` destroys the plugin instance and unloads the module.

## Threading

All calls into the plugin that change state (parameters, dispatcher, state
save/restore) are serialised with a critical section. `process` takes the same
lock, so automation and audio never reach the plugin at the same time.

## Fixed assumptions

- One stereo main input and one stereo main output, 32-bit float only.
- Parameters: one per knob, discovered by probing `Message(index, value,
  flags)`; the range of each index is measured once and cached.
- The plugin is created through the export `CreatePlugInstance`.
- The editor is a Win32 window (`HWND` platform type) of fixed size.
