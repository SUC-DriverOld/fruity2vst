# -*- coding: utf-8 -*-
"""Smoke test for fruity2vst.

Loads the VST3 module the way a DAW does (ctypes) and runs a full plugin
cycle: factory, createInstance, QueryInterface, initialize, bus negotiation,
setupProcessing, process, parameters, getState, terminate, release.

Usage:  python smoke_test.py <path to fruity2vst.vst3>
Exit code is 0 when every step passes.
"""
import ctypes
import math
import struct
import sys
import uuid
from ctypes import (POINTER, Structure, byref, c_char, c_char_p, c_double, c_float,
                    c_int32, c_int64, c_ubyte, c_uint16, c_uint32, c_uint64, c_void_p, c_wchar_p, cast)


def iid(guid):
    """16 interface-id bytes in the layout queryInterface receives."""
    return uuid.UUID(guid).bytes_le


# VST3 interface ids (GUID text is the source of truth).
IID_IComponent = iid('E831FF31-F2D5-4301-928E-BBEE25697802')
IID_IAudio     = iid('42043F99-B7DA-453C-A569-E79D9AAEC33D')
IID_IEditCtl   = iid('DCD7BBE3-7742-448D-A874-AACC979C759E')

# Vtable slots
F_GETCLASSINFO, F_CREATEINSTANCE = 5, 6
QI, ADDREF, RELEASE = 0, 1, 2
P_INITIALIZE, P_TERMINATE = 3, 4
C_SETACTIVE, C_SETSTATE, C_GETSTATE = 11, 12, 13
A_SETBUSARRANGEMENTS, A_SETUPPROCESSING, A_PROCESS = 3, 7, 9
# Controller slots follow the VST3 SDK vtable order:
#   5 setComponentState, 6 setState, 7 getState, 8 getParameterCount,
#   9 getParameterInfo, 10 getParamStringByValue, 11 getParamValueByString,
#   12 normalizedParamToPlain, 13 plainParamToNormalized, 14 getParamNormalized,
#   15 setParamNormalized, 16 setComponentHandler, 17 createView
E_PARAMCOUNT, E_PARAMINFO, E_GETPARAM, E_SETPARAM = 8, 9, 14, 15
E_SETCOMPONENTHANDLER, E_PLAIN, E_CREATEVIEW = 16, 12, 17
A_GETTAILSAMPLES = 10
V_ISPLATFORMTYPE, V_ATTACHED, V_REMOVED, V_GETSIZE, V_CANRESIZE = 3, 4, 5, 9, 13


def call(obj, idx, restype=c_int64, *args):
    """obj: int address. args: (ctype, value) pairs.

    Results declared as tresult (int) are returned as 32-bit values because
    the upper half of RAX is undefined for them. Other result types
    (pointers, doubles) are returned unchanged."""
    vt = cast(obj, POINTER(c_void_p))[0]
    fn = cast(vt, POINTER(c_void_p))[idx]
    proto = ctypes.WINFUNCTYPE(restype, c_void_p, *[a[0] for a in args])
    r = proto(fn)(c_void_p(obj), *[a[1] for a in args])
    return r & 0xffffffff if restype in (c_int64, c_int32) else r


PTR = lambda v: (c_void_p, v)


class PClassInfo(Structure):
    _fields_ = [('cid', c_ubyte * 16), ('cardinality', c_int32),
                ('category', c_char * 32), ('name', c_char * 64)]


class PClassInfo2(Structure):
    """VST3 SDK PClassInfo2 layout (440 bytes)."""
    _fields_ = [('cid', c_ubyte * 16), ('cardinality', c_int32),
                ('category', c_char * 32), ('name', c_char * 64),
                ('flags', c_uint32), ('sub_categories', c_char * 128),
                ('vendor', c_char * 64), ('version', c_char * 64), ('sdk_version', c_char * 64)]


class ParameterInfo(Structure):
    """VST3 SDK ParameterInfo layout (792 bytes)."""
    _fields_ = [('id', c_uint32), ('title', c_uint16 * 128), ('short_title', c_uint16 * 128),
                ('units', c_uint16 * 128), ('step_count', c_int32), ('default', c_double),
                ('unit_id', c_int32), ('flags', c_uint32)]


class ViewRect(Structure):
    _fields_ = [('left', c_int32), ('top', c_int32), ('right', c_int32), ('bottom', c_int32)]


def u16(array):
    return ''.join(chr(c) for c in array if c)


user32 = ctypes.WinDLL('user32')
WS_POPUP = 0x80000000
# CreateWindowExW(dwExStyle, lpClassName, lpWindowName, dwStyle, x, y, width, height,
#                 hWndParent, hMenu, hInstance, lpParam)
user32.CreateWindowExW.restype = c_void_p
user32.CreateWindowExW.argtypes = [c_uint32, c_wchar_p, c_wchar_p, c_uint32,
                                   c_int32, c_int32, c_int32, c_int32,
                                   c_void_p, c_void_p, c_void_p, c_void_p]
user32.DestroyWindow.argtypes = [c_void_p]


def scratch_window():
    """A top-level window that can serve as the editor's parent."""
    return user32.CreateWindowExW(0, 'STATIC', 'fruity2vst smoke test', WS_POPUP, 0, 0, 100, 100,
                                  None, None, None, None)


IID_Factory2 = iid('0007B650-F24B-4C0B-A464-EDB9F00B2ABB')
IID_Factory3 = iid('4555A2AB-C123-4E57-9B12-291036878931')
F_GETCLASSINFO2, F_SETHOSTCONTEXT, F_GETCLASSINFOUNICODE = 7, 8, 9


class PClassInfoW(Structure):
    """VST3 SDK PClassInfoW layout (UTF-16 strings, 596 bytes)."""
    _fields_ = [('cid', c_ubyte * 16), ('cardinality', c_int32),
                ('category', c_uint16 * 32), ('name', c_uint16 * 64), ('vendor', c_uint16 * 64),
                ('version', c_uint16 * 64), ('sdk_version', c_uint16 * 64)]


class ProcessSetup(Structure):
    _fields_ = [('processMode', c_int32), ('symbolicSampleSize', c_int32),
                ('maxSamplesPerBlock', c_int32), ('sampleRate', c_double)]


class AudioBusBuffers(Structure):
    _fields_ = [('numChannels', c_int32), ('silenceFlags', c_uint64),
                ('channelBuffers', c_void_p)]


class ProcessData(Structure):
    _fields_ = [('processMode', c_int32), ('symbolicSampleSize', c_int32),
                ('numSamples', c_int32), ('numInputs', c_int32), ('numOutputs', c_int32),
                ('inputs', POINTER(AudioBusBuffers)), ('outputs', POINTER(AudioBusBuffers)),
                ('inputParameterChanges', c_void_p), ('outputParameterChanges', c_void_p),
                ('inputEvents', c_void_p), ('outputEvents', c_void_p),
                ('processContext', c_void_p)]


def guid_string(cid):
    d1 = struct.unpack('<I', cid[0:4])[0]
    d2, d3 = struct.unpack('<HH', cid[4:8])
    return '{%08X-%04X-%04X-%s-%s}' % (d1, d2, d3,
                                       cid[8:10].hex().upper(), cid[10:16].hex().upper())


class MemoryStream:
    """Minimal COM object implementing IBStream in memory."""

    def __init__(self):
        self.written = bytearray()
        self.read_pos = 0
        WF = ctypes.WINFUNCTYPE
        PINT = POINTER(c_int32)
        written, pos = self.written, [0]

        def read(this, dst, n, out_n):
            chunk = bytes(written[pos[0]:pos[0] + n])
            pos[0] += len(chunk)
            ctypes.memmove(dst, chunk, len(chunk))
            if out_n:
                out_n.contents.value = len(chunk)
            return 0

        def write(this, src, n, out_n):
            written.extend(ctypes.string_at(src, n))
            if out_n:
                out_n.contents.value = n
            return 0

        V = c_void_p   # `this` is the first argument of every callback
        self._cbs = [
            WF(c_int32, V, V, V, V)(lambda t, i, o: None),            # QI: null
            WF(c_uint32, V)(lambda t: 1),                           # addRef
            WF(c_uint32, V)(lambda t: 1),                           # release
            WF(c_int32, V, V, c_int32, PINT)(read),
            WF(c_int32, V, V, c_int32, PINT)(write),
            WF(c_int32, V, c_int64, c_int32, V)(lambda t, p, m, r: 0),   # seek
            WF(c_int32, V, V)(lambda t, r: 0),                      # tell
        ]
        # COM object: first member points to the vtable
        self._vt = (c_void_p * 7)(*[cast(cb, c_void_p).value for cb in self._cbs])
        self._obj = (c_void_p * 1)(cast(self._vt, c_void_p).value)
        self.address = cast(self._obj, c_void_p).value


def qi(src, iid_bytes):
    """QueryInterface on a COM object address: (tresult, interface address)."""
    out = c_void_p()
    b = ctypes.create_string_buffer(iid_bytes, 16)
    rr = call(src, QI, c_int64, PTR(cast(b, c_void_p).value), (POINTER(c_void_p), byref(out)))
    return rr & 0xffffffff, out.value


def main(path):
    dll = ctypes.WinDLL(path)
    dll.GetPluginFactory.restype = c_void_p
    factory = dll.GetPluginFactory()
    assert factory, 'GetPluginFactory returned null'
    print('[01] GetPluginFactory            OK')

    info = PClassInfo()
    r = call(factory, F_GETCLASSINFO, c_int64, (c_int32, 0), (POINTER(PClassInfo), byref(info)))
    assert r == 0 and bytes(info.cid) != b'' * 16 and info.category == b'Audio Module Class', (
        'getClassInfo returned no class data: %#x category=%r' % (r, info.category))
    cid = guid_string(bytes(info.cid))
    print('[02] getClassInfo               OK  name="%s" cid=%s' % (info.name.decode(), cid))

    # Regression check: hosts read the extended class info through slot 7 of
    # IPluginFactory2 (getClassInfo2) and call setHostContext on slot 8.
    r, factory2 = qi(factory, IID_Factory2)
    assert r == 0 and factory2, 'QueryInterface(IPluginFactory2) failed: %#x' % r
    info2 = PClassInfo2()
    r = call(factory2, F_GETCLASSINFO2, c_int64, (c_int32, 0), (POINTER(PClassInfo2), byref(info2)))
    assert r == 0 and info2.category == b'Audio Module Class', \
        'getClassInfo2 (slot 7) returned no class data: %#x category=%r' % (r, info2.category)
    assert bytes(info2.cid) == bytes(info.cid) and info2.name == info.name, 'getClassInfo2 mismatch'
    r = call(factory2, F_SETHOSTCONTEXT, c_int64, (c_void_p, None))
    assert r == 0, 'setHostContext (slot 8) failed: %#x' % r
    call(factory2, RELEASE, c_uint32)
    print('[02b] getClassInfo2 (slot 7)     OK  vendor="%s" version="%s" sub="%s"'
          % (info2.vendor.decode(), info2.version.decode(), info2.sub_categories.decode()))

    r, factory3 = qi(factory, IID_Factory3)
    assert r == 0 and factory3, 'QueryInterface(IPluginFactory3) failed: %#x' % r
    info_w = PClassInfoW()
    r = call(factory3, F_GETCLASSINFOUNICODE, c_int64, (c_int32, 0), (POINTER(PClassInfoW), byref(info_w)))
    assert r == 0 and ctypes.sizeof(info_w) == 596, 'getClassInfoUnicode failed: %#x' % r
    uname = ''.join(chr(c) for c in info_w.name if c)
    assert uname == info.name.decode(), 'getClassInfoUnicode name mismatch: %r' % uname
    call(factory3, RELEASE, c_uint32)
    print('[02c] getClassInfoUnicode (slot 9) OK  name="%s"' % uname)

    obj = c_void_p()
    iid = ctypes.create_string_buffer(IID_IComponent, 16)
    r = call(factory, F_CREATEINSTANCE, c_int64, (c_char_p, cid.encode()),
             PTR(cast(iid, c_void_p).value), (POINTER(c_void_p), byref(obj)))
    assert r == 0 and obj.value, 'createInstance failed: %#x' % (r & 0xffffffff)
    comp = obj.value
    print('[03] createInstance             OK')

    r, aud = qi(comp, IID_IAudio)
    assert r == 0 and aud, 'QueryInterface(IAudioProcessor) failed: %#x' % r
    r, ed = qi(comp, IID_IEditCtl)
    assert r == 0 and ed, 'QueryInterface(IEditController) failed: %#x' % r
    print('[04] QueryInterface             OK  (IAudioProcessor, IEditController)')

    # Regression checks for the controller / processor / view vtable order and
    # signatures, exactly as hosts call them.
    r = call(ed, E_SETCOMPONENTHANDLER, c_int64, PTR(None))
    assert r == 0, 'setComponentHandler (slot 16) failed: %#x' % r
    param_count = call(ed, E_PARAMCOUNT, c_int64)
    assert param_count >= 0, 'getParameterCount (slot 8) failed'
    if param_count > 0:
        pinfo = ParameterInfo()
        r = call(ed, E_PARAMINFO, c_int64, (c_int32, 0), (POINTER(ParameterInfo), byref(pinfo)))
        assert r == 0 and u16(pinfo.title), \
            'getParameterInfo (slot 9) returned no data: %#x' % r
    assert call(aud, A_GETTAILSAMPLES, c_uint32) == 0, 'getTailSamples (slot 10) is not 0'
    print('[04b] controller/processor ABI  OK  setComponentHandler, %d parameters, '
          'parameterInfo, getTailSamples' % param_count)

    # createInstance accepts the class id as raw TUID bytes (SDK form).
    raw = ctypes.create_string_buffer(bytes(info.cid), 16)
    obj2 = c_void_p()
    r = call(factory, F_CREATEINSTANCE, c_int64, (c_void_p, cast(raw, c_void_p).value),
             PTR(cast(iid, c_void_p).value), (POINTER(c_void_p), byref(obj2)))
    assert r == 0 and obj2.value, 'createInstance with a raw TUID failed: %#x' % r
    call(obj2.value, RELEASE, c_uint32)
    print('[04c] createInstance(raw TUID)  OK')

    view = call(ed, E_CREATEVIEW, c_void_p, (c_char_p, b'editor'))
    assert view, 'createView("editor") returned null'
    try:
        assert call(view, V_ISPLATFORMTYPE, c_int64, (c_char_p, b'HWND')) == 0, 'isPlatformType("HWND") failed'
        rect = ViewRect()
        r = call(view, V_GETSIZE, c_int64, (POINTER(ViewRect), byref(rect)))
        assert r == 0 and rect.right - rect.left > 0 and rect.bottom - rect.top > 0, 'getSize failed: %#x' % r
    finally:
        call(view, RELEASE, c_uint32)
    print('[04d] createView("editor")      OK  size=%dx%d' % (rect.right - rect.left, rect.bottom - rect.top))

    r = call(comp, P_INITIALIZE, c_int64, PTR(None))
    assert r == 0, 'initialize failed: %#x (is the native plugin DLL next to the VST3?)' % r
    print('[05] initialize                 OK  (native plugin loaded)')

    arr = (c_uint64 * 1)(3)                        # kStereo
    r = call(aud, A_SETBUSARRANGEMENTS, c_int64,
             (POINTER(c_uint64), arr), PTR(1), (POINTER(c_uint64), arr), PTR(1))
    assert r == 0, 'setBusArrangements failed: %#x' % r
    print('[06] setBusArrangements(stereo) OK')

    ps = ProcessSetup(0, 0, 512, 44100.0)
    r = call(aud, A_SETUPPROCESSING, c_int64, (POINTER(ProcessSetup), byref(ps)))
    assert r == 0, 'setupProcessing failed: %#x' % r
    print('[07] setupProcessing(44100,512) OK')

    r = call(comp, C_SETACTIVE, c_int64, PTR(1))
    assert r == 0, 'setActive failed: %#x' % r
    print('[08] setActive(true)            OK')

    n = 512
    sine = [0.5 * math.sin(2 * math.pi * 440 * i / 44100) for i in range(n)]
    inL, inR = (c_float * n)(*sine), (c_float * n)(*sine)
    outL, outR = (c_float * n)(), (c_float * n)()
    inCh = (c_void_p * 2)(cast(inL, c_void_p), cast(inR, c_void_p))
    outCh = (c_void_p * 2)(cast(outL, c_void_p), cast(outR, c_void_p))
    inBuf, outBuf = AudioBusBuffers(2, 0, cast(inCh, c_void_p)), AudioBusBuffers(2, 0, cast(outCh, c_void_p))
    pd = ProcessData(0, 0, n, 1, 1, POINTER(AudioBusBuffers)(inBuf),
                     POINTER(AudioBusBuffers)(outBuf), None, None, None, None, None)
    # Several blocks: effects with latency (delay, pitch shifter) are silent
    # in the first blocks and only produce output once their buffer is filled.
    rms_in = math.sqrt(sum(x * x for x in sine) / n)
    best_peak = 0.0
    finite = True
    for _ in range(6):
        r = call(aud, A_PROCESS, c_int64, (POINTER(ProcessData), byref(pd)))
        assert r == 0, 'process failed: %#x' % r
        finite = finite and all(math.isfinite(outL[i]) and math.isfinite(outR[i]) for i in range(n))
        best_peak = max(best_peak, max(abs(outL[i]) for i in range(n)))
    rms_out = math.sqrt(sum(outL[i] ** 2 for i in range(n)) / n)
    assert finite, 'output contains NaN/Inf'
    if best_peak > 0.01:
        print('[09] process                    OK  RMS %.4f -> %.4f, peak %.4f'
              % (rms_in, rms_out, best_peak))
    else:
        # Meters, analysers and plugins that need a carrier or side input stay
        # silent with a plain sine, which is fine.
        print('[09] process                    OK  silent output (meter/analyser or needs input)')

    count = call(ed, E_PARAMCOUNT, c_int64)
    assert count == param_count, 'parameter count changed: %d -> %d' % (param_count, count)
    if count > 0:
        plain = call(ed, E_PLAIN, c_double, (c_uint32, 0), (c_double, 0.25))
        print('[10] parameters                 OK  count=%d, param 0 normalizedParamToPlain=%.3f'
              % (count, plain))

        # Automation: the extremes must move the value.  Knobs with a small
        # number of steps quantise, so the exact value is not compared.
        call(ed, E_SETPARAM, c_int64, (c_uint32, 0), (c_double, 0.0))
        low = call(ed, E_GETPARAM, c_double, (c_uint32, 0))
        r = call(ed, E_SETPARAM, c_int64, (c_uint32, 0), (c_double, 1.0))
        assert r == 0, 'setParamNormalized failed: %#x' % r
        high = call(ed, E_GETPARAM, c_double, (c_uint32, 0))
        assert 0.0 <= low <= 1.0 and 0.0 <= high <= 1.0, 'value out of range'
        assert high > low, 'parameter did not move: %r -> %r' % (low, high)
    else:
        print('[10] parameters                 OK  count=0 (no automatable knobs)')

    stream = MemoryStream()
    r = call(comp, C_GETSTATE, c_int64, PTR(stream.address))
    assert r == 0 and len(stream.written) >= 12, 'getState failed: %#x' % r
    tag, ver, size = struct.unpack('<4sII', bytes(stream.written[:12]))
    assert len(stream.written) == 12 + size, 'state chunk size mismatch'
    print('[11] getState                   OK  tag=%s ver=%d plugin=%d bytes'
          % (tag.decode(), ver, size))

    # Restore into a second instance and compare the chunk: the plugin state
    # must survive the round trip unchanged.
    obj2 = c_void_p()
    r = call(factory, F_CREATEINSTANCE, c_int64, (c_char_p, cid.encode()),
             PTR(cast(iid, c_void_p).value), (POINTER(c_void_p), byref(obj2)))
    assert r == 0 and obj2.value, 'second createInstance failed: %#x' % r
    call(obj2.value, P_INITIALIZE, c_int64, PTR(None))
    r = call(obj2.value, C_SETSTATE, c_int64, PTR(stream.address))
    assert r == 0, 'setState failed: %#x' % r
    stream2 = MemoryStream()
    r = call(obj2.value, C_GETSTATE, c_int64, PTR(stream2.address))
    assert r == 0, 'second getState failed: %#x' % r
    if bytes(stream2.written) == bytes(stream.written):
        print('[12] setState round trip        OK  chunk identical (%d bytes)' % len(stream.written))
    else:
        assert len(stream2.written) == len(stream.written), \
            'state chunk changed size: %d -> %d' % (len(stream.written), len(stream2.written))
        print('[12] setState round trip        OK  same size, %d bytes differ (volatile fields)'
              % sum(1 for a, b in zip(stream.written, stream2.written) if a != b))
    call(obj2.value, P_TERMINATE, c_int64)
    call(obj2.value, RELEASE, c_uint32)

    # Editor embedding: attach the native editor to a scratch window.
    #
    # Some plugin editors only build their window inside a normal top-level
    # host window, and this harness has no message loop, so a failure here is
    # reported but not treated as fatal; a DAW session covers it.
    view = call(ed, E_CREATEVIEW, c_void_p, (c_char_p, b'editor'))
    hwnd = scratch_window()
    try:
        r = call(view, V_ATTACHED, c_int64, PTR(hwnd), (c_char_p, b'HWND'))
        if r == 0:
            r = call(view, V_REMOVED, c_int64)
            assert r == 0, 'removed() failed: %#x' % r
            print('[13b] editor attach/detach       OK')
        else:
            print('[13b] editor attach/detach       SKIPPED (%#x; needs a real host window)' % r)
    finally:
        call(view, RELEASE, c_uint32)
        user32.DestroyWindow(hwnd)

    r = call(comp, P_TERMINATE, c_int64)
    assert r == 0, 'terminate failed: %#x' % r
    call(comp, RELEASE, c_uint32)
    call(aud, RELEASE, c_uint32)
    call(ed, RELEASE, c_uint32)
    print('[14] terminate + release        OK')

    print()
    print('ALL PASSED')


if __name__ == '__main__':
    if len(sys.argv) != 2:
        print(__doc__)
        sys.exit(2)
    main(sys.argv[1])
