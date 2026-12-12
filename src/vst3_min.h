// ============================================================================
//  vst3_min.h - minimal VST3 3.7 ABI, no SDK dependency
//
//  Just enough of the public VST3 interfaces for one single-component audio
//  plugin: factory, component, audio processor, edit controller, connection
//  point and plug view.  All interfaces derive from FUnknown, whose
//  destructor is intentionally non-virtual (a virtual destructor would add a
//  vtable slot and shift every method after it).
// ============================================================================
#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>

#ifndef _WIN32
#  error "x64 Windows only"
#endif

using int16 = int16_t;
using uint16 = uint16_t;
using int32 = int32_t;
using uint32 = uint32_t;
using int64 = int64_t;
using uint64 = uint64_t;
using tresult = int32_t;
using TBool   = char16_t;            // VST3 TBool
using ParamID = uint32_t;
using NormalizedValue = double;
using SpeakerArrangement = uint64_t;
using FIDString = const char *;

constexpr tresult kResultOk        = 0;
constexpr tresult kResultFalse     = 1;
constexpr tresult kNoInterface     = 0x80004002;
constexpr tresult kNotImplemented  = 0x80004001;
constexpr tresult kNullPointer     = 0x80004003;  // E_POINTER
constexpr tresult kInvalidArgument = 0x80070057;
constexpr tresult kOutOfMemory     = 0x8007000E;  // E_OUTOFMEMORY

constexpr int32 kAudio   = 0;       // MediaType
constexpr int32 kInput   = 0, kOutput = 1;
constexpr int32 kMain    = 0;       // BusType
constexpr uint32 kDefaultActive = 1 << 0;
constexpr uint32 kCanAutomate     = 1 << 0;
constexpr uint32 kIsList          = 1 << 5;
constexpr int32 kSample32 = 0;
constexpr SpeakerArrangement kMono   = 1;   // kSpeakerL
constexpr SpeakerArrangement kStereo = 3;   // kSpeakerL|kSpeakerR
using String128 = char16_t[128];

// ---------------------------------------------------------------------------
// FUID / TUID
// ---------------------------------------------------------------------------
using TUID = uint8_t[16];
struct FUID {
    uint8_t b[16] {};
    static FUID fromString(const char *s);        // "{8-4-4-4-12}"
    bool operator==(const FUID &o) const { return !memcmp(b, o.b, 16); }
};

// Interface IDs, byte layout as used by queryInterface.
// Interface IDs as queryInterface receives them: GUID text for reference,
// bytes in Windows GUID memory layout (Data1..3 little-endian).
// Interface IDs as queryInterface receives them: GUID text for reference,
// bytes in Windows GUID memory layout (Data1..3 little-endian).
static const uint8_t kIID_FUnknown[16] = {   // {00000000-0000-0000-C000-000000000046}
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 };
static const uint8_t kIID_IComponent[16] = {   // {E831FF31-F2D5-4301-928E-BBEE25697802}
    0x31, 0xFF, 0x31, 0xE8, 0xD5, 0xF2, 0x01, 0x43,
    0x92, 0x8E, 0xBB, 0xEE, 0x25, 0x69, 0x78, 0x02 };
static const uint8_t kIID_IAudioProcessor[16] = {   // {42043F99-B7DA-453C-A569-E79D9AAEC33D}
    0x99, 0x3F, 0x04, 0x42, 0xDA, 0xB7, 0x3C, 0x45,
    0xA5, 0x69, 0xE7, 0x9D, 0x9A, 0xAE, 0xC3, 0x3D };
static const uint8_t kIID_IEditController[16] = {   // {DCD7BBE3-7742-448D-A874-AACC979C759E}
    0xE3, 0xBB, 0xD7, 0xDC, 0x42, 0x77, 0x8D, 0x44,
    0xA8, 0x74, 0xAA, 0xCC, 0x97, 0x9C, 0x75, 0x9E };
static const uint8_t kIID_IPlugView[16] = {   // {5BC32507-D060-49EA-A615-1B522B755B29}
    0x07, 0x25, 0xC3, 0x5B, 0x60, 0xD0, 0xEA, 0x49,
    0xA6, 0x15, 0x1B, 0x52, 0x2B, 0x75, 0x5B, 0x29 };
static const uint8_t kIID_IConnectionPoint[16] = {   // {70A4156F-6E6E-4026-9891-48BFAA60D8D1}
    0x6F, 0x15, 0xA4, 0x70, 0x6E, 0x6E, 0x26, 0x40,
    0x98, 0x91, 0x48, 0xBF, 0xAA, 0x60, 0xD8, 0xD1 };
static const uint8_t kIID_IVstConnectionPoint[16] = {   // {7B0DD9DC-74D1-4F6D-A620-E551852F774F}
    0xDC, 0xD9, 0x0D, 0x7B, 0xD1, 0x74, 0x6D, 0x4F,
    0xA6, 0x20, 0xE5, 0x51, 0x85, 0x2F, 0x77, 0x4F };
static const uint8_t kIID_IPluginFactory[16] = {   // {7A4D811C-5211-4A1F-AED9-D2EE0B43BF9F}
    0x1C, 0x81, 0x4D, 0x7A, 0x11, 0x52, 0x1F, 0x4A,
    0xAE, 0xD9, 0xD2, 0xEE, 0x0B, 0x43, 0xBF, 0x9F };
static const uint8_t kIID_IPluginFactory2[16] = {   // {0007B650-F24B-4C0B-A464-EDB9F00B2ABB}
    0x50, 0xB6, 0x07, 0x00, 0x4B, 0xF2, 0x0B, 0x4C,
    0xA4, 0x64, 0xED, 0xB9, 0xF0, 0x0B, 0x2A, 0xBB };
static const uint8_t kIID_IPluginFactory3[16] = {   // {4555A2AB-C123-4E57-9B12-291036878931}
    0xAB, 0xA2, 0x55, 0x45, 0x23, 0xC1, 0x57, 0x4E,
    0x9B, 0x12, 0x29, 0x10, 0x36, 0x87, 0x89, 0x31 };

inline bool iidEq(const void *q, const uint8_t *k) { return q && !memcmp(q, k, 16); }

// ---------------------------------------------------------------------------
// FUnknown
// ---------------------------------------------------------------------------
class FUnknown {
public:
    virtual tresult queryInterface(const TUID _iid, void **obj) = 0;
    virtual uint32  addRef()  = 0;
    virtual uint32  release() = 0;
protected:
    ~FUnknown() = default;      // must stay non-virtual (see file header)
};

// ---------------------------------------------------------------------------
// Factory
//
// Layouts follow the VST3 SDK exactly; hosts allocate these structures and
// the plugin fills them in.
// ---------------------------------------------------------------------------
struct PFactoryInfo { char vendor[64]; char url[256]; char email[128]; int32 flags; };
struct PClassInfo  { uint8_t cid[16]; int32 cardinality; char category[32]; char name[64]; };
struct PClassInfo2 {
    uint8_t cid[16]; int32 cardinality;
    char category[32]; char name[64];
    uint32 flags;      char subCategories[128];
    char vendor[64];   char version[64];  char sdkVersion[64];
};
struct PClassInfoW {
    uint8_t cid[16]; int32 cardinality;
    char16_t category[32]; char16_t name[64]; char16_t vendor[64];
    char16_t version[64];  char16_t sdkVersion[64];
};
static_assert(sizeof(PClassInfo2) == 440, "PClassInfo2 must match the VST3 SDK layout");

class IPluginFactory : public FUnknown {
public:
    virtual tresult getFactoryInfo(PFactoryInfo *) = 0;                                   // [3]
    virtual int32   classCount() = 0;                                                     // [4]
    virtual tresult getClassInfo(int32 index, PClassInfo *info) = 0;                       // [5]
    virtual tresult createInstance(FIDString cid, const TUID _iid, void **obj) = 0;       // [6]
};
class IPluginFactory2 : public IPluginFactory {
public:
    virtual tresult getClassInfo2(int32 index, PClassInfo2 *info) = 0;                     // [7]
    virtual tresult setHostContext(FUnknown *) = 0;                                       // [8]
};
class IPluginFactory3 : public IPluginFactory2 {
public:
    virtual tresult getClassInfoUnicode(int32 index, PClassInfoW *info) = 0;               // [9]
};

// ---------------------------------------------------------------------------
// Data structures
// ---------------------------------------------------------------------------
struct ViewRect { int32 left, top, right, bottom; };

struct BusInfo {
    int32 mediaType;       // +0
    int32 busDirection;    // +4
    int32 channelCount;    // +8
    String128 name;        // +16
    int32 busType;         // +272
    uint32 flags;          // +276
};
struct RoutingInfo { int32 bus, channel; };

struct ProcessSetup {
    int32 processMode;          // +0
    int32 symbolicSampleSize;   // +4
    int32 maxSamplesPerBlock;   // +8
    double sampleRate;          // +16
};

struct AudioBusBuffers {
    int32 numChannels;     // +0
    uint64 silenceFlags;   // +8
    void **channelBuffers; // +16
};
static_assert(offsetof(AudioBusBuffers, channelBuffers) == 16);

struct ProcessData {
    int32 processMode;                               // +0
    int32 symbolicSampleSize;                        // +4
    int32 numSamples;                                // +8
    int32 numInputs;                                 // +12
    int32 numOutputs;                                // +16
    AudioBusBuffers *inputs;                         // +24
    AudioBusBuffers *outputs;                        // +32
    class IParameterChanges *inputParameterChanges;  // +40
    class IParameterChanges *outputParameterChanges; // +48
    class IEventList       *inputEvents;             // +56
    class IEventList       *outputEvents;            // +64
    class IProcessContext   *processContext;         // +72
};
static_assert(offsetof(ProcessData, inputParameterChanges) == 40);
static_assert(offsetof(ProcessData, processContext) == 72);

// The first fields of the VST3 process context.  Only the tempo and the play
// position are used; the time signature moved between SDK versions, so a fixed
// 4/4 is assumed for it.
struct ProcessContext {
    uint32 state;                     // +0
    double sampleRate;                // +8
    int64  projectTimeSamples;        // +16
    double systemTime;                // +24
    int64  continousTimeSamples;      // +32
    double projectTimeMusic;          // +40
    double barPositionMusic;          // +48
    double cycleStartMusic;           // +56
    double cycleEndMusic;             // +64
    double tempo;                     // +72
};
static_assert(offsetof(ProcessContext, tempo) == 72);

// ProcessContext::state flags used here.
static const uint32 kTempoValid = 1u << 10;

struct ParameterInfo {
    ParamID id;                             // +0
    String128 title;                        // +4
    String128 shortTitle;                   // +260
    String128 units;                        // +516
    int32 stepCount;                        // +772
    NormalizedValue defaultNormalizedValue; // +776
    int32 unitId;                           // +784
    uint32 flags;                           // +788
};
static_assert(sizeof(ParameterInfo) == 792);

// ---------------------------------------------------------------------------
// Stream / parameter queues (objects handed to process(), call only)
// ---------------------------------------------------------------------------
class IBStream : public FUnknown {
public:
    virtual tresult read (void *buffer, int32 numBytes, int32 *bytesRead = nullptr) = 0;         // [3]
    virtual tresult write(const void *buffer, int32 numBytes, int32 *bytesWritten = nullptr) = 0; // [4]
    virtual tresult seek (int64 pos, int32 mode, int64 *result = nullptr) = 0;                   // [5]
    virtual tresult tell (int64 *pos = nullptr) = 0;                                           // [6]
};

class IParamValueQueue : public FUnknown {
public:
    virtual ParamID getParameterId() = 0;                                                  // [3]
    virtual int32   getPointCount() = 0;                                                   // [4]
    virtual tresult getPoint(int32 index, int32 &sampleOffset, double &value) = 0;         // [5]
    virtual tresult addPoint(int32 sampleOffset, double value, int32 &index) = 0;          // [6]
};
class IParameterChanges : public FUnknown {
public:
    virtual int32 getParameterCount() = 0;                                                 // [3]
    virtual IParamValueQueue *getParameterData(int32 index) = 0;                           // [4]
    virtual IParamValueQueue *addParameterData(const ParamID &id, int32 &index) = 0;       // [5]
};

// ---------------------------------------------------------------------------
// Component / audio processor / edit controller / connection point / view
// ---------------------------------------------------------------------------
class IPluginBase : public FUnknown {
public:
    virtual tresult initialize(FUnknown *context) = 0;   // [3]
    virtual tresult terminate() = 0;                     // [4]
};

class IComponent : public IPluginBase {
public:
    virtual tresult getControllerClassId(TUID classId) = 0;                        // [5]
    virtual tresult setIoMode(int32 mode) = 0;                                     // [6]
    virtual int32   getBusCount(int32 mediaType, int32 busDirection) = 0;          // [7]
    virtual tresult getBusInfo(int32 mediaType, int32 busDirection, int32 index, BusInfo &bus) = 0; // [8]
    virtual tresult getRoutingInfo(RoutingInfo &in, RoutingInfo &out) = 0;         // [9]
    virtual tresult activateBus(int32 mediaType, int32 busDirection, int32 index, TBool state) = 0; // [10]
    virtual tresult setActive(TBool state) = 0;                                    // [11]
    virtual tresult setState(IBStream *) = 0;                                      // [12]
    virtual tresult getState(IBStream *) = 0;                                      // [13]
};

class IAudioProcessor : public FUnknown {
public:
    virtual tresult setBusArrangements(SpeakerArrangement *inputs, int32 numIns,
                                        SpeakerArrangement *outputs, int32 numOuts) = 0;    // [3]
    virtual tresult getBusArrangement(int32 dir, int32 index, SpeakerArrangement &arr) = 0;// [4]
    virtual tresult canProcessSampleSize(int32 symbolicSampleSize) = 0;                   // [5]
    virtual uint32  getLatencySamples() = 0;                                              // [6]
    virtual tresult setupProcessing(ProcessSetup &) = 0;                                  // [7]
    virtual tresult setProcessing(TBool state) = 0;                                       // [8]
    virtual tresult process(ProcessData &) = 0;                                           // [9]
    virtual uint32  getTailSamples() = 0;                                                   // [10]
};

class IConnectionPoint : public FUnknown {
public:
    virtual tresult connect(IConnectionPoint *other) = 0;                                    // [3]
    virtual tresult disconnect(IConnectionPoint *other) = 0;                                 // [4]
    virtual tresult notify(struct IMessage *message) = 0;                                    // [5]
};

// Extended connection point (VST3 specific messages).
class IVstConnectionPoint : public IConnectionPoint {};

// The host's edit callback: performEdit reports a change that the plugin made
// itself (a knob moved in the native editor) so the DAW can record it.
class IComponentHandler : public FUnknown {
public:
    virtual tresult beginEdit(ParamID id) = 0;                                     // [3]
    virtual tresult performEdit(ParamID id, double valueNormalized) = 0;             // [4]
    virtual tresult endEdit(ParamID id) = 0;                                       // [5]
    virtual tresult restartComponent(int32 flags) = 0;                             // [6]
};

// Declaration order is the vtable order and follows the VST3 SDK exactly.
class IEditController : public IPluginBase {
public:
    virtual tresult setComponentState(IBStream *state) = 0;                                     // [5]
    virtual tresult setState(IBStream *state) = 0;                                              // [6]
    virtual tresult getState(IBStream *state) = 0;                                              // [7]
    virtual int32   getParameterCount() = 0;                                                    // [8]
    virtual tresult getParameterInfo(int32 index, ParameterInfo &info) = 0;                      // [9]
    virtual tresult getParamStringByValue(ParamID id, NormalizedValue value, String128 string) = 0;  // [10]
    virtual tresult getParamValueByString(ParamID id, String128 string, NormalizedValue &value) = 0; // [11]
    virtual NormalizedValue normalizedParamToPlain(ParamID id, NormalizedValue value) = 0;      // [12]
    virtual NormalizedValue plainParamToNormalized(ParamID id, NormalizedValue value) = 0;      // [13]
    virtual NormalizedValue getParamNormalized(ParamID id) = 0;                                 // [14]
    virtual tresult setParamNormalized(ParamID id, NormalizedValue value) = 0;                  // [15]
    virtual tresult setComponentHandler(IComponentHandler *handler) = 0;                        // [16]
    virtual class IPlugView *createView(FIDString name) = 0;                                    // [17]
};

class IPlugFrame : public FUnknown {
public:
    virtual void resizeView(class IPlugView *view, ViewRect *newSize) = 0;                // [3]
};

class IPlugView : public FUnknown {
public:
    virtual tresult isPlatformType(const char *type) = 0;                                 // [3]
    virtual tresult attached(void *parent, const char *type) = 0;                         // [4]
    virtual tresult removed() = 0;                                                        // [5]
    virtual tresult onWheel(float distance) = 0;                                          // [6]
    virtual tresult onKeyDown(char16_t key, int16 keyMsg, int16 modifiers) = 0;           // [7]
    virtual tresult onKeyUp  (char16_t key, int16 keyMsg, int16 modifiers) = 0;           // [8]
    virtual tresult getSize(ViewRect *size) = 0;                                          // [9]
    virtual tresult onSize(ViewRect *newSize) = 0;                                        // [10]
    virtual tresult onFocus(TBool state) = 0;                                             // [11]
    virtual tresult setFrame(IPlugFrame *frame) = 0;                                      // [12]
    virtual tresult canResize() = 0;                                                      // [13]
    virtual tresult checkSizeConstraint(ViewRect *rect) = 0;                              // [14]
};

// Copies a narrow string into a VST3 char16 buffer.
inline void strToStrBuf(char16_t *dst, size_t cap, const char *src) {
    size_t i = 0;
    for (; i + 1 < cap && src[i]; ++i) dst[i] = (char16_t)(uint8_t)src[i];
    dst[i] = 0;
}
inline void strToStrBuf(char *dst, size_t cap, const char *src) {
    strncpy_s(dst, cap, src, _TRUNCATE);
}
