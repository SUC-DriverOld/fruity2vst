// ============================================================================
//  fruityplug.h - ABI of an FL Studio native plugin (FruityPlug)
//
//  Only the part of the public plugin API the bridge relies on is declared.
//  Calls made by the bridge into the plugin:
//    export            CreatePlugInstance(TFruityPlugHost*, int magic) -> TFruityPlug*
//    plug->vt[0]       Destroy(plug)
//    plug->vt[1]       Dispatcher(plug, opcode, index, value)
//                        op 0  show editor, value = parent HWND (0 = hide)
//                        op 1  state change notification
//                        op 3  max block size,      value = frames
//                        op 4  sample rate,         value = Hz
//                        op 11 editor visibility,   value = 0/1
//    plug->vt[3]       SaveRestoreState(plug, IStream*, save)   1 = write, 0 = read
//    plug->vt[6]       Message(plug, id, value, index)
//    plug->vt[7]       Process(plug, in, out, frames)           interleaved float
//    plug->EditorHandle  HWND of the editor, valid after Dispatcher(op 0)
//
//  Calls made by the plugin into the host go through TFruityPlugHost (46
//  vtable slots, slot 0 = HostCallback, slot 1 = OnMessage) and the path
//  manager interface returned by HostCallback(op 71).  See docs/host-abi.md.
// ============================================================================
#pragma once
#include <cstdint>
#include <windows.h>

using TFruityPlugHandle = void *;

// COM IStream (e.g. from CreateStreamOnHGlobal), first slots only.
struct ShellIStream {
    struct Vt {
        ULONG(STDMETHODCALLTYPE *QueryInterface)(ShellIStream *, const void *, void **);
        ULONG(STDMETHODCALLTYPE *AddRef)(ShellIStream *);
        ULONG(STDMETHODCALLTYPE *Release)(ShellIStream *);
        HRESULT(STDMETHODCALLTYPE *Read)(ShellIStream *, void *, ULONG, ULONG *);
        HRESULT(STDMETHODCALLTYPE *Write)(ShellIStream *, const void *, ULONG, ULONG *);
        // Seek / Tell ... follow
    } *vt;
};

// ---- Native plugin object (only the leading fields are used) ----
struct TFruityPlug {
    struct Vt {
        void     (STDMETHODCALLTYPE *Destroy)          (TFruityPlug *);                    // +0   slot 0
        intptr_t (STDMETHODCALLTYPE *Dispatcher)       (TFruityPlug *, int op, int index,  // +8   slot 1
                                                         intptr_t value);
        void     *reserved2;                                                               // +16  slot 2
        intptr_t (STDMETHODCALLTYPE *SaveRestoreState)  (TFruityPlug *, ShellIStream *,    // +24  slot 3
                                                         int save);
        void     *reserved4;                                                               // +32  slot 4
        void     *reserved5;                                                               // +40  slot 5
        intptr_t (STDMETHODCALLTYPE *Message)            (TFruityPlug *, int id, intptr_t a,// +48  slot 6
                                                         intptr_t b);
        intptr_t (STDMETHODCALLTYPE *Process)            (TFruityPlug *, float *in, float *out, // +56 slot 7
                                                         int frames);
    } *vt;
    // +8..+23 unused
    HWND          EditorHandle;   // +24
};

// ---- Host interface as seen by the plugin ----
struct TFruityPlugHost {
    struct Vt {
        // [0] Main callback.
        intptr_t (STDMETHODCALLTYPE *HostCallback)(TFruityPlugHost *, intptr_t magic,
                                                    int opcode, intptr_t p1, intptr_t p2);
        // [1] Plugin -> host message.  id == kPluginMsgAmount carries the
        //     main parameter in a2 as a 0..1000 integer.
        intptr_t (STDMETHODCALLTYPE *OnMessage)   (TFruityPlugHost *, void *plug, int id,
                                                    intptr_t a2, intptr_t a3);
        void *slots_2_12[11];
        void *slot13;
        void *slots_14_16[3];
        void *slot17, *slot18;
        void *slots_19_44[26];
        void  (STDMETHODCALLTYPE *Destroy)        (TFruityPlugHost *);        // [45]
    } *vt;

    // HostCallback opcodes answered by the bridge:
    //  14  full path of a preset file:  <dataPath>\Data\Presets\<p1>
    //  29  data root directory (C string)
    //  30  host sets a value (p1 = index, p2 = value) -> remembered, exposed as latency
    //  46  editor parent window (HWND)
    //  71  path manager interface
    static constexpr int HostCB_GetPresetFileName = 14;
    static constexpr int HostCB_GetDataPath       = 29;
    static constexpr int HostCB_SetParamValue     = 30;
    static constexpr int HostCB_GetEditorWindow   = 46;
    static constexpr int HostCB_GetPathManager    = 71;
};

using CreatePlugInstance_t = TFruityPlug *(STDMETHODCALLTYPE *)(TFruityPlugHost *, int magic);

// Path manager interface (12 vtable slots).
struct TFruityPathManager {
    struct Vt {
        intptr_t (STDMETHODCALLTYPE *GetDataPath)   (TFruityPathManager *, intptr_t, intptr_t, char *out);
        void    *slot1, *slot2, *slot3;
        intptr_t (STDMETHODCALLTYPE *ResolvePreset)  (TFruityPathManager *, intptr_t, const char *name,
                                                      intptr_t, char *out, int, int, intptr_t); // [4]
    } *vt;
};
