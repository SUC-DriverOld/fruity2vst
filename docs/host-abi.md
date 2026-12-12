# Plugin and host ABI

This page documents the interface between fruity2vst and the native plugin.
It is the contract a target has to satisfy; when something does not work,
check these points first.

## Creating the plugin

The native module must export:

```
TFruityPlug* CreatePlugInstance(TFruityPlugHost* host, int magic);   // magic = 1234
```

`host` points into the host object described below. During this call the
plugin queries the host through its vtable and may read host fields directly.

## Plugin vtable

| Slot | Offset | Call | Used for |
|---|---|---|---|
| 0 | +0 | `Destroy(plug)` | free the instance |
| 1 | +8 | `Dispatcher(plug, op, index, value)` | `op 0` show/hide editor (`value` = parent HWND or 0), `op 1` state change, `op 3` max block size, `op 4` sample rate, `op 11` editor visibility |
| 3 | +24 | `SaveRestoreState(plug, IStream*, save)` | `save = 1` write, `0` read; a COM `IStream` is passed |
| 6 | +48 | `Message(plug, id, value, index)` | used by the plugin for its own notifications; the bridge forwards nothing |
| 7 | +56 | `Process(plug, in, out, frames)` | interleaved stereo float, in and out may not overlap |

The editor window handle is stored in the plugin object at `+24`
(`EditorHandle`) and is valid after `Dispatcher(op 0)`.

## Host object layout

**Native plugins read fields of the host object at fixed offsets.** The layout
is therefore part of the ABI and is verified with `static_assert` at build
time. It relies on the MSVC x64 standard library layout
(`std::string` = 32 bytes, `std::vector` = 24 bytes).

| Offset | Field | Content |
|---|---|---|
| +0 | `dataPath` | data root directory |
| +32 | path manager | `vtable` at +32, path string at +40; returned by host callback op 71 |
| +72 | host interface | `vtable` at +72; this address is passed to `CreatePlugInstance` |
| +80 | flags | constant `0x140200` |
| +88 | window | host window handle, **read directly by plugins** as the editor parent |
| +328 | back pointer | to the object itself |
| +336 | window | second copy, returned by host callback op 46 |
| +344 | module | handle of the native module |
| +352 | plugin | plugin instance |
| +360 | preset entry point | from `F2V_PRESET_FN_RVA`, or null |
| +372 | amount | reserved, 0 (no host parameter) |
| +376 | mode | preset index |
| +380 | host value | last value received through callback op 30, reported as latency |
| +408, +432, +456 | buffers | interleave / de-interleave / state chunk |
| +480 | lock | critical section |

## Host interface vtable (46 slots)

| Slot | Behaviour |
|---|---|
| 0 | `HostCallback(host, magic, opcode, p1, p2)`, see opcodes below |
| 1 | `OnMessage(host, plug, id, a2, a3)`: the plugin reports a knob change (`id` = knob index, `a2` = value); ignored, the value stays in the plugin |
| 6, 14, 16, 20, 25, 26, 27, 38, 41, 42, 13, 45 | return 0 |
| 17, 18 | return 0.0 (double) |
| all others | return without touching RAX |

The last two rows are placeholders: the plugin may call these slots, and the
result it expects is either zero or whatever register content it had. Because
a C++ virtual function cannot produce the second behaviour, the tables are
built manually from small freestanding functions.

### Host callback opcodes

| Opcode | Meaning | Return value |
|---|---|---|
| 14 | full path of a preset file, `p1` = file name | pointer to `<dataPath>\Data\Presets\<name>` |
| 29 | data root directory | pointer to a UTF-8 path |
| 30 | host sets a value (`p1` = index, `p2` = value) | 1 |
| 46 | editor parent window | HWND |
| 71 | path manager interface | address of host object + 32 |
| other | not supported | 0 |

## Path manager vtable (12 slots)

| Slot | Behaviour |
|---|---|
| 0 | `GetDataPath(pm, a2, a3, out)` copies the data path into `out` (1024 bytes), returns 1 |
| 1, 2, 6, 7, 9, 10 | return 0 |
| 4 | `ResolvePreset(pm, a2, name, a4, out, a5, a6, a7)` returns 1 and fills `out` when `<dataPath>\<name>` exists |
| other | return without touching RAX |

## Startup guard

While `CreatePlugInstance` runs, a vectored exception handler is installed.
Some plugin runtimes dereference a pointer whose lowest bit is set as a tag,
which raises an access violation. When the fault matches this exact pattern
(the value at `RBX + 188` equals the tagged `RAX`), the tag bit is cleared,
the registers are repaired and execution continues. Any other exception is
passed on unchanged.

## Editor embedding

`Dispatcher(op 0, value = parent)` makes the plugin create or re-parent its
editor. fruity2vst then sets the `WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS`
styles, resizes the window to the configured size, notifies the plugin
(`op 11`, `op 1`) and starts a 25 ms timer on the editor window so its
message loop keeps running inside the host.
