// ============================================================================
//  config.h - build-time configuration
//
//  Everything that depends on the wrapped native plugin is a F2V_* macro.
//  The defaults below describe a neutral example target.  To build for a
//  real target, create "target_profile.h" next to this file and #define the
//  macros you need to change; it is picked up automatically.
//  See docs/porting.md for a complete annotated profile.
// ============================================================================
#pragma once
#include <cstdint>

#if defined(__has_include)
#  if __has_include("target_profile.h")
#    include "target_profile.h"
#  endif
#endif

// ---- Identity as seen by the DAW -------------------------------------------
#ifndef F2V_PLUGIN_NAME
#  define F2V_PLUGIN_NAME    "fruity2vst"          // display name of the plugin
#endif
#ifndef F2V_VENDOR_NAME
#  define F2V_VENDOR_NAME    "fruity2vst"
#endif
#ifndef F2V_VENDOR_URL
#  define F2V_VENDOR_URL     ""
#endif
#ifndef F2V_VENDOR_EMAIL
#  define F2V_VENDOR_EMAIL   ""
#endif
#ifndef F2V_VERSION
#  define F2V_VERSION        "1.0.0"
#endif
#ifndef F2V_SDK_VERSION
#  define F2V_SDK_VERSION    "VST 3.7"
#endif
#ifndef F2V_CATEGORY
#  define F2V_CATEGORY       "Fx"                  // VST3 sub-categories
#endif

// Class ID: 16 bytes in TUID layout (Data1..3 little-endian, Data4 in order).
// Every target needs its own unique value.
#ifndef F2V_CLASS_ID
#  define F2V_CLASS_ID \
    { 0x1A,0x2B,0x3C,0x4D,0x5E,0x6F,0x70,0x81, \
      0x92,0xA3,0xB4,0xC5,0xD6,0xE7,0xF8,0x09 }
#endif

// ---- Native module ---------------------------------------------------------
// File name of the native plugin module.  It is looked up next to this VST3
// and in its parent folders first, then in the extra folders below.
// "%VAR%" is expanded to environment variables.
#ifndef F2V_DLL_NAME
#  define F2V_DLL_NAME       "NativePlugin_x64.dll"
#endif
#ifndef F2V_EXTRA_DLL_DIRS
#  define F2V_EXTRA_DLL_DIRS \
    { "%CommonProgramFiles%\\VST3\\NativePlugin\\Contents\\x86_64-win" }
#endif

// Optional byte patches applied to the loaded native module before the
// plugin instance is created, as { rva, bytes, length } entries.
// Keep the list empty unless a target document requires one.
struct CompatPatch { uint32_t rva; const uint8_t *bytes; uint32_t length; };
#ifndef F2V_COMPAT_PATCHES
#  define F2V_COMPAT_PATCHES \
    { 0u, nullptr, 0u }
#endif

// ---- Editor size in pixels -------------------------------------------------
#ifndef F2V_EDITOR_W
#  define F2V_EDITOR_W       210
#endif
#ifndef F2V_EDITOR_H
#  define F2V_EDITOR_H       294
#endif

// ============================================================================
//  Derived constants - do not edit, override the macros above instead
// ============================================================================
static const char *kPluginName   = F2V_PLUGIN_NAME;
static const char *kVendorName   = F2V_VENDOR_NAME;
static const char *kVendorURL    = F2V_VENDOR_URL;
static const char *kVendorEmail  = F2V_VENDOR_EMAIL;
static const char *kVersion      = F2V_VERSION;
static const char *kSdkVersion   = F2V_SDK_VERSION;
static const char *kCategory     = F2V_CATEGORY;

static const uint8_t kClassId[16] = F2V_CLASS_ID;

static const char *kDllName = F2V_DLL_NAME;
static const char *kExtraDllDirs[] = F2V_EXTRA_DLL_DIRS;
static const CompatPatch kCompatPatches[] = F2V_COMPAT_PATCHES;

static const int32_t kEditorW = F2V_EDITOR_W;
static const int32_t kEditorH = F2V_EDITOR_H;

// ---- Parameters ------------------------------------------------------------
// The plugin exposes its knobs through Message(index, value, flags): flags 1
// writes the value, flags 2 reads it back, and flags 1|0x20 takes a value in
// 0..2^30 that the plugin maps onto its own range.  The bridge probes the
// range of every index at load time and exposes the result as VST3 parameters.
#ifndef F2V_MAX_PARAMS
#  define F2V_MAX_PARAMS     64
#endif

// ---- State chunk -----------------------------------------------------------
// The plugin's own state is passed through unchanged; only a small header is
// added so a chunk from another plugin is rejected.
//   char tag[4] | u32 version | u32 size | plugin state[]
static const char     kStateTag[4]  = { 'F','2','V','1' };
static const uint32_t kStateVersion = 2;
