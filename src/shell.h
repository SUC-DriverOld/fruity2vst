// ============================================================================
//  shell.h - class declarations of the bridge
//
//    FruityPlugHostImpl  plays the part of the FL Studio host for one native
//                        plugin instance (loading, callbacks, audio, state)
//    ShellProcessor      the VST3 single-component plugin (component, audio
//                        processor, edit controller and connection point)
//    ShellPlugView       embeds the native editor into the DAW window
//    ShellFactory        VST3 plugin factory exposing the one class
// ============================================================================
#pragma once
#include "vst3_min.h"
#include "fruityplug.h"
#include "config.h"

#include <string>
#include <vector>
#include <atomic>
#include <windows.h>


class ShellProcessor;

// Callbacks installed in the manual host vtables (hostimpl.cpp).  They reach
// the host object through its back pointer, so they need no access to
// private members.
intptr_t HostFace_hostCallback(char *face, intptr_t magic, int opcode, intptr_t p1, intptr_t p2);
intptr_t HostFace_onMessage(char *face, void *plug, int id, intptr_t a2, intptr_t a3);
intptr_t PmFace_getPathCopy(char *pm, intptr_t, intptr_t, char *out);
intptr_t PmFace_resolvePreset(char *pm, intptr_t, const char *name, intptr_t, char *out, int, int, intptr_t);

// ---------------------------------------------------------------------------
// Host object
//
// IMPORTANT: native plugins do not only call the host through vtables, they
// also read fields of the host object at fixed offsets (for example the
// window handle at +88, which is used as the editor parent).  The field
// offsets below are therefore part of the ABI and must not change; they are
// checked with static_assert in hostimpl.cpp.  The host interface handed to
// CreatePlugInstance starts at +72 of this object, the path manager at +32.
//
//   +0   dataPath (std::string, 32 bytes)      +32  path manager vtable
//   +40  path manager path (std::string)       +72  host interface vtable
//   +80  flags                                 +88  host window handle
//   +328 back pointer to this object           +336 host window handle (copy)
//   +344 module handle  +352 plugin  +360 preset entry point  +368 patched
//   +372 main value     +376 mode    +380 host value
//   +408 / +432 / +456 vectors                 +480 critical section
// ---------------------------------------------------------------------------
class FruityPlugHostImpl {
public:
    FruityPlugHostImpl();
    ~FruityPlugHostImpl();
    FruityPlugHostImpl(const FruityPlugHostImpl &) = delete;

    // ---- lifetime ----
    bool loadNativeModule(HMODULE vst3Module);
    void shutdown();                       // destroy plugin instance, unload module
    bool isLoaded() const { return plug != nullptr; }

    // ---- audio ----
    void processAudio(float *inL, float *inR, float *outL, float *outR, int frames);
    void setSampleRate(double sr);         // -> Dispatcher(op 4)
    void setBlockSize(uint32 bs);          // -> Dispatcher(op 3)

    // ---- state ----
    size_t saveStateChunk(const uint8_t **out);
    bool   restoreState(const uint8_t *data, size_t size);

    // ---- transport ----
    void setTransport(double tempo, int timeSigNumerator, int64_t samplePosition);

    // ---- parameters ----
    // The plugin's knobs are addressed by index through Message(index, value,
    // flags).  Their ranges are probed once, when the instance is created.
    int    paramCount() const { return paramCount_; }
    double paramNormalized(int index) const;
    void   setParamNormalized(int index, double value);
    void   refreshParams();
    bool   probeParam(int plugIndex, int32_t &low, int32_t &high, int32_t &original);
    void    onPluginParamChanged(int plugIndex, intptr_t raw);
    int32_t readParamRaw(int plugIndex);
    void    writeParamNormalized(int plugIndex, double value);

    // ---- editor ----
    // The plugin reports its own size through Dispatcher(op 5); the profile
    // values are only a fallback for plugins that do not answer.
    void    queryEditorSize();
    int32_t editorWidth() const { return editorW_; }
    int32_t editorHeight() const { return editorH_; }
    bool    canResize() const { return editorResizable_; }
    bool showEditor(HWND parent);
    void hideEditor();

    // Reports a knob moved inside the plugin's own editor.
    void setParamListener(void (*cb)(void *, int, double), void *userData) {
        paramListener_ = cb;
        paramListenerData_ = userData;
    }

    // ==== ABI area: offsets are fixed (see above) ====
    std::string dataPath;                 // +0
    void **pmVt = nullptr;                // +32
    std::string pathManagerPath;          // +40
    void **hostVt = nullptr;              // +72
    uint64_t flags80 = 24002099;          // +80 host version; plugins below it use legacy paths
    HWND   hostWindow = nullptr;          // +88  read directly by plugins
    uint64_t reserved96[29] = {};         // +96..+327
    FruityPlugHostImpl *selfPtr;          // +328
    HWND   window336 = nullptr;           // +336
    HMODULE hLib = nullptr;               // +344
    TFruityPlug *plug = nullptr;          // +352
    void *presetFn = nullptr;             // +360 (reserved for layout)
    bool  patched = false;                // +368
    float amount = 0.0f;                  // +372 (reserved for layout)
    int   mode = 0;                       // +376 (reserved for layout)
    uint32 hostParamValue = 0;            // +380 value last received from the plugin
    void *cb384 = nullptr;                // +384
    void *obj392 = nullptr;               // +392
    void *listener400 = nullptr;          // +400
    std::vector<float> interleaveBuf;     // +408
    std::vector<float> deinterleaveBuf;   // +432
    std::vector<uint8_t> stateChunk;      // +456
    CRITICAL_SECTION cs;                  // +480

    // ==== Implementation extras (not read by plugins) ====
    char presetPathScratch[1024];

    // Editor geometry, queried from the plugin at load time.
    int32_t editorW_ = kEditorW;
    int32_t editorH_ = kEditorH;
    bool    editorResizable_ = false;

    // Listener for knob changes made inside the plugin.
    void (*paramListener_)(void *, int, double) = nullptr;
    void *paramListenerData_ = nullptr;

    // Transport, pushed by the host while processing.
    double  transportTempo_ = 0.0;
    int     transportSig_ = 0;
    int64_t samplePosition_ = 0;

    // Parameter table, filled by refreshParams() / probed at creation.
    int     paramCount_ = 0;
    int     paramPluginIndex_[F2V_MAX_PARAMS] = {};
    int32_t paramMin_[F2V_MAX_PARAMS] = {};
    int32_t paramMax_[F2V_MAX_PARAMS] = {};
    float   paramNorm_[F2V_MAX_PARAMS] = {};

private:
    static LONG WINAPI startupGuard(PEXCEPTION_POINTERS);
};

// Manual vtables, built once per process (hostimpl.cpp)
void BuildHostFaceVtables();
void **HostFaceVtable();                  // 46 slots, installed at +72
void **PmFaceVtable();                    // 12 slots, installed at +32

// ---------------------------------------------------------------------------
// VST3 plugin (single component: component + processor + controller)
// ---------------------------------------------------------------------------
class ShellProcessor final : public IComponent,
                              public IAudioProcessor,
                              public IEditController,
                              public IVstConnectionPoint {
public:
    ShellProcessor();
    ~ShellProcessor();

    // --- FUnknown ---
    tresult queryInterface(const TUID iid, void **obj) override;
    uint32  addRef()  override { return ++refCount; }
    uint32  release() override;

    // --- IPluginBase ---
    tresult initialize(FUnknown *context) override;
    tresult terminate() override;

    // --- IComponent ---
    tresult getControllerClassId(TUID classId) override;
    tresult setIoMode(int32 mode) override;
    int32   getBusCount(int32 mediaType, int32 busDirection) override;
    tresult getBusInfo(int32 mediaType, int32 busDirection, int32 index, BusInfo &) override;
    tresult getRoutingInfo(RoutingInfo &in, RoutingInfo &out) override;
    tresult activateBus(int32 mediaType, int32 busDirection, int32 index, TBool state) override;
    tresult setActive(TBool state) override;
    tresult setState(IBStream *) override;
    tresult getState(IBStream *) override;

    // --- IAudioProcessor ---
    tresult setBusArrangements(SpeakerArrangement *inputs, int32 numIns,
                               SpeakerArrangement *outputs, int32 numOuts) override;
    tresult getBusArrangement(int32 dir, int32 index, SpeakerArrangement &arr) override;
    tresult canProcessSampleSize(int32 s) override { return s == kSample32 ? kResultOk : kResultFalse; }
    uint32  getLatencySamples() override;
    tresult setupProcessing(ProcessSetup &) override;
    tresult setProcessing(TBool state) override;
    tresult process(ProcessData &) override;
    uint32  getTailSamples() override { return 0; }         // no tail (kNoTail)

    // --- IEditController ---
    // setState / getState of IComponent also serve as the controller's
    // setState / getState (single component).
    tresult setComponentState(IBStream *) override;
    int32   getParameterCount() override { ensureLoaded(); return host.paramCount(); }
    tresult getParameterInfo(int32 index, ParameterInfo &info) override;
    tresult getParamStringByValue(ParamID id, NormalizedValue v, String128 s) override;
    tresult getParamValueByString(ParamID id, String128 s, NormalizedValue &v) override;
    NormalizedValue normalizedParamToPlain(ParamID /*id*/, NormalizedValue v) override { return v; }
    NormalizedValue plainParamToNormalized(ParamID /*id*/, NormalizedValue v) override { return v; }
    NormalizedValue getParamNormalized(ParamID id) override;
    tresult setParamNormalized(ParamID id, NormalizedValue v) override;
    tresult setComponentHandler(IComponentHandler *handler) override;
    IPlugView *createView(const char *name) override;

    // --- IConnectionPoint ---
    tresult connect(IConnectionPoint *other) override;
    tresult disconnect(IConnectionPoint *other) override;
    tresult notify(IMessage * /*message*/) override { return kNotImplemented; }


private:
    void ensureLoaded();                    // loads the native module on demand
    static void onParamChanged(void *user, int index, double value);

    std::atomic<uint32> refCount{1};
    FruityPlugHostImpl host;
    bool  initialized = false;
    bool  ioActive = false;
    bool  processingState = false;
    IComponentHandler *handler_ = nullptr;
    IConnectionPoint *peer = nullptr;
};
// ---------------------------------------------------------------------------
// Editor view
// ---------------------------------------------------------------------------
class ShellPlugView final : public IPlugView {
public:
    ShellPlugView(ShellProcessor *ctrl, FruityPlugHostImpl *host);
    ~ShellPlugView();

    tresult queryInterface(const TUID iid, void **obj) override;
    uint32  addRef()  override { return ++refCount; }
    uint32  release() override;

    tresult isPlatformType(const char *type) override;
    tresult attached(void *parent, const char *type) override;
    tresult removed() override;
    tresult onWheel(float) override { return kResultFalse; }
    tresult onKeyDown(char16_t, int16, int16) override { return kResultFalse; }
    tresult onKeyUp(char16_t, int16, int16) override { return kResultFalse; }
    tresult getSize(ViewRect *size) override;
    tresult onSize(ViewRect *) override { return kResultOk; }
    tresult onFocus(TBool) override { return kResultOk; }
    tresult setFrame(IPlugFrame *f) override { frame = f; return kResultOk; }
    tresult canResize() override { return kResultFalse; }
    tresult checkSizeConstraint(ViewRect *rect) override;

private:
    std::atomic<uint32> refCount{1};
    ShellProcessor     *ctrl;
    FruityPlugHostImpl *host;
    IPlugFrame         *frame = nullptr;
    HWND                parent = nullptr;
};

// ---------------------------------------------------------------------------
// Factory
// ---------------------------------------------------------------------------
class ShellFactory final : public IPluginFactory3 {
public:
    tresult queryInterface(const TUID iid, void **obj) override;
    uint32  addRef()  override { return ++refCount; }
    uint32  release() override;

    tresult getFactoryInfo(PFactoryInfo *) override;
    int32   classCount() override { return 1; }
    tresult getClassInfo(int32 index, PClassInfo *info) override;
    tresult createInstance(FIDString cid, const TUID iid, void **obj) override;
    tresult getClassInfo2(int32 index, PClassInfo2 *info) override;
    tresult setHostContext(FUnknown *) override { return kResultOk; }
    tresult getClassInfoUnicode(int32 index, PClassInfoW *info) override;

private:
    std::atomic<uint32> refCount{1};
};

// Factory singleton (processor.cpp)
IPluginFactory *GetShellPluginFactory();
void ReleaseShellFactory();
