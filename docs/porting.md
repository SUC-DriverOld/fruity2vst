# Adapting a target plugin

Everything specific to a native plugin is a `F2V_*` macro in
[`src/config.h`](../src/config.h). The defaults describe a neutral example.
To build for a real target, add a file `src/target_profile.h` next to
`config.h`; it is included automatically and is listed in `.gitignore`.

## Options

| Macro | Meaning |
|---|---|
| `F2V_PLUGIN_NAME` | name shown by the DAW |
| `F2V_VENDOR_NAME`, `F2V_VENDOR_URL`, `F2V_VENDOR_EMAIL` | vendor information |
| `F2V_VERSION` | version string |
| `F2V_SDK_VERSION` | VST3 version string |
| `F2V_CATEGORY` | VST3 sub-categories, `\|` separated (for example `Fx\|Dynamics`) |
| `F2V_CLASS_ID` | 16 class id bytes, TUID layout |
| `F2V_DLL_NAME` | file name of the native plugin module |
| `F2V_EXTRA_DLL_DIRS` | extra folders to search for the module, `%VAR%` is expanded |
| `F2V_COMPAT_PATCHES` | list of `{ rva, bytes, length }` patches applied to the module after loading |
| `F2V_EDITOR_W`, `F2V_EDITOR_H` | editor size in pixels |

## Folder layout

The supported layout is flat: one folder per plugin with the `.vst3` directly
inside it, next to the native module and its data.

```
<VST3 folder>\
    Blend2D.dll                shared DLLs, once for all plugins
    dsp_ippv2_x64.dll
    freetype_x64.dll
    QuickFontCache_x64.dll
    ILTools_x64.dll
    ildsp_x64.dll
    ILSvg_x64.dll
    Frequency Splitter\
        engine_x64.dll         engine shared by several plugins
    <Plugin name>\
        <Plugin name>.vst3     the shell
        <Plugin>_x64.dll       native plugin module
        engine_x64.dll         engine module, if the plugin has its own
        Artwork\ Data\         plugin resources, copied unchanged
```

Rules:

1. **Keep the native module and its own files together.** Import tables only
   list system DLLs; everything else is loaded by the module itself.
2. **Copy the data folders unchanged, including the preset files.** The first
   folder containing `Data\Presets` becomes the data root handed to the
   plugin. An empty `Data\Presets` is not enough: the plugin reads its preset
   files while the instance is created.
3. **Shared DLLs live once, in a parent folder.** The shell registers its own
   folder and its parents as DLL search paths, so the common DLLs sit in
   `<VST3 folder>` instead of being duplicated into every plugin folder.
4. **Some plugins load a separate engine module.** `engine_x64.dll` sits next
   to the plugin DLL when the plugin ships one; plugins that borrow the engine
   of another plugin also find it in a sibling folder.
5. **One target per folder.** Two native modules with overlapping companion
   DLL names in one folder will load the wrong file.

If `initialize` fails, check this list first.

## Where the module is searched

1. Folder of the shell, then its parent and grand-parent folder.
2. The folders in `F2V_EXTRA_DLL_DIRS`.

The first folder containing `Data\Presets` (searched in the same order, plus
the module's folder) becomes the data root handed to the plugin. Every
candidate folder is added to the DLL search path, so companion DLLs are found
next to the module and one level up.

## Checklist for a new target

1. Confirm the module exports `CreatePlugInstance` and follows the vtable in
   [host-abi.md](host-abi.md). fruity2vst does not support other plugin APIs.
2. Set the identity macros and pick a **unique** class id. The bytes are the
   GUID in TUID layout: the first three groups little-endian, the last group
   in order. `tests/smoke_test.py` prints the resulting `{...}` string, which
   makes it easy to compare with the value your DAW shows.
3. Set `F2V_DLL_NAME` and, if the module lives elsewhere, `F2V_EXTRA_DLL_DIRS`.
4. Measure the editor and set `F2V_EDITOR_W` / `F2V_EDITOR_H`.
5. If the plugin loads a separate engine module, copy it next to the plugin.
6. Build and run the smoke test (see [testing.md](testing.md)).
7. Load the plugin in a DAW and check the editor and state recall.

## Example profile

```c
// src/target_profile.h
#pragma once
#define F2V_PLUGIN_NAME    "MyPlugin"
#define F2V_VENDOR_NAME    "MyCompany"
#define F2V_CATEGORY       "Fx|Dynamics"
#define F2V_CLASS_ID \
    { 0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88, \
      0x99,0xAA,0xBB,0xCC,0xDD,0xEE,0xFF,0x00 }
#define F2V_DLL_NAME       "MyPlugin_x64.dll"
#define F2V_EXTRA_DLL_DIRS { "%CommonProgramFiles%\\VST3\\fruity2vst" }
#define F2V_EDITOR_W       640
#define F2V_EDITOR_H       480
```

## Notes

- `F2V_COMPAT_PATCHES` contains offsets inside the loaded module and therefore
  breaks with every new build of the target. Leave the list empty unless you
  maintain the target yourself.
- Knobs are addressed by index: `Message(index, value, flags)` where flags 1
  writes, 2 reads and `1 | 0x20` takes a value normalized to 0..1. The bridge
  probes every index at load time to learn its range and exposes it as a VST3
  parameter named `Param N`.
- Only use this with plugins you are allowed to use, and do not distribute
  native plugin binaries that are not yours.
