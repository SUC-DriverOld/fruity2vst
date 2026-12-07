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

// Optional entry point inside the native module that selects a preset by
// index, as an offset from the module base (0 = none).
#ifndef F2V_PRESET_FN_RVA
#  define F2V_PRESET_FN_RVA  0u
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

// ---- Parameter model -------------------------------------------------------
// The bridge exposes two automatable parameters:
//   Amount : continuous 0..1, shown as a percentage, forwarded to the plugin
//            as Message(F2V_MSG_ID, round(value * 1000), F2V_MSG_INDEX)
//   Mode   : F2V_PRESET_COUNT discrete steps, forwarded through the preset
//            entry point (if any)
#ifndef F2V_DEFAULT_AMOUNT
#  define F2V_DEFAULT_AMOUNT 0.5f
#endif
#ifndef F2V_PRESET_COUNT
#  define F2V_PRESET_COUNT   4
#endif
#ifndef F2V_MSG_ID
#  define F2V_MSG_ID         5
#endif
#ifndef F2V_MSG_INDEX
#  define F2V_MSG_INDEX      0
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
static const uint32_t kPresetFnRVA = F2V_PRESET_FN_RVA;
static const CompatPatch kCompatPatches[] = F2V_COMPAT_PATCHES;

static const int32_t kEditorW = F2V_EDITOR_W;
static const int32_t kEditorH = F2V_EDITOR_H;

static const uint32_t kParamIdAmount = 0;
static const uint32_t kParamIdMode   = 1;
static const float    kDefaultAmount = F2V_DEFAULT_AMOUNT;
static const int      kPresetCount   = F2V_PRESET_COUNT;
static const int      kPluginMsgAmount   = F2V_MSG_ID;
static const int      kPluginMsgParamIdx = F2V_MSG_INDEX;

// ---- State chunk -----------------------------------------------------------
// char tag[4] | u32 version | u32 mode | float amount | u32 size | plugin state[]
static const char     kStateTag[4]  = { 'F','2','V','1' };
static const uint32_t kStateVersion = 1;
