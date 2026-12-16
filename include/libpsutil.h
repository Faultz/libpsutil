#pragma once

// ============================================================================
// libpsutil - PS4 (Orbis) / PS5 (Prospero) utility library
// ============================================================================
// Include the precompiled header for all standard includes
#include "../source/stdafx.h"

// ============================================================================
// System Modules
// ============================================================================
#include "../source/system/string/string.h"
#include "../source/system/logger/logger.h"
#include "../source/system/resolve/resolve.h"
#include "../source/system/file/filesystem.h"
#include "../source/system/thread/thread.h"
#include "../source/system/memory/memory.h"
#include "../source/system/memory/pattern.h"
#include "../source/system/memory/allocation/memory_allocators.h"
#include "../source/system/patcher/patcher.h"
#include "../source/system/math/math.h"
#include "../source/system/pad/pad.h"

// ============================================================================
// Audio
// ============================================================================
#include "../source/system/audio/wav.h"
#include "../source/system/audio/player.h"

// ============================================================================
// Hooking
// ============================================================================
#include "../source/hooking/manager.h"

// ============================================================================
// Network
// ============================================================================
#include "../source/network/http.h"
#include "../source/network/sockets.h"

// ============================================================================
// Linkage
// ============================================================================
// Only what every consumer needs. Feature-specific SDK stubs (Pad, Http, Net, AudioOut,
// ...) are linked by the libpsutil object that uses them, so they only end up as NEEDED
// modules in a PRX that actually calls that feature. The *_gen_* stubs come from
// dependencies/StubMaker/Build, which must be on the consumer's library path.
#pragma comment(lib, "libpsutil.a")
#pragma comment(lib, "fmtlib.a")
#pragma comment(lib, "libMinhook.a")
#pragma comment(lib, "libkernel_stub_weak.a")
#pragma comment(lib, "libkernel_gen_stub_weak.a")
#if _SCE_TARGET_OS_PROSPERO
#pragma comment(lib, "libkernel_sys_gen_stub_weak.a")
#else
#pragma comment(lib, "libSceLibcInternal_gen_stub_weak.a")
#endif