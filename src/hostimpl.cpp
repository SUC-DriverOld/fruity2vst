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
    flags80 = 24002099;
    selfPtr = this;                        // +328  back pointer
    InitializeCriticalSection(&cs);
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
//
// The pattern is checked with VirtualQuery first: the faulting context may
// hold any value (that is the nature of a crash), so dereferencing it
// unchecked would replace the plugin's exception with a fault inside the
// guard and hide the real problem from the host.
// ---------------------------------------------------------------------------
namespace {

struct RegionInfo {
    bool readable;
    size_t available;
};

RegionInfo probeMemory(const void *address) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(address, &mbi, sizeof(mbi)) != sizeof(mbi)) return { false, 0 };
    if (mbi.State != MEM_COMMIT) return { false, 0 };
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return { false, 0 };
    auto base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
    auto end = base + mbi.RegionSize;
    auto here = reinterpret_cast<uintptr_t>(address);
    return { true, here < end ? static_cast<size_t>(end - here) : 0 };
}

}  // namespace

LONG WINAPI FruityPlugHostImpl::startupGuard(PEXCEPTION_POINTERS ep) {
    if (ep->ExceptionRecord->ExceptionCode != 0xC0000005) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT *c = ep->ContextRecord;
    if (!c->Rax || !(c->Rax & 1)) return EXCEPTION_CONTINUE_SEARCH;
    if (!c->Rbx) return EXCEPTION_CONTINUE_SEARCH;

    // The field the pattern refers to and the pointer it holds must both be
    // readable before anything is dereferenced.
    const auto fieldAddress = reinterpret_cast<void *>(c->Rbx + 188);
    if (!probeMemory(fieldAddress).readable || probeMemory(fieldAddress).available < sizeof(uint64_t))
        return EXCEPTION_CONTINUE_SEARCH;
    auto slot = reinterpret_cast<uint64_t *>(fieldAddress);
    if (*slot != c->Rax) return EXCEPTION_CONTINUE_SEARCH;

    uint64_t fixed = c->Rax & ~1ull;
    if (!probeMemory(reinterpret_cast<void *>(fixed)).readable) return EXCEPTION_CONTINUE_SEARCH;
    *slot = fixed;
    c->Rax = fixed;
    c->Rcx = fixed;
    c->Rdi = *reinterpret_cast<uint64_t *>(fixed);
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

// AddDllDirectory only accepts wide strings.
static std::wstring toWide(const std::string &s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, nullptr, 0);
    if (n <= 1) return std::wstring();
    std::wstring w(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, &w[0], n);
    return w;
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
        // The data root is the folder next to the module that owns the "Data"
        // tree.  Most plugins store presets in Data\Presets, but some only keep
        // other tables there, so the plain Data folder counts as well.
        if (fileExists(d + "\\Data\\Presets") || fileExists(d + "\\Data")) {
            char full[MAX_PATH];
            dataPath = GetFullPathNameA(d.c_str(), MAX_PATH, full, nullptr) ? full : d;
            break;
        }
    }
    pathManagerPath = dataPath;

    // 3) Make dependencies of the native module resolvable, then load it.
    //
    // A flat layout keeps the shared DLLs once, in a parent folder of the
    // plugin, so every candidate folder is registered as a search directory
    // instead of relying on a single SetDllDirectory.
    for (const auto &d : dirs) {
        if (!d.empty() && fileExists(d)) AddDllDirectory(toWide(d).c_str());
    }
    if (!dataPath.empty()) AddDllDirectory(toWide(dataPath).c_str());
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS | LOAD_LIBRARY_SEARCH_USER_DIRS);
    hLib = LoadLibraryExA(dllPath.c_str(), nullptr,
                          LOAD_LIBRARY_SEARCH_DEFAULT_DIRS | LOAD_LIBRARY_SEARCH_USER_DIRS);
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

    // 6) Create the plugin instance (guarded).  The host interface is *this + 72.
    void *veh = AddVectoredExceptionHandler(1, startupGuard);
    TFruityPlug *p = createPlug(reinterpret_cast<TFruityPlugHost *>((char *)this + 72), 1234);
    if (veh) RemoveVectoredExceptionHandler(veh);
    if (!p) {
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

    refreshParams();
    queryEditorSize();
    return true;
}

// A knob moved inside the plugin: map the raw value to 0..1 and tell the host.
void FruityPlugHostImpl::onPluginParamChanged(int plugIndex, intptr_t raw) {
    if (!plug || plugIndex < 0) return;
    for (int slot = 0; slot < paramCount_; ++slot) {
        if (paramPluginIndex_[slot] != plugIndex) continue;
        double span = (double)paramMax_[slot] - (double)paramMin_[slot];
        if (span <= 0.0) return;
        double value = ((double)raw - (double)paramMin_[slot]) / span;
        // A few plugins report related values that are not the knob itself;
        // only forward values that are close to the known range.
        if (value < -0.25 || value > 1.25) return;
        if (value < 0.0) value = 0.0;
        if (value > 1.0) value = 1.0;
        paramNorm_[slot] = (float)value;
        if (paramListener_) paramListener_(paramListenerData_, slot, value);
        return;
    }
}

// ---------------------------------------------------------------------------
// Editor geometry
// ---------------------------------------------------------------------------
// FL plugins answer Dispatcher(op 5) with {minW, minH, maxW, maxH} in the first
// out pointer and {stepX, stepY} in the second, which also tells whether the
// editor can be resized.
void FruityPlugHostImpl::queryEditorSize() {
    editorW_ = kEditorW;
    editorH_ = kEditorH;
    editorResizable_ = false;
    if (!plug) return;

    int32_t size[4] = { 0, 0, 0, 0 };
    int32_t step[2] = { 0, 0 };
    plug->vt->Dispatcher(plug, 5, (intptr_t)size, (intptr_t)step);

    int32_t width = size[0] > 0 ? size[0] : size[2];
    int32_t height = size[1] > 0 ? size[1] : size[3];
    if (width <= 0 || height <= 0 || width > 8192 || height > 8192) return;
    editorW_ = width;
    editorH_ = height;
    editorResizable_ = (size[2] > size[0] || size[3] > size[1]);
}

// ---------------------------------------------------------------------------
// Transport (tempo and play position)
// ---------------------------------------------------------------------------
// FL tells a plugin about the transport with Dispatcher(op 14) for the tempo
// (a {double tempo; int32 time signature} struct) and Dispatcher(op 13) when
// the play position moved, after which the plugin asks the host for it through
// host callback 36 with flags 1 and an output pointer.
struct TransportInfo {
    double tempo;
    int32_t timeSigNumerator;
};

void FruityPlugHostImpl::setTransport(double tempo, int timeSigNumerator, int64_t samplePosition) {
    if (!plug) return;
    if (tempo <= 0.0) return;

    samplePosition_ = samplePosition;
    bool tempoChanged = (tempo != transportTempo_) || (timeSigNumerator != transportSig_);
    if (tempoChanged) {
        transportTempo_ = tempo;
        transportSig_ = timeSigNumerator;
        TransportInfo info;
        info.tempo = tempo;
        info.timeSigNumerator = timeSigNumerator;
        EnterCriticalSection(&cs);
        plug->vt->Dispatcher(plug, 14, 0, (intptr_t)&info);
        LeaveCriticalSection(&cs);
    }
    EnterCriticalSection(&cs);
    plug->vt->Dispatcher(plug, 13, 0, 0);          // position changed
    LeaveCriticalSection(&cs);
}

// ---------------------------------------------------------------------------
// Parameters
// ---------------------------------------------------------------------------
// Two calls describe a knob: Message(index, 0, 2) reads the value in the
// plugin's own unit and Message(index, value, 1 | 0x20) writes a value that is
// normalized to 0..1 (scaled by 2^30).  The range is discovered by writing both
// ends once and restoring the original value, which makes every index usable as
// a normalized VST3 parameter without knowing the plugin's unit.
static const int32_t kNormScale = 0x40000000;

int32_t FruityPlugHostImpl::readParamRaw(int plugIndex) {
    return (int32_t)plug->vt->Message(plug, plugIndex, 0, 2);
}

void FruityPlugHostImpl::writeParamNormalized(int plugIndex, double value) {
    if (value < 0) value = 0;
    if (value > 1) value = 1;
    plug->vt->Message(plug, plugIndex, (intptr_t)(int32_t)(value * kNormScale + 0.5), 1 | 0x20);
}

// Reads and writes one index.  Some plugins fault on indices that are not
// knobs, so every access is guarded; the probe stops at the first fault.
bool FruityPlugHostImpl::probeParam(int plugIndex, int32_t &low, int32_t &high,
                                    int32_t &original) {
    __try {
        original = readParamRaw(plugIndex);
        writeParamNormalized(plugIndex, 1.0);
        high = readParamRaw(plugIndex);
        writeParamNormalized(plugIndex, 0.0);
        low = readParamRaw(plugIndex);
        plug->vt->Message(plug, plugIndex, original, 1);        // restore
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void FruityPlugHostImpl::refreshParams() {
    paramCount_ = 0;
    if (!plug) return;
    for (int plugIndex = 0; plugIndex < F2V_MAX_PARAMS; ++plugIndex) {
        int32_t original = 0, high = 0, low = 0;
        if (!probeParam(plugIndex, low, high, original)) return;
        if (high == low) continue;                             // no such knob
        int slot = paramCount_++;
        paramPluginIndex_[slot] = plugIndex;
        paramMin_[slot] = low;
        paramMax_[slot] = high;
        double span = (double)high - (double)low;
        double current = span != 0.0 ? ((double)original - (double)low) / span : 0.0;
        if (current < 0) current = 0;
        if (current > 1) current = 1;
        paramNorm_[slot] = (float)current;
    }
}

double FruityPlugHostImpl::paramNormalized(int index) const {
    if (index < 0 || index >= paramCount_) return 0.0;
    return paramNorm_[index];
}

void FruityPlugHostImpl::setParamNormalized(int index, double value) {
    if (!plug || index < 0 || index >= paramCount_) return;
    if (value < 0) value = 0;
    if (value > 1) value = 1;
    EnterCriticalSection(&cs);
    writeParamNormalized(paramPluginIndex_[index], value);
    int32_t raw = readParamRaw(paramPluginIndex_[index]);
    double span = (double)paramMax_[index] - (double)paramMin_[index];
    double normalized = span != 0.0 ? ((double)raw - (double)paramMin_[index]) / span : value;
    if (normalized < 0) normalized = 0;
    if (normalized > 1) normalized = 1;
    paramNorm_[index] = (float)normalized;
    LeaveCriticalSection(&cs);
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
//   char[4] tag | u32 version | u32 size | plugin state[]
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

    stateChunk.resize(sz + 12);
    uint8_t *h = stateChunk.data();
    memcpy(h + 0, kStateTag, 4);
    *(uint32_t *)(h + 4) = kStateVersion;
    *(uint32_t *)(h + 8) = (uint32_t)sz;
    if (sz && mem) memcpy(h + 12, mem, sz);

    GlobalUnlock(hg);
    stream->Release();
    *out = stateChunk.data();
    return stateChunk.size();
}

bool FruityPlugHostImpl::restoreState(const uint8_t *data, size_t size) {
    if (!plug || !data || size < 12) return false;
    if (memcmp(data, kStateTag, 4) != 0) return false;
    if (*(const uint32_t *)(data + 4) != kStateVersion) return false;
    uint32_t dataSize = *(const uint32_t *)(data + 8);

    // Plugin state.
    if (dataSize && 12 + (size_t)dataSize <= size) {
        HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, dataSize);
        if (hg) {
            void *mem = GlobalLock(hg);
            memcpy(mem, data + 12, dataSize);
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

    refreshParams();   // the restored state may move any knob
    return true;
}

// ---------------------------------------------------------------------------
// Editor
//
// The plugin object does not always carry the editor window in its documented
// field (some builds keep an unrelated value there), so the window is looked
// up among the children of the parent we handed over: the editor is the
// largest visible child at that point.
// ---------------------------------------------------------------------------
namespace {

struct FindEditorCtx {
    HWND  best;
    LONG  bestArea;
    DWORD bestFlags;
};

}  // namespace

static HWND findEditorWindow(HWND parent, HWND preferred) {
    if (preferred && IsWindow(preferred) && GetParent(preferred) == parent) return preferred;

    FindEditorCtx ctx{ nullptr, -1, 0 };
    EnumChildWindows(parent, [](HWND window, LPARAM param) -> BOOL {
        FindEditorCtx *c = reinterpret_cast<FindEditorCtx *>(param);
        if (!IsWindowVisible(window)) return TRUE;
        RECT rect{};
        if (!GetWindowRect(window, &rect)) return TRUE;
        LONG area = (rect.right - rect.left) * (rect.bottom - rect.top);
        if (area > c->bestArea) {
            c->best = window;
            c->bestArea = area;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return ctx.best;
}

bool FruityPlugHostImpl::showEditor(HWND parent) {
    if (!plug) return false;
    plug->vt->Dispatcher(plug, 0, 0, (intptr_t)parent);
    HWND ed = findEditorWindow(parent, plug->EditorHandle);
    if (!ed) return false;
    SetParent(ed, parent);
    LONG_PTR st = GetWindowLongPtrA(ed, GWL_STYLE);
    SetWindowLongPtrA(ed, GWL_STYLE, (st & 0x2930FFFF) | 0x56000000);   // child | visible | clip siblings
    SetWindowPos(ed, nullptr, 0, 0, editorW_, editorH_, 0x64);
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
    case 36:                                       // transport query
        if (p2) *(int64_t *)p2 = h->samplePosition_;
        return 1;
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

// Slot [1]: the plugin reports a knob change from its own editor.  id is the
// knob index and a2 its new value in the plugin's own unit; the normalized
// value is forwarded to the host so the DAW records the move.
intptr_t HostFace_onMessage(char *face, void * /*plug*/, int id, intptr_t a2,
                            intptr_t /*a3*/) {
    faceOwner(face)->onPluginParamChanged(id, a2);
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
