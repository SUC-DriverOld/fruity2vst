// ============================================================================
//  processor.cpp - VST3 processor, editor view and factory
// ============================================================================
#include "shell.h"

#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <new>

extern HMODULE gModule;   // dllmain.cpp

// ---------------------------------------------------------------------------
// FUID helpers
// ---------------------------------------------------------------------------
// "{8-4-4-4-12}" -> 16 bytes; the first three groups are stored little-endian.
FUID FUID::fromString(const char *s) {
    FUID r;
    if (!s || strlen(s) != 38 || s[0] != '{' || s[37] != '}') return r;

    char hex[33];
    int j = 0;
    for (int i = 1; i < 37 && j < 32; ++i)
        if (s[i] != '-') hex[j++] = s[i];
    if (j != 32) return FUID{};
    hex[32] = 0;

    unsigned v;
    unsigned short w;
    if (sscanf_s(hex, "%8x", &v) != 1) return FUID{};          // Data1
    r.b[0] = (uint8_t)v;         r.b[1] = (uint8_t)(v >> 8);
    r.b[2] = (uint8_t)(v >> 16); r.b[3] = (uint8_t)(v >> 24);
    if (sscanf_s(hex + 8,  "%4hx", &w) != 1) return FUID{};    // Data2
    r.b[4] = (uint8_t)w;         r.b[5] = (uint8_t)(w >> 8);
    if (sscanf_s(hex + 12, "%4hx", &w) != 1) return FUID{};    // Data3
    r.b[6] = (uint8_t)w;         r.b[7] = (uint8_t)(w >> 8);
    for (int i = 0; i < 8; ++i) {                              // Data4, in order
        unsigned b;
        if (sscanf_s(hex + 16 + i * 2, "%2x", &b) != 1) return FUID{};
        r.b[8 + i] = (uint8_t)b;
    }
    return r;
}

// ---------------------------------------------------------------------------
// ShellProcessor
// ---------------------------------------------------------------------------
ShellProcessor::ShellProcessor() {
}

ShellProcessor::~ShellProcessor() {
    host.shutdown();
}

uint32 ShellProcessor::release() {
    auto n = --refCount;
    if (n == 0) delete this;
    return n;
}

tresult ShellProcessor::queryInterface(const TUID iid, void **obj) {
    if (!obj || !iid) return kInvalidArgument;
    if (iidEq(iid, kIID_FUnknown))               { *obj = static_cast<IComponent *>(this); }
    else if (iidEq(iid, kIID_IComponent))        { *obj = static_cast<IComponent *>(this); }
    else if (iidEq(iid, kIID_IAudioProcessor))   { *obj = static_cast<IAudioProcessor *>(this); }
    else if (iidEq(iid, kIID_IEditController))   { *obj = static_cast<IEditController *>(this); }
    else if (iidEq(iid, kIID_IConnectionPoint))    { *obj = static_cast<IConnectionPoint *>(this); }
    else if (iidEq(iid, kIID_IVstConnectionPoint)) { *obj = static_cast<IVstConnectionPoint *>(this); }
    else { *obj = nullptr; return kNoInterface; }
    addRef();
    return kResultOk;
}

tresult ShellProcessor::initialize(FUnknown * /*context*/) {
    if (initialized) return kResultFalse;
    ensureLoaded();
    if (!host.isLoaded()) return kResultFalse;
    initialized = true;
    return kResultOk;
}

// Some hosts query the parameter list before initialize(); load the native
// module on first use so both orders work.
void ShellProcessor::ensureLoaded() {
    if (!host.isLoaded()) host.loadNativeModule(gModule);
}

tresult ShellProcessor::terminate() {
    if (!initialized) return kResultFalse;
    host.shutdown();
    initialized = false;
    return kResultOk;
}

tresult ShellProcessor::getControllerClassId(TUID classId) {
    if (!classId) return kInvalidArgument;
    memcpy(classId, kClassId, 16);        // single component: controller id == class id
    return kResultOk;
}

tresult ShellProcessor::setIoMode(int32 mode) {
    return mode == 0 ? kResultOk : kResultFalse;
}

int32 ShellProcessor::getBusCount(int32 mediaType, int32 busDirection) {
    if (mediaType != kAudio) return 0;
    return (busDirection == kInput || busDirection == kOutput) ? 1 : 0;
}

tresult ShellProcessor::getBusInfo(int32 mediaType, int32 busDirection, int32 index, BusInfo &bus) {
    if (mediaType != kAudio || index != 0 ||
        (busDirection != kInput && busDirection != kOutput)) return kInvalidArgument;
    bus.mediaType = kAudio;
    bus.busDirection = busDirection;
    bus.channelCount = 2;
    bus.busType = kMain;
    bus.flags = kDefaultActive;
    strToStrBuf(bus.name, 128, busDirection == kInput ? "Stereo In" : "Stereo Out");
    return kResultOk;
}

tresult ShellProcessor::getRoutingInfo(RoutingInfo &, RoutingInfo &) {
    return kNotImplemented;
}

tresult ShellProcessor::activateBus(int32 mediaType, int32 /*busDirection*/, int32 index, TBool /*state*/) {
    return (index == 0 && mediaType == kAudio) ? kResultOk : kInvalidArgument;
}

tresult ShellProcessor::setActive(TBool state) {
    ioActive = state != 0;
    return kResultOk;
}

tresult ShellProcessor::setState(IBStream *stream) {
    if (!stream || !host.isLoaded()) return kInvalidArgument;
    std::string buf;
    char chunk[4096];
    int32 n = 0;
    for (;;) {
        if (stream->read(chunk, 4096, &n) != kResultOk || n <= 0) break;
        buf.append(chunk, (size_t)n);
        if (n < 4096) break;
    }
    if (buf.empty()) return kResultFalse;
    return host.restoreState((const uint8_t *)buf.data(), buf.size()) ? kResultOk : kResultFalse;
}

tresult ShellProcessor::getState(IBStream *stream) {
    if (!stream) return kInvalidArgument;
    const uint8_t *p = nullptr;
    size_t sz = host.saveStateChunk(&p);
    if (!p || !sz) return kResultFalse;
    int32 written = 0;
    return stream->write(p, (int32)sz, &written);
}

tresult ShellProcessor::setBusArrangements(SpeakerArrangement *inputs, int32 numIns,
                                            SpeakerArrangement *outputs, int32 numOuts) {
    if (!inputs || !outputs) return kInvalidArgument;
    if (numIns != 1 || numOuts != 1) return kResultFalse;
    if (inputs[0] != kStereo || outputs[0] != kStereo) return kResultFalse;
    return kResultOk;
}

tresult ShellProcessor::getBusArrangement(int32 dir, int32 index, SpeakerArrangement &arr) {
    if (index != 0 || (dir != kInput && dir != kOutput)) return kInvalidArgument;
    arr = kStereo;
    return kResultOk;
}

uint32 ShellProcessor::getLatencySamples() {
    return host.hostParamValue;
}

tresult ShellProcessor::setupProcessing(ProcessSetup &setup) {
    host.setSampleRate(setup.sampleRate);
    host.setBlockSize((uint32)setup.maxSamplesPerBlock);
    return kResultOk;
}

tresult ShellProcessor::setProcessing(TBool state) {
    processingState = state != 0;
    return kResultOk;
}

// process(): forward automation and the transport, then run the audio bridge.
tresult ShellProcessor::process(ProcessData &data) {
    if (data.processContext) {
        const ProcessContext *ctx = (const ProcessContext *)data.processContext;
        double tempo = (ctx->state & kTempoValid) ? ctx->tempo : 0.0;
        if (tempo <= 0.0) tempo = 120.0;            // a plugin needs a sane value
        host.setTransport(tempo, 4, (int64_t)ctx->projectTimeSamples);
    }
    if (data.inputParameterChanges) {
        int32 count = data.inputParameterChanges->getParameterCount();
        for (int32 i = 0; i < count; ++i) {
            IParamValueQueue *queue = data.inputParameterChanges->getParameterData(i);
            if (!queue) continue;
            int32 points = queue->getPointCount();
            if (points <= 0) continue;
            int32 offset = 0;
            double value = 0;
            queue->getPoint(points - 1, offset, value);
            host.setParamNormalized((int)queue->getParameterId(), value);
        }
    }
    if (data.numSamples > 0 && data.inputs && data.numInputs > 0 &&
        data.outputs && data.numOutputs > 0) {
        AudioBusBuffers &in  = data.inputs[0];
        AudioBusBuffers &out = data.outputs[0];
        if (in.channelBuffers && out.channelBuffers) {
            float *inL = (float *)in.channelBuffers[0];
            float *inR = (float *)(in.numChannels > 1 ? in.channelBuffers[1] : in.channelBuffers[0]);
            float *outL = (float *)out.channelBuffers[0];
            bool stereo = out.numChannels > 1;
            float *outR = stereo ? (float *)out.channelBuffers[1] : nullptr;
            host.processAudio(inL, inR, outL, outR, data.numSamples);
        }
    }
    return kResultOk;
}

// Single component: the controller shares the state with the component, so
// the component's setState / getState also serve as the controller's.
tresult ShellProcessor::setComponentState(IBStream *stream) {
    return setState(stream);
}

// One VST3 parameter per knob the plugin exposes; the values stay in the
// plugin's own unit and are only normalized for the host.
tresult ShellProcessor::getParameterInfo(int32 index, ParameterInfo &info) {
    ensureLoaded();
    if (index < 0 || index >= host.paramCount()) return kInvalidArgument;
    memset(&info, 0, sizeof(info));
    info.id = (ParamID)index;
    char title[64];
    snprintf(title, sizeof(title), "Param %d", index + 1);
    strToStrBuf(info.title, 128, title);
    strToStrBuf(info.units, 128, "");
    info.defaultNormalizedValue = 0;
    info.stepCount = 0;
    info.flags = kCanAutomate;
    return kResultOk;
}

NormalizedValue ShellProcessor::getParamNormalized(ParamID id) {
    return host.paramNormalized((int)id);
}

tresult ShellProcessor::setParamNormalized(ParamID id, NormalizedValue value) {
    if ((int)id < 0 || (int)id >= host.paramCount()) return kInvalidArgument;
    host.setParamNormalized((int)id, value);
    return kResultOk;
}

// The plugin reports a knob change; pass it to the host so it is recorded.
void ShellProcessor::onParamChanged(void *user, int index, double value) {
    ShellProcessor *self = (ShellProcessor *)user;
    if (!self->handler_) return;
    ParamID id = (ParamID)index;
    self->handler_->performEdit(id, value);
}

tresult ShellProcessor::setComponentHandler(IComponentHandler *handler) {
    handler_ = handler;
    host.setParamListener(&ShellProcessor::onParamChanged, this);
    return kResultOk;
}

tresult ShellProcessor::getParamStringByValue(ParamID id, NormalizedValue value, String128 s) {
    if (!s || (int)id < 0 || (int)id >= host.paramCount()) return kInvalidArgument;
    char tmp[32];
    snprintf(tmp, sizeof(tmp), "%.1f%%", value * 100.0);
    strToStrBuf(s, 128, tmp);
    return kResultOk;
}

tresult ShellProcessor::getParamValueByString(ParamID id, String128 s, NormalizedValue &value) {
    if (!s || (int)id < 0 || (int)id >= host.paramCount()) return kInvalidArgument;
    char tmp[128];
    int i = 0;
    for (; i + 1 < (int)sizeof(tmp) && s[i]; ++i) tmp[i] = (char)s[i];
    tmp[i] = 0;
    char *end = nullptr;
    double d = strtod(tmp, &end);
    if (end == tmp) return kResultFalse;
    value = d / 100.0;
    if (value < 0) value = 0;
    if (value > 1) value = 1;
    return kResultOk;
}

// createView: the SDK passes the view type "editor"; compare case-insensitively
// because hosts differ in the spelling they use.
IPlugView *ShellProcessor::createView(const char *name) {
    static const char kEditor[] = "editor";
    bool isEditor = false;
    if (name) {
        size_t i = 0;
        for (; name[i] && i + 1 < sizeof(kEditor); ++i) {
            char c = name[i];
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
            if (c != kEditor[i]) break;
        }
        isEditor = !name[i] && i + 1 == sizeof(kEditor);
    }
    return isEditor ? new(std::nothrow) ShellPlugView(this, &host) : nullptr;
}

// IConnectionPoint
tresult ShellProcessor::connect(IConnectionPoint *other) {
    if (!other) return kInvalidArgument;
    peer = other;
    peer->addRef();
    return kResultOk;
}
tresult ShellProcessor::disconnect(IConnectionPoint *other) {
    if (peer == other) { peer->release(); peer = nullptr; return kResultOk; }
    return kInvalidArgument;
}

// The values live in the host object itself, so there is nothing to mirror.

// ---------------------------------------------------------------------------
// ShellPlugView
// ---------------------------------------------------------------------------
ShellPlugView::ShellPlugView(ShellProcessor *c, FruityPlugHostImpl *h)
    : ctrl(c), host(h) {}

ShellPlugView::~ShellPlugView() = default;

tresult ShellPlugView::queryInterface(const TUID iid, void **obj) {
    if (!obj || !iid) return kInvalidArgument;
    if (iidEq(iid, kIID_FUnknown) || iidEq(iid, kIID_IPlugView)) {
        *obj = static_cast<IPlugView *>(this);
        addRef();
        return kResultOk;
    }
    *obj = nullptr;
    return kNoInterface;
}

uint32 ShellPlugView::release() {
    auto n = --refCount;
    if (n == 0) delete this;
    return n;
}

tresult ShellPlugView::isPlatformType(const char *type) {
    return (type && strcmp(type, "HWND") == 0) ? kResultOk : kResultFalse;
}

tresult ShellPlugView::attached(void *parentWnd, const char *type) {
    if (!type || strcmp(type, "HWND") != 0 || !parentWnd) return kInvalidArgument;
    parent = (HWND)parentWnd;
    if (host) return host->showEditor(parent) ? kResultOk : kResultFalse;
    return kResultOk;
}

tresult ShellPlugView::removed() {
    if (host) host->hideEditor();
    parent = nullptr;
    return kResultOk;
}

tresult ShellPlugView::getSize(ViewRect *size) {
    if (!size) return kInvalidArgument;
    size->left = 0; size->top = 0;
    size->right = host->editorWidth();
    size->bottom = host->editorHeight();
    return kResultOk;
}

tresult ShellPlugView::checkSizeConstraint(ViewRect *rect) {
    if (!rect) return kInvalidArgument;
    rect->right = rect->left + host->editorWidth();
    rect->bottom = rect->top + host->editorHeight();
    return kResultOk;
}

// ---------------------------------------------------------------------------
// ShellFactory + singleton
// ---------------------------------------------------------------------------
static ShellFactory *gFactory = nullptr;

uint32 ShellFactory::release() {
    auto n = --refCount;
    if (n == 0 && gFactory != this) delete this;    // the singleton is freed by ExitDll
    return n;
}

tresult ShellFactory::queryInterface(const TUID iid, void **obj) {
    if (!obj || !iid) return kInvalidArgument;
    if (iidEq(iid, kIID_FUnknown))             { *obj = static_cast<IPluginFactory *>(this); }
    else if (iidEq(iid, kIID_IPluginFactory))  { *obj = static_cast<IPluginFactory *>(this); }
    else if (iidEq(iid, kIID_IPluginFactory2)) { *obj = static_cast<IPluginFactory2 *>(this); }
    else if (iidEq(iid, kIID_IPluginFactory3)) { *obj = static_cast<IPluginFactory3 *>(this); }
    else { *obj = nullptr; return kNoInterface; }
    addRef();
    return kResultOk;
}

tresult ShellFactory::getFactoryInfo(PFactoryInfo *info) {
    if (!info) return kInvalidArgument;
    memset(info, 0, sizeof(*info));
    strToStrBuf(info->vendor, 64, kVendorName);
    strToStrBuf(info->url, 256, kVendorURL);
    strToStrBuf(info->email, 128, kVendorEmail);
    info->flags = 16;                           // kUnicode
    return kResultOk;
}

// The host allocates the structures; the plugin fills them in.
tresult ShellFactory::getClassInfo(int32 index, PClassInfo *info) {
    if (!info || index != 0) return kInvalidArgument;
    memset(info, 0, sizeof(*info));
    memcpy(info->cid, kClassId, 16);
    info->cardinality = 0x7FFFFFFF;
    strToStrBuf(info->category, 32, "Audio Module Class");
    strToStrBuf(info->name, 64, kPluginName);
    return kResultOk;
}

tresult ShellFactory::getClassInfo2(int32 index, PClassInfo2 *info) {
    if (!info || index != 0) return kInvalidArgument;
    memset(info, 0, sizeof(*info));
    memcpy(info->cid, kClassId, 16);
    info->cardinality = 0x7FFFFFFF;
    strToStrBuf(info->category, 32, "Audio Module Class");
    strToStrBuf(info->name, 64, kPluginName);
    info->flags = 0;
    strToStrBuf(info->subCategories, 128, kCategory);
    strToStrBuf(info->vendor, 64, kVendorName);
    strToStrBuf(info->version, 64, kVersion);
    strToStrBuf(info->sdkVersion, 64, kSdkVersion);
    return kResultOk;
}

tresult ShellFactory::getClassInfoUnicode(int32 index, PClassInfoW *info) {
    if (!info || index != 0) return kInvalidArgument;
    memset(info, 0, sizeof(*info));
    memcpy(info->cid, kClassId, 16);
    info->cardinality = 0x7FFFFFFF;
    strToStrBuf(info->category, 32, "Audio Module Class");
    strToStrBuf(info->name, 64, kPluginName);
    strToStrBuf(info->vendor, 64, kVendorName);
    strToStrBuf(info->version, 64, kVersion);
    strToStrBuf(info->sdkVersion, 64, kSdkVersion);
    return kResultOk;
}

// createInstance: match the class id, create, QueryInterface.
//
// Per the VST3 SDK `cid` points to the 16 raw TUID bytes. Some callers pass
// the "{8-4-4-4-12}" text form instead, so that is accepted too.
tresult ShellFactory::createInstance(FIDString cid, const TUID iid, void **obj) {
    if (!cid || !iid || !obj) return kInvalidArgument;
    *obj = nullptr;
    bool match;
    if (cid[0] == '{') {
        FUID want = FUID::fromString(cid);
        match = memcmp(want.b, kClassId, 16) == 0;
    } else {
        match = memcmp(cid, kClassId, 16) == 0;
    }
    if (!match) return kNoInterface;
    auto *p = new(std::nothrow) ShellProcessor();
    if (!p) return kOutOfMemory;
    tresult r = p->queryInterface(iid, obj);
    if (r != kResultOk) { p->release(); *obj = nullptr; }
    return r;
}

// ---------------------------------------------------------------------------
// Module level
// ---------------------------------------------------------------------------
IPluginFactory *GetShellPluginFactory() {
    if (!gFactory) gFactory = new(std::nothrow) ShellFactory();
    return gFactory;
}

void ReleaseShellFactory() {
    delete gFactory;
    gFactory = nullptr;
}
