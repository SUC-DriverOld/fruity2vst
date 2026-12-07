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
| `F2V_PRESET_FN_RVA` | offset of an entry point that selects a preset by index, `0u` = none |
| `F2V_COMPAT_PATCHES` | list of `{ rva, bytes, length }` patches applied to the module after loading |
| `F2V_EDITOR_W`, `F2V_EDITOR_H` | editor size in pixels |
| `F2V_DEFAULT_AMOUNT` | initial value of the Amount parameter |
| `F2V_PRESET_COUNT` | number of steps of the Mode parameter |
| `F2V_MSG_ID`, `F2V_MSG_INDEX` | `Message(id, value, index)` arguments used for the Amount parameter |

## Folder layout

Dependency resolution is the most common reason for a plugin that "does not
show up": the native module loads further DLLs from its own folder at run
time, so the VST3, the native module, its companion DLLs and its data
folders have to sit together.

```
<folder>\
    MyPlugin.vst3              the built fruity2vst module
    MyPlugin_x64.dll           native plugin module
    <further DLLs>             companion DLLs of the native module
    Artwork\                   plugin resources
    Data\                      plugin data
    Presets\                   must contain the plugin's preset files
```

Both placements work:

- **Flat**: everything in one folder next to the VST3. Convenient for testing.
- **VST3 bundle**: the same files inside
  `MyPlugin.vst3\Contents\x86_64-win\`.

Rules:

1. **Keep the companion DLLs next to the native module.** Import tables only
   list system DLLs; the rest is loaded by the module itself. fruity2vst adds
   the module's folder to the DLL search path before loading it, so no other
   location is searched.
2. **Copy the data folders unchanged, including the preset files.** The first
   folder containing `Data\Presets` becomes the data root handed to the
   plugin. An empty `Data\Presets` is not enough: the plugin reads its preset
   files while the instance is created and fails without them.
3. **One target per folder.** Two native modules with overlapping companion
   DLL names in one folder will load the wrong file.

If `initialize` fails, check this list first.

## Where the module is searched

1. Folder of `fruity2vst.vst3`, then its parent and grand-parent folder.
2. The folders in `F2V_EXTRA_DLL_DIRS`.

The first folder containing `Data\Presets` (searched in the same order, plus
the module's folder) becomes the data root handed to the plugin. The folder
of the module is added to the DLL search path so its own dependencies load.

## Checklist for a new target

1. Confirm the module exports `CreatePlugInstance` and follows the vtable in
   [host-abi.md](host-abi.md). fruity2vst does not support other plugin APIs.
2. Set the identity macros and pick a **unique** class id. The bytes are the
   GUID in TUID layout: the first three groups little-endian, the last group
   in order. `tests/smoke_test.py` prints the resulting `{...}` string, which
   makes it easy to compare with the value your DAW shows.
3. Set `F2V_DLL_NAME` and, if the module lives elsewhere, `F2V_EXTRA_DLL_DIRS`.
4. Measure the editor and set `F2V_EDITOR_W` / `F2V_EDITOR_H`.
5. Find out how the plugin expects its parameters:
   - Is there one continuous value sent through `Message`? Which id and index?
   - Is there an entry point that selects presets? At which offset?
   Set `F2V_MSG_ID`, `F2V_MSG_INDEX`, `F2V_DEFAULT_AMOUNT`, `F2V_PRESET_COUNT`
   and `F2V_PRESET_FN_RVA` accordingly.
6. Build and run the smoke test (see [testing.md](testing.md)).
7. Load the plugin in a DAW and check editor, automation and state recall.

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
#define F2V_EXTRA_DLL_DIRS { "%CommonProgramFiles%\\VST3\\MyPlugin\\Contents\\x86_64-win" }
#define F2V_EDITOR_W       640
#define F2V_EDITOR_H       480
#define F2V_PRESET_COUNT   1          // Mode parameter has a single step
#define F2V_DEFAULT_AMOUNT 0.5f
#define F2V_MSG_ID         5
#define F2V_MSG_INDEX      0
```

## Notes

- `F2V_PRESET_FN_RVA` and `F2V_COMPAT_PATCHES` are offsets inside the loaded
  module and therefore break with every new build of the target. Leave them
  at their defaults unless you maintain the target yourself.
- Only use this with plugins you are allowed to use, and do not distribute
  native plugin binaries that are not yours.
