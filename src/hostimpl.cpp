// ============================================================================
//  hostimpl.cpp - host implementation: module loading, callback tables,
//  audio bridge, parameters, state and editor embedding
// ============================================================================
#include "shell.h"

#include <windows.h>
#include <objidl.h>
#include <cstdio>
#include <cstring>
#include <cmath>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")

extern HMODULE gModule;   // dllmain.cpp

// Layout guards: plugins read host object fields directly, so the offsets
// of the ABI area must match on every compiler used.
static_assert(sizeof(std::string) == 32, "requires the MSVC x64 std::string layout (32 bytes)");
static_assert(sizeof(std::vector<float>) == 24, "requires the MSVC x64 vector layout (24 bytes)");
#define OFF(f) (offsetof(FruityPlugHostImpl, f))
static_assert(OFF(dataPath) == 0 && OFF(pmVt) == 32 && OFF(pathManagerPath) == 40, "host layout");
static_assert(OFF(hostVt) == 72 && OFF(flags80) == 80 && OFF(hostWindow) == 88, "host layout");
static_assert(OFF(selfPtr) == 328 && OFF(window336) == 336 && OFF(hLib) == 344, "host layout");
static_assert(OFF(plug) == 352 && OFF(presetFn) == 360 && OFF(amount) == 372, "host layout");
static_assert(OFF(hostParamValue) == 380 && OFF(interleaveBuf) == 408 && OFF(cs) == 480, "host layout");

// ---------------------------------------------------------------------------
// Construction / destruction
// ---------------------------------------------------------------------------
FruityPlugHostImpl::FruityPlugHostImpl() {
    BuildHostFaceVtables();
    pmVt   = PmFaceVtable();               // +32  path manager sub-object
    hostVt = HostFaceVtable();             // +72  host interface
    flags80 = 0x140200;
    selfPtr = this;                        // +328  back pointer
    InitializeCriticalSection(&cs);
    amount = kDefaultAmount;
    memset(presetPathScratch, 0, sizeof(presetPathScratch));

    // A small top-level window standing in for the host application.  The
    // handle is stored twice (+88 and +336); plugins read +88 directly and
    // use it as the parent of their editor.
    hostWindow = CreateWindowExA(0, "STATIC", "fruity2vstHostWindow", 0xCF0000u,
                                 0, 0, 100, 100, nullptr, nullptr,
                                 GetModuleHandleA(nullptr), nullptr);
    window336 = hostWindow;
}

FruityPlugHostImpl::~FruityPlugHostImpl() {
    if (plug) {
        hideEditor();
        plug->vt->Destroy(plug);
        plug = nullptr;
    }
    if (hLib) { FreeLibrary(hLib); hLib = nullptr; }
    DeleteCriticalSection(&cs);
    if (hostWindow) {
        DestroyWindow(hostWindow);
        hostWindow = nullptr;
        window336 = nullptr;
    }
}

// ---------------------------------------------------------------------------
// shutdown: destroy the plugin instance and unload the module, keep *this
// ---------------------------------------------------------------------------
void FruityPlugHostImpl::shutdown() {
    EnterCriticalSection(&cs);
    if (plug) {
        if (plug->EditorHandle) KillTimer(plug->EditorHandle, 0x54DE);
        plug->vt->Dispatcher(plug, 0, 0, 0);          // hide editor
        plug->vt->Destroy(plug);
        plug = nullptr;
    }
    if (hLib) { FreeLibrary(hLib); hLib = nullptr; }
    LeaveCriticalSection(&cs);
}

// ---------------------------------------------------------------------------
// Startup guard
//
// Some plugin runtimes dereference a low-bit tagged pointer while the
// instance is being created, which raises an access violation.  When the
// faulting context matches that pattern the tag bit is cleared, the
// registers are repaired and execution continues.
// ---------------------------------------------------------------------------
LONG WINAPI FruityPlugHostImpl::startupGuard(PEXCEPTION_POINTERS ep) {
    if (ep->ExceptionRecord->ExceptionCode != 0xC0000005) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT *c = ep->ContextRecord;
    if (!(c->Rax & 1)) return EXCEPTION_CONTINUE_SEARCH;
    if (!c->Rbx || *(uint64_t *)(c->Rbx + 188) != c->Rax) return EXCEPTION_CONTINUE_SEARCH;
    uint64_t fixed = c->Rax & ~1ull;
    *(uint64_t *)(c->Rbx + 188) = fixed;
    c->Rax = fixed;
    c->Rcx = fixed;
    c->Rdi = *(uint64_t *)fixed;
    return EXCEPTION_CONTINUE_EXECUTION;
}

// ---------------------------------------------------------------------------
// Helpers for the loader
// ---------------------------------------------------------------------------
static std::string moduleDir(HMODULE m) {
    char path[MAX_PATH];
    if (!GetModuleFileNameA(m, path, MAX_PATH)) return ".";
    char *slash = strrchr(path, '\\');
    return slash ? std::string(path, slash) : std::string(".");
}

static bool fileExists(const std::string &p) {
    return GetFileAttributesA(p.c_str()) != INVALID_FILE_ATTRIBUTES;
}

static std::string expandEnv(const char *s) {
    char out[MAX_PATH * 2];
    DWORD n = ExpandEnvironmentStringsA(s, out, sizeof(out));
    return (n > 0 && n < sizeof(out)) ? std::string(out) : std::string(s);
}

static void selectPreset(FruityPlugHostImpl *h, int index) {
    using Fn = intptr_t(__fastcall *)(void *, int);
    ((Fn)h->presetFn)(h->plug, index);
}

static void sendAmount(FruityPlugHostImpl *h) {
    h->plug->vt->Message(h->plug, kPluginMsgAmount,
                         (intptr_t)(int)(h->amount * 1000.0f + 0.5f), kPluginMsgParamIdx);
}

// ---------------------------------------------------------------------------
// Loader
// ---------------------------------------------------------------------------
bool FruityPlugHostImpl::loadNativeModule(HMODULE vst3Module) {
    const std::string dir = moduleDir(vst3Module);

    // 1) Candidate folders: next to this VST3, its parents, then the extra
    //    folders from the profile.  The first one holding the module wins.
    std::vector<std::string> dirs = { dir, dir + "\\..", dir + "\\..\\" };
    for (const char *e : kExtraDllDirs) {
        std::string d = expandEnv(e);
        if (!d.empty()) dirs.push_back(d);
    }

    std::string dllPath;
    for (const auto &d : dirs) {
        std::string p = d + "\\" + kDllName;
        if (fileExists(p)) { dllPath = p; break; }
    }
    if (dllPath.empty()) dllPath = dirs.front() + "\\" + kDllName;   // let LoadLibrary report it

    // 2) Data root: the first candidate folder (or the module's folder)
    //    that contains "Data\Presets".
    {
        std::string dllDir = dllPath.substr(0, dllPath.rfind('\\'));
        dirs.push_back(dllDir);
    }
    dataPath.clear();
    for (const auto &d : dirs) {
        if (fileExists(d + "\\Data\\Presets")) {
            char full[MAX_PATH];
            dataPath = GetFullPathNameA(d.c_str(), MAX_PATH, full, nullptr) ? full : d;
            break;
        }
    }
    pathManagerPath = dataPath;

    // 3) Make dependencies of the native module resolvable, then load it.
    std::string searchDir = !dataPath.empty() ? dataPath : dllPath.substr(0, dllPath.rfind('\\'));
    SetDllDirectoryA(searchDir.c_str());
    hLib = LoadLibraryA(dllPath.c_str());
    if (!hLib) return false;

    // 4) Optional compatibility patches from the profile.
    for (const auto &p : kCompatPatches) {
        if (!p.rva || !p.bytes || !p.length) continue;
        uint8_t *site = (uint8_t *)hLib + p.rva;
        DWORD oldProt = 0;
        if (VirtualProtect(site, p.length, PAGE_EXECUTE_READWRITE, &oldProt)) {
            memcpy(site, p.bytes, p.length);
            VirtualProtect(site, p.length, oldProt, &oldProt);
            FlushInstructionCache(GetCurrentProcess(), site, p.length);
            patched = true;
        }
    }

    // 5) Exports / entry points.
    auto createPlug = (CreatePlugInstance_t)GetProcAddress(hLib, "CreatePlugInstance");
    if (!createPlug) { FreeLibrary(hLib); hLib = nullptr; return false; }
    presetFn = kPresetFnRVA ? (void *)((uint8_t *)hLib + kPresetFnRVA) : nullptr;

    // 6) Create the plugin instance (guarded).  The host interface is *this + 72.
    void *veh = AddVectoredExceptionHandler(1, startupGuard);
    TFruityPlug *p = createPlug(reinterpret_cast<TFruityPlugHost *>((char *)this + 72), 1234);
    if (veh) RemoveVectoredExceptionHandler(veh);
    if (!p) {
        presetFn = nullptr;
        FreeLibrary(hLib);
        hLib = nullptr;
        return false;
    }
    plug = p;

    // 7) Initial configuration.
    plug->vt->Dispatcher(plug, 4, 0, 44100);     // sample rate
    plug->vt->Dispatcher(plug, 3, 0, 512);       // max block size
    plug->vt->Dispatcher(plug, 11, 0, 1);        // editor visibility
    plug->vt->Dispatcher(plug, 1, 0, 0);         // state change

    amount = kDefaultAmount;
    if (presetFn) selectPreset(this, 0);
    sendAmount(this);
    return true;
}

// ---------------------------------------------------------------------------
// Audio bridge: planar L/R -> interleaved -> Process -> planar
// ---------------------------------------------------------------------------
void FruityPlugHostImpl::processAudio(float *inL, float *inR, float *outL, float *outR, int frames) {
    if (!plug || frames <= 0) return;
    interleaveBuf.resize((size_t)frames * 2);
    deinterleaveBuf.resize((size_t)frames * 2);
    for (int i = 0; i < frames; ++i) {
        interleaveBuf[(size_t)i * 2]     = inL ? inL[i] : 0.0f;
        interleaveBuf[(size_t)i * 2 + 1] = inR ? inR[i] : (inL ? inL[i] : 0.0f);
    }
    EnterCriticalSection(&cs);
    plug->vt->Process(plug, interleaveBuf.data(), deinterleaveBuf.data(), frames);
    LeaveCriticalSection(&cs);
    if (outL) {
        for (int i = 0; i < frames; ++i) outL[i] = deinterleaveBuf[(size_t)i * 2];
        if (outR)                                   // only when the output is stereo
            for (int i = 0; i < frames; ++i) outR[i] = deinterleaveBuf[(size_t)i * 2 + 1];
    }
}

// ---------------------------------------------------------------------------
// Parameters
// ---------------------------------------------------------------------------
void FruityPlugHostImpl::setAmount(double norm, bool notify) {
    if (norm < 0) norm = 0;
    if (norm > 1) norm = 1;
    amount = (float)norm;
    if (plug) {
        EnterCriticalSection(&cs);
        sendAmount(this);
        LeaveCriticalSection(&cs);
    }
    if (notify) notifyParamChanged(0);
}

void FruityPlugHostImpl::setMode(int m, bool notify) {
    if (m < 0) m = 0;
    if (m >= kPresetCount) m = kPresetCount - 1;
    mode = m;
    if (plug) {
        EnterCriticalSection(&cs);
        if (presetFn) selectPreset(this, mode);
        sendAmount(this);
        LeaveCriticalSection(&cs);
    }
    if (notify) notifyParamChanged(1);
}

void FruityPlugHostImpl::setSampleRate(double sr) {
    if (!plug) return;
    EnterCriticalSection(&cs);
    plug->vt->Dispatcher(plug, 4, 0, (intptr_t)(int)sr);
    LeaveCriticalSection(&cs);
}

void FruityPlugHostImpl::setBlockSize(uint32 bs) {
    if (!plug) return;
    EnterCriticalSection(&cs);
    plug->vt->Dispatcher(plug, 3, 0, (intptr_t)bs);
    LeaveCriticalSection(&cs);
}

// ---------------------------------------------------------------------------
// State
//
// Chunk layout (little-endian):
//   char[4] tag | u32 version | u32 mode | float amount | u32 size | plugin state[]
// ---------------------------------------------------------------------------
size_t FruityPlugHostImpl::saveStateChunk(const uint8_t **out) {
    *out = nullptr;
    if (!plug) return 0;
    IStream *stream = nullptr;
    if (CreateStreamOnHGlobal(nullptr, TRUE, &stream) < 0 || !stream) return 0;

    EnterCriticalSection(&cs);
    plug->vt->SaveRestoreState(plug, (ShellIStream *)stream, 1);
    LeaveCriticalSection(&cs);

    HGLOBAL hg = nullptr;
    GetHGlobalFromStream(stream, &hg);
    void *mem = GlobalLock(hg);
    size_t sz = GlobalSize(hg);

    stateChunk.resize(sz + 20);
    uint8_t *h = stateChunk.data();
    memcpy(h + 0, kStateTag, 4);
    *(uint32_t *)(h + 4)  = kStateVersion;
    *(uint32_t *)(h + 8)  = (uint32_t)mode;
    *(float    *)(h + 12) = amount;
    *(uint32_t *)(h + 16) = (uint32_t)sz;
    if (sz && mem) memcpy(h + 20, mem, sz);

    GlobalUnlock(hg);
    stream->Release();
    *out = stateChunk.data();
    return stateChunk.size();
}

bool FruityPlugHostImpl::restoreState(const uint8_t *data, size_t size) {
    if (!plug || !data || size < 20) return false;
    if (memcmp(data, kStateTag, 4) != 0) return false;

    int newMode = (int)*(const uint32_t *)(data + 8);
    if (newMode < 0) newMode = 0;
    if (newMode >= kPresetCount) newMode = kPresetCount - 1;
    float newAmount = *(const float *)(data + 12);
    if (!(newAmount >= 0.0f)) newAmount = 0.0f;      // also rejects NaN
    if (newAmount > 1) newAmount = 1;
    uint32_t dataSize = *(const uint32_t *)(data + 16);

    // 1) Plugin state.
    if (dataSize && 20 + (size_t)dataSize <= size) {
        HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, dataSize);
        if (hg) {
            void *mem = GlobalLock(hg);
            memcpy(mem, data + 20, dataSize);
            GlobalUnlock(hg);
            IStream *stream = nullptr;
            if (CreateStreamOnHGlobal(hg, TRUE, &stream) == 0 && stream) {   // stream owns hg
                EnterCriticalSection(&cs);
                plug->vt->SaveRestoreState(plug, (ShellIStream *)stream, 0);
                LeaveCriticalSection(&cs);
                stream->Release();
            } else {
                GlobalFree(hg);
            }
        }
    }

    // 2) Mode, then the main value.
    mode = newMode;
    if (presetFn) selectPreset(this, mode);
    sendAmount(this);
    amount = newAmount;
    sendAmount(this);
    return true;
}

// ---------------------------------------------------------------------------
// Editor
// ---------------------------------------------------------------------------
bool FruityPlugHostImpl::showEditor(HWND parent) {
    if (!plug) return false;
    plug->vt->Dispatcher(plug, 0, 0, (intptr_t)parent);
    HWND ed = plug->EditorHandle;
    if (!ed) return false;
    SetParent(ed, parent);
    LONG_PTR st = GetWindowLongPtrA(ed, GWL_STYLE);
    SetWindowLongPtrA(ed, GWL_STYLE, (st & 0x2930FFFF) | 0x56000000);   // child | visible | clip siblings
    SetWindowPos(ed, nullptr, 0, 0, kEditorW, kEditorH, 0x64);
    plug->vt->Dispatcher(plug, 11, 0, 1);
    plug->vt->Dispatcher(plug, 1, 0, 0);
    SetTimer(ed, 0x54DE, 25, nullptr);           // keeps the editor's message loop alive
    return true;
}

void FruityPlugHostImpl::hideEditor() {
    if (!plug) return;
    if (plug->EditorHandle) KillTimer(plug->EditorHandle, 0x54DE);
    plug->vt->Dispatcher(plug, 0, 0, 0);
}

// ---------------------------------------------------------------------------
// Manual host vtables
//
// C++ virtual functions cannot express the two placeholder behaviours the
// plugin ABI expects, so the tables are filled by hand:
//   echo  - a bare `ret`, leaves RAX untouched
//   zero  - returns 0 (integer) / 0.0 (double)
// Only slots the plugin actually calls carry real implementations.
// ---------------------------------------------------------------------------
static void    gadgetEcho() {}
static intptr_t gadgetZero() { return 0; }
static double  gadgetZeroDouble() { return 0.0; }

static void *g_hostVt[46];
static void *g_pmVt[12];

void **HostFaceVtable() { return g_hostVt; }
void **PmFaceVtable()   { return g_pmVt; }

void BuildHostFaceVtables() {
    static bool built = false;
    if (built) return;
    built = true;

    // Host interface, 46 slots.
    for (int i = 0; i < 46; ++i) g_hostVt[i] = (void *)&gadgetEcho;
    static const int kZeroSlots[] = { 6, 14, 16, 20, 25, 26, 27, 38, 41, 42 };
    for (int i : kZeroSlots) g_hostVt[i] = (void *)&gadgetZero;
    g_hostVt[0]  = (void *)&HostFace_hostCallback;
    g_hostVt[1]  = (void *)&HostFace_onMessage;
    g_hostVt[13] = (void *)&gadgetZero;
    g_hostVt[17] = (void *)&gadgetZeroDouble;
    g_hostVt[18] = (void *)&gadgetZeroDouble;
    g_hostVt[45] = (void *)&gadgetZero;          // Destroy, never called by plugins

    // Path manager, 12 slots.
    for (int i = 0; i < 12; ++i) g_pmVt[i] = (void *)&gadgetEcho;
    static const int kPmZeroSlots[] = { 2, 6, 7, 9, 10 };
    for (int i : kPmZeroSlots) g_pmVt[i] = (void *)&gadgetZero;
    g_pmVt[0] = (void *)&PmFace_getPathCopy;
    g_pmVt[1] = (void *)&gadgetZero;
    g_pmVt[4] = (void *)&PmFace_resolvePreset;
}

// The host interface starts at +72 of the host object; the back pointer it
// uses lives at +328, i.e. face + 256.
static inline FruityPlugHostImpl *faceOwner(char *face) {
    return *(FruityPlugHostImpl **)(face + 256);
}

// Slot [0]: host callback.
intptr_t HostFace_hostCallback(char *face, intptr_t /*magic*/, int opcode,
                               intptr_t p1, intptr_t p2) {
    FruityPlugHostImpl *h = faceOwner(face);
    switch (opcode) {
    case TFruityPlugHost::HostCB_GetPathManager:
        return (intptr_t)((char *)h + 32);
    case TFruityPlugHost::HostCB_GetEditorWindow:
        return (intptr_t)h->window336;
    case TFruityPlugHost::HostCB_GetDataPath:
        return (intptr_t)h->dataPath.c_str();
    case TFruityPlugHost::HostCB_SetParamValue:
        h->hostParamValue = (uint32_t)p2;
        return 1;
    case TFruityPlugHost::HostCB_GetPresetFileName:
        if (h->dataPath.empty() || !p1) return 0;
        snprintf(h->presetPathScratch, sizeof(h->presetPathScratch),
                 "%s\\Data\\Presets\\%s", h->dataPath.c_str(), (const char *)p1);
        return (intptr_t)h->presetPathScratch;
    default:
        return 0;
    }
}

// Slot [1]: message from the plugin (its editor changed the main value).
intptr_t HostFace_onMessage(char *face, void * /*plug*/, int id, intptr_t a2, intptr_t /*a3*/) {
    FruityPlugHostImpl *h = faceOwner(face);
    if (id != kPluginMsgAmount) return 0;
    double v = (double)a2 / 1000.0;
    if (v < 0) v = 0;
    if (v > 1) v = 1;
    if (fabs(v - h->amount) > 0.0005) {
        h->amount = (float)v;
        h->notifyParamChanged(0);
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Path manager (sub-object at host + 32)
// ---------------------------------------------------------------------------
intptr_t PmFace_getPathCopy(char *pm, intptr_t, intptr_t, char *outBuf) {
    FruityPlugHostImpl *h = (FruityPlugHostImpl *)(pm - 32);
    if (!outBuf) return 1;
    strncpy_s(outBuf, 1024, h->pathManagerPath.c_str(), _TRUNCATE);
    return 1;
}

intptr_t PmFace_resolvePreset(char *pm, intptr_t, const char *name,
                              intptr_t, char *outBuf, int, int, intptr_t) {
    FruityPlugHostImpl *h = (FruityPlugHostImpl *)(pm - 32);
    std::string full = h->pathManagerPath + "\\" + (name ? name : "");
    if (!fileExists(full)) return 0;
    if (outBuf) strncpy_s(outBuf, 1024, full.c_str(), _TRUNCATE);
    return 1;
}
