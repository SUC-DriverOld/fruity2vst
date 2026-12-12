# Installer

`fruity2vst.iss` builds a plain extractor: it copies the VST3 shells and their
runtime files into the VST3 folder and writes **no** registry keys. There is no
uninstaller and no COM registration, so removing the folder removes everything.

## Build

The script expects the payload in `dist/` inside the repository (gitignored):

```
<repo>/
    dist/                  one folder per plugin, produced by the packaging step
    install/               this script
    src/                   sources
```

Compile with Inno Setup 6:

```
iscc install\fruity2vst.iss
```

Use `/DDistDir=<path>` to point at a payload somewhere else, and
`/DCompanyName=<name>` to change the folder that is created inside the VST3
directory.

## Result

```
<Common Files>\VST3\Image-Line\          <- #define CompanyName
    Blend2D.dll  dsp_ippv2_x64.dll ...   shared, always installed
    Frequency Splitter\engine_x64.dll    shared, always installed
    Fruity Limiter\                      one optional component per plugin,
    Pitch Shifter\                       all selected by default
    ...
```

The two shared components are fixed: they cannot be deselected. Every plugin is
a component in the "All plugins" type, so a default run installs everything.

## Payload path

The shells locate their companion DLLs in their own folder and in the parent
folders, so the shared DLLs sit once in `Image-Line\` and the engine in
`Image-Line\Frequency Splitter\`, exactly like the flat layout described in
[docs/porting.md](../docs/porting.md).
